#pragma once

#include <cstdint>

#include "components/themes/minimal/MinimalTheme.h"

// Dashboard theme, ported from CrossInk (uxjulia/CrossInk): Minimal's chrome
// with a stats column beside the home cover and a streak/reader-type footer.
// Stats come from CrossPlay's reading-stats log; rows CrossPlay does not
// record (pages/min) are replaced with session counts it does.
namespace DashboardMetrics {
constexpr ThemeMetrics makeValues() {
  ThemeMetrics v = MinimalMetrics::values;
  v.homeCoverHeight = 300;
  // Same tile height as Minimal: at 428 the seven-row home menu (library
  // slot plus the shelf's Games/Apps) needed 308px under a menu top at 508
  // and the last row drew off the panel. 392 puts the menu top at 472,
  // where seven 40px rows fit with the side-padding margin to spare.
  v.homeCoverTileHeight = 392;
  v.menuRowHeight = 40;
  return v;
}

constexpr ThemeMetrics values = makeValues();
}  // namespace DashboardMetrics

class DashboardTheme : public MinimalTheme {
 public:
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           std::function<bool()> storeCoverBuffer) const override;
  int homeCoverThumbHeight(const GfxRenderer& renderer) const override;

 protected:
  bool homeMenuIcons() const override { return true; }

 public:
  void drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, bool inverted) const;
};
