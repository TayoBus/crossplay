#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "network/DualBootUpdate.h"

// Settings -> Dual-boot update (also entered at boot when a Muse update
// is staged): manual check of this fork's dev-latest manifest, download +
// verify + stage the new CrossPlay build on SD, then (on confirmation)
// restart into Muse, which confirms again there before writing app0.
// Mirror image for Muse: a staged muse-gadget update is confirmed here
// and written to app1 by CrossPlay, then the user is offered the switch.
// Archived builds can be staged again as rollbacks. Keeping a staged
// file without restarting is the download-only fallback. Shown only when
// the other slot holds a neighbour firmware, like Switch Firmware.
class DualBootUpdateActivity : public Activity {
  enum class State {
    START,  // check for updates vs rollback picker
    WIFI_SELECTION,
    CHECKING,
    CONFIRM_DOWNLOAD,
    DOWNLOADING,
    STAGED,
    PENDING,
    APPLYING,
    APPLIED,
    ROLLBACK_CONFIRM,
    NO_UPDATE,
    FAILED,
    INFO,
  };

  State state = State::WIFI_SELECTION;
  dualboot_update::Manifest available;
  dualboot_update::Manifest pending;
  std::vector<dualboot_update::RollbackEntry> rollbacks;
  std::vector<std::string> optionLabels;
  dualboot_update::RollbackEntry selectedRollback;
  std::string failedDetail;
  std::string infoText;
  size_t downloaded = 0;
  size_t total = 0;
  unsigned int lastRenderedPercent = 101;
  bool cancelDownload = false;
  bool switching = false;
  OptionPopup popup;

  void showStart();
  void startWifiCheck();
  void onWifiSelectionComplete(bool success);
  void showPending();
  void promptDownload();
  void runDownload();
  void promptStaged();
  void runApply();
  void promptApplied();
  void promptRollback(const dualboot_update::RollbackEntry& entry);
  void restartIntoNeighbour();
  void fail(const std::string& detail);

 public:
  explicit DualBootUpdateActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("DualBootUpdate", renderer, mappedInput) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override {
    return state == State::CHECKING || state == State::DOWNLOADING || state == State::APPLYING;
  }
  bool skipLoopDelay() override { return true; }
};
