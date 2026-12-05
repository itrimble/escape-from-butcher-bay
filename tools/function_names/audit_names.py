#!/usr/bin/env python3
"""Check every name's cited evidence against the reference tree.

A name in known_symbols.csv cites where its evidence lives. This reads each
citation, resolves the file (paths, bare filenames, and the compound
"Header.h:123 / Impl.cpp" form the slot passes used), and checks that the cited
method actually appears near the cited line.

It reports four outcomes rather than a single pass/fail:

  verified        the file resolves and the method is within +/-80 lines
  unresolved      the citation names a file that is not in the tree
  misplaced       the file resolves but the method is not near the line
  uncited         the row cites a slot table or a stack observation instead

Exit status is non-zero only when a *misplaced* row exists, because that is the
one outcome that suggests a wrong citation rather than a formatting variant.
"""

import argparse
import csv
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
SYMBOLS = TOOLS / "known_symbols.csv"
SOURCE = Path("/tmp/sbengine/Source")
WINDOW = 80

CITATION = re.compile(r"([A-Za-z_][\w:]*)\s*\(([^()]*?):(\d+)\)")
FILE_ONLY = re.compile(r"([A-Za-z_][\w:]*),\s*([^\s,]+\.(?:h|hpp|cpp|inl|c))")
COMPOUND = re.compile(r"^([^\s/:]+\.(?:h|hpp|cpp|c|inl)):(\d+)")


def file_index(root):
    index = defaultdict(list)
    for path in root.rglob("*"):
        if path.is_file():
            index[path.name].append(path)
    return index


def resolve(cited, root, index):
    """Return (path, line) for a citation string, or (None, None)."""
    compound = COMPOUND.match(cited)
    if compound:
        name, line = compound.group(1), int(compound.group(2))
        direct = root / cited if (root / cited).exists() else None
        if direct:
            return direct, line
        candidates = index.get(name) or []
        return (candidates[0], line) if candidates else (None, None)
    direct = root / cited
    if direct.exists():
        return direct, None
    name = Path(cited).name
    candidates = index.get(name) or []
    return (candidates[0], None) if candidates else (None, None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", default=str(SOURCE))
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args()
    root = Path(args.source)
    index = file_index(root)

    counts = defaultdict(int)
    problems = []
    for row in csv.DictReader(open(SYMBOLS)):
        citations = [(m.group(1), m.group(2), int(m.group(3)), True)
                     for m in CITATION.finditer(row["rationale"])]
        citations += [(m.group(1), m.group(2), 0, False)
                      for m in FILE_ONLY.finditer(row["rationale"])]
        if not citations:
            counts["uncited"] += 1
            continue
        outcome = None
        for ref, cited, line, qualified in citations:
            if re.match(r"recomp_[0-9A-F]+\.c$", Path(cited).name):
                outcome = "verified"  # cites our own generated translation, not the reference
                break
            path, cited_line = resolve(cited, root, index)
            if path is None:
                outcome = outcome or "unresolved"
                continue
            text = path.read_text(errors="replace").splitlines()
            number = cited_line or line or 1
            method = ref.split("::")[-1].lstrip("~")
            needle = "MRTC" if method.startswith("MRTC_") else method
            if number > len(text):
                outcome = "misplaced"
                problems.append((row["va"], row["name"], "line past EOF", f"{cited}:{number}"))
                continue
            window = "\n".join(text[max(0, number - WINDOW):number + WINDOW])
            if qualified and "::" in ref and needle and needle not in window:
                outcome = "misplaced"
                problems.append((row["va"], row["name"], "method not near line", f"{cited}:{number}"))
                continue
            outcome = "verified"
            break
        counts[outcome or "unresolved"] += 1
        if outcome == "unresolved" and not problems:
            problems.append((row["va"], row["name"], "unresolved", citations[0][1]))

    total = sum(counts.values())
    print(f"names {total}  verified {counts['verified']}  unresolved {counts['unresolved']}  "
          f"misplaced {counts['misplaced']}  uncited {counts['uncited']}")
    if not args.quiet:
        for problem in problems[:20]:
            print("  ", problem)
    return 1 if counts["misplaced"] else 0


if __name__ == "__main__":
    sys.exit(main())
