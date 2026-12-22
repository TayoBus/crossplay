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

}  // namespace crossinkport
