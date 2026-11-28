#!/usr/bin/env python3
"""End-to-end check for the in-engine level switcher (F2/F3/F4, --level, warp:).

One boot, stock `game_files`:
  1. drive to Pa1_TheDream
  2. F4  -> next level loads and presents
  3. F4  -> second consecutive warp
  4. F3  -> previous level
  5. pause menu (pad Start), then F4 -> must still warp
  6. F2 menu, Down, Return -> must load the highlighted level and close
  7. warp:<name> for Pa1_PrisonArea, I1_Abbott, Pa1_Infirmary
  8. config hash unchanged

Usage:
    tools/mac/test_level_switcher.py [--keep]
"""
import argparse
import hashlib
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
sys.path.insert(0, str(ROOT / "tools/mac"))
import capture_rt_showcase as cap  # noqa: E402
from PIL import Image, ImageStat  # noqa: E402

CONFIG = ROOT / "game_files/Config_Xbox_1.mpp"
XDF_RE = re.compile(r"([A-Za-z0-9_]+)_Server\.XDF")


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tail(log: Path, before: int) -> str:
    return log.read_bytes()[before:].decode("latin-1", errors="ignore")


def lit(snaps: Path, seen: set[str], timeout: float) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        for snap in sorted(snaps.glob("snap_*.bmp")):
            if snap.name in seen:
                continue
            seen.add(snap.name)
            try:
                _, mean, std = image_stats(snap)
            except OSError:
                continue
            if mean > 5.0 and std > 2.0:
                return True
        time.sleep(0.4)
    return False


def image_stats(path: Path):
    img = Image.open(path).convert("L")
    stat = ImageStat.Stat(img)
    return img, stat.mean[0], stat.stddev[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--timeout", type=float, default=45.0)
    ap.add_argument("--rapid", action="store_true",
                    help="mash F4 three times, then check one more warp works")
    ap.add_argument("--start-level", default=None,
                    help="launch with --level NAME and check the auto-warp")
    args = ap.parse_args()

    stamp = time.strftime("%Y%m%d-%H%M%S")
    run = Path(f"/tmp/efbb-switch-{stamp}")
    run.mkdir(parents=True)
    data = run / "data"
    cap.clone_saves(data)
    snaps = run / "snaps"
    snaps.mkdir()
    pad, keys = run / "pad", run / "hotkeys"
    pad.write_text("")
    keys.write_text("")
    log = run / "run.log"

    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_HOTKEY_LIVE": str(keys),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    before_sha = sha256(CONFIG)
    result = {"steps": [], "config_unchanged": None, "log": str(log)}
    seen: set[str] = set()
    current = "Pa1_TheDream"
    proc = None
    t0 = time.monotonic()

    def note(step, ok, detail=""):
        result["steps"].append({"step": step, "ok": bool(ok), "detail": detail})
        print(f"[switch] {step}: {'ok' if ok else 'FAIL'} {detail}", flush=True)

    def warp(send, expect: str | None = None, settle: bool = True):
        nonlocal current
        before = log.stat().st_size
        send()
        deadline = time.monotonic() + args.timeout
        found = []
        while time.monotonic() < deadline:
            for name in XDF_RE.findall(tail(log, before)):
                if name not in found:
                    found.append(name)
            candidates = [n for n in found if n != current]
            if expect:
                if expect in found:
                    break
            elif candidates:
                break
            if proc.poll() is not None:
                break
            time.sleep(0.3)
        target = expect or (candidates[0] if candidates else None)
        if target and (target in found):
            current = target
            ok = True
            if settle:
                ok = lit(snaps, seen, args.timeout)
            return ok, target, found
        return False, None, found

    def press_pad(token):
        cap.press(pad, token)

    def press_key(key):
        cap.press(keys, key)

    try:
        argv = [str(cap.BIN)]
        if args.start_level:
            argv += ["--level", args.start_level]
        with log.open("wb") as out:
            proc = subprocess.Popen(argv, cwd=str(ROOT), env=env,
                                    stdout=out, stderr=subprocess.STDOUT)
        if args.start_level:
            marker = re.escape(args.start_level) + r"_Server\.XDF"
            deadline = time.monotonic() + 90.0
            while time.monotonic() < deadline:
                if re.search(marker, log.read_text(errors="ignore"), re.I):
                    break
                if proc.poll() is not None:
                    break
                time.sleep(0.5)
            ok = lit(snaps, seen, 20.0)
            note("start-level", ok, args.start_level)
            return 0 if ok else 1
        if args.rapid:
            if not cap.drive_to_courtyard(log, proc, pad, t0):
                note("boot", False, "did not reach Pa1_TheDream")
                return 2
            for _ in range(3):
                press_key("f4")
                time.sleep(0.25)
            ok, target, _ = warp(lambda: None)
            note("rapid F4 x3", ok, target or "")
            ok, target, _ = warp(lambda: press_key("f4"))
            note("F4 after rapid", ok, target or "")
            return 0 if ok else 1
        if not cap.drive_to_courtyard(log, proc, pad, t0):
            note("boot", False, "did not reach Pa1_TheDream")
            return 2
        note("boot", True, "Pa1_TheDream")
        lit(snaps, seen, 10.0)

        ok, target, _ = warp(lambda: press_key("f4"))
        note("F4 next", ok, target or "")
        ok, target, _ = warp(lambda: press_key("f4"))
        note("F4 next (2)", ok, target or "")
        ok, target, _ = warp(lambda: press_key("f3"))
        note("F3 previous", ok, target or "")

        press_pad("start:300")
        time.sleep(1.5)
        ok, target, _ = warp(lambda: press_key("f4"))
        note("F4 while paused", ok, target or "")
        press_pad("start:300")
        time.sleep(1.0)

        press_key("f2")
        time.sleep(1.0)
        press_key("down")
        time.sleep(0.3)
        ok, target, _ = warp(lambda: press_key("return"))
        note("F2 menu load", ok, target or "")

        for level in ("Pa1_PrisonArea", "I1_Abbott", "Pa1_Infirmary"):
            ok, target, found = warp(lambda l=level: press_key(f"warp:{l}"),
                                     expect=level)
            note(f"warp:{level}", ok, target or ",".join(found))
    finally:
        if proc is not None and proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=6)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        result["config_unchanged"] = sha256(CONFIG) == before_sha
        result["fps_log"] = [float(v) for v in
                             re.findall(r"presented ([\d.]+) fps",
                                        log.read_text(errors="ignore"))][-8:]
    (run / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    if args.keep:
        print(f"kept {run}")
    else:
        shutil.rmtree(run, ignore_errors=True)
    ok = result["config_unchanged"] and all(s["ok"] for s in result["steps"])
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
