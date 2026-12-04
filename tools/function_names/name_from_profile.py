#!/usr/bin/env python3
"""Turn RECOMP_CALL_PROFILE dump files into a reviewable symbol diff.

Each dump is one VA per line, written by src/recomp_profile.c. The control dump
is subtracted from every action dump. Outputs JSON and CSV with the containing
generated function, the known seed name if any, and a one-line rationale.
"""

import argparse
import bisect
import csv
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GEN = ROOT / "src" / "recomp" / "gen"
KNOWN = ROOT / "tools" / "function_names" / "known_symbols.csv"
FUNC_RE = re.compile(
    r"/\*\*(.*?)\*/\s*void\s+(sub_[0-9A-Fa-f]+)\s*\(void\)",
    re.S,
)
ORIG_RE = re.compile(r"Original:\s*0x([0-9A-Fa-f]+)\s*-\s*0x([0-9A-Fa-f]+)")
CAT_RE = re.compile(r"Category:\s*([^\n*]+)")
DUMP_RE = re.compile(r"0x([0-9A-Fa-f]+)")


def load_known(path):
    known = {}
    with path.open(newline="") as f:
        for row in csv.DictReader(f):
            known[int(row["va"], 16)] = row
    return known


def load_functions():
    functions = []
    for path in sorted(GEN.glob("recomp_*.c")):
        text = path.read_text(errors="ignore")
        for match in FUNC_RE.finditer(text):
            block, name = match.group(1), match.group(2)
            orig = ORIG_RE.search(block)
            if not orig:
                continue
            start = int(orig.group(1), 16)
            end = int(orig.group(2), 16)
            cat = CAT_RE.search(block)
            line = text.count("\n", 0, match.start()) + 1
            functions.append(
                {
                    "start": start,
                    "end": end,
                    "name": name,
                    "file": str(path.relative_to(ROOT)),
                    "line": line,
                    "category": cat.group(1).strip() if cat else "",
                }
            )
    functions.sort(key=lambda item: item["start"])
    return functions


def containing(functions, starts, va):
    index = bisect.bisect_right(starts, va) - 1
    if index < 0:
        return None
    func = functions[index]
    return func if va < func["end"] else None


def load_dump(path):
    values = set()
    for line in path.read_text(errors="ignore").splitlines():
        match = DUMP_RE.search(line)
        if match:
            values.add(int(match.group(1), 16))
    return values


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--known", type=Path, default=KNOWN)
    parser.add_argument("--control", type=Path, required=True)
    parser.add_argument(
        "--action",
        action="append",
        default=[],
        metavar="LABEL=FILE",
        help="repeat for each action dump",
    )
    parser.add_argument("--json", type=Path, required=True)
    parser.add_argument("--csv", type=Path, required=True)
    args = parser.parse_args()

    if not args.action:
        parser.error("at least one --action is required")

    known = load_known(args.known)
    functions = load_functions()
    starts = [item["start"] for item in functions]
    control = load_dump(args.control)
    rows = []

    for spec in args.action:
        if "=" not in spec:
            parser.error(f"bad --action {spec!r}; expected LABEL=FILE")
        label, path = spec.split("=", 1)
        action = load_dump(Path(path))
        unique = sorted(action - control)
        seen_entries = set()
        for va in unique:
            func = containing(functions, starts, va)
            entry = func["start"] if func else va
            # A manual/code-only entry may be seeded even when the generated
            # comments put it inside a larger function (e.g. 0x00355600).
            seed = known.get(va) or known.get(entry)
            if seed and va in known:
                entry = va
            if entry in seen_entries:
                continue
            seen_entries.add(entry)
            if seed:
                name = seed["name"]
                subsystem = seed["subsystem"]
                # Older rows call the rationale column "comment".
                rationale = seed.get("rationale") or seed.get("comment") or ""
                status = "seeded"
            else:
                name = f"sub_{entry:08X}"
                subsystem = func["category"] if func and func["category"] else ""
                if func:
                    rationale = (
                        f"{label} hit 0x{va:08X} in {func['file']}:{func['line']}; "
                        "inspect the generated body before naming"
                    )
                else:
                    rationale = f"{label} hit 0x{va:08X} outside a known function range"
                status = "review"
            current = func["name"] if func else ""
            if entry == va:
                current = f"sub_{va:08X}"
            rows.append(
                {
                    "action": label,
                    "hit_va": f"0x{va:08X}",
                    "function_va": f"0x{entry:08X}",
                    "current_name": current,
                    "proposed_name": name,
                    "subsystem": subsystem,
                    "category": func["category"] if func else "",
                    "status": status,
                    "rationale": rationale,
                }
            )

    args.json.parent.mkdir(parents=True, exist_ok=True)
    args.csv.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "control_dump": str(args.control),
        "control_functions": len(control),
        "actions": {},
        "rows": rows,
    }
    for row in rows:
        payload["actions"].setdefault(row["action"], []).append(row)
    args.json.write_text(json.dumps(payload, indent=2) + "\n")

    with args.csv.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0].keys()) if rows else [])
        if rows:
            writer.writeheader()
            writer.writerows(rows)

    for label, items in payload["actions"].items():
        seeded = sum(1 for item in items if item["status"] == "seeded")
        print(f"{label}: {len(items)} functions ({seeded} seeded, {len(items)-seeded} review)")
    print(f"wrote {args.json} and {args.csv}")


if __name__ == "__main__":
    sys.exit(main())
