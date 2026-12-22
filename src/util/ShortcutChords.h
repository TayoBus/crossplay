#pragma once

#include <cstdint>

namespace shortcut {

// Shortcut chords, Quick Actions and Quick Lock (CrossInk port).
// Power+Up and Up+Down each run a configurable action (default None).
// Quick Actions is a five-slot menu a chord can open; Quick Lock
// freezes normal input until the same chord unlocks it.
//
// Host actions live in main.cpp (sleep, home, refresh, frontlight,
// opening the menu) and are registered once at setup; reader actions
// (bookmark, reader menu) are queued for EpubReaderActivity to consume.
struct HostActions {
  void (*sleep)() = nullptr;
  void (*home)() = nullptr;
  void (*refresh)() = nullptr;
  void (*frontlight)() = nullptr;
  void (*openQuickActions)() = nullptr;
  void (*showLockBadge)() = nullptr;
  void (*requestUpdate)() = nullptr;
};
void registerHostActions(const HostActions& actions);

// Called from the main loop before screenshot/power/activity handling.
// Returns true when the frame is consumed: a chord fired, a chord is
// being held (its buttons must not leak into page turns or power
// sleep), or Quick Lock is active. The caller still owns the
// auto-sleep timeout while locked.
bool handleChords();

bool quickLocked();

// Run one SHORTCUT_ACTION (chord or Quick Actions slot). `chord` is
// 0 = Power+Up, 1 = Up+Down, -1 = from the Quick Actions menu (Quick
// Lock / Quick Actions themselves are inert from inside the menu).
void dispatch(uint8_t action, int chord);

// Reader-side queue: returns a pending SHORTCUT_READER_MENU /
// SHORTCUT_BOOKMARK action, or SHORTCUT_NONE. Consumes it.
uint8_t takePendingReaderAction();

}  // namespace shortcut
