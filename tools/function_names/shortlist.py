#!/usr/bin/env python3
"""Rank the review rows of a name_from_profile.py diff so a reviewer reads the best first.

The profiler is a presence bitmap, so the dumps carry no counts. The only ranking
signal left is the generated body: how big it is, how many direct calls it makes
(and how many of those land on functions already named), how many virtual-slot
calls it makes, how many guest data addresses (string constants) it passes, and
whether it does real arithmetic. Every signal below is read from src/recomp/gen,
so a shortlist needs no new capture.

Writes nothing by default; --out refuses anything under pipeline/ so the dumps
and the committed symbols_diff files cannot be overwritten from here.
"""

import argparse
import json
import math
import re
import sys
from pathlib import Path

from name_from_profile import FUNC_RE, KNOWN, ORIG_RE, ROOT, load_known

# Guest image ranges for this XBE, read from its section table: .text starts at
# 0x00010000 and .rdata is 0x004EE980-0x00535AA0, .data 0x00536D00-0x00578000.
# Immediates that land here are pointers the guest passes around (mostly strings).
DATA_LO = 0x00400000
DATA_HI = 0x00600000

INSN_RE = re.compile(r"\((\d+) bytes, (\d+) insns\)")
CALL_RE = re.compile(r"RECOMP_ABI_CALL\(0x([0-9A-Fa-f]+)u")
ICALL_RE = re.compile(r"RECOMP_ICALL_SAFE_AT\(")
SLOT_RE = re.compile(r"_icall_target = MEM32\(\w+ \+ (0x[0-9A-Fa-f]+)\)")
DATA_RE = re.compile(r"\b(0x[0-9A-Fa-f]{6,8})(?:u)?\b")
FLOAT_RE = re.compile(r"xmm\d\.f\[0\]|fp_top\(\)|fp_push\(|RECOMP_FCMP")
BRANCH_RE = re.compile(r"^\s*if \(", re.M)

# Every signal is scored by weight*log2(1+value) so no single huge number wins.
# The data and slot weights are highest because those are the signals that
# justify a name; size alone mostly says "hard to read".
WEIGHTS = {
    "calls": 2.5,
    "known": 4.0,
    "icalls": 2.0,
    "slots": 2.0,
    "data": 3.0,
    "float_ops": 2.5,
    "branches": 1.5,
}
TRIVIAL_INSNS = 6
TRIVIAL_PENALTY = 12.0
MULTI_WINDOW_PENALTY = 3.0
# Size helps a name up to a point and hurts past it: a body over a few hundred
# instructions usually spans several subsystems, which is what pass 1 kept
# rejecting. Below the peak the body term grows like any other log signal.
BODY_PEAK = 250
BODY_WEIGHT = 2.0
LARGE_WEIGHT = 5.0


def load_bodies():
    """Map function start VA to its header and body text from the generated C."""
    bodies = {}
    for path in sorted((ROOT / "src" / "recomp" / "gen").glob("recomp_*.c")):
        text = path.read_text(errors="ignore")
        matches = list(FUNC_RE.finditer(text))
        for index, match in enumerate(matches):
            orig = ORIG_RE.search(match.group(1))
            if not orig:
                continue
            end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
            start = int(orig.group(1), 16)
            bodies[start] = {
                "header": match.group(1),
                "body": text[match.end():end],
                "file": str(path.relative_to(ROOT)),
                "line": text.count("\n", 0, match.start()) + 1,
            }
    return bodies


def signals(entry, known):
    header = entry["header"]
    body = entry["body"]
    insn = INSN_RE.search(header)
    insns = int(insn.group(2)) if insn else 0
    targets = {int(value, 16) for value in CALL_RE.findall(body)}
    calls = len(CALL_RE.findall(body))
    icalls = len(ICALL_RE.findall(body))
    slots = {match.group(1).lower() for match in SLOT_RE.finditer(body)}
    data = {
        int(match.group(1), 16)
        for match in DATA_RE.finditer(body)
        if DATA_LO <= int(match.group(1), 16) < DATA_HI
    }
    floats = len(FLOAT_RE.findall(body))
    branches = len(BRANCH_RE.findall(body))
    return {
        "insns": insns,
        "calls": calls,
        "known": len(targets & known),
        "icalls": icalls,
        "slots": len(slots),
        "data": len(data),
        "float_ops": floats,
        "branches": branches,
    }


def body_term(insns):
    if insns <= BODY_PEAK:
        return BODY_WEIGHT * math.log2(1 + insns)
    peak = BODY_WEIGHT * math.log2(1 + BODY_PEAK)
    return peak - LARGE_WEIGHT * math.log2(insns / BODY_PEAK)


def score(sig):
    total = body_term(sig["insns"]) + sum(
        weight * math.log2(1 + sig[key]) for key, weight in WEIGHTS.items()
    )
    if sig["insns"] <= TRIVIAL_INSNS and not sig["calls"] and not sig["data"]:
        total -= TRIVIAL_PENALTY
    return total


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--diff", type=Path, required=True,
                        help="JSON written by name_from_profile.py --json")
    parser.add_argument("--limit", type=int, default=60)
    parser.add_argument("--min-window", default=None,
                        help="only this action label (default: any)")
    parser.add_argument("--out", type=Path, default=None,
                        help="write the table here instead of stdout")
    args = parser.parse_args()

    if args.out is not None:
        target = args.out.resolve()
        if "pipeline" in target.parts:
            parser.error("refusing to write into pipeline/: dumps and diffs are read-only evidence")

    known = set(load_known(KNOWN))
    payload = json.loads(args.diff.read_text())
    bodies = load_bodies()
    windows = {}
    for row in payload["rows"]:
        windows.setdefault(row["function_va"], set()).add(row["action"])
    hits = {}
    for row in payload["rows"]:
        hits.setdefault(row["function_va"], row["hit_va"])

    ranked = []
    for row in payload["rows"]:
        if row["status"] != "review":
            continue
        if args.min_window and row["action"] != args.min_window:
            continue
        entry = bodies.get(int(row["function_va"], 16))
        if not entry:
            continue
        sig = signals(entry, known)
        rank = score(sig) - MULTI_WINDOW_PENALTY * (len(windows[row["function_va"]]) - 1)
        ranked.append((rank, row, sig, entry, len(windows[row["function_va"]])))

    # One row per function: keep its best-scoring appearance.
    seen = set()
    unique = []
    for item in sorted(ranked, key=lambda entry: (-entry[0], entry[1]["function_va"])):
        if item[1]["function_va"] in seen:
            continue
        seen.add(item[1]["function_va"])
        unique.append(item)

    lines = [
        f"{'rank':>4} {'score':>6} {'win':>3} {'insn':>4} {'call':>4} {'kn':>3} {'icall':>5} "
        f"{'slot':>4} {'data':>4} {'fp':>3} {'br':>3}  function_va  action   source",
    ]
    for number, (rank, row, sig, entry, wins) in enumerate(unique[: args.limit], 1):
        lines.append(
            f"{number:>4} {rank:>6.1f} {wins:>3} {sig['insns']:>4} {sig['calls']:>4} "
            f"{sig['known']:>3} {sig['icalls']:>5} {sig['slots']:>4} {sig['data']:>4} "
            f"{sig['float_ops']:>3} "
            f"{sig['branches']:>3}  {row['function_va']}  {row['action']:<8} "
            f"{entry['file']}:{entry['line']}"
        )
    text = "\n".join(lines) + "\n"
    if args.out:
        args.out.write_text(text)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    sys.exit(main())
