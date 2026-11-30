#!/usr/bin/env python3
"""Capture matched 4K Metal before/after stills of the hybrid ray-tracing pass.

The title is driven into live `pa1_thedream` courtyard gameplay with a fixed
pad timeline, the camera is left standing still, and then F5 flips Hybrid RT
Shadows on and off while the Metal presenter keeps dumping full-resolution
drawable snapshots (`RECOMP_METAL_SNAP_DIR`). Because only the RT shadow
composite changes between adjacent snapshots, a before/after pair shows the
pass in isolation instead of comparing two different camera positions.

F5 is a host hotkey, so it is delivered with System Events after the game
window is made frontmost; the run therefore needs Accessibility permission for
the invoking terminal.

Usage:
    tools/mac/capture_rt_showcase.py --tag courtyard
    tools/mac/capture_rt_showcase.py --tag hdr --env RECOMP_HDR_DISPLAY=1
"""
import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BIN = Path(os.environ.get("EFBB_BIN", "/tmp/efbb-mac-build/EscapeFromButcherBay"))
SAVES = Path(os.environ.get("EFBB_SAVE_SOURCE", ROOT / "pipeline/fps60-saves/data"))
LEVEL_MARKER = r"pa1_thedream_Server\.XDF"


def server_package_open_end(log_text: str, level: str) -> int | None:
    """Locate a successful target package open; it is not load completion."""
    pattern = (r"(?im)^\s*\[FILE\]\s+[^\r\n]*[\\/]" + re.escape(level) +
               r"_Server\.XDF\s+\(disp\s+1\s+opts\s+0x[0-9a-f]+\s+from\s+"
               r"0x[0-9a-f]+\)\s+->\s+0x00000000\s*$")
    match = re.search(pattern, log_text)
    return match.end() if match else None


def press(pad: Path, token: str) -> None:
    with pad.open("a") as f:
        f.write(token + "\n")


def confirm_ab_capture(record: dict, snaps: Path) -> None:
    """Fresh FPS before a capture is not proof the capture produced a pair."""
    if not record.get("capture_ready"):
        return
    from PIL import Image
    for off in snaps.glob("snap_*_rt_off.bmp"):
        on = off.with_name(off.name.replace("_rt_off.bmp", "_rt_on.bmp"))
        try:
            with Image.open(off) as a, Image.open(on) as b:
                a.load()
                b.load()
                if a.size == b.size and a.width > 0 and a.height > 0:
                    return
        except OSError:
            continue
    record["capture_ready"] = False
    record["note"] = "no readable A/B frames after readiness"


def clone_saves(dst: Path) -> None:
    """APFS clone: independent on write, no multi-gigabyte copy."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    if subprocess.run(["/bin/cp", "-c", "-R", str(SAVES), str(dst)],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
        shutil.copytree(SAVES, dst)


def osa(script: str) -> None:
    subprocess.run(["osascript", "-e", script], check=False,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def send_key(pid: int, keycode: int, process: str) -> None:
    """Focus the game window, then post a key so SDL sees a key window."""
    osa(f'tell application "System Events" to set frontmost of process "{process}" to true')
    time.sleep(0.35)
    osa(f'tell application "System Events" to tell process "{process}" to key code {keycode}')


def drive_to_courtyard(log: Path, proc, pad: Path, t0: float) -> bool:
    """Reach live gameplay without ever opening the pause menu.

    The title fades from its intro movie into the main menu at an unpredictable
    time (29-60 s depending on shader/cache warmth). Rather than time a menu
    sequence, press A on a slow cadence: during the movie it skips, at the menu
    it picks the default New Game entry, and during the level intro it advances
    dialogue. Start is deliberately never sent once the title is up, because on
    a slow boot it lands in-game and opens the pause menu instead.
    """
    deadline = time.monotonic() + 200.0
    while time.monotonic() - t0 < 20.0:
        if proc.poll() is not None:
            return False
        time.sleep(0.5)

    reached = False
    while time.monotonic() < deadline and proc.poll() is None:
        if log.exists() and re.search(LEVEL_MARKER, log.read_text(errors="ignore"),
                                      re.IGNORECASE):
            reached = True
            break
        press(pad, "a:500")
        time.sleep(3.5)

    if not reached:
        return False

    print(f"[rt] reached pa1_thedream at t={time.monotonic() - t0:.1f}s", flush=True)
    time.sleep(4.0)
    press(pad, "a:500")               # advance the arrival dialogue
    time.sleep(3.0)
    press(pad, "a:500")
    time.sleep(2.0)
    press(pad, "lup:1200")            # walk in, then stand still
    time.sleep(2.5)
    return True


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tag", default="courtyard")
    ap.add_argument("--hold", type=float, default=9.0,
                    help="seconds each RT state is held between flips")
    ap.add_argument("--flips", type=int, default=3,
                    help="number of F5 flips; each produces one before/after pair")
    ap.add_argument("--boot-timeout", type=float, default=300.0)
    ap.add_argument("--pre-key", type=int, action="append", default=[],
                    metavar="KEYCODE",
                    help="host keycode pressed once after arriving (96=F5, 100=F8)")
    ap.add_argument("--pad-after", action="append", default=[], metavar="TOKEN",
                    help="RECOMP_PAD_LIVE token sent after arriving (e.g. rthumb:200)")
    ap.add_argument("--tail", type=float, default=0.0,
                    help="extra seconds to observe after the pad steps")
    ap.add_argument("--pad-wait", type=float, default=2.0,
                    help="seconds between --pad-after injections")
    ap.add_argument("--fx-ab", action="store_true",
                    help="also dump same-frame MetalFX/CAS A/B images")
    ap.add_argument("--fx-trigger", action="store_true",
                    help="only start FX A/B dumps after arriving (writes run/fx.trigger)")
    ap.add_argument("--env", action="append", default=[], metavar="KEY=VAL")
    args = ap.parse_args()

    ts = time.strftime("%Y%m%d-%H%M%S")
    run = Path(f"/tmp/efbb-rt-{args.tag}-{ts}")
    if run.exists():
        shutil.rmtree(run)
    run.mkdir(parents=True)
    snaps = run / "snaps"
    snaps.mkdir()
    data = run / "data"
    clone_saves(data)

    pad = run / "pad"
    pad.write_text("")
    log = run / "run.log"

    settings_path = ROOT / "settings.ini"
    settings_backup = run / "settings.ini.bak"
    if settings_path.exists():
        shutil.copy2(settings_path, settings_backup)

    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_TARGET_4K": "1",
        "RECOMP_HYBRID_RT": "1",
        "RECOMP_HDR_DISPLAY": "0",
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    if args.fx_ab:
        env["RECOMP_METAL_SNAP_FX_AB"] = "1"
    if args.fx_trigger:
        env["RECOMP_METAL_SNAP_FX_TRIGGER"] = str(run / "fx.trigger")
    for item in args.env:
        if "=" in item:
            key, value = item.split("=", 1)
            env[key] = value

    process = BIN.name
    print(f"[rt] {BIN} -> {run}", flush=True)
    with log.open("wb") as out:
        proc = subprocess.Popen([str(BIN)], cwd=str(ROOT), env=env,
                                stdout=out, stderr=subprocess.STDOUT)
    t0 = time.monotonic()
    wall0 = time.time()
    events = []
    try:
        if not drive_to_courtyard(log, proc, pad, t0):
            print(f"[rt] FAILED to reach gameplay (exit {proc.poll()})", flush=True)
            return 2

        # Give the toast-free first window a moment, then flip RT while the
        # camera is static. Each flip is bracketed by a full toast lifetime.
        time.sleep(3.0)
        if args.fx_trigger:
            (run / "fx.trigger").touch()
            events.append({"t": round(time.monotonic() - t0, 2), "event": "fx_trigger"})
        for key in args.pre_key:
            send_key(proc.pid, key, process)
            events.append({"t": round(time.monotonic() - t0, 2), "event": f"prekey_{key}"})
            time.sleep(1.5)
        for token in args.pad_after:
            press(pad, token)
            events.append({"t": round(time.monotonic() - t0, 2), "event": f"pad_{token}"})
            print(f"[rt] pad {token} at t={time.monotonic() - t0:.1f}s", flush=True)
            time.sleep(args.pad_wait)
        time.sleep(2.0 + args.tail)
        events.append({"t": round(time.monotonic() - t0, 2), "event": "capture_start"})
        for i in range(args.flips):
            send_key(proc.pid, 96, process)
            events.append({"t": round(time.monotonic() - t0, 2), "event": f"f5_{i + 1}"})
            print(f"[rt] F5 #{i + 1} at t={time.monotonic() - t0:.1f}s", flush=True)
            time.sleep(args.hold)
        events.append({"t": round(time.monotonic() - t0, 2), "event": "capture_end"})
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=6)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        if settings_backup.exists():
            shutil.copy2(settings_backup, settings_path)
        shutil.copy2(log, ROOT / f"pipeline/rt-showcase-{args.tag}-{ts}.log")

    shots = []
    for f in sorted(snaps.glob("snap_*.bmp")):
        shots.append({"file": f.name, "t": round(f.stat().st_mtime - wall0, 2)})
    report = {"tag": args.tag, "run": str(run), "events": events, "shots": shots,
              "env": {k: v for k, v in env.items() if k.startswith("RECOMP_")}}
    (run / "capture.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"[rt] {len(shots)} snapshots, events: {events}", flush=True)
    print(f"[rt] run dir: {run}", flush=True)
    return 0 if len(shots) >= 2 * (args.flips + 1) else 2


if __name__ == "__main__":
    sys.exit(main())
