#include "input.h"

#include <algorithm>

namespace dsperate_adapter {
namespace {

constexpr std::uint16_t joypadBit(unsigned id) {
  return static_cast<std::uint16_t>(1u << id);
}

}

std::uint8_t pointerCoordinate(std::int16_t value, std::uint8_t max) {
  const std::int32_t clamped = std::clamp<std::int32_t>(value, -0x7fff, 0x7fff);
  const std::int32_t scaled = (clamped + 0x7fff) * max;
  return static_cast<std::uint8_t>((scaled + 0x7ffe) / 0xfffe);
}

DsInput translateInput(const InputSnapshot& input) {
  std::uint16_t buttons = 0;
  constexpr unsigned kButtonCount = 12;
  constexpr unsigned kRetroPadIds[kButtonCount] = {
      8, 0, 2, 3, 7, 6, 4, 5, 11, 10, 9, 1,
  };

  for (unsigned button = 0; button < kButtonCount; ++button) {
    if (input.joypad & joypadBit(kRetroPadIds[button])) {
      buttons |= joypadBit(button);
    }
  }

  return {
      buttons,
      pointerCoordinate(input.pointer_x, 255),
      pointerCoordinate(input.pointer_y, 191),
      input.pointer_pressed,
      false,
  };
}

}
