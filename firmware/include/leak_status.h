#pragma once

#include <stdint.h>

enum class LeakState : uint8_t {
  Checking,
  Dry,
  Wet,
  Fault,
};

struct LeakStatus {
  LeakState state = LeakState::Checking;

  constexpr bool update(int32_t millivolts) {
    // Сухой щуп с двумя резисторами 100 кОм даёт около 1650 мВ.
    const int32_t openThreshold = state == LeakState::Fault ? 2100 : 2250;
    const int32_t wetThreshold = state == LeakState::Wet ? 1400 : 1200;

    LeakState measured = LeakState::Dry;
    if (millivolts < 0 || millivolts >= openThreshold) {
      measured = LeakState::Fault;
    } else if (millivolts <= wetThreshold) {
      measured = LeakState::Wet;
    }

    // Для смены состояния нужны два последовательных измерения.
    const bool confirmed = measured == pending;
    pending = measured;
    if (!confirmed || state == measured) return false;

    state = measured;
    return true;
  }

 private:
  LeakState pending = LeakState::Checking;
};
