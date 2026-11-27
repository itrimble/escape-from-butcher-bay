#!/usr/bin/env python3
"""Install or remove a local debug level-warp binding for Butcher Bay.

The retail XBE keeps its console command system and reads controller bindings
from `game_files/Config_Xbox_1.mpp` at boot. `changemap "<level>", 0` is the
engine's own level transition (the campaign builds exactly that command), so
replacing one spare pad binding with it turns that input into a level warp.

The debug bind must live where the original binding lived: a `bind` appended
after the `bindrep` block is ignored by the input setup. This tool therefore
replaces the existing line for the chosen input in place, always patching from
a one-time backup so repeated runs are idempotent. `--restore` puts the
original file back.

Usage:
    tools/debug_levels.py --list
    tools/debug_levels.py --level Pa3_RecArea --input rthumb
    tools/debug_levels.py --chapters
    tools/debug_levels.py --restore
"""
import argparse
import hashlib
import os
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "game_files/Config_Xbox_1.mpp"
XDF_DIR = ROOT / "game_files/Content/XDF"
BACKUP = CONFIG.with_suffix(".mpp.bak")

# joy0 axis names as they appear in Config_Xbox_1.mpp.
INPUT_AXIS = {
    "rthumb": "joy0_axis0b",
    "lthumb": "joy0_axis0a",
    "black": "joy0_axis04",
    "white": "joy0_axis05",
    "back": "joy0_axis09",
}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def levels() -> list[str]:
    if not XDF_DIR.is_dir():
        sys.exit(f"missing {XDF_DIR}; extract the disc into game_files/ first")
    names = sorted(p.name[:-len("_Server.XDF")] for p in XDF_DIR.glob("*_Server.XDF"))
    if not names:
        sys.exit(f"no *_Server.XDF packages under {XDF_DIR}")
    return names


def read_original() -> str:
    """Always patch from the one-time backup, never from an already patched file."""
    source = BACKUP if BACKUP.is_file() else CONFIG
    if not source.is_file():
        sys.exit(f"missing {CONFIG}")
    return source.read_bytes().decode("latin-1")


def patch(text: str, binds: list[tuple[str, str]]) -> str:
    for level, input_name in binds:
        axis = INPUT_AXIS.get(input_name, input_name)
        pattern = re.compile(r'(?m)^[ \t]*(?:bind|bind2|bindrep)[^\r\n]*"' +
                             re.escape(axis) + r'"[^\r\n]*')
        replacement = f'\tbind "{axis}", "changemap \\"{level}\\", 0";'
        if pattern.search(text):
            text = pattern.sub(replacement, text, count=1)
        else:
            idx = text.rstrip().rfind("}")
            if idx < 0:
                sys.exit("could not find the closing brace of void main()")
            text = text[:idx] + replacement + "\r\n" + text[idx:]
    return text


def report(levels_list: list[str]) -> None:
    groups: dict[str, list[str]] = {}
    for name in levels_list:
        groups.setdefault(name.split("_", 1)[0], []).append(name)
    for prefix in sorted(groups):
        print(f"{prefix}: {len(groups[prefix])} levels")
        for name in groups[prefix]:
            flags = []
            if "_M_" in name:
                flags.append("sub-level")
            if prefix == "I1":
                flags.append("DLC/extra")
            print(f"  {name}" + (f"  [{', '.join(flags)}]" if flags else ""))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="list level packages")
    ap.add_argument("--level", action="append", default=[], metavar="NAME",
                    help="bind this level (repeatable)")
    ap.add_argument("--input", default="rthumb",
                    help="pad input: rthumb, lthumb, black, white, back, or a joy0_axisNN name")
    ap.add_argument("--chapters", action="store_true",
                    help="bind Pa1_Arrival/Pa2_Intro/Pa3_Intro to rthumb/black/white")
    ap.add_argument("--restore", action="store_true", help="restore the original config")
    ap.add_argument("--dry-run", action="store_true", help="print the patched lines without writing")
    args = ap.parse_args()

    if args.list:
        report(levels())
        return 0

    if args.restore:
        if not BACKUP.is_file():
            print(f"no backup at {BACKUP}; nothing to restore", file=sys.stderr)
            return 2
        shutil.copy2(BACKUP, CONFIG)
        print(f"restored {CONFIG} from {BACKUP}")
        print(f"sha256 {sha256(CONFIG)}")
        return 0

    available = levels()
    binds: list[tuple[str, str]] = []
    if args.chapters:
        binds = [("Pa1_Arrival", "rthumb"), ("Pa2_Intro", "black"), ("Pa3_Intro", "white")]
    for level in args.level:
        if level not in available:
            sys.exit(f"unknown level {level!r}; run --list")
        binds.append((level, args.input))
    if not binds:
        sys.exit("nothing to do: pass --level, --chapters, --list or --restore")

    original = read_original()
    patched = patch(original, binds)
    if patched == original:
        sys.exit("patch produced no change; is the chosen input already the debug bind?")

    if args.dry_run:
        for line in patched.splitlines():
            if "changemap" in line:
                print(line)
        return 0

    if not BACKUP.is_file():
        shutil.copy2(CONFIG, BACKUP)
        print(f"backup {BACKUP} (sha256 {sha256(BACKUP)})")

    tmp = CONFIG.with_suffix(".mpp.tmp")
    tmp.write_bytes(patched.encode("latin-1"))
    os.replace(tmp, CONFIG)

    print(f"patched {CONFIG}")
    for level, input_name in binds:
        print(f"  {input_name} ({INPUT_AXIS.get(input_name, input_name)}) -> changemap {level}, 0")
    print("restore with: tools/debug_levels.py --restore")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
