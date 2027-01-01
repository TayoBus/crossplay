#!/bin/sh
# Builds and runs the 2048 rules tests. No device and no PlatformIO:
# Game2048Core and Game2048Flow are freestanding C++17.
#
#   host-tests/game2048/run.sh
set -e
cd "$(dirname "$0")"
BUILD_DIR="${TMPDIR:-/tmp}/$(basename "${CXX:-c++}")-game2048-tests-$(cd ../.. && pwd | cksum | cut -d" " -f1)"
mkdir -p "$BUILD_DIR"
SRC=../../src/apps_local/game2048
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -O2 -I$SRC \
  test_game2048.cpp -o "$BUILD_DIR/test_game2048"
"$BUILD_DIR/test_game2048"
