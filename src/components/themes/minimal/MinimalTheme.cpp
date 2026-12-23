#include "MinimalTheme.h"

#include <Arduino.h>
#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

#include "CalibratedThemeLayout.h"
#include "RecentBooksStore.h"
#include "components/UITheme.h"
#include "components/icons/afternoon.h"
#include "components/icons/book24.h"
#include "components/icons/evening.h"
#include "components/icons/listIcons.h"
#include "components/icons/morning.h"
#include "components/icons/night.h"
#include "components/icons/streak.h"
#include "fontIds.h"

// Ported from CrossInk's MinimalTheme (uxjulia/CrossInk), adapted to
// CrossPlay: stats from the reading-stats log, cover thumbs by height, and
// the home cover tile above CrossPlay's standard menu instead of CrossInk's
// overlay panel. The compact file-browser list and tab bar are not ported:
// CrossPlay lists/tabs render through FreeInkUI tokens, which the metrics
// above already restyle (underline selection, bordered tabs).

namespace {
struct MinimalQuote {
  const char* text;
  const char* author;
};

constexpr MinimalQuote kQuotes[] = {
    {"\"Nobody can guess how a person's life or a people's fate may be changed by one book, or one poem, or even a "
     "single sentence.\"",
     "Ursula K. Le Guin"},
    {"\"I have always imagined that Paradise will be a kind of library.\"", "Jorge Luis Borges"},
    {"\"A reader lives a thousand lives before he dies. The man who never reads lives only one.\"",
     "George R.R. Martin"},
    {"\"So many books, so little time.\"", "Frank Zappa"},
    {"\"If you only read the books that everyone else is reading, you can only think what everyone else is thinking.\"",
     "Haruki Murakami"},
    {"\"Books are mirrors: you only see in them what you already have inside you.\"", "Carlos Ruiz Zafon"},
    {"\"Books are a uniquely portable magic.\"", "Stephen King"}};

constexpr int kCoverCornerRadius = 8;
constexpr int kProgressBarHeight = 6;
constexpr int kButtonCornerRadius = 6;
constexpr int kProgressBlockGap = 8;
constexpr int kProgressBarGap = 4;
constexpr int kProgressLabelGap = 5;
constexpr int kStatsIconSize = 24;
constexpr int kStatsFooterSideInset = 48;
constexpr int kMenuPanelRadius = 3;
constexpr int kMenuSelectionTriangleWidth = 14;
constexpr int kMenuSelectionTriangleHeight = 20;
constexpr int kMenuSelectionTriangleInset = 30;

uint8_t selectedQuoteIndex() {
  static bool initialized = false;
  static uint8_t index = 0;
  if (!initialized) {
    index = static_cast<uint8_t>((millis() / 137u) % (sizeof(kQuotes) / sizeof(kQuotes[0])));
    initialized = true;
  }
  return index;
}

int progressBlockHeight(const GfxRenderer& renderer) {
  return kProgressBlockGap + renderer.getLineHeight(UI_10_FONT_ID) * 2 + kProgressBarGap + kProgressBarHeight +
         kProgressLabelGap;
}

// Cover frame inside `content`, reserving the progress block below it.
Rect coverRectForContent(const GfxRenderer& renderer, Rect content, const bool statsSleep = false) {
  const int statsHeight = statsSleep ? std::max(kStatsIconSize, renderer.getLineHeight(UI_10_FONT_ID)) : 0;
  content.height = std::max(0, content.height - progressBlockHeight(renderer) - statsHeight);
  const int frameW = MinimalMetrics::values.homeCoverHeight * 4 / 5;
  return CalibratedThemeLayout::fitCover(content, frameW, MinimalMetrics::values.homeCoverHeight, true);
}

Rect fittedBitmapRect(const Bitmap& bitmap, const Rect& target) {
  if (bitmap.getWidth() <= 0 || bitmap.getHeight() <= 0 || target.width <= 0 || target.height <= 0) {
    return target;
  }
  const float scale = std::min(1.0f, std::min(static_cast<float>(target.width) / bitmap.getWidth(),
                                              static_cast<float>(target.height) / bitmap.getHeight()));
  const int drawnW = std::min(target.width, std::max(1, static_cast<int>(std::ceil(bitmap.getWidth() * scale))));
  const int drawnH = std::min(target.height, std::max(1, static_cast<int>(std::ceil(bitmap.getHeight() * scale))));
  return Rect{target.x + (target.width - drawnW) / 2, target.y + (target.height - drawnH) / 2, drawnW, drawnH};
}

void drawProgressBlock(const GfxRenderer& renderer, const Rect& coverRect, const readingstats::HomeStats& stats,
                       const bool inverted) {
  if (stats.bookSeconds == 0 && stats.progressPercent < 0) return;
  const int barW = coverRect.width;
  const int barX = coverRect.x;
  const int durationY = coverRect.y + coverRect.height + kProgressBlockGap;
  const int barY = durationY + renderer.getLineHeight(UI_10_FONT_ID) + kProgressBarGap;
  const bool textBlack = !inverted;

  if (stats.bookSeconds > 0) {
    char duration[32];
    MinimalTheme::formatDuration(stats.bookSeconds, duration, sizeof(duration));
    const auto visible = renderer.truncatedText(UI_10_FONT_ID, duration, barW);
    renderer.drawText(UI_10_FONT_ID, barX, durationY, visible.c_str(), textBlack);
  }
  if (stats.progressPercent < 0) return;

  const int progress = std::clamp(stats.progressPercent, 0, 100);
  const int fillW = (barW * progress) / 100;
  if (inverted) {
    renderer.drawRect(barX, barY, barW, kProgressBarHeight, false);
    if (fillW > 0) renderer.fillRect(barX, barY, fillW, kProgressBarHeight, false);
  } else {
    renderer.fillRectDither(barX, barY, barW, kProgressBarHeight, Color::LightGray);
    if (fillW > 0) renderer.fillRectDither(barX, barY, fillW, kProgressBarHeight, Color::DarkGray);
  }
  char progressLabel[12];
  snprintf(progressLabel, sizeof(progressLabel), "%d%%", progress);
  const int labelW = renderer.getTextWidth(UI_10_FONT_ID, progressLabel);
  renderer.drawText(UI_10_FONT_ID, barX + barW - labelW, barY + kProgressBarHeight + kProgressLabelGap, progressLabel,
                    textBlack);
}

void drawCenteredStatsRow(const GfxRenderer& renderer, const uint8_t* icon, const char* label, const int regionTop,
                          const int regionBottom, const bool inverted) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer);
  const int regionHeight = regionBottom - regionTop;
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int rowHeight = std::max(lineHeight, kStatsIconSize);
  if (regionHeight < rowHeight) return;
  const int availableWidth = std::max(1, safe.width - kStatsFooterSideInset * 2);
  const int iconTextGap = 10;
  const std::string text = renderer.truncatedText(UI_10_FONT_ID, label, availableWidth - kStatsIconSize - iconTextGap);
  const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, text.c_str());
  const int blockWidth = kStatsIconSize + iconTextGap + textWidth;
  const int iconX = safe.x + (safe.width - blockWidth) / 2;
  const int topY = regionTop + (regionHeight - rowHeight) / 2;
  MinimalTheme::drawIconInk(renderer, icon, iconX, topY + (rowHeight - kStatsIconSize) / 2, kStatsIconSize, inverted);
  renderer.drawText(UI_10_FONT_ID, iconX + kStatsIconSize + iconTextGap, topY + (rowHeight - lineHeight) / 2,
                    text.c_str(), !inverted);
}
}  // namespace

const readingstats::HomeStats& MinimalTheme::homeStatsFor(const std::string& bookPath) {
  // The log scan is a file pass; home re-renders on every selection move, so
  // cache per book for half a minute. Stats only change after a reading
  // session ends, which leaves home first.
  static readingstats::HomeStats cached;
  static std::string cachedPath;
  static uint32_t cachedAtMs = 0;
  static bool haveCache = false;
  const uint32_t now = millis();
  if (!haveCache || cachedPath != bookPath || now - cachedAtMs > 30000) {
    cached = readingstats::loadHomeStats(bookPath);
    cachedPath = bookPath;
    cachedAtMs = now;
    haveCache = true;
  }
  return cached;
}

void MinimalTheme::formatDuration(const uint32_t seconds, char* buf, const size_t len) {
  if (seconds < 60) {
    snprintf(buf, len, "%s", tr(STR_STATS_LESS_THAN_MIN));
    return;
  }
  const uint32_t minutes = (seconds + 30u) / 60u;
  if (minutes < 60) {
    snprintf(buf, len, "%lu min", static_cast<unsigned long>(minutes));
    return;
  }
  const uint32_t hours = minutes / 60u;
  const uint32_t remainder = minutes % 60u;
  if (remainder == 0) {
    snprintf(buf, len, "%luh", static_cast<unsigned long>(hours));
  } else {
    snprintf(buf, len, "%luh %lum", static_cast<unsigned long>(hours), static_cast<unsigned long>(remainder));
  }
}

namespace {
int dominantBucket(const readingstats::HomeStats& stats) {
  const auto& values = stats.timeOfDaySeconds;
  if (std::accumulate(values, values + 4, 0u) == 0) return -1;
  return static_cast<int>(std::distance(values, std::max_element(values, values + 4)));
}
}  // namespace

const char* MinimalTheme::readerTypeLabel(const readingstats::HomeStats& stats) {
  switch (dominantBucket(stats)) {
    case 0:
      return tr(STR_STATS_MORNING_READER);
    case 1:
      return tr(STR_STATS_AFTERNOON_READER);
    case 2:
      return tr(STR_STATS_EVENING_READER);
    case 3:
      return tr(STR_STATS_NIGHT_READER);
    default:
      return tr(STR_STATS_NEW_READER);
  }
}

const uint8_t* MinimalTheme::readerTypeIcon(const readingstats::HomeStats& stats) {
  switch (dominantBucket(stats)) {
    case 0:
      return MorningReaderIcon;
    case 1:
      return AfternoonReaderIcon;
    case 2:
      return EveningReaderIcon;
    case 3:
      return NightReaderIcon;
    default:
      return Book24Icon;
  }
}

void MinimalTheme::formatStreak(const readingstats::HomeStats& stats, char* buf, const size_t len) {
  if (stats.streak <= 0) {
    snprintf(buf, len, "%s", tr(STR_STATS_NO_STREAK));
    return;
  }
  snprintf(buf, len, tr(STR_STATS_DAY_STREAK_FORMAT), static_cast<unsigned>(stats.streak));
}

void MinimalTheme::drawIconInk(const GfxRenderer& renderer, const uint8_t* icon, const int x, const int y,
                               const int size, const bool white) {
  if (!white) {
    renderer.drawIcon(icon, x, y, size);
    return;
  }
  // drawIcon only plots black ink; white ink is the same bitmap through
  // drawPixel with state=false (bit==0 is ink, MSB-first, as in drawIcon).
  const int rowBytes = (size + 7) / 8;
  for (int row = 0; row < size; row++) {
    for (int col = 0; col < size; col++) {
      const uint8_t byte = icon[row * rowBytes + (col >> 3)];
      if (((byte >> (7 - (col & 7))) & 1) == 0) {
        renderer.drawPixel(x + (size - 1 - row), y + col, false);
      }
    }
  }
}

void MinimalTheme::drawMissingBookCover(const GfxRenderer& renderer, const Rect& coverRect, const RecentBook& book,
                                        const bool inverted) {
  const int placeholderHeight = std::min(coverRect.height, (coverRect.width * 3) / 2);
  const Rect placeholder{coverRect.x, coverRect.y + (coverRect.height - placeholderHeight) / 2, coverRect.width,
                         placeholderHeight};
  const bool ink = !inverted;
  renderer.fillRoundedRect(placeholder.x, placeholder.y, placeholder.width, placeholder.height, kCoverCornerRadius,
                           inverted ? Color::Black : Color::White);
  renderer.drawRoundedRect(placeholder.x, placeholder.y, placeholder.width, placeholder.height, 1,
                           kCoverCornerRadius, ink);
  const int dividerY = placeholder.y + placeholder.height / 3;
  renderer.drawLine(placeholder.x, dividerY, placeholder.x + placeholder.width - 1, dividerY, ink);

  constexpr int iconSize = 32;
  const int iconX = placeholder.x + (placeholder.width - iconSize) / 2;
  const int iconY = placeholder.y + (placeholder.height / 3 - iconSize) / 2;
  // Lucide bits are normal-orientation (bit==0 is ink); drawIcon would
  // rotate them, so plot directly.
  const int rowBytes = (iconSize + 7) / 8;
  for (int row = 0; row < iconSize; row++) {
    for (int col = 0; col < iconSize; col++) {
      const uint8_t byte = icon_book_open_32_bits[row * rowBytes + (col >> 3)];
      if (((byte >> (7 - (col & 7))) & 1) == 0) {
        renderer.drawPixel(iconX + col, iconY + row, ink);
      }
    }
  }

  constexpr int textPadding = 16;
  constexpr int textVerticalPadding = 22;
  constexpr int titleAuthorGap = 28;
  const int textW = placeholder.width - textPadding * 2;
  const std::string& titleText = book.title.empty() ? book.path : book.title;
  const int titleLineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int authorLineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const bool hasAuthor = !book.author.empty();
  auto authorLines =
      hasAuthor ? renderer.wrappedText(UI_10_FONT_ID, book.author.c_str(), textW, 2) : std::vector<std::string>{};
  const int lowerAreaHeight = placeholder.y + placeholder.height - dividerY;
  const int authorBlockHeight = authorLineHeight * static_cast<int>(authorLines.size());
  const int authorGap = authorLines.empty() ? 0 : titleAuthorGap;
  const int availableTitleHeight = lowerAreaHeight - textVerticalPadding * 2 - authorBlockHeight - authorGap;
  const int maxTitleLines = std::clamp(availableTitleHeight / titleLineHeight, 1, 4);
  auto titleLines = renderer.wrappedText(UI_12_FONT_ID, titleText.c_str(), textW, maxTitleLines);

  const int titleBlockHeight = titleLineHeight * static_cast<int>(titleLines.size());
  const int totalTextHeight = titleBlockHeight + authorBlockHeight + authorGap;
  int textY = dividerY + std::max(textVerticalPadding, (lowerAreaHeight - totalTextHeight) / 2);
  for (const auto& line : titleLines) {
    if (textY + titleLineHeight > placeholder.y + placeholder.height) break;
    const int lineW = renderer.getTextWidth(UI_12_FONT_ID, line.c_str());
    renderer.drawText(UI_12_FONT_ID, placeholder.x + (placeholder.width - lineW) / 2, textY, line.c_str(), ink);
    textY += titleLineHeight;
  }
  if (!authorLines.empty()) {
    textY += titleAuthorGap;
    for (const auto& line : authorLines) {
      if (textY + authorLineHeight > placeholder.y + placeholder.height) break;
      const int lineW = renderer.getTextWidth(UI_10_FONT_ID, line.c_str());
      renderer.drawText(UI_10_FONT_ID, placeholder.x + (placeholder.width - lineW) / 2, textY, line.c_str(), ink);
      textY += authorLineHeight;
    }
  }
}

void MinimalTheme::drawBookCover(const GfxRenderer& renderer, const Rect& coverRect, const RecentBook& book,
                                 const bool inverted) {
  bool hasCover = false;
  if (!book.coverBmpPath.empty()) {
    const std::string coverBmpPath =
        UITheme::getCoverThumbPath(book.coverBmpPath, MinimalMetrics::values.homeCoverHeight);
    HalFile file;
    if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok) {
        const Rect bitmapRect = fittedBitmapRect(bitmap, coverRect);
        renderer.fillRoundedRect(coverRect.x, coverRect.y, coverRect.width, coverRect.height, kCoverCornerRadius,
                                 inverted ? Color::Black : Color::White);
        renderer.fillRoundedRect(bitmapRect.x, bitmapRect.y, bitmapRect.width, bitmapRect.height,
                                 kCoverCornerRadius, Color::White);
        renderer.drawBitmap(bitmap, bitmapRect.x, bitmapRect.y, bitmapRect.width, bitmapRect.height);
        renderer.maskRoundedRectOutsideCorners(bitmapRect.x, bitmapRect.y, bitmapRect.width, bitmapRect.height,
                                               kCoverCornerRadius, inverted ? Color::Black : Color::White);
        renderer.drawRoundedRect(bitmapRect.x, bitmapRect.y, bitmapRect.width, bitmapRect.height, 1,
                                 kCoverCornerRadius, !inverted);
        hasCover = true;
      }
      file.close();
    }
  }
  if (!hasCover) drawMissingBookCover(renderer, coverRect, book, inverted);
}

void MinimalTheme::drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle,
                              const bool backButton) const {
  // CrossInk's Minimal header: bold title left, thick rule under the band,
  // status strip on top. CrossPlay's FUI header already draws that shape
  // from the metrics (left title, 3px underline); only the home band, which
  // carries no title, gets the plain rule CrossInk draws there.
  if (title != nullptr && title[0] != '\0') {
    LyraTheme::drawHeader(renderer, rect, title, subtitle, backButton);
    return;
  }
  LyraTheme::drawHeader(renderer, rect, nullptr, subtitle, backButton);
  renderer.drawLine(0, rect.y + rect.height - 3, renderer.getScreenWidth() - 1, rect.y + rect.height - 3, 3, true);
}

void MinimalTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                   const char* btn4) const {
  if (gpio.hasTouch()) return;
  const GfxRenderer::Orientation origOrientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  const int pageHeight = renderer.getScreenHeight();
  constexpr int buttonWidth = 80;
  constexpr int smallButtonHeight = 15;
  constexpr int buttonHeight = MinimalMetrics::values.buttonHintsHeight;
  constexpr int textYOffset = 7;
  constexpr int narrowButtonPositions[] = {58, 146, 254, 342};
  constexpr int wideButtonPositions[] = {65, 157, 291, 383};
  const int* buttonPositions = renderer.getScreenWidth() >= 528 ? wideButtonPositions : narrowButtonPositions;
  const char* labels[] = {btn1, btn2, btn3, btn4};

  for (int i = 0; i < 4; i++) {
    const int x = buttonPositions[i];
    if (labels[i] != nullptr && labels[i][0] != '\0') {
      renderer.fillRoundedRect(x, pageHeight - buttonHeight, buttonWidth, buttonHeight, kButtonCornerRadius,
                               Color::White);
      renderer.drawRoundedRect(x, pageHeight - buttonHeight, buttonWidth, buttonHeight, 1, kButtonCornerRadius, true,
                               true, false, false, true);
      drawHintLabel(renderer, SMALL_FONT_ID, labels[i], x, buttonWidth, pageHeight - buttonHeight, buttonHeight);
    } else if (labels[i] != nullptr) {
      renderer.fillRoundedRect(x, pageHeight - smallButtonHeight, buttonWidth, smallButtonHeight, kButtonCornerRadius,
                               Color::White);
      renderer.drawRoundedRect(x, pageHeight - smallButtonHeight, buttonWidth, smallButtonHeight, 1,
                               kButtonCornerRadius, true, true, false, false, true);
    }
  }
  (void)textYOffset;
  renderer.setOrientation(origOrientation);
}

int MinimalTheme::homeCoverThumbHeight(const GfxRenderer& renderer) const {
  (void)renderer;
  return MinimalMetrics::values.homeCoverHeight;
}

void MinimalTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                       const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                       bool& bufferRestored, std::function<bool()> storeCoverBuffer) const {
  (void)selectorIndex;
  (void)bufferRestored;
  const Rect content = CalibratedThemeLayout::content(renderer, rect, true);
  const Rect coverRect = coverRectForContent(renderer, content);
  if (coverRect.width <= 0 || coverRect.height <= 0) return;

  if (recentBooks.empty()) {
    renderer.drawRoundedRect(coverRect.x, coverRect.y, coverRect.width, coverRect.height, 1, kCoverCornerRadius, true);
    const MinimalQuote& quote = kQuotes[selectedQuoteIndex()];
    constexpr int quotePadding = 18;
    const int textW = coverRect.width - quotePadding * 2;
    const int authorY = coverRect.y + coverRect.height - std::min(110, coverRect.height / 5);
    int lineY = coverRect.y + std::min(88, coverRect.height / 6);
    const int lineH = renderer.getLineHeight(UI_12_FONT_ID);
    const int maxLines = std::max(0, std::min(6, (authorY - lineY - lineH) / lineH));
    auto lines =
        maxLines > 0 ? renderer.wrappedText(UI_12_FONT_ID, quote.text, textW, maxLines) : std::vector<std::string>{};
    for (const auto& line : lines) {
      renderer.drawText(UI_12_FONT_ID, coverRect.x + quotePadding, lineY, line.c_str());
      lineY += lineH;
    }
    const auto author = renderer.truncatedText(UI_10_FONT_ID, quote.author, textW, EpdFontFamily::ITALIC);
    const int authorW = renderer.getTextWidth(UI_10_FONT_ID, author.c_str(), EpdFontFamily::ITALIC);
    renderer.drawText(UI_10_FONT_ID, coverRect.x + coverRect.width - quotePadding - authorW, authorY, author.c_str(),
                      true, EpdFontFamily::ITALIC);
    coverRendered = false;
    coverBufferStored = false;
    return;
  }

  if (!coverRendered) {
    drawBookCover(renderer, coverRect, recentBooks[0], false);
    coverBufferStored = storeCoverBuffer();
    coverRendered = coverBufferStored;
  }
  drawProgressBlock(renderer, coverRect, homeStatsFor(recentBooks[0].path), false);
}

void MinimalTheme::drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                                  const std::function<std::string(int index)>& buttonLabel,
                                  const std::function<UIIcon(int index)>& rowIcon, const int rowSpacing,
                                  const int rowHeight) const {
  if (buttonCount <= 0) return;
  // CrossInk's bordered panel with a triangle selection marker, laid out on
  // CrossPlay's menu rect so HomeActivity's touch rows stay aligned: rows
  // start at rect.y and pitch by rowHeight + rowSpacing, as drawn.
  const int spacing = rowSpacing >= 0 ? rowSpacing : MinimalMetrics::values.menuSpacing;
  const int height = rowHeight > 0 ? rowHeight : MinimalMetrics::values.menuRowHeight;
  const int panelW = std::min(384, rect.width - MinimalMetrics::values.contentSidePadding * 2);
  const int panelX = rect.x + (rect.width - panelW) / 2;
  const int panelH = buttonCount * height + (buttonCount - 1) * spacing + 2;
  renderer.drawRoundedRect(panelX, rect.y - 1, panelW, panelH, 1, kMenuPanelRadius, true);

  for (int i = 0; i < buttonCount; ++i) {
    const int rowY = rect.y + i * (height + spacing);
    if (i == selectedIndex) {
      const int triangleX = panelX + kMenuSelectionTriangleInset;
      const int triangleCenterY = rowY + height / 2;
      const int triangleHalfH = kMenuSelectionTriangleHeight / 2;
      const int triangleXPoints[3] = {triangleX, triangleX, triangleX + kMenuSelectionTriangleWidth};
      const int triangleYPoints[3] = {triangleCenterY - triangleHalfH, triangleCenterY + triangleHalfH,
                                      triangleCenterY};
      renderer.fillPolygon(triangleXPoints, triangleYPoints, 3, true);
    }
    const std::string label = buttonLabel(i);
    const int textY = rowY + (height - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
    const uint8_t* icon = (homeMenuIcons() && rowIcon != nullptr) ? menuIconBitmap(rowIcon(i)) : nullptr;
    if (icon != nullptr) {
      // Lyra's home icons, same 32px bitmaps: icon column after the
      // selection triangle, label left-aligned beside it.
      constexpr int kMenuIconSize = 32;
      const int iconX = panelX + 36;
      renderer.drawIcon(icon, iconX, rowY + (height - kMenuIconSize) / 2, kMenuIconSize);
      const int textX = iconX + kMenuIconSize + 10;
      const auto visible = renderer.truncatedText(UI_12_FONT_ID, label.c_str(), panelX + panelW - textX - 16);
      renderer.drawText(UI_12_FONT_ID, textX, textY, visible.c_str(), true);
    } else {
      const auto visible = renderer.truncatedText(UI_12_FONT_ID, label.c_str(), panelW - 80);
      const int textW = renderer.getTextWidth(UI_12_FONT_ID, visible.c_str());
      renderer.drawText(UI_12_FONT_ID, panelX + (panelW - textW) / 2, textY, visible.c_str(), true);
    }
  }
}

void MinimalTheme::drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, const bool statsSleep,
                                   const bool inverted) const {
  renderer.clearScreen(inverted ? 0x00 : 0xFF);
  const Rect content = CalibratedThemeLayout::sleep(renderer, MinimalMetrics::values.homeTopPadding);
  const Rect coverRect = coverRectForContent(renderer, content, statsSleep);
  if (coverRect.width <= 0 || coverRect.height <= 0) return;
  drawBookCover(renderer, coverRect, book, inverted);
  const readingstats::HomeStats& stats = homeStatsFor(book.path);
  drawProgressBlock(renderer, coverRect, stats, inverted);
  if (statsSleep) {
    const auto safe = UITheme::getInstance().getScreenSafeArea(renderer);
    drawCenteredStatsRow(renderer, readerTypeIcon(stats), readerTypeLabel(stats), safe.y, coverRect.y, inverted);
    char streakBuf[48];
    formatStreak(stats, streakBuf, sizeof(streakBuf));
    const int streakTop = coverRect.y + coverRect.height + progressBlockHeight(renderer);
    drawCenteredStatsRow(renderer, StreakIcon, streakBuf, streakTop, safe.y + safe.height, inverted);
  }
}
