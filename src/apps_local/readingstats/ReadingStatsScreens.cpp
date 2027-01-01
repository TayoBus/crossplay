#include "ReadingStatsScreens.h"

#include <cstdio>

#include "ReadingStatsTitles.h"

namespace rstatsui {
namespace {

constexpr int16_t kTitleBoxHeight = 58;  // two lines of ubuntu 12, three of ubuntu 8
constexpr int16_t kBookRowHeight = kTitleBoxHeight + 10;
constexpr int16_t kDateWidth = 64;
constexpr int16_t kDateGap = 10;
constexpr int16_t kSectionLabelHeight = 30;
constexpr int16_t kDoorHeight = toybox::kPillHeight;

const fui::Paint kInk = fui::Paint::solid(fui::Color::Black);

fui::TextStyle styleOf(const fui::FontId font, const fui::TextAlign align, const fui::Color color = fui::Color::Black) {
  fui::TextStyle style;
  style.font = font;
  style.align = align;
  style.color = color;
  return style;
}

void chrome(toybox::Screen& screen, const char* title, const char* rightLabel) {
  fui::HeaderProps header;
  header.title = title;
  header.rightLabel = rightLabel;
  header.subtitleText.color = fui::Color::White;
  header.subtitleText.align = fui::TextAlign::Right;
  header.borderEdges = fui::EdgesNone;
  toybox::headerBand(screen, header);
  screen.insetContent(fui::Insets{toybox::kGutter * 3, toybox::kMargin, toybox::kMargin, toybox::kMargin});
}

void hairline(toybox::Screen& screen, const int16_t x, const int16_t y, const int16_t width) {
  screen.target().fill(fui::makeRect(x, y, width, toybox::kHairline), kInk);
}

// The same corner brackets the chess board, the Connections grid and Study's
// timeline wear: two screens that share a bracket read as one device.
void brackets(toybox::Screen& screen, const fui::Rect& box, const int arm) {
  const int w = toybox::kFrame;
  for (int cx = 0; cx < 2; ++cx) {
    for (int cy = 0; cy < 2; ++cy) {
      const int x = cx == 0 ? box.x : box.right() - arm;
      const int y = cy == 0 ? box.y : box.bottom() - w;
      screen.target().fill(fui::makeRect(x, y, arm, w), kInk);
      const int vx = cx == 0 ? box.x : box.right() - w;
      const int vy = cy == 0 ? box.y : box.bottom() - arm;
      screen.target().fill(fui::makeRect(vx, vy, w, arm), kInk);
    }
  }
}

uint32_t minutesOf(const uint32_t seconds) { return seconds / 60; }

// A bar's number: minutes up to three digits, whole hours past that, so it
// never runs wider than its column.
void barLabel(const uint32_t seconds, char* out, const size_t size) {
  const uint32_t minutes = minutesOf(seconds);
  if (minutes < 1000) {
    std::snprintf(out, size, "%u", static_cast<unsigned>(minutes));
  } else {
    std::snprintf(out, size, "%uH", static_cast<unsigned>(minutes / 60));
  }
}

void durationText(const uint32_t seconds, char* out, const size_t size) {
  const uint32_t minutes = minutesOf(seconds);
  if (minutes < 60) {
    std::snprintf(out, size, "%u MIN", static_cast<unsigned>(minutes));
  } else if (minutes % 60 == 0) {
    std::snprintf(out, size, "%u HR", static_cast<unsigned>(minutes / 60));
  } else {
    std::snprintf(out, size, "%u HR %u MIN", static_cast<unsigned>(minutes / 60), static_cast<unsigned>(minutes % 60));
  }
}

void streakText(const MainModel& model, char* out, const size_t size) {
  if (model.streak <= 0) {
    std::snprintf(out, size, "NO STREAK");
  } else if (model.streakAtCap) {
    std::snprintf(out, size, "%d+ DAY STREAK", model.streak);
  } else {
    std::snprintf(out, size, "%d DAY STREAK", model.streak);
  }
}

// --- The chart ------------------------------------------------------------

// Two weeks of minutes, one column a day, oldest on the left and today on the
// right. Every column with reading in it carries its number; the day letters
// sit under the ground line, and today's is knocked out of a black square so
// the right-hand edge reads as "now" without a legend.
void barChart(toybox::Screen& screen, const fui::Rect& box, const MainModel& model) {
  const int labelH = toybox::kTileCut.lineHeight;
  const int letterH = 26;
  const int gap = 6;
  const int columns = kChartCells;
  const int barWidth = (box.width - gap * (columns - 1)) / columns;
  const int used = barWidth * columns + gap * (columns - 1);
  const int x0 = box.x + (box.width - used) / 2;
  const int baseline = box.bottom() - letterH - 4;
  const int ceiling = baseline - (box.y + labelH + 2);

  uint32_t peak = 60;
  for (const Day& day : model.chart) {
    if (day.seconds > peak) peak = day.seconds;
  }

  const fui::TextStyle number = styleOf(toybox::kTileFont, fui::TextAlign::Center);
  for (int i = 0; i < columns; ++i) {
    const Day& day = model.chart[i];
    const int x = x0 + i * (barWidth + gap);
    if (minutesOf(day.seconds) > 0) {
      int height = static_cast<int>((static_cast<uint64_t>(day.seconds) * ceiling) / peak);
      if (height < 3) height = 3;
      const fui::Rect bar = fui::makeRect(x, baseline - height, barWidth, height);
      const bool dim = !day.thisWeek;
      screen.target().fill(bar, dim ? fui::Paint::dither(fui::Color::DarkGray) : kInk);
      if (dim) {
        // A dithered column with no edge reads as fog; the outline makes it a bar.
        screen.target().stroke(bar, kInk, toybox::kHairline);
      }
      char label[16];
      barLabel(day.seconds, label, sizeof(label));
      screen.target().text(fui::makeRect(x - gap / 2, bar.y - labelH - 2, barWidth + gap, labelH), label, number);
    }
    const fui::Rect letterBox = fui::makeRect(x, baseline + 4, barWidth, letterH);
    char letter[2] = {day.letter, '\0'};
    if (day.today) {
      screen.target().fill(letterBox, kInk);
      screen.target().text(toybox::inkCentred(letterBox, toybox::kTileCut), letter,
                           styleOf(toybox::kTileFont, fui::TextAlign::Center, fui::Color::White));
    } else {
      screen.target().text(toybox::inkCentred(letterBox, toybox::kTileCut), letter, number);
    }
  }
  hairline(screen, static_cast<int16_t>(x0), static_cast<int16_t>(baseline), static_cast<int16_t>(used));
}

// What the chart says when there is nothing to draw in it.
void chartNotice(toybox::Screen& screen, const fui::Rect& box, const char* text) {
  screen.target().text(
      toybox::inkCentred(fui::makeRect(box.x, box.y + box.height / 2 - 12, box.width, 24), toybox::kTileCut), text,
      styleOf(toybox::kTileFont, fui::TextAlign::Center));
}

// --- The books ------------------------------------------------------------

fui::Rect titleBoxIn(const fui::Rect& row) {
  return fui::makeRect(static_cast<int16_t>(row.x + kDateWidth + kDateGap),
                       static_cast<int16_t>(row.y + (row.height - kTitleBoxHeight) / 2),
                       static_cast<int16_t>(row.width - kDateWidth - kDateGap), kTitleBoxHeight);
}

void bookRow(toybox::Screen& screen, const fui::Rect& row, const BookRow& book, Titles& titles, const bool rule) {
  screen.target().text(toybox::inkCentred(fui::makeRect(row.x, row.y, kDateWidth, row.height), toybox::kTileCut),
                       book.date != nullptr ? book.date : "", styleOf(toybox::kTileFont, fui::TextAlign::Left));
  if (titles.count < kMaxTitleSlots) {
    titles.slots[titles.count].box = titleBoxIn(row);
    titles.slots[titles.count].title = book.title;
    ++titles.count;
  }
  if (rule) hairline(screen, row.x, static_cast<int16_t>(row.bottom() - 1), row.width);
}

// "FINISHED IN 2026" over the rows, the count at the right. Rows run down from
// `top` to the body's foot; if the year holds more books than that, the last
// row becomes a door to all of them.
void booksSection(toybox::Screen& screen, const int16_t top, const MainModel& model, Titles& titles) {
  const fui::Rect body = screen.body();
  char label[32];
  std::snprintf(label, sizeof(label), "FINISHED IN %d", model.year);
  const fui::Rect labelRow = fui::makeRect(body.x, top, body.width, kSectionLabelHeight);
  screen.target().text(toybox::inkCentred(labelRow, toybox::kTileCut), label,
                       styleOf(toybox::kTileFont, fui::TextAlign::Left));
  if (model.bookCount > 0) {
    char count[24];
    std::snprintf(count, sizeof(count), "%d BOOK%s", model.bookCount, model.bookCount == 1 ? "" : "S");
    screen.target().text(toybox::inkCentred(labelRow, toybox::kTileCut), count,
                         styleOf(toybox::kTileFont, fui::TextAlign::Right));
  }
  hairline(screen, body.x, static_cast<int16_t>(labelRow.bottom()), body.width);

  int16_t y = static_cast<int16_t>(labelRow.bottom() + 1);
  if (model.bookCount <= 0) {
    screen.target().text(toybox::inkCentred(fui::makeRect(body.x, y, body.width, 40), toybox::kTileCut), "NONE YET",
                         styleOf(toybox::kTileFont, fui::TextAlign::Left));
  }

  // The foot always holds the analytics door, and the all-books door beside
  // it when the year outgrows the rows above them.
  const int room = body.bottom() - y - kDoorHeight - toybox::kGutter;
  int rows = room / kBookRowHeight;
  if (rows < 0) rows = 0;
  const bool door = model.bookCount > rows;
  for (int i = 0; i < rows && i < model.bookCount; ++i) {
    const fui::Rect row = fui::makeRect(body.x, y, body.width, kBookRowHeight);
    // A rule between rows; none under the last book, the doors sit below it.
    bookRow(screen, row, model.books[i], titles, i + 1 < rows && i + 1 < model.bookCount);
    y = static_cast<int16_t>(y + kBookRowHeight);
  }
  const int16_t doorY = static_cast<int16_t>(body.bottom() - kDoorHeight);
  const int16_t half = static_cast<int16_t>((body.width - toybox::kGutter) / 2);
  fui::ButtonProps analytics;
  analytics.label = "ANALYTICS";
  analytics.action = ActionAnalytics;
  analytics.styles = toybox::rowStyles();
  screen.button(analytics, fui::makeRect(body.x, doorY, door ? half : body.width, kDoorHeight));
  if (door) {
    char doorLabel[32];
    std::snprintf(doorLabel, sizeof(doorLabel), "ALL %d BOOKS", model.bookCount);
    fui::ButtonProps button;
    button.label = doorLabel;
    button.action = ActionAllBooks;
    button.styles = toybox::rowStyles();
    screen.button(button, fui::makeRect(static_cast<int16_t>(body.x + half + toybox::kGutter), doorY,
                                        static_cast<int16_t>(body.width - half - toybox::kGutter), kDoorHeight));
  }
}

// --- The top half ---------------------------------------------------------

// The front door in the Study and Connections shape: the week is the headline,
// the streak shares its label's line, a rule, then the fortnight as the
// bracketed ornament -- this week's columns solid and last week's dithered, so
// the headline points at the bars it adds up -- then the year's books.
//
// Chosen over two other layouts rendered beside it (two outlined tiles over a
// full-width chart; a two-week calendar of filled days with week totals). The
// tiles' solid-and-dithered bars were the one element worth keeping, and this
// carries them.
int16_t topHalf(toybox::Screen& screen, const MainModel& model) {
  const fui::Rect body = screen.body();
  char week[32];
  durationText(model.weekSeconds, week, sizeof(week));
  char streak[32];
  streakText(model, streak, sizeof(streak));
  screen.target().text(fui::makeRect(body.x, body.y, body.width, 60), week,
                       styleOf(toybox::kDisplayFont, fui::TextAlign::Left));
  const fui::Rect state = toybox::inkCentred(fui::makeRect(body.x, body.y + 62, body.width, 26), toybox::kUiCut);
  screen.target().text(state, "THIS WEEK", styleOf(toybox::kUiFont, fui::TextAlign::Left));
  screen.target().text(state, streak, styleOf(toybox::kUiFont, fui::TextAlign::Right));
  screen.target().fill(fui::makeRect(body.x, body.y + 104, body.width, toybox::kRule), kInk);

  const fui::Rect panel = fui::makeRect(body.x + 14, body.y + 134, body.width - 28, 176);
  brackets(screen, fui::makeRect(panel.x - 14, panel.y - 14, panel.width + 28, panel.height + 28), 28);
  if (model.anySession) {
    barChart(screen, panel, model);
  } else {
    chartNotice(screen, panel, "MINUTES READ SHOW UP HERE");
  }
  return static_cast<int16_t>(panel.bottom() + 30);
}

}  // namespace

void buildMain(toybox::Screen& screen, const MainModel& model, Titles& titles) {
  titles.count = 0;
  chrome(screen, "READING STATS", nullptr);
  const fui::Rect body = screen.body();
  if (!model.clockSet) {
    screen.target().text(fui::makeRect(body.x, body.y, body.width, 60), "NO DATE YET",
                         styleOf(toybox::kDisplayFont, fui::TextAlign::Left));
    screen.target().text(toybox::inkCentred(fui::makeRect(body.x, body.y + 62, body.width, 26), toybox::kUiCut),
                         "JOIN WI-FI TO SET IT", styleOf(toybox::kUiFont, fui::TextAlign::Left));
    screen.target().fill(fui::makeRect(body.x, body.y + 104, body.width, toybox::kRule), kInk);
    screen.target().text(toybox::inkCentred(fui::makeRect(body.x, body.y + 130, body.width, 24), toybox::kTileCut),
                         "READING IS COUNTED ONCE THE DATE IS SET", styleOf(toybox::kTileFont, fui::TextAlign::Left));
    return;
  }
  const int16_t booksTop = topHalf(screen, model);
  booksSection(screen, booksTop, model, titles);
}

int booksPerPage(const fui::DeviceContext& device) {
  const int top = toybox::kBodyTop + kSectionLabelHeight + 1;
  const int bottom = device.height - toybox::kMargin;
  const int rows = (bottom - top) / kBookRowHeight;
  return rows > 0 ? rows : 1;
}

void buildBooks(toybox::Screen& screen, const BooksModel& model, Titles& titles) {
  titles.count = 0;
  chrome(screen, "FINISHED", model.pageLabel);
  const fui::Rect body = screen.body();
  char label[32];
  std::snprintf(label, sizeof(label), "IN %d", model.year);
  const fui::Rect labelRow = fui::makeRect(body.x, body.y, body.width, kSectionLabelHeight);
  screen.target().text(toybox::inkCentred(labelRow, toybox::kTileCut), label,
                       styleOf(toybox::kTileFont, fui::TextAlign::Left));
  char count[24];
  std::snprintf(count, sizeof(count), "%d BOOK%s", model.count, model.count == 1 ? "" : "S");
  screen.target().text(toybox::inkCentred(labelRow, toybox::kTileCut), count,
                       styleOf(toybox::kTileFont, fui::TextAlign::Right));
  hairline(screen, body.x, static_cast<int16_t>(labelRow.bottom()), body.width);

  const int perPage = booksPerPage(screen.device());
  int16_t y = static_cast<int16_t>(labelRow.bottom() + 1);
  for (int i = 0; i < perPage && model.first + i < model.count; ++i) {
    const fui::Rect row = fui::makeRect(body.x, y, body.width, kBookRowHeight);
    const bool more = i + 1 < perPage && model.first + i + 1 < model.count;
    bookRow(screen, row, model.books[model.first + i], titles, more);
    y = static_cast<int16_t>(y + kBookRowHeight);
  }
}

namespace {

// Five heats from two grays and black: dithered, solid, dithered, solid,
// black. A day still to come is paper, which no heat is.
fui::Paint heatPaint(const uint8_t level) {
  switch (level) {
    case 0:
      return fui::Paint::dither(fui::Color::LightGray);
    case 1:
      return fui::Paint::solid(fui::Color::LightGray);
    case 2:
      return fui::Paint::dither(fui::Color::DarkGray);
    case 3:
      return fui::Paint::solid(fui::Color::DarkGray);
    default:
      return kInk;
  }
}

void sectionLabel(toybox::Screen& screen, const int16_t y, const char* left, const char* right) {
  const fui::Rect body = screen.body();
  const fui::Rect row = fui::makeRect(body.x, y, body.width, kSectionLabelHeight);
  screen.target().text(toybox::inkCentred(row, toybox::kTileCut), left,
                       styleOf(toybox::kTileFont, fui::TextAlign::Left));
  if (right != nullptr) {
    screen.target().text(toybox::inkCentred(row, toybox::kTileCut), right,
                         styleOf(toybox::kTileFont, fui::TextAlign::Right));
  }
  hairline(screen, body.x, static_cast<int16_t>(row.bottom()), body.width);
}

// One profile total: the number in the UI cut, what it counts under it.
void profileCell(toybox::Screen& screen, const fui::Rect& cell, const char* value, const char* label) {
  screen.target().text(toybox::inkCentred(fui::makeRect(cell.x, cell.y, cell.width, 32), toybox::kUiCut), value,
                       styleOf(toybox::kUiFont, fui::TextAlign::Left));
  screen.target().text(toybox::inkCentred(fui::makeRect(cell.x, static_cast<int16_t>(cell.y + 34), cell.width, 22),
                                          toybox::kTileCut),
                       label, styleOf(toybox::kTileFont, fui::TextAlign::Left));
}

}  // namespace

void buildAnalytics(toybox::Screen& screen, const AnalyticsModel& model) {
  chrome(screen, "ANALYTICS", nullptr);
  const fui::Rect body = screen.body();
  int16_t y = body.y;

  sectionLabel(screen, y, "LAST 26 WEEKS", "MINUTES A DAY");
  y = static_cast<int16_t>(y + kSectionLabelHeight + 1);

  // The grid. A column a week at 14px a cell and 2 between on the 480 panel,
  // weekday letters down its left, month names over the columns they start.
  constexpr int kGap = 2;
  constexpr int kWeekdayWidth = 22;
  int cell = (body.width - kWeekdayWidth - (kHeatWeeks - 1) * kGap) / kHeatWeeks;
  if (cell > 16) cell = 16;
  if (cell < 8) cell = 8;
  const int gridWidth = kHeatWeeks * cell + (kHeatWeeks - 1) * kGap;
  const int gridX = body.x + kWeekdayWidth + (body.width - kWeekdayWidth - gridWidth) / 2;
  const int monthY = y + 2;
  for (int week = 0; week < kHeatWeeks; ++week) {
    if (model.month[week][0] == '\0') continue;
    int x = gridX + week * (cell + kGap);
    if (x + 34 > body.right()) x = body.right() - 34;
    screen.target().text(
        toybox::inkCentred(fui::makeRect(static_cast<int16_t>(x), static_cast<int16_t>(monthY), 34, 20),
                                            toybox::kTileCut),
                         model.month[week], styleOf(toybox::kTileFont, fui::TextAlign::Left));
  }
  const int gridY = monthY + 22;
  static constexpr char kWeekdayLetters[] = "SMTWTFS";
  for (int weekday = 0; weekday < 7; ++weekday) {
    const int rowY = gridY + weekday * (cell + kGap);
    char letter[2] = {kWeekdayLetters[weekday], '\0'};
    screen.target().text(
        toybox::inkCentred(fui::makeRect(body.x, static_cast<int16_t>(rowY), kWeekdayWidth, static_cast<int16_t>(cell)),
                           toybox::kTileCut),
        letter, styleOf(toybox::kTileFont, fui::TextAlign::Center));
    for (int week = 0; week < kHeatWeeks; ++week) {
      const int index = week * 7 + weekday;
      const uint8_t level = model.level[index];
      if (level == kHeatFuture) continue;
      const fui::Rect box = fui::makeRect(static_cast<int16_t>(gridX + week * (cell + kGap)),
                                          static_cast<int16_t>(rowY), static_cast<int16_t>(cell),
                                          static_cast<int16_t>(cell));
      screen.target().fill(box, heatPaint(level));
      if (index == model.todayCell) screen.target().stroke(box, kInk, 2);
    }
  }
  y = static_cast<int16_t>(gridY + 7 * cell + 6 * kGap + 8);

  // The legend, in the grid's own paints: what each gray is worth.
  static constexpr const char* kLegend[] = {"0", "<15", "<30", "<60", "60+"};
  int legendX = gridX;
  for (int level = 0; level < 5; ++level) {
    screen.target().fill(fui::makeRect(static_cast<int16_t>(legendX), y, static_cast<int16_t>(cell),
                                       static_cast<int16_t>(cell)),
                         heatPaint(static_cast<uint8_t>(level)));
    screen.target().text(toybox::inkCentred(fui::makeRect(static_cast<int16_t>(legendX + cell + 4), y, 40,
                                                          static_cast<int16_t>(cell)),
                                            toybox::kTileCut),
                         kLegend[level], styleOf(toybox::kTileFont, fui::TextAlign::Left));
    legendX += cell + 4 + 40 + 8;
  }
  y = static_cast<int16_t>(y + cell + 14);

  // The profile: three across, two down. Totals cover the tally's window,
  // which the first label names rather than calling it all time.
  char total[24];
  const uint32_t tenths = static_cast<uint32_t>((static_cast<uint64_t>(model.windowSeconds) * 10) / 3600);
  if (model.windowSeconds < 3600) {
    std::snprintf(total, sizeof(total), "%u MIN", static_cast<unsigned>(minutesOf(model.windowSeconds)));
  } else if (tenths < 1000) {
    std::snprintf(total, sizeof(total), "%u.%u HR", static_cast<unsigned>(tenths / 10),
                  static_cast<unsigned>(tenths % 10));
  } else {
    std::snprintf(total, sizeof(total), "%u HR", static_cast<unsigned>(model.windowSeconds / 3600));
  }
  char active[24];
  std::snprintf(active, sizeof(active), "%d", model.activeDays);
  char best[24];
  // Hours with a tenth past the hour, like the total: "23 HR 59 MIN" is wider
  // than a profile column in the UI cut, as the titlefit sweep measures.
  if (model.bestDaySeconds < 3600) {
    std::snprintf(best, sizeof(best), "%u MIN", static_cast<unsigned>(minutesOf(model.bestDaySeconds)));
  } else {
    const uint32_t bestTenths = static_cast<uint32_t>((static_cast<uint64_t>(model.bestDaySeconds) * 10) / 3600);
    std::snprintf(best, sizeof(best), "%u.%u HR", static_cast<unsigned>(bestTenths / 10),
                  static_cast<unsigned>(bestTenths % 10));
  }
  char bestLabel[32];
  if (model.bestDay[0] != '\0') {
    std::snprintf(bestLabel, sizeof(bestLabel), "BEST %s", model.bestDay);
  } else {
    std::snprintf(bestLabel, sizeof(bestLabel), "BEST DAY");
  }
  char streak[24];
  // The streaks are bare numbers: their labels say what they count, and
  // "999+ DAYS" does not fit the column in the UI cut.
  std::snprintf(streak, sizeof(streak), model.currentStreak >= 999 ? "%d+" : "%d", model.currentStreak);
  char longest[24];
  std::snprintf(longest, sizeof(longest), "%d", model.longestStreak);
  char books[24];
  std::snprintf(books, sizeof(books), "%d", model.booksThisYear);
  char booksLabel[32];
  std::snprintf(booksLabel, sizeof(booksLabel), "FINISHED %d", model.year);
  const char* values[6] = {total, active, best, streak, longest, books};
  const char* labels[6] = {"IN 1000 DAYS", "ACTIVE DAYS", bestLabel, "CURRENT STREAK", "LONGEST STREAK", booksLabel};
  const int16_t colWidth = static_cast<int16_t>(body.width / 3);
  for (int i = 0; i < 6; ++i) {
    const fui::Rect cellBox = fui::makeRect(static_cast<int16_t>(body.x + (i % 3) * colWidth),
                                            static_cast<int16_t>(y + (i / 3) * 58), colWidth, 58);
    profileCell(screen, cellBox, values[i], labels[i]);
  }
  y = static_cast<int16_t>(y + 2 * 58 + 10);

  int earned = 0;
  for (int i = 0; i < model.achievementCount; ++i) {
    if (model.achievements[i].earned) ++earned;
  }
  char earnedLabel[24];
  std::snprintf(earnedLabel, sizeof(earnedLabel), "%d/%d", earned, model.achievementCount);
  sectionLabel(screen, y, "ACHIEVEMENTS", earnedLabel);
  y = static_cast<int16_t>(y + kSectionLabelHeight + 7);

  // Earned is solid ink with the label knocked out; locked is the outline and
  // its progress. Two across, so all ten sit on the one screen.
  constexpr int16_t kRowHeight = 44;
  const int16_t achWidth = static_cast<int16_t>((body.width - toybox::kGutter) / 2);
  for (int i = 0; i < model.achievementCount && i < kMaxAchievements; ++i) {
    const AchievementRow& row = model.achievements[i];
    const fui::Rect box = fui::makeRect(static_cast<int16_t>(body.x + (i % 2) * (achWidth + toybox::kGutter)),
                                        static_cast<int16_t>(y + (i / 2) * (kRowHeight + 6)), achWidth, kRowHeight);
    if (row.earned) {
      screen.target().fill(box, kInk);
    } else {
      screen.target().stroke(box, kInk, toybox::kHairline);
    }
    const fui::Color ink = row.earned ? fui::Color::White : fui::Color::Black;
    screen.target().text(
        toybox::inkCentred(fui::makeRect(static_cast<int16_t>(box.x + 10), box.y,
                                         static_cast<int16_t>(box.width - 10 - 70), kRowHeight),
                           toybox::kTileCut),
        row.label != nullptr ? row.label : "", styleOf(toybox::kTileFont, fui::TextAlign::Left, ink));
    char progress[24];
    std::snprintf(progress, sizeof(progress), "%d/%d", row.progress, row.target);
    screen.target().text(
        toybox::inkCentred(fui::makeRect(static_cast<int16_t>(box.right() - 70), box.y, 62, kRowHeight),
                           toybox::kTileCut),
        progress, styleOf(toybox::kTileFont, fui::TextAlign::Right, ink));
  }
}

void drawTitles(fui::DrawTarget& target, const Titles& titles) {
  for (int i = 0; i < titles.count; ++i) {
    const TitleSlot& slot = titles.slots[i];
    const TitleLayout layout = layOutTitle(target, slot.title, slot.box.width, slot.box.height);
    drawTitle(target, slot.box, layout);
  }
}

int16_t titleWidth(const fui::DeviceContext& device) {
  return static_cast<int16_t>(device.width - 2 * toybox::kMargin - kDateWidth - kDateGap);
}

int16_t titleHeight() { return kTitleBoxHeight; }

}  // namespace rstatsui
