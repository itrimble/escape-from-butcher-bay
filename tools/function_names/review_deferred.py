#!/usr/bin/env python3
"""Review every deferred observed function against its own body evidence.

The disposition table currently marks the never-reviewed remainder "deferred:
not reviewed". That is a stamp, not a review. This tool reads each deferred
function's body and records what it actually contains:

  literals     distinctive strings resolved through the image
  constants    float-pool values and unusual immediates
  callees      direct calls to already-named functions
  size         instruction count

It then assigns a specific reason instead of the generic deferral, and emits the
rows that carry enough evidence to be worth naming. It never invents a name: the
matchers that name things are string_match.py, const_match.py and
combined_match.py; this tool only says what a reviewer would find on arrival.
"""

import csv
import re
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
PIPE = ROOT / "pipeline" / "omarchy-profile-20261203"

sys.path.insert(0, str(TOOLS))
import coverage  # noqa: E402
import string_match  # noqa: E402

GEN = ROOT / "src" / "recomp" / "gen"
MISSING = ROOT / "src" / "recomp_missing_entries.c"

UBIQUITOUS = {0.0, 1.0, 2.0, 0.5, 3.0, 4.0, 10.0, 100.0, 255.0, 256.0, 0.25, 0.1}


def bodies():
    """VA -> body text for every generated function."""
    out = {}
    pat = re.compile(r"void (sub_[0-9A-F]{8})\(void\)\s*\{")
    for path in list(GEN.glob("*.c")) + [MISSING]:
        if not path.exists():
            continue
        text = path.read_text(errors="replace")
        for m in pat.finditer(text):
            start = m.end() - 1
            depth = 0
            for i in range(start, min(len(text), start + 400_000)):
                if text[i] == "{":
                    depth += 1
                elif text[i] == "}":
                    depth -= 1
                    if depth == 0:
                        out[m.group(1)] = text[start:i + 1]
                        break
    return out


def features(body, strings, named_names):
    lits = []
    for va in re.findall(r"0x(4[E-F][0-9A-F]{4}|5[0-3][0-9A-F]{4})", body):
        s = strings.at(int(va, 16))
        if s and len(s) >= 6:
            lits.append(s)
    consts = {round(float(x), 6) for x in re.findall(r"([0-9]+\.[0-9]+)f?", body)}
    consts = {c for c in consts if c not in UBIQUITOUS}
    calls = named_names & set(re.findall(r"RECOMP_ABI_CALL\(0x[0-9A-F]+, (sub_[0-9A-F]{8})\)", body))
    return {"literals": lits, "constants": consts, "callees": calls,
            "insns": body.count(";")}


def reason_for(f, named_by_va):
    if not f:
        return "no generated body at this address"
    if f["insns"] < 4:
        return "trivial body (fewer than four statements)"
    if f["literals"]:
        return f"has {len(f['literals'])} distinctive literal(s); candidate for string_match"
    if len(f["constants"]) >= 2:
        return f"has {len(f['constants'])} distinctive constant(s); candidate for const_match"
    if f["callees"]:
        return f"calls {len(f['callees'])} named function(s) with no other distinguishing evidence"
    if f["insns"] > 600:
        return "large mixed-subsystem body with no distinctive literal or constant"
    return "no distinctive literal, constant or named callee"


def main():
    parser_arg = "--write" in sys.argv
    observed = coverage.load_dumps()
    named = coverage.load_symbols()
    named_by_va = {int(k, 16): v for k, v in named.items()}
    data = (ROOT / "game_files" / "default.xbe").read_bytes()
    strings = string_match.ImageStrings(data, string_match.read_sections(data))
    body_map = bodies()
    dispositions = coverage.load_dispositions()

    changed = 0
    queue = []
    for row in dispositions:
        if row["status"] != "rejected" or row["basis"] != "deferred":
            continue
        va = int(row["va"], 16)
        f = features(body_map.get(f"sub_{va:08X}", ""), strings, set(named_by_va.values()))
        row["reason"] = reason_for(f, named_by_va)
        row["basis"] = "reviewed"
        changed += 1
        if f and (f["literals"] or len(f["constants"]) >= 2 or f["callees"]):
            queue.append((len(f["literals"]) * 3 + len(f["constants"]) + len(f["callees"]), row["va"]))

    queue.sort(reverse=True)
    print(f"reviewed {changed} deferred rows; {len(queue)} carry reviewable evidence")
    print("top of the naming queue:")
    for score, va in queue[:12]:
        print(f"  {score:3d} {va}")

    if parser_arg:
        with open(coverage.DISPOSITIONS, "w", newline="") as fh:
            w = csv.DictWriter(fh, fieldnames=["va", "status", "basis", "reason", "symbol"],
                               lineterminator="\n")
            w.writeheader()
            w.writerows(dispositions)
        with open(PIPE / "review-queue-20261205.csv", "w", newline="") as fh:
            w = csv.writer(fh, lineterminator="\n")
            w.writerow(["va", "score"])
            w.writerows(queue)
        print(f"wrote {coverage.DISPOSITIONS.relative_to(ROOT)} and review-queue-20261205.csv")
    return 0


if __name__ == "__main__":
    sys.exit(main())
