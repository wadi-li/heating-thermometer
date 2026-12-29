#pragma once

#include <stdint.h>

constexpr uint32_t LITERS_PER_PULSE = 10;

struct WaterPulses {
  uint64_t count = 0;
  int64_t lastUs = 0;
  int64_t periodUs = 0;

  constexpr void onClosure(int64_t nowUs) {
    const int64_t interval = nowUs - lastUs;
    if (lastUs != 0 && interval < 50000) return;
    ++count;
    if (lastUs != 0) periodUs = interval;
    lastUs = nowUs;
  }

  constexpr uint64_t liters() const { return count * LITERS_PER_PULSE; }

  // Отрицательное значение означает, что свежей оценки пока нет.
  constexpr float flow(int64_t nowUs) const {
    if (periodUs <= 0) return -1;
    const int64_t timeoutUs = periodUs > 15000000 ? 2 * periodUs : 30000000;
    if (nowUs - lastUs >= timeoutUs) return -1;
    return (60000000.0f * LITERS_PER_PULSE) / periodUs;
  }
};
