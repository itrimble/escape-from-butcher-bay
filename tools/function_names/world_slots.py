#!/usr/bin/env python3
"""Match world-core vtable slots to 2006 method names from the slot bodies and the member layout.

The 2006 headers put 326 virtuals on ``CWorld_ClientCore`` and the 2004 image has 319, and the two
tables agree only in places, so ``known_source_slots.csv`` cannot be projected onto the offsets.
What does hold is the member layout: ``M_RTM`` makes ``CObj`` a bare vtable pointer, so the first
data member of the chain lands at +0x04 and every later field is where the 2004 bodies touch it.
``--members`` prints the offsets the constructor (0x0021F950) writes and the bodies that confirm
each one; ``--summary`` prints the fields, calls and string constants of every slot body;
``--ref`` matches a slot's string constants against the 2006 ``.cpp`` files, which brackets the
method even where the declaration order drifts.

``--write`` writes the curated table in ``SLOTS`` to ``known_world_slots.csv``;
``--write-symbols`` appends the names in ``SYMBOLS_NEW`` to ``known_symbols.csv``. Nothing here
edits the generated C, the reference tree or another tool's CSV.
"""

import argparse
import csv
import glob
import os
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cmwnd_slots as base

ROOT = Path(__file__).resolve().parents[2]
GEN = ROOT / "src" / "recomp" / "gen"
VTABLES = ROOT / "tools" / "function_names" / "known_vtables.csv"
SYMBOLS = ROOT / "tools" / "function_names" / "known_symbols.csv"
OUT = ROOT / "tools" / "function_names" / "known_world_slots.csv"
REF = Path("/tmp/sbengine/Source/P5/Shared/MOS/Classes/GameWorld")

HEADER = "class,slot_offset,method,source_file,source_line,confidence,evidence"

HDR_CLIENT_CORE = "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.h"
HDR_CLIENT = "P5/Shared/MOS/Classes/GameWorld/Client/WClient.h"
HDR_PHYS = "P5/Shared/MOS/Classes/GameWorld/WPhysState.h"
HDR_SCRIPT = "P5/Shared/MOS/MSystem/Script/MScript.h"
HDR_CONSOLE = "P5/Shared/MOS/MSystem/Misc/MConsole.h"
HDR_MRTC = "P5/Shared/MCC/Mrtc.h"

# The reference .cpp tree, if it is present. Only used by --ref; never read for offsets.
REF_FILES = sorted(
    glob.glob(str(REF / "Client" / "*.cpp"))
    + glob.glob(str(REF / "WPhysState*.cpp"))
    + glob.glob(str(REF / "Server" / "*.cpp"))
)
DEF_RE = re.compile(
    r"^[A-Za-z_][\w:<>\*&\s]*?\b(CWorld_ClientCore|CWorld_Client|CWorld_PhysState|"
    r"CWorld_ServerCore|CWorld_Server|CWC_\w+)::(~?\w+)\s*\("
)


def load_table(class_name):
    """Ordered (offset, VA) pairs for one class from known_vtables.csv."""
    table = []
    with VTABLES.open() as handle:
        for row in csv.DictReader(handle):
            if row["class"] == class_name:
                table.append((int(row["slot_offset"], 16), int(row["function_va"], 16)))
    return sorted(table)


def ref_index():
    """Map (file, line) -> method for the 2006 .cpp tree."""
    index = []
    for path in REF_FILES:
        lines = Path(path).read_text(errors="replace").splitlines()
        i = 0
        while i < len(lines):
            match = DEF_RE.match(lines[i])
            if match and not lines[i].lstrip().startswith(("//", "*")):
                depth, started, j = 0, False, i
                while j < len(lines):
                    for ch in lines[j]:
                        if ch == "{":
                            depth += 1
                            started = True
                        elif ch == "}":
                            depth -= 1
                    if started and depth == 0:
                        break
                    j += 1
                index.append({"file": os.path.basename(path), "cls": match.group(1),
                              "fn": match.group(2), "start": i + 1, "end": j + 1})
                i = j + 1
            else:
                i += 1
    return index


def ref_candidates(f, index, files):
    """Methods of the 2006 sources whose text contains one of the body's string constants."""
    hits = {}
    for _value, text in f["strings"]:
        if len(text) < 5:
            continue
        for name, lines in files.items():
            for lineno, line in enumerate(lines, 1):
                if text in line:
                    for entry in index:
                        if entry["file"] == name and entry["start"] <= lineno <= entry["end"]:
                            key = f"{entry['cls']}::{entry['fn']}"
                            hits[key] = hits.get(key, 0) + 1
    return sorted(hits.items(), key=lambda kv: -kv[1])


# ---------------------------------------------------------------------------
# Member offsets.  Every row is a field of the CWorld_ClientCore chain that a 2004 body reads or
# writes at that offset; the constructor at 0x0021F950 writes most of them, and the "proved by"
# column names the body that pins the meaning.  Two structural facts fall out of the constructor:
# it installs the secondary-base tables at +0x214 (CXR_EngineClient, 0x502FF0) and +0x218
# (CSubSystem, 0x50F8E0), so sizeof(CWorld_PhysState) is 0x214, and CWorld_ClientCore's own
# members begin at +0x220 because +0x224/+0x22C receive the CStr vtable 0x511238.
MEMBERS = [
    (0x214, "CXR_EngineClient vptr", "0x0021F950 stores 0x502FF0; secondary base"),
    (0x218, "CSubSystem vptr", "0x0021F950 stores 0x50F8E0; secondary base"),
    (0x21C, "CWorld_Client members (m_CurrentRenderTickFrac ..)", "last base field before the core's own"),
    (0x220, "m_pClientRef", "0x0021F950 stores 0; the first core member"),
    (0x224, "m_CmdPrefix (CStr)", "0x0021F950 stores the CStr vtable 0x511238"),
    (0x22C, "m_CmdPrefix_Controls (CStr)", "0x0021F950 stores the CStr vtable 0x511238"),
    (0x234, "m_ClientMode", "GetClientMode 0x0018EAA0 returns it; GetInteractiveState tests 0x40 (WCLIENT_MODE_GUI) on it"),
    (0x238, "m_ClientState", "GetClientState 0x0018EA90 returns it; Refresh 0x0022C1F0 compares it with 3 (WCLIENT_STATE_INGAME)"),
    (0x23C, "m_ChangeLevelState", "0x0021F950 stores 0"),
    (0x240, "m_LastRcvRc", "0x0021F950 stores 0"),
    (0x244, "m_ClientPlayerNr", "0x0021F950 stores 0"),
    (0x248, "m_iPlayerObj", "OnRegistryChange 0x00220EE0 reads the PLAYEROBJ key and stores it here"),
    (0x24C, "m_iGameObj", "OnRegistryChange 0x00220EE0 reads the GAMEOBJ key and stores it here; Game_GetObjectIndex 0x00220ED0 returns it"),
    (0x250, "m_ClientDrawDisable", "0x0021F950 stores 0"),
    (0x254, "m_bShowObjPhys", "0x0021F950 stores 0"),
    (0x258, "m_ShowGraphs", "0x0021F950 stores 0"),
    (0x25C, "m_bPhysRender", "0x0021F950 stores 0"),
    (0x280, "m_LastEngineRefresh (CMTime)", "0x0021F950 stores the double constant 0x518F90"),
    (0x288, "m_spEngine", "0x0021F950 stores 0"),
    (0x28C, "m_MaxRecurseDepth", "0x0021F950 stores 0; Create 0x0021FF80 sets it from XR_MAXRECURSE"),
    (0x290, "m_Precache", "0x0021F950 stores 0"),
    (0x294, "m_Precache_iItem", "0x0021F950 stores 0"),
    (0x298, "m_Precache_nItemsDone", "0x0021F950 stores 0"),
    (0x29C, "m_Precache_nItems", "0x0021F950 stores 0"),
    (0x2AC, "m_Precache_lPrecacheOrder (TArray)", "0x0021F950 stores 0 at +0x2AC and +0x2B0"),
    (0x2B4, "m_pEnv", "0x0021F950 stores 0"),
    (0x2B8, "m_spGameReg", "0x0021F950 runs a TPtr constructor 0x0022E450 on it"),
    (0x2EC, "m_NetRegOut (CWObjectUpdateBuffer)", "second TPtr constructor 0x0022E450; m_NetRegIn is the 0x34-byte block at 0x2B8..0x2EB"),
    (0x320, "m_bSyncOnClientRender", "0x0021F950 stores 0"),
    (0x328, "m_hChannels[WCLIENT_NUMCHANNELS=5]", "0x0021F950 stores 0 at +0x328..+0x338, five dwords"),
    (0x33C, "m_bSound_PosSet", "0x0021F950 stores a byte"),
    (0x340, "m_Sound_VolumeAmbient ..", "0x0021F950 stores 0 at +0x340/+0x344/+0x348/+0x34C/+0x350, the five volume floats"),
    (0x360, "m_Util2D (CRC_Util2D)", "0x0021F950 runs constructor 0x001A09E0 on it"),
    (0x850, "m_bNetShowMsg", "OnRegistryChange 0x00220EE0 reads CL_SHOWMSG and stores it here"),
    (0x16FC, "m_RecMode", "GetRecMode 0x0018EA80 returns it"),
]

# ---------------------------------------------------------------------------
# slot offset -> (method, source file, source line, confidence, evidence)
#
# Only rows whose body pins the method are listed.  The 2006 declaration order is used as a
# hypothesis and quoted only where a body confirms it; the object/physics span between +0x294 and
# +0x4B8 does NOT follow that order closely enough to label by position and is left out.
SLOTS = {
    0x000: ("MRTC_GetRuntimeClass", HDR_MRTC, 1828, "high",
            "returns the CWorld_ClientCore registry descriptor 0x00546C00 and nothing else; the same body shape as every other class's slot 0"),
    0x004: ("MRTC_VirtualCheck", HDR_MRTC, 1853, "high",
            "writes dword 0 to address 0 and returns, the body CObj::MRTC_VirtualCheck declares inline"),
    0x008: ("~CWorld_ClientCore", HDR_CLIENT_CORE, 370, "high",
            "deleting destructor: calls 0x00220440 on this, then frees the block through 0x00307C80 when bit 0 of the caller's argument is set"),
    0x00C: ("MRTC_ClassName", HDR_MRTC, 1855, "high",
            "calls slot 0 for the descriptor and returns its first field, the class name string"),
    0x010: ("MRTC_Delete", HDR_MRTC, 1969, "high",
            "calls slot 0, then slot 8 with argument 1, null guarded; the one virtual CReferenceCount adds to CObj's four"),
    0x014: ("Register", HDR_CLIENT_CORE, 751, "high",
            "registers the console commands: 1492 lines, 31 virtual calls through the register context, and the format strings %scmd<i_expr>, %scmd2<i_expr>,<i_expr>, .. %simpulse<i_expr>, %ssay <str_expr>. WClient_Core.cpp:Register is the only 2006 function holding those strings"),
    0x018: ("AddToConsole", HDR_CONSOLE, 37, "medium",
            "resolves SYSTEM.CONSOLE through the system registry at 0x557AA4 and checks the result against the CConsole descriptor; it and +0x01C are the only two CConsoleClient declarations and the only two slots in this region, and both cores install the same address"),
    0x01C: ("RemoveFromConsole", HDR_CONSOLE, 38, "medium",
            "same shape as +0x018 with the opposite tail, in the order the header declares the pair; shared by the client and server tables, so it is the base implementation and not a core override"),
    0x028: ("IsServer", HDR_CLIENT_CORE, 457, "high",
            "returns false (`xor al,al; ret` at 0x00050600) in the client table and true (0x00048490) in the server table: the two cores hold the two addresses swapped, which is exactly IsServer/IsClient and nothing else in the phys-state header returns a constant"),
    0x02C: ("IsClient", HDR_CLIENT_CORE, 458, "high",
            "returns true in the client table and false in the server table, the mirror of +0x028"),
    0x200: ("Create", HDR_CLIENT_CORE, 372, "high",
            "reads CWC_CreateInfo and sets up the client registries: the strings cl_, cl%d_, pl%d_, USER, SYSTEM, NETREG%d and XR_MAXRECURSE are WClient_Core.cpp:Create (lines 265 and 280), and it writes the create-info fields into the members at +0x220 (m_pClientRef), +0x234 (m_ClientMode), +0x238 (m_ClientState) and +0x244 (m_ClientPlayerNr)"),
    0x204: ("Precache_Init", HDR_CLIENT_CORE, 389, "high",
            "resolves SYSTEM.TEXTURECONTEXT and SYSTEM.WAVECONTEXT and tests XR_MODE, which is WClient_Precache.cpp:Precache_Init (line 41 is the texture-context lookup); five slots later the item-name/progress/status group follows, as declared"),
    0x208: ("Precache_Perform", HDR_CLIENT_CORE, 390, "medium",
            "1644 lines that load resources by name; the string constants hit WClient_Precache.cpp:Precache_Perform, the overload that takes (CRenderContext*, fp32)"),
    0x20C: ("Precache_GetItemName", HDR_CLIENT_CORE, 392, "medium",
            "returns one of the literals \"-\", \"resources\", \"textures\", \"sounds\": the item description Precache_GetItemName builds; the neighbour at +0x208 is the performer and +0x210/+0x214 the numeric progress/status pair"),
    0x210: ("Precache_GetProgress", HDR_CLIENT_CORE, 393, "medium",
            "reads the m_Precache_nItemsDone/m_Precache_nItems counters at +0x298/+0x29C and returns a float; bracketed by the pinned +0x20C and +0x214"),
    0x214: ("Precache_Status", HDR_CLIENT_CORE, 394, "medium",
            "17-line body that returns an integer and touches no other field, the status query; +0x218 is SetViewFlags, which takes the two arguments the next body consumes"),
    0x218: ("SetViewFlags", HDR_CLIENT_CORE, 381, "medium",
            "two arguments, stores the second at +0xC30 and the first at +0xC2C, the m_ViewFlags/m_AspectChange pair SetViewFlags writes"),
    0x21C: ("GetViewFlags", HDR_CLIENT_CORE, 387, "medium",
            "23-line body shared with two later slots (0x000435D0); the only flag getter declared before GetClientMode"),
    0x220: ("GetClientMode", HDR_CLIENT_CORE, 402, "high",
            "returns [this+0x234] and nothing else; GetInteractiveState 0x00220CD0 calls this slot and tests bit 0x40 on the result, which is WCLIENT_MODE_GUI"),
    0x224: ("GetClientState", HDR_CLIENT_CORE, 403, "high",
            "returns [this+0x238]; Refresh 0x0022C1F0 compares this slot's result with 3, WCLIENT_STATE_INGAME"),
    0x228: ("GetRecMode", HDR_CLIENT_CORE, 404, "high",
            "returns [this+0x16FC]; the only mode getter whose field is not one of the +0x234.. block, and 0x16FC is m_RecMode's offset (the demo block's members sit after the last of the base classes' fields)"),
    0x22C: ("GetSplitScreenMode", HDR_CLIENT_CORE, 405, "medium",
            "reads m_ClientState (+0x238) against WCLIENT_STATE_CHANGELEVEL and m_Precache (+0x28C); the declared method in this position that depends on both"),
    0x230: ("GetClientInfo", HDR_CLIENT_CORE, 406, "high",
            "builds a debug string from the literals PRIMARY, MIRROR, \"Client %s\", \"S %d\", \"CWS %d\" and \"Pl %s\": GetClientInfo, the only method that describes the client mode as PRIMARY/MIRROR"),
    0x234: ("CanRenderGame", HDR_CLIENT_CORE, 407, "high",
            "body 0x00048490 is `mov al,1; ret`, returning true; the header documents this slot as the one that returns 'true' unconditionally"),
    0x238: ("GetLastSnapshotTime", HDR_CLIENT_CORE, 409, "medium",
            "returns an 8-byte time through a hidden pointer (1 stack argument, ret 4); it and +0x23C are the two time queries declared between the pinned +0x234 and +0x240"),
    0x23C: ("GetLastCmdTime", HDR_CLIENT_CORE, 410, "medium",
            "same shape as +0x238 and the second of the declared pair; +0x240 is pinned by its body, which closes the range"),
    0x240: ("GetInteractiveState", HDR_CLIENT_CORE, 411, "high",
            "calls slot +0x220 (GetClientMode) and tests WCLIENT_MODE_GUI, then slot +0x224 (GetClientState) against 3, then slot +0xA0 (Game_GetObjectIndex) against 0: the three checks GetInteractiveState makes"),
    0x244: ("HideHud", HDR_CLIENT_CORE, 431, "high",
            "body 0x00050600 is `xor al,al; ret`, returning false; no other declared method in this region returns a constant"),
    0x270: ("OnRegistryChange", HDR_CLIENT_CORE, 439, "high",
            "reads the CL_SHOWMSG, PLAYEROBJ and GAMEOBJ game-registry keys and stores them at +0x850, +0x248 and +0x24C, the three fields those keys name"),
    0x274: ("Registry_GetNum", HDR_CLIENT_CORE, 441, "medium",
            "returns a small constant-sized count and touches nothing else; it opens the registry block that the following four slots continue"),
    0x278: ("Registry_Get", HDR_CLIENT_CORE, 442, "high",
            "shares body 0x00220F80 with +0x28C (Registry_GetNonConst): the const and non-const overloads compile to the same code and the linker folds them, and the two offsets are exactly five slots apart, the number of declarations between them"),
    0x27C: ("Registry_GetRoot", HDR_CLIENT_CORE, 443, "high",
            "shares body 0x00211F10 with +0x290 (Registry_GetRootNonConst) for the same reason; five slots separate the pair, matching GetUser/GetGame/GetEnvironment/GetNonConst between them"),
    0x280: ("Registry_GetUser", HDR_CLIENT_CORE, 444, "medium",
            "sits between the two folded pairs, which fixes the whole run: GetUser, GetGame, GetEnvironment occupy +0x280..+0x288 in declared order"),
    0x284: ("Registry_GetGame", HDR_CLIENT_CORE, 445, "medium",
            "middle of the four registry getters bracketed by the folded pairs at +0x278/+0x27C and +0x28C/+0x290"),
    0x288: ("Registry_GetEnvironment", HDR_CLIENT_CORE, 446, "medium",
            "last of the four, one slot before the folded Registry_GetNonConst"),
    0x28C: ("Registry_GetNonConst", HDR_CLIENT_CORE, 449, "high",
            "same VA as +0x278; the non-const overload of Registry_Get"),
    0x290: ("Registry_GetRootNonConst", HDR_CLIENT_CORE, 450, "high",
            "same VA as +0x27C; the non-const overload of Registry_GetRoot"),
    0x2CC: ("Sound_UpdateVolume", HDR_CLIENT_CORE, 521, "medium",
            "resolves SYSTEM and reads the SND_VOLUMESFX game-registry key (WClient_Sound.cpp:56 is the only 2006 read of it), then passes what it read to slot +0x2D4 and notifies through +0x2E4"),
    0x2D4: ("Sound_SetVolume", HDR_CLIENT_CORE, 524, "medium",
            "three float arguments compared against the three consecutive floats at +0x348/+0x34C/+0x350, stored only where they differ, then a notification through +0x3D4; called by +0x2CC with the values it read from the registry, which is Sound_SetVolume(ambient,sfx,voice). The three fields are the volume trio whichever of the five declared names they carry"),
    0x4EC: ("Con_Set", HDR_CLIENT_CORE, 741, "high",
            "takes two CStr arguments, copies both and forwards them to slot +0x38C (Net_SetClientVar), which is what Con_Set(key,value) does; Con_OpenGameMenu, Con_Name and Con_Team follow it"),
    0x4F0: ("Con_OpenGameMenu", HDR_CLIENT_CORE, 742, "high",
            "opens the in-game menu: builds the GAMEMENU registry string and the cg_cubeseq/cg_rootmenu literals, and calls slots +0x8C, +0x160, +0x224 and +0x278. WClient_Core.cpp:Con_OpenGameMenu is the only 2006 function with those strings"),
    0x4F4: ("Con_Name", HDR_CLIENT_CORE, 748, "high",
            "builds the literal \"NAME\" and passes it with its argument to slot +0x38C (Net_SetClientVar), the client-variable setter"),
    0x4F8: ("Con_Team", HDR_CLIENT_CORE, 749, "high",
            "builds the literal \"TEAM\" and passes it with its argument to slot +0x38C; the last slot of the table"),
}

# New symbol rows: VA -> (name, confidence, rationale)
SYMBOLS_NEW = {
    0x0021F950: ("wclient_core_ctor", "high",
                 "CWorld_ClientCore::CWorld_ClientCore: installs vtable 0x0050F8F0 at [this], the CXR_EngineClient table 0x502FF0 at +0x214 and the CSubSystem table 0x50F8E0 at +0x218, then initialises the members the 2004 bodies read."),
    0x0021EDC0: ("wclient_core_register", "high",
                 "CWorld_ClientCore::Register(CScriptRegisterContext&) (WClient_Core.h:751): registers the console commands, holding %scmd/%scmd2/%scmd3/%scmd4/%simpulse/%ssay format strings and 31 virtual calls through the register context. Installed at +0x014."),
    0x0018EAA0: ("wclient_get_client_mode", "high",
                 "CWorld_ClientCore::GetClientMode (WClient_Core.h:402): returns m_ClientMode at +0x234. Installed at +0x220."),
    0x0018EA90: ("wclient_get_client_state", "high",
                 "CWorld_ClientCore::GetClientState (WClient_Core.h:403): returns m_ClientState at +0x238. Installed at +0x224."),
    0x0018EA80: ("wclient_get_rec_mode", "high",
                 "CWorld_ClientCore::GetRecMode (WClient_Core.h:404): returns m_RecMode at +0x16FC. Installed at +0x228."),
    0x00220BA0: ("wclient_get_split_screen_mode", "medium",
                 "CWorld_ClientCore::GetSplitScreenMode (WClient_Core.h:405): compares m_ClientState (+0x238) with WCLIENT_STATE_CHANGELEVEL and m_Precache (+0x28C). Installed at +0x22C."),
    0x00220BC0: ("wclient_get_client_info", "high",
                 "CWorld_ClientCore::GetClientInfo (WClient_Core.h:406): builds the debug string from PRIMARY, MIRROR, \"Client %s\", \"S %d\", \"CWS %d\" and \"Pl %s\". Installed at +0x230."),
    0x00220CD0: ("wclient_get_interactive_state", "high",
                 "CWorld_ClientCore::GetInteractiveState (WClient_Core.h:411): WCLIENT_MODE_GUI on GetClientMode, WCLIENT_STATE_INGAME on GetClientState, then Game_GetObjectIndex > 0. Installed at +0x240."),
    0x00220ED0: ("world_game_get_object_index", "high",
                 "CWorld_PhysState::Game_GetObjectIndex: returns m_iGameObj at +0x24C, which OnRegistryChange fills from the GAMEOBJ key. Installed at +0x0A0."),
    0x00220EE0: ("wclient_on_registry_change", "high",
                 "CWorld_ClientCore::OnRegistryChange (WClient_Core.h:439): reads CL_SHOWMSG, PLAYEROBJ and GAMEOBJ and stores them at +0x850, +0x248 and +0x24C. Installed at +0x270."),
    0x00220F80: ("wclient_registry_get", "high",
                 "CWorld_ClientCore::Registry_Get / Registry_GetNonConst (WClient_Core.h:442, 449): one folded body, installed at both +0x278 and +0x28C."),
    0x00211F10: ("wclient_registry_get_root", "high",
                 "CWorld_ClientCore::Registry_GetRoot / Registry_GetRootNonConst (WClient_Core.h:443, 450): one folded body, installed at both +0x27C and +0x290."),
    0x0021FF80: ("wclient_core_create", "high",
                 "CWorld_ClientCore::Create(CWC_CreateInfo&) (WClient_Core.h:372): builds the cl_/pl%d_ command prefixes, the NETREG%d keys and sets m_MaxRecurseDepth (+0x28C) from XR_MAXRECURSE. Installed at +0x200."),
    0x002291F0: ("wclient_precache_init", "high",
                 "CWorld_ClientCore::Precache_Init (WClient_Core.h:389): resolves SYSTEM.TEXTURECONTEXT and SYSTEM.WAVECONTEXT and scans XR_MODE. Installed at +0x204."),
    0x0021ECD0: ("wclient_con_open_game_menu", "high",
                 "CWorld_ClientCore::Con_OpenGameMenu (WClient_Core.h:742): opens the GAMEMENU screen through cg_cubeseq/cg_rootmenu. Installed at +0x4F0."),
    0x0021EBF0: ("wclient_con_name", "high",
                 "CWorld_ClientCore::Con_Name (WClient_Core.h:748): sets the \"NAME\" client variable through Net_SetClientVar (+0x38C). Installed at +0x4F4."),
    0x0021EC60: ("wclient_con_team", "high",
                 "CWorld_ClientCore::Con_Team (WClient_Core.h:749): sets the \"TEAM\" client variable through Net_SetClientVar (+0x38C). Installed at +0x4F8."),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--class", dest="cls", default="CWorld_ClientCore",
                        help="class name as spelled in known_vtables.csv")
    parser.add_argument("--summary", action="store_true", help="print body facts for every slot")
    parser.add_argument("--only", help="one slot offset, e.g. 0x2d4")
    parser.add_argument("--ref", action="store_true", help="match string constants against the 2006 sources")
    parser.add_argument("--members", action="store_true", help="print the member-offset check")
    parser.add_argument("--write", action="store_true", help="write known_world_slots.csv")
    parser.add_argument("--write-symbols", action="store_true", help="append SYMBOLS_NEW to known_symbols.csv")
    args = parser.parse_args()

    if args.members:
        print("offset  member  |  proof")
        for off, name, proof in MEMBERS:
            print(f"+0x{off:04X}  {name}\n            {proof}")
        return

    bodies = base.load_bodies()
    symbols = base.load_symbols()
    strings = base.Strings(base.XBE)

    if args.write:
        rows = 0
        with OUT.open("w", newline="") as handle:
            handle.write(HEADER + "\n")
            writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
            for off in sorted(SLOTS):
                method, src, line, confidence, evidence = SLOTS[off]
                writer.writerow(["CWorld_ClientCore", f"+0x{off:03X}", method, src, line,
                                 confidence, evidence])
                rows += 1
        print(f"wrote {rows} rows to {OUT.relative_to(ROOT)}")
        return

    if args.write_symbols:
        with SYMBOLS.open() as handle:
            existing = list(csv.DictReader(handle))
        seen = {int(row["va"], 16) for row in existing}
        names = {row["name"] for row in existing}
        starts = sorted(bodies)
        added = 0
        with SYMBOLS.open("a", newline="") as handle:
            writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
            for va in sorted(SYMBOLS_NEW):
                name, confidence, rationale = SYMBOLS_NEW[va]
                if va in seen or name in names:
                    continue
                source = bodies[va]["file"] if va in bodies else bodies[max(s for s in starts if s <= va)]["file"]
                writer.writerow([f"0x{va:08X}", name, "world", rationale, confidence, "",
                                 f"src/recomp/gen/{source}"])
                added += 1
        print(f"appended {added} rows to {SYMBOLS.relative_to(ROOT)}")
        return

    index = ref_index() if args.ref else []
    files = {}
    if args.ref:
        for path in REF_FILES:
            files[os.path.basename(path)] = Path(path).read_text(errors="replace").splitlines()

    table = load_table(args.cls)
    print(f"{args.cls}: {len(table)} slots")
    for off, va in table:
        if args.only and off != int(args.only, 16):
            continue
        if va not in bodies:
            print(f"+0x{off:03X} 0x{va:08X} entry inside another function")
            continue
        f = base.facts(va, bodies, symbols, strings)
        print(base.format_facts(f, f"+0x{off:03X}"))
        if args.ref:
            for name, count in ref_candidates(f, index, files)[:3]:
                print(f"    ref {name} ({count})")


if __name__ == "__main__":
    main()
