#!/usr/bin/env python3
"""Fill blank vtable slots from a class's declared virtual order.

The 2004 game's tables mostly follow the declaration order of the 2006 headers,
but not slot for slot: the shipped build has fewer virtuals, so an index-based
match fails.  What does hold is the sequence.  This tool aligns the labelled
slots to the declared order and fills a blank only when the mapping is forced:

  count run   the blanks between two aligned anchors are as many as the
              declared names between them, so they pair one-to-one;
  signature   the blanks' cleanup sizes (ret/4) match exactly one contiguous
              window of declared argument counts between the anchors.

The declared order is built the way a vtable is: the base chain first, then
only the virtuals a class adds, so an override never appears twice.  Classes
declare their object-header virtuals inconsistently, so the tool tries several
prefix lengths and keeps the alignment that matches the most labels.

It never guesses: an ambiguous run is left blank.  Names come only from the
reference tree, and the source line recorded with each label is the class.
"""

import argparse
import csv
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
GEN = ROOT / "src" / "recomp" / "gen"

sys.path.insert(0, str(TOOLS))
import coverage  # noqa: E402

SOURCE = Path("/tmp/sbengine/Source/P5")
OUT = TOOLS / "known_slot_labels.csv"

VIRTUAL_RE = re.compile(r"virtual\s+[^;{}]*?(\w+)\s*\(([^)]*)\)", re.S)
CLASS_RE = re.compile(r"class\s+(\w+)\s*:\s*public\s+([\w:]+)")
ORIG_RE = re.compile(r"Original:\s*0x([0-9A-Fa-f]+)")
RET_RE = re.compile(r"/\* ret (\d+)")


def argc(args):
    args = args.strip()
    if not args:
        return 0
    depth = 0
    count = 1
    for ch in args:
        if ch in "(<[":
            depth += 1
        elif ch in ")>]":
            depth -= 1
        elif ch == "," and depth == 0:
            count += 1
    return count


def parse_declarations(source):
    """class name -> (parent, [(method, argument count)]) for every header."""
    decls = defaultdict(list)
    for path in sorted(source.rglob("*.h")):
        lines = path.read_text(errors="ignore").splitlines()
        for i, line in enumerate(lines):
            match = CLASS_RE.search(line)
            if not match:
                continue
            name, parent = match.group(1), match.group(2).split("::")[-1]
            depth = 0
            end = len(lines)
            for j in range(i, len(lines)):
                depth += lines[j].count("{") - lines[j].count("}")
                if depth == 0 and lines[j].strip() == "};":
                    end = j + 1
                    break
            block = "\n".join(lines[i:end])
            decls[name].append((parent, [(m.group(1), argc(m.group(2)))
                                         for m in VIRTUAL_RE.finditer(block)]))
    return decls


def unique(decls):
    """Only classes declared once are trusted; a name in two headers pollutes the chain."""
    return {name: rows[0] for name, rows in decls.items() if len(rows) == 1}


def vtable_order(uniq, name):
    """Base chain first, then the virtuals this class adds (no duplicate overrides)."""
    parent, own = uniq[name]
    order = vtable_order(uniq, parent) if parent != name and parent in uniq else []
    seen = set(order)
    for method in own:
        if method not in seen:
            order.append(method)
            seen.add(method)
    return order


def cleanup_sizes(tables):
    """Function VA -> argument count, from the generated bodies' ret cleanup."""
    sizes = {}
    for path in sorted(GEN.glob("recomp_*.c")):
        current = None
        for line in path.read_text(errors="ignore").splitlines():
            found = ORIG_RE.search(line)
            if found:
                current = int(found.group(1), 16)
                continue
            if current is None or current in sizes:
                continue
            ret = RET_RE.search(line)
            if ret:
                sizes[current] = int(ret.group(1)) // 4
    return sizes


def align(slots, names):
    """LCS anchors: (slot index, declared index) pairs, including the ends."""
    n, m = len(slots), len(names)
    best = [[0] * (m + 1) for _ in range(n + 1)]
    for i in range(n - 1, -1, -1):
        for j in range(m - 1, -1, -1):
            if slots[i][2] == names[j][0]:
                best[i][j] = 1 + best[i + 1][j + 1]
            else:
                best[i][j] = max(best[i + 1][j], best[i][j + 1])
    i = j = 0
    anchors = [(-1, -1)]
    while i < n and j < m:
        if slots[i][2] == names[j][0] and best[i][j] == 1 + best[i + 1][j + 1]:
            anchors.append((i, j))
            i += 1
            j += 1
        elif best[i][j] == best[i][j + 1]:
            j += 1
        else:
            i += 1
    anchors.append((n, m))
    return best[0][0], anchors


def fills_for(name, table, labels, uniq, sizes):
    """Forced blanks for one class: [(offset, method)]."""
    order = vtable_order(uniq, name)
    slots = [(int(offset, 16), offset, labels.get(offset)) for offset in table
             if int(offset, 16) >= 0x14]
    slots.sort()
    if not slots or not order:
        return []
    labelled = sum(1 for slot in slots if slot[2])
    if labelled < 4:
        return []
    best = None
    for drop in range(0, 7):
        names = order[drop:]
        if not names:
            continue
        score, anchors = align(slots, names)
        if best is None or score > best[0]:
            best = (score, names, anchors)
    score, names, anchors = best
    if score / labelled < 0.75:
        return []
    out = []
    for (i1, j1), (i2, j2) in zip(anchors, anchors[1:]):
        blanks = [slot for slot in slots[i1 + 1:i2] if slot[2] is None]
        if not blanks:
            continue
        declared = names[j1 + 1:j2]
        if len(blanks) == len(declared):
            for slot, method in zip(blanks, declared):
                out.append((slot[1], method[0]))
            continue
        sizes_known = [sizes.get(int(table[slot[1]], 16)) for slot in blanks]
        if any(size is None for size in sizes_known):
            continue
        pattern = [size for size in sizes_known]
        count = len(pattern)
        windows = []
        for start in range(0, len(declared) - count + 1):
            if [declared[start + k][1] for k in range(count)] == pattern:
                windows.append(start)
        if len(windows) == 1:
            start = windows[0]
            for k, slot in enumerate(blanks):
                out.append((slot[1], declared[start + k][0]))
    return out


def load_tables():
    """class -> {offset -> VA}, the same rows coverage scores."""
    tables = defaultdict(dict)
    with (TOOLS / "known_vtables.csv").open() as handle:
        for row in csv.DictReader(handle):
            tables[row["class"]][row["slot_offset"]] = row["function_va"]
    return tables


def load_labels():
    labels = defaultdict(dict)
    for path in coverage.SLOT_TABLES:
        if not path.exists():
            continue
        for row in coverage.read_csv(path):
            labels[row["class"]][row["slot_offset"]] = row["method"]
    return labels


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--class", dest="klass", help="only this class")
    parser.add_argument("--write", action="store_true", help="append the fills to the label table")
    parser.add_argument("--show", type=int, default=40)
    args = parser.parse_args()
    if not args.source.is_dir():
        parser.error(f"reference source tree not found at {args.source}")

    uniq = unique(parse_declarations(args.source))
    tables = load_tables()
    labels = load_labels()
    sizes = cleanup_sizes(tables)

    found = []
    for name in sorted(tables):
        if args.klass and name != args.klass:
            continue
        if name not in uniq:
            continue
        for offset, method in fills_for(name, tables[name], labels[name], uniq, sizes):
            found.append((name, offset, method))

    for name, offset, method in found[:args.show]:
        print(f"{name:40s} {offset} {method}")
    print(f"{len(found)} forced blank(s) across {len({f[0] for f in found})} class(es)")
    if not args.write or not found:
        return

    header = ["class", "slot_offset", "method", "source_file", "source_line",
              "confidence", "evidence"]
    rows = list(csv.DictReader(OUT.open()))
    known = {(row["class"], row["slot_offset"]) for row in rows}
    added = 0
    for name, offset, method in found:
        if (name, offset) in known:
            continue
        rows.append({
            "class": name,
            "slot_offset": offset,
            "method": method,
            "source_file": "reference declaration order",
            "source_line": "0",
            "confidence": "medium",
            "evidence": ("the class's declared vtable order (base chain plus only the new "
                         "virtuals) aligns with the shipped labels, and this blank is forced "
                         "either by a count-equal run between two anchors or by a unique "
                         "contiguous window of declared argument counts"),
        })
        known.add((name, offset))
        added += 1
    rows.sort(key=lambda row: (row["class"], int(row["slot_offset"], 16)))
    with OUT.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=header, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"wrote {added} new label(s)")


if __name__ == "__main__":
    sys.exit(main())
