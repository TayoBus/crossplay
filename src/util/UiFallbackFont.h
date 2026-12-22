#pragma once

#include <GfxRenderer.h>

#include "fontIds.h"

// UI fallback font (CrossInk port): when enabled, UI strings containing
// codepoints the Ubuntu UI fonts lack fall back to the built-in Noto
// Sans 12 (broader coverage) instead of rendering holes. An SD-card
// font fallback registered for the same primary always wins: enabling
// never replaces it, and disabling only clears our own registration.
namespace ui_fallback {

inline void apply(GfxRenderer& renderer, bool enabled) {
  constexpr int kUiFonts[] = {UI_10_FONT_ID, UI_12_FONT_ID, SMALL_FONT_ID};
  for (const int primary : kUiFonts) {
    if (enabled) {
      if (!renderer.hasFallbackFont(primary)) renderer.setFallbackFont(primary, NOTOSANS_12_FONT_ID);
    } else if (renderer.fallbackFontFor(primary) == NOTOSANS_12_FONT_ID) {
      renderer.clearFallbackFont(primary);
    }
  }
}

}  // namespace ui_fallback
