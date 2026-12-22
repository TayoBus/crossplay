#include "PrepareBooksWhileCharging.h"

#include <Arduino.h>
#include <Epub.h>
#include <Epub/Section.h>
#include <Epub/blocks/ImageBlock.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <memory>
#include <string>

#include "CrossPointSettings.h"
#include "RecentBooksStore.h"
#include "activities/reader/ReaderUtils.h"
#include "util/CrossInkPortCore.h"
#include "util/PerBookReaderSettings.h"

namespace prepare_books {
namespace {

// Abort state for Section::buildSomeMore's context-free yield callback.
// Single-threaded: prepare runs on the main loop on the way into sleep.
unsigned long gStartedMs = 0;
bool gSawPowerReleased = false;

bool allowedNow() {
  // The press that asked for sleep may still be down when preparation
  // starts; only a fresh press after a release means "wake instead".
  if (!gpio.isPowerButtonPhysicallyPressed()) {
    gSawPowerReleased = true;
  } else if (gSawPowerReleased) {
    return false;
  }
  return crossinkport::prepareBooksAllowed(SETTINGS.prepareBooksWhileCharging != 0, gpio.isUsbConnected(),
                                           powerManager.getBatteryPercentage(), /*unattendedSleep=*/false,
                                           static_cast<uint32_t>(millis() - gStartedMs));
}

bool yieldNow() { return !allowedNow(); }

// The spine index the reader will reopen at, from progress.bin (same
// layout EpubReaderActivity::loadBook reads), or the text reference.
int resumeSpineIndex(const std::shared_ptr<Epub>& epub) {
  HalFile f;
  if (Storage.openFileForRead("PREP", epub->getCachePath() + "/progress.bin", f)) {
    uint8_t data[4];
    if (f.read(data, sizeof(data)) == static_cast<int>(sizeof(data))) {
      return data[0] + (data[1] << 8);
    }
  }
  const int textSpine = epub->getSpineIndexForTextReference();
  return textSpine > 0 ? textSpine : 0;
}

bool prepareSpine(const std::shared_ptr<Epub>& epub, const int spineIndex, GfxRenderer& renderer,
                  const ReaderRenderSpec& spec) {
  if (spineIndex < 0 || spineIndex >= epub->getSpineItemsCount()) return true;
  auto section = makeUniqueNoThrow<Section>(epub, spineIndex, renderer);
  if (!section) {
    LOG_ERR("PREP", "OOM: Section");
    return false;
  }
  if (section->loadSectionFile(spec) && !section->isPartial()) return true;  // already prepared
  if (!section->startBuild(spec)) return false;
  while (!section->isBuildComplete()) {
    if (!allowedNow()) {
      // Destructor suspends the build as a partial section file.
      LOG_DBG("PREP", "Aborted spine %d (budget, unplug, battery or power press)", spineIndex);
      return false;
    }
    if (!section->buildSomeMore(4, &yieldNow)) return false;
  }
  return true;
}

bool prepareBook(const std::string& path, GfxRenderer& renderer, const ReaderRenderSpec& spec) {
  auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) {
    LOG_ERR("PREP", "OOM: Epub");
    return false;
  }
  // A book with per-book reader settings lays out with its own spec;
  // preparing it with the global spec would evict its section cache.
  // Publisher fonts lay out with the embedded family; preparing with
  // the selected font would evict that cache the same way.
  if (SETTINGS.publisherFonts != 0) {
    LOG_DBG("PREP", "Skipping %s (publisher fonts)", path.c_str());
    return true;
  }
  if (SETTINGS.perBookReaderSettings != 0 && per_book::hasOverrideFile(epub->getCachePath())) {
    LOG_DBG("PREP", "Skipping %s (per-book reader settings)", path.c_str());
    return true;
  }
  std::shared_ptr<Epub> shared(std::move(epub));
  if (!shared->load(true, SETTINGS.embeddedStyle == 0)) {
    LOG_ERR("PREP", "Could not load %s", path.c_str());
    return false;
  }
  shared->setupCacheDir();
  ImageBlock::setExtractor(shared.get(), [](void* ctx, const char* src, const char* dest) {
    return static_cast<Epub*>(ctx)->extractItemToFile(src, dest);
  });
  const int spine = resumeSpineIndex(shared);
  const bool current = prepareSpine(shared, spine, renderer, spec);
  const bool next = current && allowedNow() && prepareSpine(shared, spine + 1, renderer, spec);
  ImageBlock::setExtractor(nullptr, nullptr);
  LOG_DBG("PREP", "Prepared %s spine %d (+next: %d)", path.c_str(), spine, next ? 1 : 0);
  return current;
}

}  // namespace

bool run(GfxRenderer& renderer, const bool unattendedSleep, const bool bluetoothStopped) {
  // A radio that did not stop holds the heap a chapter build needs; the
  // reader refuses builds in that state and so does preparation.
  if (!bluetoothStopped) return false;
  gStartedMs = millis();
  gSawPowerReleased = !gpio.isPowerButtonPhysicallyPressed();
  if (!crossinkport::prepareBooksAllowed(SETTINGS.prepareBooksWhileCharging != 0, gpio.isUsbConnected(),
                                         powerManager.getBatteryPercentage(), unattendedSleep, 0)) {
    return false;
  }

  // Build for the orientation the reader will reopen in, with the exact
  // viewport formula the reader uses; restore portrait for the sleep
  // screen repaint afterwards.
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
  const ReaderUtils::ReaderViewport viewport =
      ReaderUtils::readerViewport(renderer, /*automaticPageTurnActive=*/false);
  const ReaderRenderSpec spec = SETTINGS.readerRenderSpec(viewport.width, viewport.height);

  int prepared = 0;
  {
    // Lend the framebuffer's memory to the builds, as the reader does.
    // The sleep screen is already on the panel; the caller repaints it.
    GfxRenderer::FrameBufferLoan loan(renderer);
    for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
      if (prepared >= crossinkport::kPrepareBooksMaxBooks || !allowedNow()) break;
      if (!FsHelpers::hasEpubExtension(book.path)) continue;
      if (!Storage.exists(book.path.c_str())) continue;
      if (prepareBook(book.path, renderer, spec)) prepared++;
    }
  }
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  LOG_INF("PREP", "Prepare while charging: %d book(s) in %lums", prepared, millis() - gStartedMs);
  return true;
}

}  // namespace prepare_books
