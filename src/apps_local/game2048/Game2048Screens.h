#pragma once

// 2048 on screen. Freestanding builders over a plain model: these know
// FreeInkUI and Toybox tokens and nothing else, so host-tests/ui could build
// the screen against a fake draw target and ask what it drew and what it
// made tappable.
//
// One screen, because the game is one board. The score, the best, the
// verdict and the way to a fresh board all live around the tiles rather
// than behind a menu: a player who opens 2048 wants the position they left,
// not a front door.

#include "../ui/ToyboxScreen.h"
#include "Game2048Core.h"
#include "Game2048Flow.h"

namespace game2048ui {

namespace fui = freeink::ui;

enum : fui::ActionId {
  ActionNewGame = 1,
  ActionKeepGoing = 2,
};

struct BoardModel {
  game2048::Game game{};
  uint32_t best = 0;
  game2048::Phase phase = game2048::Phase::Playing;
};

void buildBoard(toybox::Screen& screen, const BoardModel& model);

}  // namespace game2048ui
