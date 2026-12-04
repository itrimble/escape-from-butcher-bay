#!/usr/bin/env python3
"""Map the game's registered classes to their dispatch tables and virtual slots.

Reads game_files/default.xbe directly: the section table gives VA to file
offsets, the class registry in .data gives name/factory/base descriptors, and
each class's constructor stores the table pointer it installs. A table is
identified by its slot 0, which returns the class descriptor (``mov eax, imm32;
ret``), so the mapping never depends on guessing a class name. The generated
guest C is used only to find the store sites.

Writes tools/function_names/known_vtables.csv.
"""

import argparse
import csv
import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
XBE = ROOT / "game_files" / "default.xbe"
GEN = ROOT / "src" / "recomp" / "gen"
OUT = ROOT / "tools" / "function_names" / "known_vtables.csv"

TEXT_LO, TEXT_HI = 0x11000, 0x444660
RDATA_LO, RDATA_HI = 0x4EE380, 0x536CC0
DATA_LO, DATA_HI = 0x536CC0, 0x577F90
DESC_STRIDE = 0x14

FUNC_RE = re.compile(r"/\*\*(.*?)\*/\s*void\s+(sub_[0-9A-Fa-f]+)\s*\(void\)", re.S)
ORIG_RE = re.compile(r"Original:\s*0x([0-9A-Fa-f]+)\s*-\s*0x([0-9A-Fa-f]+)")
CALL_RE = re.compile(r"RECOMP_ABI_CALL\(0x([0-9A-Fa-f]+)u")
STORE_RE = re.compile(r"^\s*MEM32\((\w+)\) = 0x([0-9A-Fa-f]{1,8});", re.M)


def in_text(va):
    return TEXT_LO <= va < TEXT_HI


def in_rdata(va):
    return RDATA_LO <= va < RDATA_HI


class Xbe:
    def __init__(self, path):
        self.data = path.read_bytes()
        if self.data[:4] != b"XBEH":
            raise SystemExit(f"{path} is not an XBE image")
        self.base = struct.unpack_from("<I", self.data, 0x104)[0]
        count = struct.unpack_from("<I", self.data, 0x11C)[0]
        table = struct.unpack_from("<I", self.data, 0x120)[0]
        if table < self.base:
            raise SystemExit("section table address is below the image base")
        self.sections = []
        for index in range(count):
            off = table - self.base + index * 0x38
            _flags, va, vsize, raw, rawsize, nameva = struct.unpack_from(
                "<IIIIII", self.data, off
            )
            name = ""
            if nameva:
                start = nameva - self.base
                end = self.data.find(b"\0", start, start + 32)
                name = self.data[start:end].decode("latin1")
            self.sections.append((name, va, vsize, raw, rawsize))

    def va_to_off(self, va):
        for _name, va0, vsize, raw, rawsize in self.sections:
            if va0 <= va < va0 + vsize and va - va0 < rawsize:
                return raw + (va - va0)
        return None

    def off_to_va(self, off):
        for _name, va0, _vsize, raw, rawsize in self.sections:
            if raw <= off < raw + rawsize:
                return va0 + (off - raw)
        return None

    def dword(self, va):
        off = self.va_to_off(va)
        if off is None:
            return None
        return struct.unpack_from("<I", self.data, off)[0]

    def text_at(self, va, length):
        off = self.va_to_off(va)
        if off is None:
            return None
        return self.data[off : off + length]

    def cstring(self, va, limit=80):
        off = self.va_to_off(va)
        if off is None:
            return None
        end = self.data.find(b"\0", off, off + limit)
        if end < 0:
            return None
        raw = self.data[off:end]
        if not raw or not all(32 <= byte < 127 for byte in raw):
            return None
        return raw.decode("ascii")


def read_registry(xbe):
    """Find the class registry: contiguous 20-byte descriptors in .data.

    Each record is {name pointer, factory pointer, base pointer, 1, 1}. The
    table is found by scanning for runs rather than hard-coding its address.
    """
    runs = []
    start = DATA_LO
    while start + DESC_STRIDE <= DATA_HI:
        if xbe.va_to_off(start) is None:
            start += 4
            continue
        records = []
        va = start
        while va + DESC_STRIDE <= DATA_HI:
            if xbe.va_to_off(va) is None:
                break
            name_ptr, factory, base, one_a, one_b = struct.unpack_from(
                "<IIIII", xbe.data, xbe.va_to_off(va)
            )
            name = xbe.cstring(name_ptr, 64)
            if not name or one_a != 1 or one_b != 1:
                break
            if factory != 0 and not in_text(factory):
                break
            if base != 0 and not (DATA_LO <= base < DATA_HI):
                break
            records.append((va, name, factory, base))
            va += DESC_STRIDE
        if len(records) >= 20:
            runs.append(records)
            start = va + 4
        else:
            start += 4
    if not runs:
        raise SystemExit("class registry not found")
    return max(runs, key=len)


def load_generated():
    """Index generated guest functions by original VA, with the gen file/line."""
    functions = {}
    if not GEN.is_dir():
        return functions
    for path in sorted(GEN.glob("recomp_*.c")):
        text = path.read_text(errors="ignore")
        matches = list(FUNC_RE.finditer(text))
        for index, match in enumerate(matches):
            orig = ORIG_RE.search(match.group(1))
            if not orig:
                continue
            start = int(orig.group(1), 16)
            end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
            line = text.count("\n", 0, match.start()) + 1
            functions.setdefault(
                start,
                {
                    "body": text[match.end() : end],
                    "file": str(path.relative_to(ROOT)),
                    "line": line,
                },
            )
    return functions


def slot0_descriptor(xbe, vtable):
    """Return the descriptor address a vtable's slot 0 returns, if it does."""
    first = xbe.dword(vtable)
    if first is None or not in_text(first):
        return None
    code = xbe.text_at(first, 6)
    if code is None or len(code) < 6 or code[0] != 0xB8 or code[5] != 0xC3:
        return None
    return struct.unpack_from("<I", code, 1)[0]


def vtable_slots(xbe, vtable, limit=None):
    """Read entries until a non-code dword or a known table start is reached.

    Class tables sit back to back in .rdata without a terminator, so the next
    descriptor-tagged start bounds the array as firmly as a zero does.
    """
    slots = []
    for offset in range(0, 0x1000, 4):
        if limit is not None and offset >= limit:
            break
        value = xbe.dword(vtable + offset)
        if value is None or not in_text(value):
            break
        slots.append(value)
    return slots


def table_starts(xbe, descriptors):
    """Every aligned .rdata address whose slot 0 returns a registry descriptor."""
    section = next(s for s in xbe.sections if s[0] == ".rdata")
    off, end = section[3], section[3] + section[4]
    starts = []
    while off + 24 <= end:
        va = xbe.off_to_va(off)
        descriptor = slot0_descriptor(xbe, va)
        if descriptor in descriptors:
            starts.append(va)
        off += 4
    return sorted(starts)


def store_calls(body):
    return [int(value, 16) for value in CALL_RE.findall(body)]


def vtable_stores(xbe, body):
    out = []
    for match in STORE_RE.finditer(body):
        value = int(match.group(2), 16)
        if in_rdata(value) and len(vtable_slots(xbe, value, 24)) >= 6:
            out.append(value)
    return out


def collect_stores(stores_by_fn, functions, start, depth=4):
    """Every vtable store reachable from a class factory, with its store site."""
    found = []
    seen = set()

    def walk(va, left):
        if left < 0 or va in seen:
            return
        seen.add(va)
        entry = functions.get(va)
        if entry is None:
            return
        for value in stores_by_fn.get(va, ()):
            found.append((va, value))
        for callee in store_calls(entry["body"]):
            walk(callee, left - 1)

    walk(start, depth)
    return found


def scan_candidates(xbe):
    """All aligned starts of at least six function pointers in .rdata."""
    section = next(s for s in xbe.sections if s[0] == ".rdata")
    off, end = section[3], section[3] + section[4]
    words = [
        struct.unpack_from("<I", xbe.data, cursor)[0]
        for cursor in range(off, end - 3, 4)
    ]
    run = [0] * len(words)
    for index in range(len(words) - 1, -1, -1):
        if in_text(words[index]):
            run[index] = 1 + (run[index + 1] if index + 1 < len(words) else 0)
    out = []
    for index, length in enumerate(run):
        if length >= 6:
            out.append((xbe.off_to_va(off + index * 4), length))
    return out


def build(xbe, functions):
    registry = read_registry(xbe)
    descriptors = {va: (name, factory, base) for va, name, factory, base in registry}
    stores_by_fn = {
        va: vtable_stores(xbe, entry["body"]) for va, entry in functions.items()
    }
    classes = {}
    unmapped = []

    for va, name, factory, base in registry:
        if not factory:
            unmapped.append((name, "no factory"))
            continue
        hits = [
            (site, vtable)
            for site, vtable in collect_stores(stores_by_fn, functions, factory)
            if slot0_descriptor(xbe, vtable) == va
        ]
        vtables = sorted({vtable for _site, vtable in hits})
        if len(vtables) == 1:
            classes[name] = {
                "descriptor": va,
                "vtable": vtables[0],
                "site": min(site for site, _v in hits),
                "how": "factory",
                "base": base,
            }
        elif len(vtables) > 1:
            unmapped.append((name, f"multiple vtables {vtables}"))
        else:
            unmapped.append((name, "factory does not store a descriptor-tagged vtable"))

    # Classes whose construction path is indirect: accept a .rdata run that both
    # returns the descriptor from slot 0 and is installed by a generated store.
    installed = {}
    for va, values in stores_by_fn.items():
        for value in values:
            installed.setdefault(value, (va, functions[va]))
    candidates = scan_candidates(xbe)
    for va, name, factory, base in registry:
        if name in classes:
            continue
        matches = [
            candidate
            for candidate, _length in candidates
            if slot0_descriptor(xbe, candidate) == va and candidate in installed
        ]
        if len(matches) == 1:
            vtable = matches[0]
            site, entry = installed[vtable]
            classes[name] = {
                "descriptor": va,
                "vtable": vtable,
                "site": site,
                "how": "installed store",
                "base": base,
            }
            unmapped = [(n, r) for n, r in unmapped if n != name]

    return registry, descriptors, classes, unmapped


ROLES = {
    0x193AE0: ("class_descriptor", 0x000, "returns the CMWnd registry descriptor address"),
    0x2EC2A0: ("class_name", 0x00C, "calls slot 0 for the descriptor, then returns its first field (the class name string)"),
    0x2EC2D0: ("delete_this", 0x010, "calls slot 0, then slot 8 with argument 1; null guarded"),
    0x340360: ("child_count", 0x038, "returns the dword at this+0x10; gui_child_window_find_by_class reads it as the child count"),
    0x194690: ("child_at", 0x044, "walks the child container at this+0xC (count at +4, array at +0x18); gui_child_window_find_by_class obtains each child through this slot"),
    0x199870: ("child_at", 0x044, "forwards to the child container at this+0x124 and tail-calls its +0x44, falling back to 0x00194690"),
    0x19C410: ("child_at", 0x044, "forwards to the child container at this+0x128 and tail-calls its +0x44, falling back to 0x00194690"),
    0x194750: ("find_descendant", 0x04C, "returns this when it equals the argument, otherwise recurses through the children calling their slot +0x4C"),
    0x195980: ("find_child_by_class", 0x060, "walks slots +0x38/+0x44 and compares CMWnd_+name"),
    0x1949E0: ("apply_window_properties", 0x05C, "parses the CMWnd_ property table (CLASSNAME, ALIGNX0_LEFT, RGN, SCRIPT_CREATE)"),
}


def role_for(slot, function):
    entry = ROLES.get(function)
    if entry and entry[1] == slot:
        return entry[0]
    if slot == 0 and function and function != 0x193AE0 and entry is None:
        return "class_descriptor"
    return ""


def role_evidence(function):
    entry = ROLES.get(function)
    return entry[2] if entry else ""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--xbe", default=str(XBE))
    parser.add_argument("--out", default=str(OUT))
    parser.add_argument("--report", action="store_true", help="print coverage and anchors")
    args = parser.parse_args()

    xbe = Xbe(Path(args.xbe))
    functions = load_generated()
    if not functions:
        raise SystemExit(f"generated guest C not found under {GEN}")
    registry, descriptors, classes, unmapped = build(xbe, functions)

    starts = table_starts(xbe, descriptors)
    rows = []
    for name, info in sorted(classes.items()):
        vtable = info["vtable"]
        later = [start for start in starts if start > vtable]
        limit = (later[0] - vtable) if later else None
        slots = vtable_slots(xbe, vtable, limit)
        entry = functions.get(info["site"], {})
        evidence = (
            f"table 0x{vtable:08X} installed by 0x{info['site']:08X}"
            f" ({entry.get('file', '?')}:{entry.get('line', '?')})"
        )
        for index, function in enumerate(slots):
            slot = index * 4
            role = role_for(slot, function)
            note = role_evidence(function) or ""
            row_evidence = evidence
            if slot == 0:
                row_evidence = (
                    f"{evidence}; slot0 returns descriptor"
                    f" 0x{info['descriptor']:08X} ({name})"
                )
            if note:
                row_evidence = f"{row_evidence}; {note}"
            rows.append((name, f"+0x{slot:03X}", function, role, row_evidence))

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("w", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(["class", "slot_offset", "function_va", "role", "evidence"])
        for name, slot, function, role, evidence in rows:
            writer.writerow([name, slot, f"0x{function:08X}" if function else "", role, evidence])

    if args.report:
        by_addr = {va: name for va, name, _factory, _base in registry}
        base_by_name = {name: base for _va, name, _factory, base in registry}
        descendants = 0
        for name in classes:
            cursor = base_by_name.get(name, 0)
            while cursor in by_addr:
                if by_addr[cursor] == "CMWnd":
                    descendants += 1
                    break
                cursor = base_by_name[by_addr[cursor]]
        roles = {}
        for _name, _slot, _function, role, _evidence in rows:
            if role:
                roles[role] = roles.get(role, 0) + 1
        print(f"sections: {len(xbe.sections)}")
        probe = xbe.cstring(0x5161DC, 40)
        print(f"probe 0x5161DC: {probe!r}")
        print(f"registry records: {len(registry)}")
        print(f"classes mapped: {len(classes)} ({descendants} descend from CMWnd)")
        print(f"rows: {len(rows)}")
        print(f"role-labelled rows: {sum(roles.values())} {roles}")
        print(f"unmapped: {len(unmapped)}")
        for name, reason in unmapped:
            print(f"  {name}: {reason}")


if __name__ == "__main__":
    main()
