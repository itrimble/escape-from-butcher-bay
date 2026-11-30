#!/usr/bin/env python3
"""Capture a short clip from the game's own presented frames.

Arms the Metal frame dump behind a trigger file, waits for real gameplay
(not the loading banner), optionally sends host keys, captures a window,
then assembles the BMP frames into an H.264 MP4.

Example (F4 to the next level, 8 s, 60 fps):
    python3 tools/mac/capture_clip.py --level Pa2_Courtyard --seconds 8 \
        --keys 118 --out capture/switch.mp4

The game must be built with RECOMP_METAL_SNAP_TRIGGER support
(src/metal_present.mm) and started from the project root so it finds
game_files/ and settings.ini.  Nothing is written outside --out, the
temporary capture directory, and the game's own log.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

DEFAULT_APP = "build/EscapeFromButcherBay"
MAP_RE = re.compile(r"\[WARP\] scene ready -> (\S+)", re.IGNORECASE)
FRESH_FPS_RE = re.compile(r"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps")
KEY_GAP = 0.6


def die(message: str) -> None:
    print(f"capture: {message}", file=sys.stderr)
    sys.exit(1)


def which(cmd: str) -> str | None:
    return shutil.which(cmd)


def send_keys(codes: list[int]) -> None:
    """Send key codes to the frontmost app through System Events."""
    osascript = which("osascript")
    if osascript is None:
        die("osascript not found; cannot send keys on this host")
    for code in codes:
        subprocess.run(
            [osascript, "-e",
             f'tell application "System Events" to key code {code}'],
            check=False, capture_output=True,
        )
        time.sleep(KEY_GAP)


def activate(app_name: str) -> None:
    osascript = which("osascript")
    if osascript is None:
        return
    subprocess.run(
        [osascript, "-e",
         f'tell application "System Events" to set frontmost of process "{app_name}" to true'],
        check=False, capture_output=True,
    )


def level_fresh_fps(log: Path, level: str) -> float:
    try:
        text = log.read_text(errors="replace")
    except OSError:
        return 0.0
    maps = list(MAP_RE.finditer(text))
    if not maps or maps[-1].group(1).lower() != level.lower():
        return 0.0
    samples = [float(m.group(1)) for m in FRESH_FPS_RE.finditer(text, maps[-1].end())]
    return samples[-1] if len(samples) >= 2 and all(v > 0 for v in samples[-2:]) else 0.0


def wait_for_gameplay(log: Path, timeout: float, proc: subprocess.Popen, level: str) -> float:
    deadline = time.monotonic() + timeout
    best = 0.0
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            die(f"game exited early (code {proc.returncode}); see {log}")
        best = level_fresh_fps(log, level)
        if best > 0:
            return best
        time.sleep(1.0)
    die(f"requested scene and fresh frames not observed in {timeout:.0f}s; see {log}")


def assemble(frames: Path, out: Path, fps: int) -> None:
    ffmpeg = which("ffmpeg")
    if ffmpeg is None:
        die("ffmpeg not found")
    pattern = str(frames / "snap_%03d.bmp")
    subprocess.run(
        [ffmpeg, "-n", "-loglevel", "error",
         "-framerate", str(fps), "-i", pattern,
         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18",
         "-movflags", "+faststart", str(out)],
        check=True,
    )


def probe(out: Path) -> dict:
    ffprobe = which("ffprobe")
    if ffprobe is None:
        return {}
    result = subprocess.run(
        [ffprobe, "-v", "error", "-select_streams", "v:0",
         "-show_entries", "stream=width,height,r_frame_rate,pix_fmt",
         "-show_entries", "format=duration,size", "-of", "json", str(out)],
        check=False, capture_output=True, text=True,
    )
    try:
        return json.loads(result.stdout)
    except json.JSONDecodeError:
        return {}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--level", required=True, help="package to boot, e.g. Pa2_Courtyard")
    parser.add_argument("--seconds", type=float, default=6.0, help="capture window (default 6)")
    parser.add_argument("--out", default="capture/clip.mp4", help="output MP4")
    parser.add_argument("--app", default=DEFAULT_APP, help=f"game binary (default {DEFAULT_APP})")
    parser.add_argument("--stride", type=int, default=1,
                        help="dump every Nth fresh frame (2 = 30 fps source)")
    parser.add_argument("--fps", type=int, default=60, help="assembly frame rate (default 60)")
    parser.add_argument("--keys", default="", help="comma-separated key codes sent after arming")
    parser.add_argument("--pad", default="",
                        help="comma-separated RECOMP_PAD_LIVE actions, e.g. lup:2500 (walk forward)")
    parser.add_argument("--timeout", type=float, default=240.0, help="gameplay wait, seconds")
    parser.add_argument("--keep-frames", action="store_true", help="keep the BMP frames")
    parser.add_argument("--dry-run", action="store_true", help="print the plan and exit")
    args = parser.parse_args()

    app = Path(args.app).resolve()
    out = Path(args.out).resolve()
    if not app.is_file():
        die(f"game binary not found: {app}")
    if out.exists():
        die(f"output already exists: {out}")
    if args.seconds <= 0 or args.stride < 1 or args.fps < 1:
        die("seconds, stride and fps must be positive")
    if shutil.which("ffmpeg") is None:
        die("ffmpeg not found")

    frames = Path(tempfile.mkdtemp(prefix="efbb-capture-"))
    trigger = frames / "on"
    log = frames / "run.log"
    pad_file = frames / "pad"
    pad_file.write_text("")
    pad_actions = [a.strip() for a in args.pad.split(",") if a.strip()]
    env = dict(os.environ)
    env.update({
        "RECOMP_PRESENT_FPS_LOG": "1",
        "RECOMP_METAL_SNAP_DIR": str(frames),
        "RECOMP_METAL_SNAP_TRIGGER": str(trigger),
        "RECOMP_METAL_SNAP_STRIDE": str(args.stride),
        "RECOMP_PAD_LIVE": str(pad_file),
    })
    keys = [int(k) for k in args.keys.split(",") if k.strip()]

    plan = {
        "app": str(app), "level": args.level, "seconds": args.seconds,
        "stride": args.stride, "fps": args.fps, "keys": keys,
        "pad": pad_actions,
        "out": str(out), "frames": str(frames), "log": str(log),
    }
    print(json.dumps(plan, indent=2))
    if args.dry_run:
        return

    out.parent.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen(
        [str(app), "--level", args.level],
        cwd=Path.cwd(), env=env,
        stdout=log.open("w"), stderr=subprocess.STDOUT,
        start_new_session=True,
    )
    try:
        time.sleep(3.0)
        activate(app.name)
        fps = wait_for_gameplay(log, args.timeout, proc, args.level)
        print(f"capture: requested map presenting fresh frames at {fps:.1f} fps; visual gameplay unverified")
        activate(app.name)
        time.sleep(1.0)
        trigger.write_text("")
        if keys:
            send_keys(keys)
        if pad_actions:
            pad_file.write_text("\n".join(pad_actions) + "\n")
        time.sleep(args.seconds)
    finally:
        trigger.unlink(missing_ok=True)
        try:
            os.killpg(os.getpgid(proc.pid), signal.SIGTERM)
        except ProcessLookupError:
            pass
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait(timeout=5)

    count = len(list(frames.glob("snap_*.bmp")))
    if count < 5:
        die(f"only {count} frames dumped; the window never opened on a fresh present "
            f"(see {log})")
    assemble(frames, out, args.fps)
    info = probe(out)
    print(json.dumps({"frames": count, "out": str(out), "probe": info}, indent=2))
    if not args.keep_frames:
        shutil.rmtree(frames, ignore_errors=True)
    else:
        print(f"capture: frames kept in {frames}")


if __name__ == "__main__":
    main()
