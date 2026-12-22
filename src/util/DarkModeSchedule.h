#pragma once

#include <HalClock.h>

#include "CrossInkPortCore.h"
#include "CrossPointSettings.h"

// Output polarity for the next frame: the Dark Mode Schedule window while
// it is enabled and the RTC reads, else the manual night-mode toggle.
inline bool effectiveScreenInverted() {
  uint8_t hour = 0;
  uint8_t minute = 0;
  const bool clockOk = SETTINGS.darkModeScheduleEnabled && halClock.getTime(hour, minute);
  return crossinkport::effectiveInverted(SETTINGS.screenInverted != 0, SETTINGS.darkModeScheduleEnabled != 0, clockOk,
                                         hour * 60 + minute, SETTINGS.darkModeScheduleStartHour,
                                         SETTINGS.darkModeScheduleEndHour);
}
