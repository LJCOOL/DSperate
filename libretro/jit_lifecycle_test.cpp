#include "jit_lifecycle.h"

#include "core/nds.h"

#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

std::vector<std::string> events;
int attach_errno = 0;
bool fail_next_attach = false;
bool throw_on_attach = false;
bool throw_on_detach = false;
ds::NDS* tracked_nds = nullptr;
bool tracked_nds_destroyed = false;
bool detach_saw_live_nds = false;

} // namespace

void* operator new(std::size_t size) {
  if (void* pointer = std::malloc(size)) return pointer;
  throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
  void* pointer = nullptr;
  if (posix_memalign(&pointer, static_cast<std::size_t>(alignment), size) == 0) return pointer;
  throw std::bad_alloc();
}

void operator delete(void* pointer) noexcept {
  if (pointer == tracked_nds) tracked_nds_destroyed = true;
  std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept {
  ::operator delete(pointer);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
  ::operator delete(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
  ::operator delete(pointer);
}

namespace {

bool fakeAttach(ds::NDS& nds, bool arm9, bool arm7) {
  assert(arm9);
  assert(arm7);
  events.emplace_back("attach");
  tracked_nds = &nds;
  tracked_nds_destroyed = false;
  if (throw_on_attach) throw std::runtime_error("attach failed");
  if (fail_next_attach) {
    fail_next_attach = false;
    if (attach_errno != 0) errno = attach_errno;
    return false;
  }
  return true;
}

void fakeDetach(ds::NDS& nds) {
  events.emplace_back("detach");
  assert(&nds == tracked_nds);
  detach_saw_live_nds = !tracked_nds_destroyed;
  if (throw_on_detach) throw std::runtime_error("detach failed");
}

dsperate_adapter::JitHooks fakeHooks() {
  return {true, fakeAttach, fakeDetach};
}

void abortOnTerminate() noexcept {
  std::abort();
}

void failedAttachmentDetachesBeforeDestruction() {
  events.clear();
  fail_next_attach = true;
  tracked_nds = nullptr;
  tracked_nds_destroyed = false;
  std::string error;

  dsperate_adapter::JitNdsOwner owner(fakeHooks());
  assert(!owner.publish(std::make_unique<ds::NDS>(), error));
  assert(owner.get() == nullptr);
  assert(!owner);
  assert(!owner.jitAttached());
  assert(error == "DSperate JIT attachment failed for ARM9 and ARM7");
  assert(events == std::vector<std::string>({"attach", "detach"}));
}

void failedAttachmentReportsMappingError() {
  events.clear();
  fail_next_attach = true;
  attach_errno = ENOMEM;
  std::string error;
  dsperate_adapter::JitNdsOwner owner(fakeHooks());
  assert(!owner.publish(std::make_unique<ds::NDS>(), error));
  assert(error.find("errno=" + std::to_string(ENOMEM)) != std::string::npos);
  assert(error.find("mmap") != std::string::npos);
  assert(!owner);
  attach_errno = 0;
}

void replacementDetachesBeforeNextAttachment() {
  events.clear();
  tracked_nds = nullptr;
  tracked_nds_destroyed = false;
  std::string error;

  dsperate_adapter::JitNdsOwner owner(fakeHooks());
  assert(owner.publish(std::make_unique<ds::NDS>(), error));
  assert(owner);
  assert(owner.jitAttached());
  assert(owner.publish(std::make_unique<ds::NDS>(), error));
  assert(owner);
  assert(events == std::vector<std::string>({"attach", "detach", "attach"}));

  owner.reset();
  assert(!owner);
  assert(!owner.jitAttached());
  assert(events == std::vector<std::string>({"attach", "detach", "attach", "detach"}));
}

void destructorDetachesWhileNdsIsAlive() {
  events.clear();
  tracked_nds = nullptr;
  tracked_nds_destroyed = false;
  detach_saw_live_nds = false;
  std::string error;

  {
    dsperate_adapter::JitNdsOwner owner(fakeHooks());
    assert(owner.publish(std::make_unique<ds::NDS>(), error));
  }

  assert(detach_saw_live_nds);
  assert(tracked_nds_destroyed);
}

void throwingAttachDetachesBeforeRethrow() {
  events.clear();
  fail_next_attach = false;
  throw_on_attach = true;
  throw_on_detach = false;
  tracked_nds = nullptr;
  tracked_nds_destroyed = false;
  std::string error;
  bool threw = false;

  {
    dsperate_adapter::JitNdsOwner owner(fakeHooks());
    try {
      owner.publish(std::make_unique<ds::NDS>(), error);
    } catch (const std::runtime_error&) {
      threw = true;
    }
    assert(owner.get() == nullptr);
  }

  assert(threw);
  assert(events == std::vector<std::string>({"attach", "detach"}));
  throw_on_attach = false;
}

void detachFailureTerminatesBeforeDestruction() {
  const pid_t child = fork();
  assert(child >= 0);
  if (child == 0) {
    std::set_terminate(abortOnTerminate);
    events.clear();
    fail_next_attach = false;
    throw_on_attach = false;
    throw_on_detach = true;
    tracked_nds = nullptr;
    tracked_nds_destroyed = false;
    std::string error;
    dsperate_adapter::JitNdsOwner owner(fakeHooks());
    assert(owner.publish(std::make_unique<ds::NDS>(), error));
    owner.reset();
    _exit(0);
  }

  int status = 0;
  assert(waitpid(child, &status, 0) == child);
  assert(WIFSIGNALED(status));
  assert(WTERMSIG(status) == SIGABRT);
}

void entryCountsUseSaturatingDeltas() {
  const dsperate_adapter::JitEntryCounts before{10, 20};
  const dsperate_adapter::JitEntryCounts after{35, 80};
  const dsperate_adapter::JitEntryCounts delta = after - before;
  assert(delta.arm9 == 25);
  assert(delta.arm7 == 60);

  const dsperate_adapter::JitEntryCounts reset{3, 4};
  const dsperate_adapter::JitEntryCounts prior{9, 2};
  const dsperate_adapter::JitEntryCounts reset_delta = reset - prior;
  assert(reset_delta.arm9 == 0);
  assert(reset_delta.arm7 == 2);
}

void benchmarkWindowUsesSessionRelativeFrames() {
  dsperate_adapter::JitBenchmarkWindow window;
  for (std::uint64_t frame = 1; frame < dsperate_adapter::JitBenchmarkWindow::warmup_frames; ++frame) {
    assert(window.recordFrame() == dsperate_adapter::BenchmarkWindowEvent::none);
  }
  assert(window.recordFrame() == dsperate_adapter::BenchmarkWindowEvent::warmup_complete);
  assert(window.frameCount() == dsperate_adapter::JitBenchmarkWindow::warmup_frames);

  // A restored NDS state may carry any absolute core frame count; this window
  // remains anchored to the session's own retro_run calls.
  for (std::uint64_t frame = 1; frame < dsperate_adapter::JitBenchmarkWindow::measured_frames; ++frame) {
    assert(window.recordFrame() == dsperate_adapter::BenchmarkWindowEvent::none);
  }
  assert(window.recordFrame() == dsperate_adapter::BenchmarkWindowEvent::complete);
  assert(window.frameCount() == dsperate_adapter::JitBenchmarkWindow::warmup_frames +
                                 dsperate_adapter::JitBenchmarkWindow::measured_frames);
  assert(window.recordFrame() == dsperate_adapter::BenchmarkWindowEvent::none);
}

} // namespace

int main() {
  failedAttachmentDetachesBeforeDestruction();
  failedAttachmentReportsMappingError();
  replacementDetachesBeforeNextAttachment();
  destructorDetachesWhileNdsIsAlive();
  throwingAttachDetachesBeforeRethrow();
  detachFailureTerminatesBeforeDestruction();
  entryCountsUseSaturatingDeltas();
  benchmarkWindowUsesSessionRelativeFrames();
}
