#include "LyraCarouselTheme.h"

#include <GfxRenderer.h>
#include <HalStorage.h>

#include <algorithm>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "components/UITheme.h"
#include "components/icons/cover.h"
#include "fontIds.h"
#include "util/CrossInkPortCore.h"

namespace {
constexpr int kVisibleCovers = 3;
constexpr int kPadding = 8;
constexpr int kCornerRadius = 6;
}  // namespace

int LyraCarouselTheme::homeCoverThumbHeight(const GfxRenderer& renderer) const {
  const int tileWidth = (renderer.getScreenWidth() - 2 * LyraCarouselMetrics::values.contentSidePadding) / kVisibleCovers;
  return std::max(LyraCarouselMetrics::values.homeCoverHeight, (tileWidth - 2 * kPadding) * 5 / 3 + 2);
}

void LyraCarouselTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect,
                                            const std::vector<RecentBook>& recentBooks, const int selectorIndex,
                                            bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                                            std::function<bool()> /*storeCoverBuffer*/) const {
  // The window slides with the selector, so the stored-cover buffer the
  // other Lyra themes use would freeze the wrong three covers; thumbs
  // are drawn fresh each render instead.
  coverRendered = false;
  coverBufferStored = false;
  bufferRestored = false;

  if (recentBooks.empty()) {
    drawEmptyRecents(renderer, rect);
    return;
  }

  const int count = static_cast<int>(recentBooks.size());
  const int windowStart = crossinkport::carouselWindowStart(selectorIndex, count, kVisibleCovers);
  const int tileWidth = (rect.width - 2 * LyraCarouselMetrics::values.contentSidePadding) / kVisibleCovers;
  const int tileY = rect.y;
  const int coverHeight = LyraCarouselMetrics::values.homeCoverHeight;

  for (int col = 0; col < kVisibleCovers; col++) {
    const int index = windowStart + col;
    if (index >= count) break;
    const int tileX = rect.x + LyraCarouselMetrics::values.contentSidePadding + tileWidth * col;
    const bool selected = selectorIndex == index;

    bool hasCover = false;
    if (!recentBooks[index].coverBmpPath.empty()) {
      const std::string coverBmpPath =
          UITheme::getCoverThumbPath(recentBooks[index].coverBmpPath, homeCoverThumbHeight(renderer));
      HalFile file;
      if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok) {
          drawCoverThumbFill(renderer, bitmap,
                             Rect{tileX + kPadding, tileY + kPadding, tileWidth - 2 * kPadding, coverHeight});
          hasCover = true;
        }
        file.close();
      }
    }
    renderer.drawRect(tileX + kPadding, tileY + kPadding, tileWidth - 2 * kPadding, coverHeight, true);
    if (!hasCover) {
      renderer.fillRect(tileX + kPadding, tileY + kPadding + coverHeight / 3, tileWidth - 2 * kPadding,
                        2 * coverHeight / 3, true);
      renderer.drawIcon(CoverIcon, tileX + kPadding + 24, tileY + kPadding + 24, 32);
    }

    const int maxLineWidth = tileWidth - 2 * kPadding;
    const auto titleLines = renderer.wrappedText(SMALL_FONT_ID, recentBooks[index].title.c_str(), maxLineWidth, 2);
    const int titleLineHeight = renderer.getLineHeight(SMALL_FONT_ID);
    const int titleBoxHeight = static_cast<int>(titleLines.size()) * titleLineHeight + kPadding + 5;
    if (selected) {
      renderer.fillRoundedRect(tileX, tileY, tileWidth, kPadding, kCornerRadius, true, true, false, false,
                               Color::LightGray);
      renderer.fillRectDither(tileX, tileY + kPadding, kPadding, coverHeight, Color::LightGray);
      renderer.fillRectDither(tileX + tileWidth - kPadding, tileY + kPadding, kPadding, coverHeight,
                              Color::LightGray);
      renderer.fillRoundedRect(tileX, tileY + coverHeight + kPadding, tileWidth, titleBoxHeight, kCornerRadius,
                               false, false, true, true, Color::LightGray);
    }
    int currentY = tileY + coverHeight + kPadding + 5;
    for (const auto& line : titleLines) {
      renderer.drawText(SMALL_FONT_ID, tileX + kPadding, currentY, line.c_str(), true);
      currentY += titleLineHeight;
    }
  }
}
