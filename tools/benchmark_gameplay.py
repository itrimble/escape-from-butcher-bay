#!/usr/bin/env python3
"""Measure guest and SDL frame rates during manually selected gameplay."""

import os
from pathlib import Path
import re
import select
import statistics
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]
GAME = ROOT / "build/EscapeFromButcherBay"
APPLE = "[NV2A GL] offscreen renderer: Apple "
FPS = re.compile(r"\[FBWIN\] guest (\d+\.\d+) fps, SDL (\d+\.\d+) fps")
SAMPLES = 30


def measure(game, log):
    print("Reach controllable gameplay, then press Enter here and continue playing.",
          flush=True)
    ready_deadline = time.monotonic() + 600
    while game.poll() is None and time.monotonic() < ready_deadline:
        if select.select([sys.stdin], [], [], 1)[0]:
            if not sys.stdin.readline():
                return "Input closed before gameplay was marked."
            break
    else:
        return "The game exited or gameplay was not marked within ten minutes."

    with log.open() as stream:
        if APPLE not in stream.read():
            return "The running game did not report the Apple GPU."
        stream.seek(0, os.SEEK_END)
        print("Measuring 30 gameplay samples. Return focus to the game.", flush=True)
        deadline = time.monotonic() + 45
        samples = []
        # Discard the first interval because it started before the marker.
        discard = True
        while len(samples) < SAMPLES and time.monotonic() < deadline:
            position = stream.tell()
            line = stream.readline()
            if not line.endswith("\n"):
                stream.seek(position)
                if game.poll() is not None:
                    break
                time.sleep(0.1)
                continue
            match = FPS.search(line)
            if match:
                if discard:
                    discard = False
                else:
                    samples.append(tuple(map(float, match.groups())))

    if len(samples) != SAMPLES:
        return f"Collected only {len(samples)} of {SAMPLES} gameplay samples."
    for name, rates in zip(("Guest", "SDL"), zip(*samples)):
        print(f"{name}: mean {statistics.mean(rates):.2f} FPS, "
              f"slowest sample {min(rates):.2f} FPS")
    if min(min(frame_rates) for frame_rates in samples) < 59.5:
        return "Below nominal 60 FPS. Every guest and SDL sample must reach 59.5 FPS."
    print("PASS: sustained nominal 60 FPS for the marked gameplay interval.")
    return None


def main():
    probe = subprocess.run([GAME, "--probe-gpu"], cwd=ROOT, text=True,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=10)
    print(probe.stdout, end="")
    if probe.returncode != 0 or APPLE not in probe.stdout:
        if not Path("/dev/dri/renderD128").exists():
            return ("Apple GPU required, but /dev/dri/renderD128 is absent. "
                    "The Codex bubblewrap sandbox hides that Asahi render node "
                    "and Mesa reports llvmpipe. Run bash tools/test_apple_gpu.sh "
                    "outside that sandbox.")
        return ("Apple GPU required. The DRM render node is present, but the "
                "GLES probe did not report an Apple renderer.")

    run = Path(tempfile.mkdtemp(prefix="gameplay-fps.", dir=ROOT / "pipeline"))
    log = run / "run.log"
    print(f"Game log: {log}", flush=True)
    env = os.environ.copy()
    for name in ("RECOMP_WATCHDOG_SECS", "RECOMP_WATCHDOG_TRIGGER"):
        env.pop(name, None)
    env.update(SDL_VIDEODRIVER="wayland", RECOMP_FB_WINDOW="1",
               RECOMP_HEADLESS="0", RECOMP_PRESENT_FPS_LOG="1", RECOMP_NV2A_GL="1",
               RECOMP_NV2A_FIXED_DEPTH="1", RECOMP_NV2A_DEFER_COLOR="1",
               RECOMP_NV2A_DEFER_VISIBILITY="1")
    with log.open("wb") as output:
        game = subprocess.Popen([GAME], cwd=ROOT, env=env,
                                stdout=output, stderr=subprocess.STDOUT)
        try:
            return measure(game, log)
        finally:
            if game.poll() is None:
                game.terminate()
                try:
                    game.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    game.kill()
                    game.wait()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, subprocess.TimeoutExpired) as exc:
        sys.exit(str(exc))
