#include "Game2048Activity.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <cstdio>
#include <cstdlib>

#include "../Shelf.h"
#include "../ui/Toybox.h"
#include "../ui/ToyboxFonts.h"
#include "../ui/ToyboxTheme.h"
#include "Game2048Screens.h"

namespace g = game2048;

namespace {
#if defined(ARDUINO_ARCH_ESP32) || defined(SIMULATOR)
constexpr char kSavePath[] = "/.crosspoint/game2048.sav";
#endif

// The swipe ordinals Game2048Flow decodes. Pinned here, where the real enum
// is visible, so reordering SwipeDir breaks this build instead of sliding
// tiles sideways. See Game2048Flow.h for why the decode lives there and
// why it is not a hand-rolled Back.
static_assert(static_cast<int>(MappedInputManager::SwipeDir::None) == 0, "SwipeDir ordinals moved");
static_assert(static_cast<int>(MappedInputManager::SwipeDir::Left) == 1, "SwipeDir ordinals moved");
static_assert(static_cast<int>(MappedInputManager::SwipeDir::Right) == 2, "SwipeDir ordinals moved");
static_assert(static_cast<int>(MappedInputManager::SwipeDir::Up) == 3, "SwipeDir ordinals moved");
static_assert(static_cast<int>(MappedInputManager::SwipeDir::Down) == 4, "SwipeDir ordinals moved");
}  // namespace

std::unique_ptr<Activity> Game2048Activity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<Game2048Activity>(renderer, mappedInput);
}

void Game2048Activity::onEnter() {
  Activity::onEnter();
  toybox::ensureFonts(renderer);
  loadSave();
  requestUpdate();
}

// One line: best, score, the two banner flags, then the sixteen exponents.
// Parsed into locals and committed only if the whole line is good and every
// exponent is a tile this game can hold, the way Minesweeper loads its
// history: a truncated or hand-edited file starts a fresh game rather than
// half a board. Losing this costs a position, so it fails quietly.
void Game2048Activity::loadSave() {
#if defined(ARDUINO_ARCH_ESP32) || defined(SIMULATOR)
  if (Storage.exists(kSavePath)) {
    char buffer[256] = {};
    if (Storage.readFileToBuffer(kSavePath, buffer, sizeof(buffer)) != 0) {
      long values[4 + g::kCells] = {};
      char* cursor = buffer;
      bool parsed = true;
      for (int i = 0; i < static_cast<int>(sizeof(values) / sizeof(values[0])); ++i) {
        char* next = nullptr;
        values[i] = strtol(cursor, &next, 10);
        if (next == cursor) {
          parsed = false;
          break;
        }
        cursor = next;
      }
      if (parsed && values[0] >= 0 && values[1] >= 0) {
        g::Game loaded{};
        bool sane = true;
        int at = 4;
        for (int column = 0; column < g::kSize && sane; ++column) {
          for (int row = 0; row < g::kSize; ++row) {
            const long exponent = values[at++];
            // 17 is a 131072 tile, past anything a real game reaches; the
            // bound exists so a corrupt byte cannot become a valueOf()
            // shift the board then has to draw.
            if (exponent < 0 || exponent > 17) sane = false;
            loaded.cell[column][row] = static_cast<uint8_t>(exponent);
          }
        }
        if (sane && g::emptyCount(loaded) < g::kCells) {
          best = static_cast<uint32_t>(values[0]);
          loaded.score = static_cast<uint32_t>(values[1]);
          loaded.won = values[2] != 0;
          winAcknowledged = values[3] != 0;
          // A fresh entropy stream for the restored game. The saved board
          // does not carry its rng, so resuming cannot replay the spawns
          // the player already saw coming.
          loaded.rng = static_cast<uint32_t>(millis()) * 2654435761u + 1u;
          game = loaded;
          return;
        }
      }
    }
  }
#endif
  beginGame();
}

void Game2048Activity::save() const {
#if defined(ARDUINO_ARCH_ESP32) || defined(SIMULATOR)
  char line[256];
  int used = snprintf(line, sizeof(line), "%lu %lu %d %d", static_cast<unsigned long>(best),
                      static_cast<unsigned long>(game.score), game.won ? 1 : 0, winAcknowledged ? 1 : 0);
  for (int column = 0; column < g::kSize && used > 0 && used < static_cast<int>(sizeof(line)); ++column) {
    for (int row = 0; row < g::kSize; ++row) {
      used += snprintf(line + used, sizeof(line) - used, " %d", game.cell[column][row]);
    }
  }
  if (used <= 0 || used >= static_cast<int>(sizeof(line))) {
    LOG_ERR("2048", "Save line did not fit %d bytes", static_cast<int>(sizeof(line)));
    return;
  }
  snprintf(line + used, sizeof(line) - used, "\n");
  Storage.writeFile(kSavePath, String(line));
#endif
}

void Game2048Activity::beginGame() {
  // millis() is the only entropy that differs between two boots, and it
  // enters here and nowhere deeper: the core takes a seed and never reaches
  // for a clock, which is what keeps a board replayable from its seed.
  g::start(game, static_cast<uint32_t>(millis()) * 2654435761u + 1u);
  winAcknowledged = false;
  save();
  requestUpdate();
}

void Game2048Activity::applyMove(const g::Dir dir) {
  if (g::phaseOf(game, winAcknowledged) != g::Phase::Playing) return;
  if (!g::move(game, dir)) return;
  if (game.score > best) best = game.score;
  save();
  requestUpdate();
}

void Game2048Activity::keepGoing() {
  winAcknowledged = true;
  save();
  requestUpdate();
}

void Game2048Activity::loop() {
  namespace fui = freeink::ui;

  // Back first, above every other read: the left-edge swipe IS this button
  // (host-tests/backgesture holds every app to asking), and one screen
  // means Back leaves the app. A rightward slide therefore starts
  // mid-board, the same bargain the reader makes with page turns; the
  // edge band belongs to Back everywhere on this device.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    shelf::leave(renderer, mappedInput);
    return;
  }

  const g::Phase phase = g::phaseOf(game, winAcknowledged);

  // The two side keys slide vertically, which is what they are shaped and
  // labelled for, and Confirm answers the phase's question (see
  // Game2048Flow.h). Horizontal slides are swipe-only: Left and Right are
  // unassigned pins on both boards this fork ships for, so reading them
  // would be code for hardware that does not exist. Touch does everything
  // the keys do, per the fork's rule for these keys.
  if (mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    applyMove(g::Dir::Up);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    applyMove(g::Dir::Down);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    switch (g::primaryAction(phase)) {
      case g::PrimaryAction::KeepGoing:
        keepGoing();
        return;
      case g::PrimaryAction::NewGame:
        beginGame();
        return;
      case g::PrimaryAction::None:
        break;
    }
  }

  // The primary input: a swipe in any direction slides that way. Read
  // before the tap path because a swipe is not a tap, and a frame that
  // waits for touchReleased would never see it (that was Trivia's bug).
  // While the win banner is up applyMove refuses, so a swipe cannot answer
  // it by accident; over a finished board there is nothing to slide.
  g::Dir dir;
  if (g::dirFromSwipeCode(static_cast<int>(mappedInput.wasSwipe()), dir)) {
    applyMove(dir);
    return;
  }

  fui::InputSnapshot input;
  int tapX = 0;
  int tapY = 0;
  if (mappedInput.wasScreenTapped(tapX, tapY)) {
    input.touchReleased = true;
    input.touchX = static_cast<int16_t>(tapX);
    input.touchY = static_cast<int16_t>(tapY);
  }
  if (!input.touchReleased || !interactionsReady) return;

  const fui::ActionEvent event = interactions.route(input);
  switch (event.action) {
    case game2048ui::ActionNewGame:
      beginGame();
      return;
    case game2048ui::ActionKeepGoing:
      keepGoing();
      return;
    default:
      return;
  }
}

void Game2048Activity::render(RenderLock&&) {
  namespace fui = freeink::ui;

  renderer.clearScreen();
  fui::GfxRendererTarget target = toybox::makeTarget(renderer);
  const fui::DeviceContext device = target.deviceContext();
  const fui::InputSnapshot noInput{};
  interactionsReady = false;
  toybox::Frame frame(target, device, noInput, interactions);
  toybox::Screen surface(frame);

  game2048ui::BoardModel model;
  model.game = game;
  model.best = best;
  model.phase = g::phaseOf(game, winAcknowledged);
  game2048ui::buildBoard(surface, model);

  interactionsReady = true;
  toybox::reportOverflow(interactions, "2048");

  const auto labels = mappedInput.mapLabels("Back", "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
