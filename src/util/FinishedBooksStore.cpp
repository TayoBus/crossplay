#include "FinishedBooksStore.h"

#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>

namespace {
constexpr const char* kTag = "FINISHED";
constexpr const char* kPath = "/.crosspoint/finished.txt";
}  // namespace

FinishedBooksStore& FinishedBooksStore::getInstance() {
  static FinishedBooksStore instance;
  return instance;
}

void FinishedBooksStore::ensureLoaded() {
  if (loaded_) return;
  loaded_ = true;
  HalFile file;
  if (!Storage.openFileForRead(kTag, kPath, file)) return;
  std::string contents;
  char buffer[256];
  while (true) {
    const int read = file.read(reinterpret_cast<uint8_t*>(buffer), sizeof(buffer));
    if (read <= 0) break;
    contents.append(buffer, static_cast<size_t>(read));
    if (contents.size() > 256 * 1024) break;  // sanity cap
  }
  size_t start = 0;
  while (start < contents.size()) {
    const size_t end = contents.find('\n', start);
    std::string line = contents.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) paths_.push_back(std::move(line));
    if (end == std::string::npos) break;
    start = end + 1;
  }
}

bool FinishedBooksStore::save() {
  Storage.ensureDirectoryExists("/.crosspoint");
  HalFile file;
  if (!Storage.openFileForWrite(kTag, kPath, file)) {
    LOG_ERR(kTag, "Could not write %s", kPath);
    return false;
  }
  for (const auto& path : paths_) {
    file.write(reinterpret_cast<const uint8_t*>(path.data()), path.size());
    file.write(reinterpret_cast<const uint8_t*>("\n"), 1);
  }
  return true;
}

bool FinishedBooksStore::isFinished(const std::string& path) {
  ensureLoaded();
  return std::find(paths_.begin(), paths_.end(), path) != paths_.end();
}

bool FinishedBooksStore::markFinished(const std::string& path) {
  if (path.empty() || isFinished(path)) return false;
  paths_.push_back(path);
  if (!save()) {
    paths_.pop_back();
    return false;
  }
  return true;
}

bool FinishedBooksStore::unmarkFinished(const std::string& path) {
  ensureLoaded();
  const auto it = std::find(paths_.begin(), paths_.end(), path);
  if (it == paths_.end()) return false;
  paths_.erase(it);
  if (!save()) {
    paths_.push_back(path);
    return false;
  }
  return true;
}

const std::vector<std::string>& FinishedBooksStore::paths() {
  ensureLoaded();
  return paths_;
}
