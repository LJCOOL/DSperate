#include <array>
#include <cassert>
#include <cstdint>

#include "compositor.h"
#include "input.h"

int main() {
  using namespace dsperate_adapter;

  std::array<std::uint32_t, kScreenWidth * kScreenHeight> top{};
  std::array<std::uint32_t, kScreenWidth * kScreenHeight> bottom{};
  std::array<std::uint32_t, kOutputWidth * kOutputHeight> output;
  top[0] = 0xFF112233;
  top[191 * 256] = 0xFF445566;
  top[1] = 0x00112233;
  bottom[0] = 0xFF778899;
  bottom[191 * 256 + 255] = 0xFF778899;
  composeFrame(top.data(), bottom.data(), output.data());
  assert(output[0] == 0xFF112233);
  assert(output[1] == 0xFF112233);
  assert(output[512] == 0xFF112233);
  assert(output[382 * 512] == 0xFF445566);
  assert(output[2] == 0xFF112233);
  assert(output[192 * 512 + 256] == 0xFF778899);
  assert(output[383 * 512 + 511] == 0xFF778899);
  assert(pointerCoordinate(-0x7fff, 255) == 0);
  assert(pointerCoordinate(0x7fff, 255) == 255);
  assert(pointerCoordinate(-0x7fff, 191) == 0);
  assert(pointerCoordinate(0x7fff, 191) == 191);
  assert(pointerCoordinate(-0x8000, 255) == 0);

  const std::uint16_t joypad =
      (1u << 8) | (1u << 3) | (1u << 10) | (1u << 13);
  const DsInput translated = translateInput({joypad, 0, 0x7fff, true});
  assert(translated.buttons == ((1u << 0) | (1u << 3) | (1u << 9)));
  assert(translated.x == 127);
  assert(translated.y == 191);
  assert(translated.down);
  assert(!translated.lid);
}
