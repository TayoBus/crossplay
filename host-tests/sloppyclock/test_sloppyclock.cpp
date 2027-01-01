// The Sloppy Clock sleep face's pure geometry: digit strokes, seeded jitter,
// layout and the 12/24-hour conversion. SloppyClockCore is freestanding, so
// all of it runs here with no renderer and no RTC.

#include <cstdio>

#include "../../src/activities/boot_sleep/SloppyClockCore.h"

namespace {

int checks = 0;
int failures = 0;

void check(const bool ok, const char* what) {
  ++checks;
  if (!ok) {
    ++failures;
    std::printf("  FAIL: %s\n", what);
  }
}

void testEveryDigitHasStrokesInTheUnitBox() {
  for (int digit = 0; digit <= 9; digit++) {
    const sloppyclock::DigitGlyph glyph = sloppyclock::glyphFor(digit);
    check(glyph.count > 0 && glyph.strokes != nullptr, "every digit has strokes");
    for (uint8_t s = 0; s < glyph.count; s++) {
      check(glyph.strokes[s].count >= 2, "a stroke joins at least two points");
      for (uint8_t i = 0; i < glyph.strokes[s].count; i++) {
        const sloppyclock::Point pt = glyph.strokes[s].points[i];
        check(pt.x >= 0 && pt.x <= sloppyclock::kUnitWidth && pt.y >= 0 && pt.y <= sloppyclock::kUnitHeight,
              "stroke points stay in the unit box");
      }
    }
  }
  const sloppyclock::DigitGlyph dash = sloppyclock::glyphFor(sloppyclock::kDash);
  check(dash.count == 1 && dash.strokes[0].count == 2, "the no-clock dash is one stroke");
  check(sloppyclock::glyphFor(-2).count == 0, "the blank leading slot draws nothing");
  check(sloppyclock::glyphFor(10).count == 0, "out-of-range digits draw nothing");
}

void testJitterIsBoundedDeterministicAndVaries() {
  bool variesBySeed = false;
  bool variesBySlot = false;
  for (uint32_t seed = 0; seed < 200; seed++) {
    for (int index = 0; index < 5; index++) {
      const sloppyclock::Jitter jitter = sloppyclock::jitterFor(seed * 7919u, index);
      check(jitter.dx >= -6 && jitter.dx <= 6 && jitter.dy >= -6 && jitter.dy <= 6, "offsets stay small");
      check(jitter.rotationMilliRad >= -48 && jitter.rotationMilliRad <= 48, "rotation stays under three degrees");
      check(jitter.scalePermille >= 970 && jitter.scalePermille <= 1030, "scale stays within three percent");
      const sloppyclock::Jitter again = sloppyclock::jitterFor(seed * 7919u, index);
      check(again.dx == jitter.dx && again.rotationMilliRad == jitter.rotationMilliRad,
            "the same seed leans the same way");
    }
    const sloppyclock::Jitter a = sloppyclock::jitterFor(seed * 7919u, 0);
    const sloppyclock::Jitter b = sloppyclock::jitterFor((seed + 1) * 7919u, 0);
    if (a.dx != b.dx || a.rotationMilliRad != b.rotationMilliRad) variesBySeed = true;
    const sloppyclock::Jitter c = sloppyclock::jitterFor(seed * 7919u, 1);
    if (a.dx != c.dx || a.rotationMilliRad != c.rotationMilliRad) variesBySlot = true;
  }
  check(variesBySeed, "another sleep leans differently");
  check(variesBySlot, "digits in one sleep lean independently");

  check(sloppyclock::seedFor(1767225600, 1000) != sloppyclock::seedFor(1767225660, 1000),
        "a minute later seeds differently");
  check(sloppyclock::seedFor(1767225600, 1000) != sloppyclock::seedFor(1767225600, 2000),
        "the same minute at another uptime seeds differently");
  check(sloppyclock::seedFor(0, 1000) != sloppyclock::seedFor(0, 2000), "a clockless device still varies");
}

void testTransformedPointsStayNearTheirBox() {
  const sloppyclock::Layout layout = sloppyclock::layoutFor(480, 800);
  for (uint32_t seed = 0; seed < 50; seed++) {
    for (int index = 0; index < 4; index++) {
      const sloppyclock::Jitter jitter = sloppyclock::jitterFor(seed * 104729u, index);
      for (int digit = 0; digit <= 9; digit++) {
        const sloppyclock::DigitGlyph glyph = sloppyclock::glyphFor(digit);
        for (uint8_t s = 0; s < glyph.count; s++) {
          for (uint8_t i = 0; i < glyph.strokes[s].count; i++) {
            const sloppyclock::Point pt =
                sloppyclock::transformPoint(glyph.strokes[s].points[i], layout.digitX(index), layout.y, layout.digitW,
                                            layout.digitH, jitter, seed * 104729u, index);
            // Jitter may push a point a little past its slot, never into the
            // next digit: a tenth of the digit width plus the wobble.
            const int slack = layout.digitW / 6 + 4;
            check(pt.x >= layout.digitX(index) - slack && pt.x <= layout.digitX(index) + layout.digitW + slack,
                  "a wobbled point stays in its slot's neighbourhood");
            check(pt.y >= layout.y - slack && pt.y <= layout.y + layout.digitH + slack,
                  "a wobbled point stays in the digit row");
          }
        }
      }
    }
  }
  // A shared unit point wobbles to one place, so closed loops have no seam.
  const sloppyclock::Jitter jitter = sloppyclock::jitterFor(42, 0);
  const sloppyclock::Point a = sloppyclock::transformPoint({18, 4}, 0, 0, 85, 195, jitter, 42, 0);
  const sloppyclock::Point b = sloppyclock::transformPoint({18, 4}, 0, 0, 85, 195, jitter, 42, 0);
  check(a.x == b.x && a.y == b.y, "the same unit point lands in the same place");
}

void testLayoutFitsPortraitAndLandscape() {
  const int screens[][2] = {{480, 800}, {800, 480}, {480, 480}, {320, 240}};
  for (const auto& screen : screens) {
    const sloppyclock::Layout layout = sloppyclock::layoutFor(screen[0], screen[1]);
    check(layout.digitW > 0 && layout.digitH > 0, "digits have size");
    check(layout.x >= 0 && layout.x + layout.totalW <= screen[0], "the row fits the width");
    check(layout.y >= 0 && layout.y + layout.digitH < screen[1], "the row leaves room for the date");
    check(layout.digitX(0) < layout.digitX(1) && layout.digitX(1) + layout.digitW <= layout.colonX() &&
              layout.colonX() + layout.colonW <= layout.digitX(2) && layout.digitX(2) < layout.digitX(3),
          "slots and colon are ordered without overlap");
    check(layout.digitX(3) + layout.digitW == layout.x + layout.totalW, "the last digit ends the row");
    check(layout.strokeWidth >= 6 && layout.strokeWidth <= 16, "stroke width is sane");
  }
  const sloppyclock::Layout portrait = sloppyclock::layoutFor(480, 800);
  check(portrait.digitW >= 70 && portrait.digitH >= 160, "portrait digits are large");
}

void testDisplayHour() {
  check(sloppyclock::displayHour(0, false).hour == 0, "24h midnight is 0");
  check(sloppyclock::displayHour(23, false).hour == 23, "24h late evening is 23");
  check(!sloppyclock::displayHour(9, false).blankLeading, "24h keeps its leading zero");
  const sloppyclock::DisplayHour midnight = sloppyclock::displayHour(0, true);
  check(midnight.hour == 12 && !midnight.pm && !midnight.blankLeading, "12h midnight is 12 AM");
  const sloppyclock::DisplayHour noon = sloppyclock::displayHour(12, true);
  check(noon.hour == 12 && noon.pm, "12h noon is 12 PM");
  const sloppyclock::DisplayHour morning = sloppyclock::displayHour(9, true);
  check(morning.hour == 9 && !morning.pm && morning.blankLeading, "12h morning blanks the leading slot");
  const sloppyclock::DisplayHour evening = sloppyclock::displayHour(21, true);
  check(evening.hour == 9 && evening.pm && evening.blankLeading, "12h evening is 9 PM");
}

void testSquiggleTerminates() {
  // Regression: the squiggle loop once bounded x by prevX + textW while
  // advancing prevX, an infinite loop that hung sleep entry (white screen,
  // dead input). The step count must be finite and cover the text width.
  check(sloppyclock::squiggleSteps(0) == 0, "no text, no squiggle");
  check(sloppyclock::squiggleSteps(-5) == 0, "negative width, no squiggle");
  check(sloppyclock::squiggleSteps(11) == 0, "narrower than one segment");
  check(sloppyclock::squiggleSteps(12) == 1, "one segment per 12px");
  const int widths[] = {60, 120, 200, 480};
  for (const int textW : widths) {
    const int steps = sloppyclock::squiggleSteps(textW);
    check(steps > 0 && steps * 12 <= textW && (steps + 1) * 12 > textW, "steps cover the width and stop");
  }
}

}  // namespace

int main() {
  std::printf("SloppyClock\n");
  testEveryDigitHasStrokesInTheUnitBox();
  testJitterIsBoundedDeterministicAndVaries();
  testTransformedPointsStayNearTheirBox();
  testLayoutFitsPortraitAndLandscape();
  testDisplayHour();
  testSquiggleTerminates();
  std::printf("%s %d checks, %d failed\n", failures == 0 ? "PASS" : "FAIL", checks, failures);
  return failures == 0 ? 0 : 1;
}
