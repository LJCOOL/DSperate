#include "frame_skip.h"

#include <cassert>

namespace {

void testPeriods() {
  for (unsigned period = 1; period <= 4; ++period) {
    dsperate_adapter::resetFrameSkip();
    auto decision = dsperate_adapter::advance(false, period, false);
    assert(decision.request_next_frame_skip && decision.present_current_frame);
    for (unsigned frame = 0; frame < period; ++frame) {
      decision = dsperate_adapter::advance(false, period, true);
      assert(!decision.present_current_frame);
      if (frame + 1 < period) assert(decision.request_next_frame_skip);
    }
    for (unsigned frame = 0; frame < period; ++frame) {
      decision = dsperate_adapter::advance(false, period, false);
      assert(decision.present_current_frame == (frame + 1 == period));
      assert(!decision.request_next_frame_skip);
    }
    assert(dsperate_adapter::advance(false, period, false).request_next_frame_skip);
    const auto stats = dsperate_adapter::frameSkipStats();
    assert(stats.accepted == period);
    assert(stats.recovery_withheld == period - 1);
  }
}

void testPeriodHeldAcrossBlock() {
  dsperate_adapter::resetFrameSkip();
  assert(dsperate_adapter::advance(false, 4, false).request_next_frame_skip);
  for (unsigned frame = 0; frame < 4; ++frame) {
    const auto decision = dsperate_adapter::advance(false, 1, true);
    assert(!decision.present_current_frame);
  }
  auto decision = dsperate_adapter::advance(false, 1, false);
  assert(!decision.present_current_frame);
  decision = dsperate_adapter::advance(false, 1, false);
  decision = dsperate_adapter::advance(false, 1, false);
  decision = dsperate_adapter::advance(false, 1, false);
  assert(decision.present_current_frame);
}

void testRefusalAndVideoRecovery() {
  dsperate_adapter::resetFrameSkip();
  assert(dsperate_adapter::advance(false, 3, false).request_next_frame_skip);
  auto decision = dsperate_adapter::advance(false, 3, false);
  assert(!decision.request_next_frame_skip && !decision.present_current_frame);
  decision = dsperate_adapter::advance(false, 3, false);
  assert(!decision.present_current_frame);
  decision = dsperate_adapter::advance(false, 3, false);
  assert(decision.present_current_frame && !decision.request_next_frame_skip);
  const auto stats = dsperate_adapter::frameSkipStats();
  assert(stats.refused == 1);
  assert(stats.recovery_withheld == 2);

  dsperate_adapter::resetFrameSkip();
  decision = dsperate_adapter::advance(true, 2, false);
  assert(!decision.request_next_frame_skip && decision.present_current_frame);
}

}

int main() {
  // Resuming video after a partial four-phase skip must draw all four phases.
  dsperate_adapter::resetFrameSkip();
  assert(dsperate_adapter::advance(false, 4, false).request_next_frame_skip);
  assert(!dsperate_adapter::advance(false, 4, true).present_current_frame);
  for (unsigned i = 0; i < 4; ++i) {
    const auto decision = dsperate_adapter::advance(true, 4, false);
    assert(decision.present_current_frame == (i == 3));
    assert(!decision.request_next_frame_skip);
  }
  dsperate_adapter::resetFrameSkip();
  assert(dsperate_adapter::advance(false, 4, false).request_next_frame_skip);
  assert(!dsperate_adapter::advance(true, 4, true).present_current_frame);
  for (unsigned i = 0; i < 4; ++i) {
    const auto decision = dsperate_adapter::advance(true, 4, false);
    assert(decision.present_current_frame == (i == 3));
  }
  testPeriods();
  testPeriodHeldAcrossBlock();
  testRefusalAndVideoRecovery();
}
