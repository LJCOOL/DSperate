#pragma once

#include <memory>
#include <string>
#include <cstdint>

namespace ds {
struct NDS;
}

namespace dsperate_adapter {

struct JitHooks {
  bool enabled;
  bool (*attach)(ds::NDS&, bool, bool);
  void (*detach)(ds::NDS&);
};

JitHooks productionJitHooks();

struct JitEntryCounts {
  std::uint64_t arm9;
  std::uint64_t arm7;
};

JitEntryCounts operator-(JitEntryCounts after, JitEntryCounts before) noexcept;
JitEntryCounts jitEntryCounts() noexcept;

enum class BenchmarkWindowEvent {
  none,
  warmup_complete,
  complete,
};

class JitBenchmarkWindow {
public:
  static constexpr std::uint64_t warmup_frames = 600;
  static constexpr std::uint64_t measured_frames = 1800;

  BenchmarkWindowEvent recordFrame() noexcept;
  std::uint64_t frameCount() const noexcept;

private:
  std::uint64_t frame_count_ = 0;
};

class JitNdsOwner {
public:
  explicit JitNdsOwner(JitHooks hooks = productionJitHooks());
  ~JitNdsOwner();
  JitNdsOwner(const JitNdsOwner&) = delete;
  JitNdsOwner& operator=(const JitNdsOwner&) = delete;
  bool publish(std::unique_ptr<ds::NDS> next, std::string& error);
  void reset() noexcept;
  ds::NDS* get() const noexcept;
  ds::NDS* operator->() const noexcept;
  explicit operator bool() const noexcept;
  bool jitAttached() const noexcept;

private:
  JitHooks hooks_;
  std::unique_ptr<ds::NDS> nds_;
  bool attached_ = false;
};

} // namespace dsperate_adapter
