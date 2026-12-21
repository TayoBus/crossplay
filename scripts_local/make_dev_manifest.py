#!/usr/bin/env python3
"""Write the dev-latest release manifest.json (dual-boot OTA, phase 0).

Schema: OTA-DESIGN.md section 3. The device fetches this from the stable
direct-download URL instead of the GitHub API, validates every field, then
downloads the .bin named here and checks size + SHA-256 before staging it
on SD for the neighbour firmware to write.

Backward compatibility: pre-signing CrossPlay builds (<=4cb1c6d5) reject
a non-null signature outright ("manifest invalid"), so CI also publishes
an unsigned compat copy as manifest.json via --compat-out, while current
firmware fetches the signed manifest from manifest-signed.json and
requires a valid signature. The compat copy is identical except
signature=null; old devices stage it and the neighbour writer accepts
absent signatures during the transition.

Phase 4 signing: when the OTA_SIGNING_KEY environment variable holds a
base64 32-byte Ed25519 seed (GitHub Actions secret, same key in both
repos), `signature` is the base64 Ed25519 signature over the canonical
string shared with both firmwares:
  schema|project|repo|branch|commit|short|built_at|asset|size|sha256|slot|min_table
Without the secret the signature stays null and devices allow + log it;
a present-but-invalid secret fails the build rather than silently
publishing an unsigned manifest.

Data safety: this script only reads the .bin and writes the one manifest
path it is given. It never deletes or overwrites anything else.
"""

import argparse
import base64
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


# --- Ed25519 signing (RFC 8032), pure Python -------------------------------
# Signing one ~200-byte manifest per CI run needs no dependency; the
# `cryptography` package would work too but is not guaranteed in every
# environment this script runs in. Verified against RFC 8032 vectors and
# the device verifier in host-tests/dualbootota.

_Q = 2**255 - 19
_L = 2**252 + 27742317777372353535851937790883648493
_D = (-121665 * pow(121666, _Q - 2, _Q)) % _Q
_I = pow(2, (_Q - 1) // 4, _Q)


def _xrecover(y):
    xx = (y * y - 1) * pow(_D * y * y + 1, _Q - 2, _Q) % _Q
    x = pow(xx, (_Q + 3) // 8, _Q)
    if (x * x - xx) % _Q != 0:
        x = (x * _I) % _Q
    if x % 2 != 0:
        x = _Q - x
    return x


_BY = (4 * pow(5, _Q - 2, _Q)) % _Q
_B = (_xrecover(_BY), _BY)


def _edwards(p, q):
    x1, y1 = p
    x2, y2 = q
    denom = pow(1 + _D * x1 * x2 * y1 * y2, _Q - 2, _Q)
    x3 = (x1 * y2 + x2 * y1) * denom % _Q
    denom = pow(1 - _D * x1 * x2 * y1 * y2, _Q - 2, _Q)
    y3 = (y1 * y2 + x1 * x2) * denom % _Q
    return x3, y3


def _scalarmult(p, e):
    if e == 0:
        return 0, 1
    q = _scalarmult(p, e // 2)
    q = _edwards(q, q)
    if e & 1:
        q = _edwards(q, p)
    return q


def _encode_point(p):
    x, y = p
    bits = [(y >> i) & 1 for i in range(255)] + [x & 1]
    return bytes(sum(bits[i * 8 + j] << j for j in range(8)) for i in range(32))


def ed25519_sign(seed, msg):
    """seed: 32 bytes. Returns (public_key_bytes, signature_bytes)."""
    h = hashlib.sha512(seed).digest()
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    public = _encode_point(_scalarmult(_B, a))
    r = int.from_bytes(hashlib.sha512(h[32:] + msg).digest(), "little") % _L
    r_point = _encode_point(_scalarmult(_B, r))
    k = int.from_bytes(hashlib.sha512(r_point + public + msg).digest(), "little") % _L
    s = (r + k * a) % _L
    return public, r_point + s.to_bytes(32, "little")


def canonical_string(manifest):
    return "|".join([
        str(manifest["schema"]), manifest["project"], manifest["repo"],
        manifest["branch"], manifest["commit"], manifest["short"],
        manifest["built_at"], manifest["asset"], str(manifest["size"]),
        manifest["sha256"], manifest["slot"], manifest["min_table"],
    ])


def sign_manifest(manifest):
    """Returns base64 signature, or None when no secret is configured.

    Raises ValueError when a secret is present but malformed -- publishing
    unsigned by accident is worse than failing the build.
    """
    secret = os.environ.get("OTA_SIGNING_KEY", "").strip()
    if not secret:
        return None
    try:
        seed = base64.b64decode(secret, validate=True)
    except Exception as exc:
        raise ValueError(f"OTA_SIGNING_KEY is not valid base64: {exc}") from exc
    if len(seed) != 32:
        raise ValueError(f"OTA_SIGNING_KEY must decode to a 32-byte seed, got {len(seed)}")
    _, signature = ed25519_sign(seed, canonical_string(manifest).encode("utf-8"))
    return base64.b64encode(signature).decode("ascii")


def fail(msg):
    print(f"make_dev_manifest: {msg}", file=sys.stderr)
    return 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, help="path to the built .bin")
    parser.add_argument("--commit", required=True, help="full 40-hex commit SHA")
    parser.add_argument("--out", required=True, help="signed manifest path to write")
    parser.add_argument("--compat-out", default=None,
                        help="also write an unsigned copy (signature null) for pre-signing firmware")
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
    try:
        manifest["signature"] = sign_manifest(manifest)
    except ValueError as exc:
        return fail(str(exc))
    print("manifest signature: " + ("Ed25519 (OTA_SIGNING_KEY)" if manifest["signature"]
                                    else "none (OTA_SIGNING_KEY not set)"))
    # Write beside the target, then rename, so a half-written manifest is
    # never the file a reader (or the release upload) picks up.
    def write(path, data):
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
            f.write("\n")
        os.replace(tmp, path)

    write(args.out, manifest)
    if args.compat_out:
        compat = dict(manifest, signature=None)
        write(args.compat_out, compat)
        print(f"compat manifest (unsigned, pre-signing firmware): {args.compat_out}")
    print(f"manifest: {args.out} commit={args.commit[:7]} size={size} sha256={digest.hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
