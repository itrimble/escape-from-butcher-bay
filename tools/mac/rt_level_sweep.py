#!/usr/bin/env python3
"""Capture the ray-traced shadow A/B pair on the levels the warp opened up.

Every boot uses a throwaway `game_files` overlay and the native `--level`
switcher. Captures begin after the requested active-map event and settling;
the shared config and saves are not modified.

The presenter dumps, for the same presented frame, the pre-scale image with
the RT term bypassed (`*_rt_off.bmp`) and the normal composite
(`*_rt_on.bmp`), plus the R8 visibility mask. This walks all of them and keeps
the frame with the largest ray-traced contribution.

Usage:
    tools/mac/rt_level_sweep.py --levels Pa2_Diner Pa3_RecArea --out /tmp/rt-run.json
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
import tempfile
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
wh.BIN = Path(os.environ.get("EFBB_BIN", ROOT / "build/EscapeFromButcherBay"))


def levels() -> list[str]:
    return sorted(p.name[:-len("_Server.XDF")] for p in XDF_DIR.glob("*_Server.XDF"))


def env_for(root: Path, data: Path, snaps: Path, diag: bool = False) -> dict:
    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(root / "pad"),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_METAL_SNAP_RT_AB": "1",
        "RECOMP_METAL_SNAP_MASK": "1",
        "RECOMP_METAL_SNAP_TRIGGER": str(root.parent / "snap.trigger"),
        "RECOMP_HYBRID_RT": "1",
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    if diag:
        env["RECOMP_NV2A_DIAG"] = "1"
        env["RECOMP_RT_LIGHT_DIAG"] = "1"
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


def capture(level: str, timeout: float, diag: bool = False) -> dict:
    run = Path(tempfile.mkdtemp(prefix=f"efbb-rt-level-{level}-"))
    snaps = run / "snaps"
    snaps.mkdir()
    root = wh.prepare_overlay(run, level)
    cap.clone_saves(run / "data")
    log = run / "run.log"
    pad = root / "pad"
    env = env_for(root, run / "data", snaps, diag)
    with wh.BIN.open("rb") as binary:
        digest = hashlib.sha256()
        for block in iter(lambda: binary.read(1024 * 1024), b""):
            digest.update(block)
        binary_sha256 = digest.hexdigest()
    result = {"level": level, "run": str(run), "loaded": False, "fps": None,
              "binary_sha256": binary_sha256, "note": ""}
    t0 = time.monotonic()
    with log.open("wb") as out:
        proc = subprocess.Popen([str(wh.BIN), "--level", level], cwd=str(root), env=env,
                                stdout=out, stderr=subprocess.STDOUT)
    try:
        marker = re.compile(r"\[WARP\] active map -> (\S+)", re.IGNORECASE)
        deadline = t0 + 200.0 + timeout
        next_press = t0 + 20.0
        while time.monotonic() < deadline:
            window = log.read_text(errors="ignore")
            maps = marker.findall(window)
            if maps and maps[-1].lower() == level.lower():
                result["loaded"] = True
                break
            if proc.poll() is not None:
                break
            if time.monotonic() >= next_press:
                cap.press(pad, "a:500")
                next_press = time.monotonic() + 3.5
            time.sleep(0.4)
        if result["loaded"]:
            before = log.stat().st_size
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
            time.sleep(5.0)
            maps = marker.findall(log.read_text(errors="ignore"))
            if not maps or maps[-1].lower() != level.lower():
                result["loaded"] = False
                result["note"] = "active map changed before capture"
                return result
            # Capture only after the active-map event and settling. Pulse the
            # trigger to avoid writing full-resolution images every frame.
            trigger = run / "snap.trigger"
            for _ in range(3):
                count = len(list(snaps.glob("*_rt_on.bmp")))
                trigger.touch()
                stop = time.monotonic() + 4.0
                while time.monotonic() < stop and proc.poll() is None:
                    if len(list(snaps.glob("*_rt_on.bmp"))) > count:
                        break
                    time.sleep(0.05)
                trigger.unlink(missing_ok=True)
                time.sleep(2.0)
            vals = [float(v) for v in
                    re.findall(r"presented ([\d.]+) fps", tail(log, before))]
            result["fps"] = vals[-6:]
            maps = marker.findall(log.read_text(errors="ignore"))
            if not maps or maps[-1].lower() != level.lower():
                result["loaded"] = False
                result["note"] = "active map changed during capture"
        else:
            result["note"] = "requested active map not observed"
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
                   (delta.max(axis=2) > 6).mean() * 100.0),
               "mean_luminance": float(a.mean()),
               "bright_pixel_pct": float((a.max(axis=2) > 16).mean() * 100.0)}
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
    ap.add_argument("--skip", nargs="*", default=[],
                    help="packages to omit explicitly")
    ap.add_argument("--timeout", type=float, default=60.0)
    ap.add_argument("--diag", action="store_true", help="enable NV2A diagnostics")
    ap.add_argument("--out", type=Path, required=True,
                    help="new results JSON; existing evidence is never overwritten")
    args = ap.parse_args()

    todo = args.levels or (levels() if args.all else None)
    if not todo:
        ap.error("pass --levels or --all")
    unknown = set(todo) - set(levels())
    if unknown:
        ap.error("unknown level(s): " + ", ".join(sorted(unknown)))
    todo = [l for l in todo if l not in args.skip]
    if args.out.exists():
        ap.error("--out already exists; choose a new results file")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    results = []
    for level in todo:
        if not wait_idle():
            print(f"[rt] {level}: another instance stayed up; stopping", flush=True)
            break
        print(f"[rt] {level}", flush=True)
        rec = capture(level, args.timeout, args.diag)
        if rec.get("loaded"):
            stats = frame_stats(Path(rec["snaps"]), rec.get("warp_frame", 0))
            rec["frames"] = stats
            if stats:
                usable = [s for s in stats if s["mean_luminance"] >= 10.0 and
                          s["bright_pixel_pct"] >= 5.0 and
                          "occluded_pct" in s]
                best = max(usable or stats, key=lambda s: s["delta_mean"])
                rec["best"] = best
                if best["mean_luminance"] < 10.0 or best["bright_pixel_pct"] < 5.0:
                    rec["note"] = "very dark frame (brightness heuristic); RT coverage unverified"
                elif "occluded_pct" not in best:
                    rec["note"] = "no RT mask captured; RT coverage unverified"
                elif best["delta_mean"] < 0.05:
                    rec["note"] = "no measurable RT contribution in selected entry view"
                panel(Path(rec["snaps"]), best["frame"],
                      args.out.parent / args.out.stem / f"{level}-ab.jpg")
            else:
                rec["note"] = "no rt a/b dumps"
        results.append(rec)
        args.out.write_text(json.dumps(results, indent=2) + "\n")
        print(f"[rt] {level}: loaded={rec['loaded']} fps={rec.get('fps')} "
              f"best={rec.get('best', {}).get('delta_mean')}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
