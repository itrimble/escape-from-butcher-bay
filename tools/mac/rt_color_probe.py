#!/usr/bin/env python3
"""Collect a guarded, log-only color history from an existing test overlay.

The output directory and overlay must be supplied explicitly. Nothing is
deleted, and the overlay's writable data may be modified by the guest.
"""
import argparse
import fcntl
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from capture_rt_showcase import server_package_open_end

MIN_START_FREE = 550 * 1024 * 1024
MIN_RUN_FREE = 360 * 1024 * 1024
MAP = re.compile(r"\[WARP\] scene ready -> (\S+)", re.IGNORECASE)
FPS = re.compile(r"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps")
HISTORY = re.compile(r"\[RT COLOR HISTORY\] scanout_no=\d+ events=(\d+)")


def trace_window_ready(text: str, minimum_histories: int = 20) -> bool:
    """Only examine text written after settling; never accept old samples."""
    fresh = FPS.findall(text)
    histories = HISTORY.findall(text)
    return (len(fresh) >= 2 and all(float(v) > 0 for v in fresh[-2:]) and
            len(histories) >= minimum_histories and
            all(int(v) > 0 for v in histories[-minimum_histories:]))


def level_ready(after_map: str, level: str) -> bool:
    """Package open is preliminary; require fresh frames after that event."""
    opened = server_package_open_end(after_map, level)
    if opened is None:
        return False
    fresh = FPS.findall(after_map[opened:])
    return len(fresh) >= 2 and all(float(v) > 0 for v in fresh[-2:])


def fresh_report_current(fresh: list[str], age_seconds: float, max_age: float = 2.5) -> bool:
    """A positive report is evidence only while it is still recent."""
    return bool(fresh) and 0 <= age_seconds <= max_age and float(fresh[-1]) > 0


def request_watchdog(log: Path, trigger: Path, proc, timeout: float = 3.0) -> bool:
    """Ask the already-running guest watchdog for a stack before stopping."""
    offset = log.stat().st_size
    trigger.touch()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and proc.poll() is None:
        if b"[WATCHDOG] snapshot requested" in log.read_bytes()[offset:]:
            # The header is written before the stack; give the watchdog time
            # to flush the remaining lines before terminating the game.
            time.sleep(1.0)
            return True
        time.sleep(0.1)
    return False


def snapshot_complete(directory: Path, index: str) -> bool:
    """A newly created filename is not proof that its writer has finished."""
    suffixes = (".bmp", "_rt_off.bmp", "_rt_on.bmp", "_rt_reference.bmp",
                "_mask.pgm", "_static_mask.pgm")
    try:
        sizes = {}
        for suffix in suffixes:
            with Image.open(directory / f"snap_{index}{suffix}") as image:
                image.load()
                if not image.width or not image.height:
                    return False
                sizes[suffix] = image.size
        return (sizes["_rt_off.bmp"] == sizes["_rt_on.bmp"] == sizes["_rt_reference.bmp"] and
                sizes["_mask.pgm"] == sizes["_static_mask.pgm"])
    except (OSError, ValueError):
        return False


def capture_snapshot(run: Path, log: Path, proc, level: str, map_offset: int) -> str | None:
    """Trigger one snapshot, wait for all files and a fresh FPS report."""
    snaps = run / "snaps"
    trigger = run / "snap.trigger"
    deadline = time.monotonic() + 20
    index = None
    done_offset = None
    trigger.touch()
    try:
        while time.monotonic() < deadline and proc.poll() is None:
            if shutil.disk_usage("/").free < MIN_RUN_FREE:
                return None
            raw = log.read_bytes()
            if any(name.lower() != level.lower() for name in MAP.findall(raw[map_offset:].decode("latin-1"))):
                return None
            if index is None:
                for path in sorted(snaps.glob("snap_*_rt_on.bmp")):
                    match = re.fullmatch(r"snap_(\d+)_rt_on\.bmp", path.name)
                    if match:
                        index = match.group(1)
                        trigger.unlink(missing_ok=True)
                        break
            if index is not None and done_offset is None and snapshot_complete(snaps, index):
                done_offset = len(raw)
            if done_offset is not None:
                fresh = FPS.findall(raw[done_offset:].decode("latin-1"))
                if fresh:
                    return index if float(fresh[-1]) > 0 else None
            time.sleep(0.2)
        return None
    finally:
        trigger.unlink(missing_ok=True)


def snapshot_provenance(snaps: Path, log: Path, index: str) -> dict | None:
    """Require the existing mask, color marker, and depth evidence checks.

    A matching producer marker still does not establish scene/depth identity.
    """
    import rt_level_sweep as sweep
    rows = [row for row in sweep.frame_stats(snaps, trace_mode=0, require_stamp=True)
            if row.get("frame") == int(index)]
    if len(rows) != 1:
        return None
    sweep.annotate_mask_provenance(rows, log.read_text(errors="replace"),
                                   require_alpha_tags=True, require_alpha_trace=True,
                                   require_color=True, require_depth_evidence=True,
                                   require_alpha_overflow=True)
    row = rows[0]
    errors = ("mask_error", "geometry_mask_error", "reference_color_error", "mask_provenance_error")
    return row if row.get("mask_valid") and not any(key in row for key in errors) else None


def run_probe(binary: Path, overlay: Path, output: Path, level: str, timeout: float,
              snapshot: bool = False, watchdog_on_stall: bool = False,
              post_history: bool = False, ui_history: bool = False) -> dict:
    if shutil.disk_usage("/").free < MIN_START_FREE:
        raise RuntimeError("root volume is below the 550 MiB start guard")
    if not (overlay / "root").is_dir() or not (overlay / "data").is_dir():
        raise RuntimeError("overlay must contain root and data directories")
    lock_path = Path(tempfile.gettempdir()) / f"efbb-rt-capture-{os.getuid()}.lock"
    with lock_path.open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if subprocess.run(["pgrep", "-x", binary.name], stdout=subprocess.DEVNULL).returncode == 0:
            raise RuntimeError("a game instance is already running")
        run = Path(tempfile.mkdtemp(prefix="efbb-color-probe-", dir=output))
        log, pad = run / "run.log", run / "pad"
        pad.touch()
        (run / "tmp").mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
        env.update({"XDG_DATA_HOME": str(overlay / "data"), "TMPDIR": str(run / "tmp") + os.sep,
                    "RECOMP_PAD_LIVE": str(pad),
                    "RECOMP_HYBRID_RT": "1", "RECOMP_RT_COLOR_HISTORY": "1",
                    "RECOMP_RT_COLOR_HISTORY_INTERVAL": "1", "RECOMP_RT_DEPTH_PROVENANCE": "1",
                    "RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW": "1", "RECOMP_RT_DIAG_BUILD_BUDGET": "64",
                    "RECOMP_RT_FRAME_DIAG": "1", "RECOMP_PRESENT_FPS_LOG": "1", "SDL_AUDIODRIVER": "dummy"})
        if watchdog_on_stall:
            env["RECOMP_WATCHDOG_TRIGGER"] = str(run / "watchdog.trigger")
        if post_history:
            env["RECOMP_RT_POST_HISTORY"] = "1"
        if ui_history:
            env["RECOMP_RT_UI_HISTORY"] = "1"
        if snapshot:
            (run / "snaps").mkdir()
            env.update({"RECOMP_METAL_SNAP_DIR": str(run / "snaps"),
                        "RECOMP_METAL_SNAP_TRIGGER": str(run / "snap.trigger"),
                        "RECOMP_METAL_SNAP_RT_AB": "1", "RECOMP_METAL_SNAP_MASK": "1",
                        "RECOMP_METAL_SNAP_RT_REFERENCE": "1", "RECOMP_RT_DIAG_GEOMETRY_AB": "1",
                        "RECOMP_RT_DIAG_ALPHA_AB": "1", "RECOMP_RT_DIAG_STAMP": "1"})
        start = time.monotonic()
        result = {"valid": False, "reason": "timeout", "level": level, "log": str(log),
                  "binary_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(),
                  "probe_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest()}
        with log.open("wb") as stream:
            proc = subprocess.Popen([str(binary), "--level", level], cwd=overlay / "root",
                                    env=env, stdout=stream, stderr=subprocess.STDOUT)
        map_offset = None
        action_sent = False
        ready_time = None
        ready_offset = None
        ready_fps_count = 0
        ready_fps_seen = None
        ack_time = None
        settle_offset = None
        presses = 0
        next_press = start + 20
        try:
            while time.monotonic() - start < timeout:
                if proc.poll() is not None:
                    result["reason"] = f"game exited: {proc.returncode}"
                    break
                if shutil.disk_usage("/").free < MIN_RUN_FREE:
                    result["reason"] = "root volume crossed 360 MiB stop guard"
                    break
                raw = log.read_bytes()
                text = raw.decode("latin-1")
                maps = list(MAP.finditer(text))
                if map_offset is None and maps and maps[-1].group(1).lower() == level.lower():
                    map_offset = maps[-1].end()
                if map_offset is not None:
                    after_map = text[map_offset:]
                    if any(name.lower() != level.lower() for name in MAP.findall(after_map)):
                        result["reason"] = "scene changed"
                        break
                    if ready_time is None and level_ready(after_map, level):
                        ready_time = time.monotonic()
                        ready_offset = len(raw)
                        result["readiness_evidence"] = "target package open and two fresh-frame reports"
                    if not action_sent and ready_time is not None:
                        recent_fresh = FPS.findall(text[ready_offset:])
                        if len(recent_fresh) > ready_fps_count:
                            ready_fps_count = len(recent_fresh)
                            ready_fps_seen = time.monotonic()
                        if recent_fresh and float(recent_fresh[-1]) == 0:
                            result["reason"] = "fresh frames stopped before movement"
                            if watchdog_on_stall:
                                result["watchdog_dump_observed"] = request_watchdog(log, run / "watchdog.trigger", proc)
                            break
                        if (time.monotonic() - ready_time >= 5 and ready_fps_seen is not None and fresh_report_current(
                                recent_fresh, time.monotonic() - ready_fps_seen)):
                            with pad.open("a") as stream:
                                stream.write("lup:4000\n")
                            action_sent = True
                        elif time.monotonic() - ready_time >= 12:
                            result["reason"] = "no new fresh-frame report before movement"
                            break
                    if action_sent and ack_time is None and 'PAD: live "lup:4000"' in after_map:
                        ack_time = time.monotonic()
                    if ack_time is not None and settle_offset is None and time.monotonic() - ack_time >= 12:
                        settle_offset = len(raw)
                        result["window_offset"] = settle_offset
                    if settle_offset is not None:
                        window = text[settle_offset:]
                        fresh = FPS.findall(window)
                        if fresh and float(fresh[-1]) == 0:
                            result["reason"] = "fresh frames stopped after settling"
                            if watchdog_on_stall:
                                result["watchdog_dump_observed"] = request_watchdog(log, run / "watchdog.trigger", proc)
                            break
                        if trace_window_ready(window):
                            if snapshot:
                                index = capture_snapshot(run, log, proc, level, map_offset)
                                if index is None:
                                    result["reason"] = "snapshot incomplete or no fresh frame after capture"
                                    break
                                provenance = snapshot_provenance(run / "snaps", log, index)
                                if provenance is None:
                                    result["reason"] = "snapshot mask or producer provenance failed"
                                    break
                                result["snapshot_index"] = index
                                result["snaps"] = str(run / "snaps")
                                result["snapshot_provenance"] = provenance
                            result["valid"] = True
                            result["reason"] = "new trace and fresh-frame reports after settling"
                            break
                        if time.monotonic() - ack_time >= 22:
                            result["reason"] = "no fresh trace window after settling"
                            break
                elif time.monotonic() >= next_press and text.count('PAD: live "a:500"') >= presses:
                    with pad.open("a") as stream:
                        stream.write("a:500\n")
                    presses += 1
                    next_press = time.monotonic() + 3.5
                time.sleep(0.5)
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            result["seconds"] = round(time.monotonic() - start, 1)
            (run / "summary.json").write_text(json.dumps(result, indent=2) + "\n")
        return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--overlay", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--level", default="Pa2_Diner")
    parser.add_argument("--timeout", type=float, default=105)
    parser.add_argument("--snapshot", action="store_true", help="preserve a complete RT comparison set")
    parser.add_argument("--watchdog-on-stall", action="store_true", help="request a guest stack when fresh frames stop")
    parser.add_argument("--post-history", action="store_true", help="log bounded details of draws after the last color-target sample")
    parser.add_argument("--ui-history", action="store_true", help="log UI exclusion origins relative to the presented target")
    args = parser.parse_args()
    try:
        result = run_probe(args.binary.resolve(), args.overlay.resolve(), args.output.resolve(), args.level, args.timeout,
                           args.snapshot, args.watchdog_on_stall, args.post_history, args.ui_history)
    except (OSError, RuntimeError) as error:
        result = {"valid": False, "reason": str(error), "level": args.level}
    print(json.dumps(result))
    return 0 if result["valid"] else 1


if __name__ == "__main__":
    sys.exit(main())
