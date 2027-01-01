#pragma once

// 2048, the rules. Freestanding: no renderer, no Activity, no storage.
//
// The board holds EXPONENTS, not values: 0 is empty, 1 is a 2, 11 is the
// 2048 the game is named for. That keeps the whole position in sixteen bytes
// (which is also the save file), makes "can these merge" an equality test,
// and makes the tile's shade a direct read of the number that decides it.
//
// Three properties are built in rather than checked for:
//
//   * **A tile merges at most once per move.** The slide walks each line
//     from the wall the tiles are heading for and writes into a fresh line;
//     a cell written by a merge is marked spent, so [2,2,4] sliding left is
//     [4,4] and never [8]. The classic bug is merging in place, where the
//     new 4 is still standing in the path of the old one.
//   * **A spawn follows only a move that changed the board.** move() is
//     slide() plus spawn(), and spawn() is unreachable when slide() reports
//     no change, so pushing tiles against a wall they already touch costs
//     nothing and deals nothing.
//   * **Game over is derived, never latched from a move.** over() asks the
//     board (no empty cell, no equal neighbours), so a position restored
//     from the card answers the same as the one that was saved.

#include <cstdint>

namespace game2048 {

constexpr int kSize = 4;
constexpr int kCells = kSize * kSize;
// The exponent of the tile that wins the game: 2^11 = 2048.
constexpr uint8_t kWinExponent = 11;

enum class Dir : uint8_t { Left, Right, Up, Down };

struct Game {
  // cell[column][row], exponent or 0. Column-major like Minesweeper's board,
  // so the two grids in this fork index the same way.
  uint8_t cell[kSize][kSize];
  uint32_t score;
  uint32_t rng;
  // Latched the first time a merge makes the winning tile. The game does
  // not stop: the shell shows its banner once and play continues past it,
  // which is why this is a fact about the run and not a status that ends it.
  bool won;
};

inline uint32_t nextRandom(uint32_t& state) {
  if (state == 0) state = 0x9E3779B9u;
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

constexpr uint32_t valueOf(const uint8_t exponent) {
  return exponent == 0 ? 0u : (1u << exponent);
}

inline int emptyCount(const Game& game) {
  int count = 0;
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) {
      if (game.cell[column][row] == 0) ++count;
    }
  }
  return count;
}

inline uint8_t highest(const Game& game) {
  uint8_t best = 0;
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) {
      if (game.cell[column][row] > best) best = game.cell[column][row];
    }
  }
  return best;
}

// Deal one tile onto a uniformly chosen empty cell: a 2 nine times in ten,
// a 4 the tenth. Returns false on a full board, which move() cannot produce
// (a slide that changed a full board must have merged, freeing a cell), but
// start() and the tests ask directly, so the answer is honest either way.
inline bool spawn(Game& game) {
  const int empties = emptyCount(game);
  if (empties == 0) return false;
  int pick = static_cast<int>(nextRandom(game.rng) % static_cast<uint32_t>(empties));
  const uint8_t exponent = (nextRandom(game.rng) % 10u == 0u) ? 2 : 1;
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) {
      if (game.cell[column][row] != 0) continue;
      if (pick-- == 0) {
        game.cell[column][row] = exponent;
        return true;
      }
    }
  }
  return false;  // Unreachable: pick counted the same empties emptyCount did.
}

inline void start(Game& game, const uint32_t seed) {
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) game.cell[column][row] = 0;
  }
  game.score = 0;
  game.rng = seed;
  game.won = false;
  spawn(game);
  spawn(game);
}

// One line of four, slid towards index 0. Returns the score the merges made.
// `merged` is the merge-once rule: the cell a merge just wrote is spent for
// the rest of this move, so a third equal tile stops beside it instead of
// doubling it again.
inline uint32_t slideLine(uint8_t line[kSize]) {
  uint8_t out[kSize] = {};
  bool merged[kSize] = {};
  int write = 0;
  uint32_t gained = 0;
  for (int read = 0; read < kSize; ++read) {
    const uint8_t tile = line[read];
    if (tile == 0) continue;
    if (write > 0 && out[write - 1] == tile && !merged[write - 1]) {
      out[write - 1] = static_cast<uint8_t>(tile + 1);
      merged[write - 1] = true;
      gained += valueOf(out[write - 1]);
    } else {
      out[write++] = tile;
    }
  }
  for (int i = 0; i < kSize; ++i) line[i] = out[i];
  return gained;
}

// Slide and merge every line towards `dir`, WITHOUT dealing the next tile.
// Split from move() so the merge rules can be tested against exact boards:
// a spawn is random by design and would make every assertion about a slide
// an assertion about a seed. Returns whether the board changed; the score
// and the win latch move only when it did.
inline bool slide(Game& game, const Dir dir) {
  uint8_t before[kSize][kSize];
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) before[column][row] = game.cell[column][row];
  }

  uint32_t gained = 0;
  for (int fixed = 0; fixed < kSize; ++fixed) {
    // Read the line starting at the wall the tiles head for, slide it
    // towards index 0, and write it back the same way round. One line
    // routine for all four directions, so the merge rule cannot be right
    // going left and wrong going up.
    uint8_t line[kSize];
    for (int i = 0; i < kSize; ++i) {
      const int along = (dir == Dir::Right || dir == Dir::Down) ? (kSize - 1 - i) : i;
      line[i] = (dir == Dir::Left || dir == Dir::Right) ? game.cell[along][fixed] : game.cell[fixed][along];
    }
    gained += slideLine(line);
    for (int i = 0; i < kSize; ++i) {
      const int along = (dir == Dir::Right || dir == Dir::Down) ? (kSize - 1 - i) : i;
      if (dir == Dir::Left || dir == Dir::Right) {
        game.cell[along][fixed] = line[i];
      } else {
        game.cell[fixed][along] = line[i];
      }
    }
  }

  bool changed = false;
  for (int column = 0; column < kSize && !changed; ++column) {
    for (int row = 0; row < kSize; ++row) {
      if (game.cell[column][row] != before[column][row]) changed = true;
    }
  }
  if (!changed) return false;
  game.score += gained;
  if (highest(game) >= kWinExponent) game.won = true;
  return true;
}

// A whole turn: slide, and deal exactly one tile if (and only if) the slide
// changed the board. Returns whether the turn happened, which is what the
// shell repaints and saves on.
inline bool move(Game& game, const Dir dir) {
  if (!slide(game, dir)) return false;
  spawn(game);
  return true;
}

// Whether any move can change the board: an empty cell to slide into, or an
// equal pair to merge. Asked of the board rather than remembered, per the
// header note.
inline bool canMove(const Game& game) {
  for (int column = 0; column < kSize; ++column) {
    for (int row = 0; row < kSize; ++row) {
      const uint8_t tile = game.cell[column][row];
      if (tile == 0) return true;
      if (column + 1 < kSize && game.cell[column + 1][row] == tile) return true;
      if (row + 1 < kSize && game.cell[column][row + 1] == tile) return true;
    }
  }
  return false;
}

inline bool over(const Game& game) { return !canMove(game); }

}  // namespace game2048
