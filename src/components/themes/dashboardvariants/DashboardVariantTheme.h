#pragma once

#include <cstdint>

#include "components/themes/dashboard/DashboardTheme.h"

// Three home layouts built on Dashboard's data (reading-stats log) and
// Minimal's chrome, sharing one implementation so the slot cost is the
// drawing code once, not three times. Metrics are Dashboard's: the 392px
// tile is what lets the seven-row home menu fit (see DashboardTheme.h).
namespace DashboardVariantMetrics {
constexpr ThemeMetrics values = DashboardMetrics::values;
}  // namespace DashboardVariantMetrics

class DashboardVariantTheme : public MinimalTheme {
 public:
  enum class Kind : uint8_t { Editorial, Stats, Poster };

  explicit DashboardVariantTheme(Kind kind) : kind_(kind) {}

  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                           bool& bufferRestored, std::function<bool()> storeCoverBuffer) const override;
  int homeCoverThumbHeight(const GfxRenderer& renderer) const override;

 protected:
  bool homeMenuIcons() const override { return true; }

 public:
  void drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, bool inverted) const;

 private:
  Kind kind_;
};
