#include "DualBootUpdate.h"

// clang-format off
// HttpDownloader.h pulls Arduino/SdFat, whose macros collide with lwip's
// ip4_addr.h unless seen first (same pin as OtaUpdater.cpp).
#include "HttpDownloader.h"
#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <mbedtls/sha256.h>
// clang-format on

#include <cstdio>
#include <cstring>
#include <ctime>

#ifndef SIMULATOR
#include <esp_ota_ops.h>

#include "OtaBootSwitch.h"
#endif

#ifndef CROSSPLAY_BUILD_COMMIT
#define CROSSPLAY_BUILD_COMMIT "unknown"
#endif
#ifndef CROSSPLAY_BUILD_DATE
#define CROSSPLAY_BUILD_DATE "unknown"
#endif

namespace dualboot_update {
namespace {

constexpr const char* kTmpManifestPath = "/.dualboot-ota/manifest.json.tmp";
constexpr size_t kMaxManifestBytes = 4096;
// app0 on table v3 is 7.94 MB; a manifest claiming more than the whole
// 16 MB flash is not a CrossPlay build for this device.
constexpr uint64_t kMaxBinSize = 16ull * 1024 * 1024;

bool isLowerHex(const std::string& s, const size_t len) {
  if (s.size() != len) return false;
  for (const char c : s) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

bool isIsoUtc(const std::string& s) {
  // YYYY-MM-DDTHH:MM:SSZ -- shape only; the value is displayed and
  // string-compared for the downgrade default, never parsed into a clock.
  if (s.size() != 20) return false;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (i == 4 || i == 7) {
      if (c != '-') return false;
    } else if (i == 10) {
      if (c != 'T') return false;
    } else if (i == 13 || i == 16) {
      if (c != ':') return false;
    } else if (i == 19) {
      if (c != 'Z') return false;
    } else if (c < '0' || c > '9') {
      return false;
    }
  }
  return true;
}

std::string hexDigest(const uint8_t digest[32]) {
  char buf[65];
  for (int i = 0; i < 32; ++i) std::snprintf(buf + i * 2, 3, "%02x", digest[i]);
  return std::string(buf, 64);
}

// The staged image must name itself Crossplay in its app descriptor
// (magic 0xE9, esp_app_desc_t at 0x20, project_name[32] at +48) -- the
// same probe the foreign-slot guard uses. The writer re-checks this
// against the target slot before writing; checking here means a wrong
// download is refused before it is ever staged.
bool descriptorProjectIsCrossplay(HalFile& file) {
  uint8_t header[0x20 + 80] = {};
  if (!file.seekSet(0) || file.read(header, sizeof(header)) != static_cast<int>(sizeof(header))) return false;
  if (header[0] != 0xE9) return false;
  uint32_t descMagic = 0;
  std::memcpy(&descMagic, header + 0x20, sizeof(descMagic));
  if (descMagic != 0xABCD5432u) return false;
  char name[33] = {};
  std::memcpy(name, header + 0x20 + 48, 32);
  return std::strcmp(name, "Crossplay") == 0;
}

// Re-read a staged file from the card and hash what is actually stored,
// so a card write error cannot hide behind the streaming hash of what
// was sent to it.
bool hashStoredFile(const char* path, uint64_t expectedSize, std::string& hexOut) {
  HalFile file;
  if (!Storage.openFileForRead("DBOTA", path, file) || !file) return false;
  if (file.fileSize64() != expectedSize) return false;
  auto buf = makeUniqueNoThrow<uint8_t[]>(8192);
  if (!buf) return false;
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, /*is224=*/0);
  uint64_t remaining = expectedSize;
  while (remaining > 0) {
    const size_t want = remaining > 8192 ? 8192 : static_cast<size_t>(remaining);
    const int got = file.read(buf.get(), want);
    if (got != static_cast<int>(want)) {
      mbedtls_sha256_free(&sha);
      return false;
    }
    mbedtls_sha256_update(&sha, buf.get(), want);
    remaining -= want;
  }
  uint8_t digest[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  hexOut = hexDigest(digest);
  return true;
}

std::string nowIsoUtc() {
  const std::time_t now = std::time(nullptr);
  // Before any clock sync the RTC can sit at the epoch; an empty stamp is
  // honest, a 1970 one would look like data.
  if (now < 1700000000) return "";
  std::tm tm{};
  gmtime_r(&now, &tm);
  char buf[24];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

bool parseManifestJson(const std::string& json, Manifest& out, const bool requireReleaseIdentity) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  Manifest m;
  m.schema = doc["schema"] | 0;
  m.project = doc["project"] | "";
  m.repo = doc["repo"] | "";
  m.branch = doc["branch"] | "";
  m.commit = doc["commit"] | "";
  m.shortCommit = doc["short"] | "";
  m.builtAt = doc["built_at"] | "";
  m.asset = doc["asset"] | "";
  m.size = doc["size"] | 0ull;
  m.sha256 = doc["sha256"] | "";
  m.slot = doc["slot"] | "";
  m.minTable = doc["min_table"] | "";
  m.state = doc["state"] | "";
  m.stagedBy = doc["staged_by"] | "";
  m.stagedAt = doc["staged_at"] | "";
  m.attempts = doc["attempts"] | 0;
  m.previousCommit = doc["previous_commit"] | "";

  if (m.schema != 1) return false;
  if (!isLowerHex(m.commit, 40) || m.shortCommit != m.commit.substr(0, 7)) return false;
  if (!isLowerHex(m.sha256, 64)) return false;
  if (m.size == 0 || m.size > kMaxBinSize) return false;
  if (!isIsoUtc(m.builtAt)) return false;
  if (requireReleaseIdentity) {
    // Exact identity for this fork's dev-latest CrossPlay build. A
    // manifest for anything else -- upstream, another board, another
    // slot or table -- is refused, not adapted.
    if (m.project != "Crossplay" || m.repo != "TayoBus/crossplay" || m.branch != "dev") return false;
    if (m.asset != "crossplay-sticky-dev.bin" || m.slot != "app0" || m.minTable != "v3") return false;
    if (!doc["signature"].isNull()) return false;  // signing arrives in phase 4
  }
  out = m;
  return true;
}

bool writeSdManifest(const Manifest& release) {
  JsonDocument doc;
  doc["schema"] = release.schema;
  doc["project"] = release.project;
  doc["repo"] = release.repo;
  doc["branch"] = release.branch;
  doc["commit"] = release.commit;
  doc["short"] = release.shortCommit;
  doc["built_at"] = release.builtAt;
  doc["asset"] = release.asset;
  doc["size"] = release.size;
  doc["sha256"] = release.sha256;
  doc["slot"] = release.slot;
  doc["min_table"] = release.minTable;
  doc["signature"] = nullptr;
  doc["state"] = "staged";
  doc["staged_by"] = "Crossplay";
  doc["staged_at"] = nowIsoUtc();
  doc["attempts"] = 0;
  doc["previous_commit"] = runningCommit();

  std::string json;
  serializeJson(doc, json);
  // Temp file + rename inside the staging folder: the neighbour only ever
  // sees a complete manifest or none.
  if (!Storage.writeFile(kTmpManifestPath, String(json.c_str()))) return false;
  if (!Storage.replaceFile(kTmpManifestPath, kSdManifestPath)) {
    Storage.remove(kTmpManifestPath);
    return false;
  }
  return true;
}

}  // namespace

const char* runningCommit() { return CROSSPLAY_BUILD_COMMIT; }
const char* runningBuildDate() { return CROSSPLAY_BUILD_DATE; }

std::string runningShortCommit() {
  const std::string commit = runningCommit();
  return commit.size() > 7 ? commit.substr(0, 7) : commit;
}

bool parseReleaseManifest(const std::string& json, Manifest& out) {
  return parseManifestJson(json, out, /*requireReleaseIdentity=*/true);
}

Error fetchReleaseManifest(Manifest& out) {
  std::string json;
  json.reserve(1024);
  bool tooBig = false;
  const bool ok = HttpDownloader::fetchUrl(kManifestUrl, [&json, &tooBig](const uint8_t* data, size_t len) {
    if (json.size() + len > kMaxManifestBytes) {
      tooBig = true;
      return false;
    }
    json.append(reinterpret_cast<const char*>(data), len);
    return true;
  });
  if (!ok || tooBig) {
    LOG_ERR("DBOTA", "manifest fetch failed (status %d, tooBig %d)", HttpDownloader::lastStatus(), tooBig ? 1 : 0);
    return tooBig ? Error::InvalidManifest : Error::Http;
  }
  if (!parseReleaseManifest(json, out)) {
    LOG_ERR("DBOTA", "manifest validation failed");
    return Error::InvalidManifest;
  }
  LOG_INF("DBOTA", "manifest: commit %s built %s size %llu", out.shortCommit.c_str(), out.builtAt.c_str(),
          static_cast<unsigned long long>(out.size));
  return Error::Ok;
}

bool pendingUpdate(Manifest& out) {
  out = Manifest{};
  if (!Storage.exists(kSdManifestPath)) return false;
  std::string json;
  if (!Storage.readFileToString("DBOTA", kSdManifestPath, kMaxManifestBytes, json) ||
      !parseManifestJson(json, out, /*requireReleaseIdentity=*/false)) {
    // A manifest we cannot read is unknown state. Treat it as pending so
    // it is never silently overwritten; the user can cancel it explicitly.
    out.state = "unknown";
    return true;
  }
  return out.state == "staged" || out.state == "downloading" || out.state == "writing" || out.state == "written";
}

Error downloadAndStage(const Manifest& manifest, const std::function<void(size_t, size_t)>& progress,
                       const bool* cancelFlag) {
  Manifest pending;
  if (pendingUpdate(pending)) {
    LOG_ERR("DBOTA", "refusing to stage: pending update state=%s commit=%s", pending.state.c_str(),
            pending.shortCommit.c_str());
    return Error::PendingExists;
  }
  if (!Storage.ensureDirectoryExists(kStagingDir)) {
    LOG_ERR("DBOTA", "cannot create staging dir");
    return Error::StorageError;
  }
  uint64_t freeBytes = 0;
  if (Storage.freeBytes(freeBytes) && freeBytes < manifest.size + 64 * 1024) {
    LOG_ERR("DBOTA", "not enough SD space: %llu free, need %llu", static_cast<unsigned long long>(freeBytes),
            static_cast<unsigned long long>(manifest.size));
    return Error::NoSpace;
  }

  // Only our own .part is ever removed before a download; a staged .bin
  // from a failed earlier attempt stays until a verified replacement is
  // renamed over it, and nothing outside the staging folder is touched.
  Storage.remove(kPartPath);
  HalFile file;
  if (!Storage.openFileForWrite("DBOTA", kPartPath, file) || !file) {
    LOG_ERR("DBOTA", "cannot open .part for write");
    return Error::StorageError;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, /*is224=*/0);
  uint64_t received = 0;
  bool writeFailed = false;
  bool oversize = false;
  const bool fetched = HttpDownloader::fetchUrl(
      kBinUrl, [&](const uint8_t* data, size_t len) {
        if (cancelFlag && *cancelFlag) return false;
        if (received + len > manifest.size) {
          oversize = true;
          return false;
        }
        if (file.write(data, len) != len) {
          writeFailed = true;
          return false;
        }
        mbedtls_sha256_update(&sha, data, len);
        received += len;
        if (progress) progress(static_cast<size_t>(received), static_cast<size_t>(manifest.size));
        return !(cancelFlag && *cancelFlag);
      });
  file.flush();
  file.close();

  const auto abortWith = [&](Error error) {
    mbedtls_sha256_free(&sha);
    Storage.remove(kPartPath);
    return error;
  };
  if (cancelFlag && *cancelFlag) {
    LOG_INF("DBOTA", "download cancelled at %llu bytes", static_cast<unsigned long long>(received));
    return abortWith(Error::Cancelled);
  }
  if (writeFailed) {
    LOG_ERR("DBOTA", "SD write failed during download");
    return abortWith(Error::StorageError);
  }
  if (oversize || received != manifest.size) {
    LOG_ERR("DBOTA", "size mismatch: got %llu, manifest %llu", static_cast<unsigned long long>(received),
            static_cast<unsigned long long>(manifest.size));
    return abortWith(Error::SizeMismatch);
  }
  if (!fetched) {
    LOG_ERR("DBOTA", "bin fetch failed (status %d)", HttpDownloader::lastStatus());
    return abortWith(Error::Http);
  }
  uint8_t digest[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  if (hexDigest(digest) != manifest.sha256) {
    LOG_ERR("DBOTA", "sha256 mismatch on download");
    return abortWith(Error::HashMismatch);
  }

  // Verify what the card actually stored, descriptor included, before
  // the file earns the staged name.
  std::string storedHex;
  if (!hashStoredFile(kPartPath, manifest.size, storedHex) || storedHex != manifest.sha256) {
    LOG_ERR("DBOTA", "sha256 mismatch re-reading .part from SD");
    Storage.remove(kPartPath);
    return Error::HashMismatch;
  }
  {
    HalFile check;
    if (!Storage.openFileForRead("DBOTA", kPartPath, check) || !check || !descriptorProjectIsCrossplay(check)) {
      LOG_ERR("DBOTA", "staged image descriptor is not Crossplay");
      check.close();
      Storage.remove(kPartPath);
      return Error::HashMismatch;
    }
  }

  if (!Storage.replaceFile(kPartPath, kStagedBinPath)) {
    LOG_ERR("DBOTA", "rename .part -> staged bin failed");
    Storage.remove(kPartPath);
    return Error::StorageError;
  }
  if (!writeSdManifest(manifest)) {
    // The verified .bin is staged but has no manifest, so the neighbour
    // will ignore it. It stays as the download-only fallback; say so.
    LOG_ERR("DBOTA", "SD manifest write failed; bin staged without manifest at %s", kStagedBinPath);
    return Error::StorageError;
  }
  LOG_INF("DBOTA", "staged %s (%llu bytes) for neighbour to apply", manifest.shortCommit.c_str(),
          static_cast<unsigned long long>(manifest.size));
  return Error::Ok;
}

bool cancelPendingUpdate(const Manifest& pending) {
  // Whitelist: only the two known staged binaries, only inside the
  // staging folder. Anything else and nothing is deleted.
  std::string binPath;
  if (pending.asset == "crossplay-sticky-dev.bin") {
    binPath = kStagedBinPath;
  } else if (pending.asset == "muse-sticky-dualboot.bin") {
    binPath = std::string(kStagingDir) + "/muse-sticky-dualboot.bin";
  } else if (pending.state != "unknown") {
    LOG_ERR("DBOTA", "refusing to cancel: unexpected asset '%s'", pending.asset.c_str());
    return false;
  }
  // An unreadable manifest names nothing we can trust, so only the
  // manifest itself goes; a staged .bin without a manifest is inert and
  // the next staging renames over it after verification.
  if (!binPath.empty()) Storage.remove(binPath.c_str());
  Storage.remove(kPartPath);
  Storage.remove(kTmpManifestPath);
  const bool ok = Storage.remove(kSdManifestPath);
  LOG_INF("DBOTA", "pending update cancelled (manifest removed: %d)", ok ? 1 : 0);
  return ok;
}

bool switchToNeighbour() {
#ifdef SIMULATOR
  return false;
#else
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (!running) return false;
  const auto otherSubtype = running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ? ESP_PARTITION_SUBTYPE_APP_OTA_1
                                                                                : ESP_PARTITION_SUBTYPE_APP_OTA_0;
  const esp_partition_t* other = esp_partition_find_first(ESP_PARTITION_TYPE_APP, otherSubtype, nullptr);
  if (!other) return false;
  // Only switch when the neighbour slot really holds a different firmware;
  // switching into an empty or same-project slot helps nobody.
  char foreignName[33] = {};
  if (!ota_boot::slotHoldsForeignFirmware(other, foreignName, sizeof(foreignName))) {
    LOG_ERR("DBOTA", "neighbour slot %s holds no foreign firmware; not switching", other->label);
    return false;
  }
  LOG_INF("DBOTA", "switching to neighbour '%s' in %s to apply staged update", foreignName, other->label);
  // UNDEFINED, not NEW: the neighbour is already installed and may never
  // mark itself valid for rollback purposes (same as Switch Firmware).
  return ota_boot::switchTo(other, ota_boot::kOtaImgUndefined);
#endif
}

}  // namespace dualboot_update
