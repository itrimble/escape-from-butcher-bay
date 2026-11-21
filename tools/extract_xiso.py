#!/usr/bin/env python3
"""Pull files out of an original Xbox XISO. Offsets in a directory are dwords."""

import struct
import sys
from pathlib import Path

SECTOR = 2048


def parse(data, off):
    left, right, sector, size, attr, nlen = struct.unpack_from("<HHIIBB", data, off)
    name = data[off + 14 : off + 14 + nlen].decode("latin1")
    return left * 4, right * 4, sector, size, attr, name


def walk(f, sector, size, prefix, out):
    f.seek(sector * SECTOR)
    data = f.read(size)
    seen = set()

    def rec(off):
        if off == 0 and off in seen:
            return
        if off >= len(data) or off in seen:
            return
        seen.add(off)
        left, right, sec, sz, attr, name = parse(data, off)
        if left:
            rec(left)
        path = prefix + name
        out.append((path, sec, sz, attr))
        if attr & 0x10:
            walk(f, sec, sz, path + "/", out)
        if right:
            rec(right)

    rec(0)


def main():
    iso = Path(sys.argv[1])
    dest = Path(sys.argv[2])
    dest.mkdir(parents=True, exist_ok=True)
    with iso.open("rb") as f:
        f.seek(32 * SECTOR)
        vol = f.read(SECTOR)
        if vol[:20] != b"MICROSOFT*XBOX*MEDIA":
            raise SystemExit("not an XISO")
        root_sector, root_size = struct.unpack_from("<II", vol, 0x14)
        entries = []
        walk(f, root_sector, root_size, "", entries)
        files = [e for e in entries if not (e[3] & 0x10)]
        total = sum(e[2] for e in files)
        print(f"{len(files)} files, {total} bytes", flush=True)
        for path, sec, sz, _attr in files:
            target = dest / path
            if target.is_file() and target.stat().st_size == sz:
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            f.seek(sec * SECTOR)
            left = sz
            with target.open("wb") as w:
                while left:
                    chunk = f.read(min(1 << 20, left))
                    if not chunk:
                        raise SystemExit(f"short read {path}")
                    w.write(chunk)
                    left -= len(chunk)
            print(path, sz, flush=True)
    print("EXTRACT_DONE", flush=True)


if __name__ == "__main__":
    main()
