#pragma once

#include <string>
#include <vector>

#include "util/CrossInkPortCore.h"

// Line spacing picker options: 70-200% of font size in 5% steps
// (CrossInk port). The stored value is the percent itself
// (CrossPointSettings::lineHeightPercent); pickers work in option indexes.
inline std::vector<std::string> lineHeightPercentOptions() {
  std::vector<std::string> options;
  options.reserve((crossinkport::kLineHeightPercentMax - crossinkport::kLineHeightPercentMin) /
                      crossinkport::kLineHeightPercentStep +
                  1);
  for (int percent = crossinkport::kLineHeightPercentMin; percent <= crossinkport::kLineHeightPercentMax;
       percent += crossinkport::kLineHeightPercentStep) {
    options.push_back(std::to_string(percent) + "%");
  }
  return options;
}

inline int lineHeightPercentIndex(const int percent) {
  const int clamped = crossinkport::clampLineHeightPercent(percent);
  return (clamped - crossinkport::kLineHeightPercentMin) / crossinkport::kLineHeightPercentStep;
}

inline int lineHeightPercentForIndex(const int index) {
  return crossinkport::clampLineHeightPercent(crossinkport::kLineHeightPercentMin +
                                              index * crossinkport::kLineHeightPercentStep);
}
