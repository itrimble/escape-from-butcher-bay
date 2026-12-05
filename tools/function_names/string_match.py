#!/usr/bin/env python3
"""Name observed functions from the string literals their reference bodies share.

The two manual passes in pipeline/omarchy-profile-20261203 (pass 2 and pass 3) named a
shipped function by finding the one 2006 reference function whose guards, constants and
*strings* the shipped body reproduces. This script automates the string half of that
comparison over every unnamed observed function.

Method:

1. Read game_files/default.xbe. .rdata maps to file offset ``va - 0xF380`` (the section
   table's own shift; checked at start-up). Every NUL-terminated chunk of printable text
   of at least six characters becomes an entry, so a body's data-address immediates can be
   read back as C strings.
2. For every ``void sub_XXXXXXXX(void)`` body in src/recomp/gen/*.c and
   src/recomp_missing_entries.c, resolve the .rdata immediates in source order to that
   string table. A string that appears in more than ``GENERIC_DF`` generated functions is a
   generic message and is dropped; what remains is the function's distinctive literal list.
3. Index the reference tree: for every function definition in .cpp/.h, the string literals
   inside its body, with the definition's file and line.
4. Score each reference function by how many of a shipped function's distinctive literals
   it contains, counting only the ones that appear in the same relative order (longest
   increasing subsequence over the reference positions).

Confidence, precision first:

  high    two or more distinctive literals match, or one of them is at least twenty
          characters, and one reference function is the unique best
  medium  exactly one literal matches and that function name is defined once in the tree
  none    everything else, including every tie

Nothing is written to known_symbols.csv: the CSV is a review queue.

Known limits: a definition whose signature spans a macro, a body brace inside an unbalanced
``#if``, and a literal built by stringising a macro argument are missed or mis-bounded;
comments are stripped but preprocessor branches are not evaluated; a ``L"..."`` wide
literal is compared without its prefix. .rdata spans 0x4EE380-0x536CC0, so the string
addresses a body pushes reach into 0x53xxxxxx as well as 0x4Exxxxxx; a ``0x5xxxxx``
immediate above .rdata is a .data slot, and following such a slot one level to the string
it may point at was tried and rejected (it produced shared-registry false positives such as
four different functions matching ``CSystemCore::CreateTextureContext``).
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
OUT = TOOLS / "string_matches.csv"

sys.path.insert(0, str(TOOLS))
from name_from_profile import FUNC_RE, ORIG_RE  # noqa: E402  (repo helper)

# .rdata is 0x4EE380-0x536CC0 and its file shift is 0xF380, which -- the section table
# agrees -- is where the recompiled code's data addresses resolve.
GEN_RE = re.compile(r"void sub_([0-9A-F]{8})\(void\)")
RDATA_SHIFT = 0xF380
MIN_LEN = 6
GENERIC_DF = 200
LONG_LITERAL = 20
TOP_SCORED = 40  # candidates per function that get the order check

DATA_RE = re.compile(r"\b0x([0-9A-Fa-f]{5,8})(?:u|U)?\b")
COMMENT_OR_STRING_RE = re.compile(
    r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S
)
LITERAL_RE = re.compile(r"\"((?:\\.|[^\"\\\n])*)\"")
FUNC_DEF_RE = re.compile(
    r"(?:template\s*<[^{};]*>\s*)?"
    r"(?P<name>[A-Za-z_~]\w*(?:::[A-Za-z_~]\w*)*)\s*"
    r"\((?:[^;{}()]|\([^()]*\))*\)\s*"
    r"(?:const\s*)?(?:noexcept\s*)?(?:override\s*)?(?:final\s*)?"
    r"(?::[^{};]*)?$",
    re.S,
)
BRACE_RE = re.compile(r"[{}]")
NEWLINE_RE = re.compile(r"\n")
KEYWORDS = {
    "if", "for", "while", "switch", "catch", "return", "do", "else", "sizeof",
    "namespace", "class", "struct", "union", "enum", "STDMETHOD", "operator",
}
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", "a": "\a", "b": "\b",
           "f": "\f", "v": "\v", "\\": "\\", "\"": "\"", "'": "'", "?": "?"}


def read_sections(data):
    """(name, va, vsize, raw, rawsize) from the XBE section table."""
    base = struct.unpack_from("<I", data, 0x104)[0]
    count = struct.unpack_from("<I", data, 0x11C)[0]
    table = struct.unpack_from("<I", data, 0x120)[0]
    sections = []
    for index in range(count):
        offset = table - base + index * 0x38
        _flags, va, vsize, raw, rawsize, nameva = struct.unpack_from("<IIIIII", data, offset)
        end = data.find(b"\0", nameva - base, nameva - base + 32)
        name = data[nameva - base:end].decode("latin1")
        sections.append((name, va, vsize, raw, rawsize))
    return sections


class ImageStrings:
    """VA -> C string for the printable, NUL-terminated chunks of .rdata."""

    def __init__(self, data, sections, min_len=MIN_LEN):
        self.min_len = min_len
        self.starts = []
        self.ends = []
        self.texts = []
        rdata = next(s for s in sections if s[0] == ".rdata")
        if rdata[1] - rdata[3] != RDATA_SHIFT:
            raise SystemExit(".rdata file shift is not 0xF380; the string table would be wrong")
        lo, raw = rdata[1], rdata[3]
        region = data[raw:raw + rdata[4]]
        cursor = 0
        while cursor < len(region):
            stop = region.find(b"\0", cursor)
            if stop < 0:
                break
            run = region[cursor:stop]
            if len(run) >= min_len:
                text = run.decode("latin1")
                if all(0x20 <= ord(ch) < 0x7F or ch in "\t\n\r" for ch in text):
                    self.starts.append(lo + cursor)
                    self.ends.append(lo + stop)
                    self.texts.append(text)
            cursor = stop + 1

    def at(self, va):
        """The C string at va, or the tail of the chunk when va points inside one."""
        index = bisect.bisect_right(self.starts, va) - 1
        if index < 0 or va > self.ends[index]:
            return None
        text = self.texts[index][va - self.starts[index]:]
        return text if len(text) >= self.min_len else None


def decode_literal(raw):
    """C escape decoding for a source literal; unknown escapes keep the character."""
    out = []
    index = 0
    while index < len(raw):
        ch = raw[index]
        if ch != "\\" or index + 1 >= len(raw):
            out.append(ch)
            index += 1
            continue
        nxt = raw[index + 1]
        if nxt == "x":
            index += 2
            digits = ""
            while index < len(raw) and raw[index] in "0123456789abcdefABCDEF" and len(digits) < 2:
                digits += raw[index]
                index += 1
            out.append(chr(int(digits, 16)) if digits else "x")
            continue
        if nxt in "01234567":
            index += 1
            digits = ""
            while index < len(raw) and raw[index] in "01234567" and len(digits) < 3:
                digits += raw[index]
                index += 1
            out.append(chr(int(digits, 8)))
            continue
        out.append(ESCAPES.get(nxt, nxt))
        index += 2
    return "".join(out)


def strip_comments(text):
    """Blank C comments, keeping every other byte and every newline in place."""
    out = []
    last = 0
    for match in COMMENT_OR_STRING_RE.finditer(text):
        token = match.group()
        out.append(text[last:match.start()])
        if token.startswith("/"):
            out.append("".join("\n" if ch == "\n" else " " for ch in token))
        else:
            out.append(token)
        last = match.end()
    out.append(text[last:])
    return "".join(out)


def read_source(path):
    """File text with the byte values as stored: UTF-8 when valid, else latin-1.

    The image's strings decode as latin-1, so a latin-1 fallback keeps a 0x92 quote
    the same character on both sides instead of a replacement symbol.
    """
    raw = path.read_bytes()
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw.decode("latin1")


def literals_in(text):
    """Merged string literals in a body, in source order."""
    found = []
    previous_end = None
    for match in LITERAL_RE.finditer(text):
        decoded = decode_literal(match.group(1))
        if previous_end is not None and not text[previous_end:match.start()].strip():
            found[-1] += decoded
        else:
            found.append(decoded)
        previous_end = match.end()
    return found


def brace_pairs(text):
    """(open, close) offsets for every balanced brace pair."""
    stack = []
    pairs = []
    for match in BRACE_RE.finditer(text):
        if match.group() == "{":
            stack.append(match.start())
        elif stack:
            pairs.append((stack.pop(), match.start()))
    pairs.sort()
    return pairs


def definition(text, open_pos):
    """(qualified name, offset of the name) for the body brace at open_pos, or None."""
    window = text[max(0, open_pos - 400):open_pos].rstrip()
    if window.splitlines() and window.splitlines()[-1].rstrip().endswith("\\"):
        return None
    if any(line.lstrip().startswith("#define") for line in window.splitlines()[-2:]):
        return None
    match = FUNC_DEF_RE.search(window)
    if not match:
        return None
    name = match.group("name")
    if name.split("::")[-1] in KEYWORDS:
        return None
    before = window[:match.start("name")].rstrip()
    if before.endswith(("=", ".", "->", "return", ",")):
        return None
    return name, open_pos - len(window) + match.start("name")


def parse_source(source_root):
    """Functions defined in the reference tree, with their distinct body literals."""
    functions = []
    name_counts = Counter()
    for path in sorted(source_root.rglob("*")):
        if path.suffix.lower() not in (".cpp", ".h", ".hpp", ".inl", ".c"):
            continue
        try:
            text = read_source(path)
        except OSError:
            continue
        stripped = strip_comments(text)
        if "{" not in stripped:
            continue
        newlines = [match.start() for match in NEWLINE_RE.finditer(stripped)]
        relative = str(path.relative_to(source_root))
        for open_pos, close_pos in brace_pairs(stripped):
            head = definition(stripped, open_pos)
            if head is None:
                continue
            name, name_pos = head
            name_counts[name.split("::")[-1]] += 1
            literals = literals_in(stripped[open_pos + 1:close_pos])
            if not literals:
                continue
            functions.append({
                "name": name,
                "file": relative,
                "line": bisect.bisect_right(newlines, name_pos) + 1,
                "literals": literals,
            })
    return functions, name_counts


def lis_length(values):
    """Longest strictly increasing subsequence length, O(n log n)."""
    tails = []
    for value in values:
        slot = bisect.bisect_left(tails, value)
        if slot == len(tails):
            tails.append(value)
        else:
            tails[slot] = value
    return len(tails)


def match(shipped, index, functions, name_counts):
    """Best reference candidate for one shipped literal list, with confidence."""
    hits = Counter()
    for literal in shipped:
        for ref_id in index.get(literal, ()):
            hits[ref_id] += 1
    if not hits:
        return None
    ranked = sorted(hits.items(),
                    key=lambda item: (-item[1], functions[item[0]]["name"]))[:TOP_SCORED]
    scored = []
    for ref_id, shared in ranked:
        occurrences = functions[ref_id]["occurrences"]
        in_order = [occurrences[literal] for literal in shipped if literal in occurrences]
        scored.append((lis_length(sorted(in_order)), shared, ref_id))
    scored.sort(key=lambda item: (-item[0], -item[1],
                                  functions[item[2]]["name"], functions[item[2]]["file"]))
    best_order, best_shared, best_id = scored[0]
    if not best_order:
        return None
    tied = [item for item in scored if item[:2] == (best_order, best_shared)]
    best = functions[best_id]
    shared_literals = [literal for literal in shipped if literal in best["occurrences"]]
    # Margin: a decisive match must beat the runner-up by two to one, or the
    # runner-up must share nothing in order. This automates the judgement a
    # reader makes between "fits" and "also fits".
    runner = next((item for item in scored[1:] if item[2] != best_id), None)
    runner_order = runner[0] if runner else 0
    runner_shared = runner[1] if runner else 0
    margin_ok = (runner_order < best_order) or (runner_shared < best_shared) or runner is None
    confidence = "none"
    if len(tied) == 1 and margin_ok and (best_order >= 2 or
                           (best_order == 1 and
                            any(len(literal) >= LONG_LITERAL for literal in shared_literals))):
        confidence = "high"
    elif len(tied) == 1 and margin_ok and best_order == 1 and \
            name_counts[best["name"].split("::")[-1]] == 1:
        confidence = "medium"
    return {
        "reference_function": best["name"],
        "reference_file": best["file"],
        "reference_line": best["line"],
        "shared_literals": shared_literals,
        "shared": best_shared,
        "score": best_order,
        "confidence": confidence,
    }


def check_shift(sections):
    """The .rdata shift the string table assumes must be the section table's own."""
    for name, va, _vsize, raw, _rawsize in sections:
        if name == ".rdata":
            return va - raw == RDATA_SHIFT
    return False


def load_generated(strings):
    """Generated function bodies by start VA, with their distinctive literal lists."""
    bodies = {}
    for path in sorted(GEN.glob("*.c")) + [MISSING]:
        if not path.exists():
            continue
        text = path.read_text(errors="ignore")
        for match_iter in FUNC_RE.finditer(text):
            orig = ORIG_RE.search(match_iter.group(1))
            if not orig:
                continue
            start = int(orig.group(1), 16)
            if start in bodies:
                continue
            end = text.find("/**", match_iter.end())
            body = text[match_iter.end():end if end >= 0 else len(text)]
            literals = []
            seen = set()
            for value in DATA_RE.findall(body):
                resolved = strings.at(int(value, 16))
                if resolved is None or resolved in seen:
                    continue
                seen.add(resolved)
                literals.append(resolved)
            bodies[start] = {
                "name": match_iter.group(2),
                "start": start,
                "finish": int(orig.group(2), 16),
                "literals": literals,
                "file": str(path.relative_to(ROOT)),
                "line": text.count("\n", 0, match_iter.start()) + 1,
            }
    return bodies


def containing(bodies, starts, va):
    """The generated body whose Original: range holds va, if any."""
    index = bisect.bisect_right(starts, va) - 1
    if index < 0:
        return None
    body = bodies[starts[index]]
    return body if va < body["finish"] else None


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--out", type=Path, default=OUT)
    parser.add_argument("--show", type=int, default=10, help="strongest candidates to print")
    parser.add_argument("--include-named", action="store_true",
                        help="audit mode: rescore functions that already carry a name")
    parser.add_argument("--all", action="store_true",
                        help="target every generated body, not just the observed set")
    args = parser.parse_args()

    if not args.source.is_dir():
        parser.error(f"reference source tree not found at {args.source}")

    data = XBE.read_bytes()
    sections = read_sections(data)
    if not check_shift(sections):
        parser.error(".rdata file shift is not 0xF380; the string table would be wrong")
    strings = ImageStrings(data, sections)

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
    unnamed = sorted(observed - (set() if getattr(args, "include_named", False) else named) - excluded)

    bodies = load_generated(strings)
    starts = sorted(bodies)
    df = Counter()
    for body in bodies.values():
        for literal in body["literals"]:
            df[literal] += 1
    generic = {literal for literal, count in df.items() if count > GENERIC_DF}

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
                        [literal for literal in body["literals"] if literal not in generic]))

    reference, name_counts = parse_source(args.source)
    index = defaultdict(set)
    for ref_id, function in enumerate(reference):
        occurrences = {}
        for position, literal in enumerate(function["literals"]):
            occurrences.setdefault(literal, position)
            index[literal].add(ref_id)
        function["occurrences"] = occurrences

    rows = []
    for va, body, distinctive in targets:
        if not distinctive:
            continue
        best = match(distinctive, index, reference, name_counts)
        if best is None or best["confidence"] == "none":
            continue
        rows.append({
            "va": f"0x{va:08X}",
            "reference_function": best["reference_function"],
            "reference_file": best["reference_file"],
            "reference_line": best["reference_line"],
            "shared_literals": ";".join(best["shared_literals"]),
            "score": best["score"],
            "confidence": best["confidence"],
            "_shared": best["shared"],
        })
    rows.sort(key=lambda row: row["va"])

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=["va", "reference_function",
                                                    "reference_file", "reference_line",
                                                    "shared_literals", "score", "confidence"],
                                lineterminator="\n")
        writer.writeheader()
        for row in rows:
            writer.writerow({key: row[key] for key in writer.fieldnames})

    high = sum(1 for row in rows if row["confidence"] == "high")
    medium = sum(1 for row in rows if row["confidence"] == "medium")
    with_strings = sum(1 for _va, _body, distinctive in targets if distinctive)
    print(f"image strings: {len(strings.texts)} printable chunks in .rdata")
    print(f"generated bodies: {len(bodies)}; generic literals dropped (df > {GENERIC_DF}): "
          f"{len(generic)} of {len(df)}")
    print(f"unnamed observed functions searched: {len(targets)} of {len(unnamed)} "
          f"({unresolved} without a generated body)")
    print(f"  with at least one distinctive literal: {with_strings}")
    print(f"reference functions with literals: {len(reference)}")
    print(f"high confidence: {high}  medium: {medium}")
    print(f"wrote {args.out}")

    strongest = sorted(rows, key=lambda row: (-row["score"], -row["_shared"], row["va"]))
    print(f"\nStrongest {min(args.show, len(strongest))}:")
    for row in strongest[:args.show]:
        print(f"  {row['va']}  score {row['score']}  {row['confidence']:6s}  "
              f"{row['reference_function']}  ({row['reference_file']}:{row['reference_line']})")
        for literal in row["shared_literals"].split(";"):
            print(f"      {literal!r}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
