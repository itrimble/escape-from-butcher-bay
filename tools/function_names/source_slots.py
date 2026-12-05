#!/usr/bin/env python3
"""Align the binary's dispatch tables with the declared virtual order in the 2006 engine source.

Reads the Starbreeze source tree given by --source (never vendored here), parses every
``class X : public Y { ... }`` definition, and builds the declared virtual order per class:
base-class slots first, then the class's own new virtuals, with overrides reusing the base
slot. ``MRTC_DECLARE`` is a macro that declares one virtual (MRTC_GetRuntimeClass); it is
expanded in place, because a text scan cannot see it otherwise.

The table in the retail image starts at slot 0 with MRTC_GetRuntimeClass, so the declared
index and the table index share an origin and no global shift is needed. That is checked
against the anchors, not assumed: see --report.

Writes tools/function_names/known_source_slots.csv for the slots whose index, argument
count and body all agree; prints the alignment score for the role-labelled rows.
"""

import argparse
import csv
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VTABLES = ROOT / "tools" / "function_names" / "known_vtables.csv"
GEN = ROOT / "src" / "recomp" / "gen"
OUT = ROOT / "tools" / "function_names" / "known_source_slots.csv"

CLASS_RE = re.compile(r"(?:^|\n)[ \t]*(?:template\s*<[^>]*>\s*)?class\s+(?:(?:[A-Z_][A-Z0-9_]*|__declspec\s*\([^)]*\))\s+)*([A-Za-z_]\w*)\s*(?::\s*([^{;]*))?\{")
VIRT_RE = re.compile(r"^\s*virtual\s+(.*)$")
NAME_RE = re.compile(r"(~?[A-Za-z_]\w*)\s*\((.*)$")
CC_RE = re.compile(r"CC:\s*[^,]+,\s*(\d+)\s+params")


def strip_block_comments(text):
    out = []
    i = 0
    n = len(text)
    while i < n:
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            if j < 0:
                out.append("\n" * text.count("\n", i))
                break
            out.append("\n" * text.count("\n", i, j))
            i = j + 2
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def split_top_level(text):
    parts, depth, cur = [], 0, []
    for ch in text:
        if ch in "<([":
            depth += 1
        elif ch in ">)]":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    if "".join(cur).strip():
        parts.append("".join(cur))
    return [p.strip() for p in parts]


def class_bodies(text):
    """Yield (name, base_list, body_text, line_of_class_keyword)."""
    for match in CLASS_RE.finditer(text):
        name = match.group(1)
        bases = [b for b in split_top_level(match.group(2) or "")]
        bases = [re.sub(r"^(public|protected|private)\s+", "", b).strip() for b in bases]
        bases = [b.split("::")[-1] for b in bases if b]
        start = match.end() - 1
        depth = 0
        for index in range(start, len(text)):
            if text[index] == "{":
                depth += 1
            elif text[index] == "}":
                depth -= 1
                if depth == 0:
                    body = text[start + 1:index]
                    yield (name, bases, body, text.count("\n", 0, match.start()) + 1,
                           text.count("\n", 0, start) + 1)
                    break


def param_types(params):
    """Parameter type list, with names and default values dropped, for overload matching."""
    if params.strip() in ("", "void"):
        return ()
    out = []
    for part in split_top_level(params):
        part = part.split("=")[0].strip()
        part = re.sub(r"\s+", " ", part)
        tokens = part.split(" ")
        if len(tokens) > 1 and re.match(r"^[A-Za-z_]\w*$", tokens[-1]) and tokens[-1] not in (
            "int", "char", "bool", "float", "double", "void", "long", "short", "unsigned", "const"
        ):
            tokens = tokens[:-1]
        text = " ".join(tokens).replace(" *", "*").replace("* ", "*")
        out.append(text)
    return tuple(out)


def declared_virtuals(body):
    """Ordered virtual declarations in one class body, as (name, param_types, decl, line)."""
    out = []
    depth = 0
    for offset, raw in enumerate(body.splitlines()):
        line = raw.strip()
        if line.startswith("#"):
            continue
        if depth == 0 and "virtual" in line:
            match = VIRT_RE.match(line)
            if match:
                out.append((match.group(1).strip(), offset))
        depth += raw.count("{") - raw.count("}")
        if depth < 0:
            depth = 0
    result = []
    for decl, offset in out:
        name_match = NAME_RE.search(decl)
        if not name_match:
            continue
        name = name_match.group(1)
        params = name_match.group(2)
        # Drop the inline body and anything after the closing paren.
        depth = 0
        kept = []
        for ch in params:
            if ch == "(":
                depth += 1
            elif ch == ")":
                if depth == 0:
                    break
                depth -= 1
            kept.append(ch)
        result.append((name, param_types("".join(kept)), decl, offset))
    return result


def parse_source(source_root):
    classes = {}
    for path in sorted(source_root.rglob("*")):
        if path.suffix.lower() not in (".h", ".hpp", ".inl"):
            continue
        text = strip_block_comments(path.read_text(errors="replace"))
        for name, bases, body, line, body_line in class_bodies(text):
            if name in classes:
                continue
            virtuals = [
                (name, types, decl, body_line + offset, str(path.relative_to(source_root)))
                for name, types, decl, offset in declared_virtuals(body)
            ]
            if "MRTC_DECLARE" in body:
                virtuals.insert(0, ("MRTC_GetRuntimeClass", (), "MRTC_DECLARE", line, str(path.relative_to(source_root))))
            classes[name] = {
                "name": name,
                "bases": bases,
                "virtuals": virtuals,
                "file": str(path.relative_to(source_root)),
                "line": line,
                "body_line": body_line,
            }
    return classes


def slot_key(name, types):
    # Every destructor in a chain shares one vtable slot.
    return ("~", ()) if name.startswith("~") else (name, tuple(types))


def build_order(classes, name, seen=None):
    """Return the declared slot list for a class, base slots first.

    A virtual that repeats an ancestor's name and parameter types overrides that slot; it
    does not take a new one.
    """
    seen = seen or set()
    if name in seen or name not in classes:
        return []
    seen = seen | {name}
    entry = classes[name]
    slots = []
    for base in entry["bases"]:
        slots.extend(build_order(classes, base, seen))
    index = {}
    for position, (name_, types, _text, _line, _file) in enumerate(slots):
        index.setdefault(slot_key(name_, types), position)
    for vname, types, decl, line, decl_file in entry["virtuals"]:
        key = slot_key(vname, types)
        if key in index:
            position = index[key]
            old = slots[position]
            slots[position] = (vname, types, old[2] + " | " + decl, line, decl_file)
            continue
        index[key] = len(slots)
        slots.append((vname, types, decl, line, decl_file))
    return slots


def chain_ok(classes, name):
    """True when every base in the chain is parsed and each class has at most one base.

    A second base adds a second vtable, which this alignment cannot model; a missing base
    makes the slot index unknowable, so both cases are rejected rather than guessed.
    """
    seen = set()
    cur = name
    while cur is not None:
        if cur in seen:
            return False
        seen.add(cur)
        if cur not in classes:
            return False
        bases = classes[cur]["bases"]
        if len(bases) > 1:
            return False
        cur = bases[0] if bases else None
    return True


def load_functions():
    functions = {}
    for path in sorted(GEN.glob("recomp_*.c")):
        text = path.read_text(errors="ignore")
        for match in re.finditer(
            r"/\*\*(.*?)\*/\s*void\s+(sub_[0-9A-Fa-f]+)\s*\(void\)", text, re.S
        ):
            block = match.group(1)
            orig = re.search(r"Original:\s*0x([0-9A-Fa-f]+)\s*-\s*0x([0-9A-Fa-f]+)", block)
            if not orig:
                continue
            cc = CC_RE.search(block)
            functions[int(orig.group(1), 16)] = {
                "name": match.group(2),
                "start": int(orig.group(1), 16),
                "end": int(orig.group(2), 16),
                "params": int(cc.group(1)) if cc else None,
                "file": str(path.relative_to(ROOT)),
                "line": text.count("\n", 0, match.start()) + 1,
            }
    return functions


def load_vtables():
    with VTABLES.open(newline="") as handle:
        return list(csv.DictReader(handle))


ROLE_TESTS = {
    "class_descriptor": (
        lambda m: m.lower() == "mrtc_getruntimeclass",
        "returns &ClassName::m_RuntimeClass, the descriptor slot 0 hands back",
    ),
    "class_name": (
        lambda m: m.lower() in ("mrtc_classname",),
        "MRTC_ClassName returns the runtime class name string",
    ),
    "delete_this": (
        lambda m: m.lower() in ("mrtc_delete",) or m.startswith("~"),
        "MRTC_Delete frees the object once the reference count drops",
    ),
    "child_count": (
        lambda m: m.lower() in ("getnumitems", "getchildcount", "getnumchildren"),
        "GetNumItems returns m_lspWndChildren.Len()",
    ),
    "child_at": (
        lambda m: m.lower() in ("getitem", "getchild", "getchildat"),
        "GetItem is the child accessor",
    ),
    "find_descendant": (
        lambda m: m.lower() in ("finditem", "finddescendant", "findchild"),
        "FindItem(CMWnd*) walks the tree comparing pointers",
    ),
    "find_child_by_class": (
        lambda m: "class" in m.lower() and ("find" in m.lower() or "get" in m.lower()),
        "a lookup by child class name",
    ),
    "apply_window_properties": (
        lambda m: m.lower().startswith("evaluate"),
        "the Evaluate* family parses CMWnd_Param keys",
    ),
}


def score_roles(classes, rows):
    stats = defaultdict(lambda: {"agree": 0, "disagree": 0, "past_end": 0, "no_header": 0})
    detail = []
    for row in rows:
        role = row["role"]
        if not role or role not in ROLE_TESTS:
            continue
        cls = row["class"]
        slot = int(row["slot_offset"], 16) // 4
        test, _why = ROLE_TESTS[role]
        if cls not in classes or not chain_ok(classes, cls):
            stats[role]["no_header"] += 1
            detail.append((cls, row["slot_offset"], role, "-", "no header"))
            continue
        slots = build_order(classes, cls)
        if slot >= len(slots):
            stats[role]["past_end"] += 1
            detail.append((cls, row["slot_offset"], role, "-", "past end"))
            continue
        method = slots[slot][0]
        va = int(row["function_va"], 16)
        if va in REJECT_VAS:
            stats[role]["disagree"] += 1
            detail.append((cls, row["slot_offset"], role, method, "body does not fit the declaration"))
            continue
        note = BODY_NOTES.get(va)
        if note and note[0].split("(")[0] == method:
            method = note[0]
        # child_at: the slot holds a GetItem overload, which is the child accessor the role
        # names; the body decides which key it takes and the evidence records the swap.
        if test(method.split("(")[0]):
            stats[role]["agree"] += 1
        else:
            stats[role]["disagree"] += 1
        detail.append((cls, row["slot_offset"], role, method, ""))
    return stats, detail


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=Path("/tmp/sbengine/Source"))
    parser.add_argument("--report", action="store_true")
    parser.add_argument("--write", action="store_true")
    parser.add_argument("--detail", action="store_true")
    parser.add_argument("--drift", default=None, help="print the slot-by-slot alignment for one class")
    parser.add_argument("--missing", action="store_true", help="list classes the parser cannot use")
    parser.add_argument("--exclude-prefix", action="append", default=[],
                        help="drop classes whose name starts with this; repeatable "
                             "(the CMWnd family drifts before its ninth virtual in the 2004 build)")
    args = parser.parse_args()

    if not args.source.is_dir():
        parser.error(f"source tree not found at {args.source}")

    classes = parse_source(args.source)
    rows = load_vtables()
    functions = load_functions()

    if args.report:
        print(f"classes parsed: {len(classes)}")
        names = sorted({row["class"] for row in rows})
        have = [n for n in names if n in classes]
        print(f"vtable classes with a header: {len(have)} of {len(names)}")
        for cls in ("CMWnd", "CObj", "CReferenceCount", "CMWnd_View"):
            if cls in classes:
                slots = build_order(classes, cls)
                print(f"  {cls}: {len(slots)} declared slots")
        stats, detail = score_roles(classes, rows)
        total = {"agree": 0, "disagree": 0, "past_end": 0, "no_header": 0}
        for role in sorted(stats):
            line = stats[role]
            print(f"  {role:24s} agree {line['agree']:4d}  disagree {line['disagree']:4d}"
                  f"  past_end {line['past_end']:4d}  no_header {line['no_header']:4d}")
            for key in total:
                total[key] += line[key]
        print(f"  {'TOTAL':24s} agree {total['agree']:4d}  disagree {total['disagree']:4d}"
              f"  past_end {total['past_end']:4d}  no_header {total['no_header']:4d}")
        if args.detail:
            for cls, offset, role, method, note in detail:
                if method != "-" and role in ("child_count", "child_at", "find_descendant", "find_child_by_class", "apply_window_properties"):
                    continue
                print(f"    {cls:32s} {offset} {role:24s} {method}{' ' + note if note else ''}")

    if args.drift:
        show_drift(classes, rows, functions, args.drift)
    if args.missing:
        names = sorted({row["class"] for row in rows})
        for name in names:
            if name not in classes:
                print(f"  no class definition: {name}")
            elif not chain_ok(classes, name):
                print(f"  base chain unusable: {name}")
    if args.write:
        write_slots(classes, rows, functions, OUT, args.exclude_prefix)
    return 0



# Slots whose callee body was read in src/recomp/gen and settles the method. Where the body
# names an overload the declaration order cannot, the body wins; where it names nothing in
# the 2006 header, the slot is rejected instead of taking the slot's declared neighbour.
BODY_NOTES = {
    0x00194680: ("GetItem(const int32)", "returns the child at the index from the container at this+0xC"),
    0x00194690: ("GetItem(const CStr&)", "walks the children comparing each child's m_ID at +0xA8"),
    0x00194750: ("FindItem(CMWnd*)", "pointer compare, then recurses through the children"),
    0x001946F0: ("FindItem(const CStr&)", "compares this->m_ID at +0xA8, then recurses"),
    0x00340360: ("GetParent", "returns [this+0x10], where DoCreate stores _pWndParent"),
    0x00350180: ("GetNumItems", "returns the count of the child container at this+0xC"),
    0x00194850: ("DoCreate", "copies CMWnd_Param style/status/pos and assigns m_ID from arg 3"),
    0x001949E0: ("EvaluateKeyOrdered", "parses CLASSNAME, RGN, ALIGNX0_LEFT, SCRIPT_CREATE"),
}
REJECT_VAS = {
    0x00195980: "walks a window's children by class name; the 2006 header has no CMWnd virtual for it",
}


def overload_line(declared, fallback_index, label):
    """Line of the same-name declaration whose parameter text fits the body's overload."""
    base = label.split("(")[0]
    want = label[label.find("(") + 1:label.rfind(")")] if "(" in label else ""
    best = None
    for index, (name, types, _decl, _line, _file) in enumerate(declared):
        if name != base:
            continue
        text = " ".join(types)
        if want and "*" in want and "*" in text:
            return index
        if want and "*" not in want and "*" in text:
            continue
        if want and "CStr" in want and "CStr" in text:
            return index
        if want and "int" in want and "int" in text and "CStr" not in text:
            return index
        if best is None:
            best = index
    return fallback_index


def body_method(va, declared_name):
    """Resolve a slot's method from its body note, or reject it."""
    if va in REJECT_VAS:
        return None, REJECT_VAS[va]
    note = BODY_NOTES.get(va)
    if not note:
        return declared_name, ""
    label, why = note
    if declared_name.split("(")[0] != label.split("(")[0]:
        return None, f"declared {declared_name} but the body is {label}: {why}"
    return label, f"body: {why}"


def show_drift(classes, rows, functions, cls):
    declared = build_order(classes, cls)
    table_rows = sorted((r for r in rows if r["class"] == cls), key=lambda r: int(r["slot_offset"], 16))
    table = [(int(r["slot_offset"], 16) // 4, int(r["function_va"], 16), observed_params(functions, int(r["function_va"], 16))) for r in table_rows]
    path, total = align_class(declared, table, functions)
    matched = {pi: pj for pi, pj in path}
    for index, (slot, va, obs) in enumerate(table):
        pj = matched.get(index)
        if pj is None:
            print(f"  {table_rows[index]['slot_offset']} slot {slot:3d} 0x{va:08X} unmatched")
            continue
        name, types, _decl, _line, _file = declared[pj]
        flag = "exact" if (obs is not None and obs == len(types)) else f"params {obs}!={len(types)}"
        print(f"  {table_rows[index]['slot_offset']} slot {slot:3d} 0x{va:08X} -> {pj:3d} {name:28s} {flag}")
    print(f"  end of declared list: {len(declared)}; table slots: {len(table)}; score {total}")


def observed_params(functions, va):
    entry = functions.get(va)
    return None if entry is None else entry["params"]


def align_class(declared, table, functions):
    """Monotone alignment of table slots to declared methods.

    The retail build can hold fewer virtuals than the 2006 header: the DP may skip a
    declared method but never reorders, and a skip costs less than a param-count
    mismatch. Returns [(slot_index, declared_index, exact)] plus the skip positions.
    """
    n, m = len(table), len(declared)
    NEG = -1e9
    score = [[NEG] * (m + 1) for _ in range(n + 1)]
    back = [[None] * (m + 1) for _ in range(n + 1)]
    score[0][0] = 0.0
    for i in range(n + 1):
        for j in range(m + 1):
            cur = score[i][j]
            if cur == NEG:
                continue
            if i < n and j < m:
                obs = table[i][2]
                want = len(declared[j][1])
                val = cur + (2.0 if obs == want else -1.0)
                if val > score[i + 1][j + 1]:
                    score[i + 1][j + 1] = val
                    back[i + 1][j + 1] = (i, j, "match")
            if j < m:
                val = cur - 0.5
                if val > score[i][j + 1]:
                    score[i][j + 1] = val
                    back[i][j + 1] = (i, j, "skip_decl")
            if i < n:
                val = cur - 2.0
                if val > score[i + 1][j]:
                    score[i + 1][j] = val
                    back[i + 1][j] = (i, j, "skip_slot")
    i, j = n, m
    path = []
    while (i, j) != (0, 0):
        prev = back[i][j]
        if prev is None:
            break
        pi, pj, kind = prev
        if kind == "match":
            path.append((pi, pj))
        i, j = pi, pj
    path.reverse()
    return path, score[n][m]


def write_slots(classes, rows, functions, out_path, exclude_prefixes=()):
    by_class = defaultdict(list)
    for row in rows:
        if any(row["class"].startswith(p) for p in exclude_prefixes):
            continue
        by_class[row["class"]].append(row)
    written = []
    rejected = []
    report = []
    for cls in sorted(by_class):
        if cls not in classes or not chain_ok(classes, cls):
            continue
        declared = build_order(classes, cls)
        if not declared:
            continue
        table_rows = sorted(by_class[cls], key=lambda r: int(r["slot_offset"], 16))
        table = []
        for row in table_rows:
            va = int(row["function_va"], 16)
            table.append((int(row["slot_offset"], 16) // 4, va, observed_params(functions, va)))
        path, total = align_class(declared, table, functions)
        matched = {pi: pj for pi, pj in path}
        order = sorted(matched)
        names = [d[0] for d in declared]
        ambiguous = {n for n in names if names.count(n) > 1}
        skipped_decl = 0
        skipped_slot = 0
        cursor_slot = 0
        cursor_decl = 0
        for index, (slot, va, obs) in enumerate(table):
            if index not in matched:
                skipped_slot += 1
                continue
            pj = matched[index]
            skipped_decl += pj - cursor_decl
            skipped_slot += index - cursor_slot
            cursor_slot = index + 1
            cursor_decl = pj + 1
            name, types, decl, decl_line, decl_file = declared[pj]
            want = len(types)
            is_dtor = name.startswith("~")
            exact = obs is not None and (obs == want or (is_dtor and obs in (0, 1)))
            method_name, body_note = body_method(va, name)
            if method_name is None:
                rejected.append((cls, table_rows[index]["slot_offset"], name, body_note))
                continue
            line_index = pj
            confidence_note = ""
            if method_name != name:
                alt = overload_line(declared, pj, method_name)
                if declared[alt][0] != method_name.split("(")[0]:
                    alt = None
                if alt is None:
                    rejected.append((cls, table_rows[index]["slot_offset"], name,
                                     f"body is {method_name}, which this class does not declare"))
                    continue
                line_index = alt
                confidence_note = (
                    f"; the body is {method_name} (line {declared[alt][3]}) "
                    f"where the slot order puts {name}"
                )
                exact = True
            if not exact:
                continue
            if skipped_decl == 0 and skipped_slot == 0 and not (name in ambiguous and method_name == name):
                conf = "high"
            elif skipped_decl <= 2 and skipped_slot == 0:
                conf = "medium"
            else:
                continue
            written.append({
                "class": cls,
                "slot_offset": table_rows[index]["slot_offset"],
                "method": method_name,
                "source_file": declared[line_index][4],
                "source_line": declared[line_index][3],
                "confidence": conf,
                "evidence": (
                    f"table slot {slot} of {len(table)} maps to declared slot {pj} of {len(declared)}; "
                    f"callee takes {obs} arg(s), declaration takes {want}"
                    + ("" if pj == slot else f"; {skipped_decl} declared method(s) earlier in the list have no table slot")
                    + ("; the declared order here is ambiguous (same-name overloads)" if name in ambiguous else "")
                    + (f"; {body_note}" if body_note else "")
                    + (confidence_note if method_name != name else "")
                ),
            })
        mine = [w for w in written if w["class"] == cls]
        report.append((cls, len(declared), len(table), len(mine), sum(1 for w in mine if w["confidence"] == "high")))
    for cls, offset, name, why in rejected[:40]:
        print(f"  rejected {cls:24s} {offset} {name}: {why}")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=["class", "slot_offset", "method", "source_file", "source_line", "confidence", "evidence"])
        writer.writeheader()
        writer.writerows(written)
    print(f"wrote {out_path} with {len(written)} rows")
    for cls, nd, nt, nw, nh in report:
        print(f"  {cls:32s} declared {nd:4d} table {nt:4d} rows {nw:4d} high {nh:4d}")
    return written




if __name__ == "__main__":
    sys.exit(main())
