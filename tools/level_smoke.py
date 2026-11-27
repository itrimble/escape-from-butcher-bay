#!/usr/bin/env python3
"""Load every shipped level through the debug warp and score it.

For each `*_Server.XDF`: patch the debug bind to that level, boot to
`pa1_thedream`, press the warp input, wait for the target package to load,
capture a present snapshot, sample the guest frame rate and record the result.

The per-level save tree is an APFS clone and is deleted after the run; only the
960x540 evidence frame, the summary and failure logs are kept. The stock
`Config_Xbox_1.mpp` is restored in a `finally` block.

Usage:
    tools/level_smoke.py --levels Pa3_RecArea Pa2_Courtyard
    tools/level_smoke.py --all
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

from PIL import Image, ImageStat

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/mac"))
import capture_rt_showcase as cap  # noqa: E402

XDF_DIR = ROOT / "game_files/Content/XDF"
JSON_OUT = ROOT / "pipeline/level-smoke.json"
MD_OUT = ROOT / "pipeline/level-smoke.md"
FRAME_DIR = ROOT / "pipeline/level-smoke-frames"
LOG_DIR = ROOT / "pipeline/level-smoke-logs"


def all_levels() -> list[str]:
    return sorted(p.name[:-len("_Server.XDF")] for p in XDF_DIR.glob("*_Server.XDF"))


def patch_bind(level: str) -> None:
    subprocess.run([sys.executable, str(ROOT / "tools/debug_levels.py"),
                    "--level", level, "--input", "rthumb"],
                   check=True, stdout=subprocess.DEVNULL)


def restore_bind() -> None:
    subprocess.run([sys.executable, str(ROOT / "tools/debug_levels.py"), "--restore"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def fps_values(text: str) -> list[float]:
    return [float(m.group(1)) for m in re.finditer(r"\[FBWIN\] presented ([\d.]+) fps", text)]


def wait_for_tail(log: Path, pattern: str, before: int, timeout: float, proc) -> bool:
    """Wait for a match only in bytes written after `before` (post-warp)."""
    rx = re.compile(pattern, re.IGNORECASE)
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        if log.exists():
            tail = log.read_bytes()[before:].decode("latin-1", errors="ignore")
            if rx.search(tail):
                return True
        if proc.poll() is not None:
            return False
        time.sleep(0.4)
    return False


def snapshots(snaps: Path):
    files = [p for p in snaps.glob("snap_*.bmp")
             if re.fullmatch(r"snap_\d+\.bmp", p.name)]
    return sorted(files, key=lambda p: p.stat().st_mtime)


def image_stats(path: Path):
    img = Image.open(path).convert("RGB")
    stat = ImageStat.Stat(img.convert("L"))
    return img, stat.mean[0], stat.stddev[0]


def frame_diff(a: Image.Image, b: Image.Image) -> float:
    ga = a.convert("L").resize((320, 180), Image.LANCZOS)
    gb = b.convert("L").resize((320, 180), Image.LANCZOS)
    pa, pb = ga.load(), gb.load()
    total = 0
    for y in range(180):
        for x in range(320):
            total += abs(pa[x, y] - pb[x, y])
    return total / (320 * 180)


def run_level(level: str, settle: float, timeout: float) -> dict:
    ts = time.strftime("%Y%m%d-%H%M%S")
    run = Path(f"/tmp/efbb-smoke-{level}-{ts}")
    if run.exists():
        shutil.rmtree(run)
    run.mkdir(parents=True)
    snaps = run / "snaps"
    snaps.mkdir()
    data = run / "data"
    cap.clone_saves(data)

    pad = run / "pad"
    pad.write_text("")
    log = run / "run.log"

    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
        "RECOMP_NV2A_DIAG": "1",
    })

    t0 = time.monotonic()
    with log.open("wb") as out:
        proc = subprocess.Popen([str(cap.BIN)], cwd=str(ROOT), env=env,
                                stdout=out, stderr=subprocess.STDOUT)

    result = {"level": level, "status": "unknown", "load_s": None, "fps": None,
              "frame_mean": None, "frame_std": None, "frame": None, "notes": ""}
    try:
        if not cap.drive_to_courtyard(log, proc, pad, t0):
            result["status"] = "boot_failed"
            return result
        baseline = None
        for snap in reversed(snapshots(snaps)):
            try:
                baseline, _, _ = image_stats(snap)
                break
            except OSError:
                continue
        before = log.stat().st_size
        cap.press(pad, "rthumb:300")
        target = re.escape(level) + r"_Server\.XDF"
        t_warp = time.monotonic()
        loaded = wait_for_tail(log, target, before, timeout, proc)
        result["load_s"] = round(time.monotonic() - t_warp, 1)
        if not loaded:
            result["status"] = "crash" if proc.poll() is not None else "timeout"
            return result

        # Loading emits black/again-black frames; poll until two consecutive
        # new snapshots are actually lit, then use the latest one.
        seen = {p.name for p in snapshots(snaps)}
        good = []
        deadline = time.monotonic() + max(20.0, timeout)
        while time.monotonic() < deadline and proc.poll() is None:
            for snap in snapshots(snaps):
                if snap.name in seen:
                    continue
                seen.add(snap.name)
                try:
                    img, mean, std = image_stats(snap)
                except OSError:
                    continue
                if mean > 5.0 and std > 2.0:
                    good.append((snap, img, mean, std))
            if len(good) >= 2:
                break
            time.sleep(0.5)
        if not good:
            result["status"] = "black"
            return result
        time.sleep(settle)
        snap, img, mean, std = good[-1]
        result.update({"frame_mean": round(mean, 2), "frame_std": round(std, 2)})

        diff = frame_diff(baseline, img) if baseline is not None else None
        result["frame_diff"] = round(diff, 2) if diff is not None else None

        text = log.read_text(errors="ignore")
        vals = [v for v in fps_values(text)[-10:] if v > 1.0]
        fps = sorted(vals)[len(vals) // 2] if vals else 0.0
        result["fps"] = round(fps, 2)

        FRAME_DIR.mkdir(parents=True, exist_ok=True)
        thumb = FRAME_DIR / f"{level}.jpg"
        img.convert("RGB").resize((960, 540), Image.LANCZOS).save(thumb, quality=86)
        result["frame"] = str(thumb.relative_to(ROOT))

        if diff is not None and diff < 1.5:
            result["status"] = "unchanged"
        elif fps < 55.0:
            result["status"] = "low_fps"
        else:
            result["status"] = "ok"
        return result
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        LOG_DIR.mkdir(parents=True, exist_ok=True)
        if result["status"] not in ("ok",):
            shutil.copy2(log, LOG_DIR / f"{level}.log")
        shutil.rmtree(run, ignore_errors=True)


def write_markdown(results: list[dict]) -> None:
    counts: dict[str, int] = {}
    for r in results:
        counts[r["status"]] = counts.get(r["status"], 0) + 1
    lines = ["# Level smoke", "",
             f"Generated {time.strftime('%Y-%m-%d %H:%M:%S')} · "
             f"{len(results)} levels · " +
             ", ".join(f"{k}: {v}" for k, v in sorted(counts.items())), "",
             "| Level | Status | FPS | Frame mean | Load (s) | Notes | Evidence |",
             "|---|---|---|---|---|---|---|"]
    for r in sorted(results, key=lambda x: x["level"]):
        if r.get("frame"):
            evidence = f"[frame](level-smoke-frames/{Path(r['frame']).name})"
        elif (LOG_DIR / f"{r['level']}.log").is_file():
            evidence = f"[log](level-smoke-logs/{r['level']}.log)"
        else:
            evidence = ""
        notes = (r.get("notes") or "").replace("|", "/")
        lines.append(f"| {r['level']} | {r['status']} | {r.get('fps') or ''} | "
                     f"{r.get('frame_mean') or ''} | {r.get('load_s') or ''} | "
                     f"{notes} | {evidence} |")
    MD_OUT.write_text("\n".join(lines) + "\n")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--levels", nargs="*", default=[])
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--settle", type=float, default=5.0)
    ap.add_argument("--timeout", type=float, default=45.0)
    args = ap.parse_args()

    todo = all_levels() if args.all else args.levels
    if not todo:
        ap.error("pass --all or --levels ...")
    known = set(all_levels())
    unknown = [l for l in todo if l not in known]
    if unknown:
        ap.error(f"unknown levels: {unknown}")

    results = []
    try:
        for i, level in enumerate(todo, 1):
            print(f"[smoke] ({i}/{len(todo)}) {level}", flush=True)
            patch_bind(level)
            r = run_level(level, args.settle, args.timeout)
            results.append(r)
            print(f"[smoke]   {r['status']:10s} fps={r['fps']} mean={r['frame_mean']} "
                  f"load={r['load_s']}s", flush=True)
            JSON_OUT.write_text(json.dumps(results, indent=2) + "\n")
    finally:
        restore_bind()

    write_markdown(results)
    ok = sum(1 for r in results if r["status"] == "ok")
    print(f"[smoke] {ok}/{len(results)} ok — {MD_OUT}", flush=True)
    return 0 if ok == len(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
