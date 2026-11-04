#include "profiling.h"

#include "core/cpu/jit/jit.h"
#include "core/profile.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <sys/resource.h>

namespace dsperate_adapter {

namespace {
ProfileSession::ThreadSample sampleThread() noexcept {
  ProfileSession::ThreadSample sample;
  timespec ts{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0)
    sample.cpu_ms = static_cast<double>(ts.tv_sec) * 1e3 + static_cast<double>(ts.tv_nsec) / 1e6;
#ifdef RUSAGE_THREAD
  rusage usage{};
  if (getrusage(RUSAGE_THREAD, &usage) == 0) {
    sample.invol = usage.ru_nivcsw;
    sample.vol = usage.ru_nvcsw;
    sample.faults = usage.ru_minflt + usage.ru_majflt;
  }
#endif
  return sample;
}
} // namespace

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

void ProfileSession::frameStart() noexcept {
  started_ = active_ && ds::prof::enabled;
  if (started_) start_ = sampleThread();
#if DSPERATE_JIT
  if (started_) ds::jit::sample_arm();
#endif
}

void ProfileSession::frameComplete(double milliseconds) noexcept {
  if (!active_ || !ds::prof::enabled) return;
  try {
    ds::prof::frame_mark();
    frame_ms_.push_back(milliseconds);
    if (started_) {
      const ThreadSample end = sampleThread();
      frame_thread_.push_back({milliseconds, std::max(0.0, milliseconds - (end.cpu_ms - start_.cpu_ms)),
          end.invol - start_.invol, end.vol - start_.vol, end.faults - start_.faults});
      started_ = false;
    }
  } catch (...) {
    // Losing diagnostics must not stop a game.
    active_ = false;
    ds::prof::set_level(nullptr);
    try { ds::prof::reset(); } catch (...) {}
    std::vector<double>().swap(frame_ms_);
    std::vector<FrameThread>().swap(frame_thread_);
    std::fprintf(stderr, "[profile] DS frame collection failed; profiling disabled\n");
  }
}

void ProfileSession::reportThread(std::FILE* out) const {
  if (frame_thread_.empty()) return;
  std::vector<FrameThread> frames = frame_thread_;
  double off = 0;
  long invol = 0, vol = 0, faults = 0;
  for (const FrameThread& f : frames) { off += f.off_ms; invol += f.invol; vol += f.vol; faults += f.faults; }
  const double n = static_cast<double>(frames.size());
  std::fprintf(out, "ds_thread: frames=%zu off_cpu_ms_mean=%.3f invol_mean=%.2f vol_mean=%.2f faults_mean=%.2f\n",
      frames.size(), off / n, static_cast<double>(invol) / n, static_cast<double>(vol) / n, static_cast<double>(faults) / n);
  std::sort(frames.begin(), frames.end(), [](const FrameThread& a, const FrameThread& b) { return a.wall_ms > b.wall_ms; });
  for (std::size_t i = 0; i < frames.size() && i < 12; ++i)
    std::fprintf(out, "ds_thread_slow: wall_ms=%.3f off_cpu_ms=%.3f invol=%ld vol=%ld faults=%ld\n",
        frames[i].wall_ms, frames[i].off_ms, frames[i].invol, frames[i].vol, frames[i].faults);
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
#if DSPERATE_JIT
    ds::jit::churn_report(out);
    ds::jit::sample_report(out);
#endif
    reportThread(out);
  } catch (...) {
    std::fprintf(out, "[profile] DS report failed\n");
  }
  ds::prof::set_level(nullptr);
  try { ds::prof::reset(); } catch (...) {}
  std::vector<double>().swap(frame_ms_);
  std::vector<FrameThread>().swap(frame_thread_);
}

} // namespace dsperate_adapter
