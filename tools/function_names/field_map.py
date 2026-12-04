#!/usr/bin/env python3
"""Record which struct fields hold objects of a known class, from the generated C.

Naming pass 3 could not name 21 dispatch callers because their receiver arrives
through a field of an object whose class the body never states. This script
walks src/recomp/gen/*.c, follows object identity through the registers of each
basic block, and writes the fields whose value is established as an object of a
known class.

Identity comes from three sources, in descending strength:

1. a table store at offset 0, ``MEM32(reg) = <table VA>``: the object is the
   class whose registry table that VA is (known_vtables.csv);
2. slot 0 followed by a descriptor compare, ``cmp MEM32(eax), MEM32(0x546714)``:
   slot 0 returns the class descriptor, so the compared object is that class;
3. a slot-0 name-tag compare, ``cmp MEM32(eax), MEM32(0x53AB44)`` where the
   global points at an identifier string such as ``CWObject_Character``: the
   object carries that type name, the game's object-type tag.

Two rules from the brief do not fire on this build and are kept only as
documented dead ends: a registry factory is never called directly (callers go
through the registry's slot +0x20), and a class constructor does not return
``this``, so neither a factory nor a constructor result can be attributed to a
field. A fifth rule records a dispatch through a field at a slot offset that
only one mapped class defines.

Owner class is written only when the containing object's class is itself known:
an installed table, a tag or descriptor check, a method the CSV installs in
exactly one class's table, or a value handed to the function in a register by a
direct caller. Otherwise the class column stays empty and the evidence says
which register carried the object. Values are carried across three block
boundaries at most and are marked medium when they cross one, because the
generated code has no SSA form and a join can merge two different objects.

Writes tools/function_names/known_fields.csv, sorted, one row per
(owner, offset, field class); a field that two sources read as different classes
keeps both rows so the disagreement is visible.
"""

import argparse
import csv
import re
import sys
from pathlib import Path

import vtable_map as vm

ROOT = Path(__file__).resolve().parents[2]
GEN = ROOT / "src" / "recomp" / "gen"
VTABLES = ROOT / "tools" / "function_names" / "known_vtables.csv"
OUT = ROOT / "tools" / "function_names" / "known_fields.csv"

FUNC_RE = re.compile(r"/\*\*(.*?)\*/\s*void\s+(sub_[0-9A-Fa-f]+)\s*\(void\)", re.S)
ORIG_RE = re.compile(r"Original:\s*0x([0-9A-Fa-f]+)\s*-\s*0x([0-9A-Fa-f]+)")
LABEL_RE = re.compile(r"^(loc_[0-9A-Fa-f]+):")
GOTO_RE = re.compile(r"goto (loc_[0-9A-Fa-f]+)")
STORE_RE = re.compile(r"^\s*MEM32\(([^)]+)\) = (.+);")
LOAD_RE = re.compile(
    r"^([a-z]{2,3}) = (?:ZX8|ZX16|SX8|SX16)?\(?MEM32\(([^)]+)\)\)?;"
)
MOVE_RE = re.compile(r"^([a-z]{2,3}) = ([a-z]{2,3});")
IMM_RE = re.compile(r"^([a-z]{2,3}) = (0x[0-9A-Fa-f]+u?|[0-9]+u?);")
ICALL_RE = re.compile(r"_icall_target = MEM32\(([^)]+)\)")
ITAIL_RE = re.compile(r"RECOMP_ITAIL\(MEM32\(([^)]+)\)\)")
CALL_RE = re.compile(r"RECOMP_ABI_CALL\(0x([0-9A-Fa-f]+)u")
CMP_RE = re.compile(r"/\* cmp (.+?), (.+?) \(\d+-bit\) \*/")
MEM_RE = re.compile(r"^MEM32\(([a-z]{2,3})(?: \+ (0x[0-9A-Fa-f]+))?\)$")
REG_OFF_RE = re.compile(r"^([a-z]{2,3})(?: \+ (0x[0-9A-Fa-f]+))?$")

CALLEE_SAVED = ("esi", "edi", "ebx", "ebp")
SCRATCH = ("eax", "ecx", "edx")
CONFIDENCE_ORDER = {"high": 3, "medium": 2, "low": 1}
MAX_AGE = 3


def load_classes():
    """Class table, descriptor, constructor and slot map from known_vtables.csv."""
    classes = {}
    table_functions = {}
    with VTABLES.open(newline="") as handle:
        for row in csv.DictReader(handle):
            name = row["class"]
            entry = classes.setdefault(
                name, {"table": None, "descriptor": None, "ctor": None, "slots": {}}
            )
            evidence = row["evidence"]
            table = re.search(r"table (0x[0-9A-F]+)", evidence)
            ctor = re.search(r"installed by (0x[0-9A-F]+)", evidence)
            descriptor = re.search(r"slot0 returns descriptor (0x[0-9A-F]+)", evidence)
            if table and entry["table"] is None:
                entry["table"] = int(table.group(1), 16)
            if ctor and entry["ctor"] is None:
                entry["ctor"] = int(ctor.group(1), 16)
            if descriptor:
                entry["descriptor"] = int(descriptor.group(1), 16)
            if row["slot_offset"] != "+0x000":
                entry["slots"][int(row["slot_offset"], 16)] = (
                    int(row["function_va"], 16),
                    row["role"],
                )
            table_functions.setdefault(int(row["function_va"], 16), set()).add(name)
    return classes, table_functions


def load_image_maps(classes):
    """Factory VAs, descriptor names and type-tag globals from the retail image."""
    xbe = vm.Xbe(vm.XBE)
    registry = vm.read_registry(xbe)
    factory_of = {}
    descriptor_of = {}
    name_of = {}
    for va, name, factory, _base in registry:
        descriptor_of[va] = name
        if factory:
            factory_of[factory] = name
        string = xbe.dword(va)
        if string:
            name_of[string] = name

    # Type tags: .data dwords that point at an identifier string, plus descriptor
    # name pointers. The value is the name, the key the address the C reads.
    tags = dict(name_of)
    section = next(entry for entry in xbe.sections if entry[0] == ".rdata")
    raw = xbe.data
    for match in re.finditer(
        rb"(CW[A-Za-z0-9_]{4,40}|CXR_[A-Za-z0-9_]{3,40}|CRPG_[A-Za-z0-9_]{3,40})\x00",
        raw[section[3] : section[3] + section[4]],
    ):
        va = xbe.off_to_va(section[3] + match.start())
        if va:
            tags.setdefault(va, match.group(1).decode("ascii"))
    for class_name, entry in classes.items():
        descriptor = entry["descriptor"]
        if descriptor is None:
            continue
        string = xbe.dword(descriptor)
        if string:
            tags[string] = class_name
    # Globals that hold a tag pointer, e.g. 0x5411E8 -> "CWObject_Character".
    tag_globals = {}
    cursor = vm.DATA_LO
    while cursor + 4 <= vm.DATA_HI:
        value = xbe.dword(cursor)
        if value in tags:
            tag_globals[cursor] = tags[value]
        cursor += 4
    return xbe, factory_of, descriptor_of, tags, tag_globals


def split_ident(text):
    """Operand text to (kind, payload): register, memory load or immediate."""
    text = text.strip()
    match = REG_OFF_RE.fullmatch(text)
    if match:
        return ("reg", (match.group(1), int(match.group(2), 16) if match.group(2) else None))
    match = re.fullmatch(r"0x([0-9A-Fa-f]+)", text)
    if match:
        return ("imm", int(match.group(1), 16))
    match = re.fullmatch(r"LO16\(([a-z]{2,3})\)", text)
    if match:
        return ("reg", (match.group(1), None))
    match = MEM_RE.fullmatch(text)
    if match:
        reg, off = match.group(1), match.group(2)
        return ("mem", (reg, int(off, 16) if off else 0))
    return ("other", text)


def show_base(key):
    """Register or class behind a field, for the evidence column."""
    if key.startswith("obj:"):
        return key[4:]
    return key


class Walker:
    """Abstract interpreter over one generated function body."""

    def __init__(self, facts):
        self.rows = facts["rows"]
        self.slot_owners = facts["slot_owners"]
        self.descriptor_of = facts["descriptor_of"]
        self.tags = facts["tags"]
        self.tag_globals = facts["tag_globals"]
        self.table_of = facts["table_of"]
        self.collect_calls = None

    # -- value helpers ---------------------------------------------------
    def owner_of(self, env, reg):
        value = env.get(reg)
        if not value:
            return None
        kind = value[0]
        if kind in ("obj", "tagobj"):
            return value[1]
        return None

    def base_key(self, env, reg, off):
        value = env.get(reg)
        if not value:
            return reg
        kind = value[0]
        if kind == "field":
            return value[3]
        if kind in ("obj", "tagobj"):
            return f"{kind}:{value[1]}"
        if kind == "vtable":
            return f"vtable:{value[1]}"
        return reg

    def class_of_value(self, value):
        """Class of a pointer value: an installed table or a proven type tag.

        A call result is never accepted: factories are only reached through the
        registry and constructors do not return the object they build.
        """
        if value and value[0] in ("obj", "tagobj"):
            return value[1]
        return None

    def class_from_constant(self, va):
        if va in self.descriptor_of:
            return self.descriptor_of[va], "descriptor"
        if va in self.tags:
            return self.tags[va], "tag"
        return None

    # -- recording -------------------------------------------------------
    def record(self, owner, offset, field_class, confidence, evidence, base=None):
        if not field_class:
            return
        age = self.age.get(base, 0) if base else 0
        if age and confidence == "high":
            confidence = "medium"
            word = "boundary" if age == 1 else "boundaries"
            evidence = f"{evidence} (value crossed {age} block {word})"
        key = (owner, offset, field_class)
        site = evidence.split(": ")[0]
        sites, more = {site}, []
        existing = self.rows.get(key)
        if existing:
            existing["sites"].add(site)
            if len(existing["more"]) < 3 and site.split(":")[0] not in existing["more"]:
                existing["more"].append(site.split(":")[0])
            better = CONFIDENCE_ORDER[confidence] > CONFIDENCE_ORDER[existing["confidence"]]
            if not better and "descriptor" in evidence and "descriptor" not in existing["evidence"]:
                better = CONFIDENCE_ORDER[confidence] == CONFIDENCE_ORDER[existing["confidence"]]
            if not better:
                return
            sites, more = existing["sites"], existing["more"]
        self.rows[key] = {
            "class": owner or "",
            "offset": offset,
            "field_class": field_class,
            "confidence": confidence,
            "evidence": evidence,
            "sites": sites,
            "more": more,
        }

    # -- main loop -------------------------------------------------------
    def walk(self, body, file_name, first_line, seeds):
        self.frame = {"esp", "ebp"}
        self.age = {}
        self.incoming = set()
        assigned = set()
        for line in body.splitlines():
            stripped = line.strip()
            for reg in re.findall(r"\b(e[a-z]{2})\b", stripped):
                if reg not in assigned:
                    self.incoming.add(reg)
            match = re.match(r"^([a-z]{2,3}) = ", stripped)
            if match:
                assigned.add(match.group(1))
        env = {}
        for reg, value in seeds.items():
            env[reg] = value
        labels = set(GOTO_RE.findall(body))
        for index, raw in enumerate(body.splitlines(), first_line):
            line = raw.strip()
            if not line:
                continue
            label = LABEL_RE.match(line)
            if label:
                if label.group(1) in labels:
                    for reg in list(env):
                        self.age[reg] = self.age.get(reg, 0) + 1
                        if self.age[reg] > MAX_AGE:
                            env.pop(reg, None)
                            self.age.pop(reg, None)
                continue

            site = f"{file_name}:{index}"
            for match in CMP_RE.finditer(line):
                self.on_compare(env, match.group(1), match.group(2), site)

            match = ICALL_RE.search(line)
            if match:
                self.on_icall(env, match.group(1), site)
                for reg in ("ecx", "edx"):
                    env.pop(reg, None)
                continue
            match = ITAIL_RE.search(line)
            if match:
                self.on_icall(env, match.group(1), site)
                continue

            store = STORE_RE.match(line)
            if store:
                target, value_text = store.group(1).strip(), store.group(2).strip()
                self.on_store(env, target, value_text, file_name, index)
                continue

            match = CALL_RE.search(line)
            if match:
                callee = int(match.group(1), 16)
                if self.collect_calls is not None:
                    for reg in CALLEE_SAVED:
                        value = env.get(reg)
                        if value and value[0] in ("obj", "tagobj"):
                            self.collect_calls.setdefault(callee, {}).setdefault(
                                reg, set()
                            ).add(value[1])
                for reg in SCRATCH:
                    env.pop(reg, None)
                env["eax"] = ("call", callee)
                self.age["eax"] = 0
                continue

            match = LOAD_RE.match(line)
            if match:
                reg, source = match.group(1), match.group(2).strip()
                env[reg] = self.on_load(env, source)
                self.age[reg] = 0
                continue
            match = IMM_RE.match(line)
            if match:
                env[match.group(1)] = ("const", int(match.group(2).rstrip("u"), 0))
                self.age[match.group(1)] = 0
                self.frame.discard(match.group(1))
                continue
            match = MOVE_RE.match(line)
            if match:
                env[match.group(1)] = env.get(match.group(2))
                self.age[match.group(1)] = self.age.get(match.group(2), 0)
                if match.group(2) in self.frame:
                    self.frame.add(match.group(1))
                else:
                    self.frame.discard(match.group(1))
                continue
            if line.startswith(("PUSH32(esp,", "SET_LO8(", "SET_LO16(", "MEMF(", "MEM8(", "MEM16(")):
                continue
        return env

    def on_load(self, env, source):
        match = REG_OFF_RE.fullmatch(source)
        if match:
            reg, off = match.group(1), match.group(2)
            if off is None:
                value = env.get(reg)
                if value and value[0] in ("obj", "tagobj", "field"):
                    return ("vtable", value)
                return None
            if reg in self.frame:
                return ("stack", None)
            owner = self.owner_of(env, reg)
            key = self.base_key(env, reg, int(off, 16))
            return ("field", owner, int(off, 16), key)
        match = re.fullmatch(r"0x([0-9A-Fa-f]+)", source)
        if match:
            va = int(match.group(1), 16)
            if va in self.tag_globals:
                return ("tagconst", self.tag_globals[va], "global")
            found = self.class_from_constant(va)
            if found:
                return ("tagconst", found[0], found[1])
            if va in self.table_of:
                return ("table", self.table_of[va])
            return ("const", va)
        return None

    def on_icall(self, env, target, site):
        # target is the inside of ``MEM32(...)``: either a vtable register
        # (slot 0) or ``reg + slot``.
        match = REG_OFF_RE.fullmatch(target.strip())
        if not match:
            return
        reg, off = match.group(1), match.group(2)
        value = env.get(reg)
        if not value or value[0] != "vtable":
            return
        base = value[1]
        slot = int(off, 16) if off else 0
        if slot == 0:
            env["eax"] = ("desc", base)
            self.age["eax"] = 0
            return
        if base[0] == "field" and base[1]:
            owners = self.slot_owners.get(slot)
            if owners and len(owners) == 1:
                only = next(iter(owners))
                self.record(
                    base[1],
                    base[2],
                    only,
                    "medium",
                    f"{site}: dispatch at +0x{slot:X} through [{show_base(base[3])}+0x{base[2]:X}]; "
                    f"that slot offset exists only on {only} in known_vtables.csv",
                    base=base[3],
                )

    def on_store(self, env, target, value_text, file_name, index):
        target_info = split_ident(target)
        if target_info[0] == "imm":
            # A global or absolute store; a table install into a global is not a
            # field fact, but keep it out of register tracking.
            return
        if target_info[0] != "reg":
            return
        reg, off = target_info[1]
        if off is None:
            off = 0

        value = self.value_of(env, value_text)
        if off == 0:
            if value and value[0] == "const" and value[1] in self.table_of:
                env[reg] = ("obj", self.table_of[value[1]])
            elif value and value[0] == "table":
                env[reg] = ("obj", value[1])
            else:
                env.pop(reg, None)
            return

        if reg in self.frame:
            return
        owner = self.owner_of(env, reg)
        field_class = self.class_of_value(value)
        if owner and field_class:
            evidence = (
                f"{file_name}:{index}: MEM32({reg} + 0x{off:X}) = {value_text} "
                f"({field_class} object) on the {owner} object"
            )
            self.record(owner, off, field_class, "high", evidence, base=reg)

    def value_of(self, env, text):
        """Value of a store's right-hand side: a register copy or a constant."""
        text = text.strip()
        if text in env:
            return env[text]
        if split_ident(text)[0] == "imm":
            return self.on_load(env, text)
        return None

    def on_compare(self, env, left, right, site):
        a = self.operand_value(env, left)
        b = self.operand_value(env, right)
        if not a or not b:
            return
        for one, other in ((a, b), (b, a)):
            if one[0] == "objectfirst" and other[0] == "identity":
                base = one[1]
                if base and base[0] in ("obj", "tagobj") and other[2] != "descriptor":
                    env[one[2]] = ("tagobj", other[1])
                    continue
                if base and base[0] == "desc":
                    base = base[1]
                if not base or base[0] != "field":
                    continue
                if not base[1] and base[3] not in self.incoming:
                    continue
                klass, mechanism = other[1], other[2]
                confidence = "high"
                self.record(
                    base[1],
                    base[2],
                    klass,
                    confidence,
                    f"{site}: slot 0 of [{show_base(base[3])}+0x{base[2]:X}] compared against "
                    f"{mechanism} {klass}"
                    + ("" if base[1] else " (owner not established)"),
                    base=base[3],
                )
            if one[0] == "descriptor" and other[0] == "identity":
                base = one[1]
                if base and base[0] == "desc":
                    base = base[1]
                if not base or base[0] != "field":
                    continue
                if not base[1] and base[3] not in self.incoming:
                    continue
                klass, mechanism = other[1], other[2]
                self.record(
                    base[1],
                    base[2],
                    klass,
                    "high",
                    f"{site}: slot 0 of [{show_base(base[3])}+0x{base[2]:X}] returns "
                    f"{mechanism} {klass}"
                    + ("" if base[1] else " (owner not established)"),
                    base=base[3],
                )

    def operand_value(self, env, text):
        kind, payload = split_ident(text)
        if kind == "reg":
            reg, off = payload
            value = env.get(reg)
            if off is None:
                if value and value[0] == "desc":
                    return ("descriptor", value[1])
                if value and value[0] in ("tagconst",):
                    return ("identity", value[1], value[2])
                return None
            # MEM32(reg + off)
            if reg in ("esp", "ebp") and off >= 0:
                return None
            return None
        if kind == "mem":
            reg, off = payload
            if reg in ("esp", "ebp"):
                return None
            value = env.get(reg)
            if not value:
                return None
            if off:
                return None
            if value[0] in ("field", "obj", "tagobj", "vtable", "desc"):
                return ("objectfirst", value, reg)
            return None
        if kind == "imm":
            if payload in self.tags:
                return ("identity", self.tags[payload], "tag")
            if payload in self.descriptor_of:
                return ("identity", self.descriptor_of[payload], "descriptor")
            return None
        return None


def scan(facts, seeds_by_function):
    """Walk every generated function, recording field facts."""
    for path in sorted(GEN.glob("recomp_*.c")):
        text = path.read_text(errors="ignore")
        matches = list(FUNC_RE.finditer(text))
        for index, match in enumerate(matches):
            orig = ORIG_RE.search(match.group(1))
            if not orig:
                continue
            start = int(orig.group(1), 16)
            end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
            body = text[match.end() : end]
            line = text.count("\n", 0, match.start()) + 1
            walker = Walker(facts)
            walker.walk(
                body, str(path.relative_to(ROOT)), line + 10, seeds_by_function.get(start, {})
            )


def collect_hints(facts, functions):
    """Class of the callee-saved registers a caller hands to a direct call."""
    hints = {}
    for start, function in functions.items():
        walker = Walker(facts)
        walker.collect_calls = hints
        walker.walk(function["body"], function["file"], function["line"] + 10, {})
    seeds = {}
    for callee, regs in hints.items():
        entry = {}
        for reg, names in regs.items():
            if len(names) == 1:
                entry[reg] = ("tagobj", next(iter(names)))
        if entry:
            seeds[callee] = entry
    return seeds


def load_functions():
    functions = {}
    for path in sorted(GEN.glob("recomp_*.c")):
        text = path.read_text(errors="ignore")
        matches = list(FUNC_RE.finditer(text))
        for index, match in enumerate(matches):
            orig = ORIG_RE.search(match.group(1))
            if not orig:
                continue
            end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
            cc = re.search(r"CC: (\w+)", match.group(1))
            functions[int(orig.group(1), 16)] = {
                "body": text[match.end() : end],
                "file": str(path.relative_to(ROOT)),
                "line": text.count("\n", 0, match.start()) + 1,
                "cc": cc.group(1) if cc else "",
            }
    return functions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=OUT)
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()

    classes, table_functions = load_classes()
    _xbe, factory_of, descriptor_of, tags, tag_globals = load_image_maps(classes)
    table_of = {
        entry["table"]: name for name, entry in classes.items() if entry["table"]
    }
    slot_owners = {}
    for name, entry in classes.items():
        for offset in entry["slots"]:
            slot_owners.setdefault(offset, set()).add(name)

    facts = {
        "rows": {},
        "slot_owners": slot_owners,
        "descriptor_of": descriptor_of,
        "tags": tags,
        "tag_globals": tag_globals,
        "table_of": table_of,
    }
    functions = load_functions()
    seeds = {}
    for va, names in table_functions.items():
        if len(names) != 1 or va not in functions:
            continue
        body = functions[va]["body"]
        first = re.search(r"\becx\b", body)
        if first is None:
            continue
        follower = body[first.end() : first.end() + 3]
        if follower.startswith(" ="):  # ecx written before it is read
            continue
        seeds[va] = {"ecx": ("obj", next(iter(names)))}
    scan(facts, seeds)
    hint_seeds = collect_hints(facts, functions)
    for va, registers in hint_seeds.items():
        entry = seeds.setdefault(va, {})
        for reg, value in registers.items():
            entry.setdefault(reg, value)
    scan(facts, seeds)

    rows = sorted(
        facts["rows"].values(),
        key=lambda row: (row["class"], row["offset"], row["field_class"]),
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(["class", "field_offset", "field_class", "confidence", "evidence"])
        for row in rows:
            evidence = row["evidence"]
            count = len(row["sites"])
            if count > 1:
                extra = ", ".join(row["more"])
                evidence = f"{evidence} (+{count - 1} more sites"
                evidence += f" in {extra})" if extra else ")"
            writer.writerow(
                [
                    row["class"],
                    f"+0x{row['offset']:X}",
                    row["field_class"],
                    row["confidence"],
                    evidence,
                ]
            )

    if args.report:
        owners = {row["class"] for row in rows if row["class"]}
        field_classes = {row["field_class"] for row in rows}
        by_conf = {}
        for row in rows:
            by_conf[row["confidence"]] = by_conf.get(row["confidence"], 0) + 1
        print(f"classes in table: {len(classes)}")
        print(f"tag names: {len(tags)} names, {len(tag_globals)} tag globals")
        print(f"factory calls mapped: {len(factory_of)}")
        print(f"rows: {len(rows)} ({by_conf})")
        print(f"owner classes: {len(owners)}; field classes: {len(field_classes)}")
        print(f"seed functions: {len(seeds)} ({len(hint_seeds)} from callers)")
        print(f"unnamed owners: {sum(1 for row in rows if not row['class'])}")
        print(f"wrote {args.out}")
    else:
        print(f"{len(rows)} field rows written to {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
