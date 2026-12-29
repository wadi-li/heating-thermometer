#include <Arduino.h>
#include <DallasTemperature.h>
#include <OneWire.h>
#include <SensirionI2cSht3x.h>
#include <U8g2lib.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>
#include <math.h>

#include "leak_status.h"

#if __has_include("wifi_config.h")
#include "wifi_config.h"
#else
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif

// GPIO2, GPIO8 и GPIO9 участвуют в выборе режима загрузки ESP32-C3.
// Здесь используются другие выводы, доступные на типовой Super Mini.
constexpr uint8_t PIN_LEAK_DRIVE = 0;
constexpr uint8_t PIN_LEAK_SENSE = 1;
constexpr uint8_t PIN_AIR = 3;
constexpr uint8_t PIN_COLD = 4;
constexpr uint8_t PIN_HOT = 5;
constexpr uint8_t PIN_I2C_SDA = 6;
constexpr uint8_t PIN_I2C_SCL = 7;
constexpr uint8_t PIN_BUTTON = 10;

constexpr uint32_t SAMPLE_INTERVAL_MS = 5000;
constexpr uint32_t CONVERSION_TIME_MS = 750;  // DS18B20, 12 бит.
constexpr uint32_t DISPLAY_INTERVAL_MS = 500;
constexpr uint32_t DISPLAY_RETRY_MS = 5000;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 35;
constexpr uint32_t BUTTON_LONG_PRESS_MS = 2000;
constexpr uint32_t WIFI_RETRY_MS = 20000;
constexpr uint32_t LEAK_SAMPLE_INTERVAL_MS = 1000;
constexpr uint32_t LEAK_SETTLE_MS = 50;
constexpr uint8_t LEAK_ADC_SAMPLES = 8;

OneWire airWire(PIN_AIR);
OneWire coldWire(PIN_COLD);
OneWire hotWire(PIN_HOT);
DallasTemperature airProbe(&airWire);
DallasTemperature coldProbe(&coldWire);
DallasTemperature hotProbe(&hotWire);
SensirionI2cSht3x humiditySensor;

#ifdef OLED_SH1106
U8G2_SH1106_128X64_NONAME_F_HW_I2C display(
    U8G2_R0, U8X8_PIN_NONE, PIN_I2C_SCL, PIN_I2C_SDA);
#else
U8G2_SSD1306_128X64_NONAME_F_HW_I2C display(
    U8G2_R0, U8X8_PIN_NONE, PIN_I2C_SCL, PIN_I2C_SDA);
#endif

WebServer web(80);

struct Channel {
  const char* name;
  DallasTemperature* probe;
  DeviceAddress address{};
  bool conversionRequested = false;
  float current = NAN;
  float minimum = NAN;
  float maximum = NAN;
  bool valid = false;
  bool hasExtrema = false;
};

Channel channels[] = {
    {"AIR", &airProbe},
    {"COLD", &coldProbe},
    {"HOT", &hotProbe},
};
constexpr size_t CHANNEL_COUNT = sizeof(channels) / sizeof(channels[0]);

uint8_t screen = 0;  // 0: все каналы, 1..3: крупный вид одного канала.
bool conversionPending = false;
uint32_t conversionStartedAt = 0;
uint32_t lastDisplayAt = 0;
uint32_t lastDisplayProbeAt = 0;
bool displayConnected = false;
uint32_t lastWifiAttemptAt = 0;
bool webStarted = false;
LeakStatus leakStatus;
int32_t leakMillivolts = -1;
uint32_t lastLeakSampleAt = 0;
uint8_t humidityAddress = 0;
float roomHumidity = NAN;

bool rawButtonState = HIGH;
bool stableButtonState = HIGH;
bool longPressHandled = false;
uint32_t buttonChangedAt = 0;
uint32_t buttonPressedAt = 0;

String readingText(float value, bool valid) {
  return valid && isfinite(value) ? String(value, 1) : String("--.-");
}

String jsonNumber(float value, bool valid) {
  return valid && isfinite(value) ? String(value, 1) : String("null");
}

const char* leakStateCode() {
  switch (leakStatus.state) {
    case LeakState::Dry: return "dry";
    case LeakState::Wet: return "wet";
    case LeakState::Fault: return "fault";
    case LeakState::Checking: return "checking";
  }
  return "checking";
}

void reportLeakStatus() {
  Serial.printf("LEAK=%s ADC=%ld mV\n", leakStateCode(),
                static_cast<long>(leakMillivolts));
}

void sampleLeak() {
  lastLeakSampleAt = millis();
  // Между измерениями напряжение на электродах снято.
  digitalWrite(PIN_LEAK_DRIVE, HIGH);
  delay(LEAK_SETTLE_MS);

  int32_t total = 0;
  bool valid = true;
  for (uint8_t i = 0; i < LEAK_ADC_SAMPLES; ++i) {
    const int32_t value = analogReadMilliVolts(PIN_LEAK_SENSE);
    if (value < 0) {
      valid = false;
      break;
    }
    total += value;
  }
  digitalWrite(PIN_LEAK_DRIVE, LOW);

  leakMillivolts = valid ? total / LEAK_ADC_SAMPLES : -1;
  if (leakStatus.update(leakMillivolts)) reportLeakStatus();
}

void startConversion() {
  for (auto& channel : channels) {
    channel.conversionRequested = false;
    if (!channel.valid) {
      // Повторно ищем датчик после обрыва или позднего подключения.
      channel.probe->begin(channel.address, 1);
      if (channel.probe->getDeviceCount() != 1 ||
          channel.address[0] != DS18B20MODEL) {
        continue;
      }
      channel.probe->setResolution(channel.address, 12);
    }
    channel.conversionRequested =
        channel.probe->requestTemperaturesByAddress(channel.address).result;
  }
  conversionStartedAt = millis();
  conversionPending = true;
}

void sampleHumidity() {
  roomHumidity = NAN;
  for (const uint8_t address : {SHT30_I2C_ADDR_44, SHT30_I2C_ADDR_45}) {
    if (humidityAddress != 0 && address != humidityAddress) continue;

    humiditySensor.begin(Wire, address);
    float temperature = NAN;
    float humidity = NAN;
    const int16_t error = humiditySensor.measureSingleShot(
        REPEATABILITY_HIGH, false, temperature, humidity);
    if (error != 0 || !isfinite(humidity) || humidity < 0 || humidity > 100) {
      continue;
    }

    if (humidityAddress == 0) Serial.printf("SHT30 I2C: 0x%02X\n", address);
    humidityAddress = address;
    roomHumidity = humidity;
    return;
  }
  humidityAddress = 0;
}

void finishConversion() {
  for (auto& channel : channels) {
    const float reading = channel.conversionRequested
                              ? channel.probe->getTempC(channel.address)
                              : NAN;
    channel.valid = isfinite(reading) && reading >= -55.0f && reading <= 125.0f;
    if (channel.valid) {
      channel.current = reading;
      if (!channel.hasExtrema) {
        channel.minimum = reading;
        channel.maximum = reading;
        channel.hasExtrema = true;
      } else {
        if (reading < channel.minimum) channel.minimum = reading;
        if (reading > channel.maximum) channel.maximum = reading;
      }
    } else {
      channel.current = NAN;
    }
  }

  sampleHumidity();
  Serial.printf("AIR=%s COLD=%s HOT=%s\n",
                readingText(channels[0].current, channels[0].valid).c_str(),
                readingText(channels[1].current, channels[1].valid).c_str(),
                readingText(channels[2].current, channels[2].valid).c_str());
  Serial.printf("SHT30 RH=%s%%\n", readingText(roomHumidity, true).c_str());
  reportLeakStatus();

  conversionPending = false;
}

void resetExtrema() {
  for (auto& channel : channels) {
    channel.hasExtrema = channel.valid;
    channel.minimum = channel.valid ? channel.current : NAN;
    channel.maximum = channel.valid ? channel.current : NAN;
  }
  Serial.println("Минимумы и максимумы сброшены");
}

void handleButton(uint32_t now) {
  const bool reading = digitalRead(PIN_BUTTON);
  if (reading != rawButtonState) {
    rawButtonState = reading;
    buttonChangedAt = now;
  }
  if (now - buttonChangedAt < BUTTON_DEBOUNCE_MS ||
      reading == stableButtonState) {
    if (stableButtonState == LOW && !longPressHandled &&
        now - buttonPressedAt >= BUTTON_LONG_PRESS_MS) {
      resetExtrema();
      longPressHandled = true;
    }
    return;
  }

  stableButtonState = reading;
  if (reading == LOW) {
    buttonPressedAt = now;
    longPressHandled = false;
  } else if (!longPressHandled) {
    screen = (screen + 1) % (CHANNEL_COUNT + 1);
  }
}

void drawOverview() {
  display.setFont(u8g2_font_5x8_tf);
  display.drawStr(0, 8, "SENSOR");
  display.drawStr(31, 8, "NOW");
  display.drawStr(65, 8, "MIN");
  display.drawStr(98, 8, "MAX");
  display.drawStr(123, 8, WiFi.status() == WL_CONNECTED ? "+" : "-");

  for (size_t i = 0; i < CHANNEL_COUNT; ++i) {
    const Channel& channel = channels[i];
    const uint8_t y = 20 + 10 * i;
    display.drawStr(0, y, channel.name);
    display.drawStr(31, y,
                    readingText(channel.current, channel.valid).c_str());
    display.drawStr(65, y,
                    readingText(channel.minimum, channel.hasExtrema).c_str());
    display.drawStr(98, y,
                    readingText(channel.maximum, channel.hasExtrema).c_str());
  }
  const String humidity = readingText(roomHumidity, true) + "%";
  display.drawStr(0, 49, "RH");
  display.drawStr(31, 49, humidity.c_str());
}

void drawDetail(const Channel& channel) {
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, 10, channel.name);
  display.drawStr(87, 10, "deg C");
  display.setFont(u8g2_font_logisoso24_tn);
  display.drawStr(0, 35,
                  readingText(channel.current, channel.valid).c_str());
  display.setFont(u8g2_font_6x10_tf);
  display.drawStr(0, 47, "MIN");
  display.drawStr(28, 47,
                  readingText(channel.minimum, channel.hasExtrema).c_str());
  display.drawStr(70, 47, "MAX");
  display.drawStr(98, 47,
                  readingText(channel.maximum, channel.hasExtrema).c_str());
}

void drawLeakStatus() {
  const char* text = "WATER: CHECKING";
  switch (leakStatus.state) {
    case LeakState::Dry: text = "WATER: DRY"; break;
    case LeakState::Wet: text = "WATER: LEAK!"; break;
    case LeakState::Fault: text = "WATER: CHECK WIRE"; break;
    case LeakState::Checking: break;
  }

  display.setFont(u8g2_font_6x10_tf);
  if (leakStatus.state == LeakState::Wet || leakStatus.state == LeakState::Fault) {
    display.drawBox(0, 51, 128, 13);
    display.setDrawColor(0);
  }
  display.drawStr(2, 61, text);
  display.setDrawColor(1);
}

void drawDisplay() {
  display.clearBuffer();
  if (screen == 0) {
    drawOverview();
  } else {
    drawDetail(channels[screen - 1]);
  }
  drawLeakStatus();
  display.sendBuffer();
}

void findDisplay() {
  lastDisplayProbeAt = millis();
  for (const uint8_t address : {0x3C, 0x3D}) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() != 0) continue;

    display.setI2CAddress(address << 1);  // U8g2 ожидает сдвинутый адрес.
    display.setBusClock(100000);
    display.begin();
    displayConnected = true;
    Serial.printf("OLED I2C: 0x%02X\n", address);
    drawDisplay();
    return;
  }
}

String buildJson() {
  String json = "{\"uptime_ms\":" + String(millis()) + ",\"channels\":{";
  for (size_t i = 0; i < CHANNEL_COUNT; ++i) {
    const Channel& channel = channels[i];
    if (i) json += ',';
    json += '"';
    json += channel.name;
    json += "\":{\"valid\":";
    json += channel.valid ? "true" : "false";
    json += ",\"current\":" + jsonNumber(channel.current, channel.valid);
    json += ",\"min\":" +
            jsonNumber(channel.minimum, channel.hasExtrema);
    json += ",\"max\":" +
            jsonNumber(channel.maximum, channel.hasExtrema) + '}';
  }
  json += "},\"leak\":{\"state\":\"";
  json += leakStateCode();
  json += "\",\"voltage_mv\":";
  json += leakMillivolts >= 0 ? String(leakMillivolts) : String("null");
  json += "},\"humidity_rh\":";
  json += jsonNumber(roomHumidity, true);
  json += "}";
  return json;
}

void configureWeb() {
  web.on("/api/temperatures", HTTP_GET, []() {
    web.send(200, "application/json; charset=utf-8", buildJson());
  });
  web.on("/", HTTP_GET, []() {
    web.send(200, "text/html; charset=utf-8",
             "<!doctype html><html lang='ru'><meta charset='utf-8'>"
             "<meta name='viewport' content='width=device-width,initial-scale=1'>"
             "<title>Термометр системы отопления</title>"
             "<style>"
             "#leak{background:#D6DBE0;color:#172126;border-radius:8px;padding:8px}"
             "#leak.dry{background:#A9D2B2}#leak.wet{background:#E3ADAA;color:#70141b}"
             "#leak.fault{background:#E7C997}"
             "</style><body><h1>AIR / COLD / HOT</h1>"
             "<p id='leak' role='status'>Проверка датчика протечки…</p>"
             "<p id='humidity'>Влажность воздуха: —</p>"
             "<pre id='data'>Загрузка показаний…</pre>"
             "<script>"
             "const messages = {checking: 'Проверка датчика протечки…', dry: 'Датчик протечки: сухо',"
             "wet: 'Обнаружена протечка', fault: 'Проверьте щуп и кабель'};"
             "const leak = document.getElementById('leak');"
             "const humidity = document.getElementById('humidity');"
             "const formatHumidity = new Intl.NumberFormat('ru-RU', {minimumFractionDigits: 1,"
             "  maximumFractionDigits: 1});"
             "const readings = document.getElementById('data');"
             "async function refresh() {"
             "  try {"
             "    const response = await fetch('/api/temperatures', {cache: 'no-store'});"
             "    if (!response.ok) throw new Error(response.status);"
             "    const data = await response.json();"
             "    leak.className = data.leak.state;"
             "    leak.textContent = messages[data.leak.state];"
             "    humidity.textContent = 'Влажность воздуха: ' + (Number.isFinite(data.humidity_rh)"
             "      ? formatHumidity.format(data.humidity_rh) + ' %' : '—');"
             "    readings.textContent = JSON.stringify(data.channels, null, 2);"
             "  } catch {"
             "    leak.className = 'fault';"
             "    leak.textContent = 'Связь с прибором потеряна';"
             "    humidity.textContent = 'Влажность воздуха: —';"
             "    readings.textContent = 'Показания недоступны';"
             "  }"
             "  setTimeout(refresh, 2000);"
             "}"
             "refresh();</script></body></html>");
  });
}

void handleWiFi(uint32_t now) {
  if (WIFI_SSID[0] == '\0') return;
  if (WiFi.status() == WL_CONNECTED) {
    if (!webStarted) {
      web.begin();
      webStarted = true;
      Serial.print("Wi-Fi IP: ");
      Serial.println(WiFi.localIP());
    }
    web.handleClient();
  } else {
    if (webStarted) {
      web.stop();
      webStarted = false;
    }
    if (now - lastWifiAttemptAt >= WIFI_RETRY_MS) {
      lastWifiAttemptAt = now;
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_LEAK_DRIVE, OUTPUT);
  digitalWrite(PIN_LEAK_DRIVE, LOW);
  analogSetPinAttenuation(PIN_LEAK_SENSE, ADC_11db);
  sampleLeak();

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setClock(100000);
  findDisplay();
  if (!displayConnected) Serial.println("OLED I2C: не найден");

  for (auto& channel : channels) {
    channel.probe->setWaitForConversion(false);
    channel.probe->setAutoSaveScratchPad(false);
  }
  startConversion();

  configureWeb();
  if (WIFI_SSID[0] != '\0') {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastWifiAttemptAt = millis();
  }
}

void loop() {
  if (millis() - lastLeakSampleAt >= LEAK_SAMPLE_INTERVAL_MS) sampleLeak();

  const uint32_t now = millis();
  handleButton(now);

  if (conversionPending && now - conversionStartedAt >= CONVERSION_TIME_MS) {
    finishConversion();
  }
  if (!conversionPending && now - conversionStartedAt >= SAMPLE_INTERVAL_MS) {
    startConversion();
  }
  if (!displayConnected && millis() - lastDisplayProbeAt >= DISPLAY_RETRY_MS) {
    findDisplay();
  }
  if (displayConnected && now - lastDisplayAt >= DISPLAY_INTERVAL_MS) {
    lastDisplayAt = now;
    drawDisplay();
  }

  handleWiFi(now);
  delay(5);
}
