#pragma once

#include "jit_lifecycle.h"

#include <cstdio>
#include <vector>

namespace dsperate_adapter {

// Owns diagnostics for one published game. Workers must be quiescent at
// start/finish; frameComplete is called only after a successful core frame.
class ProfileSession {
public:
  // Per frame: wall ms, ms off CPU, involuntary and voluntary switches, minor faults.
  struct ThreadSample { double cpu_ms = 0; long invol = 0, vol = 0, faults = 0; };
  struct FrameThread { double wall_ms, off_ms; long invol, vol, faults; };
  void start(const char* perf_log) noexcept;
  bool active() const noexcept { return active_; }
  // Suspend collection while replacing an NDS after a failed state load.
  void pause() noexcept;
  void resume() noexcept;
  // Samples this thread's CPU time and scheduler counters before a core frame.
  void frameStart() noexcept;
  void frameComplete(double milliseconds) noexcept;
  void finish(std::FILE* out) noexcept;
private:
  bool active_ = false;
  std::vector<double> frame_ms_;
  ThreadSample start_{};
  bool started_ = false;
  std::vector<FrameThread> frame_thread_;
  void reportThread(std::FILE* out) const;
  JitEntryCounts jit_baseline_{};
};

} // namespace dsperate_adapter
