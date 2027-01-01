#!/bin/sh
# Builds and runs the Sloppy Clock tests, then holds the sleep-mode wiring to
# its contract. SloppyClockCore is freestanding C++17, so the strokes, jitter
# and layout run here with no renderer.
#
#   host-tests/sloppyclock/run.sh
#
# The second half is a source check: the mode's saved value is a promise to
# every device that already stored a sleep screen, so SLOPPY_CLOCK_SLEEP must
# stay appended after POSTER_SLEEP (15) at 16, the settings list must label
# it, both compiled languages must name it, and the Wallpapers mirror must
# carry it (WallpapersActivity.cpp static_asserts the values themselves).
set -e
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd)
# Keyed to this checkout, not just the suite name, so two worktrees cannot run
# one another's binary and report a green suite whose source is not present.
BUILD_DIR="${TMPDIR:-/tmp}/$(basename "${CXX:-c++}")-sloppyclock-tests-$(echo "$ROOT" | cksum | cut -d" " -f1)"
mkdir -p "$BUILD_DIR"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -O2 test_sloppyclock.cpp -o "$BUILD_DIR/test_sloppyclock"
"$BUILD_DIR/test_sloppyclock"

cd "$ROOT"
python3 - <<'PY'
import re
import sys

checks = 0
failed = 0


def check(ok, what):
    global checks, failed
    checks += 1
    if not ok:
        failed += 1
        print("FAIL sloppyclock-wiring  " + what)


settings = open("src/CrossPointSettings.h").read()
poster = settings.find("POSTER_SLEEP = 15")
sloppy = settings.find("SLOPPY_CLOCK_SLEEP = 16")
count = settings.find("SLEEP_SCREEN_MODE_COUNT", sloppy if sloppy >= 0 else 0)
check(poster >= 0 and sloppy > poster, "SLOPPY_CLOCK_SLEEP = 16 sits after POSTER_SLEEP = 15")
check(count > sloppy, "SLEEP_SCREEN_MODE_COUNT follows SLOPPY_CLOCK_SLEEP")
check(not re.search(r"sleepScreen = SLOPPY_CLOCK_SLEEP", settings), "the default sleep screen is unchanged")

settings_list = open("src/SettingsList.cpp").read()
check("values[CrossPointSettings::SLOPPY_CLOCK_SLEEP] = StrId::STR_SLEEP_SLOPPY_CLOCK;" in settings_list,
      "SettingsList labels the mode")

# The picker is OptionPopup, which silently truncates its list at
# MAX_OPTIONS: at 16 the 17th mode (Sloppy Clock) never appeared on device
# even though SettingsList labelled it. The cap must cover every mode.
popup = open("src/components/OptionPopup.h").read()
cap = re.search(r"MAX_OPTIONS = (\d+)", popup)
check(cap is not None and int(cap.group(1)) >= 17,
      "OptionPopup MAX_OPTIONS covers all 17 sleep modes incl. Sloppy Clock at index 16")

for yaml in ("lib/I18n/translations/english.yaml", "lib/I18n/translations/indonesia.yaml"):
    check(re.search(r"^STR_SLEEP_SLOPPY_CLOCK: ", open(yaml).read(), re.M) is not None,
          yaml + " names the mode")

core = open("src/apps_local/wallpapers/WallpapersCore.h").read()
check("kSleepSloppyClock = 16" in core and "kSleepModeCount = 17" in core,
      "the Wallpapers mirror carries the mode at 16 of 17")
check('"Sloppy Clock"' in open("src/apps_local/wallpapers/WallpapersCore.cpp").read(),
      "the Wallpapers picker can name the mode")
check("kSleepSloppyClock == CrossPointSettings::SLEEP_SCREEN_MODE::SLOPPY_CLOCK_SLEEP"
      in open("src/apps_local/wallpapers/WallpapersActivity.cpp").read(),
      "the mirror is static_asserted against the real enum")

sleep = open("src/activities/boot_sleep/SleepActivity.cpp").read()
check("case (CrossPointSettings::SLEEP_SCREEN_MODE::SLOPPY_CLOCK_SLEEP):" in sleep
      and "renderSloppyClockSleepScreen()" in sleep,
      "SleepActivity renders the mode")

print("%s  sloppyclock-wiring: %d checks, %d failed" % ("FAIL" if failed else "ok  ", checks, failed))
sys.exit(1 if failed else 0)
PY
