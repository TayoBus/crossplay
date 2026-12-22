#include "PublisherFonts.h"

#include <Epub.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <SdCardFontRegistry.h>
#include <TtfEpdFont.h>
#include <VectorFontSupport.h>

#include <array>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "util/CrossInkPortCore.h"

namespace publisher_fonts {
namespace {

constexpr size_t kMaxFaceBytes = 2 * 1024 * 1024;
constexpr size_t kMaxBookBytes = 4 * 1024 * 1024;
constexpr size_t kMaxCssBytes = 512 * 1024;

#if CROSSPOINT_VECTOR_FONTS
std::unique_ptr<TtfEpdFont> gFont;
std::array<HalFile, 4> gFiles;
std::array<bool, 4> gPresent{};
int gFontId = 0;
uint8_t gPointSize = 0;
std::string gBookPath;
std::string gFamily;
#endif

int computeFontId(const std::string& bookPath, const std::string& family, const uint8_t pointSize) {
  const std::string key = bookPath + "\x01publisher\x01" + family;
  const size_t h = std::hash<std::string>{}(key);
  // Keep clear of built-in/SD ids the same way SD TTF ids do: a large
  // positive hash mixed with the point size.
  return static_cast<int>((h & 0x3fffffffu) ^ (static_cast<size_t>(pointSize) << 16) ^ 0x2a000000u);
}

}  // namespace

int activeFontId() {
#if CROSSPOINT_VECTOR_FONTS
  return gFontId;
#else
  return 0;
#endif
}

bool activate(Epub& epub, GfxRenderer& renderer) {
#if !CROSSPOINT_VECTOR_FONTS
  (void)epub;
  (void)renderer;
  return false;
#else
  deactivate(renderer);
  if (SETTINGS.publisherFonts == 0 || SETTINGS.embeddedStyle == 0) return false;

  // Collect faces per family from every stylesheet.
  struct Face {
    std::string href;
    size_t size = 0;
  };
  std::map<std::string, std::array<Face, 4>> families;  // lowercased family -> styles
  std::map<std::string, std::string> displayNames;
  for (const std::string& cssHref : epub.getCssFiles()) {
    size_t cssSize = 0;
    if (!epub.getItemSize(cssHref, &cssSize) || cssSize == 0 || cssSize > kMaxCssBytes) continue;
    size_t readSize = 0;
    uint8_t* bytes = epub.readItemContentsToBytes(cssHref, &readSize, /*trailingNullByte=*/true);
    if (!bytes) continue;
    const std::string css(reinterpret_cast<const char*>(bytes), readSize);
    free(bytes);
    for (const auto& rule : crossinkport::parseFontFaceRules(css)) {
      const std::string href = crossinkport::resolveEpubHref(cssHref, rule.src);
      if (href.empty() || !crossinkport::publisherFontExtensionOk(href)) continue;
      size_t size = 0;
      if (!epub.getItemSize(href, &size) || size == 0 || size > kMaxFaceBytes) continue;
      const std::string key = crossinkport::cssLower(rule.family);
      auto& styles = families[key];
      if (styles[rule.style].href.empty()) {
        styles[rule.style] = Face{href, size};
        displayNames[key] = rule.family;
      }
    }
  }

  // Primary family: has a regular face, most styles, first seen wins ties
  // (map order is alphabetical, so prefer strictly more styles).
  std::string bestKey;
  int bestStyles = 0;
  for (const auto& [key, styles] : families) {
    if (styles[0].href.empty()) continue;
    int count = 0;
    size_t total = 0;
    for (const auto& face : styles) {
      if (!face.href.empty()) {
        count++;
        total += face.size;
      }
    }
    if (total > kMaxBookBytes) continue;
    if (count > bestStyles) {
      bestStyles = count;
      bestKey = key;
    }
  }
  if (bestKey.empty()) {
    LOG_DBG("PUBF", "No usable embedded font family in %s", epub.getPath().c_str());
    return false;
  }

  const std::string dir = epub.getCachePath() + "/publisher-fonts";
  Storage.mkdir(dir.c_str());
  static const char* kStyleNames[4] = {"regular", "bold", "italic", "bolditalic"};
  const auto& styles = families[bestKey];
  for (int style = 0; style < 4; style++) {
    gPresent[style] = false;
    if (styles[style].href.empty()) continue;
    const std::string ext = crossinkport::cssLower(styles[style].href).ends_with(".otf") ? ".otf" : ".ttf";
    const std::string dest = dir + "/" + kStyleNames[style] + ext;
    bool have = false;
    if (Storage.exists(dest.c_str())) {
      HalFile existing;
      if (Storage.openFileForRead("PUBF", dest, existing)) {
        have = existing.size() == styles[style].size;
        existing.close();
      }
    }
    if (!have && !epub.extractItemToFile(styles[style].href, dest)) {
      LOG_ERR("PUBF", "Extract failed: %s", styles[style].href.c_str());
      if (style == 0) return false;
      continue;
    }
    if (!Storage.openFileForRead("PUBF", dest, gFiles[style])) {
      LOG_ERR("PUBF", "Open failed: %s", dest.c_str());
      if (style == 0) return false;
      continue;
    }
    gPresent[style] = true;
  }
  if (!gPresent[0]) return false;

  auto font = makeUniqueNoThrow<TtfEpdFont>();
  if (!font) {
    LOG_ERR("PUBF", "OOM: TtfEpdFont");
    return false;
  }
  for (int style = 0; style < 4; style++) {
    if (!gPresent[style]) continue;
    font->addStreamSource(static_cast<uint8_t>(style), &SdCardFontRegistry::halFileRead, &gFiles[style],
                          static_cast<unsigned long>(gFiles[style].size()));
  }
  const uint8_t pointSize = SETTINGS.fontPointSize;
  if (!font->load(pointSize, /*twoBit=*/true, /*glyphCacheBytes=*/256 * 1024, /*maxGlyphs=*/1024)) {
    LOG_ERR("PUBF", "Embedded font %s failed to load", displayNames[bestKey].c_str());
    for (auto& f : gFiles) f.close();
    return false;
  }
  font->build(" ");
  gFont = std::move(font);
  gPointSize = pointSize;
  gBookPath = epub.getPath();
  gFamily = displayNames[bestKey];
  gFontId = computeFontId(gBookPath, displayNames[bestKey], pointSize);
  renderer.insertFont(gFontId, gFont->family());
  renderer.registerTtfFont(gFontId, gFont.get());
  LOG_INF("PUBF", "Publisher font '%s' active at %upt (%d styles)", displayNames[bestKey].c_str(), pointSize,
          bestStyles);
  return true;
#endif
}

void reloadIfSizeChanged(GfxRenderer& renderer) {
#if CROSSPOINT_VECTOR_FONTS
  if (!gFont || gPointSize == SETTINGS.fontPointSize) return;
  const int oldId = gFontId;
  renderer.unregisterTtfFont(oldId);
  renderer.removeFont(oldId);
  if (!gFont->load(SETTINGS.fontPointSize, /*twoBit=*/true, /*glyphCacheBytes=*/256 * 1024, /*maxGlyphs=*/1024)) {
    LOG_ERR("PUBF", "Publisher font reload failed; falling back");
    gFont.reset();
    gFontId = 0;
    for (auto& f : gFiles) f.close();
    return;
  }
  gFont->build(" ");
  gPointSize = SETTINGS.fontPointSize;
  gFontId = computeFontId(gBookPath, gFamily, gPointSize);
  renderer.insertFont(gFontId, gFont->family());
  renderer.registerTtfFont(gFontId, gFont.get());
#else
  (void)renderer;
#endif
}

void deactivate(GfxRenderer& renderer) {
#if CROSSPOINT_VECTOR_FONTS
  if (gFontId != 0) {
    renderer.unregisterTtfFont(gFontId);
    renderer.removeFont(gFontId);
  }
  gFont.reset();
  gFontId = 0;
  gPointSize = 0;
  gBookPath.clear();
  gFamily.clear();
  for (auto& f : gFiles) f.close();
  gPresent.fill(false);
#else
  (void)renderer;
#endif
}

}  // namespace publisher_fonts
