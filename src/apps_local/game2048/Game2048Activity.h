#pragma once

// 2048 on the device. The thin layer: renderer, storage, input, shelf.
//
// A plain Activity rather than a LinkActivity: this game is solitaire, the
// same call Minesweeper made. One screen, so no navigation state either;
// the only shell state is the best score and whether the win banner has
// been answered, and both are persisted with the board so leaving mid-game
// and coming back is the same game, banner included.

#include <memory>

#include "../../activities/Activity.h"
#include "../ui/ToyboxScreen.h"
#include "Game2048Core.h"
#include "Game2048Flow.h"

class Game2048Activity final : public Activity {
 public:
  Game2048Activity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("2048", renderer, mappedInput) {}
  ~Game2048Activity() override = default;

  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void beginGame();
  void applyMove(game2048::Dir dir);
  void keepGoing();
  void loadSave();
  void save() const;

  game2048::Game game{};
  uint32_t best = 0;
  bool winAcknowledged = false;

  toybox::Interactions interactions;
  bool interactionsReady = false;
};
