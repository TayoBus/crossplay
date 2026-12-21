#pragma once

#include <string>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "network/DualBootUpdate.h"

// Settings -> Dual-boot update: manual check of this fork's dev-latest
// manifest, download + verify + stage the new CrossPlay build on SD, then
// (on confirmation) restart into Muse, which confirms again there before
// writing app0. Keeping the staged file without restarting is the
// download-only fallback. Shown only when the other slot holds a
// neighbour firmware, like Switch Firmware.
class DualBootUpdateActivity : public Activity {
  enum class State {
    WIFI_SELECTION,
    CHECKING,
    CONFIRM_DOWNLOAD,
    DOWNLOADING,
    STAGED,
    PENDING,
    NO_UPDATE,
    FAILED,
    INFO,
  };

  State state = State::WIFI_SELECTION;
  dualboot_update::Manifest available;
  dualboot_update::Manifest pending;
  std::string failedDetail;
  std::string infoText;
  size_t downloaded = 0;
  size_t total = 0;
  unsigned int lastRenderedPercent = 101;
  bool cancelDownload = false;
  bool switching = false;
  OptionPopup popup;

  void onWifiSelectionComplete(bool success);
  void showPending();
  void promptDownload();
  void runDownload();
  void promptStaged();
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
    return state == State::CHECKING || state == State::DOWNLOADING;
  }
  bool skipLoopDelay() override { return true; }
};
