#!/usr/bin/env python3
"""Deterministic frame capture for the Butcher Bay macOS recomp.

Boots the title from a fixed save, drives it with the pad script until the
frame rate settles, then dumps a consecutive run of presented frames and
reports the bottom-band pattern of each one.

The point is repeatability: the same save, the same pad presses, the same
number of frames, so two builds can be compared frame for frame.

Usage:
    tools/mac/capture_frames.py TAG [--frames N] [--samples M] [-- KEY=VAL ...]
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
BIN = Path(os.environ.get("EFBB_BIN", "/tmp/efbb-mac-build/EscapeFromButcherBay"))
SAVES = Path(os.environ.get("EFBB_SAVE_SOURCE", ROOT / "pipeline/fps60-saves/data"))
SAVE_CACHE = Path("/tmp/efbb-saves-cache")


def press(pad: Path, token: str) -> None:
    with pad.open("a") as f:
        f.write(token + "\n")


def copy_save_file(source: Path, destination: Path) -> None:
    """Give each run writable saves without changing the source images."""
    if sys.platform == "darwin":
        # APFS clones are independent on write and avoid copying gigabytes.
        cloned = subprocess.run(["/bin/cp", "-c", str(source), str(destination)],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if cloned.returncode == 0:
            return
    shutil.copy2(source, destination)


def file_sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def remove_credentials(env: dict) -> None:
    """The game needs no credentials; profilers record the target environment."""
    secret_name = re.compile(r"api.?key|token|secret|password|credential", re.IGNORECASE)
    for name in list(env):
        if secret_name.search(name) or name == "SSH_AUTH_SOCK":
            env.pop(name, None)


def write_run_manifest(run: Path, env: dict, args) -> None:
    """Record reproducibility data without saving the caller's environment."""
    settings = (
        "SDL_VIDEODRIVER", "SDL_RENDER_DRIVER", "SDL_AUDIODRIVER",
        "RECOMP_FB_WINDOW", "RECOMP_PRESENT_VSYNC", "MTL_HUD_ENABLED",
        "RECOMP_NV2A_DEBUG_CHAN", "RECOMP_NV2A_DIAG_NO_STENCIL",
        "RECOMP_NV2A_NO_DEPTH_CLAMP", "RECOMP_NV2A_NO_CULL",
        "RECOMP_NV2A_HASH_ALL", "RECOMP_NV2A_SIGNED_TRACE", "RECOMP_NV2A_DEPTH_TRACE",
        "RECOMP_NV2A_W_DEPTH_EXPERIMENT",
        "RECOMP_CLIP_NEAR_Z",
        "RECOMP_NV2A_MODE_DIAG", "RECOMP_NV2A_NO_DOTMAP",
        "RECOMP_NV2A_NO_DIRECT_COLOR",
        "RECOMP_NV2A_STAGE_COPY_TRACE",
        "RECOMP_NV2A_FORCE_STAGE_COPY",
        "RECOMP_NV2A_STAGE_COPY_FIX",
        "RECOMP_NV2A_TEX_NOBGRA", "RECOMP_NV2A_NO_BGRA",
        "RECOMP_NV2A_WHITE_DIFFUSE", "RECOMP_NV2A_TEX_OPAQUE",
    )
    manifest = {
        "binary": str(BIN.resolve()),
        "binary_sha256": file_sha256(BIN),
        "capture_script_sha256": file_sha256(Path(__file__)),
        "save_source": str(SAVES.resolve()),
        "settings": {name: env[name] for name in settings if name in env},
        "other_graphics_env_names": sorted(name for name in env
                                           if name.startswith(("RECOMP_", "SDL_", "MTL_"))
                                           and name not in settings),
        "capture": {name: getattr(args, name) for name in
                    ("tag", "frames", "settle", "timeout", "gameplay_timeout",
                     "walk", "boot_wait", "menu_a", "menu", "no_menu_fix",
                     "draw_trace_step", "draw_trace_min_draws", "performance")},
    }
    (run / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


def wait_for(log: Path, proc, pattern: str, timeout: float) -> bool:
    t0 = time.monotonic()
    rx = re.compile(pattern)
    while time.monotonic() - t0 < timeout:
        if proc.poll() is not None:
            return False
        if log.exists() and rx.search(log.read_text(errors="ignore")):
            return True
        time.sleep(0.4)
    return False


def drive_to_gameplay(log: Path, proc, pad: Path, timeout: float) -> bool:
    """Replay the pad timeline that is known to reach pa1_thedream.

    The title needs about 95 s to reach its first interactive screen, so
    pressing earlier does nothing and pressing repeatedly just floods the
    menus. The offsets below were taken from a run that reached the level.
    """
    steps = [(95, "start:800"), (102, "a:800"), (106, "a:1000"), (118, "a:1000"),
             (123, "start:4000"), (149, "start:4000"), (174, "a:1000"),
             (186, "start:4000"), (208, "start:4000")]
    t0 = time.monotonic()
    for at, token in steps:
        while time.monotonic() - t0 < at:
            if proc.poll() is not None:
                return False
            time.sleep(0.5)
        press(pad, token)
    # A steady frame rate can also describe a menu or movie. Require the level
    # marker rather than labelling those screens as gameplay. The save may sit
    # on a difficulty menu or in an intro movie, so keep confirming and skipping.
    for attempt in range(6):
        if log.exists() and re.search(r"pa1_thedream_(?:Server|Precache)\.XDF",
                                      log.read_text(errors="ignore"), re.IGNORECASE):
            return True
        if proc.poll() is not None:
            return False
        press(pad, "a:800" if attempt % 2 == 0 else "start:3000")
        time.sleep(7)
    if wait_for(log, proc, r"(?i)pa1_thedream_(?:Server|Precache)\.XDF", timeout):
        return True
    return False


def load_frame(path: Path):
    """None when a dump was cut short by the shutdown (a partially written BMP)."""
    import numpy as np
    from PIL import Image
    try:
        return np.array(Image.open(path).convert("RGB")).astype(np.int32)
    except OSError:
        return None


def complete_bmp(path: Path) -> bool:
    """Do not stop the game while it is still writing the final capture."""
    try:
        with path.open("rb") as f:
            header = f.read(6)
        if len(header) != 6 or header[:2] != b"BM":
            return False
        expected = int.from_bytes(header[2:6], "little")
        return expected >= 54 and path.stat().st_size >= expected
    except OSError:
        return False


def frame_mean(path: Path) -> float:
    a = load_frame(path)
    return float("nan") if a is None else float(a.mean())


def bottom_band(path: Path, thresh: int = 4) -> int:
    """Rows at the bottom of the frame whose mean luminance is below thresh."""
    import numpy as np
    a = load_frame(path)
    if a is None:
        return -1
    rows = a.sum(axis=2).mean(axis=1)
    nz = np.where(rows > thresh)[0]
    if not len(nz):
        return a.shape[0]
    return int(a.shape[0] - nz[-1] - 1)


def drive_to_courtyard(log: Path, proc, pad: Path, timeout: float) -> bool:
    """Reach live Pa1_TheDream gameplay without opening the pause menu.

    The title fades from its intro movie into the main menu at an unpredictable
    time.  Press A on a slow cadence: it skips the movie, picks the default
    menu entry, and advances the level intro.  Start is never sent, because a
    slow boot can land it in-game and open the pause menu.
    """
    t0 = time.monotonic()
    while time.monotonic() - t0 < 20.0:
        if proc.poll() is not None:
            return False
        time.sleep(0.5)
    reached = False
    deadline = time.monotonic() + max(timeout, 200.0)
    rx = re.compile(r"pa1_thedream_(?:Server|Precache)\.XDF", re.IGNORECASE)
    while time.monotonic() < deadline and proc.poll() is None:
        if log.exists() and rx.search(log.read_text(errors="ignore")):
            reached = True
            break
        press(pad, "a:500")
        time.sleep(3.5)
    if not reached:
        return False
    time.sleep(4.0)
    press(pad, "a:500")               # advance the arrival dialogue
    time.sleep(3.0)
    press(pad, "a:500")
    time.sleep(2.0)
    press(pad, "lup:1200")            # walk in, then stand still
    time.sleep(2.5)
    return True


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("tag")
    ap.add_argument("--frames", type=int, default=30)
    ap.add_argument("--settle", type=float, default=6.0)
    ap.add_argument("--timeout", type=float, default=240.0)
    ap.add_argument("--gameplay-timeout", type=float, default=120.0,
                    help="seconds to wait for the gameplay level after the input timeline")
    ap.add_argument("--walk", type=float, default=3.0,
                    help="seconds to hold the left stick forward before capture")
    ap.add_argument("--boot-wait", type=float, default=95.0,
                    help="seconds before the first button press")
    ap.add_argument("--menu-a", action="store_true",
                    help="also press A after Start, to reach the main menu")
    ap.add_argument("--menu", action="store_true",
                    help="stop at the main menu instead of driving into gameplay")
    ap.add_argument("--no-menu-fix", action="store_true",
                    help="skip the B/A presses that leave the pause menu")
    ap.add_argument("--draw-trace-step", type=int, default=0,
                    help="capture a diagnostic framebuffer checkpoint every N draws of one frame")
    ap.add_argument("--draw-trace-min-draws", type=int, default=2500,
                    help="keep diagnostic tracing active through at least this many draws")
    ap.add_argument("--performance", action="store_true",
                    help="disable diagnostic readbacks and per-frame tracing during timing")
    ap.add_argument("--drive", choices=("timeline", "courtyard"),
                    default="timeline",
                    help="gameplay drive: the fixed timeline, or slow A presses "
                         "until the level package opens (courtyard)")
    ap.add_argument("--metal-pair", action="store_true",
                    help="capture the final Metal drawable instead of the guest "
                         "framebuffer; uses the same toggle sequence")
    ap.add_argument("--ws-pair", action="store_true",
                    help="dump the engine framebuffer before and after touching "
                         "the toggle file, for a matched before/after pair")
    ap.add_argument("--toggle-file", default="/tmp/ws-mac-on",
                    help="gate file for --ws-pair (default /tmp/ws-mac-on)")
    ap.add_argument("--ws-pair-press", default="a:400",
                    help="pad press after enabling the mod, so a paused dialogue "
                         "renders a fresh frame (default a:400)")
    ap.add_argument("--ws-pair-wait", type=float, default=2.5,
                    help="seconds to wait after enabling the mod (default 2.5)")
    ap.add_argument("overrides", nargs="*", help="KEY=VAL environment overrides")
    args = ap.parse_args()
    if args.performance and args.draw_trace_step > 0:
        ap.error("--performance cannot be combined with --draw-trace-step")

    ts = time.strftime("%Y%m%d-%H%M%S")
    run = Path(f"/tmp/efbb-cap-{args.tag}-{ts}")
    run.mkdir(parents=True, exist_ok=True)
    # The guest writes to its disk images. Each run needs independent files;
    # symlinks would silently alter the source saves and spoil later comparisons.
    data = run / "data"
    data.mkdir(parents=True, exist_ok=True)
    for f in SAVES.rglob("*"):
        dst = data / f.relative_to(SAVES)
        if f.is_dir():
            dst.mkdir(parents=True, exist_ok=True)
        elif not dst.exists():
            copy_save_file(f, dst)

    pad = run / "pad"
    pad.write_text("")
    log = run / "run.log"
    trigger = run / "dump.trigger"
    trace_trigger = run / "draw-trace.trigger"

    env = os.environ.copy()
    env.update({
        "XDG_DATA_HOME": str(data),
        "SDL_VIDEODRIVER": "offscreen",
        "SDL_RENDER_DRIVER": "software",
        "SDL_AUDIODRIVER": "dummy",
        "RECOMP_PAD_LIVE": str(pad),
        "RECOMP_PRESENT_FPS_LOG": "1",
        "RECOMP_PB_TIMING": "1",
        "RECOMP_PB_REPORT_MS": "2000",
        "RECOMP_PRESENT_VSYNC": "0",
        "RECOMP_FB_DUMP": str(run / "shot_"),
        "RECOMP_FB_DUMP_FLIPS": str(trigger),
        "RECOMP_NV2A_SCANOUT_TRACE": "1",
        "RECOMP_NV2A_DIAG": "1",
    })
    for extra in args.overrides:
        if "=" in extra:
            k, v = extra.split("=", 1)
            env[k] = v
    if args.performance:
        for name in ("RECOMP_PB_TIMING", "RECOMP_NV2A_SCANOUT_TRACE", "RECOMP_NV2A_DIAG"):
            env.pop(name, None)
        env["RECOMP_FB_DUMP_TRIGGER_ONLY"] = "1"
    if args.draw_trace_step > 0:
        env["RECOMP_FRAME_TRACE"] = str(trace_trigger)
        env["RECOMP_FRAME_TRACE_DUMP_STEP"] = str(args.draw_trace_step)
        env["RECOMP_FRAME_TRACE_MIN_DRAWS"] = str(args.draw_trace_min_draws)

    if args.metal_pair:
        snaps = run / "snaps"
        snaps.mkdir(parents=True, exist_ok=True)
        env["RECOMP_METAL_SNAP_DIR"] = str(snaps)
        env["RECOMP_METAL_SNAP_TRIGGER"] = str(run / "snap.trigger")
        env["RECOMP_METAL_SNAP_STRIDE"] = "1"
    remove_credentials(env)
    write_run_manifest(run, env, args)
    print(f"[cap] {BIN} -> {run}", flush=True)
    dest = ROOT / f"pipeline/m4max-cap-{args.tag}-{ts}.log"
    with log.open("wb") as out:
        proc = subprocess.Popen([str(BIN)], cwd=str(ROOT), env=env,
                                stdout=out, stderr=subprocess.STDOUT)
    try:
        if args.menu:
            # The first interactive screen is about 95 s in.
            t0 = time.monotonic()
            while time.monotonic() - t0 < args.boot_wait:
                if proc.poll() is not None:
                    break
                time.sleep(0.5)
            press(pad, "start:400")
            time.sleep(10)
            if args.menu_a:
                press(pad, "a:400")
                time.sleep(10)
        elif args.drive == "courtyard":
            if not drive_to_courtyard(log, proc, pad, args.gameplay_timeout):
                print(f"[cap] FAILED to reach courtyard gameplay "
                      f"(process exit: {proc.poll()})", flush=True)
                return 2
        elif not drive_to_gameplay(log, proc, pad, args.gameplay_timeout):
            print(f"[cap] FAILED to reach gameplay (process exit: {proc.poll()})", flush=True)
            return 2
        print("[cap] settled; letting the scene run", flush=True)
        if not args.menu and args.drive == "timeline" and not args.no_menu_fix:
            # The drive-in leaves the pause menu open (a B press that found no
            # popup opens it). Close it, then walk so the scene is animating.
            press(pad, "b:400")
            time.sleep(1.2)
            press(pad, "a:400")
            time.sleep(1.5)
        if not args.menu and args.drive == "timeline" and args.walk > 0:
            press(pad, f"lup:{int(args.walk * 1000)}")
            time.sleep(args.walk + 0.5)
        time.sleep(args.settle)

        if args.metal_pair:
            toggle = Path(args.toggle_file)
            snap_trigger = run / "snap.trigger"
            snaps = run / "snaps"
            toggle.unlink(missing_ok=True)
            snap_trigger.unlink(missing_ok=True)
            time.sleep(0.4)
            before = set(snaps.glob("snap_*.bmp"))
            snap_trigger.touch()
            time.sleep(0.8)
            snap_trigger.unlink(missing_ok=True)
            baseline = [f for f in sorted(snaps.glob("snap_*.bmp"))
                        if f not in before]
            toggle.touch()
            if args.ws_pair_press:
                press(pad, args.ws_pair_press)
            time.sleep(args.ws_pair_wait)
            before_mod = set(snaps.glob("snap_*.bmp"))
            snap_trigger.touch()
            time.sleep(0.8)
            snap_trigger.unlink(missing_ok=True)
            modded = [f for f in sorted(snaps.glob("snap_*.bmp"))
                      if f not in before_mod]
            toggle.unlink(missing_ok=True)
            print(f"[cap] metal baseline frames: {len(baseline)}", flush=True)
            print(f"[cap] metal modded frames: {len(modded)}", flush=True)
            if baseline:
                print(f"[cap] baseline: {baseline[-1]}", flush=True)
            if modded:
                print(f"[cap] modded: {modded[-1]}", flush=True)
            return 0

        if args.ws_pair:
            toggle = Path(args.toggle_file)
            toggle.unlink(missing_ok=True)
            before = set(run.glob("shot_scan_*.bmp"))
            trigger.write_text("1\n")
            time.sleep(0.5)
            trigger.unlink(missing_ok=True)
            baseline = [f for f in sorted(run.glob("shot_scan_*.bmp"))
                        if f not in before and complete_bmp(f)]
            toggle.touch()
            # A dialogue checkpoint can keep presenting the last buffer while
            # the guest is paused.  Advance it once so the first frame with the
            # new viewport is actually rendered before the dump.
            if args.ws_pair_press:
                press(pad, args.ws_pair_press)
            time.sleep(args.ws_pair_wait)
            before_mod = set(run.glob("shot_*.bmp"))
            trigger.write_text("1\n")
            time.sleep(0.5)
            trigger.unlink(missing_ok=True)
            modded = [f for f in sorted(run.glob("shot_*.bmp"))
                      if f not in before_mod and complete_bmp(f)]
            toggle.unlink(missing_ok=True)
            print(f"[cap] widescreen baseline frames: {len(baseline)}", flush=True)
            print(f"[cap] widescreen modded frames: {len(modded)}", flush=True)
            if baseline:
                print(f"[cap] baseline: {baseline[0]}", flush=True)
            if modded:
                print(f"[cap] modded: {modded[0]}", flush=True)
            return 0

        if args.draw_trace_step > 0:
            trace_trigger.write_text("1\n")
            if not wait_for(log, proc, r"\[FTRACE\] end of frame", args.timeout):
                print("[cap] FAILED to complete the draw trace", flush=True)
                return 2
            trace_trigger.unlink(missing_ok=True)

        before = len(list(run.glob("shot_scan_*.bmp")))
        trigger.write_text("1\n")
        t0 = time.monotonic()
        while time.monotonic() - t0 < args.timeout:
            n = sum(complete_bmp(f) for f in run.glob("shot_scan_*.bmp")) - before
            if n >= args.frames:
                break
            if proc.poll() is not None:
                break
            time.sleep(0.05)
        trigger.unlink(missing_ok=True)
        shots = sorted(run.glob("shot_scan_*.bmp"))
        complete_count = sum(complete_bmp(f) for f in shots)
        process_exit = proc.poll()
        print(f"[cap] captured {complete_count}/{args.frames} complete frames "
              f"(process exit: {process_exit})", flush=True)
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGINT)
            try:
                proc.wait(timeout=8)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        shutil.copy2(log, dest)
        shutil.copy2(run / "manifest.json", dest.with_suffix(".json"))
        print(f"[cap] log: {dest}", flush=True)

    # Report the bottom band and pair it with the scanout line that produced it.
    # A subsequent dump can be interrupted during shutdown after the requested
    # frames completed; do not count that extra partial file as a captured frame.
    shots = [f for f in shots if complete_bmp(f)]
    scans = []
    last_scan = None
    capture_started = False
    for line in log.read_text(errors="ignore").splitlines():
        m = re.search(r"\[PB\] scanout ([0-9A-F]+) pitch (\d+) draws (\d+) flipp?$", line)
        if m:
            last_scan = m.group(1)
            if capture_started:
                scans.append(last_scan)
        elif "[GPU] scanout dump:" in line and not capture_started:
            capture_started = True
            if last_scan is not None:
                scans.append(last_scan)
    print("\n idx band  mean   va(last scanout seen)   file")
    bands = []
    means = []
    for i, f in enumerate(shots):
        b = bottom_band(f)
        m = frame_mean(f)
        bands.append(b)
        means.append(m)
        va = scans[i] if i < len(scans) else "?"
        if b < 0:
            print(f"{i:4d}  --  (truncated dump)")
            continue
        flag = "  <== 32-row band" if b >= 8 else ""
        print(f"{i:4d} {b:4d} {m:6.1f}   {va}{flag}")
    if bands:
        dropped = sum(1 for b in bands if b >= 8)
        print(f"\n{len(bands)} frames, {dropped} with a >=8-row bottom band, "
              f"{sum(1 for b in bands if b == 0)} with none")
        uniq = len({round(m, 2) for m in means})
        print(f"distinct frame means: {uniq}/{len(means)}"
              + ("  (scene looks static — check the menu/walk step)" if uniq <= 2 else ""))
    print(f"run dir: {run}")
    print(f"log    : {dest}")
    if complete_count < args.frames:
        print("[cap] FAILED to capture the requested frames", flush=True)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
