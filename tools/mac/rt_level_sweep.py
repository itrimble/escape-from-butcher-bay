#!/usr/bin/env python3
"""Capture RT A/B pairs after level switching using disposable overlays.
Shared config and saves are untouched; select the largest RT contribution.
Set EFBB_RT_TRACE_DIAG=1..9 to capture diagnostic masks instead of shadows.
For mode 5, EFBB_RT_DIAG_STAMP=1 embeds the producing RT frame in each mask.
EFBB_RT_DIAG_ALPHA_AB=1 requests the mode-5 alpha-tested-draw comparison.
EFBB_RT_DIAG_ALPHA_TRACE=1 requests the experimental sampled-alpha comparison.
EFBB_RT_DIAG_ALPHA_SHADOW=1 requests an experimental mode-4 shadow-ray comparison.
EFBB_RT_EXPERIMENTAL_ALPHA_SHADOW=1 compares filtered sampled-alpha shadows with opaque shadows.
"""
import argparse
from contextlib import contextmanager
import fcntl
from functools import wraps
import hashlib
import json
import math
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
@contextmanager
def capture_lock():
    """Serialize cooperating sweep invocations, including overlay preparation."""
    path = Path(tempfile.gettempdir()) / f"efbb-rt-capture-{os.getuid()}.lock"
    fd = os.open(path, os.O_CREAT | os.O_RDWR | getattr(os, "O_NOFOLLOW", 0), 0o600)
    try:
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as exc:
            raise RuntimeError("another RT capture holds the capture lock") from exc
        yield
    finally:
        os.close(fd)
def exclusive_capture(fn):
    @wraps(fn)
    def wrapped(*args, **kwargs):
        with capture_lock():
            return fn(*args, **kwargs)
    return wrapped
def exclusive_session(fn):
    @wraps(fn)
    def wrapped(*args, **kwargs):
        with capture_lock():
            yield from fn(*args, **kwargs)
    return wrapped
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
    if os.environ.get("EFBB_RT_DEPTH_PROVENANCE") == "1":
        env["RECOMP_RT_DEPTH_PROVENANCE"] = "1"
    if os.environ.get("EFBB_RT_TRACE_DIAG") in ("1", "2", "3", "4", "5", "6", "7", "8", "9"):
        env["RECOMP_RT_TRACE_DIAG"] = os.environ["EFBB_RT_TRACE_DIAG"]
    if os.environ.get("EFBB_RT_TRACE_DIAG") == "5" and os.environ.get("EFBB_RT_DIAG_STAMP") == "1":
        env["RECOMP_RT_DIAG_STAMP"] = "1"
        env["RECOMP_RT_FRAME_DIAG"] = "1"
    if os.environ.get("EFBB_RT_TRACE_DIAG") == "5" and os.environ.get("EFBB_RT_DIAG_ALPHA_AB") == "1":
        env["RECOMP_RT_DIAG_ALPHA_AB"] = "1"
        env["RECOMP_RT_DIAG_GEOMETRY_AB"] = "1"
        env["RECOMP_RT_DIAG_STAMP"] = "1"
        env["RECOMP_RT_FRAME_DIAG"] = "1"
        if os.environ.get("EFBB_RT_DIAG_ALPHA_TRACE") == "1":
            env["RECOMP_RT_DIAG_ALPHA_SNAPSHOT"] = "1"
            env["RECOMP_RT_DIAG_ALPHA_TRACE"] = "1"
    if (os.environ.get("EFBB_RT_TRACE_DIAG") == "4" and
            os.environ.get("EFBB_RT_DIAG_ALPHA_AB") == "1" and
            os.environ.get("EFBB_RT_DIAG_ALPHA_SHADOW") == "1"):
        env.update({"RECOMP_RT_DIAG_ALPHA_AB": "1", "RECOMP_RT_DIAG_GEOMETRY_AB": "1",
                    "RECOMP_RT_DIAG_ALPHA_SNAPSHOT": "1", "RECOMP_RT_DIAG_ALPHA_SHADOW": "1",
                    "RECOMP_RT_DIAG_STAMP": "1", "RECOMP_RT_FRAME_DIAG": "1"})
    if (os.environ.get("EFBB_RT_TRACE_DIAG", "0") in ("", "0") and
            os.environ.get("EFBB_RT_EXPERIMENTAL_ALPHA_SHADOW") == "1"):
        env.update({"RECOMP_RT_DIAG_ALPHA_AB": "1", "RECOMP_RT_DIAG_GEOMETRY_AB": "1",
                    "RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW": "1",
                    "RECOMP_RT_DIAG_STAMP": "1", "RECOMP_RT_FRAME_DIAG": "1",
                    "RECOMP_METAL_SNAP_RT_REFERENCE": "1"})
    return env
def other_instance() -> bool:
    out = subprocess.run(["pgrep", "-x", wh.BIN.name],
                         capture_output=True).stdout
    return bool(out.strip())


def snapshot_pair_complete(snaps: Path, index: str, require_reference: bool = False) -> bool:
    """A filename can appear before its writer has finished the bitmap."""
    try:
        suffixes = (".bmp", "_rt_off.bmp", "_rt_on.bmp")
        if require_reference:
            suffixes += ("_rt_reference.bmp",)
        for suffix in suffixes:
            with Image.open(snaps / f"snap_{index}{suffix}") as image:
                image.load()
        return True
    except (OSError, ValueError):
        return False


def pulse_snapshot(snaps: Path, trigger: Path, proc, timeout: float = 8.0,
                   require_reference: bool = False) -> bool:
    """Stop the trigger after a new file appears, then wait for complete BMPs."""
    before = {p.name for p in snaps.glob("snap_*_rt_on.bmp")}
    deadline = time.monotonic() + timeout
    trigger.touch()
    candidate = None
    try:
        while time.monotonic() < deadline and proc.poll() is None:
            new = sorted(p.name for p in snaps.glob("snap_*_rt_on.bmp") if p.name not in before)
            if new:
                match = re.fullmatch(r"snap_(\d+)_rt_on\.bmp", new[0])
                if match:
                    candidate = match.group(1)
                    break
            time.sleep(0.05)
    finally:
        trigger.unlink(missing_ok=True)
    while candidate and time.monotonic() < deadline and proc.poll() is None:
        if snapshot_pair_complete(snaps, candidate, require_reference):
            return True
        time.sleep(0.05)
    return False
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
def server_package_open_end(log_text: str, level: str) -> int | None:
    """Return the end of a successful target package open, not a load-complete signal."""
    return cap.server_package_open_end(log_text, level)
def confirm_fresh_after_capture(record: dict, log: Path, proc, timeout: float = 4.0,
                                stage: str = "capture", map_since: int | None = None) -> None:
    """Require a new FPS report after a stage, not an earlier healthy sample."""
    if not record.get("capture_ready"):
        return
    offset = log.stat().st_size
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and proc.poll() is None:
        raw = log.read_bytes()
        recent = raw[offset:].decode("latin-1", errors="ignore")
        map_start = offset if map_since is None else map_since
        maps = re.findall(r"\[WARP\] scene ready -> (\S+)",
                          raw[map_start:].decode("latin-1", errors="ignore"), re.IGNORECASE)
        if any(name.lower() != record["level"].lower() for name in maps):
            record["loaded"] = False
            record["capture_ready"] = False
            record["note"] = f"scene changed after {stage}"
            return
        fresh = re.findall(r"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps",
                           recent)
        if fresh:
            if float(fresh[-1]) > 0 and proc.poll() is None:
                return
            break
        time.sleep(0.2)
    record["loaded"] = False
    record["capture_ready"] = False
    record["note"] = f"no fresh frames reported after {stage}"
def pad_press_consumed(log_text: str, presses: int) -> bool:
    """Do not queue startup presses while the guest is not consuming input."""
    return log_text.count('PAD: live "a:500"') >= presses
@exclusive_capture
def capture(level: str, timeout: float, diag: bool = False) -> dict:
    if other_instance():
        raise RuntimeError("another game instance is already running")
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
    result = {"level": level, "run": str(run), "loaded": False, "active_map_seen": False, "server_package_opened": False, "capture_ready": False, "fps": None,
              "binary_sha256": binary_sha256, "note": ""}
    t0 = time.monotonic()
    with log.open("wb") as out:
        proc = subprocess.Popen([str(wh.BIN), "--level", level], cwd=str(root), env=env,
                                stdout=out, stderr=subprocess.STDOUT)
    try:
        marker = re.compile(r"\[WARP\] scene ready -> (\S+)", re.IGNORECASE)
        deadline = t0 + 200.0 + timeout
        next_press = t0 + 20.0
        presses = 0
        while time.monotonic() < deadline:
            window = log.read_bytes().decode("latin-1")
            maps = list(marker.finditer(window))
            if maps and maps[-1].group(1).lower() == level.lower():
                marker_end = maps[-1].end()
                result["loaded"] = True
                result["active_map_seen"] = True
                break
            if proc.poll() is not None:
                break
            if time.monotonic() >= next_press and pad_press_consumed(window, presses):
                cap.press(pad, "a:500")
                presses += 1
                next_press = time.monotonic() + 3.5
            time.sleep(0.4)
        if result["loaded"]:
            before = marker_end
            deadline = time.monotonic() + 35.0
            while time.monotonic() < deadline:
                recent = tail(log, before)
                if any(name.lower() != level.lower() for name in marker.findall(recent)):
                    result["note"] = "scene changed during settling"
                    break
                opened = server_package_open_end(recent, level)
                result["server_package_opened"] = opened is not None
                vals = re.findall(r"presented ([\d.]+) fps, guest [\d.]+ fps, fresh ([\d.]+) fps", recent[opened:]) if opened is not None else []
                if opened is not None and len(vals) >= 2 and all(float(fresh) > 0 for _, fresh in vals[-2:]):
                    result["capture_ready"] = True
                    result["readiness_evidence"] = "map request, server package open, and fresh frames; scene identity and load completion unverified"
                    break
                if proc.poll() is not None:
                    break
                time.sleep(0.5)
            if not result["capture_ready"] or proc.poll() is not None:
                result["loaded"] = False
                result["capture_ready"] = False
                result["note"] = result["note"] or "target server package not opened or no fresh frames after package open"
                return result
            time.sleep(5.0)
            if proc.poll() is not None:
                result["loaded"] = False
                result["capture_ready"] = False
                result["note"] = "game exited before capture"
                return result
            maps = marker.findall(log.read_text(errors="ignore"))
            changed = marker.findall(tail(log, before))
            if (not maps or maps[-1].lower() != level.lower() or
                    any(name.lower() != level.lower() for name in changed)):
                result["loaded"] = False
                result["capture_ready"] = False
                result["note"] = "scene changed before capture"
                return result
            # Capture only after the active-map event and settling. Pulse the
            # trigger to avoid writing full-resolution images every frame.
            trigger = run / "snap.trigger"
            complete_snapshots = 0
            for _ in range(3):
                complete_snapshots += bool(pulse_snapshot(snaps, trigger, proc,
                    require_reference=env.get("RECOMP_METAL_SNAP_RT_REFERENCE") == "1"))
                time.sleep(2.0)
            if not complete_snapshots:
                result["capture_ready"] = False
                result["note"] = "no complete snapshot pair was written"
                return result
            vals = [float(v) for v in
                    re.findall(r"presented ([\d.]+) fps", tail(log, before))]
            result["fps"] = vals[-6:]
            maps = marker.findall(log.read_text(errors="ignore"))
            changed = marker.findall(tail(log, before))
            if not maps or maps[-1].lower() != level.lower() or any(
                    name.lower() != level.lower() for name in changed):
                result["loaded"] = False
                result["capture_ready"] = False
                result["note"] = "scene changed during capture"
            elif proc.poll() is not None:
                result["loaded"] = False
                result["capture_ready"] = False
                result["note"] = "game exited during capture"
            cap.confirm_ab_capture(result, snaps)
            confirm_fresh_after_capture(result, log, proc, map_since=before)
        else:
            result["note"] = "requested scene not observed"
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
@exclusive_session
def capture_session(todo: list[str], timeout: float, diag: bool = False,
                    clip_seconds: float = 0.0, clip_stride: int = 6,
                    clip_pad: str = "", pre_capture_pad: str = "", settle_seconds: float = 0.0):
    """Boot once, then use named in-session warps and keep each level's frames separate."""
    if not math.isfinite(settle_seconds) or not 0 <= settle_seconds <= 60:
        raise ValueError("settle_seconds must be finite and between 0 and 60")
    if other_instance():
        raise RuntimeError("another game instance is already running")
    run = Path(tempfile.mkdtemp(prefix="efbb-rt-session-"))
    snaps = run / "snaps"
    snaps.mkdir()
    root = wh.prepare_overlay(run, todo[0])
    cap.clone_saves(run / "data")
    log = run / "run.log"
    keys = root / "hotkeys"
    env = env_for(root, run / "data", snaps, diag)
    env["RECOMP_HOTKEY_LIVE"] = str(keys)
    if clip_seconds:
        env["RECOMP_METAL_SNAP_STRIDE"] = str(clip_stride)
    digest = hashlib.sha256(wh.BIN.read_bytes()).hexdigest()
    marker = re.compile(r"\[WARP\] scene ready -> (\S+)", re.IGNORECASE)
    with log.open("wb") as out:
        proc = subprocess.Popen([str(wh.BIN), "--level", todo[0]], cwd=str(root),
                                env=env, stdout=out, stderr=subprocess.STDOUT)
    try:
        for index, level in enumerate(todo):
            record = {"level": level, "run": str(run), "loaded": False, "active_map_seen": False, "server_package_opened": False,
                      "capture_ready": False, "fps": None,
                      "binary_sha256": digest, "note": "", "session": True}
            start_offset = log.stat().st_size if index else 0
            if index:
                cap.press(keys, "warp:" + level)
            deadline = time.monotonic() + (200.0 + timeout if index == 0 else timeout)
            next_press = time.monotonic() + 20.0
            presses = 0
            marker_end = None
            while time.monotonic() < deadline and proc.poll() is None:
                raw = log.read_bytes()
                events = list(marker.finditer(raw[start_offset:].decode("latin-1")))
                if events and events[-1].group(1).lower() == level.lower():
                    marker_end = start_offset + events[-1].end()
                    record["loaded"] = True
                    record["active_map_seen"] = True
                    break
                if (index == 0 and time.monotonic() >= next_press and
                        pad_press_consumed(raw.decode("latin-1"), presses)):
                    cap.press(root / "pad", "a:500")
                    presses += 1
                    next_press = time.monotonic() + 3.5
                time.sleep(0.4)
            if marker_end is None:
                record["note"] = "requested active-map event not observed after warp"
                yield record
                break
            deadline = time.monotonic() + 35.0
            while time.monotonic() < deadline and proc.poll() is None:
                raw = log.read_bytes()
                events = marker.findall(raw[marker_end:].decode("latin-1"))
                if any(event.lower() != level.lower() for event in events):
                    record["note"] = "scene changed during settling"
                    break
                recent = raw[marker_end:].decode("latin-1")
                opened = server_package_open_end(recent, level)
                record["server_package_opened"] = opened is not None
                fresh = re.findall(r"\[FBWIN\] presented [\d.]+ fps, guest [\d.]+ fps, fresh ([\d.]+) fps",
                                   recent[opened:]) if opened is not None else []
                if opened is not None and len(fresh) >= 2 and all(float(v) > 0 for v in fresh[-2:]):
                    record["capture_ready"] = True
                    record["readiness_evidence"] = "map request, server package open, and fresh frames; scene identity and load completion unverified"
                    break
                time.sleep(0.5)
            if not record["capture_ready"] or proc.poll() is not None:
                record["loaded"] = False
                record["capture_ready"] = False
                record["note"] = record["note"] or "target server package not opened or no fresh frames after package open"
                yield record
                break
            time.sleep(5.0)
            events = marker.findall(log.read_bytes()[marker_end:].decode("latin-1"))
            if proc.poll() is not None or any(event.lower() != level.lower() for event in events):
                record["loaded"] = False
                record["capture_ready"] = False
                record["note"] = "game exited or scene changed before capture"
                yield record
                break
            if pre_capture_pad:
                action = re.fullmatch(r"[a-z0-9_]+:(\d+)", pre_capture_pad)
                if not action or not 0 < int(action.group(1)) <= 30000:
                    raise ValueError("invalid pre-capture pad action")
                action_offset = log.stat().st_size
                cap.press(root / "pad", pre_capture_pad)
                deadline = time.monotonic() + 10.0
                ack = f'PAD: live "{pre_capture_pad}"'
                while time.monotonic() < deadline and proc.poll() is None:
                    if ack in tail(log, action_offset):
                        break
                    time.sleep(0.2)
                else:
                    record["loaded"] = False
                    record["capture_ready"] = False
                    record["note"] = "pre-capture input was not acknowledged"
                    yield record
                    break
                record["pre_capture_pad"] = pre_capture_pad
                record["pre_capture_input_ack"] = True
                time.sleep(int(action.group(1)) / 1000.0 + 1.0)
                action_events = marker.findall(tail(log, action_offset))
                if proc.poll() is not None or any(event.lower() != level.lower() for event in action_events):
                    record["loaded"] = False
                    record["capture_ready"] = False
                    record["note"] = "game exited or scene changed during pre-capture input"
                    yield record
                    break
                confirm_fresh_after_capture(record, log, proc, stage="pre-capture input",
                                            map_since=marker_end)
                if not record["capture_ready"]:
                    yield record
                    break
            if settle_seconds:
                time.sleep(settle_seconds)
                events = marker.findall(log.read_bytes()[marker_end:].decode("latin-1"))
                if proc.poll() is not None or any(event.lower() != level.lower() for event in events):
                    record["loaded"] = False
                    record["capture_ready"] = False
                    record["note"] = "game exited or scene changed during extra settling"
                    yield record
                    break
                confirm_fresh_after_capture(record, log, proc, stage="extra settling",
                                            map_since=marker_end)
                if not record["capture_ready"]:
                    yield record
                    break
                record["settle_seconds"] = settle_seconds
            existing = {p.name for p in snaps.iterdir()}
            trigger = run / "snap.trigger"
            complete_snapshots = 0
            for _ in range(3):
                complete_snapshots += bool(pulse_snapshot(snaps, trigger, proc,
                    require_reference=env.get("RECOMP_METAL_SNAP_RT_REFERENCE") == "1"))
                time.sleep(2.0)
            if not complete_snapshots:
                record["capture_ready"] = False
                record["note"] = "no complete snapshot pair was written"
                yield record
                break
            if clip_seconds and proc.poll() is None:
                before_clip = {p.name for p in snaps.iterdir()}
                clip_log_offset = log.stat().st_size
                clip_start = time.monotonic()
                trigger.touch()
                if clip_pad:
                    cap.press(root / "pad", clip_pad)
                time.sleep(clip_seconds)
                trigger.unlink(missing_ok=True)
                record["clip_capture_seconds"] = time.monotonic() - clip_start
                record["clip_pad"] = clip_pad
                time.sleep(2.0)  # allow the final in-flight file to finish
                if clip_pad:
                    record["clip_input_ack"] = f'PAD: live "{clip_pad}"' in tail(log, clip_log_offset)
                record["clip_frames"] = sorted(
                    (p.name for p in snaps.iterdir()
                     if p.name not in before_clip and re.fullmatch(r"snap_\d+\.bmp", p.name)),
                    key=lambda name: int(name[5:-4]))
            raw = log.read_bytes()
            events = marker.findall(raw[marker_end:].decode("latin-1"))
            if proc.poll() is not None or any(event.lower() != level.lower() for event in events):
                record["loaded"] = False
                record["capture_ready"] = False
                record["note"] = "game exited or scene changed during capture"
            level_snaps = run / f"level-{index:02d}"
            level_snaps.mkdir()
            for path in snaps.iterdir():
                if path.name not in existing and path.is_file():
                    try:
                        os.link(path, level_snaps / path.name)
                    except OSError:
                        shutil.copy2(path, level_snaps / path.name)
            cap.confirm_ab_capture(record, level_snaps)
            confirm_fresh_after_capture(record, log, proc, map_since=marker_end)
            record["snaps"] = str(level_snaps)
            record["fps"] = [float(v) for v in re.findall(
                r"presented ([\d.]+) fps", raw[marker_end:].decode("latin-1"))][-6:]
            yield record
            if not record["capture_ready"]:
                break
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        shutil.copy2(log, run / "run.kept.log")
def mode5_mask_frame(mask: np.ndarray) -> int | None:
    """Decode the optional mode-5 producer marker, not color provenance."""
    if mask.ndim != 2 or mask.shape[0] < 1 or mask.shape[1] < 8:
        return None
    marker = bytes(mask[0, :8])
    if marker[:4] != b"RT5\x01":
        return None
    return int.from_bytes(marker[4:], "little")


def annotate_mask_provenance(frames: list[dict], log_text: str,
                             require_alpha_tags: bool = False,
                             require_alpha_trace: bool = False,
                             require_color: bool = False,
                             require_depth_evidence: bool = False,
                             require_alpha_overflow: bool = False) -> None:
    """Join GPU-stamped masks and optional color-snapshot marker to the publish event."""
    published = {}
    for seq, frame, tail_text in re.findall(r"\[RT FRAME\] seq=(\d+) frame=(\d+)([^\r\n]*)", log_text):
        alpha = re.search(r"\balpha_(?:tagged|instances)=(\d+)", tail_text)
        snapshots_count = re.search(r"\balpha_snapshots=(\d+)", tail_text)
        trace = re.search(r"\balpha_trace=(\d+)", tail_text)
        overflow = re.search(r"\balpha_overflow=(\d+)", tail_text)
        published[int(seq)] = (int(frame), int(alpha.group(1)) if alpha else None,
                               int(snapshots_count.group(1)) if snapshots_count else None,
                               int(trace.group(1)) if trace else None,
                               int(overflow.group(1)) if overflow else None)
    snapshots = {int(index): (int(seq), int(mask), int(ref), int(color) if color else None)
                 for index, seq, mask, ref, color in re.findall(
                     r"\[RT SNAP\] index=(\d+) seq=(\d+) mask_frame=(-?\d+) ref_frame=(-?\d+)(?: color_frame=(-?\d+))?",
                     log_text)}
    depths = {int(frame): {"source": source, "writes_since_reset": int(writes),
                           "latest_depth_match": depth_match == "1", "latest_color_target_match": color_match == "1"}
              for frame, source, writes, depth_match, color_match in re.findall(
                  r"\[RT DEPTH PROVENANCE\] frame=(\d+) source=(saved|current) writes_since_reset=(\d+) "
                  r"latest_depth_match=([01]) latest_color_target_match=([01])", log_text)}
    for row in frames:
        event = snapshots.get(row["frame"])
        if not event or event[0] not in published:
            row["mask_provenance_error"] = "published frame or stamped snapshot event missing"
            continue
        seq, logged_mask, logged_ref, logged_color = event
        published_frame, alpha_count, snapshots_count, trace, overflow = published[seq]
        expected = published_frame & 0xFFFFFFFF
        row["published_seq"] = seq
        row["published_rt_frame"] = published_frame
        if published_frame in depths:
            row["depth_provenance"] = depths[published_frame]
        elif require_depth_evidence:
            row["mask_provenance_error"] = "depth provenance event missing"
            continue
        if require_alpha_tags:
            row["alpha_tagged_instances"] = alpha_count
            if alpha_count is None:
                row["mask_provenance_error"] = "alpha-tag count missing from published frame"
                continue
        if require_alpha_trace:
            row["alpha_snapshots"] = snapshots_count
            row["alpha_trace_active"] = trace == 1
            if require_alpha_overflow and overflow is None:
                row["mask_provenance_error"] = "alpha material overflow evidence missing"
                continue
            if overflow is not None:
                row["alpha_overflow"] = overflow
                if overflow:
                    row["mask_provenance_error"] = "alpha material table overflow; some instances use opaque fallback"
                    continue
            if trace != 1 or not snapshots_count or row.get("reference_mask_frame") is None:
                row["mask_provenance_error"] = "alpha trace, material snapshots or reference mask missing"
                continue
            if alpha_count is not None and alpha_count != snapshots_count:
                row["mask_provenance_error"] = "tagged alpha instances and material snapshots differ"
                continue
        if logged_color is not None:
            row["color_frame"] = logged_color
            row["color_marker_matches_published_frame"] = logged_color == expected
        if require_color and logged_color != expected:
            row["mask_provenance_error"] = "color-snapshot marker missing or differs from published frame"
            continue
        actual = row.get("mask_frame")
        reference = row.get("reference_mask_frame")
        if actual != expected or logged_mask != actual or (
                reference is not None and (reference != actual or logged_ref != reference)):
            row["mask_provenance_error"] = "mask producer differs from published RT frame or snapshot log"
        else:
            row["mask_matches_published_rt_frame"] = True
            if row.get("color_marker_matches_published_frame"):
                row["mask_frame_scope"] = "mask and color-snapshot producer match; scene and source-depth association unverified"


def frame_stats(snaps: Path, min_frame: int = 0, trace_mode: int = 0,
                require_stamp: bool = False) -> list[dict]:
    out = []
    for off in sorted(snaps.glob("snap_*_rt_off.bmp")):
        match = re.fullmatch(r"snap_(\d+)_rt_off\.bmp", off.name)
        if not match:
            continue
        idx = match.group(1)
        if int(idx) < min_frame:
            continue
        on = snaps / f"snap_{idx}_rt_on.bmp"
        if not on.is_file():
            continue
        try:
            a = np.asarray(Image.open(off).convert("RGB")).astype(np.float32)
            b = np.asarray(Image.open(on).convert("RGB")).astype(np.float32)
        except OSError:
            # Skip partial frames still being written or interrupted by exit.
            continue
        if a.shape != b.shape:
            continue
        delta = np.abs(b - a)
        row = {"frame": int(idx), "delta_mean": float(delta.mean()),
               "delta_max": float(delta.max()), "changed_pct": float(
                   (delta.max(axis=2) > 6).mean() * 100.0),
               "mean_luminance": float(a.mean()),
               "bright_pixel_pct": float((a.max(axis=2) > 16).mean() * 100.0)}
        reference_color = snaps / f"snap_{idx}_rt_reference.bmp"
        if reference_color.is_file():
            try:
                ref_rgb = np.asarray(Image.open(reference_color).convert("RGB")).astype(np.float32)
                if ref_rgb.shape != b.shape:
                    row["reference_color_error"] = "reference color dimensions do not match"
                else:
                    color_delta = np.abs(b - ref_rgb)
                    row["alpha_reference_color_delta_mean"] = float(color_delta.mean())
                    row["alpha_reference_color_delta_max"] = float(color_delta.max())
                    row["alpha_reference_color_changed_pct"] = float((color_delta.max(axis=2) > 1).mean() * 100.0)
            except OSError:
                row["reference_color_error"] = "unreadable reference color"
        mask = snaps / f"snap_{idx}_mask.pgm"
        if mask.is_file():
            try:
                m = np.asarray(Image.open(mask).convert("L"))
                if m.shape != ((a.shape[0] + 1) // 2, (a.shape[1] + 1) // 2):
                    row["mask_error"] = "mask dimensions do not match A/B pair"
                else:
                    row["mask_valid"] = True
                    if trace_mode == 0:
                        stamp = mode5_mask_frame(m) if require_stamp else None
                        if require_stamp and stamp is None:
                            row["mask_valid"] = False
                            row["mask_error"] = "required mask producer marker missing"
                            out.append(row)
                            continue
                        if stamp is not None:
                            row["mask_frame"] = stamp
                            row["mask_frame_scope"] = "RT mask only; color frame is not verified"
                        mask_values = m.ravel()[8:] if stamp is not None else m.ravel()
                        row["occluded_pct"] = float((mask_values < 128).mean() * 100.0)
                        reference = snaps / f"snap_{idx}_static_mask.pgm"
                        if reference.is_file():
                            try:
                                static_mask = np.asarray(Image.open(reference).convert("L"))
                                if static_mask.shape != m.shape:
                                    row["geometry_mask_error"] = "reference mask dimensions do not match"
                                else:
                                    ref_stamp = mode5_mask_frame(static_mask) if require_stamp else None
                                    if require_stamp:
                                        row["reference_mask_frame"] = ref_stamp
                                    if require_stamp and ref_stamp != stamp:
                                        row["geometry_mask_error"] = "mask producer frames do not match"
                                        out.append(row)
                                        continue
                                    ref_values = static_mask.ravel()[8:] if stamp is not None else static_mask.ravel()
                                    geom_delta = mask_values.astype(np.int16) - ref_values.astype(np.int16)
                                    row["geometry_changed_pct"] = float((np.abs(geom_delta) > 1).mean() * 100.0)
                                    row["geometry_darker_pct"] = float((geom_delta < -1).mean() * 100.0)
                                    row["geometry_lighter_pct"] = float((geom_delta > 1).mean() * 100.0)
                            except OSError:
                                row["geometry_mask_error"] = "unreadable reference mask"
                    elif trace_mode == 2:
                        row["mask_kind"] = "packed_depth_bytes"
                    elif trace_mode in (6, 7):
                        row["mask_kind"] = "quantized_ray_distance"
                        row["distance_hit_count"] = int(((m > 0) & (m < 255)).sum())
                        row["distance_miss_count"] = int((m == 255).sum())
                        row["distance_skipped_count"] = int((m == 0).sum())
                        reference = snaps / f"snap_{idx}_static_mask.pgm"
                        if reference.is_file():
                            try:
                                ref = np.asarray(Image.open(reference).convert("L"))
                                if ref.shape != m.shape:
                                    row["geometry_mask_error"] = "reference mask dimensions do not match"
                                else:
                                    both = (m > 0) & (m < 255) & (ref > 0) & (ref < 255)
                                    row["distance_both_hit_count"] = int(both.sum())
                                    row["distance_primary_nearer_count"] = int((both & (m < ref)).sum())
                                    row["distance_reference_nearer_count"] = int((both & (ref < m)).sum())
                                    row["distance_quantized_tie_count"] = int((both & (ref == m)).sum())
                            except OSError:
                                row["geometry_mask_error"] = "unreadable reference mask"
                    else:
                        row["mask_kind"] = ("camera_depth_alignment" if trace_mode == 5 else
                                            "new_shadow_hit_identity" if trace_mode == 9 else
                                            "camera_shadow_identity" if trace_mode == 8 else "ray_classification")
                        stamp = mode5_mask_frame(m) if trace_mode == 5 or require_stamp else None
                        if require_stamp and stamp is None:
                            row["mask_valid"] = False
                            row["mask_error"] = "required mask producer marker missing"
                            out.append(row)
                            continue
                        values = m.ravel()[8:] if stamp is not None else m.ravel()
                        if stamp is not None:
                            row["mask_frame"] = stamp
                            row["mask_frame_scope"] = "RT mask only; color frame is not verified"
                        codes, counts = np.unique(values, return_counts=True)
                        row["classification_counts"] = {str(int(k)): int(v) for k, v in zip(codes, counts)}
                        if trace_mode == 5:
                            row["camera_depth_match_pct"] = float((values == 223).mean() * 100.0) if values.size else 0.0
                        elif trace_mode in (8, 9):
                            row["same_triangle_count"] = int((m == 224).sum())
                        else:
                            row["ray_hit_pct"] = float((m == 223).mean() * 100.0)
                        reference = snaps / f"snap_{idx}_static_mask.pgm"
                        if reference.is_file():
                            try:
                                static_mask = np.asarray(Image.open(reference).convert("L"))
                                if static_mask.shape != m.shape:
                                    row["geometry_mask_error"] = "reference mask dimensions do not match"
                                else:
                                    ref_stamp = mode5_mask_frame(static_mask) if trace_mode == 5 or require_stamp else None
                                    if stamp is not None or ref_stamp is not None:
                                        row["reference_mask_frame"] = ref_stamp
                                    if (stamp is not None or ref_stamp is not None) and stamp != ref_stamp:
                                        row["geometry_mask_error"] = "mask producer frames do not match"
                                        out.append(row)
                                        continue
                                    left = static_mask.ravel()[8:] if stamp is not None else static_mask.ravel()
                                    right = m.ravel()[8:] if stamp is not None else m.ravel()
                                    changed = left != right
                                    pairs, pair_counts = np.unique(
                                        np.stack((left[changed], right[changed]), axis=1),
                                        axis=0, return_counts=True)
                                    key = ("geometry_depth_transitions" if trace_mode == 5 else
                                           "geometry_identity_transitions" if trace_mode in (8, 9) else "geometry_ray_transitions")
                                    row[key] = {f"{int(pair[0])}->{int(pair[1])}": int(count)
                                                for pair, count in zip(pairs, pair_counts)}
                            except OSError:
                                row["geometry_mask_error"] = "unreadable reference mask"
            except OSError:
                row["mask_error"] = "unreadable mask"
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
    ap.add_argument("--in-session", action="store_true",
                    help="boot once and warp between levels in the same process")
    ap.add_argument("--clip-seconds", type=float, default=0,
                    help="also capture a short silent clip at each level (in-session only)")
    ap.add_argument("--clip-stride", type=int, default=6,
                    help="capture every Nth fresh frame during clips (default 6)")
    ap.add_argument("--clip-pad", default="",
                    help="optional pad action during each clip, e.g. lup:1200")
    ap.add_argument("--pre-capture-pad", default="",
                    help="in-session action before each capture, e.g. lup:1200")
    ap.add_argument("--settle-seconds", type=float, default=0,
                    help="extra in-session settling time after input, up to 60 seconds")
    ap.add_argument("--out", type=Path, required=True,
                    help="new results JSON; existing evidence is never overwritten")
    args = ap.parse_args()
    todo = args.levels or (levels() if args.all else None)
    if not todo:
        ap.error("pass --levels or --all")
    if args.clip_seconds < 0 or args.clip_seconds > 10 or args.clip_stride < 1:
        ap.error("--clip-seconds must be 0..10 and --clip-stride must be positive")
    if args.clip_seconds and not args.in_session:
        ap.error("--clip-seconds requires --in-session")
    if args.clip_pad and (not args.clip_seconds or not re.fullmatch(r"[a-z0-9_]+:\d+", args.clip_pad)):
        ap.error("--clip-pad requires a clip and a pad action such as lup:1200")
    if args.clip_pad and not 0 < int(args.clip_pad.split(":", 1)[1]) <= args.clip_seconds * 1000:
        ap.error("--clip-pad duration must fit within the clip")
    if args.pre_capture_pad and (not args.in_session or
            not re.fullmatch(r"[a-z0-9_]+:\d+", args.pre_capture_pad) or
            not 0 < int(args.pre_capture_pad.split(":", 1)[1]) <= 30000):
        ap.error("--pre-capture-pad requires --in-session and a duration of 1–30000 ms")
    if not math.isfinite(args.settle_seconds) or not 0 <= args.settle_seconds <= 60 or (
            args.settle_seconds and not args.in_session):
        ap.error("--settle-seconds requires --in-session and a value between 0 and 60")
    if args.clip_seconds and not shutil.which("ffmpeg"):
        ap.error("ffmpeg is required for clips")
    unknown = set(todo) - set(levels())
    if unknown:
        ap.error("unknown level(s): " + ", ".join(sorted(unknown)))
    todo = [l for l in todo if l not in args.skip]
    if args.out.exists():
        ap.error("--out already exists; choose a new results file")
    panel_dir = args.out.parent / args.out.stem
    if panel_dir.exists():
        ap.error("panel directory already exists; choose a new results file")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    results = []
    if args.in_session:
        if not wait_idle():
            print("[rt] another instance stayed up; stopping", flush=True)
            return 1
        records = capture_session(todo, args.timeout, args.diag,
                                  args.clip_seconds, args.clip_stride, args.clip_pad,
                                  args.pre_capture_pad, args.settle_seconds)
    else:
        def per_boot():
            for level in todo:
                if not wait_idle():
                    print(f"[rt] {level}: another instance stayed up; stopping", flush=True)
                    break
                yield capture(level, args.timeout, args.diag)
        records = per_boot()
    for rec in records:
        level = rec["level"]
        if rec.get("loaded") and rec.get("capture_ready"):
            diag_text = os.environ.get("EFBB_RT_TRACE_DIAG", "")
            trace_mode = int(diag_text) if diag_text in ("1", "2", "3", "4", "5", "6", "7", "8", "9") else 0
            alpha_filtered = trace_mode == 0 and os.environ.get("EFBB_RT_EXPERIMENTAL_ALPHA_SHADOW") == "1"
            alpha_shadow = (trace_mode == 4 and os.environ.get("EFBB_RT_DIAG_ALPHA_AB") == "1" and
                            os.environ.get("EFBB_RT_DIAG_ALPHA_SHADOW") == "1")
            alpha_ab = alpha_filtered or (trace_mode == 5 and os.environ.get("EFBB_RT_DIAG_ALPHA_AB") == "1") or alpha_shadow
            alpha_trace = alpha_filtered or alpha_shadow or (alpha_ab and os.environ.get("EFBB_RT_DIAG_ALPHA_TRACE") == "1")
            require_stamp = alpha_filtered or alpha_shadow or (trace_mode == 5 and (alpha_ab or os.environ.get("EFBB_RT_DIAG_STAMP") == "1"))
            stats = frame_stats(Path(rec["snaps"]), rec.get("warp_frame", 0), trace_mode,
                                require_stamp=require_stamp)
            if require_stamp:
                log_path = Path(rec["run"]) / "run.log"
                annotate_mask_provenance(stats, log_path.read_text(errors="replace") if log_path.exists() else "",
                                         require_alpha_tags=alpha_ab, require_alpha_trace=alpha_trace,
                                         require_color=alpha_trace,
                                         require_depth_evidence=os.environ.get("EFBB_RT_DEPTH_PROVENANCE") == "1",
                                         require_alpha_overflow=alpha_trace)
            if alpha_filtered:
                for row in stats:
                    if "alpha_reference_color_delta_mean" not in row:
                        row["reference_color_error"] = row.get("reference_color_error", "reference color missing")
            if alpha_ab:
                rec["geometry_reference"] = ("same geometry, filtered opaque shadows; primary uses experimental sampled alpha where supported"
                                             if alpha_filtered else "same geometry, forced opaque shadow ray; primary uses experimental sampled alpha where supported"
                                             if alpha_shadow else "same geometry, opaque camera ray; primary uses experimental sampled alpha where supported"
                                             if alpha_trace else "excludes tagged alpha-tested draws; texture alpha is not sampled")
            rec["frames"] = stats
            if stats:
                usable = [s for s in stats if s["mean_luminance"] >= 10.0 and
                          s["bright_pixel_pct"] >= 5.0 and
                          s.get("mask_valid") and not s.get("mask_provenance_error") and
                          not s.get("geometry_mask_error") and not s.get("reference_color_error")]
                rec["trace_diagnostic"] = bool(trace_mode)
                rec["trace_mode"] = trace_mode
                rec["capture_valid"] = bool(usable) and not rec["trace_diagnostic"]
                best = (usable or stats)[-1] if rec["trace_diagnostic"] else max(
                    usable or stats, key=lambda s: s["delta_mean"])
                rec["best"] = best
                if best["mean_luminance"] < 10.0 or best["bright_pixel_pct"] < 5.0:
                    rec["note"] = "very dark frame (brightness heuristic); RT coverage unverified"
                elif not best.get("mask_valid"):
                    rec["note"] = "no RT mask captured; RT coverage unverified"
                elif best["delta_mean"] < 0.05:
                    rec["note"] = "no measurable RT contribution in selected entry view"
                if rec["trace_diagnostic"]:
                    rec["note"] = "diagnostic mask, not a shadow comparison"
                else:
                    panel(Path(rec["snaps"]), best["frame"],
                          args.out.parent / args.out.stem / f"{level}-ab.jpg")
            else:
                rec["note"] = "no rt a/b dumps"
        results.append(rec)
        args.out.write_text(json.dumps(results, indent=2) + "\n")
        print(f"[rt] {level}: loaded={rec['loaded']} fps={rec.get('fps')} "
              f"best={rec.get('best', {}).get('delta_mean')}", flush=True)
    for rec in results:
        frames = rec.get("clip_frames", [])
        if args.clip_seconds and len(frames) >= 2:
            numbers = [int(re.fullmatch(r"snap_(\d+)\.bmp", name).group(1)) for name in frames]
            if numbers != list(range(numbers[0], numbers[0] + len(numbers))):
                rec["clip_error"] = "missing or nonconsecutive clip frames"
                continue
            fps = len(frames) / rec["clip_capture_seconds"]
            video = panel_dir / f"{rec['level']}-clip.mp4"
            panel_dir.mkdir(parents=True, exist_ok=True)
            encode = subprocess.run([
                "ffmpeg", "-n", "-loglevel", "error", "-framerate", f"{fps:.4f}",
                "-start_number", str(numbers[0]), "-i", str(Path(rec["snaps"]) / "snap_%03d.bmp"),
                "-frames:v", str(len(frames)), "-vf", "scale=1280:-2", "-threads", "2",
                "-c:v", "libx264", "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(video)
            ], capture_output=True, text=True)
            if encode.returncode:
                rec["clip_error"] = encode.stderr[-1000:]
            else:
                rec["clip"] = str(video)
                rec["clip_rate_estimate"] = fps
                rec["clip_timing"] = "average captured rate; frame timing is approximate"
        elif args.clip_seconds:
            rec["clip_error"] = "fewer than two complete clip frames"
    if results:
        args.out.write_text(json.dumps(results, indent=2) + "\n")
    return 0 if len(results) == len(todo) and all(
        r.get("loaded") and r.get("capture_ready") and (r.get("capture_valid") or
        (r.get("trace_diagnostic") and any(f.get("mask_valid") for f in r.get("frames", [])))) and
        (not args.clip_seconds or r.get("clip")) and
        (not args.clip_pad or r.get("clip_input_ack"))
        for r in results) else 1
if __name__ == "__main__":
    sys.exit(main())
