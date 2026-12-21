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
  v.homeCoverTileHeight = 428;
  v.menuRowHeight = 40;
  return v;
}

constexpr ThemeMetrics values = makeValues();
}  // namespace DashboardMetrics

class DashboardTheme : public MinimalTheme {
 public:
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                           bool& bufferRestored, std::function<bool()> storeCoverBuffer) const override;
  int homeCoverThumbHeight(const GfxRenderer& renderer) const override;

  void drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, bool inverted) const;
};
