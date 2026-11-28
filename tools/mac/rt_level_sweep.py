#!/usr/bin/env python3
"""Capture the ray-traced shadow A/B pair on the levels the warp opened up.

Every boot uses a throwaway `game_files` overlay with one binding changed to
`changemap "<level>", 0`; the shared `game_files/Config_Xbox_1.mpp` is never
written, so a session working on the warp path is not disturbed.

The presenter dumps, for the same presented frame, the pre-scale image with
the RT term bypassed (`*_rt_off.bmp`) and the normal composite
(`*_rt_on.bmp`), plus the R8 visibility mask. This walks all of them and keeps
the frame with the largest ray-traced contribution.

Usage:
    tools/mac/rt_level_sweep.py --levels Pa2_Diner Pa3_RecArea
    tools/mac/rt_level_sweep.py --all --skip Pa2_Intro Pa2_Rail ...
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
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools/mac"))
import capture_rt_showcase as cap  # noqa: E402
import warp_hotkeys as wh  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402
import numpy as np  # noqa: E402

XDF_DIR = ROOT / "game_files/Content/XDF"
OUT_JSON = ROOT / "pipeline/rt-levels.json"
OUT_DIR = ROOT / "pipeline/rt-levels"
KNOWN_BAD = {"Pa2_Intro", "Pa2_PrisonExit", "Pa2_Rail", "Pa3_Intro",
             "I1_Abbott", "Pa1_Infirmary"}


def levels() -> list[str]:
    return sorted(p.name[:-len("_Server.XDF")] for p in XDF_DIR.glob("*_Server.XDF"))


def env_for(root: Path, data: Path, snaps: Path) -> dict:
    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(root / "pad"),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_METAL_SNAP_RT_AB": "1",
        "RECOMP_METAL_SNAP_MASK": "1",
        "RECOMP_HYBRID_RT": "1",
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    return env


def other_instance() -> bool:
    out = subprocess.run(["pgrep", "-f", "EscapeFromButcherBay"],
                         capture_output=True).stdout
    return bool(out.strip())


def wait_idle(limit: float = 900.0) -> bool:
    """Do not start a boot while another session has the title up."""
    start = time.monotonic()
    while other_instance():
        if time.monotonic() - start > limit:
            return False
        time.sleep(5.0)
    return True


def tail(log: Path, before: int) -> str:
    return log.read_bytes()[before:].decode("latin-1", errors="ignore")


def capture(level: str, timeout: float) -> dict:
    ts = time.strftime("%Y%m%d-%H%M%S")
    run = Path(f"/tmp/efbb-rt-level-{level}-{ts}")
    shutil.rmtree(run, ignore_errors=True)
    run.mkdir(parents=True)
    snaps = run / "snaps"
    snaps.mkdir()
    root = wh.prepare_overlay(run, level)
    cap.clone_saves(run / "data")
    log = run / "run.log"
    pad = root / "pad"
    env = env_for(root, run / "data", snaps)
    result = {"level": level, "run": str(run), "loaded": False, "fps": None,
              "note": ""}
    t0 = time.monotonic()
    with log.open("wb") as out:
        proc = subprocess.Popen([str(wh.BIN)], cwd=str(root), env=env,
                                stdout=out, stderr=subprocess.STDOUT)
    try:
        if not cap.drive_to_courtyard(log, proc, pad, t0):
            result["note"] = "boot failed"
            return result
        before = log.stat().st_size
        existing = [int(f.name[5:8]) for f in snaps.glob("snap_*.bmp")]
        warp_index = (max(existing) + 1) if existing else 0
        result["warp_frame"] = warp_index
        cap.press(pad, "rthumb:300")
        marker = re.escape(level) + r"_Server\.XDF"
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            window = log.read_bytes()[before:].decode("latin-1", errors="ignore")
            if re.search(marker, window, re.IGNORECASE):
                result["loaded"] = True
                break
            if proc.poll() is not None:
                break
            time.sleep(0.4)
        if result["loaded"]:
            # Wait for the streamed level to actually present at speed; a
            # 7 s wall-clock wait sampled loading screens and black frames on
            # several packages.
            deadline = time.monotonic() + 35.0
            while time.monotonic() < deadline:
                # Only frames logged after the warp count: the previous
                # level's 60 fps lines are still in the full log.
                vals = [float(v) for v in
                        re.findall(r"presented ([\d.]+) fps", tail(log, before))]
                if len(vals) >= 2 and vals[-1] >= 45.0 and vals[-2] >= 45.0:
                    break
                if proc.poll() is not None:
                    break
                time.sleep(0.5)
            time.sleep(3.0)
            vals = [float(v) for v in
                    re.findall(r"presented ([\d.]+) fps", tail(log, before))]
            result["fps"] = max(vals[-6:], default=None)
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        shutil.copy2(log, run / "run.kept.log")
    result["snaps"] = str(snaps)
    return result


def frame_stats(snaps: Path, min_frame: int = 0) -> list[dict]:
    out = []
    for off in sorted(snaps.glob("snap_*_rt_off.bmp")):
        idx = off.name[len("snap_"):][:3]
        if int(idx) < min_frame:
            continue
        on = snaps / f"snap_{idx}_rt_on.bmp"
        if not on.is_file():
            continue
        try:
            a = np.asarray(Image.open(off).convert("RGB")).astype(np.float32)
            b = np.asarray(Image.open(on).convert("RGB")).astype(np.float32)
        except OSError:
            # The sweep can read a pair while the presenter is still writing
            # it (or after a kill mid-write); skip the partial frame.
            continue
        if a.shape != b.shape:
            continue
        delta = np.abs(b - a)
        row = {"frame": int(idx), "delta_mean": float(delta.mean()),
               "delta_max": float(delta.max()), "changed_pct": float(
                   (delta.max(axis=2) > 6).mean() * 100.0)}
        mask = snaps / f"snap_{idx}_mask.pgm"
        if mask.is_file():
            m = np.asarray(Image.open(mask).convert("L"))
            row["occluded_pct"] = float((m < 128).mean() * 100.0)
        out.append(row)
    return out


def panel(snaps: Path, frame: int, out: Path) -> bool:
    try:
        off = Image.open(snaps / f"snap_{frame:03d}_rt_off.bmp").convert("RGB")
        on = Image.open(snaps / f"snap_{frame:03d}_rt_on.bmp").convert("RGB")
    except OSError:
        return False
    scale = 960 / off.width
    size = (int(off.width * scale), int(off.height * scale))
    off = off.resize(size, Image.LANCZOS)
    on = on.resize(size, Image.LANCZOS)
    delta = np.abs(np.asarray(on).astype(np.float32) -
                   np.asarray(off).astype(np.float32)).mean(axis=2)
    heat = Image.fromarray(np.clip(delta * 8.0, 0, 255).astype(np.uint8)).convert("RGB")
    gap = 8
    sheet = Image.new("RGB", (size[0] * 3 + gap * 2, size[1] + 26), (10, 13, 17))
    sheet.paste(off, (0, 26))
    sheet.paste(on, (size[0] + gap, 26))
    sheet.paste(heat, (size[0] * 2 + gap * 2, 26))
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial Bold.ttf", 14)
    except OSError:
        font = ImageFont.load_default()
    for i, label in enumerate(("RT BYPASSED", "RT COMPOSITED", "8x RT DELTA")):
        draw.text((i * (size[0] + gap) + 6, 5), label, fill=(240, 244, 250), font=font)
    out.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out, quality=90)
    return True


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--levels", nargs="+", default=None)
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--skip", nargs="*", default=sorted(KNOWN_BAD))
    ap.add_argument("--timeout", type=float, default=60.0)
    ap.add_argument("--out", type=Path, default=OUT_JSON)
    args = ap.parse_args()

    todo = args.levels or (levels() if args.all else None)
    if not todo:
        ap.error("pass --levels or --all")
    todo = [l for l in todo if l not in args.skip]
    results = []
    if args.out.is_file():
        results = json.loads(args.out.read_text())
    results = [r for r in results if r["level"] not in todo]
    done = {r["level"] for r in results if r.get("loaded")}
    for level in todo:
        if level in done:
            print(f"[rt] skip {level} (already captured)", flush=True)
            continue
        if not wait_idle():
            print(f"[rt] {level}: another instance stayed up; stopping", flush=True)
            break
        print(f"[rt] {level}", flush=True)
        rec = capture(level, args.timeout)
        if rec.get("loaded"):
            stats = frame_stats(Path(rec["snaps"]), rec.get("warp_frame", 0))
            rec["frames"] = stats
            if stats:
                best = max(stats, key=lambda s: s["delta_mean"])
                rec["best"] = best
                panel(Path(rec["snaps"]), best["frame"],
                      OUT_DIR / f"{level}-ab.jpg")
            else:
                rec["note"] = "no rt a/b dumps"
        results.append(rec)
        args.out.write_text(json.dumps(results, indent=2) + "\n")
        print(f"[rt] {level}: loaded={rec['loaded']} fps={rec.get('fps')} "
              f"best={rec.get('best', {}).get('delta_mean')}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
