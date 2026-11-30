#!/usr/bin/env python3
"""Measure renderer presets after a requested map starts presenting fresh frames.

Boots each preset from an independent clone into the requested map, then measures
24 seconds by default. An the guest scene-ready signal and fresh frames are not visual proof of
gameplay or identical camera positions; inspect the runs before comparing them.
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
import hashlib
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
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import warp_hotkeys as wh  # noqa: E402
DEFAULT_BIN = Path(os.environ.get("EFBB_BIN", ROOT / "build/EscapeFromButcherBay"))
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
        raise FileExistsError(f"save destination already exists: {dst}")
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

def map_and_fresh(raw: bytes, offset: int, level: str) -> tuple[bool, bool]:
    """Require the target as the current map and new fresh-frame reports."""
    marker = re.compile(r"\[WARP\] scene ready -> (\S+)", re.IGNORECASE)
    maps = marker.findall(raw.decode("latin-1"))
    fresh = re.findall(r"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps",
                       raw[offset:].decode("latin-1"))
    return (bool(maps) and maps[-1].lower() == level.lower(),
            len(fresh) >= 3 and all(float(v) > 0 for v in fresh[-3:]))


def parse_present_latency(text: str) -> list[dict]:
    """Parse per-command GPU means; old logged sums are not frame totals."""
    prefix = (r"\[METAL PRESENT\] latency: publish->commit avg=([\d.]+)ms max=[\d.]+ms \| "
              r"nextDrawable avg=([\d.]+)ms max=[\d.]+ms \| ")
    current = re.compile(prefix +
        r"scene_cmd_avg=([\d.]+)ms scene_cmds=(\d+) "
        r"present_cmd_avg=([\d.]+)ms present_cmds=(\d+) \| skipped_stale=(\d+)")
    legacy = re.compile(prefix +
        r"gpu_scene=([\d.]+)ms gpu_present=([\d.]+)ms gpu_total=[\d.]+ms \| skipped_stale=(\d+)")
    records = []
    for line in text.splitlines():
        match = current.search(line)
        if match:
            pub, drawable, scene, scene_n, present, present_n, stale = match.groups()
            records.append({"publish": float(pub), "drawable": float(drawable),
                            "scene": float(scene) if int(scene_n) else None,
                            "present": float(present) if int(present_n) else None,
                            "scene_commands": int(scene_n), "present_commands": int(present_n),
                            "stale": int(stale)})
            continue
        match = legacy.search(line)
        if match:
            pub, drawable, scene, present, stale = match.groups()
            records.append({"publish": float(pub), "drawable": float(drawable),
                            "scene": float(scene) if float(scene) > 0 else None,
                            "present": float(present) if float(present) > 0 else None,
                            "scene_commands": None, "present_commands": None,
                            "stale": int(stale)})
    return records


class FreshFrameMonitor:
    """Track measurement-window reports, which the presenter emits about once a second."""
    report = re.compile(rb"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps")

    def __init__(self):
        self.values: list[float] = []
        self.last_report_at: float | None = None

    def observe(self, raw: bytes, now: float) -> None:
        values = [float(x) for x in self.report.findall(raw)]
        if len(values) > len(self.values):
            self.last_report_at = now
        self.values = values

    def failure(self, now: float) -> str:
        if len(self.values) < 2 or self.last_report_at is None:
            return "insufficient fresh-frame reports during measurement"
        # The presenter normally reports every second; allow scheduling jitter
        # without treating a living process with a silent presenter as a pass.
        if now - self.last_report_at > 4.0:
            return "fresh-frame reports stopped during measurement"
        if self.values[-1] == 0 and self.values[-2] == 0:
            return "fresh frames stopped during measurement"
        return ""

def inspect_view(path: Path) -> dict:
    """Flag blank/loading views; a passing image still requires human review."""
    try:
        with Image.open(path) as image:
            gray = image.convert("L").resize((256, 144))
            histogram = gray.histogram()
    except OSError:
        return {"usable": False, "reason": "unreadable view"}
    total = sum(histogram)
    mean = sum(i * count for i, count in enumerate(histogram)) / total
    bright = sum(histogram[17:]) / total
    return {"usable": mean >= 10 and bright >= 0.05,
            "mean_luminance": mean, "bright_fraction": bright}

def run_preset(binary: Path, work_root: Path, preset: dict, measure_sec: float,
               level: str = "Pa2_Courtyard") -> dict:
    pid_dir = work_root / preset["id"]
    pid_dir.mkdir(parents=True, exist_ok=False)
    binary_sha256 = hashlib.sha256(binary.read_bytes()).hexdigest()
    data_dir = pid_dir / "data"
    clone_saves(data_dir)

    root = wh.prepare_overlay(pid_dir, level)
    pad = root / "pad"
    log = pid_dir / "run.log"
    snaps = pid_dir / "snaps"
    snaps.mkdir()
    trigger = pid_dir / "snap.trigger"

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
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_METAL_SNAP_TRIGGER": str(trigger),
        "SDL_AUDIODRIVER": "dummy",
    })
    env.update(preset["env"])

    print(f"\n[bench] === Starting {preset['id']}: {preset['label']} ===", flush=True)
    t0 = time.monotonic()
    with log.open("wb") as out:
        proc = subprocess.Popen([str(binary), "--level", level], cwd=str(root), env=env,
                                stdout=out, stderr=subprocess.STDOUT)

    measure_offset = 0
    reached_gameplay = False
    measurement_valid = False
    measurement_started = False
    view = None
    failure = ""
    measured_seconds = 0.0
    fresh_monitor = FreshFrameMonitor()
    cpu_samples: list[float] = []
    rss_samples: list[float] = []

    try:
        marker = re.compile(r"\[WARP\] scene ready -> (\S+)", re.IGNORECASE)
        deadline = t0 + 260.0
        next_press = t0 + 20.0
        presses = 0
        active_offset = None
        while time.monotonic() < deadline and proc.poll() is None:
            raw = log.read_bytes()
            maps = marker.findall(raw.decode("latin-1"))
            if maps and maps[-1].lower() == level.lower():
                active_offset = len(raw)
                break
            if (time.monotonic() >= next_press and
                    raw.count(b'PAD: live "a:500"') >= presses):
                press(pad, "a:500")
                presses += 1
                next_press = time.monotonic() + 3.5
            time.sleep(0.4)
        if active_offset is None:
            failure = "requested scene not observed before exit or timeout"
        else:
            deadline = time.monotonic() + 45.0
            while time.monotonic() < deadline and proc.poll() is None:
                raw = log.read_bytes()
                current, fresh = map_and_fresh(raw, active_offset, level)
                if not current:
                    failure = "scene changed during settling"
                    break
                if fresh:
                    reached_gameplay = True  # guest scene-ready signal and fresh frames; visual gameplay still unverified
                    break
                time.sleep(0.5)
            if not reached_gameplay and not failure:
                failure = "game exited or fresh frames did not settle"

        if reached_gameplay and preset["env"].get("RECOMP_NV2A_BACKEND") == "metal":
            # Preserve one view for visual review, then allow capture activity to
            # drain before the performance window. Never count it as gameplay proof.
            time.sleep(8.0)
            trigger.touch()
            capture_deadline = time.monotonic() + 8.0
            while time.monotonic() < capture_deadline and proc.poll() is None:
                if list(snaps.glob("snap_*.bmp")):
                    break
                time.sleep(0.05)
            trigger.unlink(missing_ok=True)
            time.sleep(3.0)
            candidates = sorted(snaps.glob("snap_*.bmp"))
            view = inspect_view(candidates[-1]) if candidates else {"usable": False, "reason": "no captured view"}
            if not view["usable"]:
                failure = "missing, unreadable or predominantly dark pre-measurement view"

        if reached_gameplay and not failure:
            measure_offset = log.stat().st_size
            measurement_started = True
            t_m0 = time.monotonic()
            while time.monotonic() - t_m0 < measure_sec and proc.poll() is None:
                fresh_monitor.observe(log.read_bytes()[measure_offset:], time.monotonic())
                c, r = sample_proc(proc.pid)
                if c is not None:
                    cpu_samples.append(c)
                if r is not None:
                    rss_samples.append(r)
                time.sleep(1.0)
            measured_seconds = time.monotonic() - t_m0
            raw = log.read_bytes()
            fresh_monitor.observe(raw[measure_offset:], time.monotonic())
            maps = marker.findall(raw.decode("latin-1"))
            changed_maps = marker.findall(raw[measure_offset:].decode("latin-1"))
            fresh_failure = fresh_monitor.failure(time.monotonic())
            if proc.poll() is not None:
                failure = "game exited during measurement"
            elif measured_seconds < measure_sec:
                failure = "measurement ended before the requested duration"
            elif (not maps or maps[-1].lower() != level.lower() or
                  any(m.lower() != level.lower() for m in changed_maps)):
                failure = "scene changed during measurement"
            else:
                failure = fresh_failure
            measurement_valid = not failure
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()

    raw_log = log.read_bytes() if log.exists() else b""
    full_text = raw_log.decode("latin-1")
    win_text = raw_log[measure_offset:].decode("latin-1") if measurement_started else ""

    # Parse actual CAMetalLayer / scaler lines from full log
    m_layer = re.search(r"\[METAL PRESENT\] CAMetalLayer attached: (\d+x\d+)", full_text)
    m_cfg = re.search(r"\[NV2A CFG\] (.+)", full_text)
    cfg = m_cfg.group(1) if m_cfg else ""
    expected_rt = preset["env"].get("RECOMP_HYBRID_RT")
    rt_config_ok = (expected_rt is None or
                    bool(re.search(r"(?:^|\s)rt=" + re.escape(expected_rt) + r"\(", cfg)))
    if expected_rt == "1" and "Hybrid Metal Ray-Traced Shadow Pass ready" not in full_text:
        rt_config_ok = False

    # Parse measurement window metrics
    fbwin_pres = [float(m.group(1)) for m in re.finditer(r"\[FBWIN\] presented (\d+\.\d+) fps, guest (\d+\.\d+) fps, fresh (\d+\.\d+) fps", win_text)]
    fbwin_fresh = [float(m.group(3)) for m in re.finditer(r"\[FBWIN\] presented (\d+\.\d+) fps, guest (\d+\.\d+) fps, fresh (\d+\.\d+) fps", win_text)]
    pb_fps = [float(m.group(1)) for m in re.finditer(r"\[PB\] present (\d+\.\d+) fps", win_text)]
    gpu_intervals = [float(m.group(1)) for m in re.finditer(r"\[NV2A\] GPU interval (\d+\.\d+) ms", win_text)]

    latencies = parse_present_latency(win_text)
    pub_avgs = [v["publish"] for v in latencies]
    nd_avgs = [v["drawable"] for v in latencies]
    gpu_scenes = [v["scene"] for v in latencies if v["scene"] is not None]
    gpu_pres = [v["present"] for v in latencies if v["present"] is not None]
    stale_vals = [v["stale"] for v in latencies]

    rt_matches = list(re.finditer(r"\[NV2A METAL RT\] frame=(\d+) insts=(\d+) .*? blas_hits=(\d+) blas_builds=(\d+)", win_text))
    rt_hit_pct = None
    if len(rt_matches) >= 2:
        dh = int(rt_matches[-1].group(3)) - int(rt_matches[0].group(3))
        db = int(rt_matches[-1].group(4)) - int(rt_matches[0].group(4))
        if dh + db > 0:
            rt_hit_pct = 100.0 * dh / (dh + db)
    # One cumulative report includes boot activity and cannot establish the
    # hit rate for this measurement window.

    fps_med = statistics.median(fbwin_pres) if fbwin_pres else (statistics.median(pb_fps) if pb_fps else 0.0)
    fps_min = min(fbwin_pres) if fbwin_pres else (min(pb_fps) if pb_fps else 0.0)
    fresh_med = statistics.median(fbwin_fresh) if fbwin_fresh else fps_med

    stale_delta = (stale_vals[-1] - stale_vals[0]) if len(stale_vals) >= 2 else None

    # Clean up APFS save clone to save temp space; keep small run.log
    # Preserve the isolated save clone and raw logs as part of the run evidence.

    result = {
        "id": preset["id"],
        "label": preset["label"],
        "internal": preset["internal"],
        "output": m_layer.group(1) if m_layer else preset["output"],
        "settings": preset["settings"],
        "active_map_ready": reached_gameplay,
        "readiness": "guest scene-ready signal and fresh frames; visual gameplay still unverified" if reached_gameplay else "not ready",
        "pre_measurement_view": view,
        "measurement_valid": measurement_valid and len(fbwin_pres) >= 2 and rt_config_ok,
        "failure": failure or ("requested RT configuration not confirmed" if not rt_config_ok else
                                "insufficient FPS samples" if len(fbwin_pres) < 2 else ""),
        "measured_seconds": round(measured_seconds, 2),
        "binary_sha256": binary_sha256,
        "level": level,
        "cfg": cfg,
        "fps_median": round(fps_med, 2) if fbwin_pres or pb_fps else None,
        "fps_min": round(fps_min, 2) if fbwin_pres or pb_fps else None,
        "fresh_median": round(fresh_med, 2) if fbwin_fresh else None,
        "gpu_scene_command_ms_avg": round(statistics.mean(gpu_scenes), 2) if gpu_scenes else None,
        "gpu_present_command_ms_avg": round(statistics.mean(gpu_pres), 2) if gpu_pres else None,
        "gpu_total_ms": None,
        "gpu_timing_scope": "mean of interval averages per command buffer, not total per frame",
        "publish_commit_ms": round(statistics.mean(pub_avgs), 2) if pub_avgs else None,
        "next_drawable_ms": round(statistics.mean(nd_avgs), 2) if nd_avgs else None,
        "encode_ms_per_frame": None,
        "nv2a_draw_interval_ms_median": round(statistics.median(gpu_intervals), 2) if gpu_intervals else None,
        "nv2a_draw_timing_scope": "host draw-call elapsed time per report interval; interval frame count unknown",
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
    ap.add_argument("--level", default="Pa2_Courtyard")
    ap.add_argument("--only", nargs="*", help="Only run presets matching these IDs")
    args = ap.parse_args()

    if args.measure < 3:
        ap.error("--measure must be at least 3 seconds")
    if not args.bin.is_file():
        ap.error("benchmark binary does not exist")
    if not (ROOT / "game_files/Content/XDF" / f"{args.level}_Server.XDF").is_file():
        ap.error("unknown level")
    if subprocess.run(["pgrep", "-x", args.bin.name],
                      capture_output=True).stdout.strip():
        ap.error("another EscapeFromButcherBay process is running")
    if args.out.exists():
        ap.error("--out already exists; choose a new evidence file")

    args.work.mkdir(parents=True, exist_ok=True)
    selected = [p for p in PRESETS if not args.only or p["id"] in args.only]
    if not selected or (args.only and set(args.only) != {p["id"] for p in selected}):
        ap.error("unknown or empty preset selection")
    if any((args.work / p["id"]).exists() for p in selected):
        ap.error("preset evidence directory already exists; choose a new --work")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    results = []
    for p in selected:
        results.append(run_preset(args.bin.resolve(), args.work, p, args.measure, args.level))
        args.out.write_text(json.dumps(results, indent=2) + "\n")

    print("\n=== SUMMARY TABLE ===", flush=True)
    print("| Preset | Internal | Output | FPS (Med / Min) | GPU scene / present per command | NV2A draw per report | Publish->Commit | CPU% | Peak RSS |")
    print("|---|---|---|---|---|---|---|---|---|")
    for r in results:
        scene = r["gpu_scene_command_ms_avg"]
        present = r["gpu_present_command_ms_avg"]
        gpu = f"{scene:.2f} / {present:.2f} ms" if scene is not None and present is not None else "n/a"
        enc = (f"{r['nv2a_draw_interval_ms_median']:.2f} ms/interval"
               if r["nv2a_draw_interval_ms_median"] is not None else "n/a")
        pub = f"{r['publish_commit_ms']:.2f} ms" if r["publish_commit_ms"] is not None else "n/a"
        cpu = f"{r['cpu_pct_avg']:.0f}%" if r["cpu_pct_avg"] is not None else "n/a"
        rss = f"{int(r['rss_mb_peak'])} MB" if r["rss_mb_peak"] is not None else "n/a"
        fps = (f"{r['fps_median']:.2f} / {r['fps_min']:.2f}" if r["measurement_valid"] else "invalid")
        print(f"| {r['label']} | {r['internal']} | {r['output']} | {fps} | {gpu} | {enc} | {pub} | {cpu} | {rss} |")
    return 0 if results and all(r["measurement_valid"] for r in results) else 1

if __name__ == "__main__":
    raise SystemExit(main())
