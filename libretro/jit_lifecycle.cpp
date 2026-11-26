#include "jit_lifecycle.h"

#include "core/nds.h"

#if DSPERATE_JIT
#include "core/cpu/jit/jit.h"
#endif

#include <utility>

namespace dsperate_adapter {

namespace {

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
    if (!hooks_.attach(*next, true, true)) {
      hooks_.detach(*next);
      error = "DSperate JIT attachment failed for ARM9 and ARM7";
      return false;
    }
  } catch (...) {
    try {
      hooks_.detach(*next);
    } catch (...) {
    }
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
    try {
      hooks_.detach(*nds_);
    } catch (...) {
    }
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
