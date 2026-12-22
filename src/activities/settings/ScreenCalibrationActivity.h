#pragma once

#include "activities/Activity.h"

// Screen calibration (CrossInk port): tap four corner targets; the
// residual error folds into the touch offset/scale settings that
// MappedInputManager applies to every logical touch point. Back cancels
// without saving.
class ScreenCalibrationActivity final : public Activity {
 public:
  ScreenCalibrationActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("ScreenCalibration", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  int step_ = 0;
  int measuredX_[4] = {};
  int measuredY_[4] = {};
  bool done_ = false;
  void targetFor(int step, int& x, int& y) const;
  void finishCalibration();
};
