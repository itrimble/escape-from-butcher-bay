#!/usr/bin/env python3
"""Name observed functions where a numeric-constant match and the call graph agree.

``const_match.py`` proposes a 2006 reference function from the constants a shipped body
shares with it and drops every tie. Many bodies tie, or match a reference body whose
constants are a hub, and stay unnamed. This pass breaks those ties with the call graph:
the reference body must also call a function whose shipped name is one of the shipped
body's direct callees. The two kinds of evidence are independent, so a match is kept
only when both agree and no other reference function fits both.

Method:

1. Queue: every observed-but-unnamed generated body that shares at least two
   distinctive constants with some reference body (the raw queue in
   ``const_match.py`` is the subset that already has a confident best match; this
   script starts from the full candidate set and subtracts the VAs
   ``const_matches.csv`` already claims).
2. Direct callees of the shipped body come from two committed sources: the
   ``RECOMP_ABI_CALL(0x...)`` sites in its generated C, and the profile pair files
   (``pipeline/omarchy-profile-20261203/callpairs-*.txt``), whose first column is the
   return address. The generated ``Original:`` range maps that address to the caller.
   A callee is usable as evidence only when it has a row in ``known_symbols.csv``.
3. For every reference candidate the script collects the functions its body calls.
   A qualified call (``Class::Method(...)``) names itself; an unqualified call
   resolves to every qualified definition of that method in the reference tree. The shipped
   callee name must carry the same class (a leading ``C`` and a derived-class suffix
   are allowed) and the same method. Where a known symbol's rationale names the
   reference identity (``CWorld_ClientCore::GetGameTick``), that identity is used too,
   because several shipped names abbreviate the class.
4. A body is accepted only when exactly one reference function has both a constant
   match and at least one agreeing callee. The candidate must also explain 20% of the
   reference body's distinctive constants (the same gate as ``const_match.py``), so a
   message dispatcher sharing a case's constants does not qualify, and it may not
   score more than one shared constant below the best constant candidate for the
   body. One reference function names
   at most one shipped body, as in ``const_match.py``: when several bodies tie, all
   are dropped.
5. Accepted rows are appended to ``known_symbols.csv`` with ``--write-symbols``. The
   VA must be the generated body's start, and a VA already in the table is never
   rewritten.

The output is also a review queue: ``combined_matches.csv`` carries the shared
constants, the agreeing callees and the coverage so a reviewer can open both bodies.
"""

import argparse
import bisect
import csv
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools" / "function_names"
GEN = ROOT / "src" / "recomp" / "gen"
MISSING = ROOT / "src" / "recomp_missing_entries.c"
PIPE = ROOT / "pipeline" / "omarchy-profile-20261203"
SOURCE = Path("/tmp/sbengine/Source")
KNOWLEDGE = TOOLS / "known_symbols.csv"
CLAIMS = TOOLS / "const_matches.csv"
OUT = TOOLS / "combined_matches.csv"

sys.path.insert(0, str(TOOLS))
from name_from_profile import FUNC_RE, ORIG_RE  # noqa: E402
from string_match import brace_pairs, definition, read_source, strip_comments  # noqa: E402
import const_match  # noqa: E402
import coverage  # noqa: E402

MIN_SHARED = 2          # constants that must agree before the call graph is consulted
MIN_COVERAGE = 0.20     # share of the reference body's constants the match must explain
ORDER_SLACK = 1         # shared constants a call-graph match may lose to the best match
METHOD_MIN = 6          # a shorter method name is too generic to be evidence
CALL_RE = re.compile(
    r"(?:(?P<obj>[A-Za-z_]\w*)\s*(?P<op>->|\.|::)\s*)?"
    r"(?P<name>[A-Za-z_]\w*)\s*\(")
GEN_CALL_RE = re.compile(r"RECOMP_ABI_CALL\(0x([0-9A-Fa-f]+)u")
QUALIFIED_RE = re.compile(r"\b([A-Za-z_]\w*(?:::[A-Za-z_~]\w*)+)\s*\(")
# A signature ending in an opening brace. The brace-pair walk misses bodies inside an
# unbalanced #if, but the call graph only needs the qualified name, so scan headers too.
SIGNATURE_RE = re.compile(
    r"(?<![\w:])(?P<name>[A-Za-z_~]\w*(?:::[A-Za-z_~]\w*)*)\s*"
    r"\((?:[^;{}()]|\([^()]*\))*\)\s*"
    r"(?:const\s*)?(?:noexcept\s*)?(?:override\s*)?(?:final\s*)?\{",
    re.S)
KEYWORDS = {
    "if", "for", "while", "switch", "catch", "return", "sizeof", "do", "else",
    "defined", "__declspec", "static_cast", "reinterpret_cast", "const_cast",
    "dynamic_cast", "new", "delete", "throw", "template", "typename", "operator",
}
# Control-flow spellings and macros that look like calls but are not functions.
NOT_METHODS = {
    "get", "set", "init", "alloc", "free", "new", "delete", "create", "destroy",
    "load", "save", "open", "close", "begin", "end", "add", "remove", "find",
    "clear", "update", "render", "draw", "process", "release", "paint", "rect",
    "clip", "del", "arg", "text", "print", "push", "pop", "call", "run", "main",
    "onpaint", "getvar", "getsc", "getpos", "setpos", "isnull", "isvalid",
    "getname", "getsize", "gettype", "length", "val", "ptr", "size", "type",
    "name", "assert", "mautostrip", "while", "if", "for", "switch",
}


def strip_markup(text):
    """Blank comments and keep strings, with ``//`` winning over ``/*`` inside it.

    ``string_match.strip_comments`` reads a ``/*`` inside a line comment as the start
    of a block comment and can blank a live region of the file; this scan is used for
    the definition names only, so the constant and call parses stay byte-identical to
    ``const_match.py``.
    """
    out = []
    index = 0
    length = len(text)
    while index < length:
        char = text[index]
        if char == "/" and index + 1 < length and text[index + 1] == "/":
            end = text.find("\n", index)
            end = length if end < 0 else end
            out.append(" " * (end - index))
            index = end
        elif char == "/" and index + 1 < length and text[index + 1] == "*":
            end = text.find("*/", index + 2)
            end = length if end < 0 else end + 2
            out.append("".join("\n" if item == "\n" else " " for item in text[index:end]))
            index = end
        elif char in "\"'":
            quote = char
            end = index + 1
            while end < length:
                if text[end] == "\\":
                    end += 2
                    continue
                if text[end] == quote:
                    end += 1
                    break
                if text[end] == "\n" and quote == "'":
                    break
                end += 1
            out.append(text[index:end])
            index = end
        else:
            out.append(char)
            index += 1
    return "".join(out)


def normalise(text):
    """Lowercase alphanumerics only, so CamelCase and snake_case compare."""
    return re.sub(r"[^a-z0-9]", "", text.lower())


def method_usable(name):
    """A method name long enough and specific enough to be call-graph evidence."""
    key = normalise(name.split("::")[-1])
    return len(key) >= METHOD_MIN and key not in NOT_METHODS


def class_method_match(symbol, reference_name):
    """True when a shipped symbol name carries the reference function's class and method.

    ``cwobject_character_on_client_message`` matches
    ``CWObject_Character::OnClientMessage``; the class must be a prefix, so
    ``wclient_client_message_send_to_object`` does not match
    ``CWorld_ServerCore::Message_SendToObject``. A leading ``C`` on either side is
    optional (``cmapdata`` / ``mapdata``), and a derived class that extends the
    reference class keeps the prefix (``CWFrontEnd_Mod`` for ``CWFrontEnd``).
    """
    parts = reference_name.split("::")
    method = normalise(parts[-1])
    klass = normalise("".join(parts[:-1]))
    shipped = normalise(symbol)
    if not method or not shipped.endswith(method):
        return False
    if klass and not (shipped.startswith(klass)
                      or (klass.startswith("c") and shipped.startswith(klass[1:]))):
        return False
    return True


def load_reference(source_root):
    """Reference functions with constants, plus every definition name for the call graph."""
    functions = []
    definitions = set()
    for path in sorted(source_root.rglob("*")):
        if path.suffix.lower() not in (".cpp", ".h", ".hpp", ".inl", ".c"):
            continue
        try:
            text = read_source(path)
        except OSError:
            continue
        stripped = const_match.blank_strings(strip_comments(text))
        if "{" not in stripped:
            continue
        newlines = [match.start() for match in re.finditer("\n", stripped)]
        relative = str(path.relative_to(source_root))
        for open_pos, close_pos in brace_pairs(stripped):
            head = definition(stripped, open_pos)
            if head is None:
                continue
            name, name_pos = head
            inner = stripped[open_pos + 1:close_pos]
            constants = const_match.body_numbers(inner)
            if not constants:
                continue
            calls = []
            for match in CALL_RE.finditer(inner):
                token = match.group("name")
                if token in KEYWORDS or match.group("obj") in KEYWORDS:
                    continue
                if token.isupper():      # ASSERT / MAUTOSTRIP / other macros
                    continue
                calls.append(token)
            functions.append({
                "name": name,
                "file": relative,
                "line": bisect.bisect_right(newlines, name_pos) + 1,
                "constants": constants,
                "calls": calls,
            })
        for match in SIGNATURE_RE.finditer(strip_markup(text)):
            name = match.group("name")
            if name.split("::")[-1] not in KEYWORDS and "::" in name:
                definitions.add(name)
    return functions, definitions


def reference_index(functions, definitions):
    """Constant index, order positions, and the method -> qualified definitions map."""
    index = defaultdict(set)
    document_frequency = Counter()
    for function_id, function in enumerate(functions):
        occurrences = {}
        for position, key in enumerate(function["constants"]):
            occurrences.setdefault(key, position)
            index[key].add(function_id)
            document_frequency[key] += 1
        function["occurrences"] = occurrences
    by_method = defaultdict(set)
    for name in definitions:
        by_method[name.split("::")[-1]].add(name)
    return index, document_frequency, by_method


def load_generated_text():
    """Generated body text, so direct calls can be read next to the constants."""
    bodies = {}
    for path in sorted(GEN.glob("*.c")) + [MISSING]:
        if not path.exists():
            continue
        text = path.read_text(errors="ignore")
        for match in FUNC_RE.finditer(text):
            original = ORIG_RE.search(match.group(1))
            if not original:
                continue
            start = int(original.group(1), 16)
            if start in bodies:
                continue
            end = text.find("/**", match.end())
            bodies[start] = const_match.strip_comments(
                text[match.end():end if end >= 0 else len(text)])
    return bodies


def load_dynamic_callees(generated):
    """Caller body start -> callee VAs from the profile pair files."""
    starts = sorted(generated)
    dynamic = defaultdict(set)
    for path in sorted(PIPE.glob("callpairs-*.txt")):
        for line in path.read_text(errors="ignore").splitlines():
            fields = line.split()
            if len(fields) < 2:
                continue
            try:
                return_address = int(fields[0], 16)
                callee = int(fields[1], 16)
            except ValueError:
                continue
            caller = const_match.containing(generated, starts, return_address)
            if caller is not None:
                dynamic[caller["start"]].add(callee)
    return dynamic


def reference_aliases(symbols, rows):
    """Known symbol VA -> the qualified reference identity its rationale states."""
    aliases = {}
    for va, symbol in symbols.items():
        row = rows.get(va)
        if row is None:
            continue
        match = QUALIFIED_RE.search(row["rationale"])
        if not match:
            continue
        qualified = match.group(1)
        if normalise(qualified.split("::")[-1]) != normalise(symbol.split("_")[-1]):
            continue
        aliases[va] = qualified
    return aliases


def agreeing_callees(function, callee_names, callee_aliases, definitions):
    """Callees that both the reference body calls and the shipped body calls.

    Returns ``(shipped_symbol, reference_name)`` pairs. A qualified call names its own
    class; an unqualified call resolves to every definition of that method. The
    rationale alias supplies the class for shipped names that abbreviate it.
    """
    own = normalise(function["name"].split("::")[-1])
    found = set()
    for token in set(function["calls"]):
        if "::" in token:
            targets = {token}
        else:
            if not method_usable(token):
                continue
            targets = definitions.get(token, set())
        for target in targets:
            if normalise(target.split("::")[-1]) == own:
                continue
            if not method_usable(target):
                continue
            if "::" not in target:
                # A free function has no class to check; require the whole name to match.
                for symbol in callee_names.values():
                    if normalise(symbol) == normalise(target):
                        found.add((symbol, target))
                continue
            for va, symbol in callee_names.items():
                if class_method_match(symbol, target):
                    found.add((symbol, target))
                alias = callee_aliases.get(va)
                if alias and class_method_match(alias, target):
                    found.add((symbol, target))
    return sorted(found)


def build_queue(image, mine):
    """Observed bodies with a generated function, unnamed, and not already claimed.

    ``mine`` holds the VAs this pass already named, so a rerun reproduces its own
    queue and rewrites the same CSV instead of emptying it.
    """
    observed = {int(va, 16) for va in coverage.load_dumps()}
    named = {int(va, 16) for va in coverage.load_symbols()} - mine
    bodies = const_match.load_generated(image)
    starts = sorted(bodies)
    claimed = set()
    if CLAIMS.exists():
        with CLAIMS.open(newline="") as handle:
            claimed = {row["va"] for row in csv.DictReader(handle)}
    queue = []
    seen = set()
    for va in sorted(observed - named):
        body = bodies.get(va) or const_match.containing(bodies, starts, va)
        if body is None or body["start"] in seen:
            continue
        seen.add(body["start"])
        if f"0x{va:08X}" in claimed or f"0x{body['start']:08X}" in claimed:
            continue
        queue.append((va, body))
    return queue


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--out", type=Path, default=OUT)
    parser.add_argument("--show", type=int, default=10, help="strongest rows to print")
    parser.add_argument("--write-symbols", action="store_true",
                        help="append accepted rows to known_symbols.csv")
    parser.add_argument("--debug", action="store_true", help="print every both-evidence candidate")
    args = parser.parse_args()

    if not args.source.is_dir():
        parser.error(f"reference source tree not found at {args.source}")

    data = const_match.XBE.read_bytes()
    sections = const_match.read_sections(data)
    image = const_match.Image(data, sections)
    const_match.check_shifts(sections, image)

    functions, all_definitions = load_reference(args.source)
    index, document_frequency, definitions = reference_index(functions, all_definitions)
    generic = {key for key, count in document_frequency.items()
               if count > const_match.DF_LIMIT}

    symbols = {int(va, 16): name for va, name in coverage.load_symbols().items()}
    with KNOWLEDGE.open(newline="") as handle:
        rows = {int(row["va"], 16): row for row in csv.DictReader(handle)}
    mine = {va for va, row in rows.items()
            if row["source"] == "tools/function_names/combined_matches.csv"}
    aliases = reference_aliases(symbols, rows)

    generated_text = load_generated_text()
    static_calls = {
        start: {int(value, 16) for value in GEN_CALL_RE.findall(text)}
        for start, text in generated_text.items()
    }
    dynamic_calls = load_dynamic_callees(const_match.load_generated(image))

    def callees_of(start):
        addresses = static_calls.get(start, set()) | dynamic_calls.get(start, set())
        names = {address: symbols[address] for address in addresses if address in symbols}
        return names

    queue = build_queue(image, mine)
    scanned = 0
    proposals = []
    for va, body in queue:
        distinctive = [key for key in body["constants"] if key not in generic]
        if len(distinctive) < MIN_SHARED:
            continue
        hits = Counter()
        for key in distinctive:
            for function_id in index.get(key, ()):
                hits[function_id] += 1
        candidates = [function_id for function_id, shared in hits.items()
                      if shared >= MIN_SHARED]
        if not candidates:
            continue
        scanned += 1
        callee_names = callees_of(body["start"])
        orders = {}
        scored = []
        for function_id in candidates:
            function = functions[function_id]
            shared = [key for key in distinctive if key in function["occurrences"]]
            order = const_match.lis_length(
                sorted(function["occurrences"][key] for key in shared))
            if order < MIN_SHARED:
                continue
            orders[function_id] = order
            capturable = [
                key for key in function["constants"]
                if key not in generic
                and not (key.startswith("i:") and int(key[2:]) <= const_match.INT_FLOOR)
            ]
            share = len(shared) / max(1, len(capturable))
            if share < MIN_COVERAGE:
                continue
            agreement = agreeing_callees(function, callee_names, aliases,
                                         definitions)
            if not agreement:
                continue
            if args.debug:
                print(f"  candidate {va:#010x} -> {function['name']} "
                      f"order {order} coverage {share:.2f} "
                      f"callees {', '.join(symbol for symbol, _t in agreement[:3])}")
            scored.append((function_id, order, shared, share, agreement))
        if not scored:
            continue
        # Call evidence may break a constant near-tie, not overturn a clearly
        # stronger constant match: a message id dispatcher shares a dozen ids with
        # an unrelated body, and a callee that both happen to call must not rename it.
        best_order = max(orders.values())
        scored = [row for row in scored if row[1] >= best_order - ORDER_SLACK]
        if len(scored) != 1:
            if args.debug:
                top = functions[max(orders, key=orders.get)]["name"]
                names = ", ".join(functions[fid]["name"] for fid, *_rest in scored)
                print(f"  tie {va:#010x}: {len(scored)} refs ({names}); "
                      f"best order {best_order} ({top})")
            continue
        function_id, order, shared, share, agreement = scored[0]
        function = functions[function_id]
        proposals.append({
            "va": va,
            "body": body,
            "function": function,
            "shared": shared,
            "order": order,
            "coverage": share,
            "agreement": agreement,
        })

    # One reference function names at most one body: drop every claimant of a tie.
    claims = defaultdict(list)
    for proposal in proposals:
        function = proposal["function"]
        claims[(function["file"], function["line"], function["name"])].append(proposal)
    accepted = []
    for group in claims.values():
        if len(group) != 1:
            continue
        accepted.append(group[0])
    accepted.sort(key=lambda proposal: proposal["va"])

    fieldnames = ["va", "body_start", "reference_function", "reference_file",
                  "reference_line", "shared_constants", "score", "coverage",
                  "shared_callees", "agreement"]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames, lineterminator="\n")
        writer.writeheader()
        for proposal in accepted:
            function = proposal["function"]
            writer.writerow({
                "va": f"0x{proposal['va']:08X}",
                "body_start": f"0x{proposal['body']['start']:08X}",
                "reference_function": function["name"],
                "reference_file": function["file"],
                "reference_line": function["line"],
                "shared_constants": ";".join(proposal["shared"]),
                "score": proposal["order"],
                "coverage": f"{proposal['coverage']:.2f}",
                "shared_callees": ";".join(sorted({symbol for symbol, _target
                                                   in proposal["agreement"]})),
                "agreement": ";".join(f"{symbol} -> {target}"
                                      for symbol, target in proposal["agreement"]),
            })

    if args.write_symbols:
        added = append_symbols(accepted)
    else:
        added = 0

    print(f"reference functions with constants: {len(functions)}")
    print(f"queue after known_symbols and const_matches: {len(queue)}")
    print(f"  with at least two shared constants: {scanned}")
    print(f"  a reference with both evidence and the best constant score: {len(proposals)}")
    print(f"accepted (one body per reference function): {len(accepted)}")
    if args.write_symbols:
        print(f"appended to known_symbols.csv: {added}")
    print(f"wrote {args.out}")

    strongest = sorted(accepted, key=lambda proposal: (-proposal["order"],
                                                       -proposal["coverage"],
                                                       proposal["va"]))
    print(f"\nStrongest {min(args.show, len(strongest))}:")
    for proposal in strongest[:args.show]:
        function = proposal["function"]
        print(f"  {proposal['va']:08X}  score {proposal['order']}  "
              f"coverage {proposal['coverage']:.0%}  {function['name']}  "
              f"({function['file']}:{function['line']})")
        print(f"      constants: {';'.join(proposal['shared'])}")
        for symbol, target in proposal["agreement"]:
            print(f"      callee: {symbol} -> {target}")
    return 0


def symbol_name(qualified):
    """The table's snake_case form: class lowercased, method split at case changes."""
    parts = qualified.split("::")
    klass = "_".join(part.lower() for part in parts[:-1])
    method = re.sub(r"(?<=[a-z0-9])(?=[A-Z])|(?<=[A-Z])(?=[A-Z][a-z])", "_", parts[-1])
    method = re.sub(r"_+", "_", method).strip("_").lower()
    return f"{klass}_{method}" if klass else method


def subsystem_for(function):
    """Review-table subsystem from the reference path, matching the existing rows."""
    path = function["file"].lower()
    if "sound" in path or "audio" in path:
        return "audio"
    if "mwindows" in path or "frontend" in path or "menues" in path or "wnd" in path:
        return "ui"
    if "wobj_char" in path or "postanim" in path:
        return "game"
    if "phys" in path:
        return "world"
    if "cell" in path or "nav" in path:
        return "world"
    if "model" in path or "render" in path or "xrutil" in path:
        return "renderer"
    if "xrapp" in path or "gamecontext" in path:
        return "game"
    return "world"


def append_symbols(accepted):
    """Append accepted rows; skip a VA that already exists, never rewrite a row."""
    with KNOWLEDGE.open(newline="") as handle:
        reader = csv.reader(handle)
        header = next(reader)
        table = [row for row in reader if row]
    existing = {int(row[0], 16) for row in table}
    names = {row[1] for row in table}
    rows = []
    for proposal in accepted:
        va = proposal["va"]
        function = proposal["function"]
        name = symbol_name(function["name"])
        if va in existing or va != proposal["body"]["start"] or name in names:
            continue
        callees = sorted({symbol for symbol, _target in proposal["agreement"]})
        rows.append([
            f"0x{va:08X}",
            name,
            subsystem_for(function),
            (f"{function['name']} ({function['file']}:{function['line']}): "
             f"shared constants {';'.join(proposal['shared'])}; "
             f"shared callee {'; '.join(callees)}; "
             f"coverage {proposal['coverage']:.0%} of the reference body. "
             f"Combined constant and call-graph match."),
            "high" if proposal["order"] >= 3 else "medium",
            "",
            "tools/function_names/combined_matches.csv",
        ])
    if not rows:
        return 0
    with KNOWLEDGE.open("a", newline="") as handle:
        writer = csv.writer(handle, lineterminator="\n")
        writer.writerows(rows)
    return len(rows)


if __name__ == "__main__":
    sys.exit(main())
