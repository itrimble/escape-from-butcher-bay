#!/usr/bin/env bash
set -euo pipefail

driver=${1:-wayland}
seconds=${2:-120}
attempts=${3:-1}
if [[ $driver != wayland && $driver != offscreen ]] ||
   [[ ! $seconds =~ ^[1-9][0-9]{0,5}$ || ! $attempts =~ ^[1-9][0-9]{0,2}$ ]] ||
   (( $# > 3 )); then
    printf 'Usage: bash tools/test_display.sh [wayland|offscreen] [seconds] [attempts]\n' >&2
    exit 2
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
if [[ ! -x build/EscapeFromButcherBay || ! -r game_files/default.xbe ]]; then
    printf 'The release build and game_files/default.xbe are required.\n' >&2
    exit 2
fi

if [[ ${RECOMP_REQUIRE_APPLE_GPU:-0} == 1 ]]; then
    probe=$(./build/EscapeFromButcherBay --probe-gpu 2>&1) || {
        printf '%s\n' "$probe" >&2
        exit 1
    }
    printf '%s\n' "$probe"
    if [[ $probe != *"[NV2A GL] offscreen renderer: Apple "* ]]; then
        if [[ ! -c /dev/dri/renderD128 ]]; then
            printf 'Apple GPU required, but /dev/dri/renderD128 is absent. The Codex sandbox hides it and Mesa reports llvmpipe.\n' >&2
        else
            printf 'Apple GPU required. The render node is present, but the probe did not report an Apple renderer.\n' >&2
        fi
        exit 1
    fi
    export RECOMP_NV2A_GL=1 RECOMP_NV2A_FIXED_DEPTH=1
    export RECOMP_NV2A_DEFER_COLOR=1 RECOMP_NV2A_DEFER_VISIBILITY=1
fi

if [[ $driver == wayland ]]; then
    python3 - <<'PY'
import errno
import os
import socket
import sys

display = os.environ.get("WAYLAND_DISPLAY") or "wayland-0"
runtime = os.environ.get("XDG_RUNTIME_DIR")
if not os.path.isabs(display):
    if not runtime:
        sys.exit("XDG_RUNTIME_DIR is unset. Start the test from the Wayland session.")
    display = os.path.join(runtime, display)

try:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
        client.settimeout(2)
        client.connect(display)
except OSError as error:
    if error.errno == errno.EPERM:
        sys.exit(
            f"Wayland socket {display}: {error}. "
            "This process is not allowed to open Unix sockets."
        )
    sys.exit(f"Wayland socket {display}: {error}. Run from a terminal in the desktop session.")
PY
fi

for (( attempt = 1; attempt <= attempts; attempt++ )); do
    budget=$((seconds * attempt))
    run=$(mktemp -d "$PWD/pipeline/display-$driver.XXXXXX")
    mkdir -- "$run/data"
    printf 'Attempt %s/%s (%ss). Log: %s/run.log\n' "$attempt" "$attempts" "$budget" "$run"

    status=0
    env -u WAYLAND_SOCKET -u RECOMP_SAVE_DIR -u RECOMP_WATCHDOG_SECS -u RECOMP_WATCHDOG_TRIGGER \
        XDG_DATA_HOME="$run/data" SDL_VIDEODRIVER="$driver" SDL_AUDIODRIVER=dummy \
        RECOMP_FB_WINDOW=1 RECOMP_HEADLESS=0 RECOMP_PRESENT_FPS_LOG=1 \
        RECOMP_SDL_FRAME_CAPTURE="$run/frame.bmp" \
        timeout --kill-after=5s "${budget}s" \
        stdbuf -oL -eL ./build/EscapeFromButcherBay > "$run/run.log" 2>&1 || status=$?

    if (( status != 0 && status != 124 )); then
        printf 'Game exited with status %s. See %s/run.log\n' "$status" "$run" >&2
        exit "$status"
    fi
    if [[ -s "$run/frame.bmp" ]] && awk '
        /\[FBWIN\] framebuffer window open/ { opened = 1 }
        /\[FBWIN\] guest / && $3 + 0 > 0 && $6 + 0 > 0 { presented = 1 }
        END { exit !(opened && presented) }
    ' "$run/run.log"; then
        if [[ ${RECOMP_REQUIRE_APPLE_GPU:-0} == 1 ]] &&
           ! grep -Fq '[NV2A GL] offscreen renderer: Apple ' "$run/run.log"; then
            printf 'FAIL: the game did not report an Apple GPU renderer. See %s/run.log\n' "$run" >&2
            exit 1
        fi
        printf 'PASS (%s): SDL presented guest frames. Capture: %s/frame.bmp\n' "$driver" "$run"
        exit 0
    fi
    if (( status != 124 )); then
        printf 'FAIL (%s): game exited before display verification.\n' "$driver" >&2
        exit 1
    fi
    printf 'Attempt %s timed out before display verification.\n' "$attempt" >&2
done
printf 'FAIL (%s): no verified guest frame after %s attempt(s).\n' "$driver" "$attempts" >&2
exit 1
