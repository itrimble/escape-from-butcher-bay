#!/usr/bin/env python3
"""Name observed functions from the numeric constants their reference bodies share.

``string_match.py`` names a shipped function from the string literals it shares with a
2006 reference body. Only 97 of the observed-but-unnamed bodies carry such a literal, so
this script does the same comparison over numbers: IEEE-754 values loaded from the
image's read-only pools, and distinctive integer immediates.

Method:

1. Read game_files/default.xbe through its section table. A ``MEMF``/``MEMD`` immediate
   is a VA; the value is read at ``raw + (va - section_va)``, and a VA in a section's
   zero-filled tail (a run-time global, not a constant) is skipped. The section table's
   own shifts for .rdata (0xF380) and .data (0xECC0) are checked at start-up, and the
   first 64 bytes of .data must hold pointers back into the image.
2. For every generated body, resolve its ``MEMF(0x...)`` / ``MEMD(0x...)`` loads to a
   float or double, rounded to six significant digits. Integer immediates are taken only
   where the whole right-hand side is the literal (register assignment, full memory
   store, push, compare operand), above 0x100 and outside the image's VA range, so stack
   and structure offsets and code/data addresses are not constants.
3. Index the reference tree the same way: for each function body, its floating literals
   (six significant digits, indexed at both the float and the double width when the
   literal has no suffix) and its integer literals.
4. Score a shipped body against a reference body by the shared constants that appear in
   the same relative order (longest increasing subsequence over reference positions),
   dropping any constant that appears in more than 300 reference bodies.

Confidence, precision first:

  high    three or more distinctive constants, or two when one of them is rare in the
          reference tree (``df`` at most 20, the band that holds 3.14159 and 0.017453),
          and one reference function is the unique best
  medium  two distinctive constants, unique best
  none    everything else, including every tie

Two gates then keep the queue honest, because a raw score alone rewards bodies that
touch a hub:

  coverage  the match must explain a fifth of the reference body's distinctive constants
            (``--min-coverage``). A message dispatcher shares a handful of the hundred
            ids in ``CWO_SimpleMessage::GetMessageDebugName``; a reimplementation of a
            body reproduces most of it.
  one claim each  a reference function names at most one shipped body
            (``--allow-duplicates`` turns this off). Where several bodies tie, only a
            body the string matcher already resolved with high confidence survives.

The float sign is kept, not folded: a source literal's sign is read from a unary minus
(``-1.0f``) rather than a subtraction, because the image holds the negated value for a
negative constant and the positive one for a subtraction.

Nothing is written to known_symbols.csv: the CSV is a review queue.
"""

import argparse
import bisect
import csv
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
XBE = ROOT / "game_files" / "default.xbe"
GEN = ROOT / "src" / "recomp" / "gen"
MISSING = ROOT / "src" / "recomp_missing_entries.c"
SOURCE = Path("/tmp/sbengine/Source")
OUT = TOOLS / "const_matches.csv"

sys.path.insert(0, str(TOOLS))
from name_from_profile import FUNC_RE, ORIG_RE  # noqa: E402  (repo helpers)
from string_match import (brace_pairs, definition, lis_length,  # noqa: E402
                          read_sections, read_source, strip_comments)

GEN_RE = re.compile(r"void sub_([0-9A-F]{8})\(void\)")
RDATA_SHIFT = 0xF380
DATA_SHIFT = 0xECC0
INT_FLOOR = 0x100      # smaller integers are counts, indices and flags, not evidence
DF_LIMIT = 300         # a constant in more reference bodies than this is generic
UNUSUAL_DF = 20        # rare enough to carry a two-constant match on its own
TOP_SCORED = 40        # candidates per body that get the order check
MIN_COVERAGE = 0.20    # a match must explain this share of the reference body's constants
STRING_MATCHES = TOOLS / "string_matches.csv"

MEM_RE = re.compile(r"\bMEM([FD])\(0x([0-9A-Fa-f]+)\)")
GPR_STORE_RE = re.compile(
    r"\b(?:eax|ebx|ecx|edx|esi|edi)\s*=\s*(0x[0-9A-Fa-f]+|\d+)[uU]?\s*;")
MEM_STORE_RE = re.compile(
    r"\bMEM(?:8|16|32)\([^();]*\)\s*=\s*(0x[0-9A-Fa-f]+|\d+)[uU]?\s*;")
PUSH_RE = re.compile(r"\bPUSH32\(esp,\s*(0x[0-9A-Fa-f]+|\d+)[uU]?\s*\)")
CAST_RE = re.compile(r"\(uint32_t\)\((0x[0-9A-Fa-f]+|\d+)[uU]?\)")
COMPARE_RE = re.compile(r"[=!<>]=?\s*(0x[0-9A-Fa-f]+|\d+)[uU]?\b")
INT_CONTEXTS = (GPR_STORE_RE, MEM_STORE_RE, PUSH_RE, CAST_RE, COMPARE_RE)

STRING_OR_CHAR_RE = re.compile(r"\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'")
# The recompiler's own inc/dec overflow test emits a constant the source never wrote.
EMULATOR_IDIOM_RE = re.compile(r"_fb = \(_fa [!=]= (?:0x[0-9A-Fa-f]+|\d+)[uU]?\)")
NUMBER_RE = re.compile(r"""
    (?<![\w.])
    (?:
        (?P<hex>0[xX][0-9A-Fa-f]+)[uUlL]{0,3}
      | (?P<float>(?:\d+\.\d*|\.\d+)(?:[eE][+-]?\d+)?|\d+[eE][+-]?\d+)[fFlL]?
      | (?P<int>\d+)[uUlL]{0,3}
    )
""", re.X)


class Image:
    """VA -> bytes through the XBE section table, honouring each section's raw size."""

    def __init__(self, data, sections):
        self.data = data
        self.spans = sorted((va, va + vsize, raw, rawsize, name)
                            for name, va, vsize, raw, rawsize in sections)
        self.lo = self.spans[0][0]
        self.hi = max(end for _start, end, _raw, _rawsize, _name in self.spans)

    def read(self, va, size):
        for start, end, raw, rawsize, _name in self.spans:
            if start <= va < end:
                if va + size - start > rawsize:
                    return None
                offset = raw + va - start
                return self.data[offset:offset + size] if offset + size <= len(self.data) else None
        return None

    def float32(self, va):
        block = self.read(va, 4)
        return struct.unpack("<f", block)[0] if block else None

    def float64(self, va):
        block = self.read(va, 8)
        return struct.unpack("<d", block)[0] if block else None

    def in_image(self, value):
        return self.lo <= value <= self.hi


def check_shifts(sections, image):
    """Both pool shifts must be the section table's own, and .data must point into the file."""
    shifts = {name: va - raw for name, va, _vsize, raw, _rawsize in sections}
    if shifts.get(".rdata") != RDATA_SHIFT:
        raise SystemExit(".rdata file shift is not 0xF380; constants would be read wrong")
    if shifts.get(".data") != DATA_SHIFT:
        raise SystemExit(".data file shift is not 0xECC0; constants would be read wrong")
    data_va = next(va for name, va, _vsize, _raw, _rawsize in sections if name == ".data")
    head = image.read(data_va, 64)
    if head is None:
        raise SystemExit(".data is unreadable with the 0xECC0 shift")
    pointers = sum(1 for value in struct.unpack("<16I", head) if image.in_image(value))
    if pointers < 4:
        raise SystemExit(".data does not open with pointers into the image; shift is suspect")


def parse_int(text):
    """C integer literal, with the octal rule for a leading zero."""
    if text[:2].lower() == "0x":
        return int(text, 16)
    if len(text) > 1 and text[0] == "0" and set(text) <= set("01234567"):
        return int(text, 8)
    return int(text, 10)


def sig6(value):
    """Six significant digits, the width at which a float literal and its load agree."""
    return "%.6g" % (value if value else 0.0)


def unary_minus(text, start):
    """True when the literal at start is negated, rather than the right of a subtraction."""
    position = start - 1
    while position >= 0 and text[position] in " \t":
        position -= 1
    if position < 0 or text[position] != "-":
        return False
    if position + 1 < len(text) and text[position + 1] in "=->":
        return False
    before = text[:position].rstrip()
    if not before:
        return True
    if before[-1] in "([{,;:?=+-*/%&|^!<>~":
        return True
    return bool(re.search(r"\b(?:return|case|else|do|sizeof)$", before))


def float_key(value):
    return "f:" + sig6(value)


def double_key(value):
    return "d:" + sig6(value)


def blank_strings(text):
    """Replace quoted literals with spaces, keeping offsets and newlines."""
    return STRING_OR_CHAR_RE.sub(
        lambda match: "".join("\n" if ch == "\n" else " " for ch in match.group()), text)


def body_numbers(text):
    """Ordered distinct constant keys in a C++ body, strings and comments already blanked."""
    keys = []
    for match in NUMBER_RE.finditer(text):
        if match.group("hex"):
            keys.append("i:%d" % int(match.group("hex"), 16))
        elif match.group("float"):
            token = match.group()
            suffix = token[-1]
            try:
                value = float(token.rstrip("fFlL"))
            except ValueError:
                continue
            if unary_minus(text, match.start()):
                value = -value
            if suffix in "fF":
                keys.append(float_key(value))
            elif suffix in "lL":
                keys.append(double_key(value))
            else:
                keys.append(float_key(value))
                keys.append(double_key(value))
        else:
            keys.append("i:%d" % parse_int(match.group("int")))
    return list(dict.fromkeys(keys))


def body_constants(body, image):
    """Distinct constant keys in a generated body, in order of first appearance."""
    body = EMULATOR_IDIOM_RE.sub(lambda match: " " * len(match.group()), body)
    found = []
    for match in MEM_RE.finditer(body):
        address = int(match.group(2), 16)
        value = image.float32(address) if match.group(1) == "F" else image.float64(address)
        if value is None or value != value or abs(value) == float("inf"):
            continue
        found.append((match.start(), float_key(value) if match.group(1) == "F"
                      else double_key(value)))
    for pattern in INT_CONTEXTS:
        for match in pattern.finditer(body):
            value = parse_int(match.group(1))
            if value <= INT_FLOOR or image.in_image(value):
                continue
            found.append((match.start(), "i:%d" % value))
    found.sort()
    ordered = []
    seen = set()
    for _position, key in found:
        if key not in seen:
            seen.add(key)
            ordered.append(key)
    return ordered


def parse_reference(source_root):
    """Reference functions with their distinct body constants."""
    functions = []
    for path in sorted(source_root.rglob("*")):
        if path.suffix.lower() not in (".cpp", ".h", ".hpp", ".inl", ".c"):
            continue
        try:
            text = read_source(path)
        except OSError:
            continue
        stripped = blank_strings(strip_comments(text))
        if "{" not in stripped:
            continue
        newlines = [match.start() for match in re.finditer("\n", stripped)]
        relative = str(path.relative_to(source_root))
        for open_pos, close_pos in brace_pairs(stripped):
            head = definition(stripped, open_pos)
            if head is None:
                continue
            name, name_pos = head
            constants = body_numbers(stripped[open_pos + 1:close_pos])
            if not constants:
                continue
            functions.append({
                "name": name,
                "file": relative,
                "line": bisect.bisect_right(newlines, name_pos) + 1,
                "constants": constants,
            })
    return functions


def load_generated(image):
    """Generated function bodies by start VA, with their constant keys."""
    bodies = {}
    for path in sorted(GEN.glob("*.c")) + [MISSING]:
        if not path.exists():
            continue
        text = path.read_text(errors="ignore")
        for match in FUNC_RE.finditer(text):
            orig = ORIG_RE.search(match.group(1))
            if not orig:
                continue
            start = int(orig.group(1), 16)
            if start in bodies:
                continue
            end = text.find("/**", match.end())
            body = strip_comments(text[match.end():end if end >= 0 else len(text)])
            bodies[start] = {
                "name": match.group(2),
                "start": start,
                "finish": int(orig.group(2), 16),
                "constants": body_constants(body, image),
                "file": str(path.relative_to(ROOT)),
                "line": text.count("\n", 0, match.start()) + 1,
            }
    return bodies


def containing(bodies, starts, va):
    """The generated body whose Original: range holds va, if any."""
    index = bisect.bisect_right(starts, va) - 1
    if index < 0:
        return None
    body = bodies[starts[index]]
    return body if va < body["finish"] else None


def match(shipped, index, functions, df):
    """Best reference candidate for one shipped constant list, with confidence."""
    hits = Counter()
    for key in shipped:
        for ref_id in index.get(key, ()):
            hits[ref_id] += 1
    if not hits:
        return None
    ranked = sorted(hits.items(),
                    key=lambda item: (-item[1], functions[item[0]]["name"]))[:TOP_SCORED]
    scored = []
    for ref_id, shared in ranked:
        occurrences = functions[ref_id]["occurrences"]
        in_order = [occurrences[key] for key in shipped if key in occurrences]
        scored.append((lis_length(sorted(in_order)), shared, ref_id))
    scored.sort(key=lambda item: (-item[0], -item[1],
                                  functions[item[2]]["name"], functions[item[2]]["file"]))
    best_order, best_shared, best_id = scored[0]
    if not best_order:
        return None
    tied = [item for item in scored if item[:2] == (best_order, best_shared)]
    best = functions[best_id]
    shared_keys = [key for key in shipped if key in best["occurrences"]]
    unusual = any(df[key] <= UNUSUAL_DF for key in shared_keys)
    # Margin: a decisive match must beat the runner-up by two to one, or the
    # runner-up must share nothing in order. This is the automated form of the
    # judgement a reader makes between "fits" and "also fits".
    runner = next((item for item in scored[1:] if item[2] != best_id), None)
    runner_order = runner[0] if runner else 0
    margin_ok = runner_order == 0 or best_order >= 2 * runner_order
    confidence = "none"
    if len(tied) == 1 and margin_ok:
        if best_order >= 3 or (best_order == 2 and unusual):
            confidence = "high"
        elif best_order == 2:
            confidence = "medium"
    return {
        "reference_function": best["name"],
        "reference_file": best["file"],
        "reference_line": best["line"],
        "ref_id": best_id,
        "shared_constants": shared_keys,
        "shared": best_shared,
        "score": best_order,
        "confidence": confidence,
    }


def string_supported():
    """VAs the string matcher already resolved with high confidence, for a tie-break."""
    if not STRING_MATCHES.exists():
        return set()
    with STRING_MATCHES.open(newline="") as handle:
        return {row["va"] for row in csv.DictReader(handle) if row["confidence"] == "high"}


def unique_claims(rows):
    """One reference function names at most one body; a tie with no other evidence drops."""
    groups = defaultdict(list)
    for row in rows:
        groups[(row["reference_function"], row["reference_file"],
                row["reference_line"])].append(row)
    supported = string_supported()
    kept = []
    for group in groups.values():
        group.sort(key=lambda row: (-row["score"], -row["_shared"], row["va"]))
        best = group[0]
        rivals = [row for row in group if row["score"] == best["score"]]
        if len(rivals) > 1:
            corroborated = [row for row in rivals if row["va"] in supported]
            if len(corroborated) != 1:
                continue
            best = corroborated[0]
        kept.append(best)
    return kept


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--out", type=Path, default=OUT)
    parser.add_argument("--show", type=int, default=10, help="strongest candidates to print")
    parser.add_argument("--min-coverage", type=float, default=MIN_COVERAGE,
                        help="share of the reference body's constants a match must explain")
    parser.add_argument("--max-df", type=int, default=DF_LIMIT,
                        help="drop constants that appear in more reference bodies than this")
    parser.add_argument("--allow-duplicates", action="store_true",
                        help="keep every claimant instead of one body per reference function")
    parser.add_argument("--all", action="store_true",
                        help="target every generated body, not just the observed set")
    args = parser.parse_args()

    if not args.source.is_dir():
        parser.error(f"reference source tree not found at {args.source}")

    data = XBE.read_bytes()
    sections = read_sections(data)
    image = Image(data, sections)
    check_shifts(sections, image)

    # The naming tables are only present in a checkout with the dumps, so import lazily.
    import coverage
    observed = {int(va, 16) for va in coverage.load_dumps()}
    if args.all:
        observed = {int(m.group(1), 16) for m in GEN_RE.finditer(''.join(
            p.read_text(errors='replace') for p in list(GEN.glob('*.c')) + [MISSING] if p.exists()))}
    named = {int(va, 16) for va in coverage.load_symbols()}
    excluded = set()
    ex_path = TOOLS / "match_exclusions.csv"
    if ex_path.exists():
        with ex_path.open() as ex:
            excluded = {int(r["va"], 16) for r in csv.DictReader(ex)}
    unnamed = sorted(observed - named - excluded)

    bodies = load_generated(image)
    starts = sorted(bodies)

    reference = parse_reference(args.source)
    index = defaultdict(set)
    ref_df = Counter()
    for ref_id, function in enumerate(reference):
        occurrences = {}
        for position, key in enumerate(function["constants"]):
            occurrences.setdefault(key, position)
            index[key].add(ref_id)
            ref_df[key] += 1
        function["occurrences"] = occurrences
    generic = {key for key, count in ref_df.items() if count > args.max_df}

    targets = []
    unresolved = 0
    seen_containers = set()
    for va in unnamed:
        body = bodies.get(va) or containing(bodies, starts, va)
        if body is None:
            unresolved += 1
            continue
        if body["start"] in seen_containers:
            continue
        seen_containers.add(body["start"])
        targets.append((va, body,
                        [key for key in body["constants"] if key not in generic]))

    rows = []
    for va, _body, distinctive in targets:
        if not distinctive:
            continue
        best = match(distinctive, index, reference, ref_df)
        if best is None or best["confidence"] == "none":
            continue
        rows.append({
            "va": f"0x{va:08X}",
            "reference_function": best["reference_function"],
            "reference_file": best["reference_file"],
            "reference_line": best["reference_line"],
            "shared_constants": ";".join(best["shared_constants"]),
            "score": best["score"],
            "confidence": best["confidence"],
            "_shared": best["shared"],
            "_capturable": [key for key in reference[best["ref_id"]]["constants"]
                            if key not in generic
                            and not (key.startswith("i:") and int(key[2:]) <= INT_FLOOR)],
        })
    raw = len(rows)

    # A dispatcher that switches on a handful of a hub function's many constants reproduces
    # only a sliver of it. Require the match to explain a fifth of the reference body.
    rows = [row for row in rows
            if len(row["shared_constants"].split(";")) / max(1, len(row["_capturable"]))
            >= args.min_coverage]
    covered = len(rows)

    if not args.allow_duplicates:
        rows = unique_claims(rows)

    rows.sort(key=lambda row: row["va"])

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=["va", "reference_function",
                                                    "reference_file", "reference_line",
                                                    "shared_constants", "score", "confidence"],
                                lineterminator="\n")
        writer.writeheader()
        for row in rows:
            writer.writerow({key: row[key] for key in writer.fieldnames})

    high = sum(1 for row in rows if row["confidence"] == "high")
    medium = sum(1 for row in rows if row["confidence"] == "medium")
    with_constants = sum(1 for _va, _body, distinctive in targets if distinctive)
    print(f"image pools: .rdata shift 0x{RDATA_SHIFT:X}, .data shift 0x{DATA_SHIFT:X} verified")
    print(f"generated bodies: {len(bodies)}; generic constants dropped (df > {DF_LIMIT}): "
          f"{len(generic)} of {len(ref_df)}")
    print(f"unnamed observed functions searched: {len(targets)} of {len(unnamed)} "
          f"({unresolved} without a generated body)")
    print(f"  with at least one distinctive constant: {with_constants}")
    print(f"reference functions with constants: {len(reference)}; "
          f"distinct constants: {len(index)}")
    print(f"candidates before the precision gates: {raw}")
    print(f"  explaining at least {args.min_coverage:.0%} of the reference body: {covered}")
    print(f"  one body per reference function: {len(rows)}")
    print(f"high confidence: {high}  medium: {medium}")
    print(f"wrote {args.out}")

    strongest = sorted(rows, key=lambda row: (-row["score"], -row["_shared"], row["va"]))
    print(f"\nStrongest {min(args.show, len(strongest))}:")
    for row in strongest[:args.show]:
        print(f"  {row['va']}  score {row['score']}  {row['confidence']:6s}  "
              f"{row['reference_function']}  ({row['reference_file']}:{row['reference_line']})")
        for constant in row["shared_constants"].split(";"):
            print(f"      {constant}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
