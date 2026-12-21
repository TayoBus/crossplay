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
// Settings -> Update Muse firmware (Target::Neighbour, shown only when
// the neighbour is Muse): CrossPlay downloads Muse's dev-latest build
// itself, stages it on SD, and -- after a second confirmation, before
// any erase -- writes app1 itself. A Muse update staged by Muse is
// applied the same way. Archived builds can be staged again as
// rollbacks. Keeping a staged file without applying/restarting is the
// download-only fallback. Shown only when the other slot holds a
// neighbour firmware, like Switch Firmware.
class DualBootUpdateActivity : public Activity {
 public:
  enum class Target { Own, Neighbour };

 private:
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

  Target target;
  State state = State::WIFI_SELECTION;
  dualboot_update::Manifest available;
  dualboot_update::Manifest pending;
  std::vector<dualboot_update::RollbackEntry> rollbacks;
  std::vector<std::string> optionLabels;
  dualboot_update::RollbackEntry selectedRollback;
  std::string installedNeighbourPrefix;  // app1 descriptor, read once in onEnter
  bool availableOlder = false;            // computed in promptDownload, read by render
  std::string failedDetail;
  std::string infoText;
  size_t downloaded = 0;
  size_t total = 0;
  unsigned int lastRenderedPercent = 101;
  bool cancelDownload = false;
  bool switching = false;
  OptionPopup popup;

  const char* title() const;
  bool availableLooksOlder() const;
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
  explicit DualBootUpdateActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                  const Target target = Target::Own)
      : Activity("DualBootUpdate", renderer, mappedInput), target(target) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override {
    return state == State::CHECKING || state == State::DOWNLOADING || state == State::APPLYING;
  }
  bool skipLoopDelay() override { return true; }
};
