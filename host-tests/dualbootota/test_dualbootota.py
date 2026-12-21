#!/usr/bin/env python3
"""Dual-boot OTA phases 0-4 invariants that compiling cannot prove.

The manifest the CI publishes and the manifest the device accepts must be
the same schema; the device must fetch this fork's dev-latest (never
upstream's release sources); staging must be confined to /.dualboot-ota/
so books, settings, progress, and rollback archives can never be deleted
or overwritten by an update; and the stock OTA/SD foreign-slot guard must
stay exactly as it was. Data-loss safety is the point of most checks here.
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

CHECKS = 0
FAILED = 0


def check(ok, msg):
    global CHECKS, FAILED
    CHECKS += 1
    if not ok:
        FAILED += 1
        print(f"FAIL dualbootota  {msg}")


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


CORE = read("src/network/DualBootUpdate.cpp")
CORE_H = read("src/network/DualBootUpdate.h")
ACT = read("src/activities/settings/DualBootUpdateActivity.cpp")
SETTINGS = read("src/activities/settings/SettingsActivity.cpp")
WF = read(".github/workflows/dev-build.yml")
GIT_BRANCH = read("scripts/git_branch.py")

# --- 1. CI publishes manifest.json with the section-3 schema ---------------
check("make_dev_manifest.py" in WF, "dev-build.yml does not generate manifest.json")
check(re.search(r"gh release create dev-latest.*?manifest\.json", WF, re.S) is not None,
      "dev-latest release does not carry manifest.json as an asset")

with tempfile.TemporaryDirectory() as tmp:
    # Sentinels standing in for user data: the manifest step must not
    # touch anything but its own output.
    sentinel = os.path.join(tmp, "book.epub")
    with open(sentinel, "wb") as f:
        f.write(b"user book bytes")
    bin_path = os.path.join(tmp, "crossplay-sticky-dev.bin")
    payload = b"\xe9" + b"\x00" * 100000
    with open(bin_path, "wb") as f:
        f.write(payload)
    out = os.path.join(tmp, "manifest.json")
    commit = "41836a3e" + "0" * 32
    r = subprocess.run(
        [sys.executable, "scripts_local/make_dev_manifest.py", "--bin", bin_path,
         "--commit", commit, "--built-at", "2026-12-21T03:36:00Z", "--out", out],
        capture_output=True, text=True)
    check(r.returncode == 0, f"make_dev_manifest failed: {r.stderr}")
    m = json.load(open(out))
    check(m == {
        "schema": 1, "project": "Crossplay", "repo": "TayoBus/crossplay",
        "branch": "dev", "commit": commit, "short": commit[:7],
        "built_at": "2026-12-21T03:36:00Z", "asset": "crossplay-sticky-dev.bin",
        "size": len(payload), "sha256": hashlib.sha256(payload).hexdigest(),
        "slot": "app0", "min_table": "v3", "signature": None,
    }, f"manifest schema drifted: {m}")
    check(open(sentinel, "rb").read() == b"user book bytes", "manifest step touched a sentinel file")
    check(sorted(os.listdir(tmp)) == ["book.epub", "crossplay-sticky-dev.bin", "manifest.json"],
          "manifest step left stray files behind")
    # Bad identity inputs are refused, not written.
    for bad_args in (["--commit", "41836a3"], ["--commit", "Z" * 40]):
        r = subprocess.run(
            [sys.executable, "scripts_local/make_dev_manifest.py", "--bin", bin_path,
             "--out", os.path.join(tmp, "bad.json")] + bad_args,
            capture_output=True, text=True)
        check(r.returncode != 0, f"make_dev_manifest accepted {bad_args}")

# --- 2. Device fetches only this fork's dev-latest --------------------------
for url in ("https://github.com/TayoBus/crossplay/releases/download/dev-latest/manifest-signed.json",
            "https://github.com/TayoBus/crossplay/releases/download/dev-latest/crossplay-sticky-dev.bin"):
    check(url in CORE_H, f"missing direct-download URL {url}")
# Pre-signing builds fetch manifest.json and reject a non-null signature,
# so CI must keep publishing the unsigned compat copy alongside the signed
# manifest current firmware fetches.
check("--compat-out manifest.json" in WF and "manifest-signed.json" in WF,
      "CI must publish signed + unsigned compat manifests")
check("manifest-signed.json" in CORE_H, "current firmware must fetch the signed manifest")
for forbidden in ("ma-r-s", "crosspoint-reader", "api.github.com", "releases/latest"):
    check(forbidden not in CORE and forbidden not in ACT,
          f"dual-boot update must not reference {forbidden}")

# --- 3. Manifest validation is exact-identity -------------------------------
for needle in ('m.project == kOwnProject', 'm.repo == kOwnRepo',
               'm.asset == kOwnAsset', 'm.slot == "app0"',
               'm.minTable == "v3"', "isLowerHex(m.commit, 40)", "isLowerHex(m.sha256, 64)",
               'kOwnProject = "Crossplay"', 'kOwnRepo = "TayoBus/crossplay"',
               'kOwnAsset = "crossplay-sticky-dev.bin"'):
    check(needle in CORE or needle in CORE_H, f"manifest validation missing {needle}")


# --- 4. Staging is confined to /.dualboot-ota/ (no data loss) ---------------
# Every Storage.remove/writeFile/replaceFile/ensureDirectoryExists target in
# the core must be one of the staging constants (or the whitelisted cancel
# path built from kStagingDir). A new call site with any other target fails.
allowed = {"kPartPath", "kTmpManifestPath", "kSdManifestPath", "kStagedBinPath",
           "kStagingDir", "binPath", "kTmpRollbackJsonPath", "kRollbackJsonPath",
           "kRollbackDir", "kLastUpdateLogPath", "archivePath.c_str()",
           "tmp.c_str()", "dst.c_str()", "src", "stagedPath", "tmp", "path",
           "archivePath", "kMuseStagedBinPath", "kMusePartPath",
           "partPath", "stagedPath",
           "(std::string(kRollbackDir) + \"/\" + e.asset).c_str()"}
for fn in ("remove", "writeFile", "ensureDirectoryExists", "rmdir", "removeDir"):
    for target in re.findall(rf"Storage\.{fn}\((\w+(?:\.c_str\(\))?)", CORE):
        check(target.strip() in allowed, f"Storage.{fn} target outside staging whitelist: {target}")
for fn in ("replaceFile", "openFileForWrite", "openFileForRead"):
    # replaceFile(tmp, dest) / openFileForWrite(module, path, file): every
    # path argument must be whitelisted (module names are quoted literals).
    for args in re.findall(rf"Storage\.{fn}\(([^()]*(?:\([^()]*\))?[^()]*)\)", CORE):
        for target in (a.strip() for a in args.split(",")):
            if target.startswith('"') or target in ("file", "in", "out", "check"):
                continue
            check(target in allowed, f"Storage.{fn} target outside staging whitelist: {target}")
# Phase 3: rollback/ is operated on, but only through whitelisted names
# recorded in rollback.json (validRollbackEntry) inside kRollbackDir.
check("validRollbackEntry" in CORE and "rollbackAssetName" in CORE,
      "rollback paths must go through the name whitelist")
for needle in ("kRollbackDir", "rollback.json", "archiveConfirmedBuild",
               "confirmOwnUpdateIfWritten", "lastAppliedCommit", "stageRollback",
               "manifestIsStale", "looksLikeDowngrade"):
    check(needle in CORE, f"phase 3 missing {needle}")
check("dualbootLastAppliedCommit" in read("src/CrossPointSettings.cpp"),
      "last_applied_commit not persisted in settings")
for forbidden in ("nvs_erase", "muse_nvs", ".format(", "removeDir"):
    check(forbidden not in CORE and forbidden not in ACT,
          f"dual-boot staging must not reference {forbidden}")
# Verify-before-stage ordering: hash checks precede the rename into place,
# and the SD manifest is written only after the rename.
check(CORE.index("sha256 mismatch on download") < CORE.index("replaceFile(partPath, stagedPath)"),
      "streaming hash must be verified before rename")
check(CORE.index("hashStoredFile(partPath") < CORE.index("replaceFile(partPath, stagedPath)"),
      "stored-bytes hash must be verified before rename")
check(CORE.index("replaceFile(partPath, stagedPath)") < CORE.index("writeSdManifest(staged)"),
      "SD manifest (state=staged) must be written after the rename")
for needle in ('staged.state = "staged"', 'staged.stagedBy = kOwnProject',
               'staged.attempts = 0', 'staged.previousCommit = previousCommit',
               'downloadAndStageImpl(manifest, kBinUrl, kPartPath, kStagedBinPath, runningCommit()'):
    check(needle in CORE, f"SD manifest missing {needle}")
# One pending update at a time, checked before any write.
check(CORE.index("pendingUpdate(pending)") < CORE.index("ensureDirectoryExists"),
      "pending check must precede staging writes")
check("Error::PendingExists" in CORE, "pending refusal missing")

# --- 5. Stock guard unchanged; switch only to a foreign neighbour -----------
check("slotHoldsForeignFirmware" in read("src/network/OtaUpdater.cpp"),
      "stock OTA foreign-slot guard removed")
check("slotHoldsForeignFirmware" in read("src/network/FirmwareFlasher.cpp"),
      "SD flasher foreign-slot guard removed")
check("slotHoldsForeignFirmware(other" in CORE,
      "switchToNeighbour must verify the neighbour slot before switching")
check("kOtaImgUndefined" in CORE, "neighbour switch must use UNDEFINED otadata state")

# --- 6. Build identity embedded; row gated on a neighbour slot --------------
check("CROSSPLAY_BUILD_COMMIT" in GIT_BRANCH and "CROSSPLAY_BUILD_DATE" in GIT_BRANCH,
      "git_branch.py does not embed full commit + build date")
check("STR_DUALBOOT_UPDATE" in SETTINGS and "otherFirmwareSlot(otherName)" in SETTINGS,
      "Dual-boot update row missing or ungated")
# Single-boot: the other slot holds the previous CrossPlay after an OTA, so
# the rows must gate on the foreign probe, not on any valid app.
check("ota_boot::slotHoldsForeignFirmware(other" in SETTINGS,
      "dual-boot rows must use the foreign-firmware probe")

# --- 7. i18n parity for the new keys (en + id) -------------------------------
en = read("lib/I18n/translations/english.yaml")
idn = read("lib/I18n/translations/indonesia.yaml")
keys = sorted(set(re.findall(r"STR_DUALBOOT_\w+", ACT + SETTINGS +
                             read("src/activities/settings/OtaUpdateActivity.cpp"))))
check(len(keys) >= 20, f"expected the dual-boot string set, found {keys}")
for key in keys:
    check(re.search(rf"^{key}:", en, re.M) is not None, f"{key} missing from english.yaml")
    check(re.search(rf"^{key}:", idn, re.M) is not None, f"{key} missing from indonesia.yaml")


# --- 8. Phase 2 writer: guard exception is staged-manifest-only -------------
FLASHER = read("src/network/FirmwareFlasher.cpp")
BOOTSW = read("src/network/OtaBootSwitch.cpp")
check("stagedUpdateAllowed" in BOOTSW, "guard exception helper missing")
check("flashStagedFromSdPath" in FLASHER and "stagedUpdateAllowed(dest, expectedProject)" in FLASHER,
      "staged flasher entry must re-check the guard exception")
# Stock entry still refuses foreign slots before any write.
stock = FLASHER[FLASHER.index("Result flashFromSdPath"):FLASHER.index("Result flashStagedFromSdPath")]
check("slotHoldsForeignFirmware" in stock and "FOREIGN_SLOT" in stock,
      "stock flash path lost its foreign-slot refusal")
# Staged entry must not switch otadata (boot stays on the writer until
# readback verification + user choice).
staged_fn = FLASHER[FLASHER.index("Result flashStagedFromSdPath"):FLASHER.index("namespace {", FLASHER.index("Result flashStagedFromSdPath"))]
check("switchTo" not in staged_fn, "staged write must not switch otadata")
for needle in ("applyStagedNeighbourUpdate", "kApp1Address = 0x800000",
               "kChipIdEsp32S3", "descriptor three-way", "readbackMatches",
               "kMinBatteryPercent = 30", "isUsbConnected",
               'm.state = "writing"', 'm.state = "written"',
               "identityIsNeighbour", "rezhajulio/muse-gadget-sdk",
               "muse-sticky-dualboot.bin"):
    check(needle in CORE or needle in CORE_H, f"phase 2 writer missing {needle}")
# Writing state is marked before the flash call (power-loss retry).
check(CORE.index('m.state = "writing"') < CORE.index("flashStagedFromSdPath("),
      "manifest must be marked writing before erase/write")
# Boot prompt + health confirmation wired in main.
MAIN = read("src/main.cpp")
check("confirmOwnUpdateIfWritten" in MAIN and "bootPromptStagedNeighbour" in MAIN,
      "boot health-confirm/prompt not wired in main.cpp")

# --- 9. Phase 4 signing: canonical string, pubkey, CI secret ----------------
check("OTA_SIGNING_KEY" in WF, "dev-build.yml does not pass the signing secret")
check("0x9b, 0x70, 0xc7, 0xca" in CORE, "embedded OTA public key missing/changed")
check("verifyManifestSignature" in CORE and "SignatureStatus::Invalid" in CORE,
      "signature verification missing")
check("canonicalManifestString" in CORE, "canonical string builder missing")
MANIFEST_PY = read("scripts_local/make_dev_manifest.py")
check("canonical_string" in MANIFEST_PY and "OTA_SIGNING_KEY" in MANIFEST_PY,
      "signing script missing canonical string / secret handling")

# Sign with a throwaway seed via the CI script, verify with the device
# C++ verifier compiled on the host; tampering must fail. Also RFC 8032.
import base64 as _b64
import importlib.util as _ilu
_spec = _ilu.spec_from_file_location("make_dev_manifest", "scripts_local/make_dev_manifest.py")
_mm = _ilu.module_from_spec(_spec)
_spec.loader.exec_module(_mm)
_seed = bytes(range(32))
_pub, _sig = _mm.ed25519_sign(_seed, b"dualboot-ota-test")
_rfc_pub, _rfc_sig = _mm.ed25519_sign(
    bytes.fromhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"), b"")
check(_rfc_pub.hex() == "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
      "signing script RFC 8032 public key mismatch")
check(_rfc_sig.hex().startswith("e5564300c360ac72"), "signing script RFC 8032 signature mismatch")

# Canonical string shape is the shared protocol, byte for byte.
_m = {"schema": 1, "project": "Crossplay", "repo": "TayoBus/crossplay",
      "branch": "dev", "commit": "a" * 40, "short": "aaaaaaa",
      "built_at": "2026-12-21T03:36:00Z", "asset": "crossplay-sticky-dev.bin",
      "size": 7476864, "sha256": "b" * 64, "slot": "app0", "min_table": "v3"}
check(_mm.canonical_string(_m) ==
      "1|Crossplay|TayoBus/crossplay|dev|" + "a" * 40 +
      "|aaaaaaa|2026-12-21T03:36:00Z|crossplay-sticky-dev.bin|7476864|" +
      "b" * 64 + "|app0|v3", "canonical string drifted from the shared protocol")
os.environ["OTA_SIGNING_KEY"] = _b64.b64encode(_seed).decode()
_signed = dict(_m, signature=None)
_signed["signature"] = _mm.sign_manifest(_signed)
check(_signed["signature"] is not None and len(_b64.b64decode(_signed["signature"])) == 64,
      "sign_manifest did not produce a 64-byte signature")
del os.environ["OTA_SIGNING_KEY"]
check(_mm.sign_manifest(_m) is None, "unsigned manifest must stay null without the secret")
os.environ["OTA_SIGNING_KEY"] = "not-base64!!"
try:
    _mm.sign_manifest(_m)
    check(False, "malformed OTA_SIGNING_KEY must fail, not publish unsigned")
except ValueError:
    check(True, "")
del os.environ["OTA_SIGNING_KEY"]

# Device verifier (C++) accepts the script's signature, rejects tampering.
with tempfile.TemporaryDirectory() as tmp:
    harness = os.path.join(tmp, "harness.cpp")
    with open(harness, "w") as f:
        f.write("""
#include "src/network/Ed25519Verify.h"
#include <cstdio>
#include <cstring>
static int unhex(const char* s, uint8_t* out) {
  int n = 0;
  while (s[2 * n]) { unsigned v; std::sscanf(s + 2 * n, "%2x", &v); out[n++] = v; }
  return n;
}
int main(int argc, char** argv) {
  uint8_t pk[32], sig[64], msg[4096];
  unhex(argv[1], pk);
  unhex(argv[2], sig);
  const int n = unhex(argv[3], msg);
  std::printf("%d\\n", ed25519::verify(pk, sig, msg, n) ? 1 : 0);
  return 0;
}
""")
    exe = os.path.join(tmp, "harness")
    r = subprocess.run(["g++", "-O2", "-std=c++20", "-I.", harness,
                        "src/network/Ed25519Verify.cpp", "-o", exe],
                       capture_output=True, text=True)
    check(r.returncode == 0, f"Ed25519Verify host compile failed: {r.stderr[:400]}")
    if r.returncode == 0:
        canon = _mm.canonical_string(_m).encode()
        sig_bytes = _b64.b64decode(_signed["signature"])
        pub_bytes, _ = _mm.ed25519_sign(_seed, canon)
        def verify(pub, sig, msg):
            rr = subprocess.run([exe, pub.hex(), sig.hex(), msg.hex()],
                                capture_output=True, text=True)
            return rr.stdout.strip() == "1"
        check(verify(pub_bytes, sig_bytes, canon), "device verifier rejected CI signature")
        bad = bytearray(sig_bytes); bad[10] ^= 1
        check(not verify(pub_bytes, bytes(bad), canon), "device verifier accepted tampered signature")
        check(not verify(pub_bytes, sig_bytes, canon + b"x"), "device verifier accepted wrong message")
        check(verify(_rfc_pub, _rfc_sig, b""), "device verifier rejected RFC 8032 vector")

# The device base64-decodes the signature before verifying; a 64-byte
# signature is 88 base64 chars ending in '==' (64 is 1 mod 3). Extract
# the real decoder from the core and run it, so the padding shape the
# release actually publishes is the shape under test.
_b64_fn = re.search(r"bool base64Decode64\(.*?\n\}\n", CORE, re.S)
check(_b64_fn is not None, "base64Decode64 not found in core")
if _b64_fn:
    with tempfile.TemporaryDirectory() as tmp:
        harness = os.path.join(tmp, "b64.cpp")
        with open(harness, "w") as f:
            f.write("#include <cstdint>\n#include <string>\n#include <cstdio>\n")
            f.write(_b64_fn.group(0))
            f.write("""
int main(int argc, char** argv) {
  uint8_t out[64];
  if (!base64Decode64(argv[1], out)) return 1;
  for (int i = 0; i < 64; ++i) std::printf("%02x", out[i]);
  std::printf("\\n");
  return 0;
}
""")
        exe = os.path.join(tmp, "b64")
        r = subprocess.run(["g++", "-O2", "-std=c++20", harness, "-o", exe],
                           capture_output=True, text=True)
        check(r.returncode == 0, f"base64Decode64 host compile failed: {r.stderr[:400]}")
        if r.returncode == 0:
            sig_b64 = _b64.b64encode(sig_bytes).decode()
            check(sig_b64.endswith("=="), "test signature must carry '==' padding")
            rr = subprocess.run([exe, sig_b64], capture_output=True, text=True)
            check(rr.returncode == 0 and rr.stdout.strip() == sig_bytes.hex(),
                  "device base64 decoder rejected/mangled a real '=='-padded signature")
            rr = subprocess.run([exe, sig_b64[:-2] + "A="], capture_output=True, text=True)
            check(rr.returncode != 0, "device base64 decoder accepted single-pad signature")

# --- 10. CrossPlay downloads Muse's update itself ---------------------------
# Neighbour manifest/bin URLs are the muse-gadget-sdk dev-latest direct
# downloads; the versioned asset name is validated against the commit
# before it is appended to the URL, a valid signature is required (not
# merely checked when present), and the signed manifest is staged
# verbatim so apply-time verification still passes.
for url in ("https://github.com/rezhajulio/muse-gadget-sdk/releases/download/dev-latest/manifest-signed.json",
            "https://github.com/rezhajulio/muse-gadget-sdk/releases/download/dev-latest/"):
    check(url in CORE_H, f"missing neighbour direct-download URL {url}")
for needle in ("parseNeighbourReleaseManifest", "fetchNeighbourReleaseManifest",
               "downloadAndStageNeighbourUpdate", "neighbourReleaseAsset",
               '"muse-sticky-dualboot-" + m.shortCommit + ".bin"',
               "manifest.asset != neighbourReleaseAsset(manifest)",
               "verifyManifestSignature(manifest) != SignatureStatus::Valid",
               "kMusePartPath", "kMuseStagedBinPath",
               "neighbourInstalledCommitPrefix",
               "descriptorProjectName != manifest.project",
               "descriptorChip != kChipIdEsp32S3"):
    check(needle in CORE or needle in CORE_H, f"neighbour download missing {needle}")
# Staging a neighbour update goes through the same impl (pending check,
# hashes, descriptor, manifest last) and lands only in the staging folder.
check("downloadAndStageImpl(manifest, std::string(kNeighbourBinBaseUrl) + manifest.asset, kMusePartPath,"
      in CORE, "neighbour staging must reuse the shared verified impl")
# Apply path accepts the versioned release asset in the SD manifest
# (signed fields verbatim) as well as the fixed staged name (rollback /
# Muse-staged), and both map to the one staged path.
check("neighbourAssetMatches(m)" in CORE and "if (neighbourAssetMatches(m)) return kMuseStagedBinPath;" in CORE,
      "versioned neighbour asset must map to the staged path")
# Cancel removes both .part files, still only inside the staging folder.
check("Storage.remove(kMusePartPath)" in CORE, "cancel must remove the Muse .part")
# Menu entry exists only for a Muse neighbour, and opens the neighbour
# target; confirm-before-write: the staged prompt's apply option is the
# only route from a fresh download to runApply.
check("STR_DUALBOOT_UPDATE_MUSE" in SETTINGS
      and "otherName == dualboot_update::kNeighbourProject" in SETTINGS,
      "Update Muse row missing or not gated on a Muse neighbour")
check("DualBootUpdateActivity::Target::Neighbour" in SETTINGS,
      "Update Muse row must open the neighbour target")
check("fetchNeighbourReleaseManifest(available)" in ACT
      and "downloadAndStageNeighbourUpdate" in ACT,
      "activity must fetch/download the neighbour update in neighbour mode")
staged_prompt = ACT[ACT.index("void DualBootUpdateActivity::promptStaged"):
                    ACT.index("void DualBootUpdateActivity::restartIntoNeighbour")]
check("STR_DUALBOOT_APPLY_MUSE" in staged_prompt and "runApply()" in staged_prompt
      and "STR_DUALBOOT_DOWNLOAD_ONLY" in staged_prompt
      and "STR_DUALBOOT_CANCEL_PENDING" in staged_prompt,
      "staged Muse update needs apply/keep/cancel confirmation before write")
# Download confirmation precedes the download in both modes (one prompt).
check(ACT.index("promptDownload()") < ACT.index("runDownload()"),
      "download must be confirmed before it starts")

print(f"{CHECKS} checks, {FAILED} failed")
sys.exit(1 if FAILED else 0)
