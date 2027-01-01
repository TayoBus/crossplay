// The 2048 rulebook, checked without a panel.
//
// Slides are tested through slide(), which deals no tile, against exact
// hand-built boards: a spawn is random by design, and an assertion about a
// slide that depends on a seed is an assertion about the seed. move() gets
// the properties that are about the deal itself: a tile appears if and only
// if the board changed, on an empty cell, worth 2 or 4.

#include <cstdio>
#include <cstring>

#include "Game2048Core.h"
#include "Game2048Flow.h"

using namespace game2048;

static int checks = 0;
static int failures = 0;

#define CHECK(cond)                                               \
  do {                                                            \
    ++checks;                                                     \
    if (!(cond)) {                                                \
      ++failures;                                                 \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                             \
  } while (0)

namespace {

// Build a game from sixteen VALUES in reading order (row by row), so a test
// board looks like the board. Values must be 0 or a power of two.
Game boardOf(const int values[kCells]) {
  Game game{};
  game.rng = 12345u;
  for (int row = 0; row < kSize; ++row) {
    for (int column = 0; column < kSize; ++column) {
      const int value = values[row * kSize + column];
      uint8_t exponent = 0;
      while ((1 << exponent) < value) ++exponent;
      game.cell[column][row] = value == 0 ? 0 : exponent;
    }
  }
  return game;
}

bool boardIs(const Game& game, const int values[kCells]) {
  const Game expected = boardOf(values);
  return std::memcmp(game.cell, expected.cell, sizeof(game.cell)) == 0;
}

int tileCount(const Game& game) { return kCells - emptyCount(game); }

void testSlideLeftMergesAndCompacts() {
  const int start[kCells] = {2, 0, 2, 4,  //
                             0, 0, 0, 0,  //
                             4, 4, 8, 8,  //
                             2, 4, 8, 16};
  const int want[kCells] = {4, 4, 0, 0,   //
                            0, 0, 0, 0,   //
                            8, 16, 0, 0,  //
                            2, 4, 8, 16};
  Game game = boardOf(start);
  CHECK(slide(game, Dir::Left));
  CHECK(boardIs(game, want));
  CHECK(game.score == 4 + 8 + 16);
}

void testSlideRightMergesTowardsTheRightWall() {
  const int start[kCells] = {2, 2, 4, 0,  //
                             8, 0, 8, 8,  //
                             0, 0, 0, 0,  //
                             0, 0, 0, 0};
  // The pair nearest the wall merges: [2,2,4] right is [4,4] with the new
  // 4 on the right, not [8] and not the merged pair on the left.
  const int want[kCells] = {0, 0, 4, 4,  //
                            0, 0, 8, 16,  //
                            0, 0, 0, 0,   //
                            0, 0, 0, 0};
  Game game = boardOf(start);
  CHECK(slide(game, Dir::Right));
  CHECK(boardIs(game, want));
  CHECK(game.score == 4 + 16);
}

void testSlideUpAndDownWorkOnColumns() {
  const int start[kCells] = {2, 4, 0, 0,  //
                             2, 0, 0, 0,  //
                             4, 4, 0, 0,  //
                             0, 4, 0, 0};
  const int wantUp[kCells] = {4, 8, 0, 0,  //
                              4, 4, 0, 0,  //
                              0, 0, 0, 0,  //
                              0, 0, 0, 0};
  Game up = boardOf(start);
  CHECK(slide(up, Dir::Up));
  CHECK(boardIs(up, wantUp));
  CHECK(up.score == 4 + 8);

  // Column two is [4,0,4,4]: going down, the pair nearest the floor
  // merges, so the 8 lands on the floor and the spare 4 above it.
  const int wantDown[kCells] = {0, 0, 0, 0,  //
                                0, 0, 0, 0,  //
                                4, 4, 0, 0,  //
                                4, 8, 0, 0};
  Game down = boardOf(start);
  CHECK(slide(down, Dir::Down));
  CHECK(boardIs(down, wantDown));
  CHECK(down.score == 4 + 8);
}

void testATileMergesAtMostOncePerMove() {
  // The classic trap, in every direction: [2,2,4] is [4,4], never [8],
  // because the 4 the merge just made is spent for this move.
  const int row[kCells] = {2, 2, 4, 0,  //
                           0, 0, 0, 0,  //
                           0, 0, 0, 0,  //
                           0, 0, 0, 0};
  const int rowWant[kCells] = {4, 4, 0, 0,  //
                               0, 0, 0, 0,  //
                               0, 0, 0, 0,  //
                               0, 0, 0, 0};
  Game left = boardOf(row);
  CHECK(slide(left, Dir::Left));
  CHECK(boardIs(left, rowWant));
  CHECK(left.score == 4);

  // Four of a kind make two pairs, not one tile and a leftover, and the
  // score counts both merges.
  const int four[kCells] = {2, 2, 2, 2,  //
                            4, 4, 4, 0,  //
                            0, 0, 0, 0,  //
                            0, 0, 0, 0};
  const int fourWant[kCells] = {4, 4, 0, 0,  //
                                8, 4, 0, 0,  //
                                0, 0, 0, 0,  //
                                0, 0, 0, 0};
  Game pairs = boardOf(four);
  CHECK(slide(pairs, Dir::Left));
  CHECK(boardIs(pairs, fourWant));
  CHECK(pairs.score == 4 + 4 + 8);

  // Same trap standing up, so the column path is held to it too.
  const int column[kCells] = {2, 0, 0, 0,  //
                              2, 0, 0, 0,  //
                              4, 0, 0, 0,  //
                              0, 0, 0, 0};
  const int columnWant[kCells] = {4, 0, 0, 0,  //
                                  4, 0, 0, 0,  //
                                  0, 0, 0, 0,  //
                                  0, 0, 0, 0};
  Game up = boardOf(column);
  CHECK(slide(up, Dir::Up));
  CHECK(boardIs(up, columnWant));
}

void testAMoveThatChangesNothingDealsNothing() {
  const int start[kCells] = {2, 4, 8, 16,  //
                             0, 0, 0, 0,   //
                             0, 0, 0, 0,   //
                             0, 0, 0, 0};
  Game game = boardOf(start);
  game.score = 100;
  // Already packed against the left wall with no equal neighbours.
  CHECK(!slide(game, Dir::Left));
  CHECK(boardIs(game, start));
  CHECK(game.score == 100);
  // And through move(): no change, no spawn, same board, same score.
  CHECK(!move(game, Dir::Left));
  CHECK(boardIs(game, start));
  CHECK(tileCount(game) == 4);
  CHECK(game.score == 100);
}

void testAChangingMoveDealsExactlyOneTileOnAnEmptyCell() {
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    const int start[kCells] = {2, 0, 0, 0,  //
                               0, 0, 0, 0,  //
                               0, 0, 0, 0,  //
                               0, 0, 0, 0};
    Game game = boardOf(start);
    game.rng = seed * 2654435761u + 1u;
    CHECK(move(game, Dir::Right));
    // The slid 2 plus exactly one dealt tile, worth 2 or 4.
    CHECK(tileCount(game) == 2);
    CHECK(game.cell[3][0] == 1);
    for (int column = 0; column < kSize; ++column) {
      for (int row = 0; row < kSize; ++row) {
        if (column == 3 && row == 0) continue;
        CHECK(game.cell[column][row] == 0 || game.cell[column][row] == 1 || game.cell[column][row] == 2);
      }
    }
  }
}

void testSpawnOddsAndFullBoard() {
  // A 4 one time in ten. Counted over many deals on a one-gap board, with
  // a band wide enough for the rng and narrow enough to catch 50/50 or
  // always-2.
  int fours = 0;
  const int trials = 4000;
  for (int trial = 0; trial < trials; ++trial) {
    Game game{};
    game.rng = static_cast<uint32_t>(trial + 1) * 2654435761u + 7u;
    for (int column = 0; column < kSize; ++column) {
      for (int row = 0; row < kSize; ++row) game.cell[column][row] = 1;
    }
    game.cell[0][0] = 0;
    CHECK(spawn(game));
    CHECK(game.cell[0][0] == 1 || game.cell[0][0] == 2);
    if (game.cell[0][0] == 2) ++fours;
  }
  CHECK(fours > trials / 20);
  CHECK(fours < trials / 5);

  Game full{};
  full.rng = 99u;
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) full.cell[column][row] = 1;
  }
  CHECK(!spawn(full));
}

void testStartDealsTwoTiles() {
  for (uint32_t seed = 1; seed <= 100; ++seed) {
    Game game{};
    start(game, seed * 40503u + 1u);
    CHECK(tileCount(game) == 2);
    CHECK(game.score == 0);
    CHECK(!game.won);
    CHECK(canMove(game));
  }
}

void testGameOverDetection() {
  // A checkerboard of 2s and 4s: full, and no equal neighbours anywhere.
  const int dead[kCells] = {2, 4, 2, 4,  //
                            4, 2, 4, 2,  //
                            2, 4, 2, 4,  //
                            4, 2, 4, 2};
  Game game = boardOf(dead);
  CHECK(over(game));
  CHECK(!canMove(game));
  const Dir dirs[4] = {Dir::Left, Dir::Right, Dir::Up, Dir::Down};
  for (const Dir dir : dirs) CHECK(!move(game, dir));
  CHECK(boardIs(game, dead));

  // One equal pair revives it, and so does one empty cell.
  const int pair[kCells] = {2, 2, 4, 8,    //
                            4, 8, 16, 32,  //
                            8, 16, 32, 64,  //
                            16, 32, 64, 128};
  CHECK(!over(boardOf(pair)));
  const int gap[kCells] = {2, 4, 2, 4,  //
                           4, 2, 4, 2,  //
                           2, 4, 2, 4,  //
                           4, 2, 4, 0};
  CHECK(!over(boardOf(gap)));
}

void testWinLatchesAndPlayContinues() {
  const int start[kCells] = {1024, 1024, 0, 0,  //
                             0, 0, 0, 0,        //
                             0, 0, 0, 0,        //
                             0, 0, 0, 0};
  Game game = boardOf(start);
  CHECK(!game.won);
  CHECK(slide(game, Dir::Left));
  CHECK(game.won);
  CHECK(highest(game) == kWinExponent);
  CHECK(valueOf(highest(game)) == 2048u);
  CHECK(game.score == 2048u);

  // Past the win the rules do not stop: tiles still slide and merge, and
  // the latch stays latched rather than re-firing.
  const int past[kCells] = {2048, 2048, 0, 0,  //
                            0, 0, 0, 0,        //
                            0, 0, 0, 0,        //
                            0, 0, 0, 0};
  Game beyond = boardOf(past);
  beyond.won = true;
  CHECK(move(beyond, Dir::Left));
  CHECK(beyond.won);
  CHECK(valueOf(highest(beyond)) == 4096u);
  CHECK(beyond.score == 4096u);
}

void testScoreOnlyCountsMerges() {
  // Sliding without merging scores nothing, however far the tiles travel.
  const int start[kCells] = {0, 0, 0, 2,  //
                             0, 0, 4, 0,  //
                             0, 8, 0, 0,  //
                             16, 0, 0, 0};
  Game game = boardOf(start);
  CHECK(slide(game, Dir::Left));
  CHECK(game.score == 0);
  CHECK(slide(game, Dir::Right));
  CHECK(game.score == 0);
}

void testFlowRouting() {
  Dir dir = Dir::Up;
  CHECK(!dirFromSwipeCode(0, dir));  // None leaves the answer untouched.
  CHECK(dir == Dir::Up);
  CHECK(dirFromSwipeCode(1, dir) && dir == Dir::Left);
  CHECK(dirFromSwipeCode(2, dir) && dir == Dir::Right);
  CHECK(dirFromSwipeCode(3, dir) && dir == Dir::Up);
  CHECK(dirFromSwipeCode(4, dir) && dir == Dir::Down);
  CHECK(!dirFromSwipeCode(99, dir));

  Game game{};
  start(game, 42u);
  CHECK(phaseOf(game, false) == Phase::Playing);
  CHECK(primaryAction(Phase::Playing) == PrimaryAction::None);
  CHECK(primaryAction(Phase::WonBanner) == PrimaryAction::KeepGoing);
  CHECK(primaryAction(Phase::Over) == PrimaryAction::NewGame);

  game.won = true;
  CHECK(phaseOf(game, false) == Phase::WonBanner);
  CHECK(phaseOf(game, true) == Phase::Playing);

  // Won and dead on the same move: the banner is answered first.
  const int dead[kCells] = {2, 4, 2, 4,  //
                            4, 2, 4, 2,  //
                            2, 4, 2, 4,  //
                            4, 2, 4, 2048};
  Game finished = boardOf(dead);
  finished.won = true;
  CHECK(phaseOf(finished, false) == Phase::WonBanner);
  CHECK(phaseOf(finished, true) == Phase::Over);
}

}  // namespace

int main() {
  testSlideLeftMergesAndCompacts();
  testSlideRightMergesTowardsTheRightWall();
  testSlideUpAndDownWorkOnColumns();
  testATileMergesAtMostOncePerMove();
  testAMoveThatChangesNothingDealsNothing();
  testAChangingMoveDealsExactlyOneTileOnAnEmptyCell();
  testSpawnOddsAndFullBoard();
  testStartDealsTwoTiles();
  testGameOverDetection();
  testWinLatchesAndPlayContinues();
  testScoreOnlyCountsMerges();
  testFlowRouting();
  std::printf("%d checks, %d failed\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
