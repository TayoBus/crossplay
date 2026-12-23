#include "DashboardTheme.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "apps_local/readingstats/ReadingStatsCore.h"
#include "components/UITheme.h"
#include "components/icons/streak.h"
#include "components/themes/minimal/CalibratedThemeLayout.h"
#include "fontIds.h"

// Ported from CrossInk's DashboardTheme (uxjulia/CrossInk), adapted to
// CrossPlay's home tile and reading-stats log. See MinimalTheme.cpp.

namespace {
constexpr int kCoverCornerRadius = 8;
constexpr int kStatsColumnWidth = 105;
constexpr int kStatsColumnWidthWide = 120;
constexpr int kCoverStatsGap = 15;
constexpr int kTitleTopGap = 16;
constexpr int kTitleChapterGap = 8;
constexpr int kFooterIconSize = 24;
constexpr int kFooterIconTextGap = 18;
constexpr int kStatsValueLabelGap = 1;
constexpr int kFooterPairGap = 12;

int readerTypeTextWidth(const int footerWidth) {
  return std::max(1, footerWidth / 2 - kFooterPairGap - kFooterIconSize - kFooterIconTextGap);
}

// Reserve room for the tallest reader-type label (CrossInk v2.1.0 fix):
// long labels wrap and center instead of truncating, and reserving the
// tallest keeps the cover from moving when the dominant bucket changes.
int readerTypeFooterHeight(const GfxRenderer& renderer, const int footerWidth) {
  const int width = readerTypeTextWidth(footerWidth);
  int lines = 1;
  for (const StrId id :
       {StrId::STR_STATS_NEW_READER, StrId::STR_STATS_MORNING_READER, StrId::STR_STATS_AFTERNOON_READER,
        StrId::STR_STATS_EVENING_READER, StrId::STR_STATS_NIGHT_READER}) {
    lines = std::max(
        lines, static_cast<int>(renderer.wrappedText(UI_10_FONT_ID, I18n::getInstance().get(id), width, 4).size()));
  }
  return std::max(kFooterIconSize, lines * renderer.getLineHeight(UI_10_FONT_ID));
}

bool isWideScreen(const GfxRenderer& renderer) { return renderer.getScreenWidth() >= 560; }

struct DashboardLayout {
  Rect cover;
  Rect stats;
  Rect text;
  Rect footer;
};

DashboardLayout layoutForContent(const GfxRenderer& renderer, Rect content) {
  // The stats column and footer right-align to the content's right edge, so
  // the content itself carries the side padding (as Lyra's home tile does);
  // flush to the panel edge they read as clipped on hardware.
  const int sidePad = std::min(DashboardMetrics::values.contentSidePadding, std::max(0, content.width / 2));
  content.x += sidePad;
  content.width -= 2 * sidePad;
  const int footerH = halClock.isAvailable() ? readerTypeFooterHeight(renderer, content.width)
                                             : std::max(kFooterIconSize, renderer.getLineHeight(UI_10_FONT_ID));
  const Rect footer{content.x, content.y + content.height - footerH, content.width, footerH};
  const int textBottom = footer.y - kTitleChapterGap;
  const int textH = 2 * renderer.getLineHeight(UI_12_FONT_ID) + kTitleTopGap;  // title + author
  const int blockH = std::max(0, std::min(DashboardMetrics::values.homeCoverHeight, textBottom - content.y - textH));
  const int statsW = std::min(content.width, isWideScreen(renderer) ? kStatsColumnWidthWide : kStatsColumnWidth);
  const Rect coverArea{content.x, content.y, std::max(0, content.width - statsW - kCoverStatsGap), blockH};
  const Rect cover = CalibratedThemeLayout::fitCover(coverArea, DashboardMetrics::values.homeCoverHeight * 2 / 3,
                                                     DashboardMetrics::values.homeCoverHeight, false);
  const int statsLeft = cover.x + cover.width + kCoverStatsGap;
  const Rect stats{statsLeft, content.y, std::max(0, content.x + content.width - statsLeft), blockH};
  const int textY = content.y + blockH + kTitleTopGap;
  return {cover, stats, Rect{content.x, textY, content.width, std::max(0, textBottom - textY)}, footer};
}

void drawRightAlignedText(const GfxRenderer& renderer, const int fontId, const Rect& bounds, const int y,
                          const char* text, const bool bold, const bool black) {
  const EpdFontFamily::Style style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const auto visible = renderer.truncatedText(fontId, text, bounds.width, style);
  const int width = renderer.getTextWidth(fontId, visible.c_str(), style);
  renderer.drawText(fontId, bounds.x + bounds.width - width, y, visible.c_str(), black, style);
}

int statsBlockHeight(const GfxRenderer& renderer) {
  return renderer.getLineHeight(UI_12_FONT_ID) + kStatsValueLabelGap + renderer.getLineHeight(SMALL_FONT_ID);
}

void drawStatsRow(const GfxRenderer& renderer, const Rect& bounds, const int y, const char* value, const char* label,
                  const bool black) {
  if (y < bounds.y || y + statsBlockHeight(renderer) > bounds.y + bounds.height) return;
  drawRightAlignedText(renderer, UI_12_FONT_ID, bounds, y, value, true, black);
  drawRightAlignedText(renderer, SMALL_FONT_ID, bounds, y + renderer.getLineHeight(UI_12_FONT_ID) + kStatsValueLabelGap,
                       label, false, black);
}

void formatShortDate(const int32_t day, char* buf, const size_t len) {
  if (day <= 0) {
    snprintf(buf, len, "-");
    return;
  }
  readingstats::formatDay(day, buf, len);
}

void drawDashboardStats(const GfxRenderer& renderer, const Rect& bounds, const readingstats::HomeStats& stats,
                        const bool black) {
  const int blockH = statsBlockHeight(renderer);
  constexpr int kRowCount = 6;
  const auto rowY = [&](const int index) {
    // A short tile (the home menu needs its rows too) cannot hold six full
    // blocks: compress the pitch so the last row still draws instead of
    // being dropped by drawStatsRow's bounds guard. The glyphs leave enough
    // of each line height empty that the rows do not touch.
    if (bounds.height < blockH * kRowCount) {
      const int pitch = std::max(0, (bounds.height - blockH) / (kRowCount - 1));
      return bounds.y + index * pitch;
    }
    const int remainingH = bounds.height - blockH * kRowCount;
    const int gap = remainingH / (kRowCount - 1);
    const int remainder = remainingH % (kRowCount - 1);
    return bounds.y + index * (blockH + gap) + std::min(index, remainder);
  };

  char value[40];
  char label[48];
  char date[24];
  int row = 0;

  MinimalTheme::formatDuration(stats.bookSeconds, value, sizeof(value));
  drawStatsRow(renderer, bounds, rowY(row++), value, tr(STR_STATS_TIME_LBL), black);

  const bool finished = stats.bookFinishedDay > 0;
  const int progress = stats.progressPercent;
  if (!finished && progress > 0 && progress < 100 && stats.bookSeconds >= 120) {
    const uint32_t estimate =
        static_cast<uint32_t>(static_cast<float>(stats.bookSeconds) * (100 - progress) / progress + 0.5f);
    MinimalTheme::formatDuration(estimate, value, sizeof(value));
  } else {
    snprintf(value, sizeof(value), "-");
  }
  drawStatsRow(renderer, bounds, rowY(row++), value, tr(STR_TIME_LEFT_SHORT), black);

  if (progress >= 0) {
    snprintf(value, sizeof(value), "%d%%", progress);
  } else {
    snprintf(value, sizeof(value), "-");
  }
  drawStatsRow(renderer, bounds, rowY(row++), value, tr(STR_STATS_PROGRESS_LBL), black);

  const bool hasSpan = stats.bookStartDay > 0 && stats.todayValid;
  const int32_t endDay = finished ? stats.bookFinishedDay : stats.today;
  const int32_t daysReading = hasSpan ? std::max<int32_t>(1, endDay - stats.bookStartDay + 1) : 0;
  if (hasSpan) {
    MinimalTheme::formatDuration(stats.bookSeconds / static_cast<uint32_t>(daysReading), value, sizeof(value));
  } else {
    snprintf(value, sizeof(value), "-");
  }
  drawStatsRow(renderer, bounds, rowY(row++), value, tr(STR_STATS_DAILY_AVG_LBL), black);

  if (stats.bookWpm > 0) {
    snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(stats.bookWpm));
  } else {
    snprintf(value, sizeof(value), "-");
  }
  drawStatsRow(renderer, bounds, rowY(row++), value, tr(STR_STATS_WPM_LBL), black);

  if (finished) {
    formatShortDate(stats.bookFinishedDay, value, sizeof(value));
    drawStatsRow(renderer, bounds, rowY(row), value, tr(STR_STATS_FINISHED_DATE), black);
  } else if (hasSpan && progress > 0 && progress < 100 && stats.bookSeconds > 0) {
    // Calendar pace: reading seconds per elapsed day, projected forward.
    const float pacePerDay = static_cast<float>(stats.bookSeconds) / static_cast<float>(daysReading);
    const float secondsLeft = static_cast<float>(stats.bookSeconds) * (100 - progress) / progress;
    const int32_t finishDay = stats.today + static_cast<int32_t>(secondsLeft / pacePerDay + 0.5f);
    formatShortDate(finishDay, value, sizeof(value));
    drawStatsRow(renderer, bounds, rowY(row), value, tr(STR_STATS_EST_FINISH_DATE), black);
  } else {
    formatShortDate(stats.bookStartDay, date, sizeof(date));
    snprintf(label, sizeof(label), "%s %s", tr(STR_STATS_STARTED), date);
    snprintf(value, sizeof(value), "%ld %s", static_cast<long>(daysReading),
             daysReading == 1 ? tr(STR_STATS_DAY) : tr(STR_STATS_DAYS));
    drawStatsRow(renderer, bounds, rowY(row), hasSpan ? value : "-", label, black);
  }
}

void drawIconLabel(const GfxRenderer& renderer, const uint8_t* icon, const int iconX, const int centerY,
                   const char* label, const int maxTextW, const bool inverted) {
  const std::string visible = renderer.truncatedText(UI_10_FONT_ID, label, maxTextW);
  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  MinimalTheme::drawIconInk(renderer, icon, iconX, centerY - kFooterIconSize / 2, kFooterIconSize, inverted);
  renderer.drawText(UI_10_FONT_ID, iconX + kFooterIconSize + kFooterIconTextGap, centerY - lineH / 2, visible.c_str(),
                    !inverted);
}

void drawRightAlignedIconLabel(const GfxRenderer& renderer, const uint8_t* icon, const int rightX, const int centerY,
                               const char* label, const int maxTextW, const bool inverted) {
  const auto lines = renderer.wrappedText(UI_10_FONT_ID, label, maxTextW, 4);
  int labelW = 0;
  for (const auto& line : lines) labelW = std::max(labelW, renderer.getTextWidth(UI_10_FONT_ID, line.c_str()));
  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int textX = rightX - labelW;
  MinimalTheme::drawIconInk(renderer, icon, textX - kFooterIconTextGap - kFooterIconSize, centerY - kFooterIconSize / 2,
                            kFooterIconSize, inverted);
  int y = centerY - static_cast<int>(lines.size()) * lineH / 2;
  for (const auto& line : lines) {
    const int w = renderer.getTextWidth(UI_10_FONT_ID, line.c_str());
    renderer.drawText(UI_10_FONT_ID, textX + (labelW - w) / 2, y, line.c_str(), !inverted);
    y += lineH;
  }
}

void drawFooterStats(const GfxRenderer& renderer, const Rect& footer, const readingstats::HomeStats& stats,
                     const bool inverted) {
  const int centerY = footer.y + footer.height / 2;
  const int halfW = footer.width / 2;
  constexpr int pairGap = kFooterPairGap;
  if (!halClock.isAvailable()) {
    char totalTime[40];
    char booksRead[16];
    MinimalTheme::formatDuration(stats.totalSeconds, totalTime, sizeof(totalTime));
    snprintf(booksRead, sizeof(booksRead), "%lu", static_cast<unsigned long>(stats.completedBooks));
    const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
    renderer.drawText(UI_10_FONT_ID, footer.x, centerY - lineH / 2,
                      renderer.truncatedText(UI_10_FONT_ID, totalTime, halfW - pairGap).c_str(), !inverted);
    drawRightAlignedText(renderer, UI_10_FONT_ID, footer, centerY - lineH / 2, booksRead, false, !inverted);
    return;
  }
  char streakBuf[48];
  MinimalTheme::formatStreak(stats, streakBuf, sizeof(streakBuf));
  const int maxTextW = std::max(1, halfW - pairGap - kFooterIconSize - kFooterIconTextGap);
  drawIconLabel(renderer, StreakIcon, footer.x, centerY, streakBuf, maxTextW, inverted);
  drawRightAlignedIconLabel(renderer, MinimalTheme::readerTypeIcon(stats), footer.x + footer.width, centerY,
                            MinimalTheme::readerTypeLabel(stats), maxTextW, inverted);
}

void drawBookText(const GfxRenderer& renderer, const Rect& text, const RecentBook& book, const bool black) {
  const char* title = book.title.empty() ? book.path.c_str() : book.title.c_str();
  auto titleLines = renderer.wrappedText(UI_12_FONT_ID, title, text.width, 2, EpdFontFamily::BOLD);
  const int lineH = renderer.getLineHeight(UI_12_FONT_ID);
  int textY = text.y;
  for (const auto& line : titleLines) {
    if (textY + lineH > text.y + text.height) break;
    renderer.drawText(UI_12_FONT_ID, text.x, textY, line.c_str(), black, EpdFontFamily::BOLD);
    textY += lineH;
  }
  if (!book.author.empty()) {
    auto authorLines = renderer.wrappedText(UI_12_FONT_ID, book.author.c_str(), text.width, 1);
    const int authorY = textY + kTitleChapterGap;
    if (!authorLines.empty() && authorY + lineH <= text.y + text.height) {
      renderer.drawText(UI_12_FONT_ID, text.x, authorY, authorLines[0].c_str(), black);
    }
  }
}

void drawDashboard(const GfxRenderer& renderer, const DashboardLayout& layout, const RecentBook& book,
                   const bool inverted, bool& coverRendered, bool& coverBufferStored,
                   const std::function<bool()>& storeCoverBuffer) {
  if (!coverRendered) {
    MinimalTheme::drawBookCover(renderer, layout.cover, book, inverted);
    coverBufferStored = storeCoverBuffer ? storeCoverBuffer() : false;
    coverRendered = coverBufferStored;
  }
  const readingstats::HomeStats& stats = MinimalTheme::homeStatsFor(book.path);
  drawDashboardStats(renderer, layout.stats, stats, !inverted);
  drawBookText(renderer, layout.text, book, !inverted);
  drawFooterStats(renderer, layout.footer, stats, inverted);
}
}  // namespace

int DashboardTheme::homeCoverThumbHeight(const GfxRenderer& renderer) const {
  (void)renderer;
  return MinimalMetrics::values.homeCoverHeight;
}

void DashboardTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                         const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                         bool& bufferRestored, std::function<bool()> storeCoverBuffer) const {
  (void)selectorIndex;
  (void)bufferRestored;
  const auto layout = layoutForContent(renderer, CalibratedThemeLayout::content(renderer, rect, true));
  if (layout.cover.width <= 0 || layout.cover.height <= 0) return;
  if (recentBooks.empty()) {
    renderer.drawRoundedRect(layout.cover.x, layout.cover.y, layout.cover.width, layout.cover.height, 1,
                             kCoverCornerRadius, true);
    coverRendered = false;
    coverBufferStored = false;
    return;
  }
  drawDashboard(renderer, layout, recentBooks[0], false, coverRendered, coverBufferStored, storeCoverBuffer);
}

void DashboardTheme::drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, const bool inverted) const {
  renderer.clearScreen(inverted ? 0x00 : 0xFF);
  const auto layout =
      layoutForContent(renderer, CalibratedThemeLayout::sleep(renderer, DashboardMetrics::values.homeTopPadding));
  if (layout.cover.width <= 0 || layout.cover.height <= 0) return;
  bool coverRendered = false;
  bool coverBufferStored = false;
  drawDashboard(renderer, layout, book, inverted, coverRendered, coverBufferStored, nullptr);
}
