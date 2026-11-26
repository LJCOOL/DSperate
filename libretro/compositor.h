#ifndef DSPERATE_COMPOSITOR_H
#define DSPERATE_COMPOSITOR_H

#include <cstddef>
#include <cstdint>

namespace dsperate_adapter {

constexpr std::size_t kScreenWidth = 256;
constexpr std::size_t kScreenHeight = 192;
constexpr std::size_t kOutputWidth = 512;
constexpr std::size_t kOutputHeight = 384;

void composeFrame(const std::uint32_t* top,
                  const std::uint32_t* bottom,
                  std::uint32_t* output);

}

#endif
