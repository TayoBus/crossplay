#include "ReadingStatsActivity.h"

#include <Logging.h>
#include <Memory.h>

#include <cstdio>

#include "../Shelf.h"
#include "../ui/ToyboxFonts.h"
#include "../ui/ToyboxTheme.h"
#include "ReadingStatsLog.h"
#include "fontIds.h"

namespace fui = freeink::ui;

// The screen model and the core count the same heatmap and the same ten
// achievements; if either moves, this is where they are held together.
static_assert(rstatsui::kHeatWeeks == readingstats::kHeatmapWeeks, "heatmap weeks drifted");
static_assert(rstatsui::kMaxAchievements == readingstats::kAchievementCount, "achievement count drifted");

std::unique_ptr<Activity> ReadingStatsActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<ReadingStatsActivity>(renderer, mappedInput);
}

void ReadingStatsActivity::onEnter() {
  Activity::onEnter();
  toybox::ensureFonts(renderer);
  view_ = View::Main;
  page_ = 0;
  fullWindow_ = false;
  load();
  requestUpdate();
}

void ReadingStatsActivity::onExit() {
  Activity::onExit();
  tally_.reset();
  rows_.clear();
  rows_.shrink_to_fit();
  dates_.clear();
  dates_.shrink_to_fit();
}

// Once per visit. The records only change while a book is open, and a book is
// never open while this is on screen.
void ReadingStatsActivity::load() {
  tally_.reset();
  rows_.clear();
  dates_.clear();
  int32_t today = 0;
  clockSet_ = readingstats::localToday(today);
  if (!clockSet_) {
    LOG_INF("RSTATS", "clock not trusted; nothing can be dated");
    return;
  }
  tally_ = makeUniqueNoThrow<readingstats::Tally>(today);
  if (!tally_) {
    LOG_ERR("RSTATS", "OOM: tally");
    return;
  }
  readingstats::loadTally(*tally_);
  buildRows();
}

void ReadingStatsActivity::buildRows() {
  rows_.clear();
  dates_.clear();
  if (!tally_) return;
  // The dates first and the rows after: a row points into dates_, so dates_
  // must not grow once a row holds one of its strings.
  const auto& books = tally_->books();
  dates_.reserve(books.size());
  rows_.reserve(books.size());
  for (const readingstats::Book& book : books) {
    char date[16];
    readingstats::formatDay(book.day, date, sizeof(date));
    dates_.emplace_back(date);
  }
  for (size_t i = 0; i < books.size(); ++i) {
    rstatsui::BookRow row;
    row.title = books[i].title.c_str();
    row.date = dates_[i].c_str();
    rows_.push_back(row);
  }
}

rstatsui::MainModel ReadingStatsActivity::mainModel() const {
  rstatsui::MainModel model;
  model.clockSet = clockSet_ && tally_ != nullptr;
  if (!model.clockSet) return model;
  const readingstats::Tally& tally = *tally_;
  const int32_t today = tally.today();
  model.anySession = tally.anyInChart() || tally.anySession();
  model.year = tally.year();
  model.weekSeconds = tally.weekSeconds();
  model.streak = tally.streak();
  model.streakAtCap = tally.streakAtCap();
  const int32_t weekStart = today - readingstats::weekday(today);
  const int32_t first = today + rstatsui::kFirstChartDay;
  for (int i = 0; i < rstatsui::kChartCells; ++i) {
    const int32_t day = first + i;
    rstatsui::Day& cell = model.chart[i];
    cell.seconds = tally.secondsOn(day);
    cell.letter = readingstats::weekdayLetter(day);
    cell.today = day == today;
    cell.thisWeek = day >= weekStart && day <= today;
  }
  model.books = rows_.data();
  model.bookCount = static_cast<int>(rows_.size());
  return model;
}

void ReadingStatsActivity::openAnalytics() {
  if (tally_ && !fullWindow_) {
    // A fresh tally, never a second read into the old one: the sessions the
    // main screen already counted would count twice. On OOM the settled
    // tally stays and analytics shows what it holds rather than nothing.
    auto full = makeUniqueNoThrow<readingstats::Tally>(tally_->today());
    if (full) {
      readingstats::loadTallyFull(*full);
      tally_ = std::move(full);
      fullWindow_ = true;
      buildRows();  // the rows pointed into the old tally's book titles
    } else {
      LOG_ERR("RSTATS", "OOM: full tally");
    }
  }
  view_ = View::Analytics;
  interactionsReady_ = false;
  requestUpdate();
}

rstatsui::AnalyticsModel ReadingStatsActivity::analyticsModel() const {
  rstatsui::AnalyticsModel model;
  if (!tally_) return model;
  const readingstats::Tally& tally = *tally_;
  const int32_t today = tally.today();
  model.year = tally.year();
  const int32_t start = readingstats::heatmapStartDay(today, readingstats::weekday(today));
  int lastMonth = 0;
  for (int week = 0; week < rstatsui::kHeatWeeks; ++week) {
    const int32_t sunday = start + week * 7;
    int y = 0, m = 0, d = 0;
    readingstats::civilFromDays(sunday, y, m, d);
    if (m != lastMonth) {
      std::snprintf(model.month[week], sizeof(model.month[week]), "%s", readingstats::monthName(m));
      lastMonth = m;
    }
    for (int weekday = 0; weekday < 7; ++weekday) {
      const int32_t day = sunday + weekday;
      const int index = week * 7 + weekday;
      model.level[index] =
          day > today ? rstatsui::kHeatFuture : static_cast<uint8_t>(readingstats::heatLevel(tally.secondsOn(day)));
      if (day == today) model.todayCell = index;
    }
  }
  const readingstats::Analytics analytics = readingstats::analyze(tally);
  model.windowSeconds = analytics.windowSeconds;
  model.activeDays = analytics.activeDays;
  model.bestDaySeconds = analytics.bestDaySeconds;
  if (analytics.bestDaySeconds > 0) {
    readingstats::formatDay(analytics.bestDay, model.bestDay, sizeof(model.bestDay));
  }
  model.currentStreak = analytics.currentStreak;
  model.longestStreak = analytics.longestStreak;
  model.booksThisYear = analytics.booksThisYear;
  // The rows point at the core's labels; the storage lives as long as the
  // render that reads it, so it is the activity's, refilled each frame.
  readingstats::Achievement derived[readingstats::kAchievementCount];
  readingstats::achievements(analytics, derived);
  for (int i = 0; i < readingstats::kAchievementCount; ++i) {
    achievementRows_[i].label = derived[i].label;
    achievementRows_[i].progress = derived[i].progress;
    achievementRows_[i].target = derived[i].target;
    achievementRows_[i].earned = derived[i].earned;
  }
  model.achievements = achievementRows_;
  model.achievementCount = readingstats::kAchievementCount;
  return model;
}

int ReadingStatsActivity::pageCount() const {
  const fui::GfxRendererTarget target = toybox::makeTarget(renderer);
  const int perPage = rstatsui::booksPerPage(target.deviceContext());
  const int count = static_cast<int>(rows_.size());
  return count <= 0 ? 1 : (count + perPage - 1) / perPage;
}

void ReadingStatsActivity::showPage(const int page) {
  page_ = page;
  const int pages = pageCount();
  if (pages > 1) {
    char label[24];
    std::snprintf(label, sizeof(label), "%d/%d", page_ + 1, pages);
    pageLabel_ = label;
  } else {
    pageLabel_.clear();
  }
  interactionsReady_ = false;
  requestUpdate();
}

void ReadingStatsActivity::loop() {
  // Read on the per-frame path, above the tap guard: the back swipe is not a
  // tap. host-tests/backgesture holds every app to this.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (view_ != View::Main) {
      view_ = View::Main;
      interactionsReady_ = false;
      requestUpdate();
      return;
    }
    shelf::leave(renderer, mappedInput);
    return;
  }

  // The side keys and a vertical swipe walk Main <-> Analytics, the door's
  // other handle; Books keeps them for paging below.
  if (view_ == View::Main && clockSet_ && tally_) {
    const MappedInputManager::SwipeDir swipe = mappedInput.wasSwipe();
    if (mappedInput.wasReleased(MappedInputManager::Button::Down) || swipe == MappedInputManager::SwipeDir::Up) {
      openAnalytics();
      return;
    }
  }
  if (view_ == View::Analytics) {
    const MappedInputManager::SwipeDir swipe = mappedInput.wasSwipe();
    if (mappedInput.wasReleased(MappedInputManager::Button::Up) || swipe == MappedInputManager::SwipeDir::Down) {
      view_ = View::Main;
      interactionsReady_ = false;
      requestUpdate();
      return;
    }
  }

  if (view_ == View::Books) {
    // The side keys step a page, and so does a vertical swipe, the way the
    // shelf pages: never sideways, which is Back's axis. Nothing wraps.
    const MappedInputManager::SwipeDir swipe = mappedInput.wasSwipe();
    const bool next =
        mappedInput.wasReleased(MappedInputManager::Button::Down) || swipe == MappedInputManager::SwipeDir::Up;
    const bool prev =
        mappedInput.wasReleased(MappedInputManager::Button::Up) || swipe == MappedInputManager::SwipeDir::Down;
    if (next || prev) {
      const int to = page_ + (next ? 1 : -1);
      if (to >= 0 && to < pageCount()) showPage(to);
      return;
    }
  }

  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y) || !interactionsReady_) return;
  fui::InputSnapshot input{};
  input.touchReleased = true;
  input.touchX = static_cast<int16_t>(x);
  input.touchY = static_cast<int16_t>(y);
  const fui::ActionEvent action = interactions_.route(input);
  if (action.action == rstatsui::ActionAllBooks && view_ == View::Main) {
    view_ = View::Books;
    showPage(0);
  } else if (action.action == rstatsui::ActionAnalytics && view_ == View::Main) {
    openAnalytics();
  }
}

void ReadingStatsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  fui::GfxRendererTarget target = toybox::makeTarget(renderer);
  const fui::InputSnapshot noInput{};
  interactionsReady_ = false;
  toybox::Frame frame(target, target.deviceContext(), noInput, interactions_);
  toybox::Screen screen(frame);
  rstatsui::Titles titles;

  // First pass: everything that is the app's own, in Jersey.
  if (view_ == View::Main) {
    rstatsui::buildMain(screen, mainModel(), titles);
  } else if (view_ == View::Analytics) {
    titles.count = 0;
    rstatsui::buildAnalytics(screen, analyticsModel());
  } else {
    rstatsui::BooksModel model;
    model.year = tally_ != nullptr ? tally_->year() : 0;
    model.books = rows_.data();
    model.count = static_cast<int>(rows_.size());
    model.first = page_ * rstatsui::booksPerPage(target.deviceContext());
    model.pageLabel = pageLabel_.empty() ? nullptr : pageLabel_.c_str();
    rstatsui::buildBooks(screen, model, titles);
  }

  // Second pass: the titles, in the system face's three cuts. They are the
  // books' own words, in any script, and Jersey carries ASCII alone.
  target.setFont(fui::GfxRendererTarget::FONT_SMALL, SMALL_FONT_ID);
  target.setFont(fui::GfxRendererTarget::FONT_BODY, UI_10_FONT_ID);
  target.setFont(fui::GfxRendererTarget::FONT_TITLE, UI_12_FONT_ID);
  rstatsui::drawTitles(target, titles);

  interactionsReady_ = true;
  toybox::reportOverflow(interactions_, "Reading Stats");
  renderer.displayBuffer();
}
