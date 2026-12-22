#pragma once

#include <cstdint>

// Freestanding decision logic for the CrossInk reader ports (dark-mode
// schedule, ruled lines, margin/line-spacing migration, time left), kept
// free of Arduino/HAL headers so host-tests/crossinkports can run it.
namespace crossinkport {

// --- Dark Mode Schedule -------------------------------------------------
// Minutes since local midnight. The window is [start, end); a start after
// the end wraps past midnight (19:00 -> 07:00). Equal endpoints mean no
// window at all, so a mis-set schedule never inverts the panel all day.
inline bool darkScheduleActive(int minuteOfDay, int startMinute, int endMinute) {
  if (startMinute == endMinute) return false;
  if (startMinute < endMinute) return minuteOfDay >= startMinute && minuteOfDay < endMinute;
  return minuteOfDay >= startMinute || minuteOfDay < endMinute;
}

// The schedule only wins while it is on AND the clock is trustworthy;
// otherwise the manual night-mode toggle stands.
inline bool effectiveInverted(bool manual, bool scheduleEnabled, bool clockOk, int minuteOfDay, int startHour,
                              int endHour) {
  if (!scheduleEnabled || !clockOk) return manual;
  return darkScheduleActive(minuteOfDay, startHour * 60, endHour * 60);
}

// --- Ruled Lines --------------------------------------------------------
// Dot pitch per level (1 Light, 2 Medium, 3 Dark): denser dots read as a
// darker rule on a 1-bit panel. 0 = off / invalid.
inline int ruledLineStep(int level) {
  if (level < 1 || level > 3) return 0;
  return 1 << (3 - level);
}

// --- Long-press cover (Home) --------------------------------------------
// Book index in a cover grid (hero is 0, grid cells start at 1) for a point
// inside the grid rect, or -1 when the cell holds no book.
inline int coverGridIndexAt(int x, int y, int gridX, int gridY, int gridW, int gridH, int columns, int rows,
                            int bookCount) {
  if (gridW <= 0 || gridH <= 0 || columns <= 0 || rows <= 0) return -1;
  int col = (x - gridX) * columns / gridW;
  int row = (y - gridY) * rows / gridH;
  if (col < 0) col = 0;
  if (col >= columns) col = columns - 1;
  if (row < 0) row = 0;
  if (row >= rows) row = rows - 1;
  const int index = 1 + row * columns + col;
  return index < bookCount ? index : -1;
}

// --- Margin split + line spacing percent --------------------------------
inline constexpr int kLineHeightPercentMin = 70;
inline constexpr int kLineHeightPercentMax = 200;
inline constexpr int kLineHeightPercentStep = 5;

inline int clampLineHeightPercent(int percent) {
  if (percent < kLineHeightPercentMin) return kLineHeightPercentMin;
  if (percent > kLineHeightPercentMax) return kLineHeightPercentMax;
  return percent;
}

// Legacy LINE_COMPRESSION enum slot -> percent (100/110/120/130/145/160/175).
inline int legacyLineHeightPercent(int enumSlot) {
  static constexpr int kPercents[] = {100, 110, 120, 130, 145, 160, 175};
  if (enumSlot < 0 || enumSlot >= 7) return 120;
  return kPercents[enumSlot];
}

// Split-margin migration: a saved split value wins; otherwise the legacy
// single margin seeds both axes. Result clamped to the margin range.
inline int migratedMargin(bool hasSplit, int splitValue, int legacyValue, int marginMin, int marginMax) {
  const int value = hasSplit ? splitValue : legacyValue;
  if (value < marginMin) return marginMin;
  if (value > marginMax) return marginMax;
  return value;
}

// --- Time Left ----------------------------------------------------------
// Minutes to read `remainingPages` at the session's observed pace
// (speedSeconds over speedSamples eligible pages). 0 = no estimate yet
// (same eligibility gate as WPM: 3 pages). Rounds up, minimum 1.
inline int timeLeftMinutes(int remainingPages, uint32_t speedSeconds, uint16_t speedSamples) {
  if (remainingPages <= 0 || speedSamples < 3 || speedSeconds == 0) return 0;
  const uint64_t seconds = static_cast<uint64_t>(remainingPages) * speedSeconds / speedSamples;
  const int minutes = static_cast<int>((seconds + 59) / 60);
  return minutes < 1 ? 1 : minutes;
}

// Estimated pages left in the whole book: the chapter's page count scaled
// by its share of the book (chapterFraction 0..1), times the unread share.
inline int bookRemainingPages(int chapterPages, float chapterFraction, float bookProgressPercent) {
  if (chapterPages <= 0 || chapterFraction < 0.01f) return 0;
  const float totalPages = chapterPages / chapterFraction;
  const float remaining = totalPages * (100.0f - bookProgressPercent) / 100.0f;
  return remaining > 0 ? static_cast<int>(remaining + 0.5f) : 0;
}

// --- Prepare Books While Charging ---------------------------------------
// Work may start (and continue) only on a person's sleep, while USB power
// is present, the battery is not low, and the total budget has not run
// out. The budget is what keeps sleep -- and a dual-boot switch out of it
// -- from ever waiting on book preparation for long.
inline constexpr int kPrepareBooksMinBatteryPercent = 20;
inline constexpr uint32_t kPrepareBooksBudgetMs = 30000;
inline constexpr int kPrepareBooksMaxBooks = 3;

inline bool prepareBooksAllowed(bool enabled, bool usbConnected, int batteryPercent, bool unattendedSleep,
                                uint32_t elapsedMs) {
  return enabled && usbConnected && !unattendedSleep && batteryPercent >= kPrepareBooksMinBatteryPercent &&
         elapsedMs < kPrepareBooksBudgetMs;
}

// --- Per-book reader settings -------------------------------------------
// Bit i set when field i's current (in-book) value differs from the
// global snapshot: exactly the fields persisted per book. Untouched
// fields keep following the global choice.
inline uint32_t perBookOverrideMask(const uint8_t* globalValues, const uint8_t* currentValues, int count) {
  uint32_t mask = 0;
  if (count > 32) count = 32;
  for (int i = 0; i < count; i++) {
    if (globalValues[i] != currentValues[i]) mask |= (1u << i);
  }
  return mask;
}

// --- Shortcut chords ----------------------------------------------------
// A chord fires once when both buttons are down, then stays latched
// until both are released: holding Power+Up must not toggle Quick Lock
// repeatedly, and releasing one button must not re-arm it.
struct ChordLatch {
  bool armed = true;
  // Returns true on the firing frame. `anyHeld` is either button down.
  bool update(bool bothPressed, bool anyHeld) {
    if (!anyHeld) {
      armed = true;
      return false;
    }
    if (bothPressed && armed) {
      armed = false;
      return true;
    }
    return false;
  }
};

// Quick Lock: while locked, only the chord that locked may unlock;
// every other input (including the other chord) is ignored.
inline bool quickLockUnlocks(bool locked, int lockedByChord, int firedChord) {
  return locked && firedChord == lockedByChord;
}

}  // namespace crossinkport
