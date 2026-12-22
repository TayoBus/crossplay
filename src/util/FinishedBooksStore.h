#pragma once

#include <string>
#include <vector>

// Manually finished books (CrossInk port): a plain-text list at
// /.crosspoint/finished.txt, one book path per line. Complements the
// existing end-of-book flow (move to /Read); the library hide-finished
// filter reads this too. Loaded lazily, cached until changed.
class FinishedBooksStore {
 public:
  static FinishedBooksStore& getInstance();

  bool isFinished(const std::string& path);
  // Returns false when the state already matched or the write failed.
  bool markFinished(const std::string& path);
  bool unmarkFinished(const std::string& path);
  const std::vector<std::string>& paths();

 private:
  FinishedBooksStore() = default;
  void ensureLoaded();
  bool save();
  std::vector<std::string> paths_;
  bool loaded_ = false;
};
