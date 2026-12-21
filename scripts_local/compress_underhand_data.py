#!/usr/bin/env python3
"""Regenerate UnderhandOriginalData.h from data/*.json (raw deflate).

The original game's two JSON files live verbatim in
src/apps_local/underhand/data/ (used with Spoopy Squad's permission,
Mario, 2026-09-24). Embedding them raw cost ~275 KB of flash; raw
deflate (zlib wbits=-15, what InflateReader/uzlib reads) brings that
to ~14 KB. Run after editing either JSON file:

    python3 scripts_local/compress_underhand_data.py
"""

import pathlib
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA = ROOT / "src/apps_local/underhand/data"
OUT = ROOT / "src/apps_local/underhand/UnderhandOriginalData.h"

FILES = [("kGodsJson", "gods.json"), ("kCardsJson", "cards.json")]


def array(name: str, blob: bytes) -> str:
    lines = [f"inline constexpr unsigned char {name}Deflate[] = {{"]
    for i in range(0, len(blob), 16):
        lines.append("    " + ",".join(str(b) for b in blob[i : i + 16]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main() -> None:
    parts = [
        "#pragma once",
        "",
        "// Underhand's cards: the original game's two data files, raw-deflate",
        "// compressed. The verbatim JSON lives in data/gods.json and",
        "// data/cards.json (assets/json/ in its APK, version 1.0, sha1",
        "// 329b9d4e0b62931dff2297d953f7f302aa5305c1, apart from line endings;",
        "// used with Spoopy Squad's permission, Mario, 2026-09-24).",
        "// Regenerate with scripts_local/compress_underhand_data.py.",
        "// inflateOriginalData() (UnderhandOriginalData.cpp) expands one file",
        "// into a caller buffer of exactly the *_SIZE bytes; CardsReader then",
        "// reads it as it would read the file.",
        "",
        "#include <cstddef>",
        "",
        "namespace underhand {",
        "",
    ]
    for name, filename in FILES:
        raw = (DATA / filename).read_bytes()
        comp = zlib.compressobj(9, zlib.DEFLATED, -15)
        blob = comp.compress(raw) + comp.flush()
        parts.append(f"inline constexpr std::size_t {name}Size = {len(raw)};")
        parts.append(array(name, blob))
        parts.append("")
        print(f"{filename}: {len(raw)} -> {len(blob)} bytes")
    parts += [
        "// Expand one embedded file into out[0..outSize). outSize must be the",
        "// matching k*JsonSize. False on any inflate error or size mismatch.",
        "bool inflateOriginalData(const unsigned char* deflate, std::size_t deflateSize, char* out,",
        "                         std::size_t outSize);",
        "",
        "}  // namespace underhand",
        "",
    ]
    OUT.write_text("\n".join(parts))
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
