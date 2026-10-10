#include "profiling.h"

#include "core/profile.h"

#include <cstring>

namespace dsperate_adapter {

void ProfileSession::start(const char* perf_log) noexcept {
  if (active_) return;
  ds::prof::set_level(nullptr);
  if (perf_log == nullptr || std::strcmp(perf_log, "1") != 0) return;
  try {
    ds::prof::reset();
    frame_ms_.clear();
    // Register the emulation thread before any rendering worker records time.
    ds::prof::detail::get();
    jit_baseline_ = jitEntryCounts();
    ds::prof::set_level("1");
    active_ = true;
  } catch (...) {
    ds::prof::set_level(nullptr);
  }
}

void ProfileSession::pause() noexcept {
  if (active_) ds::prof::set_level(nullptr);
}

void ProfileSession::resume() noexcept {
  if (active_) ds::prof::set_level("1");
}

void ProfileSession::frameComplete(double milliseconds) noexcept {
  if (!active_ || !ds::prof::enabled) return;
  try {
    ds::prof::frame_mark();
    frame_ms_.push_back(milliseconds);
  } catch (...) {
    // Losing diagnostics must not stop a game.
    active_ = false;
    ds::prof::set_level(nullptr);
    try { ds::prof::reset(); } catch (...) {}
    std::vector<double>().swap(frame_ms_);
    std::fprintf(stderr, "[profile] DS frame collection failed; profiling disabled\n");
  }
}

void ProfileSession::finish(std::FILE* out) noexcept {
  if (!active_) return;
  active_ = false;
  ds::prof::set_level("1");
  try {
    std::fprintf(out, "ds_profile: frames=%zu\n", frame_ms_.size());
    ds::prof::report(out);
    ds::prof::deduct_probe_overhead(frame_ms_, nullptr);
    ds::prof::frame_breakdown(frame_ms_, out);
    const JitEntryCounts delta = jitEntryCounts() - jit_baseline_;
    std::fprintf(out, "ds_profile_jit: arm9_entries=%llu arm7_entries=%llu\n",
        static_cast<unsigned long long>(delta.arm9),
        static_cast<unsigned long long>(delta.arm7));
  } catch (...) {
    std::fprintf(out, "[profile] DS report failed\n");
  }
  ds::prof::set_level(nullptr);
  try { ds::prof::reset(); } catch (...) {}
  std::vector<double>().swap(frame_ms_);
}

} // namespace dsperate_adapter
