#!/usr/bin/env python3
"""Static drift audit: dead code, duplicate logic and boundary leaks.

Report only. Writes AUDIT_DRIFT.md and never edits a source file.

Usage:
    python3 scripts/audit_drift.py                    # write AUDIT_DRIFT.md
    python3 scripts/audit_drift.py --json out.json    # also dump raw findings
    python3 scripts/audit_drift.py --skip-generated   # do not scan src/recomp/gen
    python3 scripts/audit_drift.py --probe nv2a_hook_init,xbox_DirectSoundCreate
                                                      # where is this name used?

Method (static only - no build, no execution):
  * symbols come from gen_repo_map.build_index(), so this audit and REPO_MAP.md
    cannot disagree about what a file exports;
  * references are counted on comment/string-stripped C text and on the Python
    AST; generated guest C is scanned for references and includes, never parsed;
  * duplicates are exact token-sequence hashes plus 5-gram Jaccard similarity;
  * boundary leaks come from the subsystem table and dependency rules below,
    which are the same ownership rules written into AGENTS.md.

Every finding is evidence, not a verdict. Platform-conditional code, code reached
only through a string table, and code used by an out-of-tree consumer can all
look dead here; the report says so and lists what it could not verify.
"""

from __future__ import annotations

import argparse
import ast
import hashlib
import json
import os
import re
import sys
from collections import Counter, defaultdict
from itertools import combinations
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_repo_map as gmap  # noqa: E402

REPO_ROOT = gmap.REPO_ROOT
DEFAULT_OUT = REPO_ROOT / "AUDIT_DRIFT.md"
LLM_NOTES = REPO_ROOT / "scripts" / "audit_llm_notes.md"

IDENT_RE = re.compile(r"[A-Za-z_]\w*")
TOKEN_RE = re.compile(r"[A-Za-z_]\w*|\d+|==|!=|<=|>=|&&|\|\||->|\+\+|--|.", re.S)
INCLUDE_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"]+)[>"]', re.M)
SRC_TOKEN_RE = re.compile(r"[\w./+-]+\.(?:c|cc|cpp|cxx|m|mm)\b")
PLATFORM_RE = re.compile(r"WIN32|APPLE|MSVC|MINGW|UNIX|LINUX|DARWIN", re.I)
DEFINE_RE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)\(([^)]*)\)", re.M)
PASTE_RE = re.compile(r"([A-Za-z_]\w*)\s*##\s*([A-Za-z_]\w*)")

MIN_BODY_TOKENS = 12      # smallest body considered for exact duplicates
MIN_DUP_TOKENS = 40       # smallest body considered for near-duplicate pairs
DUP_THRESHOLD = 0.85
FILE_DUP_THRESHOLD = 0.80
MIN_FILE_TOKENS = 200

# --------------------------------------------------------------------------
# subsystem model (mirrors the Module Ownership table in AGENTS.md)
# --------------------------------------------------------------------------

TOOLKIT_SUBDIR = {
    "platform": "toolkit-platform",
    "kernel": "toolkit-kernel",
    "nv2a": "toolkit-gfx",
    "d3d": "toolkit-gfx",
    "video": "toolkit-gfx",
    "apu": "toolkit-audio",
    "audio": "toolkit-audio",
    "input": "toolkit-input",
    "usb": "toolkit-usb",
}

NAME_PREFIX_SUBSYSTEM = (
    ("nv2a_", "toolkit-gfx"),
    ("d3d8_", "toolkit-gfx"),
    ("fb_present", "toolkit-gfx"),
    ("gpu_present", "toolkit-gfx"),
    ("video_", "toolkit-gfx"),
    ("apu_", "toolkit-audio"),
    ("dsound_", "toolkit-audio"),
    ("wma_", "toolkit-audio"),
    ("kernel_", "toolkit-kernel"),
    ("xbox_memory", "toolkit-kernel"),
    ("guest_vmem", "toolkit-kernel"),
    ("input_", "toolkit-input"),
    ("keyboard_", "toolkit-input"),
    ("mkb_", "toolkit-input"),
    ("xinput_", "toolkit-input"),
    ("ohci", "toolkit-usb"),
    ("usb_", "toolkit-usb"),
    ("host_time", "toolkit-platform"),
    ("win32_compat", "toolkit-platform"),
    ("mmio_decode", "toolkit-platform"),
    ("recomp_exit_hook", "toolkit-platform"),
)

ANY_TOOLKIT = {
    "toolkit-platform", "toolkit-kernel", "toolkit-gfx", "toolkit-audio",
    "toolkit-input", "toolkit-usb", "toolkit-api", "toolkit-other",
}

# Which subsystems a subsystem may call into. Anything else is a leak.
ALLOWED = {
    "toolkit-platform": set(),
    "toolkit-api": set(),
    # kernel <-> apu/usb is a documented link cycle (kernel/CMakeLists.txt).
    "toolkit-kernel": {"toolkit-platform", "toolkit-audio", "toolkit-usb", "toolkit-api"},
    "toolkit-gfx": {"toolkit-platform", "toolkit-kernel", "toolkit-api", "toolkit-gfx"},
    "toolkit-audio": {"toolkit-platform", "toolkit-kernel", "toolkit-audio", "toolkit-api"},
    "toolkit-input": {"toolkit-platform", "toolkit-kernel", "toolkit-input", "toolkit-api"},
    "toolkit-usb": {"toolkit-platform", "toolkit-kernel", "toolkit-usb", "toolkit-api"},
    "toolkit-other": ANY_TOOLKIT,
    # main.c is the composition root, so game-runtime may call the game modules.
    # render <-> ui stays a leak in both directions, and so does render -> probe:
    # the guest scene-stamp format currently lives in a renderer header.
    "game-runtime": ANY_TOOLKIT | {"game-render", "game-ui", "game-probe"},
    "game-render": ANY_TOOLKIT,
    "game-ui": ANY_TOOLKIT | {"game-probe"},
    "game-probe": ANY_TOOLKIT | {"game-runtime", "game-ui", "game-render"},
    "tooling": set(),
    "test": ANY_TOOLKIT | {"game-runtime", "game-render", "game-ui", "game-probe", "tooling"},
    "template": ANY_TOOLKIT,
    "other": ANY_TOOLKIT,
}

PRIVATE_HEADER_RE = re.compile(r"(^|_)(internal|swizzle|state|regs|shim)\.h$")

# Names too generic to attribute a cross-file reference to: they are locals,
# parameters and table labels far more often than the one definition.
GENERIC_NAMES = {
    "main", "check", "run", "line", "name", "names", "src", "hdr", "key", "keys",
    "status", "find", "compile", "load", "parse", "test", "init", "open", "close",
    "read", "write", "free", "alloc", "copy", "reset", "update", "count", "size",
    "data", "value", "values", "index", "table", "state", "info", "error", "result",
    "buffer", "format", "version", "config", "options", "args", "path", "file",
    "dir", "list", "map", "set", "get", "put", "add", "remove", "create", "destroy",
    "start", "stop", "enable", "disable", "window", "source", "target", "label",
    "match", "note", "px", "rd", "wr", "sig", "ins", "which", "inputs", "outputs",
    "capture", "raw_value", "section", "stack", "frame", "addr", "offset", "length",
    "width", "height", "depth", "color", "mask", "flags", "mode", "type", "out",
    "tmp", "buf", "ptr", "len", "num", "idx", "pos", "end", "begin", "next", "prev",
}

TEST_FILE_RE = re.compile(
    r"(^|/)(test_[^/]*\.py|[^/]*_test\.py|conftest\.py|test_main\.[cm]+|"
    r"[^/]*_test\.[cm]+|cpp_smoke\.cpp)$"
)


THIRD_PARTY_RE = re.compile(
    r"^(SDL_|GL_|EGL_|MTL|mtl|CF[A-Z]|NS[A-Z]|CG[A-Z]|CA[A-Z]|pthread_|"
    r"gl[A-Z]|egl[A-Z]|vk[A-Z]|D3D1[01]_|X11|__)"
)


def distinctive(name: str) -> bool:
    """True when a name is specific enough to attribute a reference to it."""
    if name in GENERIC_NAMES or len(name) < 6:
        return False
    return "_" in name or name.startswith(("xbox", "nv2a", "efbb", "recomp", "d3d8", "apu"))


def is_test_module(path: str) -> bool:
    if path.startswith(("tests/", "xboxrecomp/tests/")):
        return True
    return bool(TEST_FILE_RE.search(path))


def subsystem(path: str) -> str:
    if path.startswith("xboxrecomp/src/"):
        parts = path.split("/")
        return TOOLKIT_SUBDIR.get(parts[2] if len(parts) > 2 else "", "toolkit-other")
    if path.startswith("xboxrecomp/include/"):
        return "toolkit-api"
    if path.startswith(("xboxrecomp/tools/", "tools/")):
        return "tooling"
    if path.startswith(("xboxrecomp/tests/", "tests/")):
        return "test"
    if path.startswith("xboxrecomp/templates/"):
        return "template"
    if path.startswith("src/"):
        name = path.rsplit("/", 1)[-1]
        if name.startswith(("nv2a_", "metal_present")):
            return "game-render"
        if name.startswith(("warp_hotkeys", "recomp_ui")):
            return "game-ui"
        if name.startswith("warp_probe"):
            return "game-probe"
        return "game-runtime"
    return "other"


def expected_subsystem(path: str) -> str | None:
    if not path.startswith("xboxrecomp/src/"):
        return None
    name = path.rsplit("/", 1)[-1]
    for prefix, sub in NAME_PREFIX_SUBSYSTEM:
        if name.startswith(prefix):
            return sub
    return None


def module_keys(path: str) -> set[str]:
    noext = path[:-3] if path.endswith(".py") else path
    keys = {noext.replace("/", "."), noext.split("/")[-1]}
    if noext.endswith("/__init__"):
        pkg = noext[: -len("/__init__")]
        keys.add(pkg.replace("/", "."))
        keys.add(pkg.split("/")[-1])
    return keys


def lang_of(path: str) -> str:
    return "py" if path.endswith(".py") else "c"


# --------------------------------------------------------------------------
# reference scanning
# --------------------------------------------------------------------------

def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def scan_c_refs(path: str, code: str, defined: set[str], def_lines: set[int],
                occ: dict, first_line: dict) -> None:
    for i, line in enumerate(code.split("\n"), 1):
        if i in def_lines:
            continue
        for tok in IDENT_RE.findall(line):
            if tok in defined:
                occ[tok][path] += 1
                key = (path, tok)
                if key not in first_line:
                    first_line[key] = i


def scan_py_refs(path: str, tree: ast.AST, defined: set[str], def_lines: set[int],
                 occ: dict, occ_attr: dict, first_line: dict) -> None:
    """Count name uses. Bare names stay in `occ`; attribute and import-alias
    uses also land in `occ_attr`, which is what cross-module edges trust."""

    def record(name: str, lineno: int, attr: bool) -> None:
        if name in defined and lineno not in def_lines:
            occ[name][path] += 1
            if attr:
                occ_attr[name][path] += 1
            key = (path, name)
            if key not in first_line:
                first_line[key] = lineno

    for node in ast.walk(tree):
        if isinstance(node, ast.Name):
            record(node.id, node.lineno, False)
        elif isinstance(node, ast.Attribute):
            record(node.attr, node.lineno, True)
        elif isinstance(node, ast.alias):
            record((node.asname or node.name).split(".")[0], node.lineno, True)


def scan_generated(root: Path, defined: set[str], occ: dict, gen_includes: set[str]) -> int:
    """Count references from generated guest C without parsing it."""
    total = 0
    targets = sorted((root / "src/recomp/gen").glob("*.c"))
    extra = root / "src/recomp_missing_entries.c"
    if extra.is_file():
        targets.append(extra)
    build_dir = root / "build"
    if build_dir.is_dir():
        # The CMake-patched present-queue, XPP and PFB chunks are written here
        # and are the files that actually get compiled; they call back into the
        # hand-written runtime, so a symbol they use is not dead.
        targets.extend(sorted(build_dir.glob("*.c")))
    for p in targets:
        text = read_text(p)
        rel = p.relative_to(root).as_posix()
        for m in INCLUDE_RE.finditer(text):
            gen_includes.add(m.group(2))
        counts = Counter(tok for tok in IDENT_RE.findall(text) if tok in defined)
        for tok, n in counts.items():
            occ[tok][rel] += n
        total += 1
    return total


# --------------------------------------------------------------------------
# duplicate detection
# --------------------------------------------------------------------------

def tokens_of(text: str) -> list[str]:
    return TOKEN_RE.findall(text)


def stable_hash(tokens: list[str]) -> int:
    """64-bit digest that does not change with PYTHONHASHSEED.

    The report must be byte-identical between runs, so nothing that reaches it
    may depend on Python's per-process string hashing.
    """
    return int.from_bytes(
        hashlib.blake2b("\x1f".join(tokens).encode(), digest_size=8).digest(), "big")


def shingles(tokens: list[str], k: int = 5) -> frozenset:
    if len(tokens) < k:
        return frozenset()
    return frozenset(stable_hash(tokens[i : i + k])
                     for i in range(len(tokens) - k + 1))


def similar_pairs(items: dict, threshold: float, min_tokens: int) -> list[tuple]:
    """items: id -> (tokens, meta). Returns [(score, id_a, id_b)] above threshold."""
    shing = {fid: shingles(toks) for fid, (toks, _) in items.items()
             if len(toks) >= min_tokens}
    index: dict = defaultdict(list)
    for fid, sh in shing.items():
        for s in sh:
            index[s].append(fid)
    shared: Counter = Counter()
    for fids in index.values():
        if len(fids) > 40:  # boilerplate shingle, not evidence
            continue
        for a, b in combinations(sorted(fids), 2):
            shared[(a, b)] += 1
    out = []
    for (a, b), n in shared.items():
        union = len(shing[a]) + len(shing[b]) - n
        if union > 0 and n / union >= threshold:
            out.append((n / union, a, b))
    out.sort(reverse=True)
    return out


# --------------------------------------------------------------------------
# audit
# --------------------------------------------------------------------------

def run_audit(skip_generated: bool = False, probe: list[str] | None = None) -> dict:
    index = gmap.build_index()
    files = gmap.index_to_files(index)

    defs: dict[str, list] = defaultdict(list)     # name -> [(path, kind, line, static)]
    def_lines: dict[str, set] = defaultdict(set)  # path -> {line}
    for f in files:
        for s in f.symbols:
            defs[s.name].append((f.path, s.kind, s.line, s.static))
            def_lines[f.path].add(s.line)
    defined = set(defs)

    occ: dict[str, dict[str, int]] = defaultdict(lambda: defaultdict(int))
    occ_attr: dict[str, dict[str, int]] = defaultdict(lambda: defaultdict(int))
    first_line: dict[tuple, int] = {}
    raw_text: dict[str, str] = {}
    py_trees: dict[str, ast.AST] = {}
    alias_map: dict[tuple, str] = {}
    str_constants: set[str] = set()
    imports_map: dict[str, set] = {}

    for f in files:
        p = REPO_ROOT / f.path
        if f.lang == "c":
            text = read_text(p)
            raw_text[f.path] = text
            scan_c_refs(f.path, gmap.blank_noncode(text), defined, def_lines[f.path],
                        occ, first_line)
        elif f.lang == "py":
            text = read_text(p)
            raw_text[f.path] = text
            try:
                tree = ast.parse(text)
            except SyntaxError:
                continue
            py_trees[f.path] = tree
            imports_map[f.path] = set(f.imports)
            for node in ast.walk(tree):
                if isinstance(node, ast.ImportFrom) and node.module:
                    for alias in node.names:
                        alias_map[(f.path, alias.asname or alias.name)] = node.module
                elif isinstance(node, ast.Constant) and isinstance(node.value, str):
                    str_constants.add(node.value)
            scan_py_refs(f.path, tree, defined, def_lines[f.path], occ, occ_attr,
                         first_line)

    gen_files = 0
    gen_includes: set[str] = set()
    if not skip_generated:
        gen_files = scan_generated(REPO_ROOT, defined, occ, gen_includes)

    probes = {}
    for name in probe or []:
        probes[name] = {
            "defs": [f"{p}:{line} ({kind}{', static' if static else ''})"
                     for p, kind, line, static in defs.get(name, [])],
            "refs": dict(sorted(occ.get(name, {}).items())),
        }

    # ---- 1. dead / orphaned code --------------------------------------
    def uses_of(name: str, home: str, static: bool) -> int:
        total = 0
        header_static = static and home.endswith((".h", ".hpp", ".hh"))
        for path, n in occ.get(name, {}).items():
            # A static in a .c is file-local; a static inline in a header is
            # visible to every file that includes it, so count those tree-wide.
            if static and path != home and not header_static:
                continue
            total += n
        return total

    def string_only_reference(name: str, home: str) -> list[str]:
        """Other files whose raw text mentions `name` but whose code does not."""
        hits = []
        for path, text in raw_text.items():
            if path == home or occ.get(name, {}).get(path):
                continue
            if re.search(r"\b" + re.escape(name) + r"\b", text):
                hits.append(path)
        return hits

    # ---- macro token pasting ------------------------------------------
    # A dispatch table built with `LNAME##_read` references `pmc_read` without the
    # name ever appearing in the source, so a name scan cannot prove such a
    # symbol dead. Collect the shapes an invoked macro can paste and park
    # matching symbols in their own bucket instead of calling them dead.
    code_texts = {
        path: gmap.blank_comments(text)
        for path, text in raw_text.items()
        if path.endswith((".c", ".h", ".cc", ".cpp", ".hpp", ".hh", ".m", ".mm"))
    }
    paste_macros = []
    for code in code_texts.values():
        for m in DEFINE_RE.finditer(code):
            params = {p.split("=")[0].strip() for p in m.group(2).split(",") if p.strip()}
            end = m.end()
            while True:
                nl = code.find("\n", end)
                if nl < 0:
                    end = len(code)
                    break
                if code[end:nl].rstrip().endswith("\\"):
                    end = nl + 1
                    continue
                end = nl
                break
            body = code[m.end() : end]
            if "##" in body:
                paste_macros.append((m.group(1), params, body))

    invoked = set()
    for name, _params, _body in paste_macros:
        pat = re.compile(r"\b" + re.escape(name) + r"\s*\(")
        if sum(len(pat.findall(code)) for code in code_texts.values()) >= 2:
            invoked.add(name)

    paste_prefixes, paste_suffixes, paste_exact = set(), set(), set()
    for name, params, body in paste_macros:
        if name not in invoked:
            continue
        for pm in PASTE_RE.finditer(body):
            left, right = pm.group(1), pm.group(2)
            if left in params and right in params:
                continue  # could paste any name; too broad to act on
            if left in params:
                if len(right) >= 2:
                    paste_suffixes.add(right)
            elif right in params:
                if len(left) >= 2:
                    paste_prefixes.add(left)
            else:
                paste_exact.add(left + right)

    def macro_reachable(name: str) -> bool:
        return (name in paste_exact
                or any(name.endswith(s) for s in paste_suffixes)
                or any(name.startswith(p) for p in paste_prefixes))

    dead_exports, dead_statics, weak_exports, unresolvable = [], [], [], []
    for name, entries in defs.items():
        if name in ("main", "WinMain", "wWinMain"):
            continue
        for path, kind, line, static in entries:
            if kind not in ("func", "global", "method"):
                continue
            if uses_of(name, path, static) > 0:
                continue
            if macro_reachable(name):
                unresolvable.append({"name": name, "path": path, "line": line,
                                     "kind": kind, "static": static})
                continue
            entry = {"name": name, "path": path, "line": line, "kind": kind,
                     "static": static, "string_refs": string_only_reference(name, path)}
            if entry["string_refs"]:
                weak_exports.append(entry)
            elif static:
                dead_statics.append(entry)
            else:
                dead_exports.append(entry)
    for bucket in (dead_exports, dead_statics, weak_exports, unresolvable):
        bucket.sort(key=lambda e: (e["path"], e["line"], e["name"]))

    test_only = []
    for name, entries in defs.items():
        if name in ("main", "WinMain", "wWinMain"):
            continue
        refs = occ.get(name, {})
        if not refs or not all(is_test_module(p) for p in refs) or macro_reachable(name):
            continue
        for path, kind, line, static in entries:
            if kind == "func" and not static and not is_test_module(path):
                test_only.append({"name": name, "path": path, "line": line,
                                  "refs": sorted(refs)})
    test_only.sort(key=lambda e: (e["path"], e["line"], e["name"]))

    # headers never included
    headers = {f.path for f in files if f.lang == "c" and f.path.endswith((".h", ".hpp", ".hh"))}
    by_basename: dict[str, list[str]] = defaultdict(list)
    for h in sorted(headers):
        by_basename[h.rsplit("/", 1)[-1]].append(h)
    included: set[str] = set()
    include_sites: dict[str, list] = defaultdict(list)
    for f in files:
        if f.lang != "c":
            continue
        text = raw_text.get(f.path) or read_text(REPO_ROOT / f.path)
        for m in INCLUDE_RE.finditer(gmap.blank_comments(text)):
            for cand in by_basename.get(m.group(2).rsplit("/", 1)[-1], []):
                included.add(cand)
                include_sites[cand].append((f.path, text.count("\n", 0, m.start()) + 1))
    for inc in sorted(gen_includes):
        for cand in by_basename.get(inc.rsplit("/", 1)[-1], []):
            included.add(cand)
            include_sites[cand].append(("src/recomp/gen (generated)", 0))
    unused_headers = sorted(h for h in headers if h not in included)

    # build wiring: resolve source tokens against each build file's directory
    build_files: list[tuple[str, str]] = []
    for f in files:
        if f.lang == "build":
            build_files.append((f.path, read_text(REPO_ROOT / f.path)))
    root_cmake = REPO_ROOT / "CMakeLists.txt"
    if root_cmake.is_file():
        build_files.append(("CMakeLists.txt", read_text(root_cmake)))

    source_paths = {f.path for f in files
                    if f.lang == "c" and not f.path.endswith((".h", ".hpp", ".hh"))}
    basename_count = Counter(p.rsplit("/", 1)[-1] for p in source_paths)
    wired: dict[str, str] = {}
    conditional: dict[str, str] = {}
    for bpath, text in build_files:
        bdir = bpath.rsplit("/", 1)[0] if "/" in bpath else "."
        stack: list[str] = []
        for line in text.split("\n"):
            stripped = line.strip()
            low = stripped.lower()
            if low.startswith("if(") or low.startswith("if ("):
                stack.append(stripped)
            elif low.startswith("else"):
                if stack:
                    stack[-1] = stripped
            elif low.startswith("endif"):
                if stack:
                    stack.pop()
            for tok in SRC_TOKEN_RE.findall(line):
                cands = []
                if "/" in tok:
                    for base in (bdir, ".", "xboxrecomp", "xboxrecomp/src"):
                        cand = os.path.normpath(f"{base}/{tok}").replace(os.sep, "/")
                        if cand in source_paths:
                            cands.append(cand)
                else:
                    cand = os.path.normpath(f"{bdir}/{tok}").replace(os.sep, "/")
                    if cand in source_paths:
                        cands.append(cand)
                    elif basename_count[tok] == 1:
                        cands.append(next(p for p in source_paths if p.endswith("/" + tok)))
                for cand in cands:
                    wired.setdefault(cand, bpath)
                    cond = " ".join(stack)
                    if PLATFORM_RE.search(cond):
                        conditional.setdefault(cand, (bpath, cond[:70]))
    unwired = [{"path": p, "template": p.startswith("xboxrecomp/templates/")}
               for p in sorted(source_paths) if p not in wired]
    conditional_sources = [{"path": p, "build": b, "cond": c}
                           for p, (b, c) in sorted(conditional.items())]

    # python: unreferenced public names and orphan modules
    py_dead, py_collision = [], []
    for f in files:
        if f.lang != "py" or is_test_module(f.path):
            continue
        for s in f.symbols:
            if s.kind not in ("pyfunc", "pyclass") or s.static or s.name == "main":
                continue
            merged: dict[str, int] = dict(occ.get(s.name, {}))
            for other, n in occ_attr.get(s.name, {}).items():
                merged[other] = merged.get(other, 0) + n
            plausible = collision = 0
            for other, n in merged.items():
                if other == f.path:
                    plausible += n
                elif imports_map.get(other, set()) & module_keys(f.path):
                    plausible += n
                elif alias_map.get((other, s.name)):
                    mod = alias_map[(other, s.name)]
                    if any(k == mod or k.endswith("." + mod) or mod.endswith("." + k)
                           or k.split(".")[-1] == mod.split(".")[-1]
                           for k in module_keys(f.path)):
                        plausible += n
                    else:
                        collision += n
                else:
                    collision += n
            if plausible == 0:
                entry = {"name": s.name, "path": f.path, "line": s.line,
                         "kind": s.kind, "collisions": collision}
                (py_collision if collision else py_dead).append(entry)
    py_dead.sort(key=lambda e: (e["path"], e["line"], e["name"]))
    py_collision.sort(key=lambda e: (e["path"], e["line"], e["name"]))

    imported_modules: set[str] = set()
    for mods in imports_map.values():
        imported_modules |= mods
    for (_path, alias), mod in alias_map.items():
        imported_modules.add(mod)
        imported_modules.add(alias)
    script_text = "\n".join(t for _, t in build_files)
    for f in files:
        if f.lang in ("build", "other"):
            script_text += "\n" + read_text(REPO_ROOT / f.path)
    py_modules = []
    for f in files:
        if f.lang != "py" or is_test_module(f.path):
            continue
        if module_keys(f.path) & imported_modules:
            continue
        base = f.path.rsplit("/", 1)[-1]
        if base == "__init__.py":
            continue  # package marker, imported implicitly
        stem = base[:-3]
        py_modules.append({
            "path": f.path,
            "main_guard": f.has_main_guard,
            "invoked_by_path": base in script_text or f.path in script_text,
            "mentioned": base in str_constants or stem in str_constants,
        })

    # ---- 2. duplicate logic -------------------------------------------
    bodies: dict = {}
    for f in files:
        if f.lang != "c":
            continue
        text = raw_text.get(f.path)
        if text is None:
            continue
        code = gmap.blank_noncode(text)
        offsets = [0]
        for line in code.split("\n"):
            offsets.append(offsets[-1] + len(line) + 1)
        for s in f.symbols:
            if s.kind != "func":
                continue
            start = offsets[min(s.line - 1, len(offsets) - 1)]
            brace = code.find("{", start)
            if brace < 0:
                continue
            end = gmap._match_brace(code, brace, limit=400000)
            if end < 0:
                continue
            toks = tokens_of(code[brace + 1 : end])
            if len(toks) < MIN_BODY_TOKENS:
                continue
            bodies[f"{f.path}:{s.line}:{s.name}"] = (
                toks, {"path": f.path, "line": s.line, "name": s.name,
                       "static": s.static, "lang": "c"})
    for path, tree in py_trees.items():
        for node in ast.walk(tree):
            if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
                continue
            try:
                src = ast.unparse(node)
            except Exception:
                continue
            toks = tokens_of(src)
            if len(toks) < MIN_BODY_TOKENS:
                continue
            bodies[f"{path}:{node.lineno}:{node.name}"] = (
                toks, {"path": path, "line": node.lineno, "name": node.name,
                       "static": node.name.startswith("_"), "lang": "py"})

    exact: dict = defaultdict(list)
    for fid, (toks, _) in bodies.items():
        exact[stable_hash(toks)].append(fid)
    order = {"cross-file": 0, "same-file": 1, "tests": 2}
    exact_groups = []
    for fids in exact.values():
        if len(fids) < 2:
            continue
        metas = [bodies[fid][1] for fid in fids]
        paths = {m["path"] for m in metas}
        kind = ("tests" if all(is_test_module(p) for p in paths)
                else "same-file" if len(paths) == 1 else "cross-file")
        exact_groups.append({"kind": kind, "members": metas})
    exact_groups.sort(key=lambda g: (order[g["kind"]], -len(g["members"]),
                                     g["members"][0]["path"],
                                     g["members"][0]["line"],
                                     g["members"][0]["name"]))

    near = []
    for score, a, b in similar_pairs(bodies, DUP_THRESHOLD, MIN_DUP_TOKENS):
        ma, mb = bodies[a][1], bodies[b][1]
        if ma["path"] == mb["path"] and ma["name"] == mb["name"]:
            continue
        if is_test_module(ma["path"]) and is_test_module(mb["path"]):
            continue
        near.append({"score": round(score, 3), "a": ma, "b": mb,
                     "tokens": len(bodies[a][0])})
    near.sort(key=lambda r: (-r["score"], r["a"]["path"], r["a"]["line"],
                             r["a"]["name"], r["b"]["path"], r["b"]["line"],
                             r["b"]["name"]))

    same_name_rows = []
    for name, entries in defs.items():
        if not distinctive(name):
            continue
        paths = {p for p, kind, _, _ in entries
                 if kind in ("func", "pyfunc", "pyclass") and not is_test_module(p)}
        if len(paths) < 2:
            continue  # a test that stubs a toolkit symbol is not a duplicate
        subs = {subsystem(p) for p in paths}
        sites = [f"{p}:{line}" + (" (static)" if static else "")
                 for p, kind, line, static in entries
                 if kind in ("func", "pyfunc", "pyclass") and not is_test_module(p)]
        same_name_rows.append({"name": name, "sites": sorted(sites),
                               "uses": uses_of(name, "", False),
                               "subsystems": sorted(subs), "cross": len(subs) > 1})
    same_name_rows.sort(key=lambda r: (not r["cross"], -len(r["sites"]), r["name"]))

    file_tokens: dict = {}
    for f in files:
        if f.lang not in ("c", "py"):
            continue
        text = raw_text.get(f.path)
        if text is None:
            continue
        code = gmap.blank_noncode(text) if f.lang == "c" else text
        toks = tokens_of(code)
        if len(toks) >= MIN_FILE_TOKENS:
            file_tokens[f.path] = (toks, {"path": f.path, "lines": f.lines})
    file_dups = [{"score": round(s, 3), "a": a, "b": b}
                 for s, a, b in similar_pairs(file_tokens, FILE_DUP_THRESHOLD, MIN_FILE_TOKENS)]

    # ---- 3. boundary leaks --------------------------------------------
    owner: dict[str, set] = defaultdict(set)
    for name, entries in defs.items():
        for path, kind, _, _ in entries:
            if kind in ("func", "pyfunc", "pyclass", "method"):
                owner[name].add(path)

    edge_counts: Counter = Counter()
    per_file: dict[str, Counter] = defaultdict(Counter)
    sites: dict[tuple, list] = defaultdict(list)
    for name in sorted(defined):
        owners = owner.get(name)
        if not owners or len(owners) != 1 or not distinctive(name):
            continue
        if THIRD_PARTY_RE.match(name):
            continue  # SDL/GL/Metal/Win32 declarations are not our code
        target = next(iter(owners))
        if is_test_module(target):
            continue  # a production file "calling a test" is a name collision
        for src, n in occ.get(name, {}).items():
            if src == target or src.startswith(("src/recomp/gen", "build/")):
                continue  # generated and CMake-patched code is not a boundary
            if lang_of(src) != lang_of(target):
                continue  # a Python local is not a call into a C function
            if lang_of(src) == "py" and not occ_attr.get(name, {}).get(src):
                continue  # bare names in Python are locals, not cross-module uses
            src_sub, dst_sub = subsystem(src), subsystem(target)
            per_file[src][dst_sub] += n
            if src_sub == dst_sub:
                continue
            edge_counts[(src_sub, dst_sub)] += n
            key = (src, dst_sub)
            if len(sites[key]) < 3:
                sites[key].append((first_line.get((src, name), 0), name, target))

    violations = []
    for (src_sub, dst_sub), n in edge_counts.most_common():
        if dst_sub in ALLOWED.get(src_sub, ANY_TOOLKIT):
            continue
        detail = []
        for (src, dsub), entries in sites.items():
            if dsub != dst_sub or subsystem(src) != src_sub:
                continue
            for line, name, target in entries:
                detail.append(f"{src}:{line} -> {name} ({target})")
        violations.append({"src": src_sub, "dst": dst_sub, "refs": n,
                           "examples": sorted(detail)[:8]})
    violations.sort(key=lambda v: (-v["refs"], v["src"], v["dst"]))

    include_leaks = []
    for f in files:
        if f.lang != "c":
            continue
        text = raw_text.get(f.path)
        if text is None:
            continue
        src_sub = subsystem(f.path)
        for m in INCLUDE_RE.finditer(gmap.blank_comments(text)):
            raw_inc = m.group(2)
            line = text.count("\n", 0, m.start()) + 1
            base = raw_inc.rsplit("/", 1)[-1]
            cands = by_basename.get(base, [])
            dst_sub = subsystem(cands[0]) if len(cands) == 1 else "unknown"
            if raw_inc.startswith("../"):
                if src_sub != "test" and dst_sub not in ("toolkit-platform", "toolkit-api"):
                    include_leaks.append({"path": f.path, "line": line, "include": raw_inc,
                                          "why": f"relative escape into {dst_sub}"})
                continue
            if len(cands) != 1:
                continue
            if dst_sub != src_sub and PRIVATE_HEADER_RE.search(base):
                include_leaks.append({"path": f.path, "line": line, "include": raw_inc,
                                      "why": f"private header of {dst_sub}"})

    misplaced = []
    for f in files:
        if f.lang != "c":
            continue
        exp = expected_subsystem(f.path)
        if exp and exp != subsystem(f.path):
            misplaced.append({"path": f.path, "is": subsystem(f.path), "expected": exp})

    foreign_majority = []
    for path, counter in per_file.items():
        total = sum(counter.values())
        if total < 10 or not path.endswith((".c", ".mm", ".cpp")):
            continue
        home = subsystem(path)
        if home in ("test", "template"):
            continue
        foreign = {k: v for k, v in counter.items() if k != home}
        if not foreign:
            continue
        top_sub, top_n = max(foreign.items(), key=lambda kv: (kv[1], kv[0]))
        if top_sub in ALLOWED.get(home, ANY_TOOLKIT):
            continue
        if top_n / total >= 0.7 and counter.get(home, 0) / total <= 0.1:
            foreign_majority.append({"path": path, "home": home, "calls": top_sub,
                                     "share": round(top_n / total, 2), "refs": total})
    foreign_majority.sort(key=lambda r: (-r["share"], r["path"]))

    return {
        "counts": {
            "files": len(files),
            "c_files": sum(1 for f in files if f.lang == "c"),
            "py_files": sum(1 for f in files if f.lang == "py"),
            "symbols": sum(len(f.symbols) for f in files),
            "generated_files_scanned": gen_files,
            "bodies_compared": len(bodies),
        },
        "probes": probes,
        "dead_exports": dead_exports,
        "dead_statics": dead_statics,
        "weak_exports": weak_exports,
        "unresolvable": unresolvable,
        "paste_shapes": {"prefixes": sorted(paste_prefixes),
                         "suffixes": sorted(paste_suffixes),
                         "exact": sorted(paste_exact)},
        "test_only": test_only,
        "unused_headers": unused_headers,
        "unwired_sources": unwired,
        "conditional_sources": conditional_sources,
        "py_dead": py_dead,
        "py_collision": py_collision,
        "py_modules": py_modules,
        "exact_groups": exact_groups,
        "near": near,
        "same_name": same_name_rows,
        "file_dups": file_dups,
        "violations": violations,
        "include_leaks": include_leaks,
        "misplaced": misplaced,
        "foreign_majority": foreign_majority,
    }


# --------------------------------------------------------------------------
# rendering
# --------------------------------------------------------------------------

def _p(path: str, line: int | None = None) -> str:
    return f"`{path}`" + (f":{line}" if line else "")


ACCEPTED_CYCLES = (
    ("toolkit-kernel", "toolkit-audio",
     "kernel includes apu headers for trapped-MMIO fault routing; the link cycle is "
     "declared in xboxrecomp/src/kernel/CMakeLists.txt"),
    ("toolkit-kernel", "toolkit-usb",
     "kernel includes usb/ohci.h for the same trapped-MMIO routing"),
)


def render(a: dict) -> str:
    c = a["counts"]
    out: list[str] = []
    w = out.append
    caps = {"dead": 40, "py": 60, "dup": 40, "edge": 25}

    def _more(n: int, limit: int) -> None:
        if n > limit:
            w(f"- ... {n - limit} more (see `--json`)")

    w("# AUDIT_DRIFT")
    w("")
    w("Generated by `scripts/audit_drift.py` - a static scan, report only. "
      "No source file was changed by this audit.")
    w("")
    w("**Scope.** Every hand-written file listed in `REPO_MAP.md` "
      f"({c['files']} files: {c['c_files']} C/C++/ObjC, {c['py_files']} Python; "
      f"{c['symbols']:,} indexed symbols), plus reference-only scanning of "
      f"{c['generated_files_scanned']} generated guest C files. No build, no execution.")
    w("")
    w("**How to read it.** Each row is evidence with a location. A finding means "
      "\"nothing in this tree references it\" or \"these two do the same job\" - "
      "not \"delete it\". Platform-conditional code, code reached only through a "
      "string table, and code consumed outside this repo can all look dead here; "
      "section 6 lists what the scan cannot see. Section 5 holds reviewed findings "
      "from independent agents and models.")
    w("")

    w("## 0. Summary")
    w("")
    w("| Area | Findings |")
    w("|---|---|")
    w(f"| C: unreferenced non-static functions/globals | {len(a['dead_exports'])} |")
    w(f"| C: dead statics (no use in their own file) | {len(a['dead_statics'])} |")
    w(f"| C: unreferenced but reachable through macro token pasting | {len(a['unresolvable'])} |")
    w(f"| C: referenced only from tests | {len(a['test_only'])} |")
    w(f"| C: mentioned only in another file's strings/comments | {len(a['weak_exports'])} |")
    w(f"| C: headers never included | {len(a['unused_headers'])} |")
    w(f"| C: sources not named in any build file | {len(a['unwired_sources'])} |")
    w(f"| C: sources compiled only under a platform condition | {len(a['conditional_sources'])} |")
    w(f"| Python: public functions/classes with no plausible use | {len(a['py_dead'])} |")
    w(f"| Python: names that only collide with same-named code elsewhere | {len(a['py_collision'])} |")
    w(f"| Python: modules never imported (test modules excluded) | {len(a['py_modules'])} |")
    w(f"| Duplicate: identical function bodies | {len(a['exact_groups'])} groups |")
    w(f"| Duplicate: near-identical function bodies (>={DUP_THRESHOLD}) | {len(a['near'])} pairs |")
    w(f"| Duplicate: distinctive name defined in several files | {len(a['same_name'])} names |")
    w(f"| Duplicate: near-identical whole files (>={FILE_DUP_THRESHOLD}) | {len(a['file_dups'])} pairs |")
    w(f"| Boundary: disallowed cross-subsystem calls | {len(a['violations'])} edges |")
    w(f"| Boundary: private-header / relative-path includes | {len(a['include_leaks'])} |")
    w(f"| Boundary: files whose name implies another subsystem | {len(a['misplaced'])} |")
    w(f"| Boundary: files that mostly call one foreign subsystem | {len(a['foreign_majority'])} |")
    w("")

    w("## 1. Dead or orphaned code")
    w("")
    w("### 1.1 C: unreferenced non-static functions and globals")
    w("")
    if a["dead_exports"]:
        w("No use anywhere in the mapped tree or in generated guest C "
          "(definition and prototype lines excluded).")
        w("")
        for e in a["dead_exports"][:caps["dead"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}` ({e['kind']})")
        _more(len(a["dead_exports"]), caps["dead"])
    else:
        w("- none: every non-static C symbol has at least one in-tree use "
          "(generated guest C included)")
    w("")

    w("### 1.2 C: dead statics")
    w("")
    if a["dead_statics"]:
        w("Static symbols with no use in their own file.")
        w("")
        for e in a["dead_statics"][:caps["dead"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}` ({e['kind']})")
        _more(len(a["dead_statics"]), caps["dead"])
    else:
        w("- none: every static C symbol is used inside its own file")
    w("")

    w("### 1.3 C: referenced only from tests")
    w("")
    if a["test_only"]:
        w("Production symbols whose every in-tree reference is in a test file - the "
          "test is the only consumer, so this is either an unused API or a test-only "
          "shim that leaked into a library.")
        w("")
        for e in a["test_only"][:caps["dead"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}`; only "
              + ", ".join(_p(x) for x in e["refs"][:3]))
        _more(len(a["test_only"]), caps["dead"])
    else:
        w("- none")
    w("")

    w("### 1.4 C: mentioned only in another file's strings or comments")
    w("")
    if a["weak_exports"]:
        w("Not referenced in code, but the name appears in a string literal or comment "
          "elsewhere - check for a dispatch table, `dlsym`, a shader string, or a "
          "documented external consumer before believing the scan.")
        w("")
        for e in a["weak_exports"][:caps["dead"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}`; mentioned in "
              + ", ".join(_p(x) for x in e["string_refs"][:3]))
        _more(len(a["weak_exports"]), caps["dead"])
    else:
        w("- none")
    w("")

    w("### 1.5 C: headers never included")
    w("")
    for h in a["unused_headers"] or ["- none"]:
        w(f"- {_p(h)}" if h != "- none" else h)
    w("")

    w("### 1.6 C: sources not named in any build file")
    w("")
    if a["unwired_sources"]:
        for e in a["unwired_sources"]:
            note = " (template scaffolding, built only by its own template project)" if e["template"] else ""
            w(f"- {_p(e['path'])}{note}")
    else:
        w("- none: every C source resolves to a build file")
    w("")

    w("### 1.7 C: sources compiled only under a platform condition")
    w("")
    if a["conditional_sources"]:
        w("These are wired, but only on some hosts - a plausible reason for a symbol "
          "to look unused on this machine.")
        w("")
        for e in a["conditional_sources"][:30]:
            w(f"- {_p(e['path'])} - {_p(e['build'])} inside `{e['cond']}`")
        _more(len(a["conditional_sources"]), 30)
    else:
        w("- none")
    w("")

    w("### 1.8 Python: public functions and classes with no plausible use")
    w("")
    if a["py_dead"]:
        w("A use counts when it is in the defining module, or in a module that imports "
          "the defining module (or imports the name directly). Test modules are "
          "excluded: pytest collects them by name.")
        w("")
        for e in a["py_dead"][:caps["py"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}` ({e['kind']})")
        _more(len(a["py_dead"]), caps["py"])
    else:
        w("- none")
    w("")

    w("### 1.9 Python: names that only collide")
    w("")
    if a["py_collision"]:
        w("The name occurs elsewhere, but never in a file that imports the defining "
          "module - most likely an unrelated same-named symbol.")
        w("")
        for e in a["py_collision"][:caps["py"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}` "
              f"({e['collisions']} unrelated occurrence(s))")
        _more(len(a["py_collision"]), caps["py"])
    else:
        w("- none")
    w("")

    w("### 1.10 Python: modules never imported")
    w("")
    orphans = [m for m in a["py_modules"] if not m["main_guard"]]
    orphans_mentioned = [m for m in orphans if m.get("mentioned")]
    orphans_silent = [m for m in orphans if not m.get("mentioned")]
    cli_invoked = [m for m in a["py_modules"] if m["main_guard"] and m["invoked_by_path"]]
    cli_uninvoked = [m for m in a["py_modules"] if m["main_guard"] and not m["invoked_by_path"]]
    w(f"- {len(cli_invoked)} CLI modules are invoked by path from a script or build file")
    w(f"- {len(cli_uninvoked)} CLI modules have no in-tree invocation - verify before "
      "assuming they are dead:")
    for m in cli_uninvoked[:caps["py"]]:
        w(f"  - {_p(m['path'])}")
    _more(len(cli_uninvoked), caps["py"])
    w(f"- {len(orphans_mentioned)} modules with no import and no `__main__` guard "
      "are named in a string somewhere (dynamic import or subprocess) - verify:")
    for m in orphans_mentioned[:caps["py"]]:
        w(f"  - {_p(m['path'])}")
    _more(len(orphans_mentioned), caps["py"])
    w(f"- {len(orphans_silent)} modules are named nowhere in the tree - strongest "
      "orphan candidates:")
    for m in orphans_silent[:caps["py"]]:
        w(f"  - {_p(m['path'])}")
    _more(len(orphans_silent), caps["py"])
    w("")

    w("### 1.11 C: no name reference, but reachable through macro token pasting")
    w("")
    if a["unresolvable"]:
        shapes = a["paste_shapes"]
        w("These symbols have no textual reference, but an invoked macro in the tree "
          "pastes a name of the same shape, so the scan cannot prove them dead. "
          f"Shapes found: suffixes `{', '.join(shapes['suffixes']) or '-'}`, "
          f"prefixes `{', '.join(shapes['prefixes']) or '-'}`.")
        w("")
        for e in a["unresolvable"][:caps["dead"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['name']}` ({e['kind']})")
        _more(len(a["unresolvable"]), caps["dead"])
    else:
        w("- none")
    w("")

    w("## 2. Duplicate logic")
    w("")
    w(f"Bodies compared: {c['bodies_compared']:,} functions "
      f"(>= {MIN_BODY_TOKENS} tokens, comments and strings stripped; near-duplicate "
      f"pairs need >= {MIN_DUP_TOKENS} tokens).")
    w("")
    w("### 2.1 Identical function bodies")
    w("")
    cross = [g for g in a["exact_groups"] if g["kind"] == "cross-file"]
    same_file = [g for g in a["exact_groups"] if g["kind"] == "same-file"]
    test_groups = [g for g in a["exact_groups"] if g["kind"] == "tests"]
    if cross:
        for g in cross[:caps["dup"]]:
            head = g["members"][0]
            others = ", ".join(_p(m["path"], m["line"]) + f" `{m['name']}`"
                               for m in g["members"][1:6])
            more = f" (+{len(g['members']) - 6} more)" if len(g["members"]) > 6 else ""
            w(f"- {_p(head['path'], head['line'])} `{head['name']}` ({head['lang']}) "
              f"== {others}{more}")
        _more(len(cross), caps["dup"])
    else:
        w("- no cross-file identical bodies")
    if same_file:
        w("")
        w("Same file, identical body (the later definition wins at import time):")
        for g in same_file[:20]:
            names = ", ".join(f"`{m['name']}`:{m['line']}" for m in g["members"])
            w(f"- {_p(g['members'][0]['path'])} - {names}")
    w("")
    w(f"- {len(test_groups)} groups are per-test harness boilerplate under "
      "`xboxrecomp/tests/` and `tests/` (identical `check` helpers and "
      "the like) - expected, not a finding")
    w("")

    w("### 2.2 Near-identical function bodies")
    w("")
    if a["near"]:
        for r in a["near"][:caps["dup"]]:
            w(f"- {r['score']:.3f} - {_p(r['a']['path'], r['a']['line'])} "
              f"`{r['a']['name']}` ~ {_p(r['b']['path'], r['b']['line'])} "
              f"`{r['b']['name']}` ({r['tokens']} tokens)")
        _more(len(a["near"]), caps["dup"])
    else:
        w("- none")
    w("")

    w("### 2.3 Distinctive name defined in several files")
    w("")
    if a["same_name"]:
        w("Parallel implementations, or one implementation plus platform variants. "
          "Generic names (`main`, `check`, `run`) and test-only helpers "
          "are filtered out. `refs` is the total across the tree.")
        w("")
        for row in a["same_name"][:caps["dup"]]:
            tag = " **[cross-subsystem]**" if row["cross"] else ""
            w(f"- `{row['name']}` ({row['uses']} refs){tag} - "
              + ", ".join(row["sites"][:6]))
        _more(len(a["same_name"]), caps["dup"])
    else:
        w("- none")
    w("")

    w("### 2.4 Near-identical whole files")
    w("")
    if a["file_dups"]:
        for r in a["file_dups"][:25]:
            w(f"- {r['score']:.3f} - {_p(r['a'])} ~ {_p(r['b'])}")
    else:
        w("- none")
    w("")

    w("## 3. Boundary leaks")
    w("")
    w("Subsystems and the allowed dependency directions are declared at the top of "
      "`scripts/audit_drift.py` and mirrored in the Module Ownership table in "
      "`AGENTS.md`. An edge is an identifier that resolves to exactly one "
      "defining file in another subsystem, counted only for distinctive names "
      "(prefixed or underscored, not a generic word) and only within one language.")
    w("")
    w("### 3.1 Disallowed cross-subsystem calls")
    w("")
    if a["violations"]:
        for v in a["violations"][:caps["edge"]]:
            w(f"- **{v['src']} -> {v['dst']}** ({v['refs']} refs)")
            for ex in v["examples"][:5]:
                w(f"  - {ex}")
        _more(len(a["violations"]), caps["edge"])
    else:
        w("- none")
    w("")

    w("### 3.2 Private-header and relative-path includes")
    w("")
    if a["include_leaks"]:
        for e in a["include_leaks"][:caps["dup"]]:
            w(f"- {_p(e['path'], e['line'])} - `{e['include']}` ({e['why']})")
        _more(len(a["include_leaks"]), caps["dup"])
    else:
        w("- none")
    w("")

    w("### 3.3 Files whose name implies another subsystem")
    w("")
    if a["misplaced"]:
        for e in a["misplaced"]:
            w(f"- {_p(e['path'])} - named like {e['expected']}, lives in {e['is']}")
    else:
        w("- none")
    w("")

    w("### 3.4 Files that mostly call one foreign subsystem")
    w("")
    if a["foreign_majority"]:
        w("Only files whose dominant foreign target is itself a disallowed direction "
          "are listed.")
        w("")
        for e in a["foreign_majority"][:caps["edge"]]:
            w(f"- {_p(e['path'])} - {e['share']:.0%} of {e['refs']} cross-file refs go to "
              f"{e['calls']}, not {e['home']}")
        _more(len(a["foreign_majority"]), caps["edge"])
    else:
        w("- none")
    w("")

    w("## 4. Known and accepted")
    w("")
    for src, dst, why in ACCEPTED_CYCLES:
        w(f"- **{src} -> {dst}**: {why}.")
    w("- `toolkit-gfx` owns several platform backends (GL, D3D11, Metal); only one "
      "is live per host, which is why some present paths look unreferenced.")
    w("- Generated guest C is scanned for references but never parsed, so a symbol "
      "reached only from lifted code still counts as used.")
    w("")

    w("## 5. Independent cross-checks")
    w("")
    if LLM_NOTES.is_file():
        w(LLM_NOTES.read_text(encoding="utf-8").rstrip())
    else:
        w("- none recorded yet (write `scripts/audit_llm_notes.md` to include "
          "reviewed findings from other agents or models here)")
    w("")

    w("## 6. What this scan cannot see")
    w("")
    w("- Runtime-selected paths: a symbol can be live only under a compile flag, an "
      "environment variable, or a platform this host does not build (section 1.7).")
    w("- String dispatch: command tables, `dlsym`, shader source strings and guest "
      "import tables are strings, so they surface only in section 1.3.")
    w("- Out-of-tree consumers: the toolkit is meant to be reused, so an export with "
      "no in-tree caller may still be a published API.")
    w("- Intent: near-duplicate helpers in two GPU backends may be deliberate "
      "divergence; the scan reports similarity, not whether merging is safe.")
    w("- Macro-generated code and X-macro tables are expanded by the compiler, not by "
      "this scan.")
    w("- Generic names are excluded from boundary edges, so a leak that only goes "
      "through a generic helper name is not reported.")
    w("")
    return "\n".join(out).rstrip() + "\n"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=str(DEFAULT_OUT))
    ap.add_argument("--json", dest="json_out")
    ap.add_argument("--skip-generated", action="store_true",
                    help="do not scan src/recomp/gen for references (faster, less accurate)")
    ap.add_argument("--probe", help="comma-separated symbol names to trace instead of "
                                    "writing the report")
    args = ap.parse_args(argv)

    probe = [n.strip() for n in args.probe.split(",") if n.strip()] if args.probe else None
    audit = run_audit(skip_generated=args.skip_generated, probe=probe)

    if probe:
        for name, info in audit["probes"].items():
            print(f"{name}")
            print(f"  defs: {info['defs'] or 'not defined in the mapped tree'}")
            print(f"  refs: {info['refs'] or 'none'}")
        return 0

    text = render(audit)
    Path(args.out).write_text(text, encoding="utf-8")
    if args.json_out:
        Path(args.json_out).write_text(json.dumps(audit, indent=1, default=str), encoding="utf-8")
    print(f"wrote {args.out} ({len(text.encode())} bytes)")
    for k, v in audit["counts"].items():
        print(f"  {k}: {v}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
