#!/bin/sh
# Builds and runs the CrossInk port core tests. The logic under test is
# freestanding (src/util/CrossInkPortCore.h), so no device stubs are needed.
set -e
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd)
BUILD_DIR="${TMPDIR:-/tmp}/$(basename "${CXX:-c++}")-crossinkports-tests-$(echo "$ROOT" | cksum | cut -d" " -f1)"
mkdir -p "$BUILD_DIR"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I../../src/util -I../../lib/Epub/Epub/hyphenation -I../../lib/GfxRenderer -I../../lib/Epub \
  test_crossinkports.cpp -o "$BUILD_DIR/test_crossinkports"
"$BUILD_DIR/test_crossinkports"
