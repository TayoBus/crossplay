#pragma once

class Epub;
class GfxRenderer;

namespace publisher_fonts {

// Embedded publisher fonts (CrossInk port), opt-in and default off.
// When enabled (and embedded style is on), the book's primary
// @font-face family -- static TTF/OTF only, at most 2 MiB per face and
// 4 MiB per book -- is extracted to <cache>/publisher-fonts/ and used
// as the whole-book reader font. Per-element multi-family layout is
// not ported; any failure falls back to the selected reader font and
// never blocks opening the book.
//
// CrossPointSettings::getReaderFontId() consults activeFontId(), so
// the render spec, section cache and clipping all agree on the font.
bool activate(Epub& epub, GfxRenderer& renderer);
void deactivate(GfxRenderer& renderer);
// Re-drive the face at the current reader point size after an in-book
// size change. No-op when inactive or already at that size.
void reloadIfSizeChanged(GfxRenderer& renderer);
int activeFontId();

}  // namespace publisher_fonts
