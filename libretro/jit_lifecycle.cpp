#include "jit_lifecycle.h"

#include "core/nds.h"

#if DSPERATE_JIT
#include "core/cpu/jit/jit.h"
#endif

#include <exception>
#include <cerrno>
#include <cstring>
#include <utility>

namespace dsperate_adapter {

namespace {

void detachOrTerminate(const JitHooks& hooks, ds::NDS& nds) noexcept {
  try {
    hooks.detach(nds);
  } catch (...) {
    std::terminate();
  }
}

#if DSPERATE_JIT

bool attachProductionJit(ds::NDS& nds, bool arm9, bool arm7) {
  return ds::jit::attach(nds, arm9, arm7);
}

void detachProductionJit(ds::NDS& nds) {
  ds::jit::detach(nds);
}

#else

bool attachProductionJit(ds::NDS&, bool, bool) {
  return true;
}

void detachProductionJit(ds::NDS&) {}

#endif

} // namespace

JitEntryCounts operator-(JitEntryCounts after, JitEntryCounts before) noexcept {
  return {
      after.arm9 >= before.arm9 ? after.arm9 - before.arm9 : 0,
      after.arm7 >= before.arm7 ? after.arm7 - before.arm7 : 0,
  };
}

JitEntryCounts jitEntryCounts() noexcept {
#if DSPERATE_JIT
  const ds::jit::Stats& stats = ds::jit::stats();
  // Upstream counts entries for both CPUs together; the total is reported as arm9.
  return {stats.entries, 0};
#else
  return {0, 0};
#endif
}

BenchmarkWindowEvent JitBenchmarkWindow::recordFrame() noexcept {
  if (frame_count_ >= warmup_frames + measured_frames) return BenchmarkWindowEvent::none;
  ++frame_count_;
  if (frame_count_ == warmup_frames) return BenchmarkWindowEvent::warmup_complete;
  if (frame_count_ == warmup_frames + measured_frames) return BenchmarkWindowEvent::complete;
  return BenchmarkWindowEvent::none;
}

std::uint64_t JitBenchmarkWindow::frameCount() const noexcept {
  return frame_count_;
}

JitHooks productionJitHooks() {
#if DSPERATE_JIT
  return {true, attachProductionJit, detachProductionJit};
#else
  return {false, attachProductionJit, detachProductionJit};
#endif
}

JitNdsOwner::JitNdsOwner(JitHooks hooks) : hooks_(hooks) {}

JitNdsOwner::~JitNdsOwner() {
  reset();
}

bool JitNdsOwner::publish(std::unique_ptr<ds::NDS> next, std::string& error) {
  reset();
  if (next == nullptr) {
    error = "DSperate JIT attachment failed for ARM9 and ARM7";
    return false;
  }

  try {
    errno = 0;
    if (!hooks_.attach(*next, true, true)) {
      const int attach_errno = errno;
      detachOrTerminate(hooks_, *next);
      error = "DSperate JIT attachment failed for ARM9 and ARM7";
      if (attach_errno != 0) {
        error += ": code arena mmap failed (errno=" + std::to_string(attach_errno) +
                 ": " + std::strerror(attach_errno) + ")";
      }
      return false;
    }
  } catch (...) {
    detachOrTerminate(hooks_, *next);
    throw;
  }

  nds_ = std::move(next);
  attached_ = hooks_.enabled;
  return true;
}

void JitNdsOwner::reset() noexcept {
  if (nds_ == nullptr) {
    attached_ = false;
    return;
  }

  if (attached_) {
    detachOrTerminate(hooks_, *nds_);
  }
  attached_ = false;
  nds_.reset();
}

ds::NDS* JitNdsOwner::get() const noexcept {
  return nds_.get();
}

ds::NDS* JitNdsOwner::operator->() const noexcept {
  return nds_.get();
}

JitNdsOwner::operator bool() const noexcept {
  return nds_ != nullptr;
}

bool JitNdsOwner::jitAttached() const noexcept {
  return attached_;
}

} // namespace dsperate_adapter
