#!/usr/bin/env python3
"""Second pass over CWClient_Mod's unlabelled slots.

CWClient_Mod's table is CWorld_ClientCore's 319 slots plus 30 overrides plus 54 virtuals of
its own, so most of the gap is inheritance. A slot whose function VA equals the base slot's
VA *is* the base method, and it takes the base label verbatim: no body reading, no order
argument, just the same address in both tables. The rest are read from their bodies here:

  * five of the eight overrides the first pass left (World_Close,
    Net_UnpackClientRegUpdate, World_Init, Net_AddIdleCommand, Con_OpenGameMenu);
  * the tail slot it left (Con_InvMenu), and the demo initial-state pair;
  * the Debug_Render block that CWorld_PhysState contributes at +0x1D0.

``--write`` appends rows the table does not have yet to ``known_cwclient_slots.csv`` and
leaves every existing row alone; ``--write-symbols`` names the observed VAs among the new
rows, in ``known_symbols.csv``. Nothing here edits the generated C, the reference tree or
another tool's CSV.
"""

import argparse
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cmwnd_slots as base

ROOT = base.ROOT
VTABLES = base.VTABLES
SYMBOLS = base.SYMBOLS
OUT = ROOT / "tools" / "function_names" / "known_cwclient_slots.csv"
WORLD = ROOT / "tools" / "function_names" / "known_world_slots.csv"

HEADER = "class,slot_offset,method,source_file,source_line,confidence,evidence"

MOD = "P5/Projects/Main/GameWorld/WClientMod.h"
MOD_CPP = "P5/Projects/Main/GameWorld/WClientMod.cpp"
CORE = "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.h"
PHYS = "P5/Shared/MOS/Classes/GameWorld/WPhysState.h"
PHYS_DBG = "P5/Shared/MOS/Classes/GameWorld/WPhysState_Debug.cpp"

# Slots read here rather than inherited: the body and the 2006 declaration that names it.
# The Debug_Render block is CWorld_PhysState's, at the offsets both world tables give it;
# each body calls +0x1D0 (Debug_GetWireContainer), returns on null, then dispatches to a
# CWireContainer slot whose number rises one vtable entry per declaration.
HAND = {
    0x1D0: ("Debug_GetWireContainer", PHYS, 534, "high",
            "no arguments: loads the object's first word and returns the field at +0x1D0, which is m_spWireContainer (WPhysState.h:336). CWorld_ServerCore +0x1D0 holds the same VA, and every Debug_Render slot below calls it before drawing"),
    0x1D4: ("Debug_RenderWire", PHYS, 538, "high",
            "five arguments: calls +0x1D0, returns when it is null, then calls CWireContainer slot +0x20 with the two points, the colour, the duration and the fade. WPhysState_Debug.cpp:6 is that function; +0x20 is RenderWire, the fourth entry after AllocWire, FreeWire and Create"),
    0x1D8: ("Debug_RenderVertex", PHYS, 539, "high",
            "four arguments: the same GetWireContainer and null test, then container slot +0x24 with one point. WPhysState_Debug.cpp:13; +0x24 is the next entry after RenderWire, which is RenderVertex"),
    0x1DC: ("Debug_RenderVector", PHYS, 540, "high",
            "five arguments: GetWireContainer, then container +0x28 with a point and a vector. WPhysState_Debug.cpp:20; +0x28 is RenderVector, one entry after RenderVertex"),
    0x1E0: ("Debug_RenderMatrix", PHYS, 542, "high",
            "six stack arguments: GetWireContainer, then container +0x2C. Six arguments past the matrix handle is the overload that also takes the three axis colours (WPhysState.h:542), and the four-argument form sits in the next slot calling +0x30"),
    0x1E4: ("Debug_RenderMatrix", PHYS, 541, "high",
            "four arguments: the same call through container +0x30, one entry after the six-argument form. WPhysState_Debug.cpp:27 is the (Mat, Colour, Duration, Fade) overload, so the retail container carries the colours form first and this one second"),
    0x1E8: ("Debug_RenderQuaternion", PHYS, 543, "high",
            "five arguments: GetWireContainer, then container +0x34 with a position and a quaternion. WPhysState_Debug.cpp:41; +0x34 is RenderQuaternion"),
    0x1EC: ("Debug_RenderAxisRot", PHYS, 544, "high",
            "five arguments: the same shape through container +0x38 with a position and an axis-rot. WPhysState_Debug.cpp:48; +0x38 is RenderAxisRot"),
    0x1F0: ("Debug_RenderAABB", PHYS, 546, "medium",
            "four stack arguments (box handle, colour, duration, fade): container +0x3C. A 16-byte argument block is the CBox3Dfp32 overload (WPhysState_Debug.cpp:63), not the two-vector one, and CWorld_ServerCore +0x1F0 holds the same VA with the same reading"),
    0x1F4: ("Debug_RenderAABB", PHYS, 545, "medium",
            "five stack arguments (two vector handles, colour, duration, fade): container +0x40, one entry after the box form. That is the (Min, Max) overload at WPhysState_Debug.cpp:56. Medium because the two AABB forms are reversed against the 2006 header, so position alone cannot separate them and the argument block plus the container offset do"),
    0x1F8: ("Debug_RenderOBB", PHYS, 547, "medium",
            "five stack arguments: container +0x44, the entry after the two AABB forms, which is the slot that takes a position matrix and a vector - Debug_RenderOBB (WPhysState_Debug.cpp:71). Medium: a third RenderAABB(Mat, Box) would have the same argument count, but the 2006 class declares no such overload and OBB is the next declaration after the AABBs"),
    0x1FC: ("Debug_RenderSkeleton", PHYS, 551, "high",
            "five arguments and 567 bytes: walks the skeleton instance's bone array ([argument 2]+0xC, a signed 16-bit index at +0x16 of each bone), multiplies the instance matrix by each bone matrix and calls +0x1D4 (Debug_RenderWire) once per bone. WPhysState_Debug.cpp:112 draws a skeleton exactly that way, and it is the only remaining Debug_Render declaration that loops over a skeleton"),

    0x34C: ("World_Close", MOD_CPP, 304, "high",
            "no arguments: stores the double constant 0x519158 into +0x1730 and +0x1738 (m_Control_LastLookVelUpdate and m_RenderLoadingCounterTime), calls +0x588 (Con_ReleaseAll) and tail-jumps to 0x00221030, the base slot's body. CWClient_Mod::World_Close (WClientMod.cpp:304) is two MakeInvalid calls, Con_ReleaseAll and CWorld_ClientCore::World_Close in that order"),
    0x37C: ("Net_UnpackClientRegUpdate", MOD_CPP, 356, "high",
            "one argument: rejects a delta buffer under 0xB entries, forwards it through the registry at +0x2B4 to 0x001DA320, and then, when m_spWnd (+0x1784) is set, builds the window message 0x202 and calls the window's slot +0x108. CWClient_Mod::Net_UnpackClientRegUpdate (WClientMod.cpp:356) is the base call followed by a WMSG_REGISTRYCHANGED post to m_spWnd and nothing else"),
    0x404: ("World_Init", MOD_CPP, 315, "high",
            "four arguments: calls wclient_core_world_init (0x00221800, the base slot's body), clears the word at +0x1780 (m_RenderLoadingCounter) and then calls +0x270 (OnRegistryChange). CWClient_Mod::World_Init (WClientMod.cpp:315) is the base call, the counter reset and OnRegistryChange"),
    0x458: ("Net_AddIdleCommand", MOD_CPP, 318, "high",
            "no arguments and eight bytes: tail jump to +0x534, AddMoveCmd. CWClient_Mod::Net_AddIdleCommand (WClientMod.cpp:318) is `AddMoveCmd();`"),
    0x4F0: ("Con_OpenGameMenu", MOD_CPP, 2788, "medium",
            "no arguments and five bytes: tail jump to 0x0021ECD0, the base slot's body, which resolves the GAMEMENU window and the cg_* cube sequence. CWClient_Mod::Con_OpenGameMenu ends with the base call; the registry work in the 2006 body (the QUICKMAP key) is compiled out here, so retail is the thunk alone. Medium because the 2006 body is longer than the thunk and only the tail call survives"),
    0x5B4: ("Con_InvMenu", MOD_CPP, 284, "high",
            "eight bytes: tail jump through the object's vtable +0x508, which is SetInventoryWindow. CWClient_Mod::Con_InvMenu (WClientMod.cpp:284) is `SetInventoryWindow(_Name);` and nothing else, and +0x508 is that slot in this same table"),

    0x464: ("Demo_ReadInitialState", CORE, 688, "high",
            "one argument, 1,027 lines: reads the CLIENT, REGISTRY, OBJECTS and CLIENTOBJECTS sections and, in the first and last, calls +0x404 (World_Init) with -1 in the second argument and +0x408 (World_InitClientExecuteObjects). WClient_Demo.cpp:157 does exactly that, and the -1 spawn mask is a literal in that body"),
    0x468: ("Demo_WriteInitialState", CORE, 689, "medium",
            "one argument, 784 lines, the same four section names and no World_Init call: it walks the registry root at +0x2B4 and the object lists to write them. WClient_Demo.cpp:38 is the only caller of Demo_WriteInitialState, and this is the other half of the pair 0x00223750 belongs to. Medium because the writer's 2006 definition is not in the tree, so the pairing rests on the sections and on elimination"),
}

# Observed VAs left unnamed by this pass: VA -> (name, confidence, rationale).
SYMBOLS_NEW = {
    0x00187330: ("cwclient_mod_net_unpack_client_reg_update", "high",
                 "CWClient_Mod::Net_UnpackClientRegUpdate (WClientMod.cpp:356): base call through the registry at +0x2B4, then WMSG_REGISTRYCHANGED to m_spWnd. Installed at +0x37C."),
}


def load_vtables():
    tables = {}
    with VTABLES.open() as handle:
        for row in csv.DictReader(handle):
            tables.setdefault(row["class"], {})[int(row["slot_offset"], 16)] = int(row["function_va"], 16)
    return tables


def base_labels():
    rows = {}
    with WORLD.open() as handle:
        for row in csv.DictReader(handle):
            if row["class"] == "CWorld_ClientCore":
                rows[int(row["slot_offset"], 16)] = row
    return rows


def inherited_rows(tables, known):
    """Slots whose VA equals the base slot's VA and whose base slot is labelled."""
    client = tables["CWClient_Mod"]
    core = tables["CWorld_ClientCore"]
    out = []
    for offset in sorted(client):
        if offset not in core or core[offset] != client[offset]:
            continue
        base_row = known.get(offset)
        if base_row is None:
            continue
        evidence = (f"inherited, same VA 0x{client[offset]:08X} as CWorld_ClientCore +0x{offset:03X} "
                    f"({base_row['method']}): {base_row['evidence']}")
        out.append(["CWClient_Mod", f"+0x{offset:03X}", base_row["method"], base_row["source_file"],
                    base_row["source_line"], base_row["confidence"], evidence])
    return out


def hand_rows():
    return [["CWClient_Mod", f"+0x{offset:03X}", method, source, line, confidence, evidence]
            for offset, (method, source, line, confidence, evidence) in sorted(HAND.items())]


def plan():
    tables = load_vtables()
    rows = inherited_rows(tables, base_labels()) + hand_rows()
    return tables, rows


def write(path, rows):
    """Append the rows the table lacks, leaving every existing line where it is."""
    with path.open() as handle:
        existing = list(csv.DictReader(handle))
    have = {(row["class"], row["slot_offset"]) for row in existing}
    added = []
    for row in sorted(rows, key=lambda row: int(row[1], 16)):
        key = (row[0], row[1])
        if key in have:
            continue
        added.append(row)
        have.add(key)
    with path.open("a", newline="") as handle:
        csv.writer(handle, quoting=csv.QUOTE_MINIMAL).writerows(added)
    return len(added)


def write_symbols(path, tables):
    client = tables["CWClient_Mod"]
    offsets = {}
    for offset, va in client.items():
        offsets.setdefault(va, []).append(offset)
    with path.open() as handle:
        existing = list(csv.DictReader(handle))
    seen = {int(row["va"], 16) for row in existing}
    names = {row["name"] for row in existing}
    bodies = base.load_bodies()
    added = 0
    with path.open("a", newline="") as handle:
        writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
        for va in sorted(SYMBOLS_NEW):
            name, confidence, rationale = SYMBOLS_NEW[va]
            if va in seen or name in names:
                continue
            if va not in bodies or va not in offsets:
                raise SystemExit(f"0x{va:08X} is not a function entry of the table; refusing to seed it")
            writer.writerow([f"0x{va:08X}", name, "ui", rationale, confidence, "",
                             f"src/recomp/gen/{bodies[va]['file']}"])
            added += 1
    return added


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="append new rows to known_cwclient_slots.csv")
    parser.add_argument("--write-symbols", action="store_true", help="append SYMBOLS_NEW to known_symbols.csv")
    parser.add_argument("--summary", action="store_true", help="print the plan without writing")
    args = parser.parse_args()
    tables, rows = plan()
    if args.write:
        print(f"appended {write(OUT, rows)} rows to {OUT.relative_to(ROOT)}")
    elif args.write_symbols:
        print(f"appended {write_symbols(SYMBOLS, tables)} rows to {SYMBOLS.relative_to(ROOT)}")
    else:
        print(f"{len(rows)} rows in the plan")
        for row in rows:
            print(f"{row[1]} {row[2]} {row[4]} {row[5]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
