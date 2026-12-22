#include "ReaderSession.h"

#include <algorithm>

namespace {
constexpr uint32_t MIN_DWELL_SECONDS = 2;
constexpr uint32_t MAX_DWELL_SECONDS = 1800;
// A page dwelt on longer than this was left open, not read; it still counts
// toward session duration (capped above) but never toward reading speed.
constexpr uint32_t MAX_SPEED_DWELL_SECONDS = 600;
// Headings and image pages with a caption say nothing about reading speed.
constexpr uint32_t MIN_SPEED_PAGE_WORDS = 15;
}  // namespace

uint16_t ReaderSession::clampProgress(const int progressBp) {
  return static_cast<uint16_t>(std::clamp(progressBp, 0, 10000));
}

void ReaderSession::noteTurn(const bool forward, const bool succeeded) { pendingForward = forward && succeeded; }

void ReaderSession::onRenderComplete(const uint32_t monotonicMs, const int64_t trustedEpoch, const int progressBp,
                                     const uint32_t pageWords) {
  const uint16_t progress = clampProgress(progressBp);
  if (pendingForward && hasAnchor) {
    const uint32_t elapsedSeconds = (monotonicMs - anchorMs) / 1000;
    if (elapsedSeconds >= MIN_DWELL_SECONDS && elapsedSeconds <= MAX_SPEED_DWELL_SECONDS &&
        anchorWords >= MIN_SPEED_PAGE_WORDS) {
      speedWords_ += anchorWords;
      speedSeconds_ += elapsedSeconds;
      if (speedSamples_ < UINT16_MAX) ++speedSamples_;
    }
    if (anchorEpoch > 0 && elapsedSeconds >= MIN_DWELL_SECONDS) {
      const uint32_t contribution = std::min(elapsedSeconds, MAX_DWELL_SECONDS);
      if (duration == 0) {
        startEpoch = anchorEpoch;
        startProgress = anchorProgress;
        endProgress = anchorProgress;
      }
      duration += contribution;
      endProgress = std::max(endProgress, progress);
    }
  }

  anchorMs = monotonicMs;
  anchorEpoch = trustedEpoch;
  anchorProgress = progress;
  anchorWords = pageWords;
  hasAnchor = true;
  pendingForward = false;
}

void ReaderSession::reset() {
  anchorMs = 0;
  anchorEpoch = 0;
  startEpoch = 0;
  duration = 0;
  anchorProgress = 0;
  startProgress = 0;
  endProgress = 0;
  anchorWords = 0;
  speedWords_ = 0;
  speedSeconds_ = 0;
  speedSamples_ = 0;
  hasAnchor = false;
  pendingForward = false;
}

uint32_t ReaderSession::wordsPerMinute() const {
  if (speedSamples_ < 3 || speedWords_ < 300 || speedSeconds_ == 0) return 0;
  const uint64_t rounded = (static_cast<uint64_t>(speedWords_) * 60 + speedSeconds_ / 2) / speedSeconds_;
  return rounded > 0 ? static_cast<uint32_t>(rounded) : 1;
}
