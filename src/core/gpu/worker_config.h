// SPDX-License-Identifier: GPL-3.0-or-later
// DSperate - Nintendo DS emulator. Copyright (C) 2026 DSperate contributors.
#pragma once

#include "core/types.h"

#ifndef DSPERATE_R3D_THREADS_DEFAULT
#define DSPERATE_R3D_THREADS_DEFAULT 1
#endif
#ifndef DSPERATE_2D_THREAD_DEFAULT
#define DSPERATE_2D_THREAD_DEFAULT 1
#endif
static_assert(DSPERATE_R3D_THREADS_DEFAULT >= 0 && DSPERATE_R3D_THREADS_DEFAULT <= 3);
static_assert(DSPERATE_2D_THREAD_DEFAULT >= 0 && DSPERATE_2D_THREAD_DEFAULT <= 1);

namespace ds::gpu {

struct WorkerSetting {
  u32 value;
  bool overridden;
  bool valid;
};

struct WorkerConfig {
  WorkerSetting r3d_threads;
  WorkerSetting thread_2d;
  WorkerSetting r3d_bins;
};

WorkerSetting parse_worker_setting(const char* text, u32 fallback, u32 maximum);
WorkerSetting parse_raster_bins(const char* text);
const WorkerConfig& worker_config();

} // namespace ds::gpu
