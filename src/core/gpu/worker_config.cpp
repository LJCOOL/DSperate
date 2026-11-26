// SPDX-License-Identifier: GPL-3.0-or-later
// DSperate - Nintendo DS emulator. Copyright (C) 2026 DSperate contributors.
#include "core/gpu/worker_config.h"

#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace ds::gpu {

WorkerSetting parse_worker_setting(const char* text, u32 fallback, u32 maximum) {
  if (text == nullptr) return {fallback, false, true};

  const char* end = text;
  while (*end != '\0') ++end;
  if (end == text || *text < '0' || *text > '9') return {fallback, true, false};

  u32 value = 0;
  const auto parsed = std::from_chars(text, end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end || value > maximum) return {fallback, true, false};
  return {value, true, true};
}

WorkerSetting parse_raster_bins(const char* text) {
  auto setting = parse_worker_setting(text, 8, 32);
  if (setting.value == 0) return {8, true, false};
  return setting;
}

const WorkerConfig& worker_config() {
  static const WorkerConfig config = [] {
    WorkerConfig result{
        parse_worker_setting(std::getenv("DS_R3D_THREADS"), DSPERATE_R3D_THREADS_DEFAULT, 3),
        parse_worker_setting(std::getenv("DS_2D_THREAD"), DSPERATE_2D_THREAD_DEFAULT, 1),
        parse_raster_bins(std::getenv("DS_R3D_BINS")),
    };
    if (result.r3d_threads.overridden && !result.r3d_threads.valid)
      std::fprintf(stderr, "DSperate: invalid DS_R3D_THREADS; using %u\n", result.r3d_threads.value);
    if (result.thread_2d.overridden && !result.thread_2d.valid)
      std::fprintf(stderr, "DSperate: invalid DS_2D_THREAD; using %u\n", result.thread_2d.value);
    if (result.r3d_bins.overridden && !result.r3d_bins.valid)
      std::fprintf(stderr, "DSperate: invalid DS_R3D_BINS; using %u\n", result.r3d_bins.value);
    return result;
  }();
  return config;
}

} // namespace ds::gpu
