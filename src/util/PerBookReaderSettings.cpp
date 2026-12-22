#include "PerBookReaderSettings.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <PersistableStore.h>

#include <cstring>

#include "CrossPointSettings.h"
#include "util/CrossInkPortCore.h"

namespace per_book {
namespace {

struct Field {
  const char* key;
  uint8_t CrossPointSettings::*member;
  uint8_t minValue;
  uint8_t maxValue;
};

// The reader fields a book may override. Keys match the global settings
// file, so the per-book file reads the same way.
constexpr Field kFields[] = {
    {"fontSize", &CrossPointSettings::fontPointSize, 6, 72},
    {"lineHeightPercent", &CrossPointSettings::lineHeightPercent, 70, 200},
    {"screenMarginVertical", &CrossPointSettings::screenMarginVertical, CrossPointSettings::SCREEN_MARGIN_MIN,
     CrossPointSettings::SCREEN_MARGIN_MAX},
    {"screenMarginHorizontal", &CrossPointSettings::screenMarginHorizontal, CrossPointSettings::SCREEN_MARGIN_MIN,
     CrossPointSettings::SCREEN_MARGIN_MAX},
    {"paragraphAlignment", &CrossPointSettings::paragraphAlignment, 0, CrossPointSettings::PARAGRAPH_ALIGNMENT_COUNT - 1},
    {"embeddedStyle", &CrossPointSettings::embeddedStyle, 0, 1},
    {"focusReadingEnabled", &CrossPointSettings::focusReadingEnabled, 0, 1},
    {"guideDotsEnabled", &CrossPointSettings::guideDotsEnabled, 0, 1},
    {"ruledLines", &CrossPointSettings::ruledLines, 0, 3},
    {"forceParagraphIndents", &CrossPointSettings::forceParagraphIndents, 0, 1},
    {"hyphenationEnabled", &CrossPointSettings::hyphenationEnabled, 0, 1},
    {"extraParagraphSpacing", &CrossPointSettings::extraParagraphSpacing, 0, 1},
    {"paragraphIndentSpaces", &CrossPointSettings::paragraphIndentSpaces, 0, 5},
    {"wordSpacing", &CrossPointSettings::wordSpacing, CrossPointSettings::WORD_SPACING_MIN,
     CrossPointSettings::WORD_SPACING_MAX},
    {"characterSpacing", &CrossPointSettings::characterSpacing, 0, 4},
    {"orientation", &CrossPointSettings::orientation, 0, CrossPointSettings::ORIENTATION_COUNT - 1},
    {"imageRendering", &CrossPointSettings::imageRendering, 0, CrossPointSettings::IMAGE_RENDERING_COUNT - 1},
    {"textAntiAliasing", &CrossPointSettings::textAntiAliasing, 0, 1},
    {"publisherFonts", &CrossPointSettings::publisherFonts, 0, 1},
    {"hyphenationLanguage", &CrossPointSettings::hyphenationLanguage, 0,
     CrossPointSettings::HYPHENATION_LANGUAGE_COUNT - 1},
};
constexpr size_t kFieldCount = sizeof(kFields) / sizeof(kFields[0]);
static_assert(kFieldCount <= 32, "override mask is 32 bits");

bool gActive = false;
std::string gCachePath;
uint8_t gGlobalValues[kFieldCount] = {};
char gGlobalSdFontFamily[sizeof(SETTINGS.sdFontFamilyName)] = "";

std::string overridePath(const std::string& cachePath) { return cachePath + "/per-book-settings.json"; }

void captureGlobal() {
  for (size_t i = 0; i < kFieldCount; i++) gGlobalValues[i] = SETTINGS.*(kFields[i].member);
  std::strncpy(gGlobalSdFontFamily, SETTINGS.sdFontFamilyName, sizeof(gGlobalSdFontFamily) - 1);
  gGlobalSdFontFamily[sizeof(gGlobalSdFontFamily) - 1] = '\0';
}

void restoreGlobal() {
  for (size_t i = 0; i < kFieldCount; i++) SETTINGS.*(kFields[i].member) = gGlobalValues[i];
  std::strncpy(SETTINGS.sdFontFamilyName, gGlobalSdFontFamily, sizeof(SETTINGS.sdFontFamilyName) - 1);
  SETTINGS.sdFontFamilyName[sizeof(SETTINGS.sdFontFamilyName) - 1] = '\0';
}

uint32_t currentDiffMask() {
  uint8_t current[kFieldCount];
  for (size_t i = 0; i < kFieldCount; i++) current[i] = SETTINGS.*(kFields[i].member);
  return crossinkport::perBookOverrideMask(gGlobalValues, current, kFieldCount);
}

}  // namespace

bool begin(const std::string& cachePath) {
  if (gActive || SETTINGS.perBookReaderSettings == 0) return false;
  captureGlobal();
  gCachePath = cachePath;
  gActive = true;

  JsonDocument doc;
  if (!PersistableStoreBase::readDocFromFile(overridePath(cachePath).c_str(), doc)) return true;
  for (size_t i = 0; i < kFieldCount; i++) {
    if (!doc[kFields[i].key].is<uint8_t>()) continue;
    uint8_t value = doc[kFields[i].key].as<uint8_t>();
    if (value < kFields[i].minValue) value = kFields[i].minValue;
    if (value > kFields[i].maxValue) value = kFields[i].maxValue;
    SETTINGS.*(kFields[i].member) = value;
  }
  const char* sdFont = doc["sdFontFamilyName"] | "";
  if (doc["sdFontFamilyName"].is<const char*>()) {
    std::strncpy(SETTINGS.sdFontFamilyName, sdFont, sizeof(SETTINGS.sdFontFamilyName) - 1);
    SETTINGS.sdFontFamilyName[sizeof(SETTINGS.sdFontFamilyName) - 1] = '\0';
  }
  LOG_DBG("PBK", "Per-book reader settings applied for %s", cachePath.c_str());
  return true;
}

bool active() { return gActive; }

void save() {
  if (!gActive) return;
  const uint32_t mask = currentDiffMask();
  const bool sdFontDiffers = std::strcmp(SETTINGS.sdFontFamilyName, gGlobalSdFontFamily) != 0;
  const std::string path = overridePath(gCachePath);
  if (mask == 0 && !sdFontDiffers) {
    if (Storage.exists(path.c_str())) Storage.remove(path.c_str());
    return;
  }
  JsonDocument doc;
  for (size_t i = 0; i < kFieldCount; i++) {
    if (mask & (1u << i)) doc[kFields[i].key] = SETTINGS.*(kFields[i].member);
  }
  if (sdFontDiffers) doc["sdFontFamilyName"] = SETTINGS.sdFontFamilyName;
  if (!PersistableStoreBase::writeDocToFile(path.c_str(), doc)) {
    LOG_ERR("PBK", "Could not write %s", path.c_str());
  }
}

void saveAndRestore() {
  if (!gActive) return;
  save();
  restoreGlobal();
  gActive = false;
  gCachePath.clear();
}

bool hasOverrideFile(const std::string& cachePath) { return Storage.exists(overridePath(cachePath).c_str()); }

void substituteGlobalIntoJson(JsonDocument& doc) {
  if (!gActive) return;
  for (size_t i = 0; i < kFieldCount; i++) doc[kFields[i].key] = gGlobalValues[i];
  if (gGlobalSdFontFamily[0] != '\0') {
    doc["sdFontFamilyName"] = gGlobalSdFontFamily;
  } else {
    doc.remove("sdFontFamilyName");
  }
}

}  // namespace per_book
