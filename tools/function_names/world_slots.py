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
FIELD = ("class", "slot_offset", "method", "source_file", "source_line", "confidence", "evidence")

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
    # Added by pass 2 from the sound, net and time bodies.  The first two rows supersede the
    # +0x328 m_hChannels and +0x33C m_bSound_PosSet rows above: the sound bodies index five
    # channel handles from +0x330 with m_spSound at +0x32C, and Sound_IsActive tests the byte at
    # +0x344, so the constructor's run of zeroed dwords starts at the channel array rather than
    # at +0x328.
    (0x32C, "m_spSound", "Con_Say/Con_SayTeam forward through the vtable at +0x32C; Sound_SetVolume(hVoice) and Sound_Mute null-check it and call its slots"),
    (0x330, "m_hChannels[WCLIENT_NUMCHANNELS=5]", "Sound_SetSoundContext 0x0022BED0 loops five dwords from this+0x330 calling Chn_Free/Chn_Alloc; Sound_Mute loops the same five"),
    (0x344, "m_bSound_PosSet", "Sound_IsActive 0x0022C1F0 returns false when this byte is zero"),
    (0x354, "m_Sound_VolumeGameMaster", "Sound_SetGameMasterVolume 0x0022C190 compares its argument with this float and stores it"),
    (0x260, "m_HeadLightRange", "Con_HeadLightRange 0x0021EA20 stores its float argument here"),
    (0x268, "m_HeadLightIntensity (CVec3Dfp32)", "Con_HeadLightIntensity 0x0021EA40 stores three float arguments at +0x268/+0x26C/+0x270"),
    (0x6E0, "m_LocalPlayer (CWC_Player)", "Player_GetLocal 0x00220EB0 returns this+0x6E0"),
    (0x808, "m_lspFrameIn (TArray)", "Net_InitUpdateBuffers 0x00224560 and Net_OnMessage_DeltaFrame 0x00225660 walk it"),
    (0x820, "m_iFrameInHead", "Net_OnMessage_DeltaFrame 0x00225660 indexes m_lspFrameIn with it; Net_UnpackGameFrames 0x00224DC0 compares it with the tail"),
    (0x824, "m_iFrameInTail", "Net_UnpackGameFrames 0x00224DC0 and Net_UnpackGameFrame 0x00224D10 advance it modulo the frame count"),
    (0x848, "m_RCon_Password (CStr)", "Con_RCon_Password 0x0021EAB0 assigns its CStr argument here; Con_RCon 0x0021EAD0 copies it into the RCON message"),
    (0x854, "m_bNetLoad", "Con_NetLoad 0x0021E7D0 stores its argument here"),
    (0x870, "m_TimeScale", "Con_TimeScale 0x0021EA90 stores its argument here when non-zero; GetTimeScale 0x00220DA0 returns it"),
    (0x874, "m_SimulationTick", "GetGameTick 0x00220DD0 returns it; GetGameTime 0x00220DE0 converts it with GetGameTickTime"),
    (0x878, "m_RenderTime (CMTime)", "GetRenderTime 0x00220E40 copies the double here into the caller's CMTime"),
    (0x880, "m_RenderTickFrac", "GetRenderTickFrac 0x00220E10 returns it in the non-local branch"),
    (0x884, "m_LocalFrameFraction", "GetRenderTickFrac 0x00220E10 returns it when WCLIENT_MODE_LOCAL is set; Net_OnMessage_LocalFrameFraction 0x002259D0 stores the message payload here"),
    (0xB0C, "m_lspClientObjects (TArray)", "Object_GetCD 0x00226540 and its client-branch siblings index it after subtracting m_ClientObjectBase"),
    (0xB18, "m_lspObjects (TArray)", "Object_GetCD 0x00226540 and its siblings range-check against its length"),
    (0xB20, "m_spNetwork", "Con_NetRate 0x0021E7F0 null-checks it and calls Connection_SetRate on it"),
    (0xB24, "m_hConnection", "Con_NetRate 0x0021E7F0 requires it to be non-negative"),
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
    # -------------------------------------------------------------------
    # Pass 2.  The prefix (phys-state block), the client block past +0x244 and the core block
    # from +0x3D4 to +0x4E8, read from the bodies.  The 2004 table's own block order is not the
    # 2006 declaration order, so each row below is pinned by a field, a string or a call and not
    # by position.
    0x020: ("GetGameTick", "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.cpp", 530, "medium",
            "returns [this+0x874] and nothing else; m_SimulationTick's 2006 accessor is this one-line getter, and +0x024 converts exactly that field"),
    0x024: ("GetGameTime", "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.cpp", 536, "medium",
            "fild [this+0x874] (a tick count), multiplies it by slot +0x254 (GetGameTickTime) and stores a double through the hidden pointer: CMTime::CreateFromTicks(m_SimulationTick, GetGameTickTime()), which is the PHYSSTATE_TICKS_TO_TIME form WPhysState.h:43 still names"),
    0x0A4: ("Object_GetPosition", HDR_PHYS, 422, "high",
            "pObj = slot +0x90 (Object_GetCD); returns pObj+0xD8 (the third row of the object's m_Pos) or the global zero vector at 0x557E40 when pObj is null, which is Object_GetPosition's CVec3Dfp32::GetMatrixRow(pObj->m_Pos,3)"),
    0x0A8: ("Object_GetPositionMatrix", HDR_PHYS, 424, "high",
            "same GetCD call; returns pObj+0xA8 (m_Pos itself) or this+0xC (m_Unit), the two returns of Object_GetPositionMatrix"),
    0x0AC: ("Object_GetVelocity", HDR_PHYS, 425, "high",
            "same GetCD call; returns pObj+0x54 (m_PhysVelocity.m_Move, twelve bytes before m_Rot) or the zero vector at 0x557E40"),
    0x0B0: ("Object_GetVelocityMatrix", HDR_PHYS, 426, "medium",
            "calls slot +0x90 (Object_GetCD) and then returns this+0xC (m_Unit) on both paths, which is the 2004 form of Object_GetVelocityMatrix's two `return m_Unit` branches"),
    0x0B4: ("Object_GetRotVelocity", HDR_PHYS, 427, "high",
            "same GetCD call; returns pObj+0x44 or the global at 0x557E4C, which is twelve bytes past the zero vector: g_UnitRot"),
    0x0BC: ("Object_SetPhysics", HDR_PHYS, 430, "medium",
            "copies the sixteen dwords at pObj+0xA8 into a local matrix, writes the caller's three floats into its fourth row, then calls slots +0x54 (Phys_IntersectWorld) and +0x64 (Phys_InsertPosition) and assigns both m_PhysState and the local matrix: Object_SetPhysics(_iObj, _PhysState, const CVec3Dfp32&)"),
    0x0C0: ("Object_SetPhysics", HDR_PHYS, 429, "medium",
            "copies the caller's sixteen-dword CMat4Dfp32 argument into pObj+0x68 (m_LocalPos) instead of editing the object's own matrix, which is the (CMat4Dfp32&) overload rather than the vec3 one at +0x0BC; same Phys_IntersectWorld/Phys_InsertPosition pair"),
    0x0C4: ("Object_SetPhysics_DoNotify", HDR_PHYS, 433, "medium",
            "the shared Error raiser 0x003EB340 (the body the CMWnd pass named for ProcessCursor) and nothing else: Object_SetPhysics_DoNotify is the only SetPhysics overload whose 2006 body is a single Error call, and the three real setters are at +0x0B8/+0x0BC/+0x0C0"),
    0x248: ("GetTime", HDR_CLIENT, 159, "medium",
            "converts a 64-bit rdtsc reading scaled by the timer frequency at [system+0x14] into a CMTime through the hidden pointer, which is GetTime's CMTime Snapshot; the first of the ten time/player slots in front of OnRegistryChange"),
    0x24C: ("GetTimeScale", "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.cpp", 511, "medium",
            "returns the float at +0x870, and +0x250 divides slot +0x254's constant by that same field: m_TimeScale, which Con_TimeScale 0x0021EA90 also writes"),
    0x250: ("GetGameTickRealTime", "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.cpp", 517, "medium",
            "returns slot +0x254 (GetGameTickTime) divided by [this+0x870] (m_TimeScale), which is GetGameTickRealTime's GetGameTickTime() / m_TimeScale"),
    0x254: ("GetGameTickTime", "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.cpp", 523, "high",
            "returns the float constant at 0x518FE8 and reads no field; the 2006 definition is `return (1.0f / 20.0f)`, and +0x250, +0x260 and +0x024 all multiply or divide by it"),
    0x258: ("GetRenderTickFrac", "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.cpp", 543, "high",
            "if m_RecMode (+0x16FC) != 2 and slot +0x220 (GetClientMode) has bit 0x80 (WCLIENT_MODE_LOCAL) set it returns [this+0x884], otherwise [this+0x880]: the commented-out 2006 body is `if (m_RecMode != 2 && GetClientMode() & WCLIENT_MODE_LOCAL) return m_LocalFrameFraction; else return m_RenderTickFrac;`"),
    0x25C: ("GetRenderTime", HDR_CLIENT, 164, "medium",
            "copies the CMTime at +0x878 into the caller's CMTime; GetRenderTime is `return m_RenderTime`, and +0x258 reads the neighbouring render-tick fields"),
    0x260: ("GetInterpolateTime", HDR_CLIENT, 165, "high",
            "returns slot +0x258 (GetRenderTickFrac) times the 0.05 constant: GetInterpolateTime is `GetRenderTickFrac() * GetGameTickTime()`"),
    0x264: ("GetModeratedFramePeriod", HDR_CLIENT, 166, "medium",
            "returns the single float at +0x840 and nothing else, the shape of `return m_FramePeriod`; last of the four time getters that the header declares after GetRenderTime"),
    0x268: ("Player_GetLocal", HDR_CLIENT, 169, "high",
            "returns this+0x6E0, an address inside the object: Player_GetLocal is `return &m_LocalPlayer`"),
    0x26C: ("Player_GetLocalObject", HDR_CLIENT, 170, "high",
            "returns [this+0x248], the field OnRegistryChange fills from the PLAYEROBJ key: Player_GetLocalObject is `return m_iPlayerObj`"),
    0x294: ("IsClientObject", HDR_CLIENT, 189, "high",
            "one compare of the argument against [this+0xB1C] and a return of the flag: IsClientObject is `return _iObj >= m_ClientObjectBase`"),
    0x298: ("Object_GetCD", HDR_CLIENT, 191, "high",
            "same body as the phys-state +0x090 (0x00226540, folded): the m_ClientObjectBase split, the TArray length checks and the m_iClass/m_iObject null tests"),
    0x29C: ("Object_Get", HDR_CLIENT, 192, "medium",
            "both branches of the GetCD split rather than one, and the returned pointer is handed back without the active-client-copy step: Object_Get, which the table stores before Object_GetFirstCopy (0x00226690, the objects-only branch, sits at +0x2A0)"),
    0x2A4: ("ClientObject_Get", HDR_CLIENT, 194, "medium",
            "indexes the client-object side only (this+0xB08 with the m_ClientObjectBase subtraction) and returns the entry; the name already recorded for 0x0018E970 in known_symbols.csv"),
    0x2C0: ("Object_SetBox", HDR_CLIENT, 208, "high",
            "the shared Error raiser 0x003EB340 and nothing else, which is Object_SetBox's whole 2006 body (`Error(\"Object_SetBox\", \"Not implemented.\")`); the header marks the slot // N/A"),
    0x2D0: ("Sound_SetVolume", HDR_CLIENT, 230, "high",
            "null-checks m_spSound (+0x32C) and calls one of its slots with both arguments, the one-line body of Sound_SetVolume(int _hVoice, fp32 _Volume)"),
    0x2D8: ("Sound_SetGameMasterVolume", HDR_CLIENT, 219, "high",
            "compares its float argument with [this+0x354], stores it when it differs and then calls slot +0x3D4 (Sound_UpdateVolume): Sound_SetGameMasterVolume exactly"),
    0x2DC: ("Sound_Reset", HDR_CLIENT, 221, "high",
            "guards on m_spSound, calls slot +0x2E4 (Sound_KillVoices) and then MultiStream_Stop on the context, the two statements of Sound_Reset"),
    0x2E0: ("Sound_Mute", HDR_CLIENT, 222, "high",
            "guards on m_spSound and calls one context slot for each of the five channel handles at +0x330..+0x340 with the bool argument: the Chn_Mute loop the 2006 build has commented out"),
    0x2E4: ("Sound_KillVoices", HDR_CLIENT, 223, "high",
            "loops m_lspObjects.Len()+m_lspClientObjects.Len() calling slot +0x2F8 (Sound_Kill) on each index, clears the directional and tracking voice handles, then calls a context slot five times for the channel array"),
    0x2E8: ("Sound_Global", HDR_CLIENT, 224, "high",
            "five arguments, returns -1 early when m_spSound or slot +0x3D8 (Sound_IsActive) is false, then resolves the sound description through m_spMapData (+0x210): Sound_Global(_iChannel, _iSound, _Volume, _bLoop, _Delay)"),
    0x2EC: ("Sound_At", HDR_CLIENT, 226, "medium",
            "seven arguments forwarded unchanged to 0x0022C740 (Sound_Play) with a constant -1 in the object slot and no map lookup, which is the CSC_SFXDesc* overload of Sound_At; it is the only one of the three that does not touch m_spMapData"),
    0x2F0: ("Sound_At", HDR_CLIENT, 225, "medium",
            "seven arguments, resolves m_spMapData (+0x210) through 0x0002BA80 (GetResource_SoundDesc) and forwards to 0x0022C740 with the caller's position: the (int _iSound) overload of Sound_At"),
    0x2F4: ("Sound_On", HDR_CLIENT, 227, "medium",
            "seven arguments, resolves the sound description like +0x2F0 but forwards a zeroed local CVec3Dfp32 as the position, which is Sound_On's `CVec3Dfp32 Dummy = 0.0f`"),
    0x2F8: ("Sound_Kill", HDR_CLIENT, 229, "high",
            "fetches the object with slot +0x298 (Object_GetCD), destroys and clears the two voice handles at pObj+0x19C/+0x1A0, then destroys and clears pObj+0x1A8: Sound_Kill's m_hVoice loop plus the dialogue voice"),
    0x354: ("World_SetModel", HDR_CLIENT, 269, "medium",
            "two arguments, resolves SYSTEM.SURFACECONTEXT, creates the wallmark context and then MRTC_SAFECREATEOBJECTs CXR_TriangleMeshDecalContainer and relinks every object: the tail of World_SetModel (WClient_Core.cpp:1144 is its relink loop)"),
    0x370: ("Net_UnpackClientUpdate", HDR_CLIENT, 282, "high",
            "two arguments and the only body in the table holding the TIMESCALE key (WClient_Net.cpp:296), read under m_spGameReg; the header declares Net_UnpackClientUpdate(CWObjectUpdateBuffer*, int) as this class's override"),
    0x3A4: ("Debug_GetWireContainer", HDR_PHYS, 534, "high",
            "resolves GAMECONTEXT.CLIENT.WIRECONTAINER and CWireContainer through the system registry and returns the capture container: the only body in the table that resolves those keys"),
    0x3D4: ("Sound_UpdateVolume", HDR_CLIENT_CORE, 521, "high",
            "guards on m_spSound and calls one context slot five times, once per channel handle at +0x330..+0x340 with a product of a volume float and m_Sound_VolumeGameMaster (+0x354): the Chn_SetVolume loop of Sound_UpdateVolume"),
    0x3D8: ("Sound_IsActive", HDR_CLIENT_CORE, 538, "medium",
            "returns false unless m_bSound_PosSet (+0x344), m_ClientState (+0x238) == 3 (WCLIENT_STATE_INGAME) and slot +0x214 (Precache_Status) == 0: the three tests Sound_IsActive makes, with the 2004 build already holding m_bSound_PosSet rather than deriving it"),
    0x404: ("World_Init", HDR_CLIENT_CORE, 601, "high",
            "four arguments (nObj, nRc, WName, SpawnMask) and the WORLDS\\%s.XW / OBJECTATTRIBS / NETREG%d strings of WClient_Core.cpp's World_Init, plus the m_spWData and registry stores the same function makes"),
    0x408: ("World_InitClientExecuteObjects", HDR_CLIENT_CORE, 602, "high",
            "writes the single field +0xB1C (m_ClientObjectBase) and nothing else, which is World_InitClientExecuteObjects' `m_ClientObjectBase = 0`; Net_OnMessage_World (+0x428) calls it right after World_Init"),
    0x410: ("Local_InitQueues", HDR_CLIENT_CORE, 613, "high",
            "no arguments, holds the CL_LOCALMSGBUFFER key (WClient_Net.cpp:28) and builds the two local queues: Local_InitQueues"),
    0x414: ("Net_InitUpdateBuffers", HDR_CLIENT_CORE, 624, "medium",
            "no arguments; it is the first of the three slots Net_OnMessage_DeltaFrame (+0x438) calls and the only one of them that does not reach Net_UnpackClientUpdate, which is Net_InitUpdateBuffers' position in DeltaFrame's body"),
    0x418: ("Net_UnpackGameFrame", HDR_CLIENT_CORE, 628, "medium",
            "advances one frame (compares the head and tail at +0x820/+0x824, calls slot +0x370 exactly once and clears the buffer): Net_UnpackGameFrame, whose loop form is Net_FlushGameFrames"),
    0x41C: ("Net_UnpackGameFrames", HDR_CLIENT_CORE, 629, "high",
            "no arguments, and it branches on slot +0x228 (GetRecMode) against 2 and slot +0x220 (GetClientMode) against WCLIENT_MODE_LOCAL before calling slot +0x418 twice: the two mode tests that open Net_UnpackGameFrames"),
    0x424: ("Net_OnMessage_Sound", HDR_CLIENT_CORE, 640, "medium",
            "one message argument, first target of the dispatcher at +0x454, and it resolves the sound through m_spMapData (+0x210): the WPACKET_SOUND case"),
    0x428: ("Net_OnMessage_World", HDR_CLIENT_CORE, 641, "high",
            "reads the object and resource counts out of the message, calls slot +0x7C (World_Close), +0x408 (World_InitClientExecuteObjects) and +0x404 (World_Init), then writes m_ClientState (+0x238) = 1, m_LastRcvRc (+0x240) = 0 and m_Precache (+0x28C) = 0: Net_OnMessage_World end to end"),
    0x42C: ("Net_OnMessage_ResourceID", HDR_CLIENT_CORE, 642, "high",
            "requires m_ClientState (+0x238) == 1 and m_spMapData (+0x210), reads a 16-bit id and a string from the message and stores the id at +0x240 (m_LastRcvRc) before calling m_spMapData->SetResource: Net_OnMessage_ResourceID"),
    0x430: ("Net_OnMessage_DoPrecache", HDR_CLIENT_CORE, 643, "high",
            "requires m_ClientState == 1, resolves SYSTEM and reads the environment key rs_preload_textures against the literal \"1\", calls slot +0x204 (Precache_Init) and then sets m_ClientState = 2 (WCLIENT_STATE_PRECACHE)"),
    0x434: ("Net_OnMessage_EnterGame", HDR_CLIENT_CORE, 644, "high",
            "returns unless m_ClientState (+0x238) is 1 or 2, then writes 3 (WCLIENT_STATE_INGAME) and refreshes the two frame-time stamps through the same rdtsc path as GetTime: Net_OnMessage_EnterGame"),
    0x438: ("Net_OnMessage_DeltaFrame", HDR_CLIENT_CORE, 645, "high",
            "calls slot +0x414, then adds the packet to m_lspFrameIn (+0x808) at index m_iFrameInHead (+0x820) and on a complete frame calls +0x418 and +0x41C: Net_OnMessage_DeltaFrame"),
    0x43C: ("Net_OnMessage_DeltaRegistry", HDR_CLIENT_CORE, 646, "high",
            "adds the packet to the registry buffer, clears it through slot +0x37C (Net_UnpackClientRegUpdate) and then calls slot +0x270 (OnRegistryChange), the exact three statements of Net_OnMessage_DeltaRegistry"),
    0x440: ("Net_OnMessage_Command", HDR_CLIENT_CORE, 647, "high",
            "resolves SYSTEM.CONSOLE and calls three of its slots inside the SEH frame with the message text, which is Net_OnMessage_Command's pCon->ExecuteString(Cmd)"),
    0x444: ("Net_OnMessage_ObjNetMsg", HDR_CLIENT_CORE, 648, "medium",
            "requires m_ClientState == 3, parses a message type and object index and forwards to an object fetched through slot +0x298: the object-addressed case"),
    0x448: ("Net_OnMessage_NullObjNetMsg", HDR_CLIENT_CORE, 649, "high",
            "requires m_ClientState == 3 and m_spMapData (+0x210), parses a message type and a class index, and calls m_spMapData->GetResource_Class's callback with a null object: Net_OnMessage_NullObjNetMsg"),
    0x44C: ("Net_OnMessage_Pause", HDR_CLIENT_CORE, 650, "high",
            "returns when the message is shorter than one byte, reads the byte and passes it to a virtual (World_Pause): the whole of Net_OnMessage_Pause"),
    0x450: ("Net_OnMessage_LocalFrameFraction", HDR_CLIENT_CORE, 652, "high",
            "loads the 32-bit payload at message+2 and stores it at [this+0x884], which is m_LocalFrameFraction, one of the three fields GetRenderTickFrac reads"),
    0x454: ("Net_OnProcessMessage", HDR_CLIENT_CORE, 655, "high",
            "a 202-line dispatcher that calls twelve slots in a row, +0x424 through +0x450, one per message type and returns a bool: Net_OnProcessMessage, whose switch has twelve compiled cases in this build"),
    0x480: ("GetCmdDeltaTime", HDR_CLIENT_CORE, 704, "high",
            "no arguments, and every one of the eight Con_Cmd* slots calls it to build the timestamp they pass on: GetCmdDeltaTime"),
    0x484: ("AddCmd", HDR_CLIENT_CORE, 706, "high",
            "one argument; the four plain Con_Cmd* slots (+0x48C..+0x498) call it and the four forced ones call +0x488 instead"),
    0x488: ("AddCmd_Forced", HDR_CLIENT_CORE, 707, "high",
            "the forced twin of +0x484: the Con_Cmd*_Forced slots at +0x49C..+0x4A8 call it"),
    0x48C: ("Con_Cmd", HDR_CLIENT_CORE, 711, "high",
            "one argument, calls slot +0x480 (GetCmdDeltaTime) and +0x484 (AddCmd); the eight consecutive slots +0x48C..+0x4A8 take one, two, three and four arguments twice over, which is Con_Cmd/Con_Cmd2/Con_Cmd3/Con_Cmd4 and their _Forced twins"),
    0x490: ("Con_Cmd2", HDR_CLIENT_CORE, 712, "high",
            "two arguments, same GetCmdDeltaTime + AddCmd pair as +0x48C"),
    0x494: ("Con_Cmd3", HDR_CLIENT_CORE, 713, "high",
            "three arguments, same GetCmdDeltaTime + AddCmd pair"),
    0x498: ("Con_Cmd4", HDR_CLIENT_CORE, 714, "high",
            "four arguments, same GetCmdDeltaTime + AddCmd pair"),
    0x49C: ("Con_Cmd_Forced", HDR_CLIENT_CORE, 716, "high",
            "one argument, GetCmdDeltaTime then slot +0x488 (AddCmd_Forced)"),
    0x4A0: ("Con_Cmd2_Forced", HDR_CLIENT_CORE, 717, "high",
            "two arguments, GetCmdDeltaTime then slot +0x488"),
    0x4A4: ("Con_Cmd3_Forced", HDR_CLIENT_CORE, 718, "high",
            "three arguments, GetCmdDeltaTime then slot +0x488"),
    0x4A8: ("Con_Cmd4_Forced", HDR_CLIENT_CORE, 719, "high",
            "four arguments, GetCmdDeltaTime then slot +0x488"),
    0x4AC: ("Con_NetLoad", HDR_CLIENT_CORE, 724, "high",
            "stores its argument at [this+0x854], the dword next to m_bNetShowMsg: Con_NetLoad is `m_bNetLoad = _v`"),
    0x4B0: ("Con_NetShowMsg", HDR_CLIENT_CORE, 725, "high",
            "stores its argument at [this+0x850], which OnRegistryChange also fills from the CL_SHOWMSG key: `m_bNetShowMsg = _v`"),
    0x4B4: ("Con_NetRate", HDR_CLIENT_CORE, 726, "high",
            "requires m_spNetwork (+0xB20) and m_hConnection (+0xB24) >= 0, range-checks the argument against 500 and 1000000, then sets the NET_RATE environment key and sends the \"RATE\" client variable as \"%d\": Con_NetRate, the only body with those four literals"),
    0x4B8: ("Con_NoDraw", HDR_CLIENT_CORE, 727, "high",
            "stores its argument at [this+0x250]: `m_ClientDrawDisable = _v`"),
    0x4BC: ("Con_Say", HDR_CLIENT_CORE, 728, "high",
            "builds a message with type byte 0x1A and the 16-bit channel 0 and calls slot +0x380 (Net_PutMsg): Con_Say"),
    0x4C0: ("Con_SayTeam", HDR_CLIENT_CORE, 729, "high",
            "the same body as +0x4BC with the 16-bit channel set to 1: Con_SayTeam"),
    0x4C4: ("Con_ShowObjPhys", HDR_CLIENT_CORE, 730, "high",
            "stores its argument at [this+0x254]: `m_bShowObjPhys = _v`"),
    0x4C8: ("Con_ShowGraphs", HDR_CLIENT_CORE, 731, "high",
            "stores its argument at [this+0x258]: `m_ShowGraphs = _v`"),
    0x4CC: ("Con_PerfGraph", HDR_CLIENT_CORE, 732, "medium",
            "an empty three-instruction body (0x00050610, shared with +0x3F4/+0x3F8), which is Con_PerfGraph with per-graph support compiled out; it sits between the two pinned setters +0x4C8 (m_ShowGraphs) and +0x4D0 (m_bPhysRender)"),
    0x4D0: ("Con_PhysRender", HDR_CLIENT_CORE, 733, "high",
            "stores its argument at [this+0x25C]: `m_bPhysRender = _v`"),
    0x4D4: ("Con_HeadLightRange", HDR_CLIENT_CORE, 734, "high",
            "moves its float argument into [this+0x260], the float Con_TimeScale and the time getters leave alone"),
    0x4D8: ("Con_HeadLightIntensity", HDR_CLIENT_CORE, 735, "high",
            "three float arguments stored consecutively at +0x268/+0x26C/+0x270, the CVec3Dfp32 that follows m_HeadLightRange"),
    0x4DC: ("Con_TimeScale", HDR_CLIENT_CORE, 736, "high",
            "stores its float argument at [this+0x870] when it is non-zero: Con_TimeScale's guard, and m_TimeScale is the field GetTimeScale 0x00220DA0 returns"),
    0x4E0: ("Con_RCon_Password", HDR_CLIENT_CORE, 737, "high",
            "assigns its CStr argument to the CStr at [this+0x848] through 0x002F1640 and returns"),
    0x4E4: ("Con_RCon", HDR_CLIENT_CORE, 738, "high",
            "builds a message with type byte 0x13 that carries m_RCon_Password (+0x848) and calls slot +0x380 (Net_PutMsg): Con_RCon, the remote-control command"),
    0x4E8: ("Con_AddBufferSkip", HDR_CLIENT_CORE, 739, "medium",
            "takes an int and forwards it to the engine's vertex-buffer slot (0x0021EB50 reads the engine at +0x284 and calls its slot +0xB4): Con_AddBufferSkip"),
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
    # -------------------------------------------------------------------
    # Pass 2: the prefix, the client block past +0x244 and the core block from +0x3D4 to +0x4E8.
    # 0x00226500 (IsClientObject), 0x00226540 (Object_GetCD), 0x0018E970 (ClientObject_Get) and
    # 0x003EB340 (the shared Error raiser) are already seeded by earlier passes and are skipped.
    0x00220DD0: ("wclient_get_game_tick", "medium",
                 "CWorld_ClientCore::GetGameTick (WClient_Core.cpp:530 in the commented-out block): returns m_SimulationTick at +0x874. Installed at +0x020 of the phys-state block."),
    0x00220DE0: ("wclient_get_game_time", "medium",
                 "CWorld_ClientCore::GetGameTime (WClient_Core.cpp:536): CMTime::CreateFromTicks(m_SimulationTick, GetGameTickTime()) through slot +0x254. Installed at +0x024."),
    0x0020D170: ("world_phys_object_get_position", "high",
                 "CWorld_PhysState::Object_GetPosition (WPhysState.h:422): Object_GetCD + the third row of m_Pos at pObj+0xD8, else g_ZeroVec. Installed at +0x0A4."),
    0x0020D1A0: ("world_phys_object_get_position_matrix", "high",
                 "CWorld_PhysState::Object_GetPositionMatrix (WPhysState.h:424): pObj+0xA8 (m_Pos) or m_Unit at this+0xC. Installed at +0x0A8."),
    0x0020D1D0: ("world_phys_object_get_velocity", "high",
                 "CWorld_PhysState::Object_GetVelocity (WPhysState.h:425): pObj+0x54 (m_PhysVelocity.m_Move) or g_ZeroVec. Installed at +0x0AC."),
    0x0020D1F0: ("world_phys_object_get_velocity_matrix", "medium",
                 "CWorld_PhysState::Object_GetVelocityMatrix (WPhysState.h:426): returns m_Unit on both paths. Installed at +0x0B0."),
    0x0020D210: ("world_phys_object_get_rot_velocity", "high",
                 "CWorld_PhysState::Object_GetRotVelocity (WPhysState.h:427): pObj+0x44 (m_PhysVelocity.m_Rot) or g_UnitRot at 0x557E4C. Installed at +0x0B4."),
    0x0020D2B0: ("world_phys_object_set_physics_vec3", "medium",
                 "CWorld_PhysState::Object_SetPhysics (WPhysState.h:430): copies pObj->m_Pos, writes the caller's vec3 into its fourth row, then Phys_IntersectWorld and Phys_InsertPosition. Installed at +0x0BC."),
    0x0020D230: ("world_phys_object_set_physics_matrix", "medium",
                 "CWorld_PhysState::Object_SetPhysics (WPhysState.h:429): copies the caller's CMat4Dfp32 into pObj+0x68 (m_LocalPos). Installed at +0x0C0."),
    0x00220D70: ("wclient_get_time", "medium",
                 "CWorld_ClientCore::GetTime (WClient.h:159): scales an rdtsc reading by the timer frequency and stores a CMTime. Installed at +0x248."),
    0x00220DA0: ("wclient_get_time_scale", "medium",
                 "CWorld_ClientCore::GetTimeScale (WClient_Core.cpp:511, commented out in 2006): returns m_TimeScale at +0x870. Installed at +0x24C."),
    0x00220DB0: ("wclient_get_game_tick_real_time", "medium",
                 "CWorld_ClientCore::GetGameTickRealTime (WClient_Core.cpp:517): GetGameTickTime() / m_TimeScale. Installed at +0x250."),
    0x00211D50: ("wclient_get_game_tick_time", "high",
                 "CWorld_ClientCore::GetGameTickTime (WClient_Core.cpp:523): returns the 0.05 constant at 0x518FE8. Installed at +0x254."),
    0x00220E10: ("wclient_get_render_tick_frac", "high",
                 "CWorld_ClientCore::GetRenderTickFrac (WClient_Core.cpp:543): m_RecMode != 2 and WCLIENT_MODE_LOCAL select m_LocalFrameFraction (+0x884) over m_RenderTickFrac (+0x880). Installed at +0x258."),
    0x00220E40: ("wclient_get_render_time", "medium",
                 "CWorld_ClientCore::GetRenderTime (WClient.h:164): copies m_RenderTime at +0x878. Installed at +0x25C."),
    0x00220E90: ("wclient_get_interpolate_time", "high",
                 "CWorld_ClientCore::GetInterpolateTime (WClient.h:165): GetRenderTickFrac() * GetGameTickTime(). Installed at +0x260."),
    0x00220EA0: ("wclient_get_moderated_frame_period", "medium",
                 "CWorld_ClientCore::GetModeratedFramePeriod (WClient.h:166): returns m_FramePeriod at +0x840. Installed at +0x264."),
    0x00220EB0: ("wclient_player_get_local", "high",
                 "CWorld_ClientCore::Player_GetLocal (WClient.h:169): returns &m_LocalPlayer at this+0x6E0. Installed at +0x268."),
    0x00220EC0: ("wclient_player_get_local_object", "high",
                 "CWorld_ClientCore::Player_GetLocalObject (WClient.h:170): returns m_iPlayerObj at +0x248. Installed at +0x26C."),
    0x002265C0: ("wclient_object_get", "medium",
                 "CWorld_Client::Object_Get (WClient.h:192): both branches of the Object_GetCD split, returning the client object. Installed at +0x29C."),
    0x0022C3B0: ("wclient_sound_set_volume_voice", "high",
                 "CWorld_ClientCore::Sound_SetVolume(int _hVoice, fp32) (WClient.h:230): m_spSound->Voice_SetVolume on the context at +0x32C. Installed at +0x2D0."),
    0x0022C190: ("wclient_sound_set_game_master_volume", "high",
                 "CWorld_ClientCore::Sound_SetGameMasterVolume (WClient.h:219 / WClient_Sound.cpp:82): compares and stores m_Sound_VolumeGameMaster (+0x354), then Sound_UpdateVolume (+0x3D4). Installed at +0x2D8."),
    0x0022C1C0: ("wclient_sound_reset", "high",
                 "CWorld_ClientCore::Sound_Reset (WClient.h:221 / WClient_Sound.cpp:94): Sound_KillVoices (+0x2E4), then MultiStream_Stop on the context. Installed at +0x2DC."),
    0x0022C220: ("wclient_sound_mute", "high",
                 "CWorld_ClientCore::Sound_Mute (WClient.h:222 / WClient_Sound.cpp:134): the Chn_Mute loop over the five channel handles at +0x330..+0x340. Installed at +0x2E0."),
    0x0022C260: ("wclient_sound_kill_voices", "high",
                 "CWorld_ClientCore::Sound_KillVoices (WClient.h:223 / WClient_Sound.cpp:148): Sound_Kill (+0x2F8) per object, then the voice handles and the five channels. Installed at +0x2E4."),
    0x0022C3D0: ("wclient_sound_global", "high",
                 "CWorld_ClientCore::Sound_Global (WClient.h:224 / WClient_Sound.cpp:193): five arguments, Sound_IsActive (+0x3D8) and the m_spMapData sound description. Installed at +0x2E8."),
    0x0022C440: ("wclient_sound_at_desc", "medium",
                 "CWorld_ClientCore::Sound_At(..., CSC_SFXDesc*, ...) (WClient.h:226 / WClient_Sound.cpp:225): forwards seven arguments to Sound_Play with -1 as the object. Installed at +0x2EC."),
    0x0022C470: ("wclient_sound_at", "medium",
                 "CWorld_ClientCore::Sound_At(..., int _iSound, ...) (WClient.h:225 / WClient_Sound.cpp:232): resolves the description through m_spMapData then Sound_Play. Installed at +0x2F0."),
    0x0022C4C0: ("wclient_sound_on", "medium",
                 "CWorld_ClientCore::Sound_On (WClient.h:227 / WClient_Sound.cpp:243): forwards a zeroed CVec3Dfp32 as the position. Installed at +0x2F4."),
    0x0022CB00: ("wclient_sound_kill", "high",
                 "CWorld_ClientCore::Sound_Kill (WClient.h:229 / WClient_Sound.cpp:493): destroys the two m_hVoice handles at pObj+0x19C/+0x1A0 and the dialogue voice at +0x1A8. Installed at +0x2F8."),
    0x002221C0: ("wclient_world_set_model", "medium",
                 "CWorld_ClientCore::World_SetModel (WClient.h:269): resolves SYSTEM.SURFACECONTEXT, creates the wallmark context and the CXR_TriangleMeshDecalContainer, then relinks every object. Installed at +0x354."),
    0x002246E0: ("wclient_net_unpack_client_update", "high",
                 "CWorld_ClientCore::Net_UnpackClientUpdate (WClient.h:282 / WClient_Net.cpp:103): the only client body holding the TIMESCALE key (WClient_Net.cpp:296). Installed at +0x370."),
    0x00222530: ("wclient_debug_get_wire_container", "high",
                 "CWorld_PhysState::Debug_GetWireContainer (WPhysState.h:534): resolves GAMECONTEXT.CLIENT.WIRECONTAINER and CWireContainer. Installed at +0x3A4."),
    0x0022BDF0: ("wclient_core_sound_update_volume", "high",
                 "CWorld_ClientCore::Sound_UpdateVolume (WClient_Core.h:521 / WClient_Sound.cpp:12): Chn_SetVolume per channel with the m_Sound_VolumeGameMaster multiplier. Installed at +0x3D4."),
    0x0022C1F0: ("wclient_core_sound_is_active", "medium",
                 "CWorld_ClientCore::Sound_IsActive (WClient_Core.h:538 / WClient_Sound.cpp:101): m_bSound_PosSet (+0x344), m_ClientState == WCLIENT_STATE_INGAME and Precache_Status (+0x214) == PRECACHE_DONE. Installed at +0x3D8."),
    0x00221800: ("wclient_core_world_init", "high",
                 "CWorld_ClientCore::World_Init (WClient_Core.h:601): (nObj, nRc, WName, SpawnMask) and the WORLDS\\%s.XW, OBJECTATTRIBS and NETREG%d strings. Installed at +0x404."),
    0x00221F70: ("wclient_core_world_init_client_execute_objects", "high",
                 "CWorld_ClientCore::World_InitClientExecuteObjects (WClient_Core.h:602): sets m_ClientObjectBase (+0xB1C) to zero. Installed at +0x408."),
    0x00224420: ("wclient_core_local_init_queues", "high",
                 "CWorld_ClientCore::Local_InitQueues (WClient_Core.h:613 / WClient_Net.cpp:25): builds the local queues and reads CL_LOCALMSGBUFFER. Installed at +0x410."),
    0x00224560: ("wclient_core_net_init_update_buffers", "medium",
                 "CWorld_ClientCore::Net_InitUpdateBuffers (WClient_Core.h:624 / WClient_Net.cpp:79): the first of the three slots Net_OnMessage_DeltaFrame calls. Installed at +0x414."),
    0x00224D10: ("wclient_core_net_unpack_game_frame", "medium",
                 "CWorld_ClientCore::Net_UnpackGameFrame (WClient_Core.h:628 / WClient_Net.cpp:302): advances one buffered frame through Net_UnpackClientUpdate (+0x370). Installed at +0x418."),
    0x00224DC0: ("wclient_core_net_unpack_game_frames", "high",
                 "CWorld_ClientCore::Net_UnpackGameFrames (WClient_Core.h:629 / WClient_Net.cpp:322): GetRecMode (+0x228) and GetClientMode (+0x220) select the loop. Installed at +0x41C."),
    0x002251B0: ("wclient_core_net_on_message_sound", "medium",
                 "CWorld_ClientCore::Net_OnMessage_Sound (WClient_Core.h:640): first target of the Net_OnProcessMessage switch, reads m_spMapData. Installed at +0x424."),
    0x00225310: ("wclient_core_net_on_message_world", "high",
                 "CWorld_ClientCore::Net_OnMessage_World (WClient_Core.h:641 / WClient_Net.cpp:656): World_Close, World_InitClientExecuteObjects, World_Init, then m_ClientState = CHANGELEVEL. Installed at +0x428."),
    0x00225440: ("wclient_core_net_on_message_resource_id", "high",
                 "CWorld_ClientCore::Net_OnMessage_ResourceID (WClient_Core.h:642 / WClient_Net.cpp:692): m_ClientState == CHANGELEVEL, m_spMapData->SetResource, m_LastRcvRc. Installed at +0x42C."),
    0x00225500: ("wclient_core_net_on_message_do_precache", "high",
                 "CWorld_ClientCore::Net_OnMessage_DoPrecache (WClient_Core.h:643 / WClient_Net.cpp:711): SYSTEM + rs_preload_textures, Precache_Init (+0x204), m_ClientState = PRECACHE. Installed at +0x430."),
    0x00225600: ("wclient_core_net_on_message_enter_game", "high",
                 "CWorld_ClientCore::Net_OnMessage_EnterGame (WClient_Core.h:644 / WClient_Net.cpp:727): m_ClientState INGAME plus the two frame-time stamps. Installed at +0x434."),
    0x00225660: ("wclient_core_net_on_message_delta_frame", "high",
                 "CWorld_ClientCore::Net_OnMessage_DeltaFrame (WClient_Core.h:645 / WClient_Net.cpp:748): Net_InitUpdateBuffers (+0x414) and the m_lspFrameIn queue at +0x808. Installed at +0x438."),
    0x00225710: ("wclient_core_net_on_message_delta_registry", "high",
                 "CWorld_ClientCore::Net_OnMessage_DeltaRegistry (WClient_Core.h:646 / WClient_Net.cpp:811): Net_UnpackClientRegUpdate (+0x37C) then OnRegistryChange (+0x270). Installed at +0x43C."),
    0x00225760: ("wclient_core_net_on_message_command", "high",
                 "CWorld_ClientCore::Net_OnMessage_Command (WClient_Core.h:647 / WClient_Net.cpp:829): SYSTEM.CONSOLE ExecuteString inside an SEH frame. Installed at +0x440."),
    0x00225870: ("wclient_core_net_on_message_obj_net_msg", "medium",
                 "CWorld_ClientCore::Net_OnMessage_ObjNetMsg (WClient_Core.h:648 / WClient_Net.cpp:852): m_ClientState INGAME, object index, forward to the object. Installed at +0x444."),
    0x00225920: ("wclient_core_net_on_message_null_obj_net_msg", "high",
                 "CWorld_ClientCore::Net_OnMessage_NullObjNetMsg (WClient_Core.h:649 / WClient_Net.cpp:880): m_spMapData->GetResource_Class callback with a null object. Installed at +0x448."),
    0x002259A0: ("wclient_core_net_on_message_pause", "high",
                 "CWorld_ClientCore::Net_OnMessage_Pause (WClient_Core.h:650 / WClient_Net.cpp:897): the one-byte payload goes to World_Pause. Installed at +0x44C."),
    0x002259D0: ("wclient_core_net_on_message_local_frame_fraction", "high",
                 "CWorld_ClientCore::Net_OnMessage_LocalFrameFraction (WClient_Core.h:652 / WClient_Net.cpp:922): stores the fp32 payload at m_LocalFrameFraction (+0x884). Installed at +0x450."),
    0x002259F0: ("wclient_core_net_on_process_message", "high",
                 "CWorld_ClientCore::Net_OnProcessMessage (WClient_Core.h:655 / WClient_Net.cpp:953): the dispatcher that calls the twelve handlers at +0x424..+0x450. Installed at +0x454."),
    0x0021E2D0: ("wclient_core_get_cmd_delta_time", "high",
                 "CWorld_ClientCore::GetCmdDeltaTime (WClient_Core.h:704): called by all eight Con_Cmd* slots. Installed at +0x480."),
    0x0021E3E0: ("wclient_core_add_cmd", "high",
                 "CWorld_ClientCore::AddCmd (WClient_Core.h:706): called by Con_Cmd..Con_Cmd4 (+0x48C..+0x498). Installed at +0x484."),
    0x0021E400: ("wclient_core_add_cmd_forced", "high",
                 "CWorld_ClientCore::AddCmd_Forced (WClient_Core.h:707): called by the four _Forced wrappers at +0x49C..+0x4A8. Installed at +0x488."),
    0x0021E490: ("wclient_core_con_cmd", "high",
                 "CWorld_ClientCore::Con_Cmd (WClient_Core.h:711): one argument, GetCmdDeltaTime (+0x480) then AddCmd (+0x484). Installed at +0x48C."),
    0x0021E4F0: ("wclient_core_con_cmd2", "high",
                 "CWorld_ClientCore::Con_Cmd2 (WClient_Core.h:712): two arguments, same helper pair. Installed at +0x490."),
    0x0021E550: ("wclient_core_con_cmd3", "high",
                 "CWorld_ClientCore::Con_Cmd3 (WClient_Core.h:713): three arguments, same helper pair. Installed at +0x494."),
    0x0021E5C0: ("wclient_core_con_cmd4", "high",
                 "CWorld_ClientCore::Con_Cmd4 (WClient_Core.h:714): four arguments, same helper pair. Installed at +0x498."),
    0x0021E630: ("wclient_core_con_cmd_forced", "high",
                 "CWorld_ClientCore::Con_Cmd_Forced (WClient_Core.h:716): one argument, AddCmd_Forced (+0x488). Installed at +0x49C."),
    0x0021E690: ("wclient_core_con_cmd2_forced", "high",
                 "CWorld_ClientCore::Con_Cmd2_Forced (WClient_Core.h:717): two arguments, AddCmd_Forced. Installed at +0x4A0."),
    0x0021E6F0: ("wclient_core_con_cmd3_forced", "high",
                 "CWorld_ClientCore::Con_Cmd3_Forced (WClient_Core.h:718): three arguments, AddCmd_Forced. Installed at +0x4A4."),
    0x0021E760: ("wclient_core_con_cmd4_forced", "high",
                 "CWorld_ClientCore::Con_Cmd4_Forced (WClient_Core.h:719): four arguments, AddCmd_Forced. Installed at +0x4A8."),
    0x0021E7D0: ("wclient_core_con_net_load", "high",
                 "CWorld_ClientCore::Con_NetLoad (WClient_Core.h:724): stores its argument at m_bNetLoad (+0x854). Installed at +0x4AC."),
    0x0021E7E0: ("wclient_core_con_net_show_msg", "high",
                 "CWorld_ClientCore::Con_NetShowMsg (WClient_Core.h:725): stores its argument at m_bNetShowMsg (+0x850). Installed at +0x4B0."),
    0x0021E7F0: ("wclient_core_con_net_rate", "high",
                 "CWorld_ClientCore::Con_NetRate (WClient_Core.h:726 / WClient_Cmd.cpp:154): NET_RATE in the environment and the \"RATE\" client variable through Net_SetClientVar (+0x38C). Installed at +0x4B4."),
    0x0021E920: ("wclient_core_con_no_draw", "high",
                 "CWorld_ClientCore::Con_NoDraw (WClient_Core.h:727): stores its argument at m_ClientDrawDisable (+0x250). Installed at +0x4B8."),
    0x0021E930: ("wclient_core_con_say", "high",
                 "CWorld_ClientCore::Con_Say (WClient_Core.h:728 / WClient_Cmd.cpp:176): a 0x1A message with channel 0 through Net_PutMsg (+0x380). Installed at +0x4BC."),
    0x0021E990: ("wclient_core_con_say_team", "high",
                 "CWorld_ClientCore::Con_SayTeam (WClient_Core.h:729): the same message with channel 1. Installed at +0x4C0."),
    0x0021E9F0: ("wclient_core_con_show_obj_phys", "high",
                 "CWorld_ClientCore::Con_ShowObjPhys (WClient_Core.h:730): stores its argument at m_bShowObjPhys (+0x254). Installed at +0x4C4."),
    0x0021EA00: ("wclient_core_con_show_graphs", "high",
                 "CWorld_ClientCore::Con_ShowGraphs (WClient_Core.h:731): stores its argument at m_ShowGraphs (+0x258). Installed at +0x4C8."),
    0x0021EA10: ("wclient_core_con_phys_render", "high",
                 "CWorld_ClientCore::Con_PhysRender (WClient_Core.h:733): stores its argument at m_bPhysRender (+0x25C). Installed at +0x4D0."),
    0x0021EA20: ("wclient_core_con_head_light_range", "high",
                 "CWorld_ClientCore::Con_HeadLightRange (WClient_Core.h:734): stores its float at m_HeadLightRange (+0x260). Installed at +0x4D4."),
    0x0021EA40: ("wclient_core_con_head_light_intensity", "high",
                 "CWorld_ClientCore::Con_HeadLightIntensity (WClient_Core.h:735): stores three floats at m_HeadLightIntensity (+0x268). Installed at +0x4D8."),
    0x0021EA90: ("wclient_core_con_time_scale", "high",
                 "CWorld_ClientCore::Con_TimeScale (WClient_Core.h:736 / WClient_Net.cpp:296): stores a non-zero float at m_TimeScale (+0x870). Installed at +0x4DC."),
    0x0021EAB0: ("wclient_core_con_rcon_password", "high",
                 "CWorld_ClientCore::Con_RCon_Password (WClient_Core.h:737): assigns the CStr at m_RCon_Password (+0x848). Installed at +0x4E0."),
    0x0021EAD0: ("wclient_core_con_rcon", "high",
                 "CWorld_ClientCore::Con_RCon (WClient_Core.h:738): a 0x13 message carrying m_RCon_Password (+0x848) through Net_PutMsg. Installed at +0x4E4."),
    0x0021EB50: ("wclient_core_con_add_buffer_skip", "medium",
                 "CWorld_ClientCore::Con_AddBufferSkip (WClient_Core.h:739): forwards the int to the engine's vertex-buffer slot through m_spEngine (+0x284). Installed at +0x4E8."),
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
        generated = {f"+0x{off:03X}" for off in SLOTS}
        kept = []
        if OUT.exists():
            with OUT.open() as handle:
                for row in csv.DictReader(handle):
                    if row["class"] == "CWorld_ClientCore" and row["slot_offset"] in generated:
                        continue
                    kept.append([row[key] for key in FIELD])
        kept.sort(key=lambda row: (row[0], int(row[1], 16)))
        rows = 0
        with OUT.open("w", newline="") as handle:
            handle.write(HEADER + "\n")
            writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
            for off in sorted(SLOTS):
                method, src, line, confidence, evidence = SLOTS[off]
                writer.writerow(["CWorld_ClientCore", f"+0x{off:03X}", method, src, line,
                                 confidence, evidence])
                rows += 1
            for row in kept:
                writer.writerow(row)
        print(f"wrote {rows} curated rows and kept {len(kept)} appended rows in "
              f"{OUT.relative_to(ROOT)}")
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
