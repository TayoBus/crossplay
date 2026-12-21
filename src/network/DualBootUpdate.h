#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Dual-boot OTA, CrossPlay side (phases 0-4). A running firmware cannot
// overwrite its own slot, and the stock paths refuse the neighbour's, so
// updates are staged on SD and written by the neighbour:
//
//   CrossPlay stages its own update  -> Muse writes app0 (phase 1)
//   Muse stages its own update       -> CrossPlay writes app1 (phase 2)
//   CrossPlay downloads Muse's update, stages it, confirms again, and
//   writes app1 itself (no switch into Muse needed first)
//
// Phase 3 adds health confirmation (written -> confirmed on first boot of
// the new build), last_applied_commit loop prevention, a rollback archive
// under /.dualboot-ota/rollback/ (last 2 builds per firmware), stale
// manifest cleanup, and downgrade-defaults-cancel. Phase 4 adds Ed25519
// manifest signature verification against a compiled-in public key.
//
// The guard exception is exactly one: applyStagedNeighbourUpdate() may
// write app1 only for a staged manifest that passes every check (identity,
// size, SHA-256, descriptor three-way match, chip, fits, min_table against
// the live table, signature when present, battery) plus the user's
// confirmation on this device. Stock OTA/SD paths keep refusing foreign
// slots exactly as before.
//
// Data safety, by construction: every file this module creates, replaces,
// or deletes lives inside /.dualboot-ota/ (staging + rollback archive), and
// the only names it will touch there are its own manifest/temp/log, the
// two known staged binaries, and rollback entries it recorded itself in
// rollback.json. Books, settings, reading progress, and every flash
// partition except the neighbour app slot (phase 2 write) and otadata
// (explicit switch) are never opened for writing. Any mismatch aborts
// before anything is staged or erased.

namespace dualboot_update {

// Stable direct-download URLs (302 to the CDN). Current firmware fetches
// manifest-signed.json and requires a valid signature; manifest.json in
// the same release is the unsigned compat copy for pre-signing builds,
// whose parser rejects a non-null signature ("manifest invalid"). Deliberately NOT the
// upstream CrossPlay release sources in ReleaseSources.h and NOT the
// GitHub API: dev-latest is a prerelease, so releases/latest never
// returns it, and the API would cost a rate limit and a 32 KB parse.
constexpr const char* kManifestUrl = "https://github.com/TayoBus/crossplay/releases/download/dev-latest/manifest-signed.json";
constexpr const char* kBinUrl =
    "https://github.com/TayoBus/crossplay/releases/download/dev-latest/crossplay-sticky-dev.bin";
// Muse's dev-latest asset is versioned (muse-sticky-dualboot-<short>.bin,
// named in its signed manifest), so the .bin URL is this prefix plus the
// manifest asset -- appended only after the asset matches that exact
// pattern for the manifest commit, never taken from the manifest blindly.
constexpr const char* kNeighbourManifestUrl =
    "https://github.com/rezhajulio/muse-gadget-sdk/releases/download/dev-latest/manifest-signed.json";
constexpr const char* kNeighbourBinBaseUrl =
    "https://github.com/rezhajulio/muse-gadget-sdk/releases/download/dev-latest/";

constexpr const char* kStagingDir = "/.dualboot-ota";
constexpr const char* kSdManifestPath = "/.dualboot-ota/manifest.json";
constexpr const char* kStagedBinPath = "/.dualboot-ota/crossplay-sticky-dev.bin";
constexpr const char* kPartPath = "/.dualboot-ota/crossplay-sticky-dev.bin.part";
constexpr const char* kMuseStagedBinPath = "/.dualboot-ota/muse-sticky-dualboot.bin";
constexpr const char* kMusePartPath = "/.dualboot-ota/muse-sticky-dualboot.bin.part";
constexpr const char* kRollbackDir = "/.dualboot-ota/rollback";
constexpr const char* kRollbackJsonPath = "/.dualboot-ota/rollback/rollback.json";

// Identity of the two firmwares on this device (descriptor project_name,
// release repo, staged asset, home slot). Exact-match or refuse.
constexpr const char* kOwnProject = "Crossplay";
constexpr const char* kOwnRepo = "TayoBus/crossplay";
constexpr const char* kOwnAsset = "crossplay-sticky-dev.bin";
constexpr const char* kNeighbourProject = "muse-gadget";
constexpr const char* kNeighbourRepo = "rezhajulio/muse-gadget-sdk";
constexpr const char* kNeighbourAsset = "muse-sticky-dualboot.bin";

struct Manifest {
  int schema = 0;
  std::string project;
  std::string repo;
  std::string branch;
  std::string commit;       // full 40-hex
  std::string shortCommit;  // first 7 of commit
  std::string builtAt;      // ISO-8601 UTC
  std::string asset;
  uint64_t size = 0;
  std::string sha256;  // 64 lowercase hex
  std::string slot;
  std::string minTable;
  std::string signature;  // base64 Ed25519, empty when absent/null
  // SD-manifest-only fields (empty/zero for a fresh release manifest).
  std::string state;  // downloading|staged|writing|written|confirmed|failed
  std::string stagedBy;
  std::string stagedAt;
  int attempts = 0;
  std::string previousCommit;
  std::string failReason;
};

enum class Error {
  Ok,
  Http,             // manifest or .bin fetch failed
  InvalidManifest,  // parse/field/signature validation failed; nothing staged
  PendingExists,    // a staged update is already waiting; finish/cancel it
  NoSpace,          // SD free space known to be too small
  StorageError,     // SD write/rename failed inside the staging folder
  SizeMismatch,     // downloaded/staged bytes != manifest size
  HashMismatch,     // SHA-256 != manifest, or descriptor project mismatch
  Cancelled,        // user cancelled; .part removed, nothing staged
  LowBattery,       // below 30% and not on USB; write not started
  ForeignSlot,      // target slot is not the expected neighbour (guard)
  FlashFailed,      // erase/write/readback failed; manifest state=failed
  NotApplicable,    // no staged neighbour update / nothing to confirm
};

enum class SignatureStatus {
  Absent,  // no signature: allowed, logged (unsigned releases, rollback)
  Valid,
  Invalid,  // present but does not verify: refuse staging/apply outright
};

// Full commit and build date of the running firmware, embedded at build
// time by scripts/git_branch.py ("unknown" if git was unavailable).
const char* runningCommit();
const char* runningBuildDate();
std::string runningShortCommit();

// Canonical string the Ed25519 signature covers, shared with the Muse
// side and both CI signing scripts:
//   schema|project|repo|branch|commit|short|built_at|asset|size|sha256|slot|min_table
std::string canonicalManifestString(const Manifest& manifest);

// Verify manifest.signature against the compiled-in OTA public key.
SignatureStatus verifyManifestSignature(const Manifest& manifest);

// Parse and strictly validate a release manifest. Every identity field
// must match this fork's dev-latest CrossPlay build exactly, and a present
// signature must verify; anything else is refused rather than interpreted.
bool parseReleaseManifest(const std::string& json, Manifest& out);

// Same for Muse's dev-latest manifest (project muse-gadget, app1, asset
// muse-sticky-dualboot-<short>.bin). A valid Ed25519 signature is required
// here, not just checked when present: CrossPlay is about to stage and
// later write its neighbour's slot, so an unsigned neighbour manifest is
// refused outright.
bool parseNeighbourReleaseManifest(const std::string& json, Manifest& out);

// Fetch kManifestUrl (small; buffered with a hard cap) and validate it.
Error fetchReleaseManifest(Manifest& out);

// Fetch kNeighbourManifestUrl and validate it as above.
Error fetchNeighbourReleaseManifest(Manifest& out);

// Commit prefix (from the app descriptor version, e.g. "1.0.0+g95dcd8a1")
// of the Muse build currently in app1, "" when app1 does not hold
// muse-gadget or the version carries no commit. Display/no-update check
// only; the writer re-derives identity from the slot before erasing.
std::string neighbourInstalledCommitPrefix();

// Read the SD manifest whatever its state. False when absent; on an
// unreadable manifest returns true with state="unknown" (unknown state is
// treated as pending, never silently overwritten).
bool readSdManifest(Manifest& out);

// True when the SD manifest describes an update that is
// staged/writing/written (or unknown). See readSdManifest.
bool pendingUpdate(Manifest& out);

// True when the pending update is a staged Muse update CrossPlay should
// offer to apply (state staged, or writing with attempts < 2 after a
// power loss mid-write), with exact neighbour identity.
bool stagedNeighbourUpdate(Manifest& out);

// True when the SD manifest is stale (staged > 7 days ago by staged_at,
// clock permitting) or left in a terminal state (failed/confirmed) --
// offered for deletion in the UI, never acted on automatically.
bool manifestIsStale(const Manifest& manifest);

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

// Mirror for Muse's update, downloaded by CrossPlay: same streaming
// verify (size, SHA-256 of the stream and of the stored bytes, descriptor
// project muse-gadget + ESP32-S3 chip_id), staged as
// kMuseStagedBinPath with the signed release manifest stored verbatim
// (state=staged, staged_by=Crossplay). Writing app1 still needs the
// separate user confirmation in front of applyStagedNeighbourUpdate(),
// which re-verifies everything before erasing.
Error downloadAndStageNeighbourUpdate(const Manifest& manifest, const std::function<void(size_t, size_t)>& progress,
                                      const bool* cancelFlag);

// Phase 2 writer: apply the staged Muse update to app1 (0x800000).
// Re-verifies everything before erasing: exact neighbour identity,
// signature (present+invalid refuses), staged file size + SHA-256,
// descriptor three-way match (manifest == staged image == current app1),
// chip_id ESP32-S3, fits app1, min_table v3 against the live partition
// table, battery >= 30% or USB powered. Marks the manifest writing
// (attempts+1) before erase so a power loss is retryable, writes via
// FirmwareFlasher's staged entry, readback-hashes the slot against the
// manifest, retries the write once on readback mismatch, then marks
// written. Does not switch otadata; the caller offers the switch after
// success. On failure the manifest is marked failed with a reason and
// CrossPlay stays fully usable.
Error applyStagedNeighbourUpdate(const std::function<void(size_t, size_t)>& progress);

// Phase 3 health confirmation, called once at boot (and harmless to call
// again): when the SD manifest says state=written for Crossplay and the
// running commit matches, record last_applied_commit in settings, archive
// the staged binary into rollback/ (pruning to the last 2 per firmware),
// and remove the manifest. A commit mismatch or bad signature leaves the
// manifest untouched and only logs -- something wrote a different image
// than staged, and the staged file is the recovery path.
void confirmOwnUpdateIfWritten();

// Last confirmed-applied CrossPlay commit from settings ("" when none).
// A release manifest naming this commit is not re-offered.
std::string lastAppliedCommit();

// One archived build in rollback/rollback.json.
struct RollbackEntry {
  std::string project;  // Crossplay | muse-gadget
  std::string commit;
  std::string shortCommit;
  std::string builtAt;
  std::string asset;  // file name inside rollback/, e.g. crossplay-<short>.bin
  uint64_t size = 0;
  std::string sha256;
  std::string archivedAt;
};

// Archived builds as recorded in rollback.json. Empty when none.
std::vector<RollbackEntry> rollbackEntries();

// True when applying `manifest` would probably be a downgrade: its
// built_at predates the newest archived (confirmed) build of the same
// project. The UI defaults the confirmation to Cancel then.
bool looksLikeDowngrade(const Manifest& manifest);

// Stage an archived build through the same flow as a downloaded one:
// verify the archived file's size + SHA-256 + descriptor, copy it to the
// staged name, synthesize the SD manifest (state=staged, no signature --
// it was verified when first applied, and the writer re-verifies hash and
// descriptor before writing). Refuses when an update is already pending.
// A Crossplay rollback then needs a restart into Muse to apply; a Muse
// rollback is applied here via applyStagedNeighbourUpdate(). Either way
// the caller confirms with the user first, defaulting to Cancel.
Error stageRollback(const RollbackEntry& entry);

// Explicit user cancellation/cleanup: removes only the SD manifest and
// the staged binary it names (whitelisted names inside the staging
// folder). rollback/ is never touched. False when the manifest names
// something unexpected -- then nothing is deleted at all.
bool cancelPendingUpdate(const Manifest& pending);

// Switch otadata to the neighbour slot (Muse) so it can apply the staged
// update, or to boot the newly written Muse after phase 2, with its own
// confirmation there. Does not restart; the caller restarts on true.
// False in the simulator and when no neighbour exists.
bool switchToNeighbour();

}  // namespace dualboot_update
