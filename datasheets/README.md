# Даташиты

[Паспорт водосчётчика VALTEC VLF-R](VALTEC_VLF-R_passport.pdf). Схема импульсного выхода и вес импульса приведены в разделе 7. [Источник VALTEC](https://valtec.ru/document/technical/VLF-R.pdf).

| Файл | Компонент | Источник |
| --- | --- | --- |
| [`CB3S_Tuya.pdf`](CB3S_Tuya.pdf) | Радиомодуль Tuya CB3S | [Tuya](https://images.tuyacn.com/goat/pdf/1622620538126/CB3S%20Module%20Datasheet_Tuya%20Smart_Document.pdf) |
| [`DS18B20_Maxim_SparkFun_mirror.pdf`](DS18B20_Maxim_SparkFun_mirror.pdf) | Датчик температуры DS18B20, документ Maxim Integrated | [Копия у SparkFun](https://cdn.sparkfun.com/assets/4/a/8/8/8/DS18B20.pdf); [страница изготовителя](https://www.analog.com/en/products/DS18B20.html) |
| [`ESP32-C3_Espressif.pdf`](ESP32-C3_Espressif.pdf) | Контроллер ESP32-C3 | [Espressif](https://documentation.espressif.com/esp32-c3_datasheet_en.pdf) |
| [`ESP32-C3_Hardware_Design_Guidelines_Espressif.pdf`](ESP32-C3_Hardware_Design_Guidelines_Espressif.pdf) | Рекомендации по АЦП для датчика протечки | [Espressif](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32c3/schematic-checklist.html#adc) |
| [`ESP32-C3_SuperMini_pinout.pdf`](ESP32-C3_SuperMini_pinout.pdf) | Распиновка типовой платы Super Mini | [Руководство MakerGuides](https://www.makerguides.com/wp-content/uploads/2025/04/ESP32-C3-SuperMini-Manual.pdf) |
| [`SSD1306_Solomon_Systech_candidate.pdf`](SSD1306_Solomon_Systech_candidate.pdf) | Контроллер OLED SSD1306 | [Копия у Adafruit](https://cdn-shop.adafruit.com/datasheets/SSD1306.pdf) |
| [`SHT3x-DIS_Sensirion_candidate.pdf`](SHT3x-DIS_Sensirion_candidate.pdf) | Семейство SHT3x-DIS. Справочник по микросхеме SHT30 в модуле GY-SHT30-D | [Sensirion](https://sensirion.com/media/documents/213E6A3B/6B29480F/Sensirion_Datasheet_SHT3x-DIS_EN.pdf) |
| [`SHT3x_filter_membrane_Sensirion_candidate.pdf`](SHT3x_filter_membrane_Sensirion_candidate.pdf) | Мембранный вариант SHT3x | [Sensirion](https://sensirion.com/media/documents/9D103E42/6B294959/Sensirion_Datasheet_SHT3x_membrane_EN.pdf) |

Модель датчика на фотографиях старого термогигрометра пока не установлена. Контроллер четырёхконтактного OLED также не подтверждён. Прошивка поддерживает SSD1306 и SH1106.
