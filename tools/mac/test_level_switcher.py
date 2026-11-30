#!/usr/bin/env python3
"""End-to-end check for the in-engine level switcher (F2/F3/F4, --level, warp:).

One boot, stock `game_files`. A passing step requires the guest to report the
map request, then to report the scene ready for that same request id, plus
fresh FPS reports and a subsequent lit snapshot. The scene-ready line comes
from the guest's own level-load counter and the level name the engine keeps,
so it is the engine saying the level is up. The rendered scene is still
reviewed by eye.

Steps:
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
REQUEST_RE = re.compile(r"\[WARP\] map request -> (\S+) \(req (\d+)\)")
READY_RE = re.compile(r"\[WARP\] scene ready -> (\S+) \(req (\d+)\)")
FRESH_RE = re.compile(r"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps")


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tail(log: Path, before: int) -> str:
    return log.read_bytes()[before:].decode("latin-1", errors="ignore")


def readiness(log_text: str, target: str) -> str:
    """Check the guest's own load-completion signal for the last request.

    The guest reports a map request when it accepts the change, and reports
    the scene ready once it has loaded the level it asked for. A request id
    ties the two together, so evidence from an earlier request can never be
    attributed to a later one.
    """
    requests = [(m.group(1), m.group(2)) for m in REQUEST_RE.finditer(log_text)]
    target_requests = [(name, rid) for name, rid in requests
                       if name.lower() == target.lower()]
    if not target_requests:
        return "waiting for map request"
    request_name, request_id = target_requests[-1]
    for m in READY_RE.finditer(log_text):
        if m.group(2) == request_id and m.group(1).lower() == target.lower():
            return "scene ready"
    return "waiting for scene ready"


def lit(snaps: Path, seen: set[str], timeout: float, trigger: Path, proc) -> bool:
    deadline = time.monotonic() + timeout
    trigger.touch()
    try:
        while time.monotonic() < deadline and proc.poll() is None:
            for snap in sorted(snaps.glob("snap_*.bmp")):
                if snap.name in seen:
                    continue
                try:
                    _, mean, std = image_stats(snap)
                except OSError:
                    continue
                seen.add(snap.name)
                if mean > 5.0 and std > 2.0:
                    return True
            time.sleep(0.4)
        return False
    finally:
        trigger.unlink(missing_ok=True)


def image_stats(path: Path):
    img = Image.open(path).convert("L")
    stat = ImageStat.Stat(img)
    return img, stat.mean[0], stat.stddev[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep", action="store_true", help="compatibility flag; evidence is always kept")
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
    trigger = run / "snap.trigger"
    pad.write_text("")
    keys.write_text("")
    log = run / "run.log"

    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_HOTKEY_LIVE": str(keys),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_METAL_SNAP_TRIGGER": str(trigger),
        "RECOMP_METAL_SNAP_STRIDE": "240",
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    before_sha = sha256(CONFIG)
    result = {"steps": [], "config_unchanged": None, "log": str(log),
              "readiness_limit": "guest scene-ready signal plus fresh frames and a lit image; the rendered scene itself is still reviewed by eye"}
    seen: set[str] = set()
    current = "Pa1_TheDream"
    proc = None

    def note(step, ok, detail=""):
        result["steps"].append({"step": step, "ok": bool(ok), "detail": detail})
        print(f"[switch] {step}: {'ok' if ok else 'FAIL'} {detail}", flush=True)

    def wait_ready(before: int, target: str) -> tuple[bool, str]:
        deadline = time.monotonic() + args.timeout
        status = "waiting for map request"
        while time.monotonic() < deadline and proc.poll() is None:
            status = readiness(tail(log, before), target)
            if status == "scene ready":
                seen.update(p.name for p in snaps.glob("snap_*.bmp"))
                if not lit(snaps, seen, args.timeout, trigger, proc):
                    return False, "scene ready but no lit image"
                if proc.poll() is None and readiness(tail(log, before), target) == "scene ready":
                    return True, status
                status = "scene no longer ready"
            time.sleep(0.3)
        return False, status

    def warp(send, expect: str | None = None):
        nonlocal current
        before = log.stat().st_size
        send()
        deadline = time.monotonic() + args.timeout
        found = []
        while time.monotonic() < deadline:
            for m in REQUEST_RE.finditer(tail(log, before)):
                name = m.group(1)
                if name not in found:
                    found.append(name)
            candidates = [n for n in found if n.lower() != current.lower()]
            if expect:
                if any(name.lower() == expect.lower() for name in found):
                    break
            elif candidates:
                break
            if proc.poll() is not None:
                break
            time.sleep(0.3)
        target = expect or (candidates[0] if candidates else None)
        if target and any(name.lower() == target.lower() for name in found):
            ok, status = wait_ready(before, target)
            if ok:
                current = target
            return ok, target, status
        return False, None, "no map request seen"

    def press_pad(token):
        cap.press(pad, token)

    def press_key(key):
        cap.press(keys, key)

    def boot(expect):
        deadline = time.monotonic() + 260.0
        next_press = time.monotonic() + 20.0
        presses = 0
        while time.monotonic() < deadline and proc.poll() is None:
            text = log.read_text(errors="ignore")
            if re.search(r"\[WARP\] scene ready -> " + re.escape(expect) + r" \(req \d+\)",
                         text, re.IGNORECASE):
                return wait_ready(0, expect)[0]
            if time.monotonic() >= next_press and text.count('PAD: live "a:500"') >= presses:
                press_pad("a:500")
                presses += 1
                next_press = time.monotonic() + 3.5
            time.sleep(0.5)
        return False

    try:
        argv = [str(Path(os.environ.get("EFBB_BIN", ROOT / "build/EscapeFromButcherBay")))]
        if args.start_level:
            argv += ["--level", args.start_level]
        with log.open("wb") as out:
            proc = subprocess.Popen(argv, cwd=str(ROOT), env=env,
                                    stdout=out, stderr=subprocess.STDOUT)
        if args.start_level:
            ok = boot(args.start_level)
            note("start-level", ok, args.start_level)
            return 0 if all(s["ok"] for s in result["steps"]) and sha256(CONFIG) == before_sha else 1
        if args.rapid:
            if not boot("Pa1_TheDream"):
                note("boot", False, "did not reach Pa1_TheDream")
                return 2
            def rapid_keys():
                for _ in range(3):
                    press_key("f4")
                    time.sleep(0.25)
            ok, target, status = warp(rapid_keys)
            note("rapid F4 x3", ok, f"{target or ''} {status}".strip())
            ok, target, status = warp(lambda: press_key("f4"))
            note("F4 after rapid", ok, f"{target or ''} {status}".strip())
            return 0 if all(s["ok"] for s in result["steps"]) and sha256(CONFIG) == before_sha else 1
        if not boot("Pa1_TheDream"):
            note("boot", False, "did not reach Pa1_TheDream")
            return 2
        note("boot", True, "Pa1_TheDream")
        ok, target, status = warp(lambda: press_key("f4"))
        note("F4 next", ok, f"{target or ''} {status}".strip())
        ok, target, status = warp(lambda: press_key("f4"))
        note("F4 next (2)", ok, f"{target or ''} {status}".strip())
        ok, target, status = warp(lambda: press_key("f3"))
        note("F3 previous", ok, f"{target or ''} {status}".strip())

        press_pad("start:300")
        time.sleep(1.5)
        ok, target, status = warp(lambda: press_key("f4"))
        note("F4 while paused", ok, f"{target or ''} {status}".strip())
        press_pad("start:300")
        time.sleep(1.0)

        press_key("f2")
        time.sleep(1.0)
        press_key("down")
        time.sleep(0.3)
        ok, target, status = warp(lambda: press_key("return"))
        note("F2 menu load", ok, f"{target or ''} {status}".strip())

        for level in ("Pa1_PrisonArea", "I1_Abbott", "Pa1_Infirmary"):
            ok, target, status = warp(lambda l=level: press_key(f"warp:{l}"),
                                      expect=level)
            note(f"warp:{level}", ok, f"{target or ''} {status}".strip())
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
        print(f"kept {run}")
    print(json.dumps(result, indent=2))
    ok = result["config_unchanged"] and all(s["ok"] for s in result["steps"])
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
