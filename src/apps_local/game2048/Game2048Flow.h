#pragma once

// 2048's input routing. Freestanding: no renderer, no Activity.
//
// This game is one screen, so there is no navigation machine to own. What
// this file owns is the one decision the shell cannot make by reading a
// button: which slide a swipe means, and what the Confirm key means in each
// state the board can be in. Both are pure functions of values the shell
// already has, so the host suite can hold them to account.
//
// The swipe arrives as an ordinal, not as MappedInputManager::SwipeDir,
// because that type lives with the renderer and this header must stay
// host-compilable. The Activity static_asserts the ordinals it passes, so a
// reordered SwipeDir fails the device build instead of sliding tiles the
// wrong way. Reading the horizontal directions here is also what keeps
// host-tests/backgesture honest: that suite forbids an Activity from
// building its own Back out of a sideways swipe, and this app does not.
// Back is Button::Back, read first in loop(), and the left-edge swipe that
// means Back never reaches this file. What reaches it is the mid-screen
// swipe MappedInputManager deliberately leaves to activities that consume
// horizontal directions, and here it slides tiles.

#include <cstdint>

#include "Game2048Core.h"

namespace game2048 {

// MappedInputManager::SwipeDir ordinals: None, Left, Right, Up, Down.
// Returns false for None (and anything unknown), leaving `dir` untouched.
constexpr bool dirFromSwipeCode(const int code, Dir& dir) {
  switch (code) {
    case 1:
      dir = Dir::Left;
      return true;
    case 2:
      dir = Dir::Right;
      return true;
    case 3:
      dir = Dir::Up;
      return true;
    case 4:
      dir = Dir::Down;
      return true;
    default:
      return false;
  }
}

// What the board is asking of the player right now. Derived from the game
// plus whether the win banner has been acknowledged, never stored, so a
// restored position asks the same question the saved one did.
enum class Phase : uint8_t {
  // Tiles can still slide and nothing is owed an answer.
  Playing,
  // The winning tile exists and the banner is up. Slides wait until the
  // player chooses to keep going or start over: a swipe meant for the
  // board must not silently answer a question the player has not read.
  WonBanner,
  // No slide can change the board.
  Over,
};

constexpr Phase phaseOf(const Game& game, const bool winAcknowledged) {
  // The banner outranks game over: the move that makes 2048 can also fill
  // the last gap, and the player is owed the win before the verdict.
  // Keeping going then lands on Over, which is the truth by then.
  if (game.won && !winAcknowledged) return Phase::WonBanner;
  if (over(game)) return Phase::Over;
  return Phase::Playing;
}

// What Confirm does, per phase. The Sticky's third key is an alias for the
// obvious tap, never the only way: during play it does nothing, because a
// key that restarted a live game by accident would be the one destructive
// control on the device with no label on it.
enum class PrimaryAction : uint8_t { None, KeepGoing, NewGame };

constexpr PrimaryAction primaryAction(const Phase phase) {
  switch (phase) {
    case Phase::Playing:
      return PrimaryAction::None;
    case Phase::WonBanner:
      return PrimaryAction::KeepGoing;
    case Phase::Over:
      return PrimaryAction::NewGame;
  }
  return PrimaryAction::None;
}

}  // namespace game2048
