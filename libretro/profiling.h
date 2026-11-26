#pragma once

#include "jit_lifecycle.h"

#include <cstdio>
#include <vector>

namespace dsperate_adapter {

// Owns diagnostics for one published game. Workers must be quiescent at
// start/finish; frameComplete is called only after a successful core frame.
class ProfileSession {
public:
  void start(const char* perf_log) noexcept;
  bool active() const noexcept { return active_; }
  // Suspend collection while replacing an NDS after a failed state load.
  void pause() noexcept;
  void resume() noexcept;
  void frameComplete(double milliseconds) noexcept;
  void finish(std::FILE* out) noexcept;
private:
  bool active_ = false;
  std::vector<double> frame_ms_;
  JitEntryCounts jit_baseline_{};
};

} // namespace dsperate_adapter
