#!/bin/bash
# Dual-boot OTA phase 0+1: manifest schema, fork-only URLs, staging
# confined to /.dualboot-ota/ (no data loss), stock guard untouched.
#
#   host-tests/dualbootota/run.sh
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE/../.." || exit 1
exec python3 host-tests/dualbootota/test_dualbootota.py
