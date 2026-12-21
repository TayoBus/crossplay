#include "DualBootUpdateActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <WiFi.h>
#include <esp_system.h>

#include <cstdio>
#include <cstring>

#include "DevMode.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

std::string formatLine(const char* fmt, const std::string& a, const std::string& b) {
  char buf[160];
  std::snprintf(buf, sizeof(buf), fmt, a.c_str(), b.c_str());
  return buf;
}

std::string sizeLine(const uint64_t bytes) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), tr(STR_DUALBOOT_SIZE), static_cast<double>(bytes) / (1024.0 * 1024.0));
  return buf;
}

}  // namespace

void DualBootUpdateActivity::onEnter() {
  Activity::onEnter();
  LOG_INF("DBOTA", "running commit %s built %s", dualboot_update::runningCommit(), dualboot_update::runningBuildDate());

  // One update at a time: a staged update is finished or cancelled here,
  // never silently replaced by a new check.
  if (dualboot_update::pendingUpdate(pending)) {
    showPending();
    return;
  }

  WiFi.mode(WIFI_STA);
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void DualBootUpdateActivity::onExit() {
  Activity::onExit();
  if (!switching && WiFi.getMode() != WIFI_MODE_NULL && !devmode::holdsRadio()) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

void DualBootUpdateActivity::fail(const std::string& detail) {
  {
    RenderLock lock(*this);
    failedDetail = detail;
    state = State::FAILED;
  }
  requestUpdate();
}

void DualBootUpdateActivity::showPending() {
  {
    RenderLock lock(*this);
    state = State::PENDING;
  }
  requestUpdate();
  // Restarting into the neighbour only makes sense for our own staged
  // update (Muse applies it, confirming there). A staged neighbour
  // update is applied from the neighbour side in a later phase; here it
  // can only be kept or cancelled.
  const bool ownUpdate = pending.project == "Crossplay";
  const char* optionsOwn[] = {tr(STR_BACK), tr(STR_DUALBOOT_RESTART_MUSE), tr(STR_DUALBOOT_CANCEL_PENDING)};
  const char* optionsOther[] = {tr(STR_BACK), tr(STR_DUALBOOT_CANCEL_PENDING)};
  popup.show(tr(STR_DUALBOOT_UPDATE), ownUpdate ? optionsOwn : optionsOther, ownUpdate ? 3 : 2, 0,
             [this, ownUpdate](const int idx) {
               if (ownUpdate && idx == 1) {
                 restartIntoNeighbour();
               } else if (idx == (ownUpdate ? 2 : 1)) {
                 if (dualboot_update::cancelPendingUpdate(pending)) {
                   finish();
                 } else {
                   fail(tr(STR_ERROR_GENERAL_FAILURE));
                 }
               } else {
                 finish();
               }
             });
  requestUpdate();
}

void DualBootUpdateActivity::onWifiSelectionComplete(const bool success) {
  if (!success) {
    LOG_ERR("DBOTA", "WiFi connection failed, exiting");
    finish();
    return;
  }
  {
    RenderLock lock(*this);
    state = State::CHECKING;
  }
  requestUpdateAndWait();

  const auto res = dualboot_update::fetchReleaseManifest(available);
  if (res != dualboot_update::Error::Ok) {
    fail(res == dualboot_update::Error::InvalidManifest ? tr(STR_DUALBOOT_INVALID_MANIFEST)
                                                        : tr(STR_DUALBOOT_CHECK_FAILED));
    return;
  }
  if (available.commit == dualboot_update::runningCommit()) {
    RenderLock lock(*this);
    state = State::NO_UPDATE;
    requestUpdate();
    return;
  }
  promptDownload();
}

void DualBootUpdateActivity::promptDownload() {
  {
    RenderLock lock(*this);
    state = State::CONFIRM_DOWNLOAD;
  }
  // dev-latest has no version ordering: an older built_at than the running
  // build is a probable downgrade, so Cancel becomes the default there.
  const bool older = std::strcmp(available.builtAt.c_str(), dualboot_update::runningBuildDate()) < 0;
  const char* options[] = {tr(STR_CANCEL), tr(STR_DUALBOOT_DOWNLOAD)};
  popup.show(tr(STR_DUALBOOT_UPDATE), options, 2, older ? 0 : 1, [this](const int idx) {
    if (idx == 1) {
      runDownload();
    } else {
      finish();
    }
  });
  requestUpdate();
}

void DualBootUpdateActivity::runDownload() {
  cancelDownload = false;
  downloaded = 0;
  total = static_cast<size_t>(available.size);
  lastRenderedPercent = 101;
  {
    RenderLock lock(*this);
    state = State::DOWNLOADING;
  }
  requestUpdateAndWait();

  const auto res = dualboot_update::downloadAndStage(
      available,
      [this](const size_t got, const size_t /*total*/) {
        downloaded = got;
        // Pump input per chunk so Back cancels mid-download; repaint at
        // most every percent (render() throttles further).
        mappedInput.update();
        if (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasHomeGesture()) {
          cancelDownload = true;
        }
        requestUpdate(true);
      },
      &cancelDownload);

  switch (res) {
    case dualboot_update::Error::Ok:
      promptStaged();
      return;
    case dualboot_update::Error::Cancelled:
      fail(tr(STR_DUALBOOT_CANCELLED));
      return;
    case dualboot_update::Error::PendingExists:
      if (dualboot_update::pendingUpdate(pending)) {
        showPending();
      } else {
        fail(tr(STR_DUALBOOT_PENDING));
      }
      return;
    case dualboot_update::Error::HashMismatch:
    case dualboot_update::Error::SizeMismatch:
      fail(tr(STR_DUALBOOT_HASH_MISMATCH));
      return;
    case dualboot_update::Error::InvalidManifest:
      fail(tr(STR_DUALBOOT_INVALID_MANIFEST));
      return;
    case dualboot_update::Error::NoSpace:
      fail(tr(STR_DUALBOOT_NO_SPACE));
      return;
    case dualboot_update::Error::Http:
    case dualboot_update::Error::StorageError:
      fail(tr(STR_DUALBOOT_DOWNLOAD_FAILED));
      return;
  }
}

void DualBootUpdateActivity::promptStaged() {
  {
    RenderLock lock(*this);
    state = State::STAGED;
  }
  requestUpdate();
  const char* options[] = {tr(STR_DUALBOOT_RESTART_MUSE), tr(STR_DUALBOOT_DOWNLOAD_ONLY),
                           tr(STR_DUALBOOT_CANCEL_PENDING)};
  popup.show(tr(STR_DUALBOOT_UPDATE), options, 3, 0, [this](const int idx) {
    if (idx == 0) {
      restartIntoNeighbour();
    } else if (idx == 1) {
      // Download-only fallback: the verified file stays staged; flashing
      // it manually with esptool remains possible, and reopening this
      // screen offers the restart again.
      char buf[256];
      std::snprintf(buf, sizeof(buf), tr(STR_DUALBOOT_DOWNLOAD_ONLY_NOTE), dualboot_update::kStagedBinPath);
      RenderLock lock(*this);
      infoText = buf;
      state = State::INFO;
      requestUpdate();
    } else {
      dualboot_update::Manifest staged;
      if (dualboot_update::pendingUpdate(staged) && dualboot_update::cancelPendingUpdate(staged)) {
        finish();
      } else {
        fail(tr(STR_ERROR_GENERAL_FAILURE));
      }
    }
  });
  requestUpdate();
}

void DualBootUpdateActivity::restartIntoNeighbour() {
  if (dualboot_update::switchToNeighbour()) {
    switching = true;
    esp_restart();
  }
  fail(tr(STR_DUALBOOT_SWITCH_FAILED));
}

void DualBootUpdateActivity::loop() {
  if (state == State::CONFIRM_DOWNLOAD || state == State::STAGED || state == State::PENDING) {
    if (popup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
    finish();
    return;
  }
  if (state == State::FAILED || state == State::NO_UPDATE || state == State::INFO) {
    int x = 0;
    int y = 0;
    if (mappedInput.wasPressed(MappedInputManager::Button::Back) ||
        mappedInput.wasPressed(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
      finish();
    }
  }
}

void DualBootUpdateActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto height = renderer.getLineHeight(UI_10_FONT_ID);
  const int x = metrics.contentSidePadding;
  const int infoTop = pageHeight / 6;
  const int lineStep = height + metrics.verticalSpacing;

  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_DUALBOOT_UPDATE));

  const auto runningLine =
      formatLine(tr(STR_DUALBOOT_RUNNING), dualboot_update::runningShortCommit(), dualboot_update::runningBuildDate());

  if (state == State::CHECKING) {
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_DUALBOOT_CHECKING));
  } else if (state == State::CONFIRM_DOWNLOAD) {
    renderer.drawText(UI_10_FONT_ID, x, infoTop, runningLine.c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + lineStep,
                      formatLine(tr(STR_DUALBOOT_AVAILABLE), available.shortCommit, available.builtAt).c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + 2 * lineStep, sizeLine(available.size).c_str());
    if (std::strcmp(available.builtAt.c_str(), dualboot_update::runningBuildDate()) < 0) {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + 3 * lineStep, tr(STR_DUALBOOT_OLDER_NOTE));
    }
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::DOWNLOADING) {
    const int percent = total > 0 ? static_cast<int>(downloaded * 100 / total) : 0;
    if (static_cast<unsigned int>(percent) == lastRenderedPercent) return;
    lastRenderedPercent = static_cast<unsigned int>(percent);
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - lineStep, tr(STR_DUALBOOT_DOWNLOADING));
    GUI.drawProgressBar(renderer, Rect{x, pageHeight / 2, pageWidth - x * 2, metrics.progressBarHeight}, percent, 100);
    // Percent label is drawn by BaseTheme::drawProgressBar below the bar;
    // the size line goes one line further down so the two never collide.
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f MB / %.1f MB", static_cast<double>(downloaded) / (1024.0 * 1024.0),
                  static_cast<double>(total) / (1024.0 * 1024.0));
    renderer.drawCenteredText(UI_10_FONT_ID,
                              pageHeight / 2 + metrics.progressBarHeight + metrics.verticalSpacing + lineStep, buf);
  } else if (state == State::PENDING) {
    renderer.drawText(UI_10_FONT_ID, x, infoTop, tr(STR_DUALBOOT_PENDING), true, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, x, infoTop + lineStep,
                      formatLine(tr(STR_DUALBOOT_AVAILABLE), pending.shortCommit.empty() ? "?" : pending.shortCommit,
                                 pending.builtAt.empty() ? "?" : pending.builtAt)
                          .c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + 2 * lineStep, runningLine.c_str());
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::STAGED) {
    renderer.drawCenteredText(UI_10_FONT_ID, infoTop, tr(STR_DUALBOOT_STAGED), true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, infoTop + lineStep,
                              formatLine(tr(STR_DUALBOOT_AVAILABLE), available.shortCommit, available.builtAt).c_str());
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::NO_UPDATE) {
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - lineStep, tr(STR_DUALBOOT_NO_UPDATE), true,
                              EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, runningLine.c_str());
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else if (state == State::FAILED) {
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - lineStep, tr(STR_DUALBOOT_FAILED), true,
                              EpdFontFamily::BOLD);
    const Rect bounds{x, pageHeight / 2, pageWidth - x * 2, pageHeight / 2 - metrics.verticalSpacing};
    UITheme::drawCenteredWrappedText(renderer, bounds, UI_10_FONT_ID, failedDetail.c_str(), 4, true,
                                     EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::TOP);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else if (state == State::INFO) {
    const Rect bounds{x, infoTop, pageWidth - x * 2, pageHeight - infoTop};
    UITheme::drawCenteredWrappedText(renderer, bounds, UI_10_FONT_ID, infoText.c_str(), 6, true, EpdFontFamily::REGULAR,
                                     UITheme::TextVerticalAlignment::TOP);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }

  renderer.displayBuffer();
}
