#!/usr/bin/env python3
"""Write the dev-latest release manifest.json (dual-boot OTA, phase 0).

Schema: OTA-DESIGN.md section 3. The device fetches this from the stable
direct-download URL instead of the GitHub API, validates every field, then
downloads the .bin named here and checks size + SHA-256 before staging it
on SD for the neighbour firmware to write. `signature` stays null until
phase 4 (Ed25519 manifest signing).

Data safety: this script only reads the .bin and writes the one manifest
path it is given. It never deletes or overwrites anything else.
"""

import argparse
import datetime
import hashlib
import json
import os
import re
import sys

PROJECT = "Crossplay"  # descriptor project_name, exact (set_app_project_name.py)
REPO = "TayoBus/crossplay"
BRANCH = "dev"
ASSET = "crossplay-sticky-dev.bin"
SLOT = "app0"
MIN_TABLE = "v3"


def fail(msg):
    print(f"make_dev_manifest: {msg}", file=sys.stderr)
    return 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, help="path to the built .bin")
    parser.add_argument("--commit", required=True, help="full 40-hex commit SHA")
    parser.add_argument("--out", required=True, help="manifest.json path to write")
    parser.add_argument(
        "--built-at",
        default=None,
        help="ISO-8601 UTC build time (default: now, e.g. 2026-12-21T03:36:00Z)",
    )
    args = parser.parse_args()

    if not re.fullmatch(r"[0-9a-f]{40}", args.commit):
        return fail(f"commit must be a full lowercase 40-hex SHA, got {args.commit!r}")
    if os.path.basename(args.bin) != ASSET:
        return fail(f"bin must be named {ASSET}, got {args.bin!r}")
    if not os.path.isfile(args.bin):
        return fail(f"bin not found: {args.bin}")

    built_at = args.built_at or datetime.datetime.now(datetime.timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%SZ"
    )
    if not re.fullmatch(r"\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z", built_at):
        return fail(f"built-at must be YYYY-MM-DDTHH:MM:SSZ, got {built_at!r}")

    digest = hashlib.sha256()
    size = 0
    with open(args.bin, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(chunk)
            size += len(chunk)
    if size == 0:
        return fail("bin is empty")

    manifest = {
        "schema": 1,
        "project": PROJECT,
        "repo": REPO,
        "branch": BRANCH,
        "commit": args.commit,
        "short": args.commit[:7],
        "built_at": built_at,
        "asset": ASSET,
        "size": size,
        "sha256": digest.hexdigest(),
        "slot": SLOT,
        "min_table": MIN_TABLE,
        "signature": None,
    }
    # Write beside the target, then rename, so a half-written manifest is
    # never the file a reader (or the release upload) picks up.
    tmp = args.out + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    os.replace(tmp, args.out)
    print(f"manifest: {args.out} commit={args.commit[:7]} size={size} sha256={digest.hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
