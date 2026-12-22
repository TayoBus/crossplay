#include "SettingsList.h"

#include <array>
#include <utility>

void forEachBaseSetting(SettingVisitor visit, void* context) {
  // Load and save walk this list, so every condition here must be fixed before
  // settings load. Runtime probes belong in isHiddenOnDevice().

  // Enum settings are persisted as numeric values. Assign these labels by enum
  // value so a reordered menu or enum cannot silently swap their behavior.
  static constexpr auto SLEEP_SCREEN_VALUES = [] {
    std::array<StrId, CrossPointSettings::SLEEP_SCREEN_MODE_COUNT> values{};
    values[CrossPointSettings::DARK] = StrId::STR_DARK;
    values[CrossPointSettings::LIGHT] = StrId::STR_LIGHT;
    values[CrossPointSettings::CUSTOM] = StrId::STR_CUSTOM;
    values[CrossPointSettings::COVER] = StrId::STR_COVER;
    values[CrossPointSettings::COVER_CUSTOM] = StrId::STR_COVER_CUSTOM;
    values[CrossPointSettings::BLANK] = StrId::STR_NONE_OPT;
    values[CrossPointSettings::QUICK_RESUME] = StrId::STR_QUICK_RESUME;
    values[CrossPointSettings::TRANSPARENT_CUSTOM] = StrId::STR_TRANSPARENT;
    values[CrossPointSettings::NOTE] = StrId::STR_SLEEP_NOTE;  // CrossPlay
    values[CrossPointSettings::COVER_TRANSPARENT] = StrId::STR_COVER_TRANSPARENT;
    values[CrossPointSettings::MINIMAL_SLEEP] = StrId::STR_THEME_MINIMAL;
    values[CrossPointSettings::MINIMAL_STATS_SLEEP] = StrId::STR_THEME_MINIMAL_STATS;
    values[CrossPointSettings::DASHBOARD_SLEEP] = StrId::STR_THEME_DASHBOARD;
    values[CrossPointSettings::EDITORIAL_SLEEP] = StrId::STR_THEME_EDITORIAL;
    values[CrossPointSettings::STATS_SLEEP] = StrId::STR_THEME_STATS;
    values[CrossPointSettings::POSTER_SLEEP] = StrId::STR_THEME_POSTER;
    return values;
  }();
  static constexpr auto STATUS_BAR_CLOCK_VALUES = [] {
    std::array<StrId, CrossPointSettings::STATUS_BAR_CLOCK_MODE_COUNT> values{};
    values[CrossPointSettings::STATUS_BAR_CLOCK_HIDE] = StrId::STR_HIDE;
    values[CrossPointSettings::STATUS_BAR_CLOCK_RIGHT] = StrId::STR_DIR_RIGHT;
    values[CrossPointSettings::STATUS_BAR_CLOCK_LEFT] = StrId::STR_DIR_LEFT;
    return values;
  }();

  const auto emit = [visit, context](auto&& info) { visit(context, info); };
  // --- Display ---
  emit(SettingInfo::StaticEnum(StrId::STR_SLEEP_SCREEN, &CrossPointSettings::sleepScreen, SLEEP_SCREEN_VALUES,
                               "sleepScreen", StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Enum(StrId::STR_SLEEP_COVER_MODE, &CrossPointSettings::sleepScreenCoverMode,
                         {StrId::STR_FIT, StrId::STR_CROP}, "sleepScreenCoverMode", StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Enum(StrId::STR_SLEEP_COVER_FILTER, &CrossPointSettings::sleepScreenCoverFilter,
                         {StrId::STR_NONE_OPT, StrId::STR_FILTER_CONTRAST, StrId::STR_INVERTED},
                         "sleepScreenCoverFilter", StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Enum(StrId::STR_QUICK_RESUME_TIMEOUT, &CrossPointSettings::quickResumeSleepScreen,
                         {StrId::STR_STATE_OFF, StrId::STR_STATE_ON}, "quickResumeSleepScreen",
                         StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Enum(StrId::STR_HIDE_BATTERY, &CrossPointSettings::hideBatteryPercentage,
                         {StrId::STR_NEVER, StrId::STR_IN_READER, StrId::STR_ALWAYS}, "hideBatteryPercentage",
                         StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Enum(StrId::STR_REFRESH_FREQ, &CrossPointSettings::refreshFrequency,
                         {StrId::STR_PAGES_1, StrId::STR_PAGES_5, StrId::STR_PAGES_10, StrId::STR_PAGES_15,
                          StrId::STR_PAGES_30, StrId::STR_NEVER},
                         "refreshFrequency", StrId::STR_CAT_DISPLAY));
  emit(buildHomeThemeSetting());
  if (!BoardConfig::hasTouch()) {
    auto fadingFix = SettingInfo::Toggle(StrId::STR_SUNLIGHT_FADING_FIX, &CrossPointSettings::fadingFix, "fadingFix",
                                         StrId::STR_CAT_DISPLAY);
    // Keep it persisted, but do not offer it where the renderer ignores it.
    if (!CrossPointSettings::fadingFixSupported()) fadingFix.withWebHidden();
    emit(fadingFix);
  }
#if FREEINK_CAP_FRONTLIGHT
  emit(SettingInfo::Toggle(StrId::STR_RESTORE_LIGHT_ON_WAKE, &CrossPointSettings::frontlightRestoreOnWake,
                           "frontlightRestoreOnWake", StrId::STR_CAT_DISPLAY));
#endif
  // Night mode = inverted output polarity everywhere (ActivityManager
  // applies it to every activity), so it lives in the Display category.
  emit(SettingInfo::Toggle(StrId::STR_CUSTOM_BOOT_SCREEN, &CrossPointSettings::customBootScreen, "customBootScreen",
                           StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Toggle(StrId::STR_UI_FALLBACK_FONT, &CrossPointSettings::uiFallbackFont, "uiFallbackFont",
                           StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Toggle(StrId::STR_NIGHT_MODE, &CrossPointSettings::screenInverted, "screenInverted",
                           StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Toggle(StrId::STR_DARK_MODE_SCHEDULE, &CrossPointSettings::darkModeScheduleEnabled,
                           "darkModeScheduleEnabled", StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Value(StrId::STR_DARK_MODE_START_HOUR, &CrossPointSettings::darkModeScheduleStartHour, {0, 23, 1},
                          "darkModeScheduleStartHour", StrId::STR_CAT_DISPLAY));
  emit(SettingInfo::Value(StrId::STR_DARK_MODE_END_HOUR, &CrossPointSettings::darkModeScheduleEndHour, {0, 23, 1},
                          "darkModeScheduleEndHour", StrId::STR_CAT_DISPLAY));

  // --- Reader ---
  // Built-in font-family entry. Replaced per-call with a registry-aware
  // version when SD fonts are installed.
  emit(SettingInfo::Enum(StrId::STR_FONT_FAMILY, &CrossPointSettings::fontFamily, {StrId::STR_NOTO_SANS}, "fontFamily",
                         StrId::STR_CAT_READER)
           .withTextSettings());
  // Placeholder: the selectable sizes depend on the active font family, so
  // UI callers replace this entry with buildFontSizeSetting(). It only
  // fixes the setting's position in the Reader category.
  emit(SettingInfo::Enum(StrId::STR_FONT_SIZE, nullptr, {}, "fontSize", StrId::STR_CAT_READER).withTextSettings());
  // Percent of font size, 70-200 (CrossInk port). fromJson() migrates the
  // legacy "lineHeight" enum slot and older "lineSpacing" saves into it.
  emit(SettingInfo::Value(StrId::STR_LINE_SPACING, &CrossPointSettings::lineHeightPercent, {70, 200, 5},
                          "lineHeightPercent", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Value(StrId::STR_WORD_SPACING, &CrossPointSettings::wordSpacing,
                          {CrossPointSettings::WORD_SPACING_MIN, CrossPointSettings::WORD_SPACING_MAX,
                           CrossPointSettings::WORD_SPACING_STEP},
                          "wordSpacing", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(StrId::STR_CHARACTER_SPACING, &CrossPointSettings::characterSpacing,
                         {StrId::STR_SPACING_MINUS_2, StrId::STR_SPACING_MINUS_1, StrId::STR_SPACING_ZERO,
                          StrId::STR_SPACING_PLUS_1, StrId::STR_SPACING_PLUS_2},
                         "characterSpacing", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Value(StrId::STR_SCREEN_MARGIN_VERTICAL, &CrossPointSettings::screenMarginVertical,
                          {CrossPointSettings::SCREEN_MARGIN_MIN, CrossPointSettings::SCREEN_MARGIN_MAX,
                           CrossPointSettings::SCREEN_MARGIN_STEP},
                          "screenMarginVertical", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Value(StrId::STR_SCREEN_MARGIN_HORIZONTAL, &CrossPointSettings::screenMarginHorizontal,
                          {CrossPointSettings::SCREEN_MARGIN_MIN, CrossPointSettings::SCREEN_MARGIN_MAX,
                           CrossPointSettings::SCREEN_MARGIN_STEP},
                          "screenMarginHorizontal", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(StrId::STR_PARA_ALIGNMENT, &CrossPointSettings::paragraphAlignment,
                         {StrId::STR_JUSTIFY, StrId::STR_ALIGN_LEFT, StrId::STR_CENTER, StrId::STR_ALIGN_RIGHT,
                          StrId::STR_BOOK_S_STYLE},
                         "paragraphAlignment", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Toggle(StrId::STR_EMBEDDED_STYLE, &CrossPointSettings::embeddedStyle, "embeddedStyle",
                           StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Toggle(StrId::STR_FOCUS_READING, &CrossPointSettings::focusReadingEnabled, "focusReadingEnabled",
                           StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Toggle(StrId::STR_HYPHENATION, &CrossPointSettings::hyphenationEnabled, "hyphenationEnabled",
                           StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(StrId::STR_HYPHENATION_LANGUAGE, &CrossPointSettings::hyphenationLanguage,
                         {StrId::STR_HYPH_LANG_AUTO, StrId::STR_HYPH_LANG_EN, StrId::STR_HYPH_LANG_ID, StrId::STR_HYPH_LANG_DE,
                           StrId::STR_HYPH_LANG_ES, StrId::STR_HYPH_LANG_FI, StrId::STR_HYPH_LANG_FR,
                           StrId::STR_HYPH_LANG_IT, StrId::STR_HYPH_LANG_PL, StrId::STR_HYPH_LANG_PT,
                           StrId::STR_HYPH_LANG_RU, StrId::STR_HYPH_LANG_SV, StrId::STR_HYPH_LANG_UK}, "hyphenationLanguage", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Toggle(StrId::STR_GUIDE_DOTS, &CrossPointSettings::guideDotsEnabled, "guideDotsEnabled",
                           StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(StrId::STR_RULED_LINES, &CrossPointSettings::ruledLines,
                         {StrId::STR_STATE_OFF, StrId::STR_LIGHT, StrId::STR_PROGRESS_BAR_MEDIUM, StrId::STR_DARK},
                         "ruledLines", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Toggle(StrId::STR_FORCE_PARAGRAPH_INDENTS, &CrossPointSettings::forceParagraphIndents,
                           "forceParagraphIndents", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(
      StrId::STR_ORIENTATION, &CrossPointSettings::orientation,
      {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW, StrId::STR_ORIENTATION_INVERTED, StrId::STR_LANDSCAPE_CCW},
      "orientation", StrId::STR_CAT_READER));
  emit(SettingInfo::Toggle(StrId::STR_EXTRA_SPACING, &CrossPointSettings::extraParagraphSpacing,
                           "extraParagraphSpacing", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Value(StrId::STR_PARAGRAPH_INDENTATION, &CrossPointSettings::paragraphIndentSpaces, {0, 5, 1},
                          "paragraphIndentSpaces", StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Toggle(StrId::STR_TEXT_AA, &CrossPointSettings::textAntiAliasing, "textAntiAliasing",
                           StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(StrId::STR_TEXT_DARKNESS, &CrossPointSettings::textDarkness,
                         {StrId::STR_NORMAL, StrId::STR_DARK, StrId::STR_DARKER}, "textDarkness",
                         StrId::STR_CAT_READER)
           .withTextSettings());
  emit(SettingInfo::Enum(StrId::STR_EPUB_RENDER_MODE, &CrossPointSettings::epubRenderMode,
                         {StrId::STR_NORMAL, StrId::STR_RENDER_MODE_COMPAT, StrId::STR_RENDER_MODE_TEXT_ONLY},
                         "epubRenderMode", StrId::STR_CAT_READER));
  emit(SettingInfo::Enum(StrId::STR_PAGE_NUMBERS, &CrossPointSettings::pageNumberMode,
                         {StrId::STR_STATE_OFF, StrId::STR_PAGE_NUMBERS_PUBLISHER, StrId::STR_PAGE_NUMBERS_STABLE},
                         "pageNumberMode", StrId::STR_CAT_READER));
  emit(SettingInfo::Enum(StrId::STR_IMAGES, &CrossPointSettings::imageRendering,
                         {StrId::STR_IMAGES_DISPLAY, StrId::STR_IMAGES_PLACEHOLDER, StrId::STR_IMAGES_SUPPRESS,
                          StrId::STR_IMAGES_DISPLAY_BW},
                         "imageRendering", StrId::STR_CAT_READER));
  emit(SettingInfo::Enum(StrId::STR_READER_MENU_STYLE, &CrossPointSettings::readerMenuStyle,
                         {StrId::STR_MENU_STYLE_LIST, StrId::STR_MENU_STYLE_TOOLBAR}, "readerMenuStyle",
                         StrId::STR_CAT_READER));
  emit(SettingInfo::Toggle(StrId::STR_READING_STATS, &CrossPointSettings::readingStatsEnabled,
                           "readingStatsEnabled", StrId::STR_CAT_READER));
  emit(SettingInfo::Toggle(StrId::STR_SAVE_VOCABULARY_LOOKUPS, &CrossPointSettings::vocabularyHistoryEnabled,
                           "vocabularyHistoryEnabled", StrId::STR_CAT_READER));
  // --- Controls ---
#if FREEINK_CAP_HAPTIC
  emit(SettingInfo::Enum(StrId::STR_VIBRATION, &CrossPointSettings::vibration,
                         {StrId::STR_VIBRATION_TOUCH, StrId::STR_VIBRATION_TOUCH_PAGE, StrId::STR_STATE_OFF},
                         "vibration", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_HAPTIC_INTENSITY, &CrossPointSettings::hapticIntensity,
                         {StrId::STR_HAPTIC_LOW, StrId::STR_HAPTIC_MEDIUM, StrId::STR_HAPTIC_HIGH}, "hapticIntensity",
                         StrId::STR_CAT_CONTROLS));
#endif
  emit(SettingInfo::Enum(
      StrId::STR_SIDE_BTN_LAYOUT, &CrossPointSettings::sideButtonLayout,
      {StrId::STR_PREV_NEXT, StrId::STR_NEXT_PREV, StrId::STR_DISABLED, StrId::STR_NEXT_NEXT, StrId::STR_PREV_PREV},
      "sideButtonLayout", StrId::STR_CAT_CONTROLS));
#if FREEINK_DEVICE_PICCO
  emit(SettingInfo::Enum(StrId::STR_SLIDE_SWITCH, &CrossPointSettings::slideSwitchAction,
                         {StrId::STR_FRONTLIGHT, StrId::STR_NIGHT_MODE, StrId::STR_TOUCH_READER_CONTROLS},
                         "slideSwitchAction", StrId::STR_CAT_CONTROLS));
#endif
  // The reader menu style stays available on button boards (the toolbar
  // chrome is button-navigable); only the touch controls are hidden.
  if (BoardConfig::hasTouch()) {
    emit(SettingInfo::Toggle(StrId::STR_TOUCH_READER_CONTROLS, &CrossPointSettings::touchReaderControls,
                             "touchReaderControls", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Toggle(StrId::STR_DISABLE_TOUCHSCREEN, &CrossPointSettings::disableReaderTouchscreen,
                             "disableReaderTouchscreen", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_WORD_HOLD_ACTION, &CrossPointSettings::wordHoldAction,
                           {StrId::STR_WORD_HOLD_SELECTION, StrId::STR_DICTIONARY, StrId::STR_BOOKMARK_OPTION,
                            StrId::STR_NONE_OPT},
                           "wordHoldAction", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_NEXT_PAGE_GESTURE, &CrossPointSettings::pageTurnGesture,
                           {StrId::STR_TAP_AND_SWIPE, StrId::STR_TAP_ONLY, StrId::STR_SWIPE_ONLY,
                            StrId::STR_INVERTED_TAP, StrId::STR_DISABLED},
                           "pageTurnGesture", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_PREV_PAGE_GESTURE, &CrossPointSettings::previousPageGesture,
                           {StrId::STR_TAP_AND_SWIPE, StrId::STR_TAP_ONLY, StrId::STR_SWIPE_ONLY,
                            StrId::STR_INVERTED_TAP, StrId::STR_DISABLED},
                           "previousPageGesture", StrId::STR_CAT_CONTROLS));
    // Touch gestures (CrossInk port), default off/None.
    emit(SettingInfo::Toggle(StrId::STR_PINCH_FONT_RESIZE, &CrossPointSettings::pinchFontResize,
                             "pinchFontResize", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_UP, &CrossPointSettings::twoFingerSwipeUp,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "twoFingerSwipeUp", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_DOWN, &CrossPointSettings::twoFingerSwipeDown,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "twoFingerSwipeDown", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_LEFT, &CrossPointSettings::twoFingerSwipeLeft,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "twoFingerSwipeLeft", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_RIGHT, &CrossPointSettings::twoFingerSwipeRight,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "twoFingerSwipeRight", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_EDGE_GESTURE_LEFT_UP, &CrossPointSettings::edgeGestureLeftUp,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "edgeGestureLeftUp", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_EDGE_GESTURE_LEFT_DOWN, &CrossPointSettings::edgeGestureLeftDown,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "edgeGestureLeftDown", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_EDGE_GESTURE_RIGHT_UP, &CrossPointSettings::edgeGestureRightUp,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "edgeGestureRightUp", StrId::STR_CAT_CONTROLS));
    emit(SettingInfo::Enum(StrId::STR_EDGE_GESTURE_RIGHT_DOWN, &CrossPointSettings::edgeGestureRightDown,
                           {StrId::STR_NONE_OPT, StrId::STR_NEXT_CHAPTER, StrId::STR_PREV_CHAPTER, StrId::STR_FONT_SIZE_UP,
                           StrId::STR_FONT_SIZE_DOWN, StrId::STR_BOOKMARK_OPTION, StrId::STR_READER_MENU,
                           StrId::STR_HOME_SHORTCUT}, "edgeGestureRightDown", StrId::STR_CAT_CONTROLS));
  }
  // The reader-menu gesture choice only makes sense where the menu stays
  // reachable without the tap and the bottom edge is free (the capacitive
  // Home key); everywhere else the bottom-edge up-swipe is Home and the
  // center tap is the primary path, so the setting stays at its Tap default.
  // Persisted under the legacy "tapForReaderMenu" key: old saves map
  // 0 = Off, 1 = Tap.
  if (BoardConfig::hasHomeKey())
    emit(SettingInfo::Enum(StrId::STR_SHOW_READER_MENU, &CrossPointSettings::showReaderMenu,
                           {StrId::STR_STATE_OFF, StrId::STR_STATE_TAP, StrId::STR_STATE_SWIPE_UP}, "tapForReaderMenu",
                           StrId::STR_CAT_CONTROLS));
  if (!BoardConfig::hasTouch())
    emit(SettingInfo::Toggle(StrId::STR_FRONT_BTN_FOLLOW_ORIENTATION, &CrossPointSettings::frontButtonFollowOrientation,
                             "frontButtonFollowOrientation", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Toggle(StrId::STR_SIDE_BTN_FOLLOW_ORIENTATION, &CrossPointSettings::sideButtonFollowOrientation,
                           "sideButtonFollowOrientation", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_LONG_PRESS_BEHAVIOR, &CrossPointSettings::longPressButtonBehavior,
                         {StrId::STR_LONG_PRESS_BEHAVIOR_OFF, StrId::STR_LONG_PRESS_BEHAVIOR_SKIP,
                          StrId::STR_LONG_PRESS_BEHAVIOR_ORIENTATION},
                         "longPressButtonBehavior", StrId::STR_CAT_CONTROLS));
  // Shortcut chords + Quick Actions slots (CrossInk port), default off.
  emit(SettingInfo::Enum(StrId::STR_POWER_UP_CHORD, &CrossPointSettings::powerUpChordAction,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "powerUpChordAction", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_UP_DOWN_CHORD, &CrossPointSettings::upDownChordAction,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "upDownChordAction", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_QUICK_ACTION_1, &CrossPointSettings::quickAction1,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "quickAction1", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_QUICK_ACTION_2, &CrossPointSettings::quickAction2,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "quickAction2", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_QUICK_ACTION_3, &CrossPointSettings::quickAction3,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "quickAction3", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_QUICK_ACTION_4, &CrossPointSettings::quickAction4,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "quickAction4", StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Enum(StrId::STR_QUICK_ACTION_5, &CrossPointSettings::quickAction5,
                         {StrId::STR_NONE_OPT, StrId::STR_QUICK_LOCK, StrId::STR_QUICK_ACTIONS, StrId::STR_READER_MENU,
                           StrId::STR_BOOKMARK_OPTION, StrId::STR_FORCE_REFRESH, StrId::STR_FRONTLIGHT,
                           StrId::STR_NIGHT_MODE, StrId::STR_HOME_SHORTCUT, StrId::STR_SLEEP}, "quickAction5", StrId::STR_CAT_CONTROLS));
  emit(buildLongPressMenuSetting());
  if (CrossPointSettings::hasPowerDoubleClick()) emit(buildDoublePowerButtonSetting());
  emit(buildShortPowerButtonSetting());
  // Always persisted; isHiddenOnDevice() hides it when the IMU probe fails.
  emit(SettingInfo::Enum(StrId::STR_TILT_PAGE_TURN, &CrossPointSettings::tiltPageTurn,
                         {StrId::STR_STATE_OFF, StrId::STR_NORMAL, StrId::STR_INVERTED}, "tiltPageTurn",
                         StrId::STR_CAT_CONTROLS));
  emit(SettingInfo::Toggle(StrId::STR_PWR_BTN_FOOTNOTE_BACK, &CrossPointSettings::pwrBtnFootnoteBack,
                           "pwrBtnFootnoteBack", StrId::STR_CAT_CONTROLS));
  if (!BoardConfig::hasTouch())
    emit(SettingInfo::Toggle(StrId::STR_BACK_SHORT_TO_FILE_BROWSER, &CrossPointSettings::backShortToFileBrowser,
                             "backShortToFileBrowser", StrId::STR_CAT_CONTROLS));

  // Persisted here; set from the Connectivity -> Plugins popup.
  emit(SettingInfo::Value(StrId::STR_SCREEN_CALIBRATION, &CrossPointSettings::touchCalOffsetX, {0, 8, 1},
                          "touchCalOffsetX")
           .withWebHidden());
  emit(SettingInfo::Value(StrId::STR_SCREEN_CALIBRATION, &CrossPointSettings::touchCalOffsetY, {0, 8, 1},
                          "touchCalOffsetY")
           .withWebHidden());
  emit(SettingInfo::Value(StrId::STR_SCREEN_CALIBRATION, &CrossPointSettings::touchCalScaleX, {0, 4, 1},
                          "touchCalScaleX")
           .withWebHidden());
  emit(SettingInfo::Value(StrId::STR_SCREEN_CALIBRATION, &CrossPointSettings::touchCalScaleY, {0, 4, 1},
                          "touchCalScaleY")
           .withWebHidden());
  emit(SettingInfo::Toggle(StrId::STR_PLUGINS, &CrossPointSettings::pluginsEnabled, "pluginsEnabled").withWebHidden());
  emit(SettingInfo::Toggle(StrId::STR_PLUGIN_HUB, &CrossPointSettings::pluginHubPromptHidden, "pluginHubPromptHidden")
           .withWebHidden());

  // --- System ---
  emit(SettingInfo::Value(
      StrId::STR_TIME_TO_SLEEP, &CrossPointSettings::sleepTimeoutMinutes,
      {CrossPointSettings::MIN_SLEEP_TIMEOUT_MINUTES, CrossPointSettings::MAX_SLEEP_TIMEOUT_MINUTES, 1},
      "sleepTimeoutMinutes", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_PUBLISHER_FONTS, &CrossPointSettings::publisherFonts, "publisherFonts",
                           StrId::STR_CAT_READER));
  emit(SettingInfo::Toggle(StrId::STR_PER_BOOK_READER_SETTINGS, &CrossPointSettings::perBookReaderSettings,
                           "perBookReaderSettings", StrId::STR_CAT_READER));
  emit(SettingInfo::Toggle(StrId::STR_PREPARE_BOOKS_CHARGING, &CrossPointSettings::prepareBooksWhileCharging,
                           "prepareBooksWhileCharging", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_SHOW_HIDDEN_FILES, &CrossPointSettings::showHiddenFiles, "showHiddenFiles",
                           StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_SHOW_FILE_EXTENSIONS, &CrossPointSettings::showFileExtensions,
                           "showFileExtensions", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_LIBRARY_USE_METADATA, &CrossPointSettings::libraryUseMetadata,
                           "libraryUseMetadata", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_LIBRARY_RECENT_OPENED_ONLY, &CrossPointSettings::libraryRecentOpenedOnly,
                           "libraryRecentOpenedOnly", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_REMOVE_READ_FROM_RECENTS, &CrossPointSettings::removeReadBooksFromRecents,
                           "removeReadBooksFromRecents", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_MOVE_FINISHED_TO_READ, &CrossPointSettings::moveFinishedToReadFolder,
                           "moveFinishedToReadFolder", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Enum(StrId::STR_LIBRARY_FORMAT_FILTER, &CrossPointSettings::libraryFormatFilter,
                         {StrId::STR_ALL, StrId::STR_FORMAT_EPUB, StrId::STR_FORMAT_XTC, StrId::STR_FORMAT_TXT,
                          StrId::STR_FORMAT_MARKDOWN},
                         "libraryFormatFilter", StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_LIBRARY_HIDE_FINISHED, &CrossPointSettings::libraryHideFinished,
                           "libraryHideFinished", StrId::STR_CAT_SYSTEM));
  // Genre filter text: persisted + web-exposed, category-less (edited on
  // device via the Settings > Library action row's keyboard).
  emit(SettingInfo::String(StrId::STR_LIBRARY_GENRE_FILTER, &SETTINGS.libraryGenreFilter[0],
                           sizeof(SETTINGS.libraryGenreFilter), "libraryGenreFilter"));
  // The stored key keeps the heartbeat-era name on purpose: a device
  // whose owner turned that off must not come back on under a new key.
  emit(SettingInfo::Toggle(StrId::STR_BATTERY_LOGGING, &CrossPointSettings::batteryLogging, "batteryLogging",
                           StrId::STR_CAT_SYSTEM));
  emit(SettingInfo::Toggle(StrId::STR_DEVICE_REPORT, &CrossPointSettings::deviceReport, "heartbeat",
                           StrId::STR_CAT_SYSTEM));
  // Placed last by SettingsActivity, after the action rows, not by this
  // declaration order: it is the one setting that opens the device to
  // the network, so it should not sit next to a reading preference.
  emit(SettingInfo::Toggle(StrId::STR_DEV_MODE, &CrossPointSettings::devMode, "devMode", StrId::STR_CAT_SYSTEM));

  // Trivia ships international by default; this opts a US player back into
  // the US-centric questions. Persisted + web-exposed, but CATEGORY-LESS
  // so it does not render in the device's Settings screen: it is one
  // app's option, and it now lives on TRIVIA's own SETTINGS screen
  // (triviaui::buildSettings). CrossPoint owns the reader, the keyboard
  // and the system; a CrossPlay app's options belong inside that app.
  //
  // The key stays "triviaShowUsCentric" and the value stays in
  // CrossPointSettings on purpose. Both shipped in v1.12.29 and are
  // already saved on devices, so moving either would silently discard a
  // preference somebody had chosen. Only the surface moved.
  emit(SettingInfo::Toggle(StrId::STR_TRIVIA_US_CENTRIC, &CrossPointSettings::triviaShowUsCentric,
                           "triviaShowUsCentric"));

  // OPDS download folder: persisted + web-exposed, but category-less so it
  // is hidden from the on-device Settings screen (edited via OPDS UI).
  emit(SettingInfo::String(StrId::STR_OPDS_DOWNLOAD_FOLDER, &SETTINGS.opdsDownloadFolder[0],
                           sizeof(SETTINGS.opdsDownloadFolder), "opdsDownloadFolder"));
  // OPDS download filename format: persisted + web-exposed, category-less so it
  // is hidden from the on-device Settings screen (cycled from the OPDS UI).
  emit(SettingInfo::Enum(StrId::STR_OPDS_FILENAME_FORMAT, &CrossPointSettings::opdsFilenameFormat,
                         {StrId::STR_FMT_AUTHOR_TITLE, StrId::STR_FMT_TITLE_AUTHOR, StrId::STR_FMT_TITLE},
                         "opdsFilenameFormat"));

  // Frontlight quick-panel state: persisted and web-exposed, but hidden
  // from the on-device Settings screen because the swipe panel owns it.
  emit(SettingInfo::Value(StrId::STR_BRIGHTNESS, &CrossPointSettings::frontlightBrightness, {0, 100, 5},
                          "frontlightBrightness"));
#if FREEINK_CAP_WARMLIGHT
  emit(SettingInfo::Value(StrId::STR_WARMTH, &CrossPointSettings::frontlightWarmth, {0, 100, 5}, "frontlightWarmth"));
#endif
  emit(SettingInfo::Toggle(StrId::STR_FRONTLIGHT, &CrossPointSettings::frontlightOn, "frontlightOn"));

  // --- KOReader Sync (web-only, uses KOReaderCredentialStore) ---
  emit(SettingInfo::DynamicString(
      StrId::STR_KOREADER_USERNAME, [] { return KOREADER_STORE.getUsername(); },
      [](const std::string& v) {
        KOREADER_STORE.setCredentials(v, KOREADER_STORE.getPassword());
        KOREADER_STORE.saveToFile();
      },
      "koUsername", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicString(
           StrId::STR_KOREADER_PASSWORD, [] { return KOREADER_STORE.getPassword(); },
           [](const std::string& v) {
             KOREADER_STORE.setCredentials(KOREADER_STORE.getUsername(), v);
             KOREADER_STORE.saveToFile();
           },
           "koPassword", StrId::STR_KOREADER_SYNC)
           .withObfuscated());
  emit(SettingInfo::DynamicString(
      StrId::STR_SYNC_SERVER_URL, [] { return KOREADER_STORE.getServerUrl(); },
      [](const std::string& v) {
        KOREADER_STORE.setServerUrl(v);
        KOREADER_STORE.saveToFile();
      },
      "koServerUrl", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicString(
      StrId::STR_KOREADER_CUSTOM_HEADER_1_NAME, [] { return KOREADER_STORE.getCustomHeaders()[0].name; },
      [](const std::string& v) {
        KOREADER_STORE.setCustomHeader(0, v, KOREADER_STORE.getCustomHeaders()[0].value);
        KOREADER_STORE.saveToFile();
      },
      "koHeader1Name", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicString(
           StrId::STR_KOREADER_CUSTOM_HEADER_1_VALUE, [] { return KOREADER_STORE.getCustomHeaders()[0].value; },
           [](const std::string& v) {
             KOREADER_STORE.setCustomHeader(0, KOREADER_STORE.getCustomHeaders()[0].name, v);
             KOREADER_STORE.saveToFile();
           },
           "koHeader1Value", StrId::STR_KOREADER_SYNC)
           .withObfuscated());
  emit(SettingInfo::DynamicString(
      StrId::STR_KOREADER_CUSTOM_HEADER_2_NAME, [] { return KOREADER_STORE.getCustomHeaders()[1].name; },
      [](const std::string& v) {
        KOREADER_STORE.setCustomHeader(1, v, KOREADER_STORE.getCustomHeaders()[1].value);
        KOREADER_STORE.saveToFile();
      },
      "koHeader2Name", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicString(
           StrId::STR_KOREADER_CUSTOM_HEADER_2_VALUE, [] { return KOREADER_STORE.getCustomHeaders()[1].value; },
           [](const std::string& v) {
             KOREADER_STORE.setCustomHeader(1, KOREADER_STORE.getCustomHeaders()[1].name, v);
             KOREADER_STORE.saveToFile();
           },
           "koHeader2Value", StrId::STR_KOREADER_SYNC)
           .withObfuscated());
  emit(SettingInfo::DynamicEnum(
      StrId::STR_SERVER_TYPE, {StrId::STR_CROSSPOINT, StrId::STR_KOSYNC_SERVER, StrId::STR_OTHER},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getServerType()); },
      [](uint8_t v) {
        KOREADER_STORE.setServerType(static_cast<KOReaderServerType>(v));
        KOREADER_STORE.saveToFile();
      },
      "koServerType", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicEnum(
      StrId::STR_DOCUMENT_MATCHING, {StrId::STR_FILENAME, StrId::STR_BINARY},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getMatchMethod()); },
      [](uint8_t v) {
        KOREADER_STORE.setMatchMethod(static_cast<DocumentMatchMethod>(v));
        KOREADER_STORE.saveToFile();
      },
      "koMatchMethod", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicEnum(
      StrId::STR_SEND_METADATA, {StrId::STR_STATE_OFF, StrId::STR_STATE_ON},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getSendMetadata()); },
      [](uint8_t v) {
        KOREADER_STORE.setSendMetadata(v != 0);
        KOREADER_STORE.saveToFile();
      },
      "koSendMetadata", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicEnum(
      StrId::STR_SYNC_BEHAVIOR, {StrId::STR_ASK_EVERY_TIME, StrId::STR_SMART_SYNC},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getSyncBehavior()); },
      [](uint8_t v) {
        KOREADER_STORE.setSyncBehavior(static_cast<KOReaderSyncBehavior>(v));
        KOREADER_STORE.saveToFile();
      },
      "koSyncBehavior", StrId::STR_KOREADER_SYNC));
  emit(SettingInfo::DynamicEnum(
      StrId::STR_SYNC_CLIPPINGS, {StrId::STR_STATE_OFF, StrId::STR_STATE_ON},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getSyncClippings()); },
      [](uint8_t v) {
        if (KOREADER_STORE.getSyncClippings() == (v != 0)) return;
        KOREADER_STORE.setSyncClippings(v != 0);
        KOREADER_STORE.saveToFile();
      },
      "koSyncClippings", StrId::STR_KOREADER_SYNC));
  // --- Status Bar Settings (web-only, uses StatusBarSettingsActivity) ---
  emit(SettingInfo::Toggle(StrId::STR_CHAPTER_PAGE_COUNT, &CrossPointSettings::statusBarChapterPageCount,
                           "statusBarChapterPageCount", StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Toggle(StrId::STR_BOOK_PROGRESS_PERCENTAGE, &CrossPointSettings::statusBarBookProgressPercentage,
                           "statusBarBookProgressPercentage", StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Enum(StrId::STR_PROGRESS_BAR, &CrossPointSettings::statusBarProgressBar,
                         {StrId::STR_BOOK, StrId::STR_CHAPTER, StrId::STR_HIDE}, "statusBarProgressBar",
                         StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Enum(StrId::STR_PROGRESS_BAR_THICKNESS, &CrossPointSettings::statusBarProgressBarThickness,
                         {StrId::STR_PROGRESS_BAR_THIN, StrId::STR_PROGRESS_BAR_MEDIUM, StrId::STR_PROGRESS_BAR_THICK},
                         "statusBarProgressBarThickness", StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Enum(StrId::STR_TITLE, &CrossPointSettings::statusBarTitle,
                         {StrId::STR_BOOK, StrId::STR_CHAPTER, StrId::STR_HIDE}, "statusBarTitle",
                         StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Toggle(StrId::STR_BATTERY, &CrossPointSettings::statusBarBattery, "statusBarBattery",
                           StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Toggle(StrId::STR_READING_SPEED, &CrossPointSettings::statusBarReadingSpeed,
                           "statusBarReadingSpeed", StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Enum(StrId::STR_TIME_LEFT, &CrossPointSettings::statusBarTimeLeft,
                         {StrId::STR_HIDE, StrId::STR_CHAPTER, StrId::STR_BOOK}, "statusBarTimeLeft",
                         StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Toggle(StrId::STR_TAP_TO_HIDE_STATUS_BAR, &CrossPointSettings::tapToHideStatusBar,
                           "tapToHideStatusBar", StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Enum(StrId::STR_XTC_STATUS_BAR, &CrossPointSettings::xtcStatusBarMode,
                         {StrId::STR_HIDE, StrId::STR_BOTTOM, StrId::STR_TOP}, "xtcStatusBarMode",
                         StrId::STR_CUSTOMISE_STATUS_BAR));
  // Clock entries (persistence + web settings; the device UI is
  // ClockSettingsActivity under System settings).
  emit(SettingInfo::StaticEnum(StrId::STR_CLOCK, &CrossPointSettings::statusBarClock, STATUS_BAR_CLOCK_VALUES,
                               "statusBarClock", StrId::STR_CUSTOMISE_STATUS_BAR));
  // LEGACY: retired quarter-hour UTC offset (biased by 48). Persisted so
  // timezones::activeIndex() can migrate it into clockTimezone.
  emit(SettingInfo::Value(StrId::STR_CLOCK, &CrossPointSettings::clockUtcOffsetQ, {0, 104, 1}, "clockUtcOffsetQ",
                          StrId::STR_CUSTOMISE_STATUS_BAR)
           .withWebHidden());
  emit(SettingInfo::Enum(StrId::STR_CLOCK_FORMAT, &CrossPointSettings::clockFormat,
                         {StrId::STR_CLOCK_FORMAT_24H, StrId::STR_CLOCK_FORMAT_12H}, "clockFormat",
                         StrId::STR_CUSTOMISE_STATUS_BAR));
  // Index into the append-only table in src/util/Timezones.cpp; 255 = unset.
  // Web-hidden: a raw index is unusable there; the device has a picker.
  emit(SettingInfo::Value(StrId::STR_TIMEZONE, &CrossPointSettings::clockTimezone, {0, 255, 1}, "clockTimezone",
                          StrId::STR_CUSTOMISE_STATUS_BAR)
           .withWebHidden());
  emit(SettingInfo::Enum(StrId::STR_CLOCK_DST, &CrossPointSettings::clockDst,
                         {StrId::STR_CLOCK_DST_AUTO, StrId::STR_STATE_ON, StrId::STR_STATE_OFF}, "clockDst",
                         StrId::STR_CUSTOMISE_STATUS_BAR));
  emit(SettingInfo::Toggle(StrId::STR_CLOCK_IN_HEADER, &CrossPointSettings::clockShowInHeader, "clockShowHeader",
                           StrId::STR_CUSTOMISE_STATUS_BAR));
  // Persistence flag for NTP debounce. Resetting from the web UI forces a re-sync
  // on next WiFi connect, which is useful when crossing time zones.
  emit(SettingInfo::Toggle(StrId::STR_CLOCK_SYNCED, &CrossPointSettings::clockHasBeenSynced, "clockHasBeenSynced",
                           StrId::STR_CUSTOMISE_STATUS_BAR));
  if (BoardConfig::hasHomeKey()) {
    for (unsigned i = 0; i < 3; ++i) {
      emit(SettingInfo::StaticEnum(home_button::GESTURE_LABELS[i], home_button::FIELDS[i], home_button::ACTION_LABELS,
                                   home_button::KEYS[i], StrId::STR_CAT_CONTROLS));
    }
  }
}

size_t countBaseSettings() {
  size_t count = 0;
  forEachBaseSetting([](void* context, SettingInfo&) { ++*static_cast<size_t*>(context); }, &count);
  return count;
}
