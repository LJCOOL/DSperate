#ifndef DSPERATE_INPUT_H
#define DSPERATE_INPUT_H

#include <cstdint>

namespace dsperate_adapter {

struct InputSnapshot {
  std::uint16_t joypad;
  std::int16_t pointer_x;
  std::int16_t pointer_y;
  bool pointer_pressed;
};

struct DsInput {
  std::uint16_t buttons;
  std::uint8_t x;
  std::uint8_t y;
  bool down;
  bool lid;
};

std::uint8_t pointerCoordinate(std::int16_t value, std::uint8_t max);
DsInput translateInput(const InputSnapshot& input);

}

#endif
