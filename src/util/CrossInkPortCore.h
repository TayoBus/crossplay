#pragma once

#include <cstdint>
#include <string>
#include <vector>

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


// --- Embedded publisher fonts -------------------------------------------
// One @font-face rule from a book's CSS. style: 0 regular, 1 bold,
// 2 italic, 3 bold-italic (TtfEpdFont style roles).
struct FontFaceRule {
  std::string family;
  std::string src;  // url(...) as written, unresolved
  uint8_t style = 0;
};

inline std::string cssLower(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

inline std::string cssTrim(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r')) b++;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r')) e--;
  std::string out = s.substr(b, e - b);
  if (out.size() >= 2 && ((out.front() == '"' && out.back() == '"') || (out.front() == '\'' && out.back() == '\''))) {
    out = out.substr(1, out.size() - 2);
  }
  return out;
}

// Value of `name:` inside one declaration block (lowercased name match),
// or empty. Declarations are split on ';' outside url(...) parentheses
// only insofar as data: URIs are rejected later by extension anyway.
inline std::string cssDeclaration(const std::string& block, const char* name) {
  const std::string lower = cssLower(block);
  const std::string needle = std::string(name) + ":";
  size_t pos = 0;
  while ((pos = lower.find(needle, pos)) != std::string::npos) {
    // Must start a declaration: previous non-space char is ';' or '{'.
    size_t before = pos;
    while (before > 0 && (lower[before - 1] == ' ' || lower[before - 1] == '\t' || lower[before - 1] == '\n' ||
                          lower[before - 1] == '\r')) {
      before--;
    }
    if (before == 0 || lower[before - 1] == ';' || lower[before - 1] == '{') {
      const size_t valueStart = pos + needle.size();
      size_t valueEnd = block.find(';', valueStart);
      if (valueEnd == std::string::npos) valueEnd = block.size();
      return cssTrim(block.substr(valueStart, valueEnd - valueStart));
    }
    pos += needle.size();
  }
  return "";
}

// First url(...) in a src value, unquoted. Empty when none.
inline std::string cssFirstUrl(const std::string& srcValue) {
  const std::string lower = cssLower(srcValue);
  const size_t open = lower.find("url(");
  if (open == std::string::npos) return "";
  size_t start = open + 4;
  while (start < srcValue.size() && (srcValue[start] == ' ' || srcValue[start] == '\t')) start++;
  if (start < srcValue.size() && (srcValue[start] == '"' || srcValue[start] == '\'')) {
    const char quote = srcValue[start];
    const size_t end = srcValue.find(quote, start + 1);
    if (end == std::string::npos) return "";
    return srcValue.substr(start + 1, end - start - 1);
  }
  const size_t end = srcValue.find(')', start);
  if (end == std::string::npos) return "";
  return cssTrim(srcValue.substr(start, end - start));
}

// All @font-face rules in a stylesheet. Weight >= 600 or bold counts as
// bold; italic/oblique as italic.
inline std::vector<FontFaceRule> parseFontFaceRules(const std::string& css) {
  std::vector<FontFaceRule> rules;
  const std::string lower = cssLower(css);
  size_t pos = 0;
  while ((pos = lower.find("@font-face", pos)) != std::string::npos) {
    const size_t open = css.find('{', pos);
    if (open == std::string::npos) break;
    const size_t close = css.find('}', open);
    if (close == std::string::npos) break;
    const std::string block = css.substr(open, close - open);
    FontFaceRule rule;
    rule.family = cssTrim(cssDeclaration(block, "font-family"));
    // font-family may list fallbacks; the face defines the first name.
    const size_t comma = rule.family.find(',');
    if (comma != std::string::npos) rule.family = cssTrim(rule.family.substr(0, comma));
    rule.src = cssFirstUrl(cssDeclaration(block, "src"));
    const std::string weight = cssLower(cssDeclaration(block, "font-weight"));
    const std::string style = cssLower(cssDeclaration(block, "font-style"));
    bool bold = weight == "bold" || weight == "bolder";
    if (!bold && !weight.empty() && weight[0] >= '0' && weight[0] <= '9') {
      int w = 0;
      for (char c : weight) {
        if (c < '0' || c > '9') break;
        w = w * 10 + (c - '0');
      }
      bold = w >= 600;
    }
    const bool italic = style == "italic" || style == "oblique";
    rule.style = static_cast<uint8_t>((bold ? 1 : 0) + (italic ? 2 : 0));
    if (!rule.family.empty() && !rule.src.empty()) rules.push_back(rule);
    pos = close + 1;
  }
  return rules;
}

// Resolve a font src against its stylesheet's directory inside the EPUB,
// normalizing "." and ".." segments. Query/fragment stripped. Empty for
// absolute/data/remote URLs and paths escaping the archive root.
inline std::string resolveEpubHref(const std::string& cssHref, const std::string& src) {
  std::string path = src;
  const size_t cut = path.find_first_of("?#");
  if (cut != std::string::npos) path = path.substr(0, cut);
  if (path.empty() || path[0] == '/' || path.find("://") != std::string::npos ||
      cssLower(path).rfind("data:", 0) == 0) {
    return "";
  }
  std::string joined = path;
  const size_t slash = cssHref.rfind('/');
  if (slash != std::string::npos) joined = cssHref.substr(0, slash + 1) + path;
  std::vector<std::string> parts;
  size_t start = 0;
  while (start <= joined.size()) {
    const size_t sep = joined.find('/', start);
    const std::string part = joined.substr(start, sep == std::string::npos ? sep : sep - start);
    if (part == "..") {
      if (parts.empty()) return "";
      parts.pop_back();
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }
    if (sep == std::string::npos) break;
    start = sep + 1;
  }
  std::string out;
  for (size_t i = 0; i < parts.size(); i++) {
    if (i) out += '/';
    out += parts[i];
  }
  return out;
}

// Static TTF/OTF only: WOFF/WOFF2 and obfuscated faces are not decoded.
inline bool publisherFontExtensionOk(const std::string& href) {
  const std::string lower = cssLower(href);
  auto ends = [&lower](const char* suffix) {
    const size_t n = std::string(suffix).size();
    return lower.size() > n && lower.compare(lower.size() - n, n, suffix) == 0;
  };
  return ends(".ttf") || ends(".otf");
}


// --- Touch gestures -----------------------------------------------------
// Edge gesture: a mostly-vertical swipe starting in the left/right edge
// band. Returns 0 none, 1 left-up, 2 left-down, 3 right-up, 4 right-down
// (up = finger moves up). Horizontal-dominant swipes stay page turns /
// the existing left-edge Back gesture.
inline int edgeGestureClassify(int sx, int sy, int ex, int ey, int screenWidth, int screenHeight) {
  if (screenWidth <= 0 || screenHeight <= 0) return 0;
  const int dx = ex - sx;
  const int dy = ey - sy;
  const int adx = dx < 0 ? -dx : dx;
  const int ady = dy < 0 ? -dy : dy;
  const int edgeBand = screenWidth / 12 > 24 ? screenWidth / 12 : 24;
  const int minTravel = screenHeight / 10 > 40 ? screenHeight / 10 : 40;
  if (ady < minTravel || ady < adx * 2) return 0;
  const bool up = dy < 0;
  if (sx <= edgeBand) return up ? 1 : 2;
  if (sx >= screenWidth - edgeBand) return up ? 3 : 4;
  return 0;
}

// One font-size step within the selectable sizes (ascending), clamped
// at both ends; a size between entries steps to the next entry in the
// step direction.
inline uint8_t fontSizeStep(const uint8_t* sizes, int count, uint8_t current, int direction) {
  if (count <= 0) return current;
  if (direction > 0) {
    for (int i = 0; i < count; i++) {
      if (sizes[i] > current) return sizes[i];
    }
    return sizes[count - 1];
  }
  for (int i = count - 1; i >= 0; i--) {
    if (sizes[i] < current) return sizes[i];
  }
  return sizes[0];
}

// Pinch scale -> step direction: spread grows, pinch shrinks, small
// movements are noise. One step per completed pinch.
inline int pinchStepDirection(float scale) {
  if (scale >= 1.15f) return 1;
  if (scale <= 0.87f) return -1;
  return 0;
}

// --- Word hold + dictionary fallback ------------------------------------
// Word-hold setting -> action: 0 selection, 1 dictionary, 2 bookmark,
// 3 none. Out-of-range values keep the default selection behaviour.
inline int wordHoldActionFor(int setting) { return setting >= 0 && setting <= 3 ? setting : 0; }

// Dictionary fallback: keep the chosen dictionary when it resolves;
// otherwise fall back to the first installed one (-1 = none installed,
// the caller opens selection instead of a dead-end message).
inline int dictionaryFallbackIndex(bool chosenResolves, int installedCount) {
  if (chosenResolves) return -2;  // keep chosen
  return installedCount > 0 ? 0 : -1;
}

// --- EPUB render modes ---------------------------------------------------
// Mode overrides for the render spec: returns {embeddedStyle,
// imageRendering} (image: 0 display, 1 placeholder, 2 suppress).
// Normal keeps the user's choices; Compatibility/Text Only force the
// robust subset. The spec signature keys the section cache, so switching
// modes rebuilds layout instead of reusing a broken one.
inline void renderModeOverrides(int mode, bool embeddedStyle, int imageRendering, bool& outEmbedded,
                                int& outImage) {
  outEmbedded = embeddedStyle;
  outImage = imageRendering;
  if (mode == 1) {
    outEmbedded = false;
    outImage = 1;
  } else if (mode == 2) {
    outEmbedded = false;
    outImage = 2;
  }
}

// --- Screen calibration --------------------------------------------------
// Stored steps: offset 0..8 = -20..+20 px in 5px steps (4 = none),
// scale 0..4 = 90..110% in 5% steps (2 = 100%).
inline int touchCalOffsetPx(int step) {
  if (step < 0) step = 0;
  if (step > 8) step = 8;
  return (step - 4) * 5;
}
inline int touchCalScalePercent(int step) {
  if (step < 0) step = 0;
  if (step > 4) step = 4;
  return 90 + step * 5;
}
inline uint8_t touchCalOffsetStep(int px) {
  int step = 4 + (px >= 0 ? (px + 2) / 5 : -((-px + 2) / 5));
  if (step < 0) step = 0;
  if (step > 8) step = 8;
  return static_cast<uint8_t>(step);
}
inline uint8_t touchCalScaleStep(int percent) {
  int step = (percent - 90 + 2) / 5;
  if (step < 0) step = 0;
  if (step > 4) step = 4;
  return static_cast<uint8_t>(step);
}

// Apply calibration to a logical touch point: scale about the centre,
// then offset. Identity at the default steps.
inline void calibrateTouchPoint(int& x, int& y, int width, int height, int offsetXStep, int offsetYStep,
                                int scaleXStep, int scaleYStep) {
  const int cx = width / 2;
  const int cy = height / 2;
  x = cx + (x - cx) * touchCalScalePercent(scaleXStep) / 100 + touchCalOffsetPx(offsetXStep);
  y = cy + (y - cy) * touchCalScalePercent(scaleYStep) / 100 + touchCalOffsetPx(offsetYStep);
}

struct TouchCalibration {
  uint8_t offsetXStep;
  uint8_t offsetYStep;
  uint8_t scaleXStep;
  uint8_t scaleYStep;
};

// Solve from four corner taps (TL, TR, BR, BL) measured through the
// current calibration: the residual folds into the current values, so
// recalibrating converges instead of compounding.
inline TouchCalibration solveTouchCalibration(const int targetX[4], const int targetY[4], const int measuredX[4],
                                              const int measuredY[4], int curOffsetX, int curOffsetY,
                                              int curScaleX, int curScaleY) {
  int residualX = 0, residualY = 0;
  for (int i = 0; i < 4; i++) {
    residualX += targetX[i] - measuredX[i];
    residualY += targetY[i] - measuredY[i];
  }
  residualX /= 4;
  residualY /= 4;
  const int targetSpanX = ((targetX[1] - targetX[0]) + (targetX[2] - targetX[3])) / 2;
  const int measuredSpanX = ((measuredX[1] - measuredX[0]) + (measuredX[2] - measuredX[3])) / 2;
  const int targetSpanY = ((targetY[3] - targetY[0]) + (targetY[2] - targetY[1])) / 2;
  const int measuredSpanY = ((measuredY[3] - measuredY[0]) + (measuredY[2] - measuredY[1])) / 2;
  const int scaleX = measuredSpanX > 0 ? curScaleX * targetSpanX / measuredSpanX : curScaleX;
  const int scaleY = measuredSpanY > 0 ? curScaleY * targetSpanY / measuredSpanY : curScaleY;
  return {touchCalOffsetStep(curOffsetX + residualX), touchCalOffsetStep(curOffsetY + residualY),
          touchCalScaleStep(scaleX), touchCalScaleStep(scaleY)};
}

// --- Library filters -----------------------------------------------------
// format: 0 all, 1 EPUB, 2 XTC/XTCH, 3 TXT, 4 Markdown. genre: ASCII
// case-insensitive substring of the folder part of the path (the index
// has no genre field; the corpus layout is genre/author/book), empty =
// off. hideFinished drops manually-finished and /Read/ books.
inline bool asciiEqualIgnoreCase(const char* a, const char* b) {
  while (*a && *b) {
    char ca = *a, cb = *b;
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
    if (ca != cb) return false;
    a++;
    b++;
  }
  return *a == *b;
}
inline bool libraryPathMatchesFilters(const char* path, int format, const char* genre, bool hideFinished,
                                      bool isFinished) {
  if (!path || !path[0]) return false;
  if (hideFinished && (isFinished || (path[0] == '/' && path[1] == 'R' && path[2] == 'e' && path[3] == 'a' &&
                                      path[4] == 'd' && path[5] == '/'))) {
    return false;
  }
  if (format != 0) {
    const char* dot = nullptr;
    for (const char* p = path; *p; p++) {
      if (*p == '.') dot = p;
      if (*p == '/') dot = nullptr;
    }
    if (!dot) return false;
    const bool ok = (format == 1 && asciiEqualIgnoreCase(dot, ".epub")) ||
                    (format == 2 && (asciiEqualIgnoreCase(dot, ".xtc") || asciiEqualIgnoreCase(dot, ".xtch"))) ||
                    (format == 3 && asciiEqualIgnoreCase(dot, ".txt")) ||
                    (format == 4 && asciiEqualIgnoreCase(dot, ".md"));
    if (!ok) return false;
  }
  if (genre && genre[0]) {
    // Folder part only: up to the last '/'.
    const char* lastSlash = nullptr;
    for (const char* p = path; *p; p++) {
      if (*p == '/') lastSlash = p;
    }
    if (!lastSlash) return false;
    bool found = false;
    for (const char* start = path; start < lastSlash && !found; start++) {
      const char* a = start;
      const char* b = genre;
      while (*b && a < lastSlash) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) break;
        a++;
        b++;
      }
      found = *b == '\0';
    }
    if (!found) return false;
  }
  return true;
}

// --- Lyra Carousel -------------------------------------------------------
// First visible index of a `visible`-wide window over `count` books that
// keeps `selector` in view, centred when possible. A selector past the
// books (home menu rows) pins the window to the last books.
inline int carouselWindowStart(int selector, int count, int visible) {
  if (count <= visible || visible <= 0) return 0;
  if (selector < 0) selector = 0;
  if (selector > count - 1) selector = count - 1;
  int start = selector - visible / 2;
  if (start < 0) start = 0;
  if (start > count - visible) start = count - visible;
  return start;
}

}  // namespace crossinkport
