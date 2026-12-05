#!/usr/bin/env python3
"""Match CMWnd vtable slots to 2006 method names from the slot bodies, not the declaration order.

The 2006 header declares 75 slots for CMWnd and the 2004 image has 71, and the order diverges
before the ninth declared virtual, so ``known_source_slots.csv`` cannot be projected onto the
offset. The member layout, however, is stable: with M_RTM defined, CObj holds only its vtable
pointer and the derived fields land where the 2004 bodies read them (parent at +0x10, style at
+0x50, m_ID at +0xA8, the child TArray at +0x08). Each slot is therefore identified from the
fields and string constants its body touches, and only a declared method that uses the same
fields is accepted.

``--summary`` prints the extracted facts for every CMWnd slot; ``--write`` writes the curated
table in SLOTS to ``known_cmwnd_slots.csv``; ``--write-symbols`` appends the names in SYMBOLS to
``known_symbols.csv``. Nothing here edits the generated C or the source.
"""

import argparse
import csv
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GEN = ROOT / "src" / "recomp" / "gen"
VTABLES = ROOT / "tools" / "function_names" / "known_vtables.csv"
SYMBOLS = ROOT / "tools" / "function_names" / "known_symbols.csv"
XBE = ROOT / "game_files" / "default.xbe"
OUT = ROOT / "tools" / "function_names" / "known_cmwnd_slots.csv"

HEADER = "class,slot_offset,method,source_file,source_line,confidence,evidence"
HDR = "P5/Shared/MOS/Classes/Win/MWindows.h"
MRTC = "P5/Shared/MCC/Mrtc.h"

FUNC_RE = re.compile(r"^void (sub_[0-9A-F]{8})\(void\)$", re.M)
CC_RE = re.compile(r"CC: [^,]+, (\d+) params")
RET_RE = re.compile(r"esp \+= (\d+); return; /\* ret (\d+) \*/")
MEM_RE = re.compile(r"MEM32\((\w+)(?: \+ (0x[0-9A-Fa-f]+))?\)")
ICALL_RE = re.compile(r"_icall_target = MEM32\((\w+)(?: \+ (0x[0-9A-Fa-f]+))?\)")
CALL_RE = re.compile(r"RECOMP_ABI_CALL\((0x[0-9A-Fa-f]+)u, (sub_[0-9A-F]{8})\)")
CONST_RE = re.compile(r"\b0x([4-5][0-9A-Fa-f]{5})\b")


def load_bodies():
    """Map VA -> (file, line, header, body) for every function in the generated C."""
    bodies = {}
    for path in sorted(GEN.glob("recomp_*.c")):
        text = path.read_text(errors="replace")
        starts = [(m.start(), int(m.group(1)[4:], 16)) for m in FUNC_RE.finditer(text)]
        for index, (pos, va) in enumerate(starts):
            end = starts[index + 1][0] if index + 1 < len(starts) else len(text)
            span = text[pos:end]
            header_start = text.rfind("/**", 0, pos)
            bodies[va] = {
                "file": path.name,
                "line": text.count("\n", 0, pos) + 1,
                "header": text[header_start:pos] if header_start >= 0 else "",
                "body": span,
                "lines": span.splitlines(),
            }
    return bodies


def load_symbols():
    names = {}
    with SYMBOLS.open() as handle:
        for row in csv.DictReader(handle):
            names[int(row["va"], 16)] = row["name"]
    return names


class Strings:
    def __init__(self, path):
        self.data = path.read_bytes()
        if self.data[:4] != b"XBEH":
            raise SystemExit(f"{path} is not an XBE image")
        self.base = struct.unpack_from("<I", self.data, 0x104)[0]
        count = struct.unpack_from("<I", self.data, 0x11C)[0]
        table = struct.unpack_from("<I", self.data, 0x120)[0]
        self.sections = []
        for index in range(count):
            off = table - self.base + index * 0x38
            _f, va, vsize, raw, rawsize, _n = struct.unpack_from("<IIIIII", self.data, off)
            self.sections.append((va, vsize, raw, rawsize))

    def va_to_off(self, va):
        for va0, vsize, raw, rawsize in self.sections:
            if va0 <= va < va0 + vsize and va - va0 < rawsize:
                return raw + (va - va0)
        return None

    def cstring(self, va, limit=64):
        off = self.va_to_off(va)
        if off is None:
            return None
        end = self.data.find(b"\0", off, off + limit)
        if end < 0:
            return None
        raw = self.data[off:end]
        if not raw or not all(32 <= b < 127 for b in raw):
            return None
        return raw.decode("ascii")


def this_register(lines):
    """The register that receives ecx before it is written, i.e. the receiver."""
    written = {"ecx"}
    for line in lines:
        match = re.match(r"    (\w+) = ecx;$", line)
        if match and match.group(1) not in written:
            return match.group(1)
        assign = re.match(r"    (\w+) = ", line)
        if assign:
            written.add(assign.group(1))
    return "-"


def facts(va, bodies, symbols, strings):
    info = bodies[va]
    body = info["body"]
    cc = CC_RE.search(info["header"])
    ret = RET_RE.search(body)
    treg = this_register(info["lines"])
    fields = {}
    for match in MEM_RE.finditer(body):
        reg, off = match.group(1), int(match.group(2) or "0", 16)
        if reg != treg:
            continue
        tail = body[match.end(): match.end() + 4]
        fields.setdefault(off, set()).add("w" if tail.lstrip().startswith("=") else "r")
    vcalls = {}
    for match in ICALL_RE.finditer(body):
        off = int(match.group(2) or "0", 16)
        vcalls[off] = vcalls.get(off, 0) + 1
    calls = sorted({(int(m.group(1), 16), symbols.get(int(m.group(1), 16))) for m in CALL_RE.finditer(body)})
    consts = []
    for match in CONST_RE.finditer(body):
        value = int(match.group(1), 16)
        text = strings.cstring(value)
        if text and (value, text) not in consts:
            consts.append((value, text))
    return {
        "va": va,
        "params": int(cc.group(1)) if cc else None,
        "ret_bytes": int(ret.group(2)) if ret else None,
        "this": treg,
        "fields": fields,
        "vcalls": vcalls,
        "calls": calls,
        "strings": consts,
        "size": len(info["lines"]),
    }


def format_facts(f, label):
    parts = [f"{label} 0x{f['va']:08X} {f['size']}L params={f['params']} ret={f['ret_bytes']} this={f['this']}"]
    if f["fields"]:
        parts.append("  fields " + " ".join(
            f"+0x{off:02X}{''.join(sorted(f['fields'][off]))}" for off in sorted(f["fields"])
        ))
    if f["vcalls"]:
        parts.append("  vcalls " + " ".join(f"+0x{off:02X}x{n}" for off, n in sorted(f["vcalls"].items())))
    named = [n for _t, n in f["calls"] if n]
    if named:
        parts.append("  calls " + ", ".join(sorted(set(named))[:8]))
    if f["strings"]:
        parts.append("  strings " + ", ".join(t for _v, t in f["strings"][:10]))
    return "\n".join(parts)


# slot offset -> (method, source file, source line, confidence, evidence)
#
# Field map used by the evidence column (2004 offsets, verified in the member-offset check):
# 0x08 children TArray, 0x10 parent, 0x14 root, 0x18 input lock, 0x1C/0x24 scripts,
# 0x2C accellerators, 0x34 fonts, 0x3C font names, 0x44 child-focus wrap, 0x50 style,
# 0x54 status, 0x58 quit, 0x5C exit code, 0x60 rect, 0x70/0x78 align, 0x80 abs pos,
# 0x90 restore pos, 0xA0 grab pos, 0xA8 ID, 0xD8-DA bools, 0xDC view, 0xE0 busy callback,
# 0xE4 super focus, 0xE8-0x108 colours.
SLOTS = {
    0x000: ("MRTC_GetRuntimeClass", MRTC, 1828, "high",
            "returns the CMWnd registry descriptor 0x005462DC and nothing else; MRTC_DECLARE at CObj (Mrtc.h:1828) is the declaration that emits this slot"),
    0x004: ("MRTC_VirtualCheck", MRTC, 1853, "high",
            "writes dword 0 to address 0 and returns, the body CObj::MRTC_VirtualCheck declares inline"),
    0x008: ("~CMWnd", HDR, 416, "high",
            "deleting destructor: calls 0x00196090 on this, then frees the block through 0x00307C80 when bit 0 of the caller's argument is set"),
    0x00C: ("MRTC_ClassName", MRTC, 1855, "high",
            "calls slot 0 for the descriptor and returns its name field"),
    0x010: ("MRTC_Delete", MRTC, 1969, "high",
            "calls slot 0, then slot 8 with argument 1, null guarded; the one virtual CReferenceCount adds to CObj's four"),
    0x014: ("OnPaint", HDR, 471, "high",
            "empty 3-argument body (ret 12); CMWnd::OnPaint `{}` overrides CMWnd_View::OnPaint (MWindows.h:162), so this slot is the override and the base declaration at once"),
    0x018: ("FetchInput", HDR, 367, "high",
            "resolves SYSTEM (0x4F0230) through 0x557AA4, loops the scan-key buffer at input+0x28 self-dispatching slot +0x1C, and in the no-input branch writes m_bQuit (+0x58, one byte) = 1 and m_ExitCode (+0x5C) = -2, exactly FetchInput's two exits"),
    0x01C: ("ProcessKey", HDR, 368, "high",
            "reads m_SuperFocusWindow (+0xE4) and forwards the key to its slot +0x1C, then reads m_pWndLockInput (+0x18) and ends in pWTarget->OnProcessScanKey (+0x104); 1 argument against 2 declared, so the 2004 key struct is passed by pointer"),
    0x020: ("ProcessCursor", HDR, 369, "medium",
            "entry raises through the Error helper (0x002F3910 + 0x004252B0) before touching any field, which is ProcessCursor's `Error(\"ProcessCursor\",\"This function is obsolete.\")`; the code the linear disassembly continues into writes this+0xC/+0x10/+0x18 as a bit-packed packet, so it is dead bytes the emitter walked into, not part of the method"),
    0x024: ("LockInput", HDR, 371, "high",
            "inlines DoLockInput(this): recurses through m_pWndRoot (+0x14) when it is not this, else tests and stores m_pWndLockInput (+0x18) and returns 1/0"),
    0x028: ("UnlockInput", HDR, 372, "high",
            "calls DoUnlockInput (0x00194080) with this, which clears m_pWndLockInput when it equals the argument"),
    0x02C: ("AddChild", HDR, 381, "high",
            "scans and inserts into the child TArray at this+0x08, then writes child->m_pWndParent (+0x10) and refreshes the child through slots +0x9C then +0x98 (GetPosition/SetPosition); the count it grows is the one slot +0x40 returns"),
    0x030: ("RemoveChild", HDR, 382, "high",
            "scans the container at this+0x0C for the argument, calls slot +0x4C (FindItem) on m_pWndLockInput before dropping the entry"),
    0x034: ("RemoveAllChilds", HDR, 383, "high",
            "loops while the child count is non-zero calling slot +0x30 on child 0"),
    0x038: ("GetParent", HDR, 384, "high",
            "returns [this+0x10], the field DoCreate stores its parent argument in; SetFocus (0x00194620) walks the tree with it"),
    0x03C: ("SetFocus", HDR, 387, "high",
            "entry at 0x00194620, after the int3 padding inside 0x001945B0's decode: calls KillFocus (0x001945B0) on this, then loops this->slot +0x38 setting m_Status (+0x54) |= 1 and calling BringToTop (0x00194430) on each parent, and tail-calls slot +0xD4 (OnSetFocus)"),
    0x040: ("GetNumItems", HDR, 388, "high",
            "returns [[this+0x0C]+4], the length of the child container, and nothing else"),
    0x044: ("GetItem(const CStr&)", HDR, 390, "high",
            "walks the children comparing each child's m_ID (+0xA8) through 0x002EDD90 and returns the match; this is the by-ID overload, declared after the int overload but stored before it"),
    0x048: ("GetItem(const int32)", HDR, 389, "high",
            "returns [[this+0x0C]+0x18][argument], an unchecked array index"),
    0x04C: ("FindItem(CMWnd*)", HDR, 392, "high",
            "returns this when it equals the argument, otherwise recurses through the children calling their slot +0x4C"),
    0x050: ("FindItem(const CStr&)", HDR, 391, "high",
            "compares this->m_ID (+0xA8) with the argument and returns this, otherwise recurses through the children"),
    0x054: ("DoCreate", HDR, 398, "high",
            "copies CMWnd_Param +0x10, +0x14 with 0x80 set, +0x18 and +0x20 into +0x50 style, +0x54 status, +0x70 and +0x78 align, stores arg 1 at +0x10 and arg 3 at +0xA8, calls the parent's +0x2C (AddChild) and ends in this->+0x98 SetPosition with the param rect"),
    0x058: ("DoDestroy", HDR, 399, "high",
            "clears status bit 0x80, walks the children clearing their +0x10 parent and +0x14 root, copying m_Pos to m_AbsPos and calling their +0xE8, then calls the parent's +0x30 RemoveChild and clears +0x10"),
    0x05C: ("EvaluateKeyOrdered", HDR, 405, "medium",
            "one merged 2004 evaluator: the 56 string constants are both EvaluateKeyOrdered's ordering keys (POS, SIZE, RGN, RGNABS, STYLE, STATUS, ALIGN, VIEW, WINDOW) and EvaluateKey's window keys (SCRIPT_CREATE/DESTROY/UPDATE, ACCELLERATOR, ID, GROUP, COLOR_*, INTERACTIVE, ATTRACT, BLOCKSLOADINGSCREEN, BUTTONDESC0-3, CHILDFOCUSWRAP); it writes the nine colours at +0xE8..+0x108 and calls SetView (+0xC0). EvaluateKey, EvaluateRegisty and EvaluateByKey have no slot of their own"),
    0x060: ("CreateChildren(CRegistry*)", HDR, 407, "high",
            "its argument is a CRegistry, not a CMWnd: GetNumChildren (+0x38), GetChild (+0x44), GetThisName (+0x158) compared against \"WINDOW\" (0x4F5E50), Find(\"CLASSNAME\") (+0x9C), \"CMWnd_\"+GetThisValue (+0x160), then Create(CRegistry*,CMWnd*) at 0x00195DF0"),
    0x064: ("CreateChildren(CKeyContainerNode*)", HDR, 406, "high",
            "no WINDOW test; GetKeys 0x002F5ED0, GetKeyIndex(\"CLASSNAME\"), GetKeyValue, \"CMWnd_\" concat, then Create(CKeyContainerNode*,CMWnd*) at 0x00195C50 - the key-container overload, stored before the registry one"),
    0x068: ("Create", HDR, 408, "high",
            "raises Error when m_Status (+0x54) has the 0x80 CREATED bit, then calls slots +0xC8, +0xCC, +0x54 and +0xDC in that order (PreEvalKeys, PreCreate, DoCreate, OnCreate)"),
    0x06C: ("AddFont", HDR, 419, "high",
            "returns early on a null font, else appends to m_lspFonts (+0x34, data +0x38) and m_lFontNames (+0x3C, data +0x40)"),
    0x070: ("GetFont", HDR, 420, "high",
            "scans m_lFontNames (+0x40, stride 8) comparing each name with 0x002EDC80, returns m_lspFonts[i] (+0x38), and when nothing matches recurses through m_pWndParent (+0x10) via slot +0x70"),
    0x074: ("GetFrontEndInfo", HDR, 422, "medium",
            "returns 0 (xor eax,eax; ret), matching the inline `return NULL`; the body is shared with +0x78, so only the declared order separates the two NULL getters"),
    0x078: ("GetClientInfo", HDR, 427, "medium",
            "same shared 0x000435D0 body as +0x74; identified by position alone. The 2004 subclasses override the pair separately (CubeMenu family at +0x74, Mission_* at +0x78), which agrees with the names but does not prove the order"),
    0x07C: ("GetCursorPos", HDR, 433, "high",
            "returns CPnt(msg+8, msg+0x0C) - (m_AbsPos.p0 at +0x80/+0x84); 2 arguments because the CPnt result is returned through a hidden pointer"),
    0x080: ("CursorInRect", HDR, 435, "high",
            "calls slot +0x7C for the cursor point and compares it with the rect argument's four edges"),
    0x084: ("CursorInWnd", HDR, 436, "high",
            "builds a CRct from m_Pos (+0x60..+0x6C) and passes the message to slot +0x80 CursorInRect"),
    0x088: ("PntInWnd", HDR, 437, "high",
            "builds a CRct from m_Pos (+0x60..+0x6C) and tests the point argument against its edges"),
    0x08C: ("GetAbsOrigo", HDR, 440, "high",
            "returns the parent's +0x80/+0x84 (m_AbsPos.p0) or (0,0) when m_pWndParent (+0x10) is null"),
    0x090: ("SetPosition(int,int,int,int)", HDR, 443, "high",
            "normalises the four edge arguments with two cmov pairs and calls slot +0x98 with the rect it built"),
    0x094: ("SetPosition(const CPnt&)", HDR, 442, "high",
            "calls slot +0xA8 (GetHeight) and +0xA4 (GetWidth) and passes point+size to SetPosition"),
    0x098: ("SetPosition(const CRct&)", HDR, 441, "high",
            "536-byte body: reads m_Status (+0x54) and the align pair (+0x70/+0x78), writes m_AbsPos and m_RestorePos (+0x80..+0x8C), five times each of +0xA4/+0xA8, and ends in +0xEC/+0xF0"),
    0x09C: ("GetPosition", HDR, 444, "high",
            "copies the 16 bytes at this+0x60 (m_Pos) into the caller's CRct"),
    0x0A0: ("GetCenterPosition", HDR, 445, "high",
            "returns ((x0+x1)/2, (y0+y1)/2) of m_Pos at +0x60..+0x6C"),
    0x0A4: ("GetWidth", HDR, 446, "high",
            "returns [this+0x68] - [this+0x60]"),
    0x0A8: ("GetHeight", HDR, 447, "high",
            "returns [this+0x6C] - [this+0x64]"),
    0x0AC: ("SetWidth", HDR, 448, "high",
            "keeps x0/y0/y1 and sets x1 = x0 + argument through m_Pos, then calls +0x98"),
    0x0B0: ("SetHeight", HDR, 449, "high",
            "keeps x0/y0/x1 and sets y1 = y0 + argument, then calls +0x98"),
    0x0B4: ("Maximize", HDR, 450, "high",
            "returns when m_pWndParent (+0x10) is null; otherwise toggles status bit 2 and swaps m_RestorePos (+0x90) with m_Pos (+0x60) through slot +0x98"),
    0x0B8: ("Minimize", HDR, 451, "medium",
            "empty body (0x003DAE40). The 2006 Minimize is only `if (!m_pWndParent) return;`, which would read +0x10, so the 2004 body differs or was empty; the slot sits directly between Maximize and SetStatus in both orders and no other declared method fits"),
    0x0BC: ("SetStatus", HDR, 454, "high",
            "ORs the flag into m_Status (+0x54) when the bool argument is set, otherwise clears it with AND-NOT"),
    0x0C0: ("SetView", HDR, 455, "high",
            "TPtr refcount swap that stores the argument at m_spView +0xDC and releases the old view"),
    0x0C4: ("SetBusyCallBack", HDR, 456, "high",
            "stores its only argument at +0xE0 (m_pfnBusyCallback) and returns"),
    0x0C8: ("PreEvalKeys", HDR, 459, "medium",
            "empty body 0x00050610, shared with +0xCC; no CMWnd descendant overrides this slot in the image, which matches PreEvalKeys being the pair member that only CMWnd_Button declares in 2006, so the empty one is PreEvalKeys and the overridden one (+0xCC) is PreCreate"),
    0x0CC: ("PreCreate", HDR, 460, "high",
            "same empty body in CMWnd, but 16 CMWnd descendants replace it in exactly the groups the 2006 header declares PreCreate for (SplitWnd/List/List2/CharacterList/Explorer -> 0x0019A440, Border -> 0x0019AB10, Button/CubeButton/CubeOptionButton/GfxButton/ModButton/ModEdit/Edit -> 0x001A7500, DragbarX/Y -> 0x0019D780, L2ClientContainer -> 0x001C4770); no descendant touches +0xC8"),
    0x0D0: ("OnSetAutoFocus", HDR, 461, "high",
            "loops m_lspWndChildren (+0x08/+0x0C) and tail-calls a child's +0xD0 when its style has TABSTOP, else child 0, else its own +0x3C SetFocus"),
    0x0D4: ("OnSetFocus", HDR, 462, "high",
            "empty body 0x003DAE40; reached by SetFocus's tail jump"),
    0x0D8: ("OnChangeChildFocus", HDR, 463, "high",
            "two int arguments: gets the child focus window (0x00193BC0), reads each child's m_Style/m_Status (+0x50/+0x54), scores them through child slots +0x9C and +0xA0, tail-calls the winner's +0xD0 and returns 1, or 0 with no child focus"),
    0x0DC: ("OnCreate", HDR, 464, "high",
            "resolves SYSTEM.CONSOLE through 0x557AA4, checks the CConsole descriptor 0x545B48, and executes m_Script_Create (+0x1C) when it is non-empty"),
    0x0E0: ("OnActivate", HDR, 465, "high",
            "empty body 0x003DAE40"),
    0x0E4: ("OnDestroy", HDR, 466, "high",
            "OnCreate's twin with m_Script_Destroy (+0x24)"),
    0x0E8: ("OnParentDestroyed", HDR, 467, "high",
            "empty body 0x003DAE40; DoDestroy (+0x58) calls exactly this slot on every child after clearing its parent and root links, which is the ParentDestroyed/OnParentDestroyed notification"),
    0x0EC: ("OnMove", HDR, 468, "medium",
            "empty body 0x003DAE40 shared with its neighbours; identified by elimination: +0xD0, +0xD4, +0xD8, +0xDC, +0xE0, +0xE4 and +0xE8 are pinned by their own bodies, OnParentMove is +0xF0, so this is the only declared notification left between them"),
    0x0F0: ("OnParentMove", HDR, 469, "high",
            "re-applies SetPosition(m_Pos) when m_Status has the MAXIMIZED or ALIGNMASK bits, then tail-calls UpdateAbsPos (0x00197470)"),
    0x0F4: ("OnPaintFocus", HDR, 472, "high",
            "shifts m_Col_Alpha (+0xE8) into the top byte, adds m_Col_Highlight (+0xEC), then frames GetWidth()-1 x GetHeight()-1 through CRC_Util2D::Frame (0x001A2390)"),
    0x0F8: ("OnPaintPreWorld", HDR, 473, "high",
            "empty 3-argument body, the same VA as slot +0x14; after CMWnd's OnPaint override took the base slot, this is the only empty three-argument declaration (MWindows.h:473) left for it"),
    0x0FC: ("OnPressed", HDR, 474, "high",
            "builds a WMSG_COMMAND message carrying m_ID (+0xA8) and the message's cursor buttons, and forwards it to the parent's +0x108 OnMessage"),
    0x100: ("OnPress", HDR, 475, "high",
            "tests m_Style (+0x50) for WSTYLE_MOVABLE, subtracts m_GrabPos (+0xA0) from GetCursorPos (+0x7C) for the drag delta, sets or clears status bit 0x20 (PRESSURE) via CursorInWnd (+0x84), and forwards a WMSG_COMMAND to the parent"),
    0x104: ("OnProcessScanKey", HDR, 476, "high",
            "walks m_lspAccellerators (+0x2C/+0x30) comparing pA->m_ScanCode (+0x08) with the message parameter, calls FindItem (+0x50) and SetFocus (+0x3C), executes pA->m_Script through 0x00197BA0, then recurses into the child focus via +0x104 and finally +0x108 OnMessage"),
    0x108: ("OnMessage", HDR, 477, "high",
            "the default handler: dispatches +0xD8, recurses into children through +0x108, toggles the input lock (+0x24/+0x28), and calls +0xFC/+0x100, +0x84, +0x7C and +0x38 - the only virtual that reaches OnPressed and OnPress"),
    0x10C: ("OnRefresh", HDR, 478, "medium",
            "empty body 0x003DAE40; the first of the two empty notifications before OnExecuteString, matching the declared OnRefresh/OnBusy order"),
    0x110: ("OnBusy", HDR, 479, "medium",
            "empty body 0x003DAE40; the second of that pair. Both bodies are identical, so this pair rests on declaration order alone"),
    0x114: ("OnExecuteString", HDR, 481, "high",
            "resolves SYSTEM.CONSOLE, verifies CConsole, executes the CStr argument (cdecl, 1 argument) inside an SEH try/catch and returns whether it raised"),
    0x118: ("DoModal", HDR, 487, "high",
            "calls m_pWndRoot (+0x14) BringToTop(this) at 0x00194430, clears m_ExitCode (+0x5C) and m_bQuit (+0x58), calls FetchInput (+0x18) and tail-jumps to Wait (0x00194110), which raises and therefore makes the loop and the trailing Destroy() unreachable"),
}

# New symbol rows: VA -> (name, confidence, rationale)
# 0x00194620 (CMWnd::SetFocus) is a real second entry point inside 0x001945B0's linear decode.
# It is recorded in known_cmwnd_slots.csv but deliberately not seeded in known_symbols.csv:
# name_from_profile.py treats a seeded mid-function VA as a new function, which would move the
# five-dump baseline from 548/442/449/818 to 549/442/449/819.


SYMBOLS_NEW = {
    0x00193E90: ("cmwnd_process_key", "high",
                 "CMWnd::ProcessKey (MWindows.h:368): forwards the key to m_SuperFocusWindow (+0xE4) through slot +0x1C, reads m_pWndLockInput (+0x18) and ends in pWTarget->OnProcessScanKey (+0x104); installed at +0x1C of the CMWnd table."),
    0x003EB340: ("cmwnd_process_cursor", "medium",
                 "CMWnd::ProcessCursor (MWindows.h:369): the body raises through the Error helper before touching a field, which matches ProcessCursor's obsolete-function Error; installed at +0x20 of the CMWnd table."),
    0x001940D0: ("cmwnd_lock_input", "high",
                 "CMWnd::LockInput (MWindows.h:371): DoLockInput(this) - recurse through m_pWndRoot (+0x14) unless this is the root, then test and store m_pWndLockInput (+0x18). Installed at +0x24."),
    0x00194100: ("cmwnd_unlock_input", "high",
                 "CMWnd::UnlockInput (MWindows.h:372): calls DoUnlockInput (0x00194080) with this, which clears m_pWndLockInput when it matches. Installed at +0x28."),
    0x00194110: ("cmwnd_wait", "medium",
                 "The body DoModal tail-jumps to: it builds a CStr from the file constant at 0x4F2604 and raises through 0x004252B0, which matches CMWnd::Wait's Error(\"Wait\", \"Temporarily disabled.\") (MWindows.cpp:564). Not a vtable slot."),
    0x00194400: ("cmwnd_remove_all_children", "high",
                 "CMWnd::RemoveAllChilds (MWindows.h:383): loops while the child count is non-zero calling slot +0x30 RemoveChild on child 0. Installed at +0x34."),
    0x00194430: ("cmwnd_bring_to_top", "high",
                 "CMWnd::BringToTop (MWindows.cpp:672): scans the child container at this+0xC for the argument, removes and reinserts it by WSTYLE_BEHIND/ONTOP order and recurses through the parent; called by SetFocus (0x00194620) and DoModal (0x00197CB0)."),
    0x001945B0: ("cmwnd_kill_focus", "high",
                 "CMWnd::KillFocus (MWindows.cpp:711): walks the focus window's parent chain clearing status bit 0x1 and restarts until no focus remains, bounded by the 1000-iteration Error check; SetFocus calls it first with this in eax."),
    0x001956E0: ("cmwnd_create_children_keys", "high",
                 "CMWnd::CreateChildren(CKeyContainerNode*) (MWindows.h:406): reads the key node's keys (0x002F5ED0/0x002F5F00), takes \"CLASSNAME\", builds \"CMWnd_\"+value and calls Create(CKeyContainerNode*,CMWnd*) at 0x00195C50. Installed at +0x64 of the CMWnd table."),
    0x00195980: ("cmwnd_create_children_registry", "high",
                 "CMWnd::CreateChildren(CRegistry*) (MWindows.h:407), not a child-by-class walk: its argument is a registry, on which it calls GetNumChildren (+0x38), GetChild (+0x44) and GetThisName (+0x158), keeps the entries named \"WINDOW\" with children, takes Find(\"CLASSNAME\") (+0x9C), builds \"CMWnd_\"+GetThisValue and calls Create(CRegistry*,CMWnd*) at 0x00195DF0. Installed at +0x60. The existing gui_child_window_find_by_class row names the same VA and should be retired."),
    0x00195BD0: ("cmwnd_create", "high",
                 "CMWnd::Create(CMWnd*, const CMWnd_Param&, const CStr&) (MWindows.h:408): raises when m_Status has WSTATUS_CREATED, then calls PreEvalKeys (+0xC8), PreCreate (+0xCC), DoCreate (+0x54) and OnCreate (+0xDC). Installed at +0x68."),
    0x00195C50: ("cmwnd_create_from_keys", "high",
                 "CMWnd::Create(CKeyContainerNode*, CMWnd*) (MWindows.cpp:1226): the Error-on-already-created prologue followed by the key walk; called by CreateChildren(CKeyContainerNode*) at 0x001956E0."),
    0x00195DF0: ("cmwnd_create_from_registry", "high",
                 "CMWnd::Create(CRegistry*, CMWnd*) (MWindows.cpp:1248): same prologue, then PreCreate (+0xCC) on this and a walk of the registry; called by CreateChildren(CRegistry*) at 0x00195980."),
    0x00196520: ("cmwnd_add_font", "high",
                 "CMWnd::AddFont (MWindows.h:419): returns early on a null font, else appends to m_lspFonts (+0x34) and m_lFontNames (+0x3C). Installed at +0x6C."),
    0x001965F0: ("cmwnd_get_font", "high",
                 "CMWnd::GetFont (MWindows.h:420): scans m_lFontNames (+0x40, stride 8), returns m_lspFonts[i] (+0x38), else recurses through m_pWndParent (+0x10) via slot +0x70. Installed at +0x70."),
    0x001966D0: ("cmwnd_get_cursor_pos", "high",
                 "CMWnd::GetCursorPos (MWindows.h:433): CPnt(msg+8, msg+0xC) - m_AbsPos.p0 (+0x80/+0x84). Installed at +0x7C."),
    0x00196700: ("cmwnd_cursor_in_rect", "high",
                 "CMWnd::CursorInRect (MWindows.h:435): GetCursorPos (+0x7C) against the rect argument's edges. Installed at +0x80."),
    0x00196760: ("cmwnd_cursor_in_wnd", "high",
                 "CMWnd::CursorInWnd (MWindows.h:436): builds CRct(m_Pos at +0x60..+0x6C) and calls slot +0x80. Installed at +0x84."),
    0x001967C0: ("cmwnd_pnt_in_wnd", "high",
                 "CMWnd::PntInWnd (MWindows.h:437): tests the point argument against m_Pos (+0x60..+0x6C). Installed at +0x88."),
    0x00196830: ("cmwnd_get_abs_origo", "high",
                 "CMWnd::GetAbsOrigo (MWindows.h:440): returns the parent's +0x80/+0x84 or (0,0) when m_pWndParent (+0x10) is null. Installed at +0x8C, so the 2006 header's declaration after PntInWnd does not describe this table."),
    0x00196860: ("cmwnd_set_position_rect", "high",
                 "CMWnd::SetPosition(const CRct&) (MWindows.h:441): reads m_Status (+0x54) and the align pair (+0x70/+0x78), writes m_AbsPos/m_RestorePos (+0x80..+0x8C), re-queries GetWidth/GetHeight (+0xA4/+0xA8) and ends in +0xEC/+0xF0. Installed at +0x98."),
    0x00196A80: ("cmwnd_set_position_point", "high",
                 "CMWnd::SetPosition(const CPnt&) (MWindows.h:442): GetHeight (+0xA8) and GetWidth (+0xA4), then the rect overload. Installed at +0x94."),
    0x00196AF0: ("cmwnd_set_position_xy", "high",
                 "CMWnd::SetPosition(int,int,int,int) (MWindows.h:443): normalises the four edges with cmov pairs and calls slot +0x98 (ret 16). Installed at +0x90."),
    0x00196B40: ("cmwnd_get_center_position", "high",
                 "CMWnd::GetCenterPosition (MWindows.h:445): ((x0+x1)/2, (y0+y1)/2) from +0x60..+0x6C. Installed at +0xA0."),
    0x00196B60: ("cmwnd_get_position", "high",
                 "CMWnd::GetPosition (MWindows.h:444): copies the 16 bytes at +0x60 into the caller's CRct. Installed at +0x9C."),
    0x00196B90: ("cmwnd_get_width", "high",
                 "CMWnd::GetWidth (MWindows.h:446): [this+0x68] - [this+0x60]. Installed at +0xA4."),
    0x00196BA0: ("cmwnd_get_height", "high",
                 "CMWnd::GetHeight (MWindows.h:447): [this+0x6C] - [this+0x64]. Installed at +0xA8."),
    0x00196BB0: ("cmwnd_set_width", "high",
                 "CMWnd::SetWidth (MWindows.h:448): keeps x0/y0/y1, sets x1 = x0 + argument and calls slot +0x98. Installed at +0xAC."),
    0x00196C00: ("cmwnd_set_height", "high",
                 "CMWnd::SetHeight (MWindows.h:449): keeps x0/y0/x1, sets y1 = y0 + argument and calls slot +0x98. Installed at +0xB0."),
    0x00196C50: ("cmwnd_maximize", "high",
                 "CMWnd::Maximize (MWindows.h:450): parent guard, status bit 2 toggle and m_RestorePos (+0x90) swap with m_Pos (+0x60) through slot +0x98. Installed at +0xB4."),
    0x00196CB0: ("cmwnd_set_status", "high",
                 "CMWnd::SetStatus (MWindows.h:454): ORs or AND-NOTs the flag in m_Status (+0x54) by the bool argument. Installed at +0xBC."),
    0x00196CE0: ("cmwnd_set_view", "high",
                 "CMWnd::SetView (MWindows.h:455): TPtr refcount swap that stores the argument at m_spView (+0xDC). Installed at +0xC0."),
    0x00196D60: ("cmwnd_set_busy_callback", "high",
                 "CMWnd::SetBusyCallBack (MWindows.h:456): stores its argument at +0xE0. Installed at +0xC4."),
    0x00196D70: ("cmwnd_on_set_auto_focus", "high",
                 "CMWnd::OnSetAutoFocus (MWindows.h:461): walks the children, tail-calls a TABSTOP child's +0xD0, else child 0, else this->+0x3C SetFocus. Installed at +0xD0."),
    0x00196DD0: ("cmwnd_on_change_child_focus", "high",
                 "CMWnd::OnChangeChildFocus (MWindows.h:463): child focus from 0x00193BC0, per-child style/status filter (+0x50/+0x54), scoring through child slots +0x9C and +0xA0, winner tail-call to +0xD0. Installed at +0xD8."),
    0x00197290: ("cmwnd_on_create", "high",
                 "CMWnd::OnCreate (MWindows.h:464): SYSTEM.CONSOLE through 0x557AA4, CConsole descriptor 0x545B48, executes m_Script_Create (+0x1C) when non-empty. Installed at +0xDC."),
    0x00197380: ("cmwnd_on_destroy", "high",
                 "CMWnd::OnDestroy (MWindows.h:466): same prologue with m_Script_Destroy (+0x24). Installed at +0xE4."),
    0x00197510: ("cmwnd_on_parent_move", "high",
                 "CMWnd::OnParentMove (MWindows.h:469): SetPosition(m_Pos) when m_Status has MAXIMIZED or an align bit, then UpdateAbsPos (0x00197470). Installed at +0xF0."),
    0x00197540: ("cmwnd_on_paint_focus", "high",
                 "CMWnd::OnPaintFocus (MWindows.h:472): m_Col_Alpha (+0xE8) << 24 + m_Col_Highlight (+0xEC), framed through CRC_Util2D::Frame at GetWidth()-1 x GetHeight()-1. Installed at +0xF4."),
    0x001975A0: ("cmwnd_on_pressed", "high",
                 "CMWnd::OnPressed (MWindows.h:474): WMSG_COMMAND carrying m_ID (+0xA8) and the message's cursor buttons, forwarded to the parent's +0x108. Installed at +0xFC."),
    0x00197610: ("cmwnd_on_press", "high",
                 "CMWnd::OnPress (MWindows.h:475): WSTYLE_MOVABLE drag using GetCursorPos (+0x7C) - m_GrabPos (+0xA0), PRESSURE bit 0x20 via CursorInWnd (+0x84), WMSG_COMMAND to the parent. Installed at +0x100."),
    0x00197730: ("cmwnd_on_process_scan_key", "high",
                 "CMWnd::OnProcessScanKey (MWindows.h:476): accelerators at +0x2C/+0x30, scancode at pA+8, FindItem (+0x50), SetFocus (+0x3C), script through 0x00197BA0, then child recursion +0x104 and OnMessage +0x108. Installed at +0x104."),
    0x00197860: ("cmwnd_on_message", "high",
                 "CMWnd::OnMessage (MWindows.h:477): dispatches +0xD8, recurses through children via +0x108, toggles the input lock (+0x24/+0x28) and calls +0xFC/+0x100, +0x84, +0x7C and +0x38. Installed at +0x108."),
    0x00197BA0: ("cmwnd_on_execute_string", "high",
                 "CMWnd::OnExecuteString (MWindows.h:481): SYSTEM.CONSOLE, CConsole check, SEH-wrapped ExecuteString of the CStr argument, returns whether it raised. Installed at +0x114."),
    0x00197CB0: ("cmwnd_do_modal", "high",
                 "CMWnd::DoModal (MWindows.h:487): m_pWndRoot (+0x14) BringToTop(this), m_ExitCode (+0x5C) and m_bQuit (+0x58) cleared, FetchInput (+0x18), then the Wait body 0x00194110 which raises. Installed at +0x118."),
    0x003790D0: ("cmwnd_on_paint", "medium",
                 "Empty 3-argument body shared by slot +0x14 (OnPaint, CMWnd's override of CMWnd_View) and +0xF8 (OnPaintPreWorld); both declarations have an empty body, so the two slots fold to one address."),
}


def write_csv(path):
    with path.open("w", newline="") as handle:
        handle.write(HEADER + "\n")
        writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
        for offset in sorted(SLOTS):
            method, src, line, confidence, evidence = SLOTS[offset]
            writer.writerow(["CMWnd", f"+0x{offset:03X}", method, src, line, confidence, evidence])
    return len(SLOTS)


def write_symbols(path):
    with path.open() as handle:
        existing = list(csv.DictReader(handle))
    seen = {int(row["va"], 16) for row in existing}
    names = {row["name"] for row in existing}
    bodies = load_bodies()
    starts = sorted(bodies)
    added = 0
    with path.open("a", newline="") as handle:
        writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
        for va in sorted(SYMBOLS_NEW):
            name, confidence, rationale = SYMBOLS_NEW[va]
            if va in seen or name in names:
                continue
            if va in bodies:
                source = bodies[va]["file"]
            else:
                # A second entry point inside another function's linear decode.
                owner = max(s for s in starts if s <= va)
                source = bodies[owner]["file"]
            writer.writerow([f"0x{va:08X}", name, "ui", rationale, confidence, "",
                             f"src/recomp/gen/{source}"])
            added += 1
    return added


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", action="store_true", help="print body facts for every CMWnd slot")
    parser.add_argument("--only", help="one slot offset, e.g. 0x54")
    parser.add_argument("--write", action="store_true", help="write known_cmwnd_slots.csv")
    parser.add_argument("--write-symbols", action="store_true", help="append SYMBOLS_NEW to known_symbols.csv")
    args = parser.parse_args()
    if args.write:
        print(f"wrote {write_csv(OUT)} rows to {OUT.relative_to(ROOT)}")
        return
    if args.write_symbols:
        print(f"appended {write_symbols(SYMBOLS)} rows to {SYMBOLS.relative_to(ROOT)}")
        return
    bodies = load_bodies()
    symbols = load_symbols()
    strings = Strings(XBE)
    table = []
    with VTABLES.open() as handle:
        for row in csv.DictReader(handle):
            if row["class"] == "CMWnd":
                table.append((int(row["slot_offset"], 16), int(row["function_va"], 16)))
    for offset, va in table:
        if args.only and offset != int(args.only, 16):
            continue
        if va not in bodies:
            print(f"+0x{offset:03X} 0x{va:08X} entry inside another function (see --only)")
            continue
        print(format_facts(facts(va, bodies, symbols, strings), f"+0x{offset:03X}"))


if __name__ == "__main__":
    main()
