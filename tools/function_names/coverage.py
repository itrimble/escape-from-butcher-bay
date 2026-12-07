#!/usr/bin/env python3
"""Coverage and disposition for the declared naming scope.

Definitions (mirrored in docs/REMAKE_ROADMAP_AND_DIFFERENTIAL_NAMING.md):

  total     functions the recompiler emitted, counted from src/recomp/gen/recomp_funcs.h
  observed  distinct guest VAs present in the five committed profile dumps
  named     observed VAs that carry a row in known_symbols.csv
  rejected  observed VAs without a name, each with a non-empty reason; the reason
            records whether the function was reviewed and refused, or deferred
  solved    a registry class with at least one labelled slot in a committed slot table

The declared scope is the observed set, not the whole binary. A function that
only ever runs behind an indirect call never enters the bitmap, so it is outside
this denominator by construction and is reported as such.

Everything here reads committed files except --write-classes, which needs the
retail image and the 2006 reference source to rebuild the class table.
"""

import argparse
import csv
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
PIPE = ROOT / "pipeline" / "omarchy-profile-20261203"

SYMBOLS = TOOLS / "known_symbols.csv"
VTABLES = TOOLS / "known_vtables.csv"
SOURCE_SLOTS = TOOLS / "known_source_slots.csv"
CMWND_SLOTS = TOOLS / "known_cmwnd_slots.csv"
WORLD_SLOTS = TOOLS / "known_world_slots.csv"
CWCLIENT_SLOTS = TOOLS / "known_cwclient_slots.csv"
CWSERVER_SLOTS = TOOLS / "known_cwserver_slots.csv"
FAMILY_SLOTS = TOOLS / "known_families_slots.csv"
PHYS_SLOTS = TOOLS / "known_phys_slots.csv"
SOUND_SLOTS = TOOLS / "known_sound_slots.csv"
FRONTEND_SLOTS = TOOLS / "known_frontend_slots.csv"
MODEL_SLOTS = TOOLS / "known_model_slots.csv"
INHERITED_SLOTS = TOOLS / "known_inherited_slots.csv"
OVERRIDE_SLOTS = TOOLS / "known_override_slots.csv"
VBOP_SLOTS = TOOLS / "known_vbop_slots.csv"
DATACORE_SLOTS = TOOLS / "known_datacore_slots.csv"
MWIN_LIST_SLOTS = TOOLS / "known_mwin_list_slots.csv"
RENDER_CONTEXT_SLOTS = TOOLS / "known_render_context_slots.csv"
SLOT_LABELS = TOOLS / "known_slot_labels.csv"
CLASSES = TOOLS / "known_classes.csv"

DISPOSITIONS = PIPE / "dispositions-20261205.csv"
CLASS_STATUS = PIPE / "class-status-20261205.csv"

DUMP_GLOB = "dump.*.txt"
REPORTS = (
    PIPE / "naming-pass-20261205.md",
    PIPE / "naming-pass-2-20261205.md",
    PIPE / "naming-pass-3-20261205.md",
    PIPE / "naming-pass-4-20261205.md",
)

SLOT_TABLES = (SOURCE_SLOTS, CMWND_SLOTS, WORLD_SLOTS, CWCLIENT_SLOTS, CWSERVER_SLOTS,
               FAMILY_SLOTS, PHYS_SLOTS, SOUND_SLOTS, FRONTEND_SLOTS, MODEL_SLOTS,
               VBOP_SLOTS, DATACORE_SLOTS, MWIN_LIST_SLOTS, RENDER_CONTEXT_SLOTS,
               SLOT_LABELS, INHERITED_SLOTS, OVERRIDE_SLOTS)

REVIEWED = re.compile(r"\*\*([^*]+?)\s*\((\d+)\)\.\*\*")
VA = re.compile(r"0x[0-9A-Fa-f]{8}")


def read_csv(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def load_dumps():
    """Distinct observed VAs, and how many dumps each one appears in."""
    seen = {}
    for path in sorted(PIPE.glob(DUMP_GLOB)):
        for line in path.read_text().split():
            line = line.strip().lower()
            if not line or not line.startswith("0x"):
                continue
            seen[line] = seen.get(line, 0) + 1
    return seen


def load_symbols():
    """Named VAs, keyed by their normalised lowercase hex form."""
    named = {}
    for row in read_csv(SYMBOLS):
        named[row["va"].lower()] = row["name"]
    return named


def load_reviewed():
    """VAs a report says were reviewed and refused, with the report's category.

    Only bold category headings that carry a count are treated as reject
    categories, so progress prose and accepted-row tables never contribute.
    """
    reviewed = {}
    for path in REPORTS:
        if not path.exists():
            continue
        reason = None
        for line in path.read_text().splitlines():
            head = REVIEWED.search(line)
            if head:
                reason = head.group(1).strip().lower()
            elif line.startswith("## ") or line.startswith("# "):
                reason = None
            if reason is None:
                continue
            for va in VA.findall(line):
                reviewed.setdefault(va.lower(), reason)
    return reviewed


def build_dispositions(observed, named, reviewed):
    """One row per observed VA. Sorted, so a rerun rewrites the same bytes."""
    rows = []
    for va in sorted(observed):
        if va in named:
            rows.append({"va": va, "status": "named", "basis": "", "reason": "",
                         "symbol": named[va]})
            continue
        if va in reviewed:
            rows.append({"va": va, "status": "rejected", "basis": "reviewed",
                         "reason": reviewed[va], "symbol": ""})
            continue
        rows.append({"va": va, "status": "rejected", "basis": "deferred",
                     "reason": "deferred: not reviewed (outside the reviewed queue)",
                     "symbol": ""})
    return rows


def reconcile(dispositions, observed):
    """Pure check: every observed VA exactly once, named + rejected = observed."""
    names = [r["va"] for r in dispositions]
    if len(names) != len(set(names)):
        return False, "duplicate VA in dispositions"
    if set(names) != set(observed):
        missing = set(observed) - set(names)
        extra = set(names) - set(observed)
        return False, f"set mismatch: {len(missing)} missing, {len(extra)} extra"
    for row in dispositions:
        if row["status"] not in ("named", "rejected"):
            return False, f"{row['va']}: unknown status {row['status']}"
        if row["status"] == "rejected" and not row["reason"].strip():
            return False, f"{row['va']}: rejected without a reason"
        if row["status"] == "named" and not row["symbol"].strip():
            return False, f"{row['va']}: named without a symbol"
    if len(dispositions) != len(observed):
        return False, "count mismatch"
    return True, "ok"


def load_slot_coverage():
    """Labelled slots per class from the committed slot tables.

    A label only counts when the vtable table carries the matching row. Some
    families (CStr, CReferenceCount, the CAI_Action set) were labelled before
    their tables were trimmed away or found not to exist; counting those rows
    would raise the labelled share for slots no class owns.
    """
    existing = {(row["class"], row["slot_offset"]) for row in read_csv(VTABLES)}
    per_class = {}
    for path in SLOT_TABLES:
        if not path.exists():
            continue
        for row in read_csv(path):
            if (row["class"], row["slot_offset"]) not in existing:
                continue
            per_class.setdefault(row["class"], set()).add(row["slot_offset"])
    return per_class


def load_class_rows():
    return read_csv(CLASSES)


def build_class_status():
    """Solve-or-unsolvable for every registry class.

    Needs the retail image (registry, tables) and the reference source (headers,
    base chains). Run once and commit the result; the audit reads the CSV.
    """
    sys.path.insert(0, str(TOOLS))
    import vtable_map
    import source_slots

    xbe = vtable_map.Xbe(ROOT / "game_files" / "default.xbe")
    registry = vtable_map.read_registry(xbe)
    tables = {}
    for row in read_csv(VTABLES):
        tables.setdefault(row["class"], {})[row["slot_offset"]] = row["function_va"]
    labelled = load_slot_coverage()
    classes = source_slots.parse_source(Path("/tmp/sbengine/Source"))
    name_by_desc = {f"0x{va:08X}": name for va, name, _factory, _base in registry}
    base_by_name = {name: f"0x{base:08X}" if base else "" for _va, name, _f, base in registry}

    def inherited(name):
        """An ancestor whose table this class repeats, if the ancestor is fully labelled."""
        seen = set()
        parent = base_by_name.get(name, "")
        while parent and parent in name_by_desc and parent not in seen:
            seen.add(parent)
            ancestor = name_by_desc[parent]
            if labelled.get(ancestor):
                if tables.get(name) == tables.get(ancestor):
                    return ancestor, 0
                differing = sum(1 for off, va in tables.get(name, {}).items()
                                if tables.get(ancestor, {}).get(off) != va)
                return ancestor, differing
            parent = base_by_name.get(ancestor, "")
        return None, 0

    rows = []
    for va, name, factory, base in registry:
        has_table = name in tables
        has_header = name in classes
        chain = bool(has_header and source_slots.chain_ok(classes, name)) if has_header else False
        slots = len(tables.get(name, ()))
        labelled_slots = len(labelled.get(name, ()))
        ancestor, differing = inherited(name) if not labelled_slots else (None, 0)
        # Solved means every slot accounted for: labelled here, or inherited from a
        # fully labelled ancestor with no override. A partly labelled class is not
        # solved; its gap is recorded rather than hidden behind one label.
        if slots and labelled_slots == slots:
            status, reason = "solved", ""
        elif ancestor and differing == 0 and labelled.get(ancestor) and \
                len(labelled.get(ancestor, ())) == len(tables.get(ancestor, {})):
            status, reason = "solved", f"inherits {ancestor} with no override"
        elif not has_table:
            status, reason = "unsolvable", "no discoverable vtable for the registry record"
        elif labelled_slots:
            status, reason = ("unsolvable",
                              f"{slots - labelled_slots} of {slots} slots unlabelled")
        elif ancestor and differing:
            status, reason = ("unsolvable",
                              f"{differing} override(s) against {ancestor}, none labelled")
        elif not has_header:
            status, reason = "unsolvable", "no class definition in the 2006 reference source"
        elif not chain:
            status, reason = "unsolvable", "multiple inheritance; declaration order not projectable"
        else:
            status, reason = "unsolvable", "table present, no slot labelled (drift past a known point)"
        rows.append({"class": name, "descriptor_va": f"0x{va:08X}",
                     "base_va": f"0x{base:08X}" if base else "",
                     "has_table": int(has_table), "has_header": int(has_header),
                     "chain_ok": int(chain), "slots": slots,
                     "labelled_slots": labelled_slots,
                     "status": status, "reason": reason})
    rows.sort(key=lambda r: r["class"])
    return rows


def load_dispositions():
    return read_csv(DISPOSITIONS)


def load_class_status():
    return read_csv(CLASS_STATUS)


def count_total_functions():
    header = ROOT / "src" / "recomp" / "gen" / "recomp_funcs.h"
    return sum(1 for line in header.read_text().splitlines()
               if line.startswith("void sub_"))


def summary():
    observed = load_dumps()
    named = load_symbols()
    dispositions = load_dispositions()
    classes = load_class_status()
    slots = load_slot_coverage()
    tables = read_csv(VTABLES)

    ok, why = reconcile(dispositions, observed)
    named_n = sum(1 for r in dispositions if r["status"] == "named")
    named_total = len(named)
    rejected_n = sum(1 for r in dispositions if r["status"] == "rejected")
    reviewed_n = sum(1 for r in dispositions if r["basis"] == "reviewed")
    deferred_n = sum(1 for r in dispositions if r["basis"] == "deferred")
    solved = sum(1 for r in classes if r["status"] == "solved")
    unsolvable = sum(1 for r in classes if r["status"] == "unsolvable")
    labelled_slots = len({(c, s) for c, offs in slots.items() for s in offs})
    total_slots = len(tables)
    total = count_total_functions()

    return {
        "ok": ok,
        "problem": why,
        "total": total,
        "observed": len(observed),
        "named": named_n,
        "named_total": named_total,
        "rejected": rejected_n,
        "reviewed": reviewed_n,
        "deferred": deferred_n,
        "classes": len(classes),
        "solved": solved,
        "unsolvable": unsolvable,
        "slots": total_slots,
        "labelled_slots": labelled_slots,
    }


def pct(part, whole):
    return f"{100.0 * part / whole:.2f}%" if whole else "n/a"


def print_report(s):
    print("Naming coverage, declared scope = the observed set")
    print()
    print(f"  total recompiled functions : {s['total']}")
    print(f"  observed (five dumps)      : {s['observed']}  ({pct(s['observed'], s['total'])} of total)")
    print(f"  named                      : {s['named']}  ({pct(s['named'], s['observed'])} of observed)")
    print(f"    symbol rows in the table  : {s['named_total']}  "
          f"({s['named_total'] - s['named']} name functions the dumps never saw)")
    print(f"  rejected                   : {s['rejected']}  ({pct(s['rejected'], s['observed'])} of observed)")
    print(f"    reviewed and refused     : {s['reviewed']}")
    print(f"    deferred, not reviewed   : {s['deferred']}")
    print(f"  named + rejected == observed: {s['named'] + s['rejected'] == s['observed']}")
    print()
    print(f"  registry classes           : {s['classes']}")
    print(f"    solved                   : {s['solved']}  ({pct(s['solved'], s['classes'])})")
    print(f"    unsolvable, evidence     : {s['unsolvable']}  ({pct(s['unsolvable'], s['classes'])})")
    print()
    print(f"  vtable slots               : {s['slots']}")
    print(f"    labelled                 : {s['labelled_slots']}  ({pct(s['labelled_slots'], s['slots'])})")
    print()
    print(f"  reconciliation             : {'OK' if s['ok'] else 'FAIL: ' + s['problem']}")
    print()
    print("  Deferred is not complete. The gap is the observed functions that carry no")
    print("  name and were never reviewed; it is reported here rather than rounded up.")


def write_all():
    observed = load_dumps()
    named = load_symbols()
    reviewed = load_reviewed()
    rows = build_dispositions(observed, named, reviewed)
    # review_deferred.py records what each rejected body actually contains. That
    # work must survive a rewrite, or the table falls back to the generic stamp.
    if DISPOSITIONS.exists():
        prior = {r["va"]: r for r in read_csv(DISPOSITIONS)}
        for row in rows:
            old = prior.get(row["va"])
            if (old and row["status"] == "rejected" and old.get("basis") == "reviewed"
                    and old.get("reason", "").strip()
                    and "deferred: not reviewed" not in old["reason"]):
                row["basis"] = "reviewed"
                row["reason"] = old["reason"]
    DISPOSITIONS.parent.mkdir(parents=True, exist_ok=True)
    with open(DISPOSITIONS, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["va", "status", "basis", "reason", "symbol"],
                           lineterminator="\n")
        w.writeheader()
        w.writerows(rows)

    classes = build_class_status()
    with open(CLASS_STATUS, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(classes[0].keys()), lineterminator="\n")
        w.writeheader()
        w.writerows(classes)

    with open(CLASSES, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["class", "descriptor_va", "base_va", "has_table",
                                          "has_header", "chain_ok", "slots",
                                          "labelled_slots", "status", "reason"],
                           lineterminator="\n")
        w.writeheader()
        w.writerows(classes)
    return len(rows), len(classes)


def families(limit=10):
    """Remaining observed slot entries per class, largest first."""
    observed = load_dumps()
    named = load_symbols()
    per_class = {}
    for row in read_csv(VTABLES):
        va = row["function_va"].lower()
        if va in observed and va not in named:
            per_class[row["class"]] = per_class.get(row["class"], 0) + 1
    for cls, count in sorted(per_class.items(), key=lambda kv: (-kv[1], kv[0]))[:limit]:
        print(f"  {count:4d}  {cls}")
    return 0


def check():
    s = summary()
    if not s["ok"]:
        print(f"FAIL: {s['problem']}", file=sys.stderr)
        return 1
    if s["named"] + s["rejected"] != s["observed"]:
        print("FAIL: named + rejected != observed", file=sys.stderr)
        return 1
    if s["solved"] + s["unsolvable"] != s["classes"]:
        print("FAIL: solved + unsolvable != registry classes", file=sys.stderr)
        return 1
    missing = [r["class"] for r in load_class_status()
               if r["status"] == "unsolvable" and not r["reason"].strip()]
    if missing:
        print(f"FAIL: unsolvable without evidence: {missing[:5]}", file=sys.stderr)
        return 1
    return 0


def audit_disposition():
    """Every observed VA exactly once, no rejected entry without a reason."""
    observed = load_dumps()
    rows = load_dispositions()
    seen = {}
    no_reason = []
    bad_status = []
    for row in rows:
        seen[row["va"]] = seen.get(row["va"], 0) + 1
        if row["status"] == "rejected" and not row["reason"].strip():
            no_reason.append(row["va"])
        if row["status"] not in ("named", "rejected"):
            bad_status.append(row["va"])
    dupes = [va for va, n in seen.items() if n > 1]
    unassigned = sorted(set(observed) - set(seen))
    print(f"observed VAs in the five dumps : {len(observed)}")
    print(f"disposition rows               : {len(rows)}")
    print(f"named                          : {sum(1 for r in rows if r['status'] == 'named')}")
    print(f"rejected                       : {sum(1 for r in rows if r['status'] == 'rejected')}")
    print(f"  reviewed and refused         : {sum(1 for r in rows if r['basis'] == 'reviewed')}")
    print(f"  deferred, not reviewed       : {sum(1 for r in rows if r['basis'] == 'deferred')}")
    print(f"duplicate rows                 : {len(dupes)}")
    print(f"observed VAs with no row       : {len(unassigned)}")
    print(f"rejected rows without a reason : {len(no_reason)}")
    print(f"rows with an unknown status    : {len(bad_status)}")
    ok = not dupes and not unassigned and not no_reason and not bad_status
    print(f"disposition audit              : {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def audit_classes():
    """Every registry class has a status, and every unsolvable one names evidence."""
    status_rows = load_class_status()
    names = [r["class"] for r in status_rows]
    dupes = [n for n in set(names) if names.count(n) > 1]
    bad = [r["class"] for r in status_rows if r["status"] not in ("solved", "unsolvable")]
    no_evidence = [r["class"] for r in status_rows
                   if r["status"] == "unsolvable" and not r["reason"].strip()]
    solved = sum(1 for r in status_rows if r["status"] == "solved")
    unsolvable = sum(1 for r in status_rows if r["status"] == "unsolvable")
    tables = {r["class"] for r in read_csv(VTABLES)}
    absent = sorted(tables - set(names))
    print(f"registry classes               : {len(status_rows)}")
    print(f"solved                         : {solved}")
    print(f"unsolvable with evidence       : {unsolvable}")
    print(f"duplicate rows                 : {len(dupes)}")
    print(f"rows with an unknown status    : {len(bad)}")
    print(f"unsolvable without evidence    : {len(no_evidence)}")
    print(f"table classes missing from list: {len(absent)}")
    ok = (not dupes and not bad and not no_evidence and not absent
          and solved + unsolvable == len(status_rows))
    print(f"class-status audit             : {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def audit_parser():
    """The five dumps still yield 548 / 442 / 449 / 818 functions."""
    import subprocess
    args = [sys.executable, str(TOOLS / "name_from_profile.py"),
            "--control", str(PIPE / "dump.1.txt"),
            "--action", f"pause={PIPE / 'dump.2.txt'}",
            "--action", f"move={PIPE / 'dump.3.txt'}",
            "--action", f"interact={PIPE / 'dump.4.txt'}",
            "--action", f"attack={PIPE / 'dump.5.txt'}",
            "--json", str(Path("/dev/null")), "--csv", str(Path("/dev/null"))]
    out = subprocess.run(args, capture_output=True, text=True)
    text = out.stdout + out.stderr
    want = {"pause": 548, "move": 442, "interact": 449, "attack": 818}
    got = {}
    for line in text.splitlines():
        head = line.split(":", 1)[0].strip()
        if head in want:
            for word in line.replace(",", " ").split():
                if word.isdigit():
                    got[head] = int(word)
                    break
    for key, expected in want.items():
        print(f"{key:9s}: {got.get(key)} (expected {expected})")
    ok = got == want
    print(f"parser audit                   : {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def audit_csv():
    """Every table has its full field count and no duplicate key."""
    checks = [
        (SYMBOLS, None, "va"),
        (VTABLES, None, ("class", "slot_offset")),
        (SOURCE_SLOTS, None, ("class", "slot_offset")),
        (CMWND_SLOTS, None, ("class", "slot_offset")),
        (WORLD_SLOTS, None, ("class", "slot_offset")),
        (CLASSES, None, "class"),
    ]
    ok = True
    for path, _width, key in checks:
        with open(path, newline="") as f:
            reader = csv.reader(f)
            header = next(reader)
            rows = list(reader)
        short = sum(1 for r in rows if len(r) != len(header))
        keys = [tuple(r[header.index(k)] for k in (key if isinstance(key, tuple) else (key,)))
                for r in rows]
        dupes = len(keys) - len(set(keys))
        good = short == 0 and dupes == 0
        ok = ok and good
        print(f"{path.name:28s} rows {len(rows):6d} fields {len(header)} "
              f"short {short} dupe-key {dupes}  {'ok' if good else 'FAIL'}")
    print(f"csv audit                      : {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true",
                        help="regenerate the disposition and class tables")
    parser.add_argument("--check", action="store_true", help="exit non-zero on inconsistency")
    parser.add_argument("--audit-disposition", action="store_true")
    parser.add_argument("--audit-classes", action="store_true")
    parser.add_argument("--audit-parser", action="store_true")
    parser.add_argument("--audit-csv", action="store_true")
    parser.add_argument("--families", action="store_true",
                        help="largest remaining families by observed unnamed slot entries")
    parser.add_argument("--json", action="store_true", help="print the summary as JSON")
    args = parser.parse_args()

    if args.write:
        rows, classes = write_all()
        print(f"wrote {rows} dispositions and {classes} class rows")
    if args.audit_disposition:
        return audit_disposition()
    if args.audit_classes:
        return audit_classes()
    if args.audit_parser:
        return audit_parser()
    if args.audit_csv:
        return audit_csv()
    if args.families:
        return families()
    if args.check:
        return check()
    s = summary()
    if args.json:
        print(json.dumps(s, indent=2, sort_keys=True))
    else:
        print_report(s)
    return 0 if s["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
