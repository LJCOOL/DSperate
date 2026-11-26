#include "profiling.h"

namespace dsperate_adapter {

// The core profiler this session reported from is not carried on the upstream
// base, so a session never becomes active and every hook is a no-op.
void ProfileSession::start(const char*) noexcept { active_ = false; }
void ProfileSession::pause() noexcept {}
void ProfileSession::resume() noexcept {}
void ProfileSession::frameStart() noexcept {}
void ProfileSession::frameComplete(double) noexcept {}
void ProfileSession::finish(std::FILE*) noexcept {}
void ProfileSession::reportThread(std::FILE*) const {}

} // namespace dsperate_adapter
