#!/usr/bin/env python3
"""Standardized live gameplay benchmark matrix across backends, resolutions, and settings.

Boots each preset from an identical APFS-cloned save into live `pa1_thedream`
courtyard gameplay, then measures 24 seconds (~1,440 frames) of steady-state:
  - Presented & fresh FPS ([FBWIN])
  - Hardware Apple Silicon Metal GPU execution time (scene, present, total ms)
  - Present submission & nextDrawable latency (ms) and skipped_stale count
  - NV2A CPU encode time (ms/frame from [NV2A] GPU interval)
  - Hybrid RT BLAS cache hit rate (when RT is enabled)
  - Host process CPU% and peak RSS memory (MB)

Usage:
    python3 tools/mac/bench_matrix.py [--out /tmp/efbb-bench/results.json] [--only NAME ...]
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_BIN = Path(os.environ.get("EFBB_BIN", "/tmp/efbb-mac-build/EscapeFromButcherBay"))
SAVES = Path(os.environ.get("EFBB_SAVE_SOURCE", ROOT / "pipeline/fps60-saves/data"))

PRESETS: list[dict] = [
    {
        "id": "gl-480p",
        "label": "480p OpenGL 4.1 Fallback (CGL)",
        "internal": "640x480 (4:3)",
        "output": "1280x720 window",
        "settings": "CGL GL 4.1, 1x MSAA, no MetalFX/RT",
        "env": {
            "RECOMP_NV2A_BACKEND": "gl",
            "RECOMP_WIDESCREEN": "0",
            "RECOMP_FB_WINDOW": "1",
            "RECOMP_PRESENT_VSYNC": "0",
        },
    },
    {
        "id": "metal-480p-low",
        "label": "480p Metal Low (1x)",
        "internal": "640x480 (4:3)",
        "output": "2560x1440 Retina",
        "settings": "Metal, 1x MSAA, 1x AF, MetalFX Off, CAS Off, RT Off",
        "env": {
            "RECOMP_NV2A_BACKEND": "metal",
            "RECOMP_WIDESCREEN": "0",
            "RECOMP_INTERNAL_SCALE": "1",
            "RECOMP_MSAA": "1",
            "RECOMP_MAX_ANISO": "1",
            "RECOMP_METALFX": "0",
            "RECOMP_CAS": "0",
            "RECOMP_PROCEDURAL_DETAIL": "0",
            "RECOMP_HYBRID_RT": "0",
            "RECOMP_TARGET_4K": "0",
            "RECOMP_HDR_DISPLAY": "0",
            "RECOMP_FB_WINDOW": "1",
        },
    },
    {
        "id": "metal-720p-balanced",
        "label": "720p Metal Balanced (2x)",
        "internal": "1280x720 (16:9)",
        "output": "Native window backing",
        "settings": "Metal, 2x MSAA, 8x AF, MetalFX + CAS, RT Off",
        "env": {
            "RECOMP_NV2A_BACKEND": "metal",
            "RECOMP_WIDESCREEN": "1",
            "RECOMP_INTERNAL_SCALE": "2",
            "RECOMP_MSAA": "2",
            "RECOMP_MAX_ANISO": "8",
            "RECOMP_METALFX": "1",
            "RECOMP_CAS": "1",
            "RECOMP_PROCEDURAL_DETAIL": "1",
            "RECOMP_HYBRID_RT": "0",
            "RECOMP_TARGET_4K": "0",
            "RECOMP_HDR_DISPLAY": "0",
            "RECOMP_FB_WINDOW": "1",
        },
    },
    {
        "id": "metal-1080p-windowed-rt",
        "label": "1080p Metal Windowed Default (3x + RT)",
        "internal": "1920x1080 (16:9)",
        "output": "Native window backing",
        "settings": "Metal, 4x MSAA, 16x AF, MetalFX + CAS + Hybrid RT",
        "env": {
            "RECOMP_NV2A_BACKEND": "metal",
            "RECOMP_WIDESCREEN": "1",
            "RECOMP_INTERNAL_SCALE": "3",
            "RECOMP_MSAA": "4",
            "RECOMP_MAX_ANISO": "16",
            "RECOMP_METALFX": "1",
            "RECOMP_CAS": "1",
            "RECOMP_PROCEDURAL_DETAIL": "1",
            "RECOMP_HYBRID_RT": "1",
            "RECOMP_TARGET_4K": "0",
            "RECOMP_HDR_DISPLAY": "0",
            "RECOMP_FB_WINDOW": "1",
        },
    },
    {
        "id": "metal-4k-no-rt",
        "label": "1080p -> 4K UHD Metal (RT Off)",
        "internal": "1920x1080 (16:9)",
        "output": "3840x2160 (4K)",
        "settings": "Metal, 4x MSAA, 16x AF, MetalFX + CAS, RT Off",
        "env": {
            "RECOMP_NV2A_BACKEND": "metal",
            "RECOMP_WIDESCREEN": "1",
            "RECOMP_INTERNAL_SCALE": "3",
            "RECOMP_MSAA": "4",
            "RECOMP_MAX_ANISO": "16",
            "RECOMP_METALFX": "1",
            "RECOMP_CAS": "1",
            "RECOMP_PROCEDURAL_DETAIL": "1",
            "RECOMP_HYBRID_RT": "0",
            "RECOMP_TARGET_4K": "1",
            "RECOMP_HDR_DISPLAY": "0",
            "RECOMP_FB_WINDOW": "1",
        },
    },
    {
        "id": "metal-4k-rt-sdr",
        "label": "1080p -> 4K UHD Metal + Hybrid RT (SDR)",
        "internal": "1920x1080 (16:9)",
        "output": "3840x2160 (4K)",
        "settings": "Metal, 4x MSAA, 16x AF, MetalFX + CAS + Hybrid RT",
        "env": {
            "RECOMP_NV2A_BACKEND": "metal",
            "RECOMP_WIDESCREEN": "1",
            "RECOMP_INTERNAL_SCALE": "3",
            "RECOMP_MSAA": "4",
            "RECOMP_MAX_ANISO": "16",
            "RECOMP_METALFX": "1",
            "RECOMP_CAS": "1",
            "RECOMP_PROCEDURAL_DETAIL": "1",
            "RECOMP_HYBRID_RT": "1",
            "RECOMP_TARGET_4K": "1",
            "RECOMP_HDR_DISPLAY": "0",
            "RECOMP_FB_WINDOW": "1",
        },
    },
    {
        "id": "metal-4k-rt-hdr",
        "label": "1080p -> 4K UHD Metal + Hybrid RT + XDR HDR",
        "internal": "1920x1080 (16:9)",
        "output": "3840x2160 (4K EDR)",
        "settings": "Metal, 4x MSAA, 16x AF, MetalFX + CAS + RT + RGBA16F HDR",
        "env": {
            "RECOMP_NV2A_BACKEND": "metal",
            "RECOMP_WIDESCREEN": "1",
            "RECOMP_INTERNAL_SCALE": "3",
            "RECOMP_MSAA": "4",
            "RECOMP_MAX_ANISO": "16",
            "RECOMP_METALFX": "1",
            "RECOMP_CAS": "1",
            "RECOMP_PROCEDURAL_DETAIL": "1",
            "RECOMP_HYBRID_RT": "1",
            "RECOMP_TARGET_4K": "1",
            "RECOMP_HDR_DISPLAY": "1",
            "RECOMP_FB_WINDOW": "1",
        },
    },
]


def press(pad: Path, token: str) -> None:
    with pad.open("a") as f:
        f.write(token + "\n")


def clone_saves(dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    res = subprocess.run(["/bin/cp", "-c", "-R", str(SAVES), str(dst)],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if res.returncode != 0:
        shutil.copytree(SAVES, dst)


def sample_proc(pid: int) -> tuple[float | None, float | None]:
    res = subprocess.run(["ps", "-p", str(pid), "-o", "%cpu=,rss="],
                         capture_output=True, text=True)
    if res.returncode != 0:
        return None, None
    parts = res.stdout.strip().split()
    if len(parts) != 2:
        return None, None
    return float(parts[0]), float(parts[1]) / 1024.0


def run_preset(binary: Path, work_root: Path, preset: dict, measure_sec: float) -> dict:
    pid_dir = work_root / preset["id"]
    if pid_dir.exists():
        shutil.rmtree(pid_dir)
    pid_dir.mkdir(parents=True, exist_ok=True)
    data_dir = pid_dir / "data"
    clone_saves(data_dir)

    pad = pid_dir / "pad"
    pad.write_text("")
    log = pid_dir / "run.log"

    env = os.environ.copy()
    for k in list(env):
        if k.startswith("RECOMP_"):
            env.pop(k, None)
    env.update({
        "XDG_DATA_HOME": str(data_dir),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_PRESENT_FPS_LOG": "1",
        "RECOMP_PB_TIMING": "1",
        "RECOMP_PB_REPORT_MS": "2000",
        "RECOMP_NV2A_DIAG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    env.update(preset["env"])

    print(f"\n[bench] === Starting {preset['id']}: {preset['label']} ===", flush=True)
    t0 = time.monotonic()
    with log.open("wb") as out:
        proc = subprocess.Popen([str(binary)], cwd=str(ROOT), env=env,
                                stdout=out, stderr=subprocess.STDOUT)

    measure_offset = 0
    reached_gameplay = False
    cpu_samples: list[float] = []
    rss_samples: list[float] = []

    try:
        steps = [
            (60.0, "start:500"),
            (63.5, "a:500"),
            (66.5, "a:500"),
            (69.5, "start:1500"),
            (72.5, "a:500"),
            (75.5, "down:250"),
            (76.1, "a:500"),
            (79.5, "start:1500"),
            (82.5, "a:500"),
            (85.5, "down:250"),
            (86.1, "a:500"),
        ]
        for at, tok in steps:
            while time.monotonic() - t0 < at:
                if proc.poll() is not None:
                    break
                if log.exists() and re.search(r"pa1_thedream_Server\.XDF",
                                              log.read_text(errors="ignore"), re.IGNORECASE):
                    reached_gameplay = True
                    break
                time.sleep(0.5)
            if reached_gameplay or proc.poll() is not None:
                break
            press(pad, tok)

        # Fallback retry if level load took slightly longer
        for attempt in range(10):
            if reached_gameplay or proc.poll() is not None:
                break
            if log.exists() and re.search(r"pa1_thedream_Server\.XDF",
                                          log.read_text(errors="ignore"), re.IGNORECASE):
                reached_gameplay = True
                break
            press(pad, "a:500" if attempt % 2 == 0 else "start:1500")
            time.sleep(4.0)

        if not reached_gameplay:
            print(f"[bench] WARNING: {preset['id']} did not see pa1_thedream_Server.XDF", flush=True)
        else:
            print(f"[bench] {preset['id']} reached pa1_thedream at t={time.monotonic()-t0:.1f}s", flush=True)
            # Skip opening cutscene & walk into live courtyard view
            time.sleep(3.0)
            press(pad, "start:1500")
            time.sleep(6.0)
            press(pad, "start:500")
            time.sleep(3.0)
            press(pad, "lup:1200")
            time.sleep(2.5)

        measure_offset = log.stat().st_size if log.exists() else 0
        t_m0 = time.monotonic()
        while time.monotonic() - t_m0 < measure_sec and proc.poll() is None:
            c, r = sample_proc(proc.pid)
            if c is not None:
                cpu_samples.append(c)
            if r is not None:
                rss_samples.append(r)
            time.sleep(1.0)
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()

    full_text = log.read_text(errors="ignore") if log.exists() else ""
    win_text = full_text[measure_offset:]

    # Parse actual CAMetalLayer / scaler lines from full log
    m_layer = re.search(r"\[METAL PRESENT\] CAMetalLayer attached: (\d+x\d+)", full_text)
    m_cfg = re.search(r"\[NV2A CFG\] (.+)", full_text)

    # Parse measurement window metrics
    fbwin_pres = [float(m.group(1)) for m in re.finditer(r"\[FBWIN\] presented (\d+\.\d+) fps, guest (\d+\.\d+) fps, fresh (\d+\.\d+) fps", win_text)]
    fbwin_fresh = [float(m.group(3)) for m in re.finditer(r"\[FBWIN\] presented (\d+\.\d+) fps, guest (\d+\.\d+) fps, fresh (\d+\.\d+) fps", win_text)]
    pb_fps = [float(m.group(1)) for m in re.finditer(r"\[PB\] present (\d+\.\d+) fps", win_text)]
    gpu_intervals = [float(m.group(1)) for m in re.finditer(r"\[NV2A\] GPU interval (\d+\.\d+) ms", win_text)]

    lat_re = re.compile(
        r"\[METAL PRESENT\] latency: publish->commit avg=(\d+\.\d+)ms max=(\d+\.\d+)ms \| "
        r"nextDrawable avg=(\d+\.\d+)ms max=(\d+\.\d+)ms \| "
        r"gpu_scene=(\d+\.\d+)ms gpu_present=(\d+\.\d+)ms gpu_total=(\d+\.\d+)ms \| "
        r"skipped_stale=(\d+)"
    )
    pub_avgs, nd_avgs, gpu_scenes, gpu_pres, gpu_tots, stale_vals = [], [], [], [], [], []
    for m in lat_re.finditer(win_text):
        pub_avgs.append(float(m.group(1)))
        nd_avgs.append(float(m.group(3)))
        gpu_scenes.append(float(m.group(5)))
        gpu_pres.append(float(m.group(6)))
        gpu_tots.append(float(m.group(7)))
        stale_vals.append(int(m.group(8)))

    rt_matches = list(re.finditer(r"\[NV2A METAL RT\] frame=(\d+) insts=(\d+) .*? blas_hits=(\d+) blas_builds=(\d+)", win_text))
    rt_hit_pct = None
    if len(rt_matches) >= 2:
        dh = int(rt_matches[-1].group(3)) - int(rt_matches[0].group(3))
        db = int(rt_matches[-1].group(4)) - int(rt_matches[0].group(4))
        if dh + db > 0:
            rt_hit_pct = 100.0 * dh / (dh + db)
    elif len(rt_matches) == 1:
        h, b = int(rt_matches[0].group(3)), int(rt_matches[0].group(4))
        if h + b > 0:
            rt_hit_pct = 100.0 * h / (h + b)

    # NV2A encode ms/frame: GPU interval is per 2.0s (~120 frames when at 60fps)
    fps_med = statistics.median(fbwin_pres) if fbwin_pres else (statistics.median(pb_fps) if pb_fps else 0.0)
    fps_min = min(fbwin_pres) if fbwin_pres else (min(pb_fps) if pb_fps else 0.0)
    fresh_med = statistics.median(fbwin_fresh) if fbwin_fresh else fps_med
    encode_ms = None
    if gpu_intervals and fps_med > 1.0:
        encode_ms = statistics.median(gpu_intervals) / (2.0 * fps_med)

    stale_delta = (stale_vals[-1] - stale_vals[0]) if len(stale_vals) >= 2 else (stale_vals[0] if stale_vals else 0)

    # Clean up APFS save clone to save temp space; keep small run.log
    shutil.rmtree(data_dir, ignore_errors=True)

    result = {
        "id": preset["id"],
        "label": preset["label"],
        "internal": preset["internal"],
        "output": m_layer.group(1) if m_layer else preset["output"],
        "settings": preset["settings"],
        "reached_gameplay": reached_gameplay,
        "cfg": m_cfg.group(1) if m_cfg else "",
        "fps_median": round(fps_med, 2),
        "fps_min": round(fps_min, 2),
        "fresh_median": round(fresh_med, 2),
        "gpu_scene_ms": round(statistics.mean(gpu_scenes), 2) if gpu_scenes else None,
        "gpu_present_ms": round(statistics.mean(gpu_pres), 2) if gpu_pres else None,
        "gpu_total_ms": round(statistics.mean(gpu_tots), 2) if gpu_tots else None,
        "publish_commit_ms": round(statistics.mean(pub_avgs), 2) if pub_avgs else None,
        "next_drawable_ms": round(statistics.mean(nd_avgs), 2) if nd_avgs else None,
        "encode_ms_per_frame": round(encode_ms, 2) if encode_ms is not None else None,
        "skipped_stale_delta": stale_delta,
        "rt_blas_hit_pct": round(rt_hit_pct, 2) if rt_hit_pct is not None else None,
        "cpu_pct_avg": round(statistics.mean(cpu_samples), 1) if cpu_samples else None,
        "rss_mb_peak": round(max(rss_samples), 0) if rss_samples else None,
        "samples": len(fbwin_pres) or len(pb_fps),
    }
    print(f"[bench] RESULT {preset['id']}: {json.dumps(result)}", flush=True)
    return result


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", type=Path, default=DEFAULT_BIN)
    ap.add_argument("--work", type=Path, default=Path("/tmp/efbb-bench"))
    ap.add_argument("--out", type=Path, default=Path("/tmp/efbb-bench/results.json"))
    ap.add_argument("--measure", type=float, default=24.0)
    ap.add_argument("--only", nargs="*", help="Only run presets matching these IDs")
    args = ap.parse_args()

    args.work.mkdir(parents=True, exist_ok=True)
    selected = [p for p in PRESETS if not args.only or p["id"] in args.only]
    results = []
    for p in selected:
        results.append(run_preset(args.bin, args.work, p, args.measure))
        args.out.write_text(json.dumps(results, indent=2) + "\n")

    print("\n=== SUMMARY TABLE ===", flush=True)
    print("| Preset | Internal | Output | FPS (Med / Min) | GPU Scene / Present / Total | NV2A Encode | Publish->Commit | CPU% | Peak RSS |")
    print("|---|---|---|---|---|---|---|---|---|")
    for r in results:
        gpu = (f"{r['gpu_scene_ms']:.2f} / {r['gpu_present_ms']:.2f} / **{r['gpu_total_ms']:.2f} ms**"
               if r["gpu_total_ms"] is not None else "n/a (CGL)")
        enc = f"{r['encode_ms_per_frame']:.2f} ms" if r["encode_ms_per_frame"] is not None else "n/a"
        pub = f"{r['publish_commit_ms']:.2f} ms" if r["publish_commit_ms"] is not None else "n/a"
        cpu = f"{r['cpu_pct_avg']:.0f}%" if r["cpu_pct_avg"] is not None else "n/a"
        rss = f"{int(r['rss_mb_peak'])} MB" if r["rss_mb_peak"] is not None else "n/a"
        print(f"| {r['label']} | {r['internal']} | {r['output']} | {r['fps_median']:.2f} / {r['fps_min']:.2f} | {gpu} | {enc} | {pub} | {cpu} | {rss} |")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
