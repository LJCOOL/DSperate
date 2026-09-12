#include "compositor.h"

namespace dsperate_adapter {

void composeFrame(const std::uint32_t* top,
                  const std::uint32_t* bottom,
                  std::uint32_t* output) {
  for (std::size_t y = 0; y < kScreenHeight; ++y) {
    for (std::size_t x = 0; x < kScreenWidth; ++x) {
      const std::uint32_t pixel = top[y * kScreenWidth + x] | 0xff000000u;
      const std::size_t row = y * 2;
      const std::size_t col = x * 2;
      output[row * kOutputWidth + col] = pixel;
      output[row * kOutputWidth + col + 1] = pixel;
      output[(row + 1) * kOutputWidth + col] = pixel;
      output[(row + 1) * kOutputWidth + col + 1] = pixel;
    }
  }

  for (std::size_t y = 0; y < kScreenHeight; ++y) {
    for (std::size_t x = 0; x < kScreenWidth; ++x) {
      output[(kScreenHeight + y) * kOutputWidth + kScreenWidth + x] =
          bottom[y * kScreenWidth + x] | 0xff000000u;
    }
  }
}

}
