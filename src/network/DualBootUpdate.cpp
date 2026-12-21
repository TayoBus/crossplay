#include "DualBootUpdate.h"

// clang-format off
// HttpDownloader.h pulls Arduino/SdFat, whose macros collide with lwip's
// ip4_addr.h unless seen first (same pin as OtaUpdater.cpp).
#include "HttpDownloader.h"
#include <ArduinoJson.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <mbedtls/sha256.h>
// clang-format on

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "CrossPointSettings.h"
#include "Ed25519Verify.h"

#ifndef SIMULATOR
#include <esp_ota_ops.h>

#include "FirmwareFlasher.h"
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
constexpr const char* kTmpRollbackJsonPath = "/.dualboot-ota/rollback/rollback.json.tmp";
constexpr const char* kLastUpdateLogPath = "/.dualboot-ota/last-update.log";
constexpr size_t kMaxManifestBytes = 4096;
constexpr size_t kMaxRollbackJsonBytes = 8192;
// app0/app1 on table v3 are 7.94 MB each; a manifest claiming more than
// the whole 16 MB flash is not a build for this device.
constexpr uint64_t kMaxBinSize = 16ull * 1024 * 1024;
// Table v3 layout the writer re-derives from the live partition table.
constexpr uint32_t kApp0Address = 0x10000;
constexpr uint32_t kApp1Address = 0x800000;
constexpr uint16_t kChipIdEsp32S3 = 9;  // esp_image_header_t chip_id
constexpr int kMinBatteryPercent = 30;
constexpr int64_t kStaleSeconds = 7 * 24 * 3600;

// Ed25519 public key for OTA manifest signing (phase 4). The private seed
// lives only in the two repos' GitHub Actions secrets (OTA_SIGNING_KEY);
// CI signs the canonical manifest string, devices verify here. Rotation:
// ship a build with the new key before CI switches to it -- a manifest
// signed by an unknown key is present+invalid and refused, while an
// unsigned manifest is still allowed (and logged) until both repos sign.
constexpr uint8_t kOtaSigningPublicKey[32] = {0x9b, 0x70, 0xc7, 0xca, 0x3a, 0x3b, 0x31, 0x92, 0x7e, 0x77, 0x26,
                                              0xc6, 0x7e, 0x7a, 0x10, 0xc6, 0x3e, 0x67, 0xf4, 0x1a, 0xf8, 0x7b,
                                              0x3e, 0xd5, 0x16, 0xe7, 0xc5, 0x67, 0x06, 0xdf, 0x47, 0x10};

bool isLowerHex(const std::string& s, const size_t len) {
  if (s.size() != len) return false;
  for (const char c : s) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

bool isIsoUtc(const std::string& s) {
  // YYYY-MM-DDTHH:MM:SSZ -- shape only; the value is displayed and
  // string-compared for the downgrade default, never parsed into a clock
  // except for the stale check, which re-validates the shape first.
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

// Days-from-civil (Howard Hinnant's algorithm) so the stale check needs
// no timezone database: both stamps are UTC ISO strings.
int64_t isoUtcToEpoch(const std::string& s) {
  if (!isIsoUtc(s)) return -1;
  const int y = std::stoi(s.substr(0, 4));
  const unsigned m = static_cast<unsigned>(std::stoi(s.substr(5, 2)));
  const unsigned d = static_cast<unsigned>(std::stoi(s.substr(8, 2)));
  const int hh = std::stoi(s.substr(11, 2));
  const int mm = std::stoi(s.substr(14, 2));
  const int ss = std::stoi(s.substr(17, 2));
  const int yy = m <= 2 ? y - 1 : y;
  const int era = (yy >= 0 ? yy : yy - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(yy - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
  return days * 86400 + hh * 3600 + mm * 60 + ss;
}

std::string hexDigest(const uint8_t digest[32]) {
  char buf[65];
  for (int i = 0; i < 32; ++i) std::snprintf(buf + i * 2, 3, "%02x", digest[i]);
  return std::string(buf, 64);
}

bool base64Decode64(const std::string& in, uint8_t out[64]) {
  // Strict: exactly 88 chars with '==' padding (64 bytes is 1 mod 3, so
  // the last group holds one byte), standard alphabet.
  if (in.size() != 88 || in[86] != '=' || in[87] != '=') return false;
  const auto val = [](const char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  for (size_t i = 0, o = 0; i < 88; i += 4) {
    int v[4];
    for (int j = 0; j < 4; ++j) {
      if (i + j >= 86) {
        v[j] = 0;  // the two '=' pads
      } else {
        v[j] = val(in[i + j]);
        if (v[j] < 0) return false;
      }
    }
    if (o < 64) out[o++] = static_cast<uint8_t>((v[0] << 2) | (v[1] >> 4));
    if (o < 64) out[o++] = static_cast<uint8_t>((v[1] << 4) | (v[2] >> 2));
    if (o < 64) out[o++] = static_cast<uint8_t>((v[2] << 6) | v[3]);
  }
  return true;
}

// Descriptor probe shared by staging, writer, and rollback checks: magic
// 0xE9, esp_app_desc_t at 0x20, project_name[32] at +48, chip_id at +12 --
// the same offsets the foreign-slot guard reads from flash.
bool descriptorProject(HalFile& file, std::string& projectOut, uint16_t& chipOut) {
  uint8_t header[0x20 + 80] = {};
  if (!file.seekSet(0) || file.read(header, sizeof(header)) != static_cast<int>(sizeof(header))) return false;
  if (header[0] != 0xE9) return false;
  uint32_t descMagic = 0;
  std::memcpy(&descMagic, header + 0x20, sizeof(descMagic));
  if (descMagic != 0xABCD5432u) return false;
  std::memcpy(&chipOut, header + 12, sizeof(chipOut));
  char name[33] = {};
  std::memcpy(name, header + 0x20 + 48, 32);
  if (name[0] == '\0' || name[0] == static_cast<char>(0xFF)) return false;
  projectOut = name;
  return true;
}

bool descriptorProjectIs(HalFile& file, const char* project) {
  std::string found;
  uint16_t chip = 0;
  return descriptorProject(file, found, chip) && found == project;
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

bool identityIsOwn(const Manifest& m) {
  return m.project == kOwnProject && m.repo == kOwnRepo && m.branch == "dev" && m.asset == kOwnAsset &&
         m.slot == "app0" && m.minTable == "v3";
}

// Muse's release asset is versioned by commit; the staged name on SD is
// fixed. Both spellings name the same build, and the SD manifest keeps
// whichever the (signed) release manifest used -- signed fields are never
// rewritten, or the signature would stop verifying at apply time.
std::string neighbourReleaseAsset(const Manifest& m) { return "muse-sticky-dualboot-" + m.shortCommit + ".bin"; }

bool neighbourAssetMatches(const Manifest& m) {
  return m.asset == kNeighbourAsset || (isLowerHex(m.shortCommit, 7) && m.asset == neighbourReleaseAsset(m));
}

bool identityIsNeighbour(const Manifest& m) {
  return m.project == kNeighbourProject && m.repo == kNeighbourRepo && m.branch == "dev" && neighbourAssetMatches(m) &&
         m.slot == "app1" && m.minTable == "v3";
}

enum class ManifestIdentity { None, Own, Neighbour };

bool parseManifestJson(const std::string& json, Manifest& out, const ManifestIdentity identity) {
  JsonDocument doc;
  const DeserializationError jsonErr = deserializeJson(doc, json);
  if (jsonErr) {
    LOG_ERR("DBOTA", "manifest JSON parse failed: %s (%u bytes, first %.40s)", jsonErr.c_str(),
            static_cast<unsigned>(json.size()), json.c_str());
    return false;
  }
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
  if (!doc["signature"].isNull()) {
    if (!doc["signature"].is<const char*>()) return false;
    m.signature = doc["signature"] | "";
  }
  m.state = doc["state"] | "";
  m.stagedBy = doc["staged_by"] | "";
  m.stagedAt = doc["staged_at"] | "";
  m.attempts = doc["attempts"] | 0;
  m.previousCommit = doc["previous_commit"] | "";
  m.failReason = doc["fail_reason"] | "";

  if (m.schema != 1 || !isLowerHex(m.commit, 40) || m.shortCommit != m.commit.substr(0, 7) ||
      !isLowerHex(m.sha256, 64) || m.size == 0 || m.size > kMaxBinSize || !isIsoUtc(m.builtAt)) {
    LOG_ERR("DBOTA", "manifest fields invalid: schema=%d commit=%s short=%s size=%llu built=%s sha=%.12s", m.schema,
            m.commit.c_str(), m.shortCommit.c_str(), static_cast<unsigned long long>(m.size), m.builtAt.c_str(),
            m.sha256.c_str());
    return false;
  }
  if (identity == ManifestIdentity::Own) {
    // Exact identity for this fork's dev-latest CrossPlay build. A
    // manifest for anything else -- upstream, another board, another
    // slot or table -- is refused, not adapted. The signed manifest URL
    // is fetched, so the signature must be present and valid; the
    // unsigned compat manifest.json exists only for pre-signing builds.
    if (!identityIsOwn(m)) {
      LOG_ERR("DBOTA", "manifest identity not own: %s %s %s %s %s", m.project.c_str(), m.repo.c_str(),
              m.asset.c_str(), m.slot.c_str(), m.minTable.c_str());
      return false;
    }
    if (verifyManifestSignature(m) != SignatureStatus::Valid) {
      LOG_ERR("DBOTA", "release manifest signature missing or invalid; refusing");
      return false;
    }
  } else if (identity == ManifestIdentity::Neighbour) {
    // Exact identity for Muse's dev-latest build, versioned asset name
    // included, and the Ed25519 signature must be present and valid:
    // CrossPlay stages and later writes the neighbour slot from this
    // manifest, so unsigned is refused, not logged-and-allowed.
    if (!identityIsNeighbour(m) || m.asset != neighbourReleaseAsset(m)) {
      LOG_ERR("DBOTA", "manifest identity not neighbour: %s %s %s %s %s", m.project.c_str(), m.repo.c_str(),
              m.asset.c_str(), m.slot.c_str(), m.minTable.c_str());
      return false;
    }
    if (verifyManifestSignature(m) != SignatureStatus::Valid) {
      LOG_ERR("DBOTA", "neighbour manifest signature missing or invalid; refusing");
      return false;
    }
  }
  out = m;
  return true;
}

// Write the SD manifest via temp file + rename inside the staging folder:
// the neighbour only ever sees a complete manifest or none.
bool writeSdManifest(const Manifest& m) {
  JsonDocument doc;
  doc["schema"] = m.schema;
  doc["project"] = m.project;
  doc["repo"] = m.repo;
  doc["branch"] = m.branch;
  doc["commit"] = m.commit;
  doc["short"] = m.shortCommit;
  doc["built_at"] = m.builtAt;
  doc["asset"] = m.asset;
  doc["size"] = m.size;
  doc["sha256"] = m.sha256;
  doc["slot"] = m.slot;
  doc["min_table"] = m.minTable;
  if (m.signature.empty()) {
    doc["signature"] = nullptr;
  } else {
    doc["signature"] = m.signature;
  }
  doc["state"] = m.state;
  doc["staged_by"] = m.stagedBy;
  doc["staged_at"] = m.stagedAt;
  doc["attempts"] = m.attempts;
  doc["previous_commit"] = m.previousCommit;
  if (!m.failReason.empty()) doc["fail_reason"] = m.failReason;

  std::string json;
  serializeJson(doc, json);
  if (!Storage.writeFile(kTmpManifestPath, String(json.c_str()))) return false;
  if (!Storage.replaceFile(kTmpManifestPath, kSdManifestPath)) {
    Storage.remove(kTmpManifestPath);
    return false;
  }
  return true;
}

void appendUpdateLog(const std::string& line) {
  // One-line-per-event debug log inside the staging folder, capped by
  // rewriting from scratch once it grows past a few KB.
  std::string existing;
  if (Storage.exists(kLastUpdateLogPath) && Storage.readFileToString("DBOTA", kLastUpdateLogPath, 8192, existing) &&
      existing.size() > 4096) {
    existing.clear();
  }
  existing += nowIsoUtc();
  existing += " ";
  existing += line;
  existing += "\n";
  Storage.writeFile(kLastUpdateLogPath, String(existing.c_str()));
}

const char* stagedPathFor(const Manifest& m) {
  if (m.asset == kOwnAsset) return kStagedBinPath;
  if (neighbourAssetMatches(m)) return kMuseStagedBinPath;
  return nullptr;
}

}  // namespace

const char* runningCommit() { return CROSSPLAY_BUILD_COMMIT; }
const char* runningBuildDate() { return CROSSPLAY_BUILD_DATE; }

std::string runningShortCommit() {
  const std::string commit = runningCommit();
  return commit.size() > 7 ? commit.substr(0, 7) : commit;
}

std::string canonicalManifestString(const Manifest& m) {
  char sizeBuf[24];
  std::snprintf(sizeBuf, sizeof(sizeBuf), "%llu", static_cast<unsigned long long>(m.size));
  std::string out;
  out.reserve(256);
  out += std::to_string(m.schema);
  out += "|";
  out += m.project;
  out += "|";
  out += m.repo;
  out += "|";
  out += m.branch;
  out += "|";
  out += m.commit;
  out += "|";
  out += m.shortCommit;
  out += "|";
  out += m.builtAt;
  out += "|";
  out += m.asset;
  out += "|";
  out += sizeBuf;
  out += "|";
  out += m.sha256;
  out += "|";
  out += m.slot;
  out += "|";
  out += m.minTable;
  return out;
}

SignatureStatus verifyManifestSignature(const Manifest& m) {
  if (m.signature.empty()) return SignatureStatus::Absent;
  uint8_t sig[64];
  if (!base64Decode64(m.signature, sig)) {
    LOG_ERR("DBOTA", "manifest signature not strict base64-64 (len %u)", static_cast<unsigned>(m.signature.size()));
    return SignatureStatus::Invalid;
  }
  const std::string canonical = canonicalManifestString(m);
  const bool ok =
      ed25519::verify(kOtaSigningPublicKey, sig, reinterpret_cast<const uint8_t*>(canonical.data()), canonical.size());
  return ok ? SignatureStatus::Valid : SignatureStatus::Invalid;
}

bool parseReleaseManifest(const std::string& json, Manifest& out) {
  return parseManifestJson(json, out, ManifestIdentity::Own);
}

bool parseNeighbourReleaseManifest(const std::string& json, Manifest& out) {
  return parseManifestJson(json, out, ManifestIdentity::Neighbour);
}

namespace {

Error fetchManifestFrom(const char* url, const ManifestIdentity identity, Manifest& out) {
  std::string json;
  json.reserve(1024);
  bool tooBig = false;
  const bool ok = HttpDownloader::fetchUrl(url, [&json, &tooBig](const uint8_t* data, size_t len) {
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
  if (!parseManifestJson(json, out, identity)) {
    LOG_ERR("DBOTA", "manifest validation failed");
    return Error::InvalidManifest;
  }
  LOG_INF("DBOTA", "manifest: %s commit %s built %s size %llu", out.project.c_str(), out.shortCommit.c_str(),
          out.builtAt.c_str(), static_cast<unsigned long long>(out.size));
  return Error::Ok;
}

}  // namespace

Error fetchReleaseManifest(Manifest& out) { return fetchManifestFrom(kManifestUrl, ManifestIdentity::Own, out); }

Error fetchNeighbourReleaseManifest(Manifest& out) {
  return fetchManifestFrom(kNeighbourManifestUrl, ManifestIdentity::Neighbour, out);
}

std::string neighbourInstalledCommitPrefix() {
#ifdef SIMULATOR
  return "";
#else
  const esp_partition_t* dest =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
  if (!dest || dest->address != kApp1Address) return "";
  uint8_t header[0x20 + 80] = {};
  if (esp_partition_read(dest, 0, header, sizeof(header)) != ESP_OK || header[0] != 0xE9) return "";
  uint32_t descMagic = 0;
  std::memcpy(&descMagic, header + 0x20, sizeof(descMagic));
  if (descMagic != 0xABCD5432u) return "";
  char project[33] = {};
  std::memcpy(project, header + 0x20 + 48, 32);
  if (std::string(project) != kNeighbourProject) return "";
  // esp_app_desc_t version[32] sits at descriptor +16; Muse builds stamp
  // it "1.0.0+g<commit-prefix>" (".dirty" suffix possible).
  char version[33] = {};
  std::memcpy(version, header + 0x20 + 16, 32);
  const std::string v = version;
  const size_t g = v.find("+g");
  if (g == std::string::npos) return "";
  std::string prefix;
  for (size_t i = g + 2; i < v.size() && prefix.size() < 8; ++i) {
    const char c = v[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) break;
    prefix += c;
  }
  return prefix.size() >= 7 ? prefix : "";
#endif
}

bool readSdManifest(Manifest& out) {
  out = Manifest{};
  if (!Storage.exists(kSdManifestPath)) return false;
  std::string json;
  if (!Storage.readFileToString("DBOTA", kSdManifestPath, kMaxManifestBytes, json) ||
      !parseManifestJson(json, out, ManifestIdentity::None)) {
    // A manifest we cannot read is unknown state. Treat it as pending so
    // it is never silently overwritten; the user can cancel it explicitly.
    out = Manifest{};
    out.state = "unknown";
    return true;
  }
  return true;
}

bool pendingUpdate(Manifest& out) {
  if (!readSdManifest(out)) return false;
  return out.state == "staged" || out.state == "downloading" || out.state == "writing" || out.state == "written" ||
         out.state == "unknown";
}

bool stagedNeighbourUpdate(Manifest& out) {
  if (!readSdManifest(out)) return false;
  if (!identityIsNeighbour(out)) return false;
  // "failed" is included so the user can explicitly retry from the
  // update screen after fixing the cause; the boot prompt only fires
  // for staged/writing, and apply caps total attempts.
  return out.state == "staged" || out.state == "failed" || (out.state == "writing" && out.attempts < 2);
}

bool manifestIsStale(const Manifest& m) {
  if (m.state == "failed" || m.state == "confirmed") return true;
  const int64_t staged = isoUtcToEpoch(m.stagedAt);
  const std::string now = nowIsoUtc();
  if (staged < 0 || now.empty()) return false;  // no trustworthy clock, no verdict
  return isoUtcToEpoch(now) - staged > kStaleSeconds;
}

namespace {

// Shared download+verify+stage for both firmwares. Callers have already
// validated identity and signature for their target; everything else --
// pending check, .part streaming hash, stored-bytes re-hash, descriptor
// project + chip, rename, SD manifest last -- is identical, and every
// path touched is inside /.dualboot-ota/.
Error downloadAndStageImpl(const Manifest& manifest, const std::string& binUrl, const char* partPath,
                           const char* stagedPath, const std::string& previousCommit,
                           const std::function<void(size_t, size_t)>& progress, const bool* cancelFlag) {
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
  Storage.remove(partPath);
  HalFile file;
  if (!Storage.openFileForWrite("DBOTA", partPath, file) || !file) {
    LOG_ERR("DBOTA", "cannot open .part for write");
    return Error::StorageError;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, /*is224=*/0);
  uint64_t received = 0;
  bool writeFailed = false;
  bool oversize = false;
  const bool fetched = HttpDownloader::fetchUrl(binUrl.c_str(), [&](const uint8_t* data, size_t len) {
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
    Storage.remove(partPath);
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
  if (!hashStoredFile(partPath, manifest.size, storedHex) || storedHex != manifest.sha256) {
    LOG_ERR("DBOTA", "sha256 mismatch re-reading .part from SD");
    Storage.remove(partPath);
    return Error::HashMismatch;
  }
  {
    HalFile check;
    std::string descriptorProjectName;
    uint16_t descriptorChip = 0;
    if (!Storage.openFileForRead("DBOTA", partPath, check) || !check ||
        !descriptorProject(check, descriptorProjectName, descriptorChip) || descriptorProjectName != manifest.project ||
        descriptorChip != kChipIdEsp32S3) {
      LOG_ERR("DBOTA", "staged image descriptor is not %s on ESP32-S3", manifest.project.c_str());
      check.close();
      Storage.remove(partPath);
      return Error::HashMismatch;
    }
  }

  if (!Storage.replaceFile(partPath, stagedPath)) {
    LOG_ERR("DBOTA", "rename .part -> staged bin failed");
    Storage.remove(partPath);
    return Error::StorageError;
  }
  Manifest staged = manifest;
  staged.state = "staged";
  staged.stagedBy = kOwnProject;
  staged.stagedAt = nowIsoUtc();
  staged.attempts = 0;
  staged.previousCommit = previousCommit;
  staged.failReason.clear();
  if (!writeSdManifest(staged)) {
    // The verified .bin is staged but has no manifest, so the neighbour
    // will ignore it. It stays as the download-only fallback; say so.
    LOG_ERR("DBOTA", "SD manifest write failed; bin staged without manifest at %s", stagedPath);
    return Error::StorageError;
  }
  LOG_INF("DBOTA", "staged %s %s (%llu bytes) at %s", manifest.project.c_str(), manifest.shortCommit.c_str(),
          static_cast<unsigned long long>(manifest.size), stagedPath);
  appendUpdateLog("staged " + manifest.project + " " + manifest.shortCommit);
  return Error::Ok;
}

}  // namespace

Error downloadAndStage(const Manifest& manifest, const std::function<void(size_t, size_t)>& progress,
                       const bool* cancelFlag) {
  if (!identityIsOwn(manifest) || verifyManifestSignature(manifest) == SignatureStatus::Invalid) {
    LOG_ERR("DBOTA", "refusing to stage: identity/signature check failed");
    return Error::InvalidManifest;
  }
  return downloadAndStageImpl(manifest, kBinUrl, kPartPath, kStagedBinPath, runningCommit(), progress, cancelFlag);
}

Error downloadAndStageNeighbourUpdate(const Manifest& manifest, const std::function<void(size_t, size_t)>& progress,
                                      const bool* cancelFlag) {
  // Exact neighbour identity, versioned release asset, and a valid
  // signature are all required before a byte is downloaded; the asset
  // name appended to the URL is the validated pattern, not free text.
  if (!identityIsNeighbour(manifest) || manifest.asset != neighbourReleaseAsset(manifest) ||
      verifyManifestSignature(manifest) != SignatureStatus::Valid) {
    LOG_ERR("DBOTA", "refusing to stage neighbour update: identity/signature check failed");
    return Error::InvalidManifest;
  }
  // previous_commit stays empty: CrossPlay only knows the installed
  // Muse commit prefix, and the field carries a full commit or nothing
  // (same convention as a staged Muse rollback).
  return downloadAndStageImpl(manifest, std::string(kNeighbourBinBaseUrl) + manifest.asset, kMusePartPath,
                              kMuseStagedBinPath, "", progress, cancelFlag);
}

namespace {

// Rollback archive file name for a project+commit, or "" when the inputs
// are not exactly a known project and a 7-hex short commit. Every path
// built from rollback.json goes through this whitelist first.
std::string rollbackAssetName(const std::string& project, const std::string& shortCommit) {
  if (!isLowerHex(shortCommit, 7)) return "";
  if (project == kOwnProject) return "crossplay-" + shortCommit + ".bin";
  if (project == kNeighbourProject) return "muse-" + shortCommit + ".bin";
  return "";
}

bool validRollbackEntry(const RollbackEntry& e) {
  return rollbackAssetName(e.project, e.shortCommit) == e.asset && isLowerHex(e.commit, 40) &&
         e.shortCommit == e.commit.substr(0, 7) && isLowerHex(e.sha256, 64) && e.size > 0 && e.size <= kMaxBinSize &&
         isIsoUtc(e.builtAt);
}

bool writeRollbackJson(const std::vector<RollbackEntry>& entries) {
  JsonDocument doc;
  JsonArray arr = doc["entries"].to<JsonArray>();
  for (const RollbackEntry& e : entries) {
    JsonObject o = arr.add<JsonObject>();
    o["project"] = e.project;
    o["commit"] = e.commit;
    o["short"] = e.shortCommit;
    o["built_at"] = e.builtAt;
    o["asset"] = e.asset;
    o["size"] = e.size;
    o["sha256"] = e.sha256;
    o["archived_at"] = e.archivedAt;
  }
  std::string json;
  serializeJson(doc, json);
  if (!Storage.writeFile(kTmpRollbackJsonPath, String(json.c_str()))) return false;
  if (!Storage.replaceFile(kTmpRollbackJsonPath, kRollbackJsonPath)) {
    Storage.remove(kTmpRollbackJsonPath);
    return false;
  }
  return true;
}

// Stream-copy inside the staging folder (archive <-> staged names only,
// enforced by callers' whitelists), hashing the copy as stored.
bool copyStagedFile(const std::string& src, const std::string& dst, uint64_t size, const std::string& sha256) {
  HalFile in;
  if (!Storage.openFileForRead("DBOTA", src, in) || !in) return false;
  const std::string tmp = dst + ".part";
  Storage.remove(tmp.c_str());
  HalFile out;
  if (!Storage.openFileForWrite("DBOTA", tmp, out) || !out) return false;
  auto buf = makeUniqueNoThrow<uint8_t[]>(8192);
  if (!buf) return false;
  uint64_t remaining = size;
  bool ok = true;
  while (remaining > 0) {
    const size_t want = remaining > 8192 ? 8192 : static_cast<size_t>(remaining);
    if (in.read(buf.get(), want) != static_cast<int>(want) || out.write(buf.get(), want) != want) {
      ok = false;
      break;
    }
    remaining -= want;
  }
  out.flush();
  out.close();
  in.close();
  if (!ok) {
    Storage.remove(tmp.c_str());
    return false;
  }
  std::string hex;
  if (!hashStoredFile(tmp.c_str(), size, hex) || hex != sha256) {
    Storage.remove(tmp.c_str());
    return false;
  }
  if (!Storage.replaceFile(tmp.c_str(), dst.c_str())) {
    Storage.remove(tmp.c_str());
    return false;
  }
  return true;
}

// Archive a confirmed build and prune to the last 2 per firmware. The
// staged file is removed only after the archive copy verifies.
bool archiveConfirmedBuild(const Manifest& m) {
  const char* stagedPath = stagedPathFor(m);
  const std::string asset = rollbackAssetName(m.project, m.shortCommit);
  if (!stagedPath || asset.empty()) return false;
  if (!Storage.ensureDirectoryExists(kRollbackDir)) return false;
  std::string hex;
  if (!hashStoredFile(stagedPath, m.size, hex) || hex != m.sha256) {
    LOG_ERR("DBOTA", "archive skipped: staged file hash mismatch for %s", m.shortCommit.c_str());
    return false;
  }
  const std::string archivePath = std::string(kRollbackDir) + "/" + asset;
  if (!copyStagedFile(stagedPath, archivePath, m.size, m.sha256)) {
    LOG_ERR("DBOTA", "archive copy failed for %s", asset.c_str());
    return false;
  }
  std::vector<RollbackEntry> entries = rollbackEntries();
  entries.erase(std::remove_if(entries.begin(), entries.end(),
                               [&](const RollbackEntry& e) { return e.project == m.project && e.commit == m.commit; }),
                entries.end());
  RollbackEntry entry;
  entry.project = m.project;
  entry.commit = m.commit;
  entry.shortCommit = m.shortCommit;
  entry.builtAt = m.builtAt;
  entry.asset = asset;
  entry.size = m.size;
  entry.sha256 = m.sha256;
  entry.archivedAt = nowIsoUtc();
  entries.insert(entries.begin(), entry);
  // Prune beyond the last 2 per firmware, deleting only files this
  // archive recorded under whitelisted names.
  std::vector<RollbackEntry> kept;
  int ownKept = 0;
  int neighbourKept = 0;
  for (const RollbackEntry& e : entries) {
    int& count = e.project == kOwnProject ? ownKept : neighbourKept;
    if (count < 2) {
      kept.push_back(e);
      ++count;
    } else if (validRollbackEntry(e)) {
      Storage.remove((std::string(kRollbackDir) + "/" + e.asset).c_str());
      LOG_INF("DBOTA", "pruned old rollback archive %s", e.asset.c_str());
    }
  }
  if (!writeRollbackJson(kept)) {
    LOG_ERR("DBOTA", "rollback.json write failed");
    return false;
  }
  Storage.remove(stagedPath);
  LOG_INF("DBOTA", "archived %s %s as rollback", m.project.c_str(), m.shortCommit.c_str());
  return true;
}

}  // namespace

std::vector<RollbackEntry> rollbackEntries() {
  std::vector<RollbackEntry> out;
  std::string json;
  if (!Storage.exists(kRollbackJsonPath) ||
      !Storage.readFileToString("DBOTA", kRollbackJsonPath, kMaxRollbackJsonBytes, json)) {
    return out;
  }
  JsonDocument doc;
  if (deserializeJson(doc, json)) return out;
  for (JsonObjectConst o : doc["entries"].as<JsonArrayConst>()) {
    RollbackEntry e;
    e.project = o["project"] | "";
    e.commit = o["commit"] | "";
    e.shortCommit = o["short"] | "";
    e.builtAt = o["built_at"] | "";
    e.asset = o["asset"] | "";
    e.size = o["size"] | 0ull;
    e.sha256 = o["sha256"] | "";
    e.archivedAt = o["archived_at"] | "";
    if (validRollbackEntry(e)) out.push_back(e);
  }
  return out;
}

bool looksLikeDowngrade(const Manifest& m) {
  std::string newestArchived;
  for (const RollbackEntry& e : rollbackEntries()) {
    if (e.project == m.project && e.builtAt > newestArchived) newestArchived = e.builtAt;
  }
  return !newestArchived.empty() && m.builtAt < newestArchived;
}

std::string lastAppliedCommit() { return SETTINGS.dualbootLastAppliedCommit; }

void confirmOwnUpdateIfWritten() {
  Manifest m;
  if (!readSdManifest(m)) return;
  if (m.state != "written" || !identityIsOwn(m)) return;
  if (m.commit != runningCommit()) {
    // The neighbour wrote something other than what was staged (or this
    // build predates commit embedding). Leave manifest + staged file in
    // place: they are the recovery path, and the UI shows the pending
    // state instead of pretending health.
    LOG_ERR("DBOTA", "written manifest commit %s != running %s; not confirming", m.shortCommit.c_str(),
            runningShortCommit().c_str());
    return;
  }
  if (verifyManifestSignature(m) == SignatureStatus::Invalid) {
    LOG_ERR("DBOTA", "written manifest signature invalid; not confirming");
    return;
  }
  if (!Storage.ready()) {
    LOG_ERR("DBOTA", "storage not ready; deferring health confirmation");
    return;
  }
  // Minimal self-check passed by reaching here with settings + SD readable.
  std::strncpy(SETTINGS.dualbootLastAppliedCommit, m.commit.c_str(), sizeof(SETTINGS.dualbootLastAppliedCommit) - 1);
  SETTINGS.dualbootLastAppliedCommit[sizeof(SETTINGS.dualbootLastAppliedCommit) - 1] = '\0';
  SETTINGS.saveToFile();
  archiveConfirmedBuild(m);
  Storage.remove(kSdManifestPath);
  LOG_INF("DBOTA", "confirmed Crossplay %s healthy; last_applied_commit recorded", m.shortCommit.c_str());
  appendUpdateLog("confirmed Crossplay " + m.shortCommit);
}

Error stageRollback(const RollbackEntry& entry) {
  if (!validRollbackEntry(entry)) return Error::InvalidManifest;
  Manifest pending;
  if (pendingUpdate(pending)) return Error::PendingExists;
  const std::string archivePath = std::string(kRollbackDir) + "/" + entry.asset;
  std::string hex;
  if (!hashStoredFile(archivePath.c_str(), entry.size, hex) || hex != entry.sha256) {
    LOG_ERR("DBOTA", "rollback archive %s hash mismatch; not staging", entry.asset.c_str());
    return Error::HashMismatch;
  }
  {
    HalFile check;
    if (!Storage.openFileForRead("DBOTA", archivePath, check) || !check ||
        !descriptorProjectIs(check, entry.project.c_str())) {
      LOG_ERR("DBOTA", "rollback archive %s descriptor is not %s", entry.asset.c_str(), entry.project.c_str());
      return Error::HashMismatch;
    }
  }
  Manifest m;
  m.schema = 1;
  m.project = entry.project;
  m.commit = entry.commit;
  m.shortCommit = entry.shortCommit;
  m.builtAt = entry.builtAt;
  m.size = entry.size;
  m.sha256 = entry.sha256;
  m.minTable = "v3";
  m.branch = "dev";
  if (entry.project == kOwnProject) {
    m.repo = kOwnRepo;
    m.asset = kOwnAsset;
    m.slot = "app0";
  } else {
    m.repo = kNeighbourRepo;
    m.asset = kNeighbourAsset;
    m.slot = "app1";
  }
  // No signature: the archive was verified when first applied, and the
  // writer re-verifies size/hash/descriptor before writing. Absent
  // signature is allowed and logged on the apply path.
  const char* stagedPath = stagedPathFor(m);
  if (!copyStagedFile(archivePath, stagedPath, entry.size, entry.sha256)) return Error::StorageError;
  m.state = "staged";
  m.stagedBy = kOwnProject;
  m.stagedAt = nowIsoUtc();
  m.attempts = 0;
  m.previousCommit = entry.project == kOwnProject ? runningCommit() : "";
  if (!writeSdManifest(m)) return Error::StorageError;
  LOG_INF("DBOTA", "staged rollback %s %s", entry.project.c_str(), entry.shortCommit.c_str());
  appendUpdateLog("staged rollback " + entry.project + " " + entry.shortCommit);
  return Error::Ok;
}

Error applyStagedNeighbourUpdate(const std::function<void(size_t, size_t)>& progress) {
#ifdef SIMULATOR
  (void)progress;
  LOG_ERR("DBOTA", "apply staged neighbour update: not available in simulator");
  return Error::NotApplicable;
#else
  Manifest m;
  if (!stagedNeighbourUpdate(m)) {
    LOG_ERR("DBOTA", "no staged muse-gadget update to apply");
    return Error::NotApplicable;
  }
  if (m.attempts >= 6) {
    LOG_ERR("DBOTA", "staged Muse update already attempted %d times; not retrying", m.attempts);
    return Error::FlashFailed;
  }
  const auto failWith = [&](Error error, const char* reason) {
    m.state = "failed";
    m.failReason = reason;
    writeSdManifest(m);
    appendUpdateLog(std::string("apply muse-gadget ") + m.shortCommit + " failed: " + reason);
    LOG_ERR("DBOTA", "apply staged Muse update failed: %s", reason);
    return error;
  };

  // Signature: present+invalid refuses outright; absent is allowed and
  // logged until both repos' CI sign (then this becomes enforce-always).
  const SignatureStatus sig = verifyManifestSignature(m);
  if (sig == SignatureStatus::Invalid) return failWith(Error::InvalidManifest, "signature invalid");
  if (sig == SignatureStatus::Absent) LOG_INF("DBOTA", "staged Muse manifest unsigned (allowed, logged)");

  // Battery gate before anything is erased: the write is the one step
  // that must not die halfway if it can be helped.
  if (!gpio.isUsbConnected() && powerManager.getBatteryPercentage() < kMinBatteryPercent) {
    LOG_ERR("DBOTA", "battery %u%% < %d%% and no USB; not starting write",
            static_cast<unsigned>(powerManager.getBatteryPercentage()), kMinBatteryPercent);
    return Error::LowBattery;  // manifest stays staged; charge and retry
  }

  // Live partition table must be v3: we run from app0, Muse lives in app1.
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* dest =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
  if (!running || !dest || running->address != kApp0Address || dest->address != kApp1Address) {
    return failWith(Error::ForeignSlot, "partition table is not v3 (app0/app1)");
  }
  if (m.size > dest->size) return failWith(Error::SizeMismatch, "image does not fit app1");

  // Descriptor three-way match: manifest == staged image == current app1.
  // We only ever replace Muse with a newer Muse, never with anything else.
  char slotName[33] = {};
  if (!ota_boot::slotProjectName(dest, slotName, sizeof(slotName)) || m.project != slotName ||
      !ota_boot::stagedUpdateAllowed(dest, kNeighbourProject)) {
    return failWith(Error::ForeignSlot, "app1 does not hold muse-gadget");
  }
  {
    HalFile check;
    std::string stagedProject;
    uint16_t chip = 0;
    if (!Storage.openFileForRead("DBOTA", kMuseStagedBinPath, check) || !check ||
        !descriptorProject(check, stagedProject, chip)) {
      return failWith(Error::HashMismatch, "staged image descriptor unreadable");
    }
    if (stagedProject != m.project) return failWith(Error::HashMismatch, "staged descriptor != manifest project");
    if (chip != kChipIdEsp32S3) return failWith(Error::HashMismatch, "staged image chip_id is not ESP32-S3");
  }
  std::string hex;
  if (!hashStoredFile(kMuseStagedBinPath, m.size, hex)) {
    return failWith(Error::SizeMismatch, "staged file size mismatch");
  }
  if (hex != m.sha256) return failWith(Error::HashMismatch, "staged file sha256 mismatch");

  // Mark writing (attempts+1) BEFORE erase: a power loss mid-write boots
  // back into CrossPlay (otadata still points here) with state=writing,
  // and the staged file is kept, so the apply can simply be retried.
  m.state = "writing";
  m.attempts += 1;
  m.failReason.clear();
  if (!writeSdManifest(m)) {
    LOG_ERR("DBOTA", "cannot mark manifest writing; not erasing");
    return Error::StorageError;
  }
  LOG_INF("DBOTA", "writing staged Muse %s (%llu bytes) to app1 @0x%x, attempt %d", m.shortCommit.c_str(),
          static_cast<unsigned long long>(m.size), static_cast<unsigned>(dest->address), m.attempts);

  const auto readbackMatches = [&]() {
    auto buf = makeUniqueNoThrow<uint8_t[]>(8192);
    if (!buf) return false;
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, /*is224=*/0);
    uint64_t remaining = m.size;
    size_t offset = 0;
    while (remaining > 0) {
      const size_t want = remaining > 8192 ? 8192 : static_cast<size_t>(remaining);
      if (esp_partition_read(dest, offset, buf.get(), want) != ESP_OK) {
        mbedtls_sha256_free(&sha);
        return false;
      }
      mbedtls_sha256_update(&sha, buf.get(), want);
      offset += want;
      remaining -= want;
    }
    uint8_t digest[32];
    mbedtls_sha256_finish(&sha, digest);
    mbedtls_sha256_free(&sha);
    return hexDigest(digest) == m.sha256;
  };

  for (int attempt = 0; attempt < 2; ++attempt) {
    firmware_flash::ProgressCb progressCb = nullptr;
    if (progress) {
      progressCb = [](size_t written, size_t total, void* ctx) {
        (*static_cast<const std::function<void(size_t, size_t)>*>(ctx))(written, total);
      };
    }
    const firmware_flash::Result res =
        firmware_flash::flashStagedFromSdPath(dest, kMuseStagedBinPath, kNeighbourProject, progressCb,
                                              const_cast<std::function<void(size_t, size_t)>*>(&progress));
    if (res != firmware_flash::Result::OK) {
      return failWith(Error::FlashFailed, firmware_flash::resultName(res));
    }
    if (readbackMatches()) {
      m.state = "written";
      if (!writeSdManifest(m)) {
        // The image is written and verified; only Muse's health-confirm
        // bookkeeping would miss its manifest. Report success, log loudly.
        LOG_ERR("DBOTA", "app1 written+verified but manifest state=written not saved");
      }
      LOG_INF("DBOTA", "Muse %s written to app1 and readback-verified", m.shortCommit.c_str());
      appendUpdateLog("written muse-gadget " + m.shortCommit);
      return Error::Ok;
    }
    LOG_ERR("DBOTA", "readback hash mismatch after write attempt %d", attempt + 1);
  }
  return failWith(Error::FlashFailed, "readback verify failed twice; flash manually via USB if needed");
#endif
}

bool cancelPendingUpdate(const Manifest& pending) {
  // Whitelist: only the two known staged binaries, only inside the
  // staging folder. Anything else and nothing is deleted. rollback/ is
  // never touched by cleanup.
  const char* binPath = stagedPathFor(pending);
  if (!binPath && pending.state != "unknown") {
    LOG_ERR("DBOTA", "refusing to cancel: unexpected asset '%s'", pending.asset.c_str());
    return false;
  }
  // An unreadable manifest names nothing we can trust, so only the
  // manifest itself goes; a staged .bin without a manifest is inert and
  // the next staging renames over it after verification.
  if (binPath) Storage.remove(binPath);
  Storage.remove(kPartPath);
  Storage.remove(kMusePartPath);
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
  LOG_INF("DBOTA", "switching to neighbour '%s' in %s", foreignName, other->label);
  // UNDEFINED, not NEW: the neighbour is already installed and may never
  // mark itself valid for rollback purposes (same as Switch Firmware).
  return ota_boot::switchTo(other, ota_boot::kOtaImgUndefined);
#endif
}

}  // namespace dualboot_update
