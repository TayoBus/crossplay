#pragma once

class GfxRenderer;

namespace prepare_books {

// Prepare Books While Charging (CrossInk port). Called from enterDeepSleep
// after the sleep screen is on the panel: while USB power is present, the
// current and next chapter layout caches of the most recent EPUBs are
// built ahead, so the next open (and the next chapter turn) is instant.
//
// The rules that keep this from ever trapping the user:
//   - opt-in setting, default off;
//   - only on a person's sleep (never the unattended re-sleep), only
//     while USB is connected, only at or above the low-battery floor;
//   - a hard total budget (crossinkport::kPrepareBooksBudgetMs) checked
//     between parse steps, so sleep -- and a dual-boot switch out of it --
//     waits at most that long;
//   - unplugging, dropping below the battery floor, or pressing power
//     again aborts between parse steps; a half-built chapter is kept as
//     the usual partial section file, never a torn one.
// Returns true when any preparation ran (the framebuffer was lent to the
// build, so the caller repaints the sleep screen).
bool run(GfxRenderer& renderer, bool unattendedSleep, bool bluetoothStopped);

}  // namespace prepare_books
