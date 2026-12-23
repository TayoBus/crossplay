#pragma once

#include <cstdint>
#include <string>

#include "apps_local/readingstats/ReadingStatsLog.h"
#include "components/themes/lyra/LyraTheme.h"

// Minimal theme, ported from CrossInk (uxjulia/CrossInk) and adapted to
// CrossPlay's home layout: the cover tile sits above the standard home menu
// (CrossInk overlays a menu panel on a full-screen cover), and reading stats
// come from CrossPlay's own reading-stats log instead of CrossInk's per-book
// stats files.
namespace MinimalMetrics {
constexpr ThemeMetrics makeValues() {
  ThemeMetrics v = LyraMetrics::values;
  // Bordered-text tabs and underlined list selection, CrossInk's Minimal look
  // expressed in CrossPlay's FreeInkUI token terms.
  v.listSelectionStyle = 2;  // underline
  v.listRowRadius = 0;
  v.tabPillFullSlot = false;
  v.headerUnderlineSize = 3;
  v.homeTopPadding = 56;
  v.homeCoverHeight = 330;
  v.homeCoverTileHeight = 392;
  v.homeRecentBooksCount = 1;
  v.homeContinueReadingInMenu = false;
  v.homeMenuTopOffset = 8;
  v.menuRowHeight = 46;
  v.menuSpacing = 4;
  return v;
}

constexpr ThemeMetrics values = makeValues();
}  // namespace MinimalMetrics

class MinimalTheme : public LyraTheme {
 public:
  void drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle = nullptr,
                  bool backButton = true) const override;
  void drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                       const char* btn4) const override;
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                           bool& bufferRestored, std::function<bool()> storeCoverBuffer) const override;
  void drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                      const std::function<std::string(int index)>& buttonLabel,
                      const std::function<UIIcon(int index)>& rowIcon, int rowSpacing = -1,
                      int rowHeight = -1) const override;
  int homeCoverThumbHeight(const GfxRenderer& renderer) const override;

  // Sleep screens (CrossInk's Minimal / Minimal Stats), drawn by
  // SleepActivity for the matching SLEEP_SCREEN_MODE values. `inverted` is
  // the dark sleep variant: black background, white ink.
  void drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, bool statsSleep, bool inverted) const;

  // Shared with DashboardTheme (free functions there, hence public).
  static const readingstats::HomeStats& homeStatsFor(const std::string& bookPath);
  static void drawBookCover(const GfxRenderer& renderer, const Rect& coverRect, const RecentBook& book,
                            bool inverted);
  static void drawMissingBookCover(const GfxRenderer& renderer, const Rect& coverRect, const RecentBook& book,
                                   bool inverted);
  static void drawIconInk(const GfxRenderer& renderer, const uint8_t* icon, int x, int y, int size, bool white);
  static void formatDuration(uint32_t seconds, char* buf, size_t len);
  static const char* readerTypeLabel(const readingstats::HomeStats& stats);
  static const uint8_t* readerTypeIcon(const readingstats::HomeStats& stats);
  static void formatStreak(const readingstats::HomeStats& stats, char* buf, size_t len);

 protected:
  // Dashboard and its variants show Lyra's 32px home-menu icons;
  // Minimal itself stays text-only, as CrossInk drew it.
  virtual bool homeMenuIcons() const { return false; }
};
