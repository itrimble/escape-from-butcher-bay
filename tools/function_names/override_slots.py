#!/usr/bin/env python3
"""Propagate base method names to 2004 subclasses through their own vtables.

If a subclass table agrees with its parent at several offsets, the tables are
aligned and the inheritance link is real. At an aligned offset where the
subclass holds a *different* function, that function is the subclass's override
of the parent's method — no 2006 source needed.

Guardrails:
  * the two tables must share at least two identical slot pointers, which proves
    the alignment and the inheritance link;
  * the override target must not be a shared stub installed across many classes
    (identical-code folding), because a shared body carries no class identity.

Emits tools/function_names/known_override_slots.csv.
"""

import argparse
import csv
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
OUT = TOOLS / "known_override_slots.csv"

LABEL_TABLES = (
    "known_source_slots.csv", "known_cmwnd_slots.csv", "known_world_slots.csv",
    "known_cwclient_slots.csv", "known_cwserver_slots.csv", "known_families_slots.csv",
    "known_phys_slots.csv", "known_sound_slots.csv", "known_datacore_slots.csv",
    "known_mwin_list_slots.csv", "known_model_slots.csv", "known_vbop_slots.csv",
    "known_inherited_slots.csv", "known_render_context_slots.csv", "known_slot_labels.csv",
)
MIN_SHARED = 2
MAX_CLASSES_PER_BODY = 3
FIELD = ["class", "slot_offset", "method", "source_file", "source_line",
         "confidence", "evidence"]


def load():
    tables = defaultdict(dict)
    for row in csv.DictReader(open(TOOLS / "known_vtables.csv")):
        tables[row["class"]][row["slot_offset"]] = row["function_va"].lower()
    classes = list(csv.DictReader(open(TOOLS / "known_classes.csv")))
    desc = {row["descriptor_va"]: row["class"] for row in classes}
    parent = {row["class"]: row["base_va"] for row in classes}
    labels = {}
    for name in LABEL_TABLES:
        path = TOOLS / name
        if not path.exists():
            continue
        for row in csv.DictReader(open(path)):
            labels[(row["class"], row["slot_offset"])] = row
    uses = Counter()
    for slots in tables.values():
        for va in slots.values():
            uses[va] += 1
    return tables, desc, parent, labels, uses


def nearest_parent(cls, tables, desc, parent):
    cur = parent.get(cls, "")
    seen = set()
    while cur and cur in desc and cur not in seen:
        seen.add(cur)
        name = desc[cur]
        if name in tables:
            return name
        cur = parent.get(name, "")
    return None


def override_rows():
    tables, desc, parent, labels, uses = load()
    rows = []
    for cls, slots in tables.items():
        base = nearest_parent(cls, tables, desc, parent)
        if not base:
            continue
        shared = sum(1 for off, va in slots.items() if tables[base].get(off) == va)
        if shared < MIN_SHARED:
            continue
        for offset, va in slots.items():
            if (cls, offset) in labels:
                continue
            base_va = tables[base].get(offset)
            if base_va is None or base_va == va:
                continue
            label = labels.get((base, offset))
            if not label:
                continue
            if uses[va] > MAX_CLASSES_PER_BODY:
                continue  # folded shared body, no class identity
            rows.append({
                "class": cls, "slot_offset": offset, "method": label["method"],
                "source_file": label.get("source_file", ""),
                "source_line": label.get("source_line", ""),
                "confidence": "high",
                "evidence": (f"override of {base}::{label['method']}: {cls} shares {shared} "
                             f"identical slot pointer(s) with {base} at aligned offsets, and "
                             f"holds {va} where {base} holds {base_va}"),
            })
    rows.sort(key=lambda r: (r["class"], int(r["slot_offset"], 16)))
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    rows = override_rows()
    print(f"{len(rows)} subclass overrides inherit their base method's name")
    if args.write:
        with open(OUT, "w", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=FIELD, lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
        print(f"wrote {OUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
