#include "QuickActionsActivity.h"

#include <I18n.h>

#include <array>

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "util/ShortcutChords.h"

namespace fui = freeink::ui;

namespace {

const char* actionLabel(const uint8_t action) {
  switch (action) {
    case CrossPointSettings::SHORTCUT_QUICK_LOCK:
      return tr(STR_QUICK_LOCK);
    case CrossPointSettings::SHORTCUT_QUICK_ACTIONS:
      return tr(STR_QUICK_ACTIONS);
    case CrossPointSettings::SHORTCUT_READER_MENU:
      return tr(STR_READER_MENU);
    case CrossPointSettings::SHORTCUT_BOOKMARK:
      return tr(STR_BOOKMARK_OPTION);
    case CrossPointSettings::SHORTCUT_REFRESH:
      return tr(STR_FORCE_REFRESH);
    case CrossPointSettings::SHORTCUT_FRONTLIGHT:
      return tr(STR_FRONTLIGHT);
    case CrossPointSettings::SHORTCUT_NIGHT_MODE:
      return tr(STR_NIGHT_MODE);
    case CrossPointSettings::SHORTCUT_HOME:
      return tr(STR_HOME_SHORTCUT);
    case CrossPointSettings::SHORTCUT_SLEEP:
      return tr(STR_SLEEP);
    default:
      return tr(STR_NONE_OPT);
  }
}

std::array<uint8_t, 5> slotActions() {
  return {SETTINGS.quickAction1, SETTINGS.quickAction2, SETTINGS.quickAction3, SETTINGS.quickAction4,
          SETTINGS.quickAction5};
}

bool slotEnabled(const uint8_t action) {
  return action != CrossPointSettings::SHORTCUT_NONE && action != CrossPointSettings::SHORTCUT_QUICK_LOCK &&
         action != CrossPointSettings::SHORTCUT_QUICK_ACTIONS;
}

}  // namespace

QuickActionsActivity::QuickActionsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("QuickActions", renderer, mappedInput) {}

void QuickActionsActivity::onEnter() {
  UiListActivity::onEnter();
  const auto actions = slotActions();
  for (int i = 0; i < ITEM_COUNT; i++) {
    rowItems_[i].label = actionLabel(actions[i]);
    rowItems_[i].enabled = slotEnabled(actions[i]);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
  }
}

const char* QuickActionsActivity::headerTitle() const { return tr(STR_QUICK_ACTIONS); }

void QuickActionsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps props;
  props.items = rowItems_;
  props.count = ITEM_COUNT;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  screen.list(props);
}

void QuickActionsActivity::activateIndex(const int index) {
  if (index < 0 || index >= ITEM_COUNT) return;
  const uint8_t action = slotActions()[index];
  if (!slotEnabled(action)) return;
  app.clearTapFlash();
  // Leave the menu first so the action lands on the screen beneath it
  // (reader actions queue for the reader; sleep/home replace it).
  finish();
  shortcut::dispatch(action, -1);
}
