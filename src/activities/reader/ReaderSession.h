#pragma once

#include <cstdint>

// Fixed-scalar active-reading summary. The owner reports turn outcomes before
// render and completed pages after render; no allocation or I/O occurs here.
class ReaderSession {
 public:
  void noteTurn(bool forward, bool succeeded);
  void onRenderComplete(uint32_t monotonicMs, int64_t trustedEpoch, int progressBp, uint32_t pageWords = 0);
  void reset();

  bool isEmitWorthy() const { return startEpoch > 0 && duration >= 10 && endTime() > startEpoch; }
  int64_t startTime() const { return startEpoch; }
  int64_t endTime() const { return startEpoch > 0 ? startEpoch + duration : 0; }
  uint32_t durationSeconds() const { return duration; }
  uint16_t startProgressBp() const { return startProgress; }
  uint16_t endProgressBp() const { return endProgress; }
  // Reading speed (CrossInk port): words of each page dwelt on before a
  // forward turn, over that dwell. 0 until enough eligible pages make the
  // number mean anything (3 pages, 300 words -- CrossInk's thresholds).
  uint32_t wordsPerMinute() const;
  uint32_t speedWords() const { return speedWords_; }
  uint32_t speedSeconds() const { return speedSeconds_; }
  uint16_t speedSamples() const { return speedSamples_; }

 private:
  static uint16_t clampProgress(int progressBp);

  uint32_t anchorMs = 0;
  int64_t anchorEpoch = 0;
  int64_t startEpoch = 0;
  uint32_t duration = 0;
  uint16_t anchorProgress = 0;
  uint16_t startProgress = 0;
  uint16_t endProgress = 0;
  uint32_t anchorWords = 0;
  uint32_t speedWords_ = 0;
  uint32_t speedSeconds_ = 0;
  uint16_t speedSamples_ = 0;
  bool hasAnchor = false;
  bool pendingForward = false;
};
