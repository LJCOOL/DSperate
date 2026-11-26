#include "frame_skip.h"

#include <algorithm>

namespace dsperate_adapter {

namespace {

struct Controller {
  unsigned period = 1;
  unsigned skip_frames = 0;
  unsigned recovery_frames = 0;
  bool request_pending = false;
  FrameSkipStats stats{};
};

Controller controller;

unsigned clampPeriod(unsigned period) noexcept {
  return std::clamp(period, 1u, 4u);
}

}

void resetFrameSkip() noexcept {
  controller = Controller{};
}

FrameSkipDecision advance(bool frontend_video_enabled,
                          unsigned display_period,
                          bool core_accepted_current_skip) noexcept {
  if (controller.skip_frames == 0 && controller.recovery_frames == 0 && !controller.request_pending) {
    controller.period = clampPeriod(display_period);
  }

  bool present = true;
  bool recovering = false;
  if (core_accepted_current_skip) {
    ++controller.stats.accepted;
    controller.request_pending = false;
    controller.skip_frames = std::min(controller.skip_frames + 1, controller.period);
    present = false;
    if (controller.skip_frames == controller.period) {
      controller.skip_frames = 0;
      controller.recovery_frames = controller.period;
    }
  } else if ((controller.request_pending || controller.skip_frames != 0) && frontend_video_enabled) {
    controller.request_pending = false;
    if (controller.skip_frames != 0) {
      recovering = true;
      controller.recovery_frames = controller.period - 1;
      present = controller.recovery_frames == 0;
      if (!present) ++controller.stats.recovery_withheld;
    }
    controller.skip_frames = 0;
  } else if (controller.request_pending) {
    recovering = true;
    ++controller.stats.refused;
    controller.request_pending = false;
    controller.skip_frames = 0;
    controller.recovery_frames = controller.period > 0 ? controller.period - 1 : 0;
    present = controller.recovery_frames == 0;
    if (!present) ++controller.stats.recovery_withheld;
  } else if (controller.recovery_frames != 0) {
    recovering = true;
    present = controller.recovery_frames == 1;
    if (!present) ++controller.stats.recovery_withheld;
    --controller.recovery_frames;
  }

  // Do not schedule another skipped frame from the final recovery frame.
  // With alternating frontend skips that would always skip the visible phase.
  bool request = false;
  if (!frontend_video_enabled && controller.skip_frames != 0) {
    request = true;
  } else if (!recovering && !frontend_video_enabled && controller.skip_frames == 0 && controller.recovery_frames == 0) {
    request = true;
  }

  if (request) {
    controller.request_pending = true;
    ++controller.stats.requested;
  }
  return {request, present};
}

FrameSkipStats frameSkipStats() noexcept {
  return controller.stats;
}

}
