#include "ScreenCalibrationActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/CrossInkPortCore.h"

void ScreenCalibrationActivity::targetFor(const int step, int& x, int& y) const {
  const int w = renderer.getScreenWidth();
  const int h = renderer.getScreenHeight();
  const int xs[4] = {w / 10, w * 9 / 10, w * 9 / 10, w / 10};
  const int ys[4] = {h / 10, h / 10, h * 9 / 10, h * 9 / 10};
  x = xs[step & 3];
  y = ys[step & 3];
}

void ScreenCalibrationActivity::onEnter() {
  Activity::onEnter();
  step_ = 0;
  done_ = false;
  requestUpdate();
}

void ScreenCalibrationActivity::finishCalibration() {
  int targetX[4];
  int targetY[4];
  for (int i = 0; i < 4; i++) targetFor(i, targetX[i], targetY[i]);
  const auto solved = crossinkport::solveTouchCalibration(targetX, targetY, measuredX_, measuredY_,
                                                          crossinkport::touchCalOffsetPx(SETTINGS.touchCalOffsetX),
                                                          crossinkport::touchCalOffsetPx(SETTINGS.touchCalOffsetY),
                                                          crossinkport::touchCalScalePercent(SETTINGS.touchCalScaleX),
                                                          crossinkport::touchCalScalePercent(SETTINGS.touchCalScaleY));
  SETTINGS.touchCalOffsetX = solved.offsetXStep;
  SETTINGS.touchCalOffsetY = solved.offsetYStep;
  SETTINGS.touchCalScaleX = solved.scaleXStep;
  SETTINGS.touchCalScaleY = solved.scaleYStep;
  SETTINGS.saveToFile();
  LOG_INF("CAL", "Touch calibration saved: offset %d/%d px, scale %d/%d%%",
          crossinkport::touchCalOffsetPx(solved.offsetXStep), crossinkport::touchCalOffsetPx(solved.offsetYStep),
          crossinkport::touchCalScalePercent(solved.scaleXStep), crossinkport::touchCalScalePercent(solved.scaleYStep));
  done_ = true;
  requestUpdate();
}

void ScreenCalibrationActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (done_) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) finish();
    int x = 0, y = 0;
    if (mappedInput.wasScreenTapped(x, y)) finish();
    return;
  }
  int x = 0, y = 0;
  if (mappedInput.wasScreenTapped(x, y)) {
    measuredX_[step_] = x;
    measuredY_[step_] = y;
    step_++;
    if (step_ >= 4) {
      finishCalibration();
    } else {
      requestUpdate();
    }
  }
}

void ScreenCalibrationActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_SCREEN_CALIBRATION));
  if (done_) {
    renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2, tr(STR_CALIBRATION_SAVED), true, EpdFontFamily::BOLD);
  } else {
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - 40, tr(STR_CALIBRATION_TAP_TARGET));
    char progress[16];
    snprintf(progress, sizeof(progress), "%d / 4", step_ + 1);
    renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 - 10, progress);
    int tx = 0, ty = 0;
    targetFor(step_, tx, ty);
    constexpr int arm = 24;
    renderer.drawLine(tx - arm, ty, tx + arm, ty, true);
    renderer.drawLine(tx, ty - arm, tx, ty + arm, true);
    renderer.drawRect(tx - 8, ty - 8, 16, 16, true);
  }
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
