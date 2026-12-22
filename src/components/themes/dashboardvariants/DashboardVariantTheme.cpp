#include "DashboardVariantTheme.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "components/themes/minimal/CalibratedThemeLayout.h"
#include "fontIds.h"

// Editorial / Stats / Poster: three home layouts over Dashboard's stats.
// Only the cover tile differs; menu, header, hints and lists stay Minimal's.

namespace {
constexpr int kGap = 14;

Rect padded(Rect content) {
  const int pad = std::min(DashboardVariantMetrics::values.contentSidePadding, std::max(0, content.width / 2));
  return Rect{content.x + pad, content.y, std::max(0, content.width - 2 * pad), content.height};
}

const char* titleOf(const RecentBook& book) { return book.title.empty() ? book.path.c_str() : book.title.c_str(); }

int drawWrapped(const GfxRenderer& r, int font, const char* text, Rect bounds, int maxLines, bool bold, bool black,
                bool centered = false) {
  const auto style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int lineH = r.getLineHeight(font);
  int y = bounds.y;
  for (const auto& line : r.wrappedText(font, text, bounds.width, maxLines, style)) {
    if (y + lineH > bounds.y + bounds.height) break;
    const int x = centered ? bounds.x + (bounds.width - r.getTextWidth(font, line.c_str(), style)) / 2 : bounds.x;
    r.drawText(font, x, y, line.c_str(), black, style);
    y += lineH;
  }
  return y;
}

void drawCentered(const GfxRenderer& r, int font, const char* text, Rect bounds, bool bold, bool black) {
  const auto style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const auto visible = r.truncatedText(font, text, bounds.width, style);
  r.drawText(font, bounds.x + (bounds.width - r.getTextWidth(font, visible.c_str(), style)) / 2, bounds.y,
             visible.c_str(), black, style);
}

void drawProgress(const GfxRenderer& r, Rect bar, int progress, bool inverted) {
  progress = std::clamp(progress, 0, 100);
  const int fillW = bar.width * progress / 100;
  if (inverted) {
    r.drawRect(bar.x, bar.y, bar.width, bar.height, false);
    if (fillW > 0) r.fillRect(bar.x, bar.y, fillW, bar.height, false);
  } else {
    r.fillRectDither(bar.x, bar.y, bar.width, bar.height, Color::LightGray);
    if (fillW > 0) r.fillRectDither(bar.x, bar.y, fillW, bar.height, Color::DarkGray);
  }
}

void statLine(const GfxRenderer& r, Rect row, const char* label, const char* value, bool black) {
  const auto visibleLabel = r.truncatedText(SMALL_FONT_ID, label, row.width / 2);
  r.drawText(SMALL_FONT_ID, row.x, row.y + 2, visibleLabel.c_str(), black);
  const auto visibleValue = r.truncatedText(UI_12_FONT_ID, value, row.width / 2, EpdFontFamily::BOLD);
  r.drawText(UI_12_FONT_ID, row.x + row.width - r.getTextWidth(UI_12_FONT_ID, visibleValue.c_str(), EpdFontFamily::BOLD),
             row.y, visibleValue.c_str(), black, EpdFontFamily::BOLD);
  r.drawLine(row.x, row.y + row.height - 1, row.x + row.width - 1, row.y + row.height - 1, black);
}

struct Values {
  char reading[32];
  char timeLeft[32];
  char daily[32];
  char streak[48];
  char finished[16];
  char percent[16];
};

Values valuesFor(const readingstats::HomeStats& s) {
  Values v{};
  MinimalTheme::formatDuration(s.bookSeconds, v.reading, sizeof(v.reading));
  const int p = s.progressPercent;
  if (p > 0 && p < 100 && s.bookSeconds >= 120) {
    MinimalTheme::formatDuration(
        static_cast<uint32_t>(static_cast<float>(s.bookSeconds) * (100 - p) / p + 0.5f), v.timeLeft,
        sizeof(v.timeLeft));
  } else {
    snprintf(v.timeLeft, sizeof(v.timeLeft), "-");
  }
  const bool hasSpan = s.bookStartDay > 0 && s.todayValid;
  const int32_t endDay = s.bookFinishedDay > 0 ? s.bookFinishedDay : s.today;
  const int32_t days = hasSpan ? std::max<int32_t>(1, endDay - s.bookStartDay + 1) : 0;
  if (hasSpan) {
    MinimalTheme::formatDuration(s.bookSeconds / static_cast<uint32_t>(days), v.daily, sizeof(v.daily));
  } else {
    snprintf(v.daily, sizeof(v.daily), "-");
  }
  MinimalTheme::formatStreak(s, v.streak, sizeof(v.streak));
  snprintf(v.finished, sizeof(v.finished), "%lu", static_cast<unsigned long>(s.completedBooks));
  if (p >= 0) {
    snprintf(v.percent, sizeof(v.percent), "%d%%", p);
  } else {
    snprintf(v.percent, sizeof(v.percent), "-");
  }
  return v;
}

void drawCover(const GfxRenderer& r, Rect cover, const RecentBook& book, bool inverted, bool& coverRendered,
               bool& coverBufferStored, const std::function<bool()>& store) {
  if (coverRendered) return;
  MinimalTheme::drawBookCover(r, cover, book, inverted);
  coverBufferStored = store ? store() : false;
  coverRendered = coverBufferStored;
}

void drawEditorial(const GfxRenderer& r, Rect c, const RecentBook& book, bool inverted, bool& rendered, bool& stored,
                   const std::function<bool()>& store) {
  const bool black = !inverted;
  const auto& stats = MinimalTheme::homeStatsFor(book.path);
  const Values v = valuesFor(stats);
  char kicker[64];
  snprintf(kicker, sizeof(kicker), "%s  ·  %s", tr(STR_CONTINUE_READING), v.percent);
  r.drawText(SMALL_FONT_ID, c.x, c.y, r.truncatedText(SMALL_FONT_ID, kicker, c.width).c_str(), black);
  int y = c.y + r.getLineHeight(SMALL_FONT_ID) + 6;
  y = drawWrapped(r, NOTOSANS_18_FONT_ID, titleOf(book), Rect{c.x, y, c.width, 2 * r.getLineHeight(NOTOSANS_18_FONT_ID)},
                  2, true, black);
  if (!book.author.empty()) {
    y = drawWrapped(r, UI_12_FONT_ID, book.author.c_str(), Rect{c.x, y + 2, c.width, r.getLineHeight(UI_12_FONT_ID)},
                    1, false, black);
  }
  y += 8;
  r.drawLine(c.x, y, c.x + c.width - 1, y, 2, black);
  y += 12;
  const int blockH = std::max(0, c.y + c.height - y);
  const Rect cover = CalibratedThemeLayout::fitCover(Rect{c.x, y, c.width * 2 / 5, blockH}, 150, 225, false);
  drawCover(r, cover, book, inverted, rendered, stored, store);
  const Rect statsRect{cover.x + cover.width + kGap, y, std::max(0, c.x + c.width - cover.x - cover.width - kGap),
                       blockH};
  const int rowH = blockH / 4;
  if (rowH >= r.getLineHeight(UI_12_FONT_ID)) {
    statLine(r, Rect{statsRect.x, y, statsRect.width, rowH}, tr(STR_STATS_TIME_LBL), v.reading, black);
    statLine(r, Rect{statsRect.x, y + rowH, statsRect.width, rowH}, tr(STR_TIME_LEFT_SHORT), v.timeLeft, black);
    statLine(r, Rect{statsRect.x, y + 2 * rowH, statsRect.width, rowH}, tr(STR_STATS_DAILY_AVG_LBL), v.daily, black);
    statLine(r, Rect{statsRect.x, y + 3 * rowH, statsRect.width, rowH}, tr(STR_STATS_BOOKS_FINISHED), v.finished,
             black);
  }
}

void drawTile(const GfxRenderer& r, Rect tile, const char* value, const char* label, bool black) {
  r.drawRoundedRect(tile.x, tile.y, tile.width, tile.height, 1, 8, black);
  const int pad = 10;
  const auto visibleValue = r.truncatedText(NOTOSANS_16_FONT_ID, value, tile.width - 2 * pad, EpdFontFamily::BOLD);
  r.drawText(NOTOSANS_16_FONT_ID, tile.x + pad, tile.y + 8, visibleValue.c_str(), black, EpdFontFamily::BOLD);
  const auto visibleLabel = r.truncatedText(SMALL_FONT_ID, label, tile.width - 2 * pad);
  r.drawText(SMALL_FONT_ID, tile.x + pad, tile.y + tile.height - r.getLineHeight(SMALL_FONT_ID) - 8,
             visibleLabel.c_str(), black);
}

void drawStats(const GfxRenderer& r, Rect c, const RecentBook& book, bool inverted, bool& rendered, bool& stored,
               const std::function<bool()>& store) {
  const bool black = !inverted;
  const auto& stats = MinimalTheme::homeStatsFor(book.path);
  const Values v = valuesFor(stats);
  const int topH = std::min(200, c.height * 52 / 100);
  const Rect cover = CalibratedThemeLayout::fitCover(Rect{c.x, c.y, c.width * 2 / 5, topH}, 133, 200, false);
  drawCover(r, cover, book, inverted, rendered, stored, store);
  const Rect side{cover.x + cover.width + kGap, c.y, std::max(0, c.x + c.width - cover.x - cover.width - kGap), topH};
  r.drawText(NOTOSANS_18_FONT_ID, side.x, side.y, v.percent, black, EpdFontFamily::BOLD);
  int y = side.y + r.getLineHeight(NOTOSANS_18_FONT_ID) + 6;
  y = drawWrapped(r, UI_12_FONT_ID, titleOf(book),
                  Rect{side.x, y, side.width, std::max(0, side.y + side.height - y)}, 3, true, black);
  if (!book.author.empty() && y + r.getLineHeight(SMALL_FONT_ID) <= side.y + side.height) {
    r.drawText(SMALL_FONT_ID, side.x, y + 2,
               r.truncatedText(SMALL_FONT_ID, book.author.c_str(), side.width).c_str(), black);
  }
  y = c.y + topH + 12;
  drawProgress(r, Rect{c.x, y, c.width, 6}, stats.progressPercent, inverted);
  y += 6 + 12;
  const int tileGap = 10;
  const int tileW = (c.width - tileGap) / 2;
  const int tileH = std::max(0, (c.y + c.height - y - tileGap) / 2);
  if (tileH < 48) return;
  drawTile(r, Rect{c.x, y, tileW, tileH}, v.reading, tr(STR_STATS_TIME_LBL), black);
  char wpm[16];
  if (stats.bookWpm > 0) {
    snprintf(wpm, sizeof(wpm), "%lu", static_cast<unsigned long>(stats.bookWpm));
  } else {
    snprintf(wpm, sizeof(wpm), "-");
  }
  drawTile(r, Rect{c.x + tileW + tileGap, y, tileW, tileH}, wpm, tr(STR_STATS_WPM_LBL), black);
  drawTile(r, Rect{c.x, y + tileH + tileGap, tileW, tileH}, v.daily, tr(STR_STATS_DAILY_AVG_LBL), black);
  drawTile(r, Rect{c.x + tileW + tileGap, y + tileH + tileGap, tileW, tileH}, v.finished,
           tr(STR_STATS_BOOKS_FINISHED), black);
}

void drawPoster(const GfxRenderer& r, Rect c, const RecentBook& book, bool inverted, bool& rendered, bool& stored,
                const std::function<bool()>& store) {
  const bool black = !inverted;
  const auto& stats = MinimalTheme::homeStatsFor(book.path);
  const Values v = valuesFor(stats);
  drawCentered(r, SMALL_FONT_ID, tr(STR_CONTINUE_READING), Rect{c.x, c.y, c.width, r.getLineHeight(SMALL_FONT_ID)},
               false, black);
  const int coverTop = c.y + r.getLineHeight(SMALL_FONT_ID) + 10;
  const int textReserve = 2 * r.getLineHeight(UI_12_FONT_ID) + r.getLineHeight(SMALL_FONT_ID) + 24;
  const int coverH = std::max(0, c.y + c.height - coverTop - textReserve);
  const Rect cover = CalibratedThemeLayout::fitCover(Rect{c.x, coverTop, c.width, coverH}, 160, 240, true);
  drawCover(r, cover, book, inverted, rendered, stored, store);
  int y = cover.y + cover.height + 12;
  y = drawWrapped(r, UI_12_FONT_ID, titleOf(book), Rect{c.x, y, c.width, 2 * r.getLineHeight(UI_12_FONT_ID)}, 2, true,
                  black, true);
  char meta[96];
  snprintf(meta, sizeof(meta), "%s  ·  %s %s  ·  %s", v.percent, tr(STR_TIME_LEFT_SHORT), v.timeLeft, v.streak);
  if (y + 4 + r.getLineHeight(SMALL_FONT_ID) <= c.y + c.height) {
    drawCentered(r, SMALL_FONT_ID, meta, Rect{c.x, y + 4, c.width, r.getLineHeight(SMALL_FONT_ID)}, false, black);
  }
}

void drawKind(DashboardVariantTheme::Kind kind, const GfxRenderer& r, Rect content, const RecentBook& book,
              bool inverted, bool& rendered, bool& stored, const std::function<bool()>& store) {
  const Rect c = padded(content);
  if (c.width <= 0 || c.height <= 0) return;
  switch (kind) {
    case DashboardVariantTheme::Kind::Editorial:
      drawEditorial(r, c, book, inverted, rendered, stored, store);
      break;
    case DashboardVariantTheme::Kind::Stats:
      drawStats(r, c, book, inverted, rendered, stored, store);
      break;
    case DashboardVariantTheme::Kind::Poster:
      drawPoster(r, c, book, inverted, rendered, stored, store);
      break;
  }
}
}  // namespace

int DashboardVariantTheme::homeCoverThumbHeight(const GfxRenderer& renderer) const {
  (void)renderer;
  return MinimalMetrics::values.homeCoverHeight;
}

void DashboardVariantTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect,
                                                const std::vector<RecentBook>& recentBooks, const int selectorIndex,
                                                bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                                                std::function<bool()> storeCoverBuffer) const {
  (void)selectorIndex;
  (void)bufferRestored;
  const Rect content = CalibratedThemeLayout::content(renderer, rect, true);
  if (recentBooks.empty()) {
    const Rect c = padded(content);
    renderer.drawRoundedRect(c.x, c.y, c.width, c.height, 1, 8, true);
    drawCentered(renderer, UI_12_FONT_ID, tr(STR_CONTINUE_READING),
                 Rect{c.x, c.y + c.height / 2, c.width, renderer.getLineHeight(UI_12_FONT_ID)}, false, true);
    coverRendered = false;
    coverBufferStored = false;
    return;
  }
  drawKind(kind_, renderer, content, recentBooks[0], false, coverRendered, coverBufferStored, storeCoverBuffer);
}

void DashboardVariantTheme::drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book,
                                            const bool inverted) const {
  renderer.clearScreen(inverted ? 0x00 : 0xFF);
  const Rect content =
      CalibratedThemeLayout::sleep(renderer, DashboardVariantMetrics::values.homeTopPadding);
  bool rendered = false;
  bool stored = false;
  drawKind(kind_, renderer, content, book, inverted, rendered, stored, nullptr);
}
