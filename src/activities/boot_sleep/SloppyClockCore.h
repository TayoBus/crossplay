#pragma once

// Sloppy Clock: the hand-drawn sleep face's pure geometry.
//
// Digits are polylines in a 60x100 unit box, drawn as thick strokes by
// SleepActivity. Nothing here knows about the renderer, the RTC or settings,
// so host-tests/sloppyclock drives it directly. No font or asset is embedded:
// the whole face is the tables below plus a seeded jitter, which is what makes
// each sleep's digits lean and wobble a little differently while staying
// legible (rotation is capped under three degrees, offsets under a tenth of a
// digit width).

#include <cstdint>

namespace sloppyclock {

struct Point {
  int x;
  int y;
};

struct Stroke {
  const Point* points;
  uint8_t count;
};

struct DigitGlyph {
  const Stroke* strokes;
  uint8_t count;
};

inline constexpr int kUnitWidth = 60;
inline constexpr int kUnitHeight = 100;
// glyphFor() argument for the no-clock dash.
inline constexpr int kDash = -1;

namespace detail {

// One polyline per stroke, hand-plotted in the unit box. Curves are a few
// straight runs; the per-point wobble in transformPoint() breaks the corners
// up enough that they read as drawn rather than plotted.
inline constexpr Point kZero[] = {{18, 4}, {42, 4}, {56, 18}, {56, 82}, {42, 96}, {18, 96}, {4, 82}, {4, 18}, {18, 4}};
inline constexpr Point kOneA[] = {{16, 24}, {36, 6}, {36, 94}};
inline constexpr Point kOneB[] = {{18, 94}, {52, 94}};
inline constexpr Point kTwo[] = {{10, 26}, {20, 10}, {40, 8}, {52, 22}, {46, 42}, {12, 90}, {54, 92}};
inline constexpr Point kThreeA[] = {{12, 16}, {30, 6}, {46, 14}, {44, 34}, {29, 46}};
inline constexpr Point kThreeB[] = {{29, 46}, {46, 54}, {48, 78}, {36, 94}, {14, 90}, {8, 76}};
inline constexpr Point kFour[] = {{42, 94}, {42, 8}, {8, 66}, {56, 66}};
inline constexpr Point kFive[] = {{50, 8}, {16, 8}, {14, 42}, {34, 36}, {50, 48},
                                  {50, 78}, {36, 94}, {14, 90}, {8, 76}};
inline constexpr Point kSix[] = {{48, 16}, {30, 6}, {15, 22}, {10, 54}, {15, 84}, {31, 96}, {49, 87},
                                 {52, 64}, {41, 49}, {20, 50}, {11, 64}};
inline constexpr Point kSeven[] = {{8, 10}, {54, 8}, {34, 94}};
inline constexpr Point kEight[] = {{30, 48}, {16, 38}, {14, 18}, {28, 6},  {44, 14}, {46, 34}, {30, 48},
                                   {14, 62}, {16, 86}, {30, 96}, {46, 86}, {48, 60}, {30, 48}};
inline constexpr Point kNine[] = {{12, 84}, {30, 94}, {45, 78}, {50, 46}, {45, 16}, {29, 4},
                                  {11, 13}, {8, 36},  {19, 51}, {40, 50}, {49, 36}};
inline constexpr Point kDashPts[] = {{10, 50}, {50, 50}};

template <uint8_t N>
constexpr Stroke strokeOf(const Point (&pts)[N]) {
  return {pts, N};
}

inline constexpr Stroke kZeroStrokes[] = {strokeOf(kZero)};
inline constexpr Stroke kOneStrokes[] = {strokeOf(kOneA), strokeOf(kOneB)};
inline constexpr Stroke kTwoStrokes[] = {strokeOf(kTwo)};
inline constexpr Stroke kThreeStrokes[] = {strokeOf(kThreeA), strokeOf(kThreeB)};
inline constexpr Stroke kFourStrokes[] = {strokeOf(kFour)};
inline constexpr Stroke kFiveStrokes[] = {strokeOf(kFive)};
inline constexpr Stroke kSixStrokes[] = {strokeOf(kSix)};
inline constexpr Stroke kSevenStrokes[] = {strokeOf(kSeven)};
inline constexpr Stroke kEightStrokes[] = {strokeOf(kEight)};
inline constexpr Stroke kNineStrokes[] = {strokeOf(kNine)};
inline constexpr Stroke kDashStrokes[] = {strokeOf(kDashPts)};

inline constexpr DigitGlyph kGlyphs[] = {
    {kZeroStrokes, 1}, {kOneStrokes, 2},  {kTwoStrokes, 1},  {kThreeStrokes, 2}, {kFourStrokes, 1},
    {kFiveStrokes, 1}, {kSixStrokes, 1},  {kSevenStrokes, 1}, {kEightStrokes, 1}, {kNineStrokes, 1},
};

inline uint32_t hash32(uint32_t x) {
  // splitmix32 finalizer: cheap, and neighbouring seeds decorrelate fully,
  // which is the point -- sleeping a minute later must not lean the same way.
  x += 0x9e3779b9u;
  x = (x ^ (x >> 16)) * 0x85ebca6bu;
  x = (x ^ (x >> 13)) * 0xc2b2ae35u;
  return x ^ (x >> 16);
}

// Hash to a value in [lo, hi].
inline int hashRange(const uint32_t seed, const int lo, const int hi) {
  return lo + static_cast<int>(hash32(seed) % static_cast<uint32_t>(hi - lo + 1));
}

inline int clampInt(const int v, const int lo, const int hi) { return v < lo ? lo : (v > hi ? hi : v); }

}  // namespace detail

// The strokes for 0-9, or the dash for kDash. Anything else is an empty glyph
// (the blank leading slot of a 12-hour time).
inline DigitGlyph glyphFor(const int digit) {
  if (digit == kDash) return {detail::kDashStrokes, 1};
  if (digit < 0 || digit > 9) return {nullptr, 0};
  return detail::kGlyphs[digit];
}

// One sleep's seed: the moment it fell asleep plus how long the device had
// been up, so two sleeps at the same wall minute still differ, and a clockless
// device (epoch 0) still varies by uptime.
inline uint32_t seedFor(const int64_t epochSeconds, const uint32_t uptimeMs) {
  const uint64_t e = static_cast<uint64_t>(epochSeconds);
  return detail::hash32(static_cast<uint32_t>(e) ^ static_cast<uint32_t>(e >> 32) ^ (uptimeMs * 2654435761u));
}

struct Jitter {
  int dx;                // in unit-box pixels at an 80px digit width, [-6, 6]
  int dy;                // likewise
  int rotationMilliRad;  // [-48, 48], about +/-2.75 degrees
  int scalePermille;     // [970, 1030]
};

// The lean of one digit slot (0-3, or 4 for the colon) under one seed.
inline Jitter jitterFor(const uint32_t seed, const int index) {
  const uint32_t base = seed ^ (static_cast<uint32_t>(index + 1) * 0x9e3779b9u);
  return {detail::hashRange(base ^ 0x11u, -6, 6), detail::hashRange(base ^ 0x22u, -6, 6),
          detail::hashRange(base ^ 0x33u, -48, 48), detail::hashRange(base ^ 0x44u, 970, 1030)};
}

// A unit-box point placed into a digit box at (boxX, boxY, boxW, boxH), with
// the slot's jitter and a small per-point wobble. The wobble is keyed on the
// unit coordinates, so a point shared by two strokes (or a closed loop's
// repeated start) wobbles to the same place both times and no seam opens.
inline Point transformPoint(const Point unit, const int boxX, const int boxY, const int boxW, const int boxH,
                            const Jitter jitter, const uint32_t seed, const int index) {
  // Scale about the box centre so the scale jitter grows the digit in place.
  int x = boxX + (unit.x * boxW) / kUnitWidth;
  int y = boxY + (unit.y * boxH) / kUnitHeight;
  const int cx = boxX + boxW / 2;
  const int cy = boxY + boxH / 2;
  x = cx + ((x - cx) * jitter.scalePermille) / 1000;
  y = cy + ((y - cy) * jitter.scalePermille) / 1000;
  // Rotate about the centre. cos is 1 - r^2/2; at 48 mrad that is 0.9988,
  // close enough to 1 to skip, so only the shear terms remain.
  const int rx = x - cx;
  const int ry = y - cy;
  x = cx + rx - (ry * jitter.rotationMilliRad) / 1000;
  y = cy + ry + (rx * jitter.rotationMilliRad) / 1000;
  // Slot offset, scaled from its 80px reference width.
  x += (jitter.dx * boxW) / 80;
  y += (jitter.dy * boxW) / 80;
  // Per-point wobble: a couple of pixels at sleep-face sizes.
  const int amp = detail::clampInt(boxH / 80, 1, 3);
  const uint32_t key = seed ^ (static_cast<uint32_t>(index + 1) * 0x85ebca6bu) ^
                       (static_cast<uint32_t>(unit.x + 64) * 0xc2b2ae35u) ^ static_cast<uint32_t>(unit.y + 64);
  x += detail::hashRange(key ^ 0x55u, -amp, amp);
  y += detail::hashRange(key ^ 0x66u, -amp, amp);
  return {x, y};
}

struct Layout {
  int digitW;
  int digitH;
  int colonW;
  int gap;
  int totalW;
  int x;  // left edge of the first digit slot
  int y;  // top edge of the digit row
  int strokeWidth;

  int digitX(const int index) const {
    if (index < 2) return x + index * (digitW + gap);
    return x + 2 * (digitW + gap) + colonW + gap + (index - 2) * (digitW + gap);
  }
  int colonX() const { return x + 2 * digitW + 2 * gap; }
};

// The digit row for a screen of any orientation: as wide as the margins allow,
// as tall as the date line below it allows. Sleep normally renders portrait
// (480x800), but nothing here assumes it.
inline Layout layoutFor(const int screenW, const int screenH) {
  const int margin = detail::clampInt(screenW / 14, 24, 64);
  const int gap = detail::clampInt(screenW / 48, 8, 18);
  const int colonW = detail::clampInt(screenW / 16, 24, 44);
  int digitW = (screenW - 2 * margin - colonW - 4 * gap) / 4;
  int digitH = (digitW * 23) / 10;
  const int maxH = (screenH * 52) / 100;
  if (digitH > maxH) {
    digitH = maxH;
    digitW = (digitH * 10) / 23;
  }
  Layout layout;
  layout.digitW = digitW;
  layout.digitH = digitH;
  layout.colonW = colonW;
  layout.gap = gap;
  layout.totalW = 4 * digitW + colonW + 4 * gap;
  layout.x = (screenW - layout.totalW) / 2;
  // Centred a little high: the date line sits under the digits.
  layout.y = screenH / 2 - digitH / 2 - screenH / 20;
  layout.strokeWidth = detail::clampInt(digitW / 8, 6, 16);
  return layout;
}

// Segments in the date-line squiggle: one per 12px of text width. Bounded by
// construction -- the renderer loops this count, never a moving x bound (the
// first version compared x against prevX + textW while advancing prevX, so
// the bound ran away at the same speed and sleep never finished).
inline int squiggleSteps(const int textW) { return textW > 0 ? textW / 12 : 0; }

struct DisplayHour {
  int hour;          // what the two hour slots show, 0-23 or 1-12
  bool pm;           // 12-hour mode only
  bool blankLeading; // 12-hour mode under 10: first slot stays empty
};

inline DisplayHour displayHour(const int hour24, const bool twelveHour) {
  if (!twelveHour) return {hour24, false, false};
  int hour = hour24 % 12;
  if (hour == 0) hour = 12;
  return {hour, hour24 >= 12, hour < 10};
}

}  // namespace sloppyclock
