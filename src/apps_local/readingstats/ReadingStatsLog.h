#pragma once

// The card side of Reading Stats: writing a session as the reader closes it,
// and reading both files back for the app. The rules are in ReadingStatsCore.h;
// this is the HalStorage and clock glue around them.
//
// recordSession() is the reader's only contact with the fork. It is called from
// ReaderActivity::flushReaderSession() (upstream's file, one fork-local call),
// which runs when the reader exits, before the device sleeps, and before a
// KOReader sync -- every point a session ends. flushReaderSession() resets the
// session straight after, so a session is handed over once.

#include <cstdint>
#include <string>

class ReaderSession;

namespace readingstats {

class Tally;

constexpr const char* kSessionsPath = "/.crosspoint/reading-sessions.dat";
constexpr const char* kFinishedPath = "/.crosspoint/reading-finished.dat";
constexpr const char* kSpeedPath = "/.crosspoint/reading-speed.dat";

// Writes the session if the reader counted it (ReaderSession::isEmitWorthy:
// ten seconds of reading against a trusted clock), and a finished record the
// first time this year a session reached the end of the book. `endPercent` is
// the reader's own end-of-page progress (ScreenshotInfo::endProgressPercent):
// 100 on the book's last page and on its end-of-book screen.
void recordSession(const std::string& bookPath, const std::string& title, const ReaderSession& session, int endPercent);

// Stats backup/restore (CrossInk port): copy the three stats files to
// /crosspoint-backup/ (and back). Missing source files are skipped, not
// an error; false only when nothing was copied or a copy failed.
bool backupStats();
bool restoreStats();

// Today's local day, or false while the clock is not trusted -- the same clock
// the reader stamps sessions with, so the screen and the records agree on what
// "today" means.
bool localToday(int32_t& day);

// Both files into `tally`. Missing files are an empty history, not an error.
void loadTally(Tally& tally);
// The same, reading the tally's whole window instead of stopping once the
// main screen is settled. For the analytics screen, into a fresh tally.
void loadTallyFull(Tally& tally);

// What the Minimal/Dashboard home and sleep screens show, aggregated from the
// same two files in one pass. Days are local day numbers (ReadingStatsCore.h);
// 0 means unknown. progressPercent is -1 when the book has no session yet.
struct HomeStats {
  bool hasBook = false;
  uint32_t bookSeconds = 0;
  uint32_t bookSessions = 0;
  uint32_t bookWpm = 0;  // 0 until enough eligible pages (see ReadingStatsCore)
  int progressPercent = -1;
  int32_t bookStartDay = 0;
  int32_t bookFinishedDay = 0;
  uint32_t totalSeconds = 0;
  uint32_t completedBooks = 0;
  int streak = 0;
  bool todayValid = false;
  int32_t today = 0;
  // Reading seconds by local start hour: morning, afternoon, evening, night.
  uint32_t timeOfDaySeconds[4] = {};
};

// Aggregate for `bookPath` (empty path: global numbers only). Missing files
// are an empty history, not an error.
HomeStats loadHomeStats(const std::string& bookPath);

}  // namespace readingstats
