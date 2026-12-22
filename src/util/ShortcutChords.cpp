#include "ShortcutChords.h"

#include <HalGPIO.h>
#include <Logging.h>

#include "CrossPointSettings.h"
#include "util/CrossInkPortCore.h"

namespace shortcut {
namespace {

HostActions gHost;
crossinkport::ChordLatch gPowerUpLatch;
crossinkport::ChordLatch gUpDownLatch;
bool gLocked = false;
int gLockedByChord = -1;
uint8_t gPendingReaderAction = CrossPointSettings::SHORTCUT_NONE;

}  // namespace

void registerHostActions(const HostActions& actions) { gHost = actions; }

bool quickLocked() { return gLocked; }

uint8_t takePendingReaderAction() {
  const uint8_t action = gPendingReaderAction;
  gPendingReaderAction = CrossPointSettings::SHORTCUT_NONE;
  return action;
}

void dispatch(const uint8_t action, const int chord) {
  switch (action) {
    case CrossPointSettings::SHORTCUT_QUICK_LOCK:
      if (chord < 0) return;  // only a chord can lock (it must also unlock)
      gLocked = true;
      gLockedByChord = chord;
      LOG_INF("LOCK", "Quick Lock on (chord %d)", chord);
      if (gHost.showLockBadge) gHost.showLockBadge();
      return;
    case CrossPointSettings::SHORTCUT_QUICK_ACTIONS:
      if (chord < 0) return;
      if (gHost.openQuickActions) gHost.openQuickActions();
      return;
    case CrossPointSettings::SHORTCUT_READER_MENU:
    case CrossPointSettings::SHORTCUT_BOOKMARK:
      gPendingReaderAction = action;
      return;
    case CrossPointSettings::SHORTCUT_REFRESH:
      if (gHost.refresh) gHost.refresh();
      return;
    case CrossPointSettings::SHORTCUT_FRONTLIGHT:
      if (gHost.frontlight) gHost.frontlight();
      return;
    case CrossPointSettings::SHORTCUT_NIGHT_MODE:
      SETTINGS.screenInverted = SETTINGS.screenInverted == 0 ? 1 : 0;
      SETTINGS.saveToFile();
      if (gHost.requestUpdate) gHost.requestUpdate();
      return;
    case CrossPointSettings::SHORTCUT_HOME:
      if (gHost.home) gHost.home();
      return;
    case CrossPointSettings::SHORTCUT_SLEEP:
      if (gHost.sleep) gHost.sleep();
      return;
    default:
      return;
  }
}

bool handleChords() {
  const bool power = gpio.isPressed(HalGPIO::BTN_POWER);
  const bool up = gpio.isPressed(HalGPIO::BTN_UP);
  const bool down = gpio.isPressed(HalGPIO::BTN_DOWN);
  const bool powerUpFired = gPowerUpLatch.update(power && up, power || up);
  const bool upDownFired = gUpDownLatch.update(up && down, up || down);

  if (gLocked) {
    const int fired = powerUpFired ? 0 : (upDownFired ? 1 : -1);
    if (fired >= 0 && crossinkport::quickLockUnlocks(gLocked, gLockedByChord, fired)) {
      gLocked = false;
      gLockedByChord = -1;
      LOG_INF("LOCK", "Quick Lock off");
      if (gHost.requestUpdate) gHost.requestUpdate();
    }
    return true;  // everything else stays frozen, incl. the other chord
  }

  bool consumed = false;
  if (powerUpFired && SETTINGS.powerUpChordAction != CrossPointSettings::SHORTCUT_NONE) {
    dispatch(SETTINGS.powerUpChordAction, 0);
    consumed = true;
  }
  if (upDownFired && SETTINGS.upDownChordAction != CrossPointSettings::SHORTCUT_NONE) {
    dispatch(SETTINGS.upDownChordAction, 1);
    consumed = true;
  }
  // While an assigned chord is held, its buttons must not leak into
  // power-sleep (Power) or page turns (Up/Down).
  if ((power && up && SETTINGS.powerUpChordAction != CrossPointSettings::SHORTCUT_NONE) ||
      (up && down && SETTINGS.upDownChordAction != CrossPointSettings::SHORTCUT_NONE)) {
    consumed = true;
  }
  return consumed;
}

}  // namespace shortcut
