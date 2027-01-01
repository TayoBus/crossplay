#include "Game2048Screens.h"

#include <cstdio>

namespace game2048ui {

namespace {

namespace g = game2048;

// The board fills the content width: four 106px tiles and three 8px gaps
// are the 448px between the margins on a 480 panel. Derived from the
// margins rather than restated, so the arithmetic cannot drift from the
// chrome it sits under. On the one wider panel (EEGO, 552) the tiles stay
// this size and the board centres: a bigger tile is not a better tile, and
// the value text is sized for 106.
constexpr int16_t kGap = 8;
constexpr int16_t kCell = 106;
constexpr int16_t kBoardSide = kCell * g::kSize + kGap * (g::kSize - 1);
static_assert(kBoardSide + toybox::kMargin * 2 == toybox::kPanelShort,
              "the board is the content width on the standard panel");

// The header band with the offset rule under it, as Minesweeper wears it.
// A local copy rather than a shared helper, for the reason LinkScreens
// gives: a copy is cheaper than a header dependency between apps.
void toyboxChrome(toybox::Screen& screen, const char* title) {
  fui::HeaderProps header;
  header.title = title;
  header.borderEdges = fui::EdgesNone;
  toybox::absoluteChrome(screen);
  toybox::headerBand(screen, header);
  screen.insetContent(fui::Insets{toybox::kGutter * 3, toybox::kMargin, toybox::kMargin, toybox::kMargin});
}

// How a tile is shaded. Colour does the differentiating in the original;
// here the exponent climbs a ladder the panel can actually show: paper,
// dithered light, solid light, dithered dark, solid dark, then black for
// 64 and everything past it. Six shades for eleven values is not enough on
// its own, so the exponent also counts itself out in pips along the tile's
// foot (see drawTile): shade says roughly how big, pips say exactly, and
// the number says it in words for anyone who reads numbers.
struct Shade {
  fui::Paint fill;
  bool paperText;  // White ink on a dark tile, black ink on a light one.
};

Shade shadeFor(const uint8_t exponent) {
  switch (exponent) {
    case 1:  // 2
      return {fui::Paint::solid(fui::Color::White), false};
    case 2:  // 4
      return {fui::Paint::dither(fui::Color::LightGray), false};
    case 3:  // 8
      return {fui::Paint::solid(fui::Color::LightGray), false};
    case 4:  // 16
      return {fui::Paint::dither(fui::Color::DarkGray), false};
    case 5:  // 32
      return {fui::Paint::solid(fui::Color::DarkGray), true};
    default:  // 64 and up: black, the loudest thing on the board.
      return {fui::Paint::solid(fui::Color::Black), true};
  }
}

void drawTile(toybox::Screen& screen, const fui::Rect& box, const uint8_t exponent) {
  if (exponent == 0) {
    // An empty cell is a hairline square and nothing else. Filling it with
    // any gray would spend the ladder's first rung on the absence of a
    // tile, and the 2 needs that rung.
    screen.target().stroke(box, fui::Paint::solid(fui::Color::Black), toybox::kHairline);
    return;
  }
  const Shade shade = shadeFor(exponent);
  screen.target().fill(box, shade.fill);
  screen.target().stroke(box, fui::Paint::solid(fui::Color::Black), toybox::kRule);

  char label[8];
  std::snprintf(label, sizeof(label), "%lu", static_cast<unsigned long>(g::valueOf(exponent)));
  fui::TextStyle value;
  // Four digits at the display cut would crowd a 106px tile; the UI cut
  // keeps 1024 and 2048 (and whatever is past them) comfortably inside.
  const bool wide = exponent >= 10;
  value.font = wide ? toybox::kUiFont : toybox::kDisplayFont;
  value.color = shade.paperText ? fui::Color::White : fui::Color::Black;
  value.align = fui::TextAlign::Center;
  // Lifted a little so the pips below do not crowd the digits.
  const fui::Rect textBox = fui::makeRect(box.x, static_cast<int16_t>(box.y - 6), box.width, box.height);
  screen.target().text(toybox::inkCentred(textBox, wide ? toybox::kUiCut : toybox::kDisplayCut), label, value);

  // The exponent, counted in pips: one for a 2, eleven for the 2048. This
  // is the pattern half of the differentiation, and it is what separates
  // the black tiles (64 through 2048 share a fill) at a glance. Capped at
  // the win exponent so a tile past it does not march pips off its own
  // edge; past 2048 the number is the distinction and needs no help.
  const int pips = exponent < g::kWinExponent ? exponent : g::kWinExponent;
  constexpr int16_t kPip = 5;
  constexpr int16_t kPipStep = 8;
  const int16_t pipsWidth = static_cast<int16_t>(pips * kPipStep - (kPipStep - kPip));
  const int16_t pipsLeft = static_cast<int16_t>(box.x + (box.width - pipsWidth) / 2);
  const int16_t pipsTop = static_cast<int16_t>(box.bottom() - 14);
  const fui::Paint pipInk = fui::Paint::solid(shade.paperText ? fui::Color::White : fui::Color::Black);
  for (int i = 0; i < pips; ++i) {
    screen.target().fill(fui::makeRect(static_cast<int16_t>(pipsLeft + i * kPipStep), pipsTop, kPip, kPip), pipInk);
  }
}

void scoreStrip(toybox::Screen& screen, const BoardModel& model) {
  const fui::Rect strip = screen.takeTop(44, toybox::kGutter);
  char line[32];
  fui::TextStyle score;
  score.font = toybox::kUiFont;
  score.align = fui::TextAlign::Left;
  std::snprintf(line, sizeof(line), "SCORE %lu", static_cast<unsigned long>(model.game.score));
  screen.target().text(toybox::inkCentred(strip, toybox::kUiCut), line, score);

  fui::TextStyle best = score;
  best.align = fui::TextAlign::Right;
  std::snprintf(line, sizeof(line), "BEST %lu", static_cast<unsigned long>(model.best));
  screen.target().text(toybox::inkCentred(strip, toybox::kUiCut), line, best);
}

// The line under the board: what to do next, in the phase's own words.
const char* statusLine(const BoardModel& model) {
  switch (model.phase) {
    case g::Phase::Playing:
      return "SWIPE TO SLIDE. EQUAL TILES MERGE.";
    case g::Phase::WonBanner:
      return "YOU MADE 2048.";
    case g::Phase::Over:
      return "NO MOVES LEFT.";
  }
  return "";
}

void actionRow(toybox::Screen& screen, const BoardModel& model) {
  const fui::Rect row = screen.takeBottom(toybox::kPillHeight, toybox::kGutter);
  if (model.phase == g::Phase::WonBanner) {
    // Two doors, side by side: keep going is the one the game hopes for,
    // so it takes the left and the wider half is not needed; equal halves
    // say the choice is real.
    const int16_t half = static_cast<int16_t>((row.width - toybox::kGutter) / 2);
    fui::ButtonProps keep;
    keep.label = "KEEP GOING";
    keep.action = ActionKeepGoing;
    screen.button(keep, fui::makeRect(row.x, row.y, half, row.height));
    fui::ButtonProps fresh;
    fresh.label = "NEW GAME";
    fresh.action = ActionNewGame;
    fresh.styles = toybox::rowStyles();
    screen.button(fresh, fui::makeRect(static_cast<int16_t>(row.x + half + toybox::kGutter), row.y,
                                       static_cast<int16_t>(row.width - half - toybox::kGutter), row.height));
    return;
  }
  fui::ButtonProps fresh;
  fresh.label = "NEW GAME";
  fresh.action = ActionNewGame;
  // Outlined while a game is live, so the destructive door is not the
  // loudest thing on the screen; solid once the game is over, when it is
  // the only door left.
  if (model.phase == g::Phase::Playing) fresh.styles = toybox::rowStyles();
  screen.button(fresh, row);
}

}  // namespace

void buildBoard(toybox::Screen& screen, const BoardModel& model) {
  toyboxChrome(screen, "2048");

  // Taken before the board is drawn, so no branch can skip the way out.
  actionRow(screen, model);
  scoreStrip(screen, model);

  const fui::Rect area = screen.body();
  const int16_t left = static_cast<int16_t>(area.x + (area.width - kBoardSide) / 2);
  const int16_t top = area.y;
  for (int column = 0; column < g::kSize; ++column) {
    for (int row = 0; row < g::kSize; ++row) {
      const fui::Rect box = fui::makeRect(static_cast<int16_t>(left + column * (kCell + kGap)),
                                          static_cast<int16_t>(top + row * (kCell + kGap)), kCell, kCell);
      drawTile(screen, box, model.game.cell[column][row]);
    }
  }

  fui::TextStyle status;
  status.font = toybox::kTileFont;
  status.align = fui::TextAlign::Center;
  screen.target().text(fui::makeRect(area.x, static_cast<int16_t>(top + kBoardSide + toybox::kGutter), area.width, 26),
                       statusLine(model), status);
}

}  // namespace game2048ui
