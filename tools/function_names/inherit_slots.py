#!/usr/bin/env python3
"""Label subclass slots that are address-identical to a labelled ancestor.

A subclass table entry that holds the same function address at the same offset
as its base's labelled entry *is* that base implementation, inherited. No body
reading is involved and no judgement is made: the equality is the evidence.

Emits tools/function_names/known_inherited_slots.csv.
"""

import argparse
import csv
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
OUT = TOOLS / "known_inherited_slots.csv"

LABEL_TABLES = (
    "known_source_slots.csv", "known_cmwnd_slots.csv", "known_world_slots.csv",
    "known_cwclient_slots.csv", "known_cwserver_slots.csv", "known_families_slots.csv",
    "known_phys_slots.csv", "known_sound_slots.csv", "known_datacore_slots.csv",
    "known_mwin_list_slots.csv", "known_model_slots.csv", "known_vbop_slots.csv",
    "known_render_context_slots.csv", "known_slot_labels.csv",
)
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
    return tables, desc, parent, labels


def chain(cls, desc, parent):
    """Ancestors of a class, nearest first."""
    out = []
    cur = parent.get(cls, "")
    seen = set()
    while cur and cur in desc and cur not in seen:
        seen.add(cur)
        name = desc[cur]
        out.append(name)
        cur = parent.get(name, "")
    return out


def inherited_rows():
    tables, desc, parent, labels = load()
    rows = []
    for cls, slots in tables.items():
        ancestors = chain(cls, desc, parent)
        if not ancestors:
            continue
        for offset, va in slots.items():
            if (cls, offset) in labels:
                continue
            for ancestor in ancestors:
                if tables.get(ancestor, {}).get(offset) != va:
                    continue
                label = labels.get((ancestor, offset))
                if not label:
                    continue
                rows.append({
                    "class": cls, "slot_offset": offset, "method": label["method"],
                    "source_file": label.get("source_file", ""),
                    "source_line": label.get("source_line", ""),
                    "confidence": "high",
                    "evidence": (f"inherits {ancestor} {offset}: identical function address "
                                 f"{va} at the identical offset"),
                })
                break
    rows.sort(key=lambda r: (r["class"], int(r["slot_offset"], 16)))
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    rows = inherited_rows()
    print(f"{len(rows)} subclass slots are address-identical to a labelled ancestor")
    if args.write:
        with open(OUT, "w", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=FIELD, lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
        print(f"wrote {OUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
