#!/usr/bin/env python3
"""Dual-boot OTA phase 0+1 invariants that compiling cannot prove.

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
for url in ("https://github.com/TayoBus/crossplay/releases/download/dev-latest/manifest.json",
            "https://github.com/TayoBus/crossplay/releases/download/dev-latest/crossplay-sticky-dev.bin"):
    check(url in CORE_H, f"missing direct-download URL {url}")
for forbidden in ("ma-r-s", "crosspoint-reader", "api.github.com", "releases/latest"):
    check(forbidden not in CORE and forbidden not in ACT,
          f"dual-boot update must not reference {forbidden}")

# --- 3. Manifest validation is exact-identity -------------------------------
for needle in ('m.project != "Crossplay"', 'm.repo != "TayoBus/crossplay"',
               'm.asset != "crossplay-sticky-dev.bin"', 'm.slot != "app0"',
               'm.minTable != "v3"', "isLowerHex(m.commit, 40)", "isLowerHex(m.sha256, 64)"):
    check(needle in CORE, f"manifest validation missing {needle}")

# --- 4. Staging is confined to /.dualboot-ota/ (no data loss) ---------------
# Every Storage.remove/writeFile/replaceFile/ensureDirectoryExists target in
# the core must be one of the staging constants (or the whitelisted cancel
# path built from kStagingDir). A new call site with any other target fails.
allowed = {"kPartPath", "kTmpManifestPath", "kSdManifestPath", "kStagedBinPath",
           "kStagingDir", "binPath.c_str()"}
for fn in ("remove", "writeFile", "ensureDirectoryExists", "rmdir", "removeDir"):
    for target in re.findall(rf"Storage\.{fn}\((\w+(?:\.c_str\(\))?)", CORE):
        check(target.strip() in allowed, f"Storage.{fn} target outside staging whitelist: {target}")
for fn in ("replaceFile", "openFileForWrite"):
    # replaceFile(tmp, dest) / openFileForWrite(module, path, file): every
    # path argument must be whitelisted (module names are quoted literals).
    for args in re.findall(rf"Storage\.{fn}\(([^)]+)\)", CORE):
        for target in (a.strip() for a in args.split(",")):
            if target.startswith('"') or target == "file":
                continue
            check(target in allowed, f"Storage.{fn} target outside staging whitelist: {target}")
check("rollback" not in CORE.replace("rollback/ archives", "").replace("rollback/ is never touched", "")
      .replace("rollback purposes", ""),
      "core must never operate on rollback/")
for forbidden in ("esp_partition_erase", "nvs_erase", "muse_nvs", ".format(", "removeDir"):
    check(forbidden not in CORE and forbidden not in ACT,
          f"dual-boot staging must not reference {forbidden}")
# Verify-before-stage ordering: hash checks precede the rename into place,
# and the SD manifest is written only after the rename.
check(CORE.index("sha256 mismatch on download") < CORE.index("replaceFile(kPartPath, kStagedBinPath)"),
      "streaming hash must be verified before rename")
check(CORE.index("hashStoredFile(kPartPath") < CORE.index("replaceFile(kPartPath, kStagedBinPath)"),
      "stored-bytes hash must be verified before rename")
check(CORE.index("replaceFile(kPartPath, kStagedBinPath)") < CORE.index("writeSdManifest(manifest)"),
      "SD manifest (state=staged) must be written after the rename")
for needle in ('doc["state"] = "staged"', 'doc["staged_by"] = "Crossplay"',
               'doc["attempts"] = 0', 'doc["previous_commit"] = runningCommit()'):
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

print(f"{CHECKS} checks, {FAILED} failed")
sys.exit(1 if FAILED else 0)
