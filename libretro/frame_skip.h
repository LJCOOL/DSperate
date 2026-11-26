#pragma once

namespace dsperate_adapter {

struct FrameSkipDecision {
  bool request_next_frame_skip;
  bool present_current_frame;
};

struct FrameSkipStats {
  unsigned long long requested;
  unsigned long long accepted;
  unsigned long long refused;
  unsigned long long recovery_withheld;
};

void resetFrameSkip() noexcept;
FrameSkipDecision advance(bool frontend_video_enabled,
                          unsigned display_period,
                          bool core_accepted_current_skip) noexcept;
FrameSkipStats frameSkipStats() noexcept;

}
