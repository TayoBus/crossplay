#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// Dual-boot OTA, CrossPlay side (phases 0+1): check the fork's own
// dev-latest release manifest, download the new CrossPlay .bin, verify it,
// and stage it on SD under /.dualboot-ota/ for the neighbour firmware
// (Muse in app1) to write into app0 after the user restarts into it.
// CrossPlay never writes a flash slot here; the stock OTA/SD paths keep
// their foreign-slot guard exactly as before.
//
// Data safety, by construction: every file this module creates, replaces,
// or deletes lives inside /.dualboot-ota/ (the staging folder), and the
// only names it will touch there are its own manifest, its temp manifest,
// and the two known staged binaries. Books, settings, reading progress,
// rollback/ archives, and every flash partition (nvs, muse_nvs, spiffs)
// are never opened for writing. Any mismatch -- manifest fields, size,
// SHA-256, image descriptor -- aborts before anything is staged, and a
// failed or cancelled download removes only its own .part file.

namespace dualboot_update {

// Stable direct-download URLs (302 to the CDN). Deliberately NOT the
// upstream CrossPlay release sources in ReleaseSources.h and NOT the
// GitHub API: dev-latest is a prerelease, so releases/latest never
// returns it, and the API would cost a rate limit and a 32 KB parse.
constexpr const char* kManifestUrl =
    "https://github.com/TayoBus/crossplay/releases/download/dev-latest/manifest.json";
constexpr const char* kBinUrl =
    "https://github.com/TayoBus/crossplay/releases/download/dev-latest/crossplay-sticky-dev.bin";

constexpr const char* kStagingDir = "/.dualboot-ota";
constexpr const char* kSdManifestPath = "/.dualboot-ota/manifest.json";
constexpr const char* kStagedBinPath = "/.dualboot-ota/crossplay-sticky-dev.bin";
constexpr const char* kPartPath = "/.dualboot-ota/crossplay-sticky-dev.bin.part";

struct Manifest {
  int schema = 0;
  std::string project;
  std::string repo;
  std::string branch;
  std::string commit;      // full 40-hex
  std::string shortCommit; // first 7 of commit
  std::string builtAt;     // ISO-8601 UTC
  std::string asset;
  uint64_t size = 0;
  std::string sha256;  // 64 lowercase hex
  std::string slot;
  std::string minTable;
  // SD-manifest-only fields (empty/zero for a fresh release manifest).
  std::string state;
  std::string stagedBy;
  std::string stagedAt;
  int attempts = 0;
  std::string previousCommit;
};

enum class Error {
  Ok,
  Http,             // manifest or .bin fetch failed
  InvalidManifest,  // parse or field validation failed; nothing staged
  PendingExists,    // a staged update is already waiting; finish/cancel it
  NoSpace,          // SD free space known to be too small
  StorageError,          // SD write/rename failed inside the staging folder
  SizeMismatch,     // downloaded bytes != manifest size
  HashMismatch,     // SHA-256 != manifest, or descriptor project mismatch
  Cancelled,        // user cancelled; .part removed, nothing staged
};

// Full commit and build date of the running firmware, embedded at build
// time by scripts/git_branch.py ("unknown" if git was unavailable).
const char* runningCommit();
const char* runningBuildDate();
std::string runningShortCommit();

// Parse and strictly validate a release manifest. Every identity field
// must match this fork's dev-latest CrossPlay build exactly; anything
// else is refused rather than interpreted.
bool parseReleaseManifest(const std::string& json, Manifest& out);

// Fetch kManifestUrl (small; buffered with a hard cap) and validate it.
Error fetchReleaseManifest(Manifest& out);

// True when /.dualboot-ota/manifest.json describes an update that is
// staged/writing/written (or exists but cannot be parsed -- unknown state
// is treated as pending, never overwritten). On true, `out` carries what
// could be read of it for display.
bool pendingUpdate(Manifest& out);

// Download the .bin to kPartPath streaming with a running SHA-256, verify
// size + hash + image descriptor, re-verify the bytes as stored on the
// card, rename to kStagedBinPath, then write the SD manifest
// (state=staged) via temp file + rename. Refuses up front when a pending
// update exists. `progress(downloaded, total)` runs on the calling task
// per chunk; set *cancelFlag from it to abort. On any failure nothing is
// staged: the .part is removed and a previously staged update (there is
// none, by the pending check) is untouched.
Error downloadAndStage(const Manifest& manifest, const std::function<void(size_t, size_t)>& progress,
                       const bool* cancelFlag);

// Explicit user cancellation of a staged update: removes only the SD
// manifest and the staged binary it names (whitelisted names inside the
// staging folder). rollback/ is never touched. False when the manifest
// names something unexpected -- then nothing is deleted at all.
bool cancelPendingUpdate(const Manifest& pending);

// Switch otadata to the neighbour slot (Muse) so it can apply the staged
// update, with its own confirmation there. Does not restart; the caller
// restarts on true. False in the simulator and when no neighbour exists.
bool switchToNeighbour();

}  // namespace dualboot_update
