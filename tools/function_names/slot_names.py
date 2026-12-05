#!/usr/bin/env python3
"""Name slot functions from the committed slot tables.

A function installed in a class table is that class's implementation of the
virtual at that offset. Where the slot carries a method name from the reference
declaration and the body has already been matched to it, the function's name is
the class plus that method; a subclass that overrides the slot implements the
same virtual, so it takes the base slot's method with its own class prefix.

Only slots whose function VA is unambiguous are used: a VA shared by several
classes with different methods is skipped, because the name would have to pick
one of them.
"""

import argparse
import csv
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"

VTABLES = TOOLS / "known_vtables.csv"
CLASSES = TOOLS / "known_classes.csv"
SYMBOLS = TOOLS / "known_symbols.csv"
SLOT_TABLES = (TOOLS / "known_source_slots.csv", TOOLS / "known_cmwnd_slots.csv",
               TOOLS / "known_world_slots.csv")


def snake(text):
    text = re.sub(r"\(.*?\)", "", text)
    text = re.sub(r"[^0-9A-Za-z]+", "_", text).strip("_")
    text = re.sub(r"(?<=[a-z0-9])(?=[A-Z])", "_", text)
    return text.lower()


def load():
    tables = {}
    for row in csv.DictReader(open(VTABLES)):
        tables.setdefault(row["class"], {})[row["slot_offset"]] = row["function_va"].lower()
    base = {}
    desc = {}
    for row in csv.DictReader(open(CLASSES)):
        base[row["class"]] = row["base_va"].lower()
        desc[row["descriptor_va"].lower()] = row["class"]
    labelled = {}
    for path in SLOT_TABLES:
        for row in csv.DictReader(open(path)):
            key = (row["class"], row["slot_offset"])
            labelled[key] = (row["method"], row["confidence"])
    return tables, base, desc, labelled


def candidates(observed):
    tables, base, desc, labelled = load()
    named = {row["va"].lower() for row in csv.DictReader(open(SYMBOLS))}
    # Only real function entries can carry a symbol: seeding an alias inside
    # another function's body makes the parser count an extra function.
    sys.path.insert(0, str(TOOLS))
    import name_from_profile
    starts = {f"0x{f['start']:08x}" for f in name_from_profile.load_functions()}

    claims = defaultdict(set)  # function va -> {(class, method)}
    evidence = {}
    for (cls, offset), (method, confidence) in labelled.items():
        va = tables.get(cls, {}).get(offset)
        if not va or va not in observed or va in named:
            continue
        claims[va].add((cls, method))
        evidence[va] = (cls, offset, method, confidence, "slot")

    # Overrides: a subclass slot whose VA differs from the base slot's VA is the
    # subclass's implementation of the same virtual.
    for cls, slots in tables.items():
        parent = desc.get(base.get(cls, ""))
        if not parent or parent not in tables:
            continue
        for offset, va in slots.items():
            if tables[parent].get(offset) in (None, va):
                continue
            if va not in observed or va in named:
                continue
            inherited = labelled.get((parent, offset))
            if not inherited:
                continue
            method = inherited[0]
            claims[va].add((cls, method))
            evidence.setdefault(va, (cls, offset, method, inherited[1], "override"))

    out = []
    skipped = []
    for va, pairs in sorted(claims.items()):
        if va not in starts:
            skipped.append((va, ["alias"], ["not a function entry"]))
            continue
        classes = {c for c, _ in pairs}
        methods = {m for _, m in pairs}
        if len(classes) > 1 and len(methods) > 1:
            skipped.append((va, sorted(classes), sorted(methods)))
            continue
        cls, method = sorted(pairs)[0]
        name = f"{snake(cls)}_{snake(method)}"
        out.append({"va": va, "name": name, "class": cls, "method": method,
                    "kind": evidence[va][4], "confidence": evidence[va][3]})
    return out, skipped


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()

    sys.path.insert(0, str(TOOLS))
    import coverage

    observed = coverage.load_dumps()
    rows, skipped = candidates(observed)
    print(f"candidates: {len(rows)}  skipped (ambiguous): {len(skipped)}")
    for row in rows[:10]:
        print(f"  {row['va']} {row['name']}  [{row['kind']} {row['confidence']}]")
    for va, classes, methods in skipped[:5]:
        print(f"  skip {va}: {classes} {methods}")

    if args.write:
        with open(SYMBOLS, "a", newline="") as f:
            w = csv.writer(f, lineterminator="\n")
            for row in rows:
                w.writerow([row["va"], row["name"], "ui" if row["class"].startswith(("CMWnd", "CW"))
                            else "engine", 
                            f"{row['class']} slot {row['method']} ({row['kind']}, "
                            f"{row['confidence']} confidence)",
                            row["confidence"], "", "tools/function_names/known_vtables.csv + slot tables"])
        print(f"appended {len(rows)} rows to {SYMBOLS.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
