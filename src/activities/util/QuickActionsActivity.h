#pragma once

#include <FreeInkUI.h>

#include "activities/UiListActivity.h"

// Five-slot Quick Actions menu (CrossInk port), opened by a shortcut
// chord. Slots are configured in Settings > Controls.
class QuickActionsActivity final : public UiListActivity {
 public:
  QuickActionsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  void onEnter() override;

 private:
  static constexpr int ITEM_COUNT = 5;
  int listCount() const override { return ITEM_COUNT; }
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;

  freeink::ui::ListItem rowItems_[ITEM_COUNT]{};
};
