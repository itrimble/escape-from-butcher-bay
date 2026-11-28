#!/usr/bin/env python3
"""Launch Butcher Bay through a throwaway `game_files` overlay.

Interactive level switching is native (`F2` select, `F3`/`F4` step; see
`src/warp_hotkeys.c`). This launcher exists so a scripted run can warp with the
pad alone and so captures can boot a package without touching the real tree.

`game_files` becomes a tree of symlinks to the real one, except
`Config_Xbox_1.mpp`, which is a copy with the right-thumb binding replaced by
`changemap "<level>", 0`; `settings.ini` is copied so window settings still
apply. The real `game_files` is never opened for writing.

Usage:
    tools/warp_hotkeys.py --seed Pa3_RecArea --start Pa1_TheDream
    tools/warp_hotkeys.py --data ~/saves
    tools/warp_hotkeys.py --explain
"""
import argparse
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAME_DIR = ROOT / "game_files"
CONFIG_NAME = "Config_Xbox_1.mpp"
BIN = Path(os.environ.get("EFBB_BIN", "/tmp/efbb-mac-build/EscapeFromButcherBay"))
DEFAULT_START = "Pa1_TheDream"
SEED = "WARP_HOTKEY_PLACEHOLDER_0000"
AXIS = "joy0_axis0b"


def longest_level() -> str:
    """The seed has to be the longest name: its buffer is what every target
    is written into, and a longer target would not fit."""
    if not (GAME_DIR / "Content/XDF").is_dir():
        sys.exit("missing game_files/Content/XDF")
    names = [p.name[:-len("_Server.XDF")]
             for p in (GAME_DIR / "Content/XDF").glob("*_Server.XDF")]
    if not names:
        sys.exit("no *_Server.XDF packages under game_files/Content/XDF")
    return max(names, key=lambda n: (len(n), n))


def warp_bind(level: str) -> str:
    return f'\tbind "{AXIS}", "changemap \\"{level}\\", 0";'


def patch_config(text: str, level: str) -> str:
    """Replace the stock right-thumb binding in place.

    A bind appended after the existing ones is ignored by the input setup
    (see tools/debug_levels.py), so the stock line is rewritten instead.
    The level has to be a real package: the script runner validates the
    name, and a made-up one raises at boot and never reaches a frame.
    """
    pattern = re.compile(r'(?m)^[ \t]*(?:bind|bind2|bindrep)[^\r\n]*"'
                         + re.escape(AXIS) + r'"[^\r\n]*')
    if not pattern.search(text):
        sys.exit(f"no {AXIS} binding in {CONFIG_NAME}")
    return pattern.sub(warp_bind(level), text, count=1)


def prepare_overlay(parent: Path, level: str | None = None,
                    data: Path | None = None) -> Path:
    """Build the throwaway game directory and return it.

    The seed name only has to parse and allocate: the first hotkey patches
    the command before the script VM ever executes it. A long one leaves
    room in that buffer for every shipped package name.
    """
    if level is None:
        level = SEED
    if not (GAME_DIR / "default.xbe").is_file():
        sys.exit(f"missing {GAME_DIR / 'default.xbe'}")
    root = parent / "root"
    root.mkdir(parents=True, exist_ok=True)
    games = root / "game_files"
    games.mkdir(exist_ok=True)
    for entry in GAME_DIR.iterdir():
        dst = games / entry.name
        if dst.exists() or dst.is_symlink():
            continue
        if entry.name == CONFIG_NAME:
            text = entry.read_bytes().decode("latin-1")
            # Byte-for-byte apart from the one binding: the parser sees CRLF.
            dst.write_bytes(patch_config(text, level).encode("latin-1"))
        else:
            dst.symlink_to(entry)
    settings = ROOT / "settings.ini"
    if settings.is_file() and not (root / "settings.ini").exists():
        shutil.copy2(settings, root / "settings.ini")
    (root / "pad").write_text("")
    (root / "hotkeys").write_text("")
    if data is not None:
        data.mkdir(parents=True, exist_ok=True)
    return root


def launch_env(root: Path, data: Path | None, start: str | None = None) -> dict:
    env = {k: v for k, v in os.environ.items() if not k.startswith("RECOMP_")}
    env.update({
        "EFBB_WARP_HOTKEYS": "1",
        "RECOMP_PAD_LIVE": str(root / "pad"),
        "RECOMP_HOTKEY_LIVE": str(root / "hotkeys"),
        "SDL_AUDIODRIVER": "dummy",
    })
    if data is not None:
        env["XDG_DATA_HOME"] = str(data)
    if start:
        env["EFBB_WARP_START"] = start
    return env


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", type=Path,
                    help="XDG_DATA_HOME for saves (default: the real one)")
    ap.add_argument("--tag", default="warp",
                    help="name for the run directory under /tmp")
    ap.add_argument("--seed", default=None,
                    help="package the boot binding names (default: longest)")
    ap.add_argument("--start", default=DEFAULT_START,
                    help="package the F3/F4 list starts from")
    ap.add_argument("--explain", action="store_true",
                    help="print the overlay path and environment, then exit")
    ap.add_argument("--keep", action="store_true",
                    help="keep the overlay and log after the title exits")
    args = ap.parse_args()

    ts = os.environ.get("EFBB_TAG_TS") or ""
    run = Path(tempfile.mkdtemp(prefix=f"efbb-{args.tag}{ts}-"))
    root = prepare_overlay(run, args.seed, args.data)
    env = launch_env(root, args.data, args.start)
    log = run / "run.log"
    if args.explain:
        print(f"overlay {root}")
        for key in ("EFBB_WARP_HOTKEYS", "EFBB_WARP_START", "RECOMP_PAD_LIVE",
                    "RECOMP_HOTKEY_LIVE", "XDG_DATA_HOME"):
            if key in env:
                print(f"{key}={env[key]}")
        print(f"log {log}")
        return 0
    if not BIN.is_file():
        sys.exit(f"missing {BIN} (build first, or set EFBB_BIN)")

    print(f"[warp] {BIN} in {root}", flush=True)
    with log.open("wb") as out:
        proc = subprocess.Popen([str(BIN)], cwd=str(root), env=env,
                                stdout=out, stderr=subprocess.STDOUT)

    def stop(signum, frame):
        if proc.poll() is None:
            proc.send_signal(signum)

    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, stop)
    try:
        rc = proc.wait()
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        print(f"[warp] log {log}", flush=True)
        if args.keep:
            print(f"[warp] kept {run}", flush=True)
        else:
            shutil.rmtree(run, ignore_errors=True)
    return rc


if __name__ == "__main__":
    sys.exit(main())
