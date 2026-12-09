#!/usr/bin/env python3
"""Check the picture behind every scene-ready transition.

The guest's `[WARP] scene ready -> <name> (req <n>)` line is the engine
saying the level it was asked for is loaded: the level name the engine keeps
matches the request and every level-load scope has closed. That is a claim
about engine state, not about the picture on screen.

One boot per level drives through the list. For each level the tool takes a
frame of the scene it is leaving, issues the switch, waits for the guest's own
scene-ready line for that request, waits for the new scene to settle, and takes
another frame. Both frames are put next to the level's reference frame from
`pipeline/level-smoke-frames/`, so the transition can be judged by eye: the
"after" frame has to show the requested level's geometry and not the geometry
of the level it came from.

A level that never renders is reported as such. The tool never claims a
transition succeeded because the guest said the load finished. Each snapshot
also carries a host stamp of the guest's level name, load refcount, request id
and the number of frames presented after scene ready. The run fails when that
stamp does not name the requested level, the load count is not zero, the stamp
is missing, or presentation falls to 0 fps after the scene-ready line and does
not recover.

Usage:
    tools/mac/verify_scene_ready.py
    tools/mac/verify_scene_ready.py --levels Pa1_Arrival Pa2_Courtyard
    tools/mac/verify_scene_ready.py --out /tmp/efbb-verify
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
sys.path.insert(0, str(ROOT / "tools/mac"))
import capture_rt_showcase as cap  # noqa: E402
from PIL import Image, ImageDraw, ImageFont, ImageStat  # noqa: E402
from scene_provenance import (  # noqa: E402
    decide_capture,
    decode_scene_stamp,
    presentation_collapsed,
    read_scene_stamp,
    select_boot_transition,
    text_after_scene_ready,
)

REFERENCE_DIR = ROOT / "pipeline/level-smoke-frames"
BIN = Path(os.environ.get("EFBB_BIN", ROOT / "build/EscapeFromButcherBay"))


def focus_game_window() -> None:
    """Make the game the frontmost app for capture.

    A background window is throttled by the compositor and can present 0 fps
    even though the guest is healthy, which would look like a level failure.
    The pad file drives input without focus; this is only about presentation.
    """
    subprocess.run(
        ["osascript", "-e",
         f'tell application "System Events" to set frontmost of process '
         f'"{BIN.name}" to true'],
        check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1.0)

REQUEST_RE = re.compile(r"\[WARP\] map request -> (\S+) \(req (\d+)\)")
READY_RE = re.compile(r"\[WARP\] scene ready -> (\S+) \(req (\d+)\)([^\n]*)")
TIMEOUT_RE = re.compile(r"\[WARP\] scene timeout -> (\S+) \(req (\d+)\)")
MISMATCH_RE = re.compile(r"\[WARP\] scene mismatch -> engine=(\S+) requested=(\S+) \(req (\d+)\)")

# Every level gets its own boot, so a guest that wedges on one switch cannot
# cost the run the levels after it. The tutorial level is the boot level and
# is not in this list: warping to the level the guest is already in puts it
# into a state where the next load never finishes.
DEFAULT_LEVELS = [
    "Pa1_Arrival",
    "Pa1_PrisonArea",
    "Pa1_Aquila",
    "Pa2_Courtyard",
    "Pa2_Hangar",
    "Pa2_Diner",
    "Pa3_CorpOffice",
    "Pa3_CryoPyramids",
    "I1_Pigsville",
    "I1_Abbott",
    "Pa2_PrisonExit",
    "Pa2_Rail",
    "Pa1_Infirmary",
]

FRAME_SIZE = (960, 540)
THUMB_SIZE = (640, 360)


def tail(log: Path, before: int) -> str:
    return log.read_bytes()[before:].decode("latin-1", errors="ignore")


def scene_failure(text: str) -> tuple[str, str]:
    """Classify a transition that never reached the scene-ready line."""
    mismatch = MISMATCH_RE.search(text)
    if mismatch:
        return "scene mismatch", mismatch.group(0)
    timeout = TIMEOUT_RE.search(text)
    if timeout:
        return "scene timeout", timeout.group(0)
    return ("no scene ready",
            "guest never reported the scene ready for this request")


def scene_ready_for(text: str, level: str) -> tuple[str | None, str | None]:
    """Find the request id for `level` and the scene-ready line for that id.

    The guest tags every request with an id and reports the scene ready under
    the same id, so a scene-ready line from an earlier request can never be
    mistaken for this one's.
    """
    request_id = None
    for m in REQUEST_RE.finditer(text):
        if m.group(1).lower() == level.lower():
            request_id = m.group(2)
    if request_id is None:
        return None, None
    for m in READY_RE.finditer(text):
        if m.group(2) == request_id and m.group(1).lower() == level.lower():
            return request_id, m.group(0).rstrip("\n")
    return request_id, None


def snap_index(path: Path) -> int:
    match = re.search(r"snap_(\d+)\.bmp$", path.name)
    return int(match.group(1)) if match else -1


def snapshots(snaps: Path) -> list[Path]:
    return sorted(snaps.glob("snap_*.bmp"), key=snap_index)


def load_complete(path: Path) -> Image.Image | None:
    """A snapshot file name can appear before its writer has finished."""
    try:
        with Image.open(path) as img:
            img.load()
            if img.width < 2 or img.height < 2:
                return None
            return img.convert("RGB")
    except (OSError, ValueError):
        return None


def frame_stats(img: Image.Image) -> tuple[float, float]:
    stat = ImageStat.Stat(img.convert("L"))
    return stat.mean[0], stat.stddev[0]


def frame_diff(a: Image.Image, b: Image.Image) -> float:
    """Mean absolute difference of two frames, downscaled to 320x180."""
    ga = a.convert("L").resize((320, 180), Image.LANCZOS)
    gb = b.convert("L").resize((320, 180), Image.LANCZOS)
    pa, gb_px = ga.load(), gb.load()
    total = 0
    for y in range(180):
        for x in range(320):
            total += abs(pa[x, y] - gb_px[x, y])
    return total / (320 * 180)


def capture_frame(snaps: Path, trigger: Path, proc, timeout: float,
                  min_mean: float = 5.0, min_std: float = 2.0):
    """Snapshot the presented frame once it is lit.

    Two consecutive lit snapshots are required, so a frame captured mid-fade
    or mid-transition is not mistaken for a settled scene. The newest lit
    snapshot of the window is returned.
    """
    before = {p.name for p in snaps.glob("snap_*.bmp")}
    picked = None
    picked_img = None
    stats = {}
    streak = 0
    trigger.touch()
    try:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and proc.poll() is None:
            for path in snapshots(snaps):
                if path.name in before:
                    continue
                img = load_complete(path)
                if img is None:
                    continue
                before.add(path.name)
                mean, std = frame_stats(img)
                if mean > min_mean and std > min_std:
                    streak += 1
                    picked, picked_img = path, img
                    stats = {"mean": round(mean, 2), "std": round(std, 2)}
                    if streak >= 2:
                        return picked, picked_img, stats
                else:
                    streak = 0
            time.sleep(0.05)
    finally:
        trigger.unlink(missing_ok=True)
    # A single lit frame between black ones is a fade, not a settled scene.
    if streak < 2:
        return None, None, {}
    return picked, picked_img, stats


def discard_other_snaps(snaps: Path, keep: Path | None) -> None:
    """Keep the picked frame and its stamp; the capture window can be large."""
    keep_name = keep.name if keep is not None else None
    keep_stamp = keep.with_suffix(".stamp").name if keep is not None else None
    paths = list(snapshots(snaps)) + list(snaps.glob("snap_*.stamp"))
    for path in paths:
        if path.name == keep_name or path.name == keep_stamp:
            continue
        try:
            path.unlink()
        except OSError:
            pass


def save_frame(img: Image.Image, path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    img.resize(FRAME_SIZE, Image.LANCZOS).save(path, quality=88)


def load_font(size: int):
    for candidate in ("/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                      "/System/Library/Fonts/Supplemental/Arial.ttf",
                      "/System/Library/Fonts/Helvetica.ttc"):
        try:
            return ImageFont.truetype(candidate, size)
        except OSError:
            continue
    return ImageFont.load_default()


def build_compare(before_img, after_img, reference_img, level: str,
                  path: Path) -> None:
    """One row: the scene left behind, the scene arrived at, the reference."""
    panel_w, panel_h = THUMB_SIZE
    label_h = 34
    canvas = Image.new("RGB", (panel_w * 3, panel_h + label_h), (12, 12, 16))
    draw = ImageDraw.Draw(canvas)
    font = load_font(17)
    small = load_font(14)
    for i, (img, label) in enumerate(((before_img, "before"),
                                      (after_img, "after (scene ready)"),
                                      (reference_img, "reference"))):
        x = i * panel_w
        if img is not None:
            canvas.paste(img.resize((panel_w, panel_h), Image.LANCZOS), (x, 0))
        else:
            draw.rectangle([x, 0, x + panel_w, panel_h], fill=(30, 30, 36))
            draw.text((x + 12, panel_h // 2 - 8), "no frame", font=small,
                      fill=(150, 150, 160))
        draw.rectangle([x, panel_h, x + panel_w, panel_h + label_h], fill=(22, 22, 28))
        draw.text((x + 10, panel_h + 8), f"{level} — {label}", font=font,
                  fill=(235, 235, 240))
    path.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(path, quality=88)


def build_sheet(after_images: list[tuple[str, Image.Image]], path: Path) -> list[Path]:
    """Contact sheet of every captured scene, six per sheet."""
    cols, rows = 3, 2
    cell_w, cell_h = 480, 270
    label_h = 26
    per_sheet = cols * rows
    written = []
    for sheet_index in range(0, len(after_images), per_sheet):
        chunk = after_images[sheet_index:sheet_index + per_sheet]
        canvas = Image.new("RGB", (cols * cell_w, rows * (cell_h + label_h)), (10, 10, 14))
        draw = ImageDraw.Draw(canvas)
        font = load_font(15)
        for i, (level, img) in enumerate(chunk):
            x = (i % cols) * cell_w
            y = (i // cols) * (cell_h + label_h)
            canvas.paste(img.resize((cell_w, cell_h), Image.LANCZOS), (x, y))
            draw.rectangle([x, y + cell_h, x + cell_w, y + cell_h + label_h],
                           fill=(24, 24, 30))
            draw.text((x + 8, y + cell_h + 5), level, font=font, fill=(235, 235, 240))
        target = path.with_name(f"{path.stem}-{sheet_index // per_sheet + 1:02d}{path.suffix}")
        target.parent.mkdir(parents=True, exist_ok=True)
        canvas.save(target, quality=86)
        written.append(target)
    return written


def run_level(level: str, out: Path, run: Path, args) -> dict:
    """Boot a fresh game, switch to `level`, and capture the transition.

    Every level gets its own boot. A guest that wedges on one switch then
    cannot spoil the levels after it, and each transition is measured from
    the same starting point: the tutorial courtyard.
    """
    snaps = run / "snaps"
    if snaps.exists():
        shutil.rmtree(snaps)
    snaps.mkdir()
    data = run / "data"
    if data.exists():
        shutil.rmtree(data)
    cap.clone_saves(data)
    pad = run / "pad"
    pad.write_text("")
    keys = run / "hotkeys"
    keys.write_text("")
    trigger = run / "snap.trigger"
    log = run / "run.log"
    if log.exists():
        log.unlink()

    env = {k: v for k, v in os.environ.items()
           if not k.startswith("RECOMP_")
           or k.startswith(("RECOMP_WATCHDOG", "RECOMP_WATCH",
                            "RECOMP_WARP_PROBE", "RECOMP_EFBB_TRACE",
                            "RECOMP_MODS_DIR", "RECOMP_MOD_OVERLAY",
                            "RECOMP_CAM_", "RECOMP_WS_", "RECOMP_NV2A_DIAG", "RECOMP_VSH_DIAG", "RECOMP_FLAT_DIAG"))}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_HOTKEY_LIVE": str(keys),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_METAL_SNAP_TRIGGER": str(trigger),
        "RECOMP_METAL_SNAP_STRIDE": "12",
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    if getattr(args, "metal_diag", False):
        env["RECOMP_SCENE_STATE"] = "1"
        env["RECOMP_NV2A_DIAG"] = "1"
        env["RECOMP_RT_LIGHT_DIAG"] = "1"

    record = {"level": level, "request_id": None, "status": "unknown",
              "transition": None, "warp_command": None, "scene_ready_line": None,
              "before": None, "after": None,
              "reference": None, "boot_transitions": [], "notes": "",
              "provenance": None, "provenance_ok": False}

    proc = None
    t0 = time.monotonic()
    try:
        with log.open("wb") as handle:
            proc = subprocess.Popen([str(BIN)], cwd=str(ROOT), env=env,
                                    stdout=handle, stderr=subprocess.STDOUT)
        if getattr(args, "focus", False):
            focus_game_window()
        if not cap.drive_to_courtyard(log, proc, pad, t0):
            record["status"] = "boot failed"
            record["notes"] = "the title did not reach the tutorial courtyard"
            return record
        time.sleep(2.0)

        full_text = log.read_text(errors="ignore")
        # The boot itself is a level switch: the title hands over to the intro
        # package and then to the tutorial. Both are scene-ready transitions.
        for m in READY_RE.finditer(full_text):
            record["boot_transitions"].append(m.group(0).rstrip("\n"))

        before_path = None
        before_img = None
        offset = 0
        boot_only = bool(getattr(args, "no_warp", False)) or bool(
            getattr(args, "boot_level", None)
            and level.lower() == args.boot_level.lower())

        record["warp_command"] = (os.environ.get("EFBB_WARP_CMD", "campaignmap")
                                  if not boot_only else "none")
        if boot_only:
            # The boot transition happened before any frame we could take.
            # Select it from the log from byte 0, never issue a warp, and never
            # let a `same-level warp ignored` refusal stand in for it.
            record["transition"] = "boot"
            request_id, ready_line = select_boot_transition(full_text, level)
            record["request_id"] = request_id
            if ready_line is None:
                record["status"] = "no boot transition"
                record["notes"] = (
                    "log from byte 0 has no scene ready for this level before "
                    "the first host warp")
                discard_other_snaps(snaps, None)
                return record
            record["scene_ready_line"] = ready_line
            record["notes"] = "boot transition selected from the log"
        else:
            record["transition"] = "warp"
            before_path, before_img, before_stats = capture_frame(
                snaps, trigger, proc, timeout=15.0)
            if before_img is not None:
                save_frame(before_img, out / "frames" / f"{level}-before.jpg")
                record["before"] = {"path": f"frames/{level}-before.jpg", **before_stats}
            discard_other_snaps(snaps, before_path)

            offset = log.stat().st_size
            cap.press(keys, f"warp:{level}")

            deadline = time.monotonic() + args.timeout
            request_id = None
            ready_line = None
            while time.monotonic() < deadline and proc.poll() is None:
                chunk_text = tail(log, offset)
                if re.search(r"same-level warp ignored -> " + re.escape(level) + r"\b",
                             chunk_text, re.IGNORECASE):
                    record["status"] = "same-level skipped"
                    record["notes"] = "guest ignored a warp to the level it is already in"
                    discard_other_snaps(snaps, None)
                    return record
                request_id, ready_line = scene_ready_for(chunk_text, level)
                if ready_line is not None:
                    break
                time.sleep(0.2)
            record["request_id"] = request_id

            if ready_line is None:
                record["status"], record["notes"] = scene_failure(tail(log, offset))
                discard_other_snaps(snaps, None)
                return record
            record["scene_ready_line"] = ready_line

        time.sleep(args.settle)
        dark = getattr(args, "allow_dark", False)
        after_path, after_img, after_stats = capture_frame(
            snaps, trigger, proc, timeout=15.0,
            min_mean=-1.0 if dark else 5.0,
            min_std=-1.0 if dark else 2.0)
        after_text = text_after_scene_ready(tail(log, offset), ready_line)
        fps_hits = re.findall(
            r"\[FBWIN\] presented ([0-9.]+) fps|\[METAL PRESENT\] fps=([0-9.]+)",
            after_text)
        flat_fps = [a or b for a, b in fps_hits]
        record["presented_fps"] = float(flat_fps[-1]) if flat_fps else None
        # A continuously moving scene never gives the two-lit-frame streak
        # capture_frame wants. If the presenter is healthy, accept the newest
        # lit snapshot; the scene stamp still has to prove the level loaded.
        if (after_img is None and getattr(args, "allow_moving", False)
                and (record["presented_fps"] or 0.0) >= 30.0):
            for path in reversed(snapshots(snaps)):
                img = load_complete(path)
                if img is None:
                    continue
                mean, std = frame_stats(img)
                if mean > 5.0:
                    after_path, after_img = path, img
                    after_stats = {"mean": round(mean, 2),
                                   "std": round(std, 2)}
                    record["notes"] = (
                        "accepted newest lit frame while presenting at "
                        "healthy fps")
                    break
        stamp = read_scene_stamp(after_path)
        record["provenance"] = stamp
        discard_other_snaps(snaps, after_path)

        diff = None
        mean = None
        if after_img is not None:
            save_frame(after_img, out / "frames" / f"{level}-after.jpg")
            record["after"] = {"path": f"frames/{level}-after.jpg", **after_stats}
            mean = after_stats.get("mean")
            if before_img is not None:
                diff = round(frame_diff(before_img, after_img), 2)
                record["diff_before_after"] = diff

            reference = REFERENCE_DIR / f"{level}.jpg"
            reference_img = None
            if reference.is_file():
                record["reference"] = f"pipeline/level-smoke-frames/{level}.jpg"
                reference_img = Image.open(reference).convert("RGB")
                record["diff_after_reference"] = round(
                    frame_diff(after_img, reference_img), 2)

            build_compare(before_img, after_img, reference_img, level,
                          out / "compare" / f"{level}.jpg")
            record["after_image"] = after_img

        decision, provenance_ok = decide_capture(
            collapsed=presentation_collapsed(after_text),
            have_frame=after_img is not None,
            stamp=stamp,
            level=level,
            mean=mean,
            diff=diff)
        record["decision"] = decision
        record["status"] = "ok" if decision == "captured" else decision
        record["provenance_ok"] = provenance_ok
        notes = {
            "presentation collapsed":
                "presented fps fell to 0 after scene ready and did not recover",
            "no frame after scene ready": "presentation produced no settled frame",
            "provenance missing": "snapshot has no decodable scene stamp",
            "load in progress":
                "scene stamp is not ready or the load refcount is not zero",
            "provenance mismatch":
                "scene stamp names a different level than the request",
            "no post-ready frame":
                "scene stamp has no presented frame after scene ready",
            "black after scene ready":
                "settled frame is black; the stamp still proves the level loaded",
            "unchanged across transition":
                "frame after scene ready matches the frame before the switch",
        }
        if decision in notes:
            record["notes"] = notes[decision]
    finally:
        if proc is not None and proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=6)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        if log.is_file():
            shutil.copy2(log, out / "logs" / f"{level}.txt")
        if getattr(args, "keep_snaps", False) and snaps.is_dir():
            keep = out / "snaps" / level
            if keep.exists():
                shutil.rmtree(keep)
            shutil.copytree(snaps, keep)
    return record


FATAL_BOOT = {
    "presentation collapsed",
    "scene timeout",
    "no scene ready",
    "boot failed",
}


def remaining_packages() -> list[str]:
    """Server packages that are not in the 13-level visual check."""
    xdf = ROOT / "game_files/Content/XDF"
    names = sorted(p.name[: -len("_Server.XDF")] for p in xdf.glob("*_Server.XDF"))
    done = {name.lower() for name in DEFAULT_LEVELS}
    return [name for name in names if name.lower() not in done]


def run_boot_chunk(levels: list[str], out: Path, run: Path, args, boot_index: int):
    """One process, several warps. Returns (records, levels not started).

    A collapsed presenter or a scene-ready timeout ends the process. Levels
    not yet warped are returned so the next boot can take them. A boot that
    never reaches the courtyard fails the chunk and retries nothing.
    """
    snaps = run / "snaps"
    if snaps.exists():
        shutil.rmtree(snaps)
    snaps.mkdir()
    data = run / "data"
    if data.exists():
        shutil.rmtree(data)
    cap.clone_saves(data)
    pad = run / "pad"
    pad.write_text("")
    keys = run / "hotkeys"
    keys.write_text("")
    trigger = run / "snap.trigger"
    log = run / "run.log"
    if log.exists():
        log.unlink()

    env = {k: v for k, v in os.environ.items()
           if not k.startswith("RECOMP_")
           or k.startswith(("RECOMP_WATCHDOG", "RECOMP_WATCH",
                            "RECOMP_WARP_PROBE", "RECOMP_EFBB_TRACE",
                            "RECOMP_MODS_DIR", "RECOMP_MOD_OVERLAY",
                            "RECOMP_CAM_", "RECOMP_WS_", "RECOMP_NV2A_DIAG", "RECOMP_VSH_DIAG", "RECOMP_FLAT_DIAG"))}
    env.update({
        "XDG_DATA_HOME": str(data),
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_HOTKEY_LIVE": str(keys),
        "RECOMP_METAL_SNAP_DIR": str(snaps),
        "RECOMP_METAL_SNAP_TRIGGER": str(trigger),
        "RECOMP_METAL_SNAP_STRIDE": "12",
        "RECOMP_PRESENT_FPS_LOG": "1",
        "SDL_AUDIODRIVER": "dummy",
    })
    if getattr(args, "metal_diag", False):
        env["RECOMP_SCENE_STATE"] = "1"
        env["RECOMP_NV2A_DIAG"] = "1"
        env["RECOMP_RT_LIGHT_DIAG"] = "1"

    records = []
    proc = None
    retry = []
    t0 = time.monotonic()
    try:
        with log.open("wb") as handle:
            proc = subprocess.Popen([str(BIN)], cwd=str(ROOT), env=env,
                                    stdout=handle, stderr=subprocess.STDOUT)
        if getattr(args, "focus", False):
            focus_game_window()
        if not cap.drive_to_courtyard(log, proc, pad, t0):
            for level in levels:
                records.append({
                    "level": level, "request_id": None, "status": "boot failed",
                    "scene_ready_line": None, "before": None, "after": None,
                    "reference": None, "boot_transitions": [],
                    "notes": f"boot {boot_index} did not reach the courtyard",
                    "provenance": None, "provenance_ok": False,
                })
            return records, []
        time.sleep(2.0)

        for index, level in enumerate(levels):
            if proc.poll() is not None:
                retry = levels[index:]
                break
            record = {
                "level": level, "request_id": None, "status": "unknown",
                "transition": "warp", "warp_command": None, "scene_ready_line": None,
                "before": None, "after": None,
                "reference": None, "boot_transitions": [], "notes": "",
                "provenance": None, "provenance_ok": False,
                "boot_index": boot_index,
            }
            before_path, before_img, before_stats = capture_frame(
                snaps, trigger, proc, timeout=15.0)
            if before_img is not None:
                save_frame(before_img, out / "frames" / f"{level}-before.jpg")
                record["before"] = {"path": f"frames/{level}-before.jpg", **before_stats}
            discard_other_snaps(snaps, before_path)

            offset = log.stat().st_size
            cap.press(keys, f"warp:{level}")
            deadline = time.monotonic() + args.timeout
            request_id = None
            ready_line = None
            skipped = False
            while time.monotonic() < deadline and proc.poll() is None:
                chunk_text = tail(log, offset)
                if re.search(r"same-level warp ignored -> " + re.escape(level) + r"\b",
                             chunk_text, re.IGNORECASE):
                    record["status"] = "same-level skipped"
                    record["notes"] = "guest ignored a warp to the level it is already in"
                    skipped = True
                    break
                request_id, ready_line = scene_ready_for(chunk_text, level)
                if ready_line is not None:
                    break
                time.sleep(0.2)
            record["request_id"] = request_id
            if skipped:
                records.append(record)
                continue
            if ready_line is None:
                record["status"], record["notes"] = scene_failure(tail(log, offset))
                records.append(record)
                retry = levels[index + 1:]
                break

            record["scene_ready_line"] = ready_line
            time.sleep(args.settle)
            dark = getattr(args, "allow_dark", False)
            after_path, after_img, after_stats = capture_frame(
                snaps, trigger, proc, timeout=15.0,
                min_mean=-1.0 if dark else 5.0,
                min_std=-1.0 if dark else 2.0)
            after_text = text_after_scene_ready(tail(log, offset), ready_line)
            fps_hits = re.findall(
                r"\[FBWIN\] presented ([0-9.]+) fps|\[METAL PRESENT\] fps=([0-9.]+)",
                after_text)
            flat_fps = [a or b for a, b in fps_hits]
            record["presented_fps"] = float(flat_fps[-1]) if flat_fps else None
            stamp = read_scene_stamp(after_path)
            record["provenance"] = stamp
            discard_other_snaps(snaps, after_path)

            diff = None
            mean = None
            if after_img is not None:
                save_frame(after_img, out / "frames" / f"{level}-after.jpg")
                record["after"] = {"path": f"frames/{level}-after.jpg", **after_stats}
                mean = after_stats.get("mean")
                if before_img is not None:
                    diff = round(frame_diff(before_img, after_img), 2)
                    record["diff_before_after"] = diff
                reference = REFERENCE_DIR / f"{level}.jpg"
                reference_img = None
                if reference.is_file():
                    record["reference"] = f"pipeline/level-smoke-frames/{level}.jpg"
                    reference_img = Image.open(reference).convert("RGB")
                    record["diff_after_reference"] = round(
                        frame_diff(after_img, reference_img), 2)
                build_compare(before_img, after_img, reference_img, level,
                              out / "compare" / f"{level}.jpg")
                record["after_image"] = after_img

            decision, provenance_ok = decide_capture(
                collapsed=presentation_collapsed(after_text),
                have_frame=after_img is not None,
                stamp=stamp,
                level=level,
                mean=mean,
                diff=diff)
            record["decision"] = decision
            record["status"] = "ok" if decision == "captured" else decision
            record["provenance_ok"] = provenance_ok
            records.append(record)
            if record["status"] in FATAL_BOOT:
                retry = levels[index + 1:]
                break
    finally:
        if proc is not None and proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=6)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        if log.is_file():
            shutil.copy2(log, out / "logs" / f"boot-{boot_index:02d}.txt")
    return records, retry


def write_summary(out: Path, summary: dict, records: list[dict],
                  sheets: list[Path]) -> Path:
    """Write the human-readable report next to the frames it describes."""
    lines = ["# Scene-ready visual verification", "",
             f"Generated {summary['generated']} · {len(records)} levels · "
             f"settle {summary['settle_seconds']:g}s after the guest's scene-ready line.", "",
             "Each level gets its own boot. For a warped level the `before` frame is",
             "the tutorial courtyard the game boots into; the `after` frame is",
             "captured once the guest reported the requested level loaded. A boot",
             "row (`transition=boot`) has no `before` frame: the transition under",
             "test is the title's own handover, selected from the log from byte 0.",
             "`diff` is the mean absolute difference between the two, so a small",
             "value would mean the picture did not change even though the guest",
             "said the load finished.", "",
             "| Level | Transition | Status | Req | Before mean | After mean | Diff before/after | Reference | Provenance |",
             "|---|---|---|---|---|---|---|---|---|"]
    for r in records:
        before = r["before"]["mean"] if r.get("before") else ""
        after = r["after"]["mean"] if r.get("after") else ""
        diff = r.get("diff_before_after", "")
        lines.append(f"| `{r['level']}` | {r.get('transition') or ''} | "
                     f"{r['status']} | {r['request_id'] or ''} | "
                     f"{before} | {after} | {diff} | "
                     f"{'yes' if r.get('reference') else 'no'} | "
                     f"{'ok' if r.get('provenance_ok') else 'fail'} |")
    lines += ["", "## Contact sheets", ""]
    for sheet in sheets:
        lines.append(f"![{sheet.stem}]({sheet.name})")
        lines.append("")
    lines += ["", "## Comparisons", ""]
    for r in records:
        if (out / "compare" / f"{r['level']}.jpg").is_file():
            lines.append(f"### {r['level']} — {r['status']}")
            lines.append("")
            lines.append(f"![{r['level']}](compare/{r['level']}.jpg)")
            lines.append("")
    target = out / "summary.md"
    target.write_text("\n".join(lines) + "\n")
    return target


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--levels", nargs="*", default=DEFAULT_LEVELS)
    ap.add_argument("--out", default=None,
                    help="output directory (default /tmp/efbb-verify-<stamp>)")
    ap.add_argument("--allow-moving", action="store_true",
                    help="accept the newest lit frame when the presenter is "
                         "healthy but the scene never settles")
    ap.add_argument("--settle", type=float, default=3.0,
                    help="seconds to wait after scene ready before capturing")
    ap.add_argument("--timeout", type=float, default=60.0,
                    help="seconds to wait for a scene-ready line")
    ap.add_argument("--per-boot", type=int, default=1,
                    help="levels to warp in one process (default 1)")
    ap.add_argument("--allow-dark", action="store_true",
                    help="keep a settled frame even when its mean is below 5")
    ap.add_argument("--metal-diag", action="store_true",
                    help="log host light, shader and post-process state at scene ready")
    ap.add_argument("--focus", action="store_true",
                    help="bring the game window frontmost after launch so a "
                         "background window is not throttled to 0 fps")
    ap.add_argument("--keep-snaps", action="store_true",
                    help="keep every snapshot from the capture window under "
                         "snaps/<level>/ for cutscene diagnostics")
    ap.add_argument("--no-warp", action="store_true",
                    help="verify the title's own boot transition from the log; "
                         "never issue a warp (use --levels with the boot level)")
    ap.add_argument("--boot-level", metavar="LEVEL", default=None,
                    help="also verify LEVEL's boot transition, without a warp, "
                         "in this run")
    ap.add_argument("--remaining", action="store_true",
                    help="run every *_Server.XDF package outside the 13-level check")
    args = ap.parse_args()
    if args.per_boot < 1:
        ap.error("--per-boot must be at least 1")
    args.levels = list(args.levels)
    if args.remaining:
        args.levels = remaining_packages()
    if args.boot_level:
        if not any(level.lower() == args.boot_level.lower()
                   for level in args.levels):
            args.levels.append(args.boot_level)
    if args.no_warp and args.remaining:
        ap.error("--no-warp cannot reach arbitrary packages; pass --levels "
                 "with a level the title boots into")
    if (args.no_warp or args.boot_level) and args.per_boot > 1:
        ap.error("--no-warp/--boot-level need one process per level; "
                 "keep --per-boot 1")

    stamp = time.strftime("%Y%m%d-%H%M%S")
    out = Path(args.out) if args.out else Path(f"/tmp/efbb-verify-{stamp}")
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    (out / "frames").mkdir()
    (out / "compare").mkdir()
    (out / "logs").mkdir()

    run = out / "run"
    run.mkdir()

    records = []
    after_images: list[tuple[str, Image.Image]] = []

    def take(record):
        image = record.pop("after_image", None)
        if image is not None:
            after_images.append((record["level"], image))
        records.append(record)
        print(f"[verify]   {record['status']} req={record['request_id']} "
              f"mean={record.get('after', {}).get('mean') if record.get('after') else None} "
              f"fps={record.get('presented_fps')} "
              f"diff={record.get('diff_before_after')}", flush=True)

    if args.per_boot <= 1:
        for index, level in enumerate(args.levels, 1):
            print(f"[verify] ({index}/{len(args.levels)}) {level}", flush=True)
            take(run_level(level, out, run, args))
    else:
        pending = list(args.levels)
        boot_index = 0
        while pending:
            boot_index += 1
            if boot_index > len(args.levels) + 2:
                for level in pending:
                    take({
                        "level": level, "request_id": None, "status": "boot failed",
                        "scene_ready_line": None, "before": None, "after": None,
                        "reference": None, "boot_transitions": [],
                        "notes": "stopped after too many boots",
                        "provenance": None, "provenance_ok": False,
                    })
                break
            chunk = pending[:args.per_boot]
            rest = pending[args.per_boot:]
            print(f"[verify] boot {boot_index}: {', '.join(chunk)}", flush=True)
            chunk_records, retry = run_boot_chunk(chunk, out, run, args, boot_index)
            for record in chunk_records:
                take(record)
            pending = list(retry) + rest

    sheets = build_sheet(after_images, out / "sheet.jpg")

    summary = {
        "generated": time.strftime("%Y-%m-%d %H:%M:%S"),
        "binary": str(BIN),
        "levels": args.levels,
        "settle_seconds": args.settle,
        "per_boot": args.per_boot,
        "records": records,
    }
    (out / "manifest.json").write_text(json.dumps(summary, indent=2) + "\n")

    write_summary(out, summary, records, sheets)

    captured = sum(1 for r in records if r["status"] == "ok")
    print(f"[verify] {captured}/{len(records)} transitions captured a changed scene",
          flush=True)
    print(f"[verify] wrote {out}", flush=True)
    return 0 if captured == len(records) else 1


if __name__ == "__main__":
    sys.exit(main())
