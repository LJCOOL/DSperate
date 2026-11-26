#include "jit_lifecycle.h"

#include "core/nds.h"

#include <cassert>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

std::vector<std::string> events;
bool fail_next_attach = false;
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
  if (fail_next_attach) {
    fail_next_attach = false;
    return false;
  }
  return true;
}

void fakeDetach(ds::NDS& nds) {
  events.emplace_back("detach");
  assert(&nds == tracked_nds);
  detach_saw_live_nds = !tracked_nds_destroyed;
}

dsperate_adapter::JitHooks fakeHooks() {
  return {true, fakeAttach, fakeDetach};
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

} // namespace

int main() {
  failedAttachmentDetachesBeforeDestruction();
  replacementDetachesBeforeNextAttachment();
  destructorDetachesWhileNdsIsAlive();
}
