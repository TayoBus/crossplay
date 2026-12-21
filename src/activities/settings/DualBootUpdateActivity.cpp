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

std::string formatLine3(const char* fmt, const std::string& a, const std::string& b, const std::string& c) {
  char buf[192];
  std::snprintf(buf, sizeof(buf), fmt, a.c_str(), b.c_str(), c.c_str());
  return buf;
}

std::string sizeLine(const uint64_t bytes) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), tr(STR_DUALBOOT_SIZE), static_cast<double>(bytes) / (1024.0 * 1024.0));
  return buf;
}

}  // namespace

const char* DualBootUpdateActivity::title() const {
  return target == Target::Neighbour ? tr(STR_DUALBOOT_UPDATE_MUSE) : tr(STR_DUALBOOT_UPDATE);
}

bool DualBootUpdateActivity::availableLooksOlder() const {
  // dev-latest has no version ordering. Own update: older built_at than
  // the running build. Either target: older than the newest confirmed
  // archive of that firmware. Both mean probable downgrade, so the
  // confirmation defaults to Cancel.
  if (dualboot_update::looksLikeDowngrade(available)) return true;
  return target == Target::Own && std::strcmp(available.builtAt.c_str(), dualboot_update::runningBuildDate()) < 0;
}

void DualBootUpdateActivity::onEnter() {
  Activity::onEnter();
  LOG_INF("DBOTA", "running commit %s built %s", dualboot_update::runningCommit(), dualboot_update::runningBuildDate());
  // Health confirmation normally ran at boot; run it again here so a
  // written own update confirms even if this screen is reached first.
  dualboot_update::confirmOwnUpdateIfWritten();
  // Read once here, never in render(): render runs during the app1
  // write, and reading that partition mid-erase is exactly what the
  // writer must not race.
  installedNeighbourPrefix = dualboot_update::neighbourInstalledCommitPrefix();

  // One update at a time: a staged update is applied, finished, or
  // cancelled here, never silently replaced by a new check. A stale or
  // failed leftover manifest is also shown, offered for deletion.
  if (dualboot_update::readSdManifest(pending) &&
      (dualboot_update::pendingUpdate(pending) || dualboot_update::manifestIsStale(pending))) {
    showPending();
    return;
  }
  showStart();
}

void DualBootUpdateActivity::showStart() {
  // Each entry manages its own firmware's archive; the other firmware's
  // rollbacks live under its entry (Muse rollbacks under Update Muse).
  rollbacks.clear();
  const char* wantedProject =
      target == Target::Neighbour ? dualboot_update::kNeighbourProject : dualboot_update::kOwnProject;
  for (const auto& entry : dualboot_update::rollbackEntries()) {
    if (entry.project == wantedProject) rollbacks.push_back(entry);
  }
  if (rollbacks.empty()) {
    startWifiCheck();
    return;
  }
  {
    RenderLock lock(*this);
    state = State::START;
  }
  optionLabels.clear();
  optionLabels.emplace_back(target == Target::Neighbour ? tr(STR_DUALBOOT_CHECK_MUSE) : tr(STR_DUALBOOT_CHECK));
  for (const auto& entry : rollbacks) {
    optionLabels.push_back(
        formatLine3(tr(STR_DUALBOOT_ROLLBACK_ENTRY), entry.project, entry.shortCommit, entry.builtAt.substr(0, 10)));
  }
  optionLabels.emplace_back(tr(STR_BACK));
  std::vector<const char*> options;
  for (const auto& label : optionLabels) options.push_back(label.c_str());
  popup.show(title(), options.data(), static_cast<int>(options.size()), 0, [this](const int idx) {
    if (idx == 0) {
      startWifiCheck();
    } else if (idx >= 1 && idx <= static_cast<int>(rollbacks.size())) {
      promptRollback(rollbacks[idx - 1]);
    } else {
      finish();
    }
  });
  requestUpdate();
}

void DualBootUpdateActivity::startWifiCheck() {
  WiFi.mode(WIFI_STA);
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void DualBootUpdateActivity::promptRollback(const dualboot_update::RollbackEntry& entry) {
  selectedRollback = entry;
  {
    RenderLock lock(*this);
    state = State::ROLLBACK_CONFIRM;
  }
  // Rollback is a downgrade by definition: Cancel is the default.
  const char* options[] = {tr(STR_CANCEL), tr(STR_DUALBOOT_STAGE_ROLLBACK)};
  popup.show(tr(STR_DUALBOOT_ROLLBACK), options, 2, 0, [this](const int idx) {
    if (idx != 1) {
      finish();
      return;
    }
    const auto res = dualboot_update::stageRollback(selectedRollback);
    if (res != dualboot_update::Error::Ok) {
      fail(tr(STR_DUALBOOT_HASH_MISMATCH));
      return;
    }
    // Staged through the same flow as a download: Muse rollbacks are
    // applied here, CrossPlay rollbacks after a restart into Muse. The
    // pending screen carries the (second) confirmation either way.
    if (dualboot_update::pendingUpdate(pending)) {
      showPending();
    } else {
      fail(tr(STR_ERROR_GENERAL_FAILURE));
    }
  });
  requestUpdate();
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
  const bool ownUpdate = pending.project == dualboot_update::kOwnProject;
  const bool neighbourStaged = dualboot_update::stagedNeighbourUpdate(pending);
  const bool written = pending.state == "written";
  const bool stale = dualboot_update::manifestIsStale(pending);
  // Downgrade/stale defaults to Back; a fresh staged update defaults to
  // its apply/restart action. Confirmation happens on both sides: Muse
  // staged this, the user confirms the write here.
  const bool cautious = stale || dualboot_update::looksLikeDowngrade(pending);

  if (neighbourStaged) {
    const char* options[] = {tr(STR_BACK), tr(STR_DUALBOOT_APPLY_MUSE), tr(STR_DUALBOOT_CANCEL_PENDING)};
    popup.show(title(), options, 3, cautious ? 0 : 1, [this](const int idx) {
      if (idx == 1) {
        runApply();
      } else if (idx == 2) {
        if (dualboot_update::cancelPendingUpdate(pending)) {
          finish();
        } else {
          fail(tr(STR_ERROR_GENERAL_FAILURE));
        }
      } else {
        finish();
      }
    });
  } else if (written && !ownUpdate) {
    // Muse already written+verified; offer the switch (its health
    // confirmation runs on that side at boot).
    const char* options[] = {tr(STR_BACK), tr(STR_DUALBOOT_RESTART_MUSE_BOOT), tr(STR_DUALBOOT_DELETE_STAGED)};
    popup.show(title(), options, 3, 1, [this](const int idx) {
      if (idx == 1) {
        restartIntoNeighbour();
      } else if (idx == 2) {
        if (dualboot_update::cancelPendingUpdate(pending)) {
          finish();
        } else {
          fail(tr(STR_ERROR_GENERAL_FAILURE));
        }
      } else {
        finish();
      }
    });
  } else if (ownUpdate && !written) {
    const char* options[] = {tr(STR_BACK), tr(STR_DUALBOOT_RESTART_MUSE), tr(STR_DUALBOOT_CANCEL_PENDING)};
    popup.show(title(), options, 3, cautious ? 0 : 1, [this](const int idx) {
      if (idx == 1) {
        restartIntoNeighbour();
      } else if (idx == 2) {
        if (dualboot_update::cancelPendingUpdate(pending)) {
          finish();
        } else {
          fail(tr(STR_ERROR_GENERAL_FAILURE));
        }
      } else {
        finish();
      }
    });
  } else {
    // Written own update that did not confirm (commit mismatch), failed,
    // or unknown state: keep or delete, never act on it automatically.
    const char* options[] = {tr(STR_BACK), tr(STR_DUALBOOT_DELETE_STAGED)};
    popup.show(title(), options, 2, 0, [this](const int idx) {
      if (idx == 1) {
        if (dualboot_update::cancelPendingUpdate(pending)) {
          finish();
        } else {
          fail(tr(STR_ERROR_GENERAL_FAILURE));
        }
      } else {
        finish();
      }
    });
  }
  requestUpdate();
}

void DualBootUpdateActivity::runApply() {
  downloaded = 0;
  total = static_cast<size_t>(pending.size);
  lastRenderedPercent = 101;
  {
    RenderLock lock(*this);
    state = State::APPLYING;
  }
  requestUpdateAndWait();

  const auto res = dualboot_update::applyStagedNeighbourUpdate([this](const size_t written, const size_t /*total*/) {
    downloaded = written;
    requestUpdate(true);
  });

  switch (res) {
    case dualboot_update::Error::Ok:
      promptApplied();
      return;
    case dualboot_update::Error::LowBattery:
      fail(tr(STR_DUALBOOT_LOW_BATTERY));
      return;
    case dualboot_update::Error::InvalidManifest:
      fail(tr(STR_DUALBOOT_INVALID_MANIFEST));
      return;
    default: {
      dualboot_update::Manifest after;
      std::string detail = tr(STR_DUALBOOT_APPLY_FAILED);
      if (dualboot_update::readSdManifest(after) && !after.failReason.empty()) {
        detail += " (";
        detail += after.failReason;
        detail += ")";
      }
      fail(detail);
      return;
    }
  }
}

void DualBootUpdateActivity::promptApplied() {
  {
    RenderLock lock(*this);
    state = State::APPLIED;
  }
  requestUpdate();
  const char* options[] = {tr(STR_DUALBOOT_RESTART_MUSE_BOOT), tr(STR_DUALBOOT_STAY)};
  popup.show(title(), options, 2, 0, [this](const int idx) {
    if (idx == 0) {
      restartIntoNeighbour();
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

  const auto res = target == Target::Neighbour ? dualboot_update::fetchNeighbourReleaseManifest(available)
                                               : dualboot_update::fetchReleaseManifest(available);
  if (res != dualboot_update::Error::Ok) {
    fail(res == dualboot_update::Error::InvalidManifest ? tr(STR_DUALBOOT_INVALID_MANIFEST)
                                                        : tr(STR_DUALBOOT_CHECK_FAILED));
    return;
  }
  // Loop prevention: neither the running build nor the last confirmed
  // applied build is offered again (CI republishing the same head). For
  // Muse, the installed build is read from app1's descriptor version.
  const bool neighbourAlreadyInstalled = target == Target::Neighbour && installedNeighbourPrefix.size() >= 7 &&
                                         installedNeighbourPrefix.substr(0, 7) == available.shortCommit;
  if (neighbourAlreadyInstalled ||
      (target == Target::Own && (available.commit == dualboot_update::runningCommit() ||
                                 available.commit == dualboot_update::lastAppliedCommit()))) {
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
  availableOlder = availableLooksOlder();
  const bool older = availableOlder;
  const char* options[] = {tr(STR_CANCEL), tr(STR_DUALBOOT_DOWNLOAD)};
  popup.show(title(), options, 2, older ? 0 : 1, [this](const int idx) {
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

  const auto download = target == Target::Neighbour ? &dualboot_update::downloadAndStageNeighbourUpdate
                                                    : &dualboot_update::downloadAndStage;
  const auto res = download(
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
    case dualboot_update::Error::LowBattery:
    case dualboot_update::Error::ForeignSlot:
    case dualboot_update::Error::FlashFailed:
    case dualboot_update::Error::NotApplicable:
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
  // Second confirmation, before anything is erased: a CrossPlay update
  // restarts into Muse to be applied there; a Muse update is applied
  // here to app1. Keeping the staged file is the download-only fallback
  // either way -- reopening this screen offers the same choice again.
  const bool neighbour = target == Target::Neighbour;
  const char* options[] = {neighbour ? tr(STR_DUALBOOT_APPLY_MUSE) : tr(STR_DUALBOOT_RESTART_MUSE),
                           tr(STR_DUALBOOT_DOWNLOAD_ONLY), tr(STR_DUALBOOT_CANCEL_PENDING)};
  popup.show(title(), options, 3, 0, [this, neighbour](const int idx) {
    if (idx == 0 && neighbour) {
      if (dualboot_update::pendingUpdate(pending)) {
        runApply();
      } else {
        fail(tr(STR_ERROR_GENERAL_FAILURE));
      }
    } else if (idx == 0) {
      restartIntoNeighbour();
    } else if (idx == 1) {
      char buf[256];
      std::snprintf(buf, sizeof(buf),
                    neighbour ? tr(STR_DUALBOOT_DOWNLOAD_ONLY_MUSE_NOTE) : tr(STR_DUALBOOT_DOWNLOAD_ONLY_NOTE),
                    neighbour ? dualboot_update::kMuseStagedBinPath : dualboot_update::kStagedBinPath);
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
  if (state == State::START || state == State::CONFIRM_DOWNLOAD || state == State::STAGED || state == State::PENDING ||
      state == State::APPLIED || state == State::ROLLBACK_CONFIRM) {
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
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, title());

  const auto runningLine =
      formatLine(tr(STR_DUALBOOT_RUNNING), dualboot_update::runningShortCommit(), dualboot_update::runningBuildDate());
  // For the Muse entry the "current" line is the build installed in
  // app1 (descriptor version prefix), not the running CrossPlay build.
  std::string installedLine = runningLine;
  if (target == Target::Neighbour) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), tr(STR_DUALBOOT_INSTALLED_MUSE),
                  installedNeighbourPrefix.empty() ? "?" : installedNeighbourPrefix.c_str());
    installedLine = buf;
  }

  if (state == State::CHECKING) {
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_DUALBOOT_CHECKING));
  } else if (state == State::START) {
    renderer.drawText(UI_10_FONT_ID, x, infoTop, installedLine.c_str());
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::CONFIRM_DOWNLOAD) {
    renderer.drawText(UI_10_FONT_ID, x, infoTop, installedLine.c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + lineStep,
                      formatLine(tr(STR_DUALBOOT_AVAILABLE), available.shortCommit, available.builtAt).c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + 2 * lineStep, sizeLine(available.size).c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + 3 * lineStep,
                      available.signature.empty() ? tr(STR_DUALBOOT_UNSIGNED_NOTE) : tr(STR_DUALBOOT_SIGNED_NOTE));
    if (availableOlder) {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + 4 * lineStep, tr(STR_DUALBOOT_OLDER_NOTE));
    }
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::DOWNLOADING || state == State::APPLYING) {
    const int percent = total > 0 ? static_cast<int>(downloaded * 100 / total) : 0;
    if (static_cast<unsigned int>(percent) == lastRenderedPercent) return;
    lastRenderedPercent = static_cast<unsigned int>(percent);
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - lineStep,
                              state == State::APPLYING ? tr(STR_DUALBOOT_APPLYING) : tr(STR_DUALBOOT_DOWNLOADING));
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
    int line = 1;
    if (!pending.project.empty()) {
      char buf[96];
      std::snprintf(buf, sizeof(buf), tr(STR_DUALBOOT_PROJECT), pending.project.c_str());
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, buf);
    }
    renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep,
                      formatLine(tr(STR_DUALBOOT_AVAILABLE), pending.shortCommit.empty() ? "?" : pending.shortCommit,
                                 pending.builtAt.empty() ? "?" : pending.builtAt)
                          .c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, runningLine.c_str());
    if (pending.state == "written") {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, tr(STR_DUALBOOT_WRITTEN_NOTE));
    }
    if (!pending.signature.empty()) {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, tr(STR_DUALBOOT_SIGNED_NOTE));
    } else if (pending.state == "staged" || pending.state == "writing" || pending.state == "failed") {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, tr(STR_DUALBOOT_UNSIGNED_NOTE));
    }
    if (dualboot_update::manifestIsStale(pending)) {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, tr(STR_DUALBOOT_STALE_NOTE));
    }
    if (dualboot_update::looksLikeDowngrade(pending)) {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, tr(STR_DUALBOOT_OLDER_NOTE));
    }
    if (!pending.failReason.empty()) {
      renderer.drawText(UI_10_FONT_ID, x, infoTop + line++ * lineStep, pending.failReason.c_str());
    }
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::ROLLBACK_CONFIRM) {
    renderer.drawText(UI_10_FONT_ID, x, infoTop, tr(STR_DUALBOOT_ROLLBACK), true, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, x, infoTop + lineStep,
                      formatLine3(tr(STR_DUALBOOT_ROLLBACK_ENTRY), selectedRollback.project,
                                  selectedRollback.shortCommit, selectedRollback.builtAt)
                          .c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + 2 * lineStep, sizeLine(selectedRollback.size).c_str());
    renderer.drawText(UI_10_FONT_ID, x, infoTop + 3 * lineStep, tr(STR_DUALBOOT_OLDER_NOTE));
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::STAGED) {
    renderer.drawCenteredText(UI_10_FONT_ID, infoTop, tr(STR_DUALBOOT_STAGED), true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, infoTop + lineStep,
                              formatLine(tr(STR_DUALBOOT_AVAILABLE), available.shortCommit, available.builtAt).c_str());
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::APPLIED) {
    renderer.drawCenteredText(UI_10_FONT_ID, infoTop, tr(STR_DUALBOOT_APPLIED), true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, infoTop + lineStep,
                              formatLine(tr(STR_DUALBOOT_AVAILABLE), pending.shortCommit, pending.builtAt).c_str());
    if (popup.processRender(renderer, mappedInput)) return;
  } else if (state == State::NO_UPDATE) {
    renderer.drawCenteredText(
        UI_10_FONT_ID, pageHeight / 2 - lineStep,
        target == Target::Neighbour ? tr(STR_DUALBOOT_NO_UPDATE_MUSE) : tr(STR_DUALBOOT_NO_UPDATE), true,
        EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, installedLine.c_str());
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
