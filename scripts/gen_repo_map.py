#!/usr/bin/env python3
"""Generate REPO_MAP.md - a compact, deterministic map of this repo's sources.

The map exists so several AI coding agents can answer "does a helper for this
already exist, and which file owns it?" without re-reading the tree.

Usage:
    python3 scripts/gen_repo_map.py                  # write REPO_MAP.md
    python3 scripts/gen_repo_map.py --check          # exit 1 when REPO_MAP.md is stale
    python3 scripts/gen_repo_map.py --json out.json  # dump the symbol index
    python3 scripts/gen_repo_map.py --stats          # print sizes, write nothing
    python3 scripts/gen_repo_map.py --search TERM    # print matching files, write nothing

Parsing is regex + brace matching for C/C++/Objective-C and `ast` for Python:
no third-party dependency, no build step, no ctags. Output is sorted and
timestamp-free, so `--check` is meaningful in a pre-commit hook or CI.

`audit_drift.py` imports this module for its symbol index rather than
re-parsing, so the map and the audit can never disagree about what a file
exports.
"""

from __future__ import annotations

import argparse
import ast
import json
import os
import re
import subprocess
import sys
from dataclasses import asdict, dataclass, field
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = REPO_ROOT / "REPO_MAP.md"

# Directories scanned for the map, relative to the repo root.
MAP_ROOTS = (
    "src",
    "tools",
    "tests",
    "xboxrecomp/src",
    "xboxrecomp/include",
    "xboxrecomp/tools",
    "xboxrecomp/tests",
    "xboxrecomp/cmake",
    "xboxrecomp/templates",
    "xboxrecomp/cases",
)

# Never scanned: build trees, local evidence dumps, vendored deps, caches.
EXCLUDE_DIRS = {
    ".git",
    ".venv",
    "venv",
    "node_modules",
    "__pycache__",
    ".pytest_cache",
    ".mypy_cache",
    "build",
    "build-diagnostic",
    "dist",
    "game_files",
    "pipeline",
    "reports",
    "blog",
    "content",
    "social",
    "assets",
    ".impeccable",
    "raw-frames",
    "verified-build",
}

# Lifted from default.xbe locally; never hand-edited, never committed.
GENERATED_PREFIXES = ("src/recomp/gen/",)
GENERATED_FILES = ("src/recomp_missing_entries.c",)

C_EXTS = {".c", ".h", ".cc", ".cpp", ".cxx", ".hpp", ".hh", ".m", ".mm"}

# Longest purpose line kept in the map; keeps one row to roughly one line.
PURPOSE_LIMIT = 70
PY_EXTS = {".py"}
BUILD_EXTS = {".cmake", ".sh"}
BUILD_NAMES = {"CMakeLists.txt"}
OTHER_EXTS = {".java", ".json", ".txt", ".csv", ".tsv", ".metal", ".glsl", ".md"}
BINARY_EXTS = {
    ".xbe", ".wma", ".png", ".jpg", ".jpeg", ".gif", ".icns", ".plist", ".i386",
    ".amd64", ".o", ".a", ".so", ".dylib", ".exe", ".dll", ".bin", ".bmp",
    ".gz", ".tgz", ".zip", ".pdf", ".woff", ".ttf", ".pyc",
}

AREA_LABELS = {
    "src": "game-specific host runtime: boot, guest overrides, renderer backends, level warp",
    "tools": "game-specific Python helpers",
    "tests": "game-specific native and Python tests",
    "xboxrecomp/src": "toolkit runtime libraries (C)",
    "xboxrecomp/include": "toolkit public headers",
    "xboxrecomp/tools": "toolkit Python tooling: recompiler, analysis, naming",
    "xboxrecomp/tests": "toolkit C regression tests",
    "xboxrecomp/cmake": "toolchain files",
    "xboxrecomp/templates": "scaffolding for new games (not compiled here)",
    "xboxrecomp/cases": "example case metadata",
}

# Hand-written one-liners for files whose header comment is missing or useless.
# Keys are repo-relative paths. Add here rather than editing REPO_MAP.md.
PURPOSE_OVERRIDES_PATH = REPO_ROOT / "scripts" / "repo_map_purposes.json"

C_KEYWORDS = {
    "if", "else", "elif", "for", "while", "do", "switch", "case", "default",
    "return", "goto", "sizeof", "typeof", "__typeof__", "defined", "struct",
    "union", "enum", "typedef", "static", "extern", "inline", "__inline",
    "__inline__", "const", "volatile", "register", "auto", "restrict",
    "__restrict", "__attribute__", "__asm__", "asm", "new", "delete",
    "template", "class", "namespace", "using", "public", "private",
    "protected", "operator", "this", "nullptr", "true", "false", "NULL",
    "and", "or", "not", "catch", "throw", "try", "assert", "ASSERT",
}

# A declaration prefix may not start with one of these: it means the "name("
# we matched is a call inside a statement, not a function being declared.
CONTROL_KEYWORDS = {
    "return", "if", "else", "elif", "for", "while", "do", "switch", "case",
    "default", "goto", "sizeof", "defined", "typeof", "__typeof__", "catch",
    "throw", "new", "delete", "and", "or", "not", "assert", "ASSERT",
}

_NONCODE_RE = re.compile(
    r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S
)
_COMMENT_RE = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
_INCLUDE_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"]+)[>"]', re.M)
_CALL_RE = re.compile(r"\b([A-Za-z_]\w*)[ \t]*\(")
_ATTR_RE = re.compile(r"__attribute__\s*\(\(.*?\)\)", re.S)
_TEMPLATE_RE = re.compile(r"<[^<>]*>")
_EXTERN_C_RE = re.compile(r'extern\s*"C"\s*$')
_NAMESPACE_OPEN_RE = re.compile(r"\bnamespace\b\s*(?:[A-Za-z_]\w*\s*)?$")
_TYPEDEF_BRACE_RE = re.compile(
    r"\btypedef\s+(?:struct|union|enum)\s*([A-Za-z_]\w*)?\s*\{"
)
_TYPEDEF_SIMPLE_RE = re.compile(
    r"\btypedef\s+([A-Za-z_][\w \t*&:]*?)\b([A-Za-z_]\w*)[ \t]*;"
)
_TYPEDEF_FPTR_RE = re.compile(
    r"\btypedef\s+[^;{}]*?\(\s*\*\s*([A-Za-z_]\w*)\s*\)\s*\("
)
_TAG_DEF_RE = re.compile(r"^[ \t]*(?:struct|union|enum)\s+([A-Za-z_]\w*)\s*\{", re.M)
_MACRO_RE = re.compile(
    r"^[ \t]*#[ \t]*define[ \t]+([A-Z][A-Z0-9_]{2,})\b(?![ \t]*\()", re.M
)
# One flat character class (no alternation) keeps this linear on the very long
# lines that blanked shader strings leave behind.
_GLOBAL_RE = re.compile(
    r"^[ \t]*(?P<prefix>[A-Za-z_][A-Za-z0-9_ \t*&]*?[ \t*])"
    r"(?P<name>[A-Za-z_]\w*)[ \t]*(?:\[[^\]\n]*\][ \t]*)*(?:=|;)"
)
_BRACE_RE = re.compile(r"[{}]")
_OBJC_CLASS_RE = re.compile(
    r"^[ \t]*@(?:interface|implementation|protocol)[ \t]+([A-Za-z_]\w*)", re.M
)
_OBJC_METHOD_RE = re.compile(r"^[ \t]*[-+][ \t]*\([^)\n]*\)[ \t]*([A-Za-z_]\w*)", re.M)

# Preference order when the same name is recorded twice in one file.
_KIND_RANK = {
    "func": 0, "proto": 1, "type": 2, "global": 3, "macro": 4,
    "class": 5, "method": 6, "pyfunc": 7, "pyclass": 8, "pyconst": 9,
}


@dataclass
class Symbol:
    name: str
    kind: str  # func | proto | type | global | macro | class | method | pyfunc | pyclass | pyconst
    line: int
    static: bool = False

    @property
    def exported(self) -> bool:
        return not self.static


@dataclass
class FileInfo:
    path: str
    lang: str  # c | py | build | other
    lines: int = 0
    purpose: str = ""
    symbols: list[Symbol] = field(default_factory=list)
    includes: list[str] = field(default_factory=list)
    imports: list[str] = field(default_factory=list)
    has_main_guard: bool = False

    def exported_symbols(self) -> list[Symbol]:
        """Symbols worth showing in the map: public, deduplicated, sorted."""
        best: dict[str, Symbol] = {}
        for sym in self.symbols:
            if not sym.exported:
                continue
            if self.lang == "c" and sym.kind == "proto" and not _is_header(self.path):
                continue  # a prototype next to its definition adds nothing
            prev = best.get(sym.name)
            if prev is None or _KIND_RANK[sym.kind] < _KIND_RANK[prev.kind]:
                best[sym.name] = sym
        return sorted(best.values(), key=lambda s: (s.name.lower(), s.name))


_TEST_FILE_RE = re.compile(
    r"(^|/)(test_[^/]*\.py|[^/]*_test\.py|conftest\.py|test_main\.[cm]+|"
    r"[^/]*_test\.[cm]+|cpp_smoke\.cpp)$"
)


def _is_test_file(path: str) -> bool:
    """Test harnesses get one row per directory, not one row per file."""
    if path.startswith(("tests/", "xboxrecomp/tests/")):
        return True
    return bool(_TEST_FILE_RE.search(path))


def _is_header(path: str) -> bool:
    return path.endswith((".h", ".hpp", ".hh"))


def _is_objc(path: str) -> bool:
    return path.endswith((".m", ".mm"))


def is_generated(rel: str) -> bool:
    return rel.startswith(GENERATED_PREFIXES) or rel in GENERATED_FILES


# --------------------------------------------------------------------------
# text helpers
# --------------------------------------------------------------------------

def _blank(match: re.Match) -> str:
    """Replace a comment/string with spaces, keeping newlines for line numbers."""
    return "".join("\n" if ch == "\n" else " " for ch in match.group(0))


_RAW_STRING_RE = re.compile(r'R"([^(\\\n]{0,16})\((.*?)\)\1"', re.S)


def blank_noncode(text: str) -> str:
    """Blank comments, string/char literals and C++ raw strings; keep line numbers.

    Raw strings matter: Metal shader source lives inside `R"(...)"` blocks in the
    .mm files, and without this pass every shader function is indexed as C.
    """
    return _NONCODE_RE.sub(_blank, _RAW_STRING_RE.sub(_blank, text))


def blank_comments(text: str) -> str:
    """Blank comments only (keeps string literals, e.g. #include "x.h")."""
    return _COMMENT_RE.sub(_blank, text)


def _line_of(text: str, offset: int) -> int:
    return text.count("\n", 0, offset) + 1


def _match_paren(code: str, open_idx: int, limit: int = 4000) -> int:
    depth = 0
    end = min(len(code), open_idx + limit)
    for i in range(open_idx, end):
        ch = code[i]
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return i
    return -1


def _match_brace(code: str, open_idx: int, limit: int = 50000) -> int:
    depth = 0
    end = min(len(code), open_idx + limit)
    for i in range(open_idx, end):
        ch = code[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return i
    return -1


def depth_prefix(code: str, raw: str) -> list[int]:
    """Brace depth at every offset of `code` (same length as `raw`).

    `extern "C" {` does not open a scope, so C++ headers that wrap their
    declarations in it still parse as top level, and neither does `namespace {@B@@,
    so Objective-C++ helpers in an anonymous namespace are indexed too.
    """
    depths = [0] * (len(code) + 1)
    stack: list[bool] = []
    d = 0
    filled = 0
    for m in _BRACE_RE.finditer(code):
        i = m.start()
        depths[filled:i] = [d] * (i - filled)
        if m.group(0) == "{":
            head = code[max(0, i - 200) : i].rstrip()
            opens_scope = not (
                _EXTERN_C_RE.search(raw[max(0, i - 24) : i])
                or _NAMESPACE_OPEN_RE.search(head)
            )
            stack.append(opens_scope)
            if opens_scope:
                d += 1
        elif stack:
            if stack.pop():
                d -= 1
        filled = i
    depths[filled:] = [d] * (len(code) + 1 - filled)
    return depths


def _prefix_tokens(prefix: str) -> list[str]:
    s = _ATTR_RE.sub(" ", prefix).replace("::", " ")
    s = _TEMPLATE_RE.sub(" ", s).replace("*", " ").replace("&", " ")
    return s.split()


def _looks_like_decl_prefix(prefix: str) -> bool:
    """True when `prefix` can only be a declaration's leading type tokens.

    Rejects anything with a statement in it (`=`, `;`, `(`, `{`, `,`, `.`,
    operators), so `x = foo(` and a call on its own line never look like a
    function definition.
    """
    s = _ATTR_RE.sub(" ", prefix).replace("::", " ")
    s = _TEMPLATE_RE.sub(" ", s)
    if "&&" in s:
        return False
    if not re.fullmatch(r"[A-Za-z0-9_ \t*&]+", s):
        return False
    tokens = s.replace("*", " ").replace("&", " ").split()
    if not tokens:
        return False
    return tokens[0] not in CONTROL_KEYWORDS


def _prev_code_line(code: str, line_start: int) -> str | None:
    """Previous non-blank line of `code` (comments already blanked)."""
    i = line_start - 1
    while i > 0:
        j = code.rfind("\n", 0, i)
        if j < 0:
            return None
        line = code[j + 1 : i]
        if line.strip():
            return line
        i = j
    return None


def _skip_decl_tail(code: str, i: int) -> int:
    """Skip `__attribute__((...))`, cv-qualifiers and ctor init lists.

    Returns the offset of the character that decides definition vs prototype
    (`{` or `;`), or -1 when it is neither.
    """
    n = len(code)
    while i < n:
        while i < n and code[i] in " \t\r\n":
            i += 1
        if i >= n:
            return -1
        if code.startswith("__attribute__", i):
            j = code.find("(", i)
            if j < 0:
                return -1
            k = _match_paren(code, j)
            if k < 0:
                return -1
            i = k + 1
            continue
        for kw in ("const", "noexcept", "override", "final", "volatile"):
            if code.startswith(kw, i):
                after = i + len(kw)
                if after >= n or not (code[after].isalnum() or code[after] == "_"):
                    i = after
                    break
        else:
            if code[i] == ":":
                j = code.find("{", i)
                return j if j >= 0 else -1
            return i
    return -1


# --------------------------------------------------------------------------
# purpose extraction
# --------------------------------------------------------------------------

_FILENAME_PREFIX_RE = re.compile(
    r"^\s*[\w./-]+\.(?:c|h|cc|cpp|hpp|m|mm|py|sh|cmake)\s*[-–:]\s*", re.I
)


def _tidy_purpose(text: str, limit: int | None = None) -> str:
    limit = limit or PURPOSE_LIMIT
    text = text.replace("\n", " ")
    text = re.sub(r"\s+", " ", text).strip(" \t*/-#")
    text = _FILENAME_PREFIX_RE.sub("", text)
    if not text:
        return ""
    parts = re.split(r"(?<=[.!?])\s+", text)  # first sentence, unless too short
    out = parts[0]
    if len(out) < 25 and len(parts) > 1:
        out = f"{out} {parts[1]}"
    if len(out) > limit:
        out = out[: limit - 1].rstrip() + "…"
    return out


def c_purpose(text: str) -> str:
    """First header comment of a C-family file, before any code."""
    lines = text[:4000].split("\n")
    i = 0
    while i < len(lines) and not lines[i].strip():
        i += 1
    if i < len(lines) and lines[i].lstrip().startswith("#"):
        while i < len(lines) and (not lines[i].strip() or lines[i].lstrip().startswith("#")):
            i += 1
    rest = "\n".join(lines[i:])
    m = re.match(r"\s*(/\*.*?\*/|(?://[^\n]*\n?)+)", rest, re.S)
    if not m:
        return ""
    block = m.group(1)
    block = re.sub(r"^/\*+|\*+/$", "", block)
    block = re.sub(r"(?m)^\s*\*+?", " ", block)
    block = re.sub(r"(?m)^\s*//", " ", block)
    return _tidy_purpose(block)


def py_purpose(text: str) -> str:
    try:
        doc = ast.get_docstring(ast.parse(text))
    except SyntaxError:
        doc = None
    if doc:
        return _tidy_purpose(doc.strip().split("\n\n")[0])
    m = re.match(r"(?:\s*#[^\n]*\n)+", text)
    if m:
        block = re.sub(r"(?m)^\s*#\s?", " ", m.group(0))
        return _tidy_purpose(block)
    return ""


def build_purpose(text: str) -> str:
    """First real comment line of a CMake or shell file."""
    for line in text.split("\n")[:30]:
        s = line.strip()
        if s.startswith("#") and not s.startswith("#!"):
            s = s.lstrip("#").strip()
            if s:
                return _tidy_purpose(s)
    return ""


# --------------------------------------------------------------------------
# parsers
# --------------------------------------------------------------------------

def parse_c(text: str, path: str) -> tuple[list[Symbol], list[str]]:
    """Return (symbols, includes) for a C/C++/Objective-C file."""
    code = blank_noncode(text)
    depths = depth_prefix(code, text)
    symbols: list[Symbol] = []
    includes = [m.group(2) for m in _INCLUDE_RE.finditer(blank_comments(text))]
    header = _is_header(path)

    for m in _CALL_RE.finditer(code):
        name = m.group(1)
        if name in C_KEYWORDS or depths[m.start()] != 0:
            continue
        line_start = code.rfind("\n", 0, m.start()) + 1
        prefix = code[line_start : m.start()]
        if prefix.strip():
            if not _looks_like_decl_prefix(prefix):
                continue
            static = "static" in _prefix_tokens(prefix)
        else:
            prev = _prev_code_line(code, line_start)
            if prev is None or not _looks_like_decl_prefix(prev):
                continue
            static = "static" in _prefix_tokens(prev)
        close = _match_paren(code, m.end() - 1)
        if close < 0:
            continue
        tail = _skip_decl_tail(code, close + 1)
        if tail < 0:
            continue
        ch = code[tail]
        if ch == "{":
            symbols.append(Symbol(name, "func", _line_of(code, m.start()), static))
        elif ch == ";":
            symbols.append(Symbol(name, "proto", _line_of(code, m.start()), static))

    # typedef struct/union/enum { ... } Name, Name2;
    for m in _TYPEDEF_BRACE_RE.finditer(code):
        close = _match_brace(code, m.end() - 1)
        if close < 0:
            continue
        tail = code[close + 1 : close + 200]
        names = re.match(r"\s*([A-Za-z_]\w*(?:\s*,\s*\*?\s*[A-Za-z_]\w*)*)\s*;", tail)
        if not names:
            continue
        line = _line_of(code, m.start())
        for raw in names.group(1).split(","):
            nm = raw.strip().lstrip("*").strip()
            if nm and nm not in C_KEYWORDS:
                symbols.append(Symbol(nm, "type", line))

    for m in _TYPEDEF_FPTR_RE.finditer(code):
        symbols.append(Symbol(m.group(1), "type", _line_of(code, m.start())))

    for m in _TYPEDEF_SIMPLE_RE.finditer(code):
        name = m.group(2)
        if name not in C_KEYWORDS and not name.startswith("__"):
            symbols.append(Symbol(name, "type", _line_of(code, m.start())))

    for m in _TAG_DEF_RE.finditer(code):
        symbols.append(Symbol(m.group(1), "type", _line_of(code, m.start())))

    if header:
        for m in _MACRO_RE.finditer(code):
            symbols.append(Symbol(m.group(1), "macro", _line_of(code, m.start())))

    if _is_objc(path):
        for m in _OBJC_CLASS_RE.finditer(code):
            symbols.append(Symbol(m.group(1), "class", _line_of(code, m.start())))
        for m in _OBJC_METHOD_RE.finditer(code):
            symbols.append(Symbol(m.group(1), "method", _line_of(code, m.start())))

    if not header:
        offset = 0
        for line in code.split("\n"):
            if depths[offset] == 0 and line.strip() and len(line) <= 512:
                m = _GLOBAL_RE.match(line)
                if m:
                    name = m.group("name")
                    prefix = m.group("prefix")
                    if name not in C_KEYWORDS and _looks_like_decl_prefix(prefix):
                        tokens = _prefix_tokens(prefix)
                        if tokens and tokens[0] not in ("typedef", "extern", "static"):
                            symbols.append(
                                Symbol(name, "global", _line_of(code, offset))
                            )
            offset += len(line) + 1

    return symbols, includes


def parse_py(text: str, path: str) -> tuple[list[Symbol], list[str], bool]:
    """Return (symbols, imported modules, has_main_guard) for a Python file."""
    symbols: list[Symbol] = []
    imports: list[str] = []
    has_main = False
    try:
        tree = ast.parse(text)
    except SyntaxError:
        return symbols, imports, has_main

    for node in tree.body:
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            symbols.append(
                Symbol(node.name, "pyfunc", node.lineno, node.name.startswith("_"))
            )
        elif isinstance(node, ast.ClassDef):
            symbols.append(
                Symbol(node.name, "pyclass", node.lineno, node.name.startswith("_"))
            )
        elif isinstance(node, ast.Assign):
            for target in node.targets:
                if isinstance(target, ast.Name) and target.id.isupper():
                    symbols.append(Symbol(target.id, "pyconst", node.lineno))
        elif isinstance(node, ast.Import):
            imports.extend(alias.name for alias in node.names)
        elif isinstance(node, ast.ImportFrom):
            if node.module:
                imports.append(node.module)
        elif isinstance(node, ast.If):
            dumped = ast.dump(node.test)
            if "__name__" in dumped and "__main__" in dumped:
                has_main = True

    return symbols, imports, has_main


# --------------------------------------------------------------------------
# scanning
# --------------------------------------------------------------------------

def git_tracked_files(root: Path = REPO_ROOT):
    """The index's paths, or None when the tree is not a git checkout.

    The map must describe what a clean clone contains, so untracked local
    experiments and evidence dumps cannot make `--check` fail in CI.
    """
    try:
        data = subprocess.check_output(
            ["git", "-C", str(root), "ls-files", "-z"],
            stderr=subprocess.DEVNULL,
        )
    except (OSError, subprocess.CalledProcessError):
        return None
    return {p for p in data.decode("utf-8", "replace").split("\0") if p}


def iter_source_files(root: Path = REPO_ROOT):
    """Yield (rel_path, abs_path, lang) for every non-generated mapped file."""
    tracked = git_tracked_files(root)
    for rel_root in MAP_ROOTS:
        base = root / rel_root
        if not base.is_dir():
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = sorted(d for d in dirnames if d not in EXCLUDE_DIRS)
            for fn in sorted(filenames):
                abs_path = Path(dirpath) / fn
                rel = abs_path.relative_to(root).as_posix()
                if tracked is not None and rel not in tracked:
                    continue
                if is_generated(rel):
                    continue
                ext = abs_path.suffix.lower()
                if ext in BINARY_EXTS:
                    continue
                if ext in C_EXTS:
                    lang = "c"
                elif ext in PY_EXTS:
                    lang = "py"
                elif fn in BUILD_NAMES or ext in BUILD_EXTS:
                    lang = "build"
                elif ext in OTHER_EXTS or not ext:
                    lang = "other"
                else:
                    continue
                yield rel, abs_path, lang


def generated_summary(root: Path = REPO_ROOT) -> list[dict]:
    """File count / bytes / lines for the generated trees, without parsing."""
    out: list[dict] = []
    for prefix in GENERATED_PREFIXES:
        base = root / prefix
        if not base.is_dir():
            continue
        files = 0
        total_bytes = 0
        total_lines = 0
        for p in sorted(base.rglob("*")):
            if not p.is_file():
                continue
            files += 1
            total_bytes += p.stat().st_size
            with p.open("rb") as fh:
                for chunk in iter(lambda: fh.read(1 << 20), b""):
                    total_lines += chunk.count(b"\n")
        out.append(
            {"path": prefix, "files": files, "bytes": total_bytes, "lines": total_lines}
        )
    for rel in GENERATED_FILES:
        p = root / rel
        if p.is_file():
            data = p.read_bytes()
            out.append(
                {"path": rel, "files": 1, "bytes": len(data), "lines": data.count(b"\n")}
            )
    return out


def load_purpose_overrides(path: Path = PURPOSE_OVERRIDES_PATH) -> dict[str, str]:
    if not path.is_file():
        return {}
    return json.loads(path.read_text(encoding="utf-8"))


def build_index(root: Path = REPO_ROOT) -> dict:
    """Scan the tree once. Returns a JSON-serialisable index."""
    overrides = load_purpose_overrides()
    files: list[FileInfo] = []
    for rel, abs_path, lang in iter_source_files(root):
        try:
            text = abs_path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        info = FileInfo(
            path=rel,
            lang=lang,
            lines=text.count("\n") + (0 if text.endswith("\n") else 1),
        )
        if lang == "c":
            info.symbols, info.includes = parse_c(text, rel)
            info.purpose = c_purpose(text)
        elif lang == "py":
            info.symbols, info.imports, info.has_main_guard = parse_py(text, rel)
            info.purpose = py_purpose(text)
        elif lang == "build":
            info.purpose = build_purpose(text)
        else:
            info.purpose = c_purpose(text) or build_purpose(text)
        if rel in overrides:
            info.purpose = overrides[rel]
        files.append(info)

    files.sort(key=lambda f: f.path)
    return {"files": [asdict(f) for f in files], "generated": generated_summary(root)}


def index_to_files(index: dict) -> list[FileInfo]:
    return [
        FileInfo(**{**f, "symbols": [Symbol(**s) for s in f["symbols"]]})
        for f in index["files"]
    ]


# --------------------------------------------------------------------------
# rendering
# --------------------------------------------------------------------------

def _fmt_bytes(n: float) -> str:
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1024.0
    return f"{n:.1f} GB"


def _row(info: FileInfo, max_exports: int) -> str:
    syms = info.exported_symbols()
    shown = [s.name for s in syms[:max_exports]] if max_exports > 0 else []
    parts = [f"- `{info.path}`"]
    if info.purpose:
        parts.append(f" — {info.purpose}")
    if shown:
        tail = ", ".join(shown)
        extra = len(syms) - len(shown)
        if extra > 0:
            tail += f" (+{extra})"
        parts.append(f" :: {tail}")
    return "".join(parts)


def render(files: list[FileInfo], generated: list[dict], max_exports: int = 8,
           collapse_tests: bool = False) -> str:
    source = [f for f in files if f.lang in ("c", "py")]
    build = [f for f in files if f.lang == "build"]
    other = [f for f in files if f.lang == "other"]

    out: list[str] = []
    out.append("# REPO_MAP")
    out.append("")
    out.append(
        "Generated by `scripts/gen_repo_map.py` — do not edit by hand. "
        "After adding, removing or renaming files or exports, rerun "
        "`python3 scripts/gen_repo_map.py` (`--check` exits 1 when this file is stale)."
    )
    out.append("")
    out.append(
        "**Scope.** Tracked, hand-written sources under `src/`, `tools/`, `tests/` and `xboxrecomp/`. "
        "Excluded: build trees, `game_files/`, `pipeline/` evidence, vendored deps, caches. "
        "Generated guest C is summarised at the end, never parsed."
    )
    out.append("")
    out.append(
        "**Row format.** `path` — one-line purpose :: exported symbols "
        f"(public names only, capped at {max_exports} per file; `+K` means K more). "
        "Test directories are one row each; use `--tests detail` and "
        "`--max-exports 8` for a fuller map."
    )
    out.append("")

    c_count = sum(1 for f in source if f.lang == "c")
    py_count = sum(1 for f in source if f.lang == "py")
    sym_count = sum(len(f.exported_symbols()) for f in source)
    line_count = sum(f.lines for f in source)
    out.append(
        f"**Totals.** {len(source)} source files ({c_count} C/C++/ObjC, {py_count} Python), "
        f"{sym_count} exported symbols, {line_count:,} lines; {len(build)} build/script files; "
        f"{len(other)} other files."
    )
    out.append("")

    out.append("## Quick index")
    out.append("")
    out.append("| Area | Path | Files | Lines |")
    out.append("|---|---|---|---|")
    area_rows: dict[str, list[int]] = {}
    for f in source:
        for area in MAP_ROOTS:
            if f.path == area or f.path.startswith(area + "/"):
                slot = area_rows.setdefault(area, [0, 0])
                slot[0] += 1
                slot[1] += f.lines
                break
    for area in MAP_ROOTS:
        if area in area_rows:
            n, ln = area_rows[area]
            out.append(f"| {AREA_LABELS.get(area, '')} | `{area}/` | {n} | {ln:,} |")
    out.append("")

    groups: dict[str, list[FileInfo]] = {}
    for f in source:
        d = f.path.rsplit("/", 1)[0] if "/" in f.path else "."
        groups.setdefault(d, []).append(f)

    for d in sorted(groups):
        infos = sorted(groups[d], key=lambda f: f.path)
        label = AREA_LABELS.get(d)
        out.append(f"### `{d}/`" + (f" — {label}" if label else ""))
        out.append("")
        test_files = [i for i in infos if _is_test_file(i.path)] if collapse_tests else []
        test_paths = {i.path for i in test_files}
        for info in infos:
            if info.path not in test_paths:
                out.append(_row(info, max_exports))
        if test_files:
            names = ", ".join(i.path.rsplit("/", 1)[1] for i in test_files)
            purpose = next((i.purpose for i in test_files if i.purpose), "")
            tail = f" — {purpose}" if purpose else ""
            out.append(f"- {len(test_files)} test file(s){tail} :: {names}")
        out.append("")

    out.append("## Build glue and scripts")
    out.append("")
    test_cmake = {
        f.path for f in build
        if f.path.startswith("xboxrecomp/tests/") and f.path.endswith("CMakeLists.txt")
    }
    for info in sorted((f for f in build if f.path not in test_cmake), key=lambda f: f.path):
        out.append(_row(info, 0))
    if test_cmake:
        out.append(
            f"- `xboxrecomp/tests/*/CMakeLists.txt` — {len(test_cmake)} per-test build files "
            "(one `add_executable` + `add_test` each)"
        )
    out.append("")

    if other:
        out.append("## Other files")
        out.append("")
        other_groups: dict[str, list[str]] = {}
        for info in sorted(other, key=lambda f: f.path):
            d = info.path.rsplit("/", 1)[0] if "/" in info.path else "."
            other_groups.setdefault(d, []).append(info.path.rsplit("/", 1)[-1])
        for d in sorted(other_groups):
            out.append(f"- `{d}/` - " + ", ".join(other_groups[d]))
        out.append("")

    out.append("## Generated / local-only (not parsed)")
    out.append("")
    for g in generated:
        out.append(
            f"- `{g['path']}` — {g['files']} file(s), {_fmt_bytes(g['bytes'])}, "
            f"{g['lines']:,} lines; lifted from `default.xbe`, never hand-edited"
        )
    if not generated:
        out.append("- none present in this checkout")
    out.append("")

    missing = [f.path for f in source if not f.purpose]
    if missing:
        out.append("## Files with no purpose line")
        out.append("")
        out.append(
            "Add a one-line header comment (or an entry in `scripts/repo_map_purposes.json`) "
            "and rerun the generator:"
        )
        out.append("")
        by_dir: dict[str, list[str]] = {}
        for p in missing:
            d = p.rsplit("/", 1)[0] if "/" in p else "."
            by_dir.setdefault(d, []).append(p.rsplit("/", 1)[-1])
        for d in sorted(by_dir):
            out.append(f"- `{d}/` - " + ", ".join(sorted(by_dir[d])))
        out.append("")

    return "\n".join(out).rstrip() + "\n"


def render_with_budget(index: dict, max_exports: int, budget_bytes: int,
                       collapse_tests: bool = True) -> tuple[str, dict]:
    """Shrink per-file symbol caps to fit the budget; report what was applied."""
    files = index_to_files(index)
    generated = index["generated"]
    for cap in range(max_exports, 0, -1):
        text = render(files, generated, max_exports=cap, collapse_tests=collapse_tests)
        if len(text.encode()) <= budget_bytes:
            return text, {"max_exports": cap, "collapsed_tests": collapse_tests}
    text = render(files, generated, max_exports=1, collapse_tests=True)
    return text, {"max_exports": 1, "collapsed_tests": True}


# --------------------------------------------------------------------------
# entry point
# --------------------------------------------------------------------------

def search_index(index: dict, term: str, max_symbols: int = 8) -> int:
    """Print the files whose path, exported symbols or purpose contain the term.

    Reads the same index REPO_MAP.md is rendered from, so a search can never
    disagree with the map, and writes nothing.
    """
    needle = term.strip().lower()
    if not needle:
        print("--search needs a term", file=sys.stderr)
        return 2
    files = index_to_files(index)
    hits = 0
    for f in files:
        path_hit = needle in f.path.lower()
        syms = [s for s in f.symbols if needle in s.name.lower()]
        purpose = f.purpose or ""
        purpose_hit = needle in purpose.lower()
        if not (path_hit or syms or purpose_hit):
            continue
        hits += 1
        why = []
        if path_hit:
            why.append("path")
        if syms:
            why.append("symbol")
        if purpose_hit:
            why.append("purpose")
        parts = [f.path, "[" + "/".join(why) + "]"]
        if syms:
            shown = ", ".join(f"{s.name}:{s.line}" for s in syms[:max_symbols])
            extra = len(syms) - max_symbols
            parts.append(shown + (f" (+{extra})" if extra > 0 else ""))
        if purpose:
            parts.append("- " + purpose)
        print("  ".join(parts))
    print(f"{hits} of {len(files)} files match {term!r}")
    return 0


def main(argv: list[str] | None = None) -> int:
    global PURPOSE_LIMIT
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=str(DEFAULT_OUT), help="output path (default REPO_MAP.md)")
    ap.add_argument("--check", action="store_true", help="fail if the output file is stale")
    ap.add_argument("--json", dest="json_out", help="also dump the symbol index as JSON")
    ap.add_argument("--stats", action="store_true", help="print sizes, write nothing")
    ap.add_argument("--max-exports", type=int, default=3, help="symbols shown per file")
    ap.add_argument("--budget-bytes", type=int, default=90000, help="soft cap on output size")
    ap.add_argument("--purpose-chars", type=int, default=PURPOSE_LIMIT,
                    help="longest purpose line kept")
    ap.add_argument("--tests", choices=("collapsed", "detail"), default="collapsed",
                    help="one row per test directory (default) or per test file")
    ap.add_argument("--search", metavar="TERM",
                    help="print files whose path, symbols or purpose contain TERM; writes nothing")
    args = ap.parse_args(argv)

    PURPOSE_LIMIT = args.purpose_chars
    index = build_index()

    if args.search is not None:
        return search_index(index, args.search)

    text, meta = render_with_budget(index, args.max_exports, args.budget_bytes,
                                    collapse_tests=args.tests == "collapsed")
    size = len(text.encode())

    if args.json_out:
        Path(args.json_out).write_text(
            json.dumps(index, indent=1, sort_keys=True), encoding="utf-8"
        )

    if args.stats:
        print(f"files={len(index['files'])} bytes={size} meta={meta}")
        return 0

    out_path = Path(args.out)
    if args.check:
        current = out_path.read_text(encoding="utf-8") if out_path.is_file() else ""
        if current != text:
            print(f"{out_path} is stale; run: python3 scripts/gen_repo_map.py", file=sys.stderr)
            return 1
        print(f"{out_path} is up to date ({size} bytes)")
        return 0

    out_path.write_text(text, encoding="utf-8")
    print(f"wrote {out_path} ({size} bytes, {len(index['files'])} files, {meta})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
