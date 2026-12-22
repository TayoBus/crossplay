// Host tests for the CrossInk port decision logic (src/util/CrossInkPortCore.h).
#include <cassert>
#include <cstdio>

#include "CrossInkPortCore.h"

using namespace crossinkport;

int main() {
  // Dark Mode Schedule: wrapping window 19:00 -> 07:00.
  assert(darkScheduleActive(19 * 60, 19 * 60, 7 * 60));
  assert(darkScheduleActive(23 * 60 + 59, 19 * 60, 7 * 60));
  assert(darkScheduleActive(0, 19 * 60, 7 * 60));
  assert(darkScheduleActive(6 * 60 + 59, 19 * 60, 7 * 60));
  assert(!darkScheduleActive(7 * 60, 19 * 60, 7 * 60));
  assert(!darkScheduleActive(12 * 60, 19 * 60, 7 * 60));
  assert(!darkScheduleActive(18 * 60 + 59, 19 * 60, 7 * 60));
  // Non-wrapping window and the equal-endpoints no-window rule.
  assert(darkScheduleActive(10 * 60, 9 * 60, 17 * 60));
  assert(!darkScheduleActive(17 * 60, 9 * 60, 17 * 60));
  assert(!darkScheduleActive(10 * 60, 10 * 60, 10 * 60));
  // Schedule off or no clock: manual toggle stands.
  assert(effectiveInverted(true, false, true, 12 * 60, 19, 7));
  assert(!effectiveInverted(false, false, true, 20 * 60, 19, 7));
  assert(effectiveInverted(true, true, false, 12 * 60, 19, 7));
  // Schedule on with clock: window decides, manual ignored.
  assert(effectiveInverted(false, true, true, 20 * 60, 19, 7));
  assert(!effectiveInverted(true, true, true, 12 * 60, 19, 7));

  // Ruled Lines dot pitch: Light sparse, Dark dense, off/invalid none.
  assert(ruledLineStep(0) == 0);
  assert(ruledLineStep(1) == 4);
  assert(ruledLineStep(2) == 2);
  assert(ruledLineStep(3) == 1);
  assert(ruledLineStep(4) == 0);

  std::printf("crossinkports: all ok\n");
  return 0;
}
