#!/usr/bin/env python3
"""Label CWServer_Mod vtable slots from their bodies, not from the 2006 declaration order.

The 2006 CWServer_Mod chain (CWServer_Mod : CWorld_ServerCore : CWorld_Server :
CWorld_PhysState) is 392 virtual declarations in the reference tree and 277 slots in the
2004 image, so the declaration order cannot be walked onto the table. What does hold is
the member layout the bodies touch: CMTime is an 8-byte double (+0x278), CStr is a
pointer-sized handle (m_WorldName +0x21C, m_NextGameType +0x234), an inline TArray is a
vptr with m_pData at +0x04 (length at [m_pData+4], list at [m_pData+0x18]), and
CWServer_Mod's own members start at +0x310, which is where the class's own nine virtuals
begin at slot +0x430.

Two sources of rows:

* ``SLOTS``, the rows this pass established from the body (prefix, the six World_*
  overrides, the sv_* console block, the NetMsg block, the tail stubs and the nine
  appended slots);
* the inherited rows, generated from ``known_world_slots.csv``: a slot that holds the
  same VA as the labelled CWorld_ServerCore row holds the same function, so the core
  row's body argument applies unchanged. Where the server core has no label but the
  sibling CWorld_ClientCore row at the same offset holds the same VA, that row is the
  source instead. Those rows say so in the evidence column.

``--summary`` prints body facts for every slot; ``--write`` writes the table;
``--write-symbols`` appends ``SYMBOLS_NEW`` to ``known_symbols.csv``. Nothing here edits
the generated C, the reference source or the committed slot tables.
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
WORLD_SLOTS = ROOT / "tools" / "function_names" / "known_world_slots.csv"
OUT = ROOT / "tools" / "function_names" / "known_cwserver_slots.csv"

HEADER = "class,slot_offset,method,source_file,source_line,confidence,evidence"
MOD = "P5/Projects/Main/GameWorld/WServerMod.cpp"
MODH = "P5/Projects/Main/GameWorld/WServerMod.h"
CORE = "P5/Shared/MOS/Classes/GameWorld/Server/WServer_Core.cpp"
COREH = "P5/Shared/MOS/Classes/GameWorld/Server/WServer_Core.h"
NET = "P5/Shared/MOS/Classes/GameWorld/Server/WServer_Net.cpp"
CMD = "P5/Shared/MOS/Classes/GameWorld/Server/WServer_Cmd.cpp"
SIM = "P5/Shared/MOS/Classes/GameWorld/Server/WServer_Simulate.cpp"
MRTC = "P5/Shared/MCC/Mrtc.h"

# Field map used below, read off the 2004 bodies (not copied from 2006):
# +0x208 m_spWireContainer, +0x20C m_spMapData, +0x210 m_spWData, +0x21C m_WorldName,
# +0x234 m_NextGameType, +0x248 m_ServerMode, +0x278 m_SimulationTime (CMTime),
# +0x28C message ring buffer, +0x2D0 m_PhysRenderFlags, +0x2D4 m_spCapture/render ctx,
# +0x2DC m_Loading, +0x2E0 m_SimulationTick, +0x2F8 m_lspClientInfo,
# and CWServer_Mod's own: +0x310 m_lspEvalRPGTemplates, +0x318 m_AnimCollector,
# +0x320 m_liAnimGraph2, +0x328 m_lItemAnimTypesNeeded, +0x330 m_ItemAnimTypes,
# +0x334 m_ExtraAnimSetTypes, +0x338 m_GameState.
SLOTS = {
    # --- CObj / CReferenceCount prefix -------------------------------------------------
    0x000: ("MRTC_GetRuntimeClass", MRTC, 1828, "high",
            "six bytes, mov eax,0x005462C8; ret: returns the CWServer_Mod registry descriptor and nothing else"),
    0x004: ("MRTC_VirtualCheck", MRTC, 1853, "high",
            "writes dword 0 to address 0 and returns (0x00015560), the deliberate null write CObj declares inline"),
    0x008: ("~CWServer_Mod", MODH, 45, "high",
            "deleting destructor: calls 0x0018ED20 on this, then frees the block through 0x00307C80 when bit 0 of the argument is set; one argument, ret 4. The 2006 header declares no destructor, so this is the implicit one"),
    0x00C: ("MRTC_ClassName", MRTC, 1855, "high",
            "calls slot 0 for the descriptor and returns its first field, the class name string (0x002EC2A0)"),
    0x010: ("MRTC_Delete", MRTC, 1969, "high",
            "calls slot 0, then slot 8 with argument 1, null guarded (0x002EC2D0)"),

    # --- CConsoleClient ----------------------------------------------------------------
    0x014: ("Register", CMD, 136, "high",
            "thirteen RegFunction strings, sv_info<i_expr> through sv_dumpstats, through 0x003C8E30; the same body the CWorld_ServerCore row names. The mod adds nothing: mp_getgamemode, sv_dialogueinfo, sv_executetestrun and sv_glasswire do not occur anywhere in the image"),

    # --- CWorld_Server / CWorld_ServerCore overrides ------------------------------------
    0x20C: ("IsLoading", COREH, 434, "high",
            "returns (m_Loading != 0) at +0x2DC and nothing else; the same VA the core row holds, and the member World_Load and World_Change increment"),
    0x210: ("World_Change", MOD, 115, "high",
            "bumps m_Loading (+0x2DC), calls CWorld_ServerCore::World_Change (0x0021B130), then Message_SendToObject (+0x334) with Game_GetObjectIndex (+0xA0) and decrements m_Loading; the 2006 body, including the SERVER_CHANGEWORLD_MIGRATION branch that reaches m_GameState.ChangeLevel"),
    0x248: ("World_Save", MOD, 67, "high",
            "builds a CStr from the arguments and calls 0x001CBAA0 with m_GameState (+0x338); 0x001CBAA0 is the delta-game-state saver that emits the Checkpoint record. The core table holds the empty CStr stub 0x001B3540 here, so this override is what distinguishes the save slot from the load slot"),
    0x24C: ("World_Load", MOD, 82, "high",
            "++m_Loading at +0x2DC, CStr copy, 0x001CC100 with m_GameState (+0x338) - the loader that reads SAVEINFO, PLAYERS and PRECACHEINFO - then a 0x18-byte CWObject_Message to Message_SendToObject (+0x334) and --m_Loading. The only method in the save block that touches m_Loading"),
    0x250: ("World_SaveExist", MOD, 49, "high",
            "reads GAMECONTEXT from the registry and walks the save-file TArray at +0x190 comparing names case-insensitively (0x002ED710); the 2006 loop verbatim. The core row here is the shared 'return false' stub, which is why it was medium"),
    0x30C: ("Object_Destroy", CMD, 123, "medium",
            "the slot +0x42C Con_svobjdestroy body is a bare jmp [vtbl+0x30C], and the only 2006 method whose whole body is Object_Destroy(_iObj) is Con_svobjdestroy, so the tail jump lands on Object_Destroy. +0x308 holds Object_Create's third overload, the neighbour a destroy should follow"),

    # --- CWorld_ServerCore: messages, net, render, world lifecycle ----------------------
    0x348: ("MessageQueue_Flush", CORE, 828, "high",
            "drains the ring buffer at +0x28C (producer/consumer words at +0x10/+0x14, 0x34-byte records) into Message_SendToObject (+0x334); the 2006 Flush is exactly that while loop, and the Put side is MessageQueue_SendToObject, which is not in this table"),
    0x34C: ("NetMsg_SendToObject", NET, 1037, "high",
            "WPACKET_OBJNETMSG packet: AddInt8(type), AddInt16(object), AddInt16(class), AddData, then Net_PutMsgAll (+0x278); Object_Get (+0x2D4) gates it. The 2006 NetMsg_SendToObject in order"),
    0x350: ("NetMsg_SendToClass", NET, 1056, "high",
            "the same builder with WPACKET_NULLOBJNETMSG and a class id instead of the object pair, then Net_PutMsgAll (+0x278)"),
    0x35C: ("NetMsg_SendToClient", NET, 1082, "high",
            "if the client argument is -1 it calls Net_PutMsgAll (+0x278), otherwise Net_PutMsg (+0x270); the whole 2006 body is those two branches"),
    0x38C: ("Render", CORE, 977, "high",
            "returns when the context argument is non-zero, then requires m_spCapture (+0x2D4) or m_spWireContainer (+0x208), builds the inverse-orthogonal matrix and calls the wire container's Render (+0x20); the 2006 guard order with the perfgraph arm compiled out"),
    0x3A8: ("World_Close", MOD, 102, "high",
            "calls CWorld_ServerCore::World_Close (0x0021D1F0), then clears the animation-collector masks at +0x330/+0x334; the 2006 body is base call then three member clears"),
    0x3B0: ("World_DeleteSave", MOD, 20, "high",
            "the only save-block body with the XDeleteSaveGame drive literal U:\\, on a CStr argument; 2006 World_DeleteSave"),
    0x3F4: ("SimulateOnTickUp", SIM, 27, "high",
            "m_SimulationTick++ (+0x2E0) and m_SimulationTime += the tick constant (+0x278, fld/fadd/fstp on an 8-byte double). The CPerfGraph argument is unused because SERVER_STATS is off, which is also why the 2006 body's plotting block is absent"),

    # --- the sv_* console block, +0x404..+0x42C ----------------------------------------
    0x404: ("Con_svinfo", CMD, 6, "medium",
            "the _Info == 1 arm of 2006 Con_svinfo: loops m_lspClientInfo (+0x2F8) and calls Registry_GetClientVar (+0x2C4) for every non-null client. The 2004 body drops the per-client ConOut, so the name rests on the arity run and on that loop rather than on a print"),
    0x408: ("Con_svsay", CMD, 42, "high",
            "tail-forwards its CStr argument to Net_ConOut (+0x2A0); the 2006 body is one line"),
    0x40C: ("Con_svvars", CMD, 48, "high",
            "Registry_GetServer (+0x2B8), then walks the children and prints name = value for the leaves"),
    0x410: ("Con_svclvars", CMD, 62, "high",
            "Registry_GetClientVar (+0x2C4) and the same child walk; the only sv_* pair with that field"),
    0x414: ("Con_svgame", CMD, 78, "high",
            "assigns its CStr argument to the member at +0x234 through 0x002F1640; the 2006 Con_svgame stores m_NextGameType, which is the same member"),
    0x418: ("Con_svrestart", CMD, 85, "high",
            "compares m_WorldName (+0x21C) with the empty string and calls World_Change (+0x210) with it; the 2006 body's two branches"),
    0x41C: ("Con_svclientvar", CMD, 94, "high",
            "Net_SetClientVar (+0x2A4) then Message_SendToTarget (+0x33C); three arguments, the only Con_sv* that takes three"),
    0x420: ("Con_svset", CMD, 102, "high",
            "Registry_GetServer (+0x2B8), CRegistry::SetValue (+0x124), then OnRegistryChanged (+0x204)"),
    0x424: ("Con_svphysrender", CMD, 109, "high",
            "one store of its argument into +0x2D0, the m_PhysRenderFlags the 2006 body assigns"),
    0x428: ("Con_svperfgraph", CMD, 115, "high",
            "empty 16-byte stub 0x00050610 with one argument, the body 2006 produces when DEF_DISABLE_PERFGRAPH is set; Register still binds sv_perfgraph<i_expr> to it"),
    0x42C: ("Con_svobjdestroy", CMD, 123, "high",
            "a bare virtual tail jump to +0x30C; the 2006 Con_svobjdestroy is one line, Object_Destroy(_iObj)"),

    # --- CWServer_Mod's own nine, +0x430..+0x450 ---------------------------------------
    0x430: ("GetEvaledRPGTemplate", MOD, 204, "high",
            "loops m_lspEvalRPGTemplates (+0x310, data at +0x314), calls the element's GetThisName (+0x158) into a CStr temporary and compares it case-insensitively (0x002ED710), returning the element pointer or 0. No other declared method walks that array and returns one of its elements"),
    0x434: ("AddEvaledRPGTemplate", MOD, 215, "high",
            "ensures the TArray at +0x310 has storage, appends the argument (0x002F4920) and then releases the reference (vtable +0x08 and +0x10); the 2006 body is m_lspEvalRPGTemplates.Add(_spReg)"),
    0x438: ("AddAnimContainerEntry", MOD, 228, "medium",
            "copies the CStr argument and calls CAnimContainerCollector::AddEntry (0x0018F9C0) on m_AnimCollector (+0x318); the 2006 body is that one call. The body consumes 16 bytes of arguments against the three the 2006 declaration has, so the arity is not a witness here and the identification rests on the collector member"),
    0x43C: ("RegisterAnimGraph2", MOD, 233, "high",
            "returns on a negative argument, otherwise scans the int TArray at +0x320 for the value and appends it when absent; the 2006 duplicate check line for line"),
    0x440: ("LoadAnimations", MOD, 248, "high",
            "CAnimContainerCollector::LoadData(m_spMapData +0x20C, m_spWData +0x210), then maps m_liAnimGraph2 (+0x320) through CMapData::GetResource_AnimGraph2 (+0x70) and ClearAnimSequenceCache (+0x4C), then the container triple loop calling SetAnimContainerResource (+0x10)"),
    0x444: ("AddItem", MODH, 79, "medium",
            "appends its first argument to m_lItemAnimTypesNeeded (+0x328) only when its bit is not set in the mask at +0x330, then ORs the mask: the 2006 AddItem body, whose declaration is commented out at WServerMod.h:79. The body consumes three argument words against the two the 2006 declaration has, so the arity is not a witness; the mask and list fields are"),
    0x448: ("AddExtraAnimSet", MODH, 80, "medium",
            "the same body against the second mask at +0x334, the declared twin at WServerMod.h:80; same arity caveat as +0x444"),
    0x44C: ("GetItemAnimTypesNeeded", MOD, 461, "high",
            "seven bytes, lea eax,[ecx+0x328]; ret: returns m_lItemAnimTypesNeeded by reference, which is why the result is used without a dereference"),
    0x450: ("GetItemAnimTypes", MODH, 82, "medium",
            "seven bytes, mov eax,[ecx+0x330]; ret: the mask the two adders test. The 2006 declaration is commented out (WServerMod.h:82), so the name is the 2006 commented one; the body is a getter of the field AddItem maintains"),
}


def table_rows():
    """Curated rows first, then one inherited row per address-identical core slot."""
    rows = {offset: (method, source, line, confidence, evidence)
            for offset, (method, source, line, confidence, evidence) in SLOTS.items()}

    with VTABLES.open() as handle:
        mod, base_va = {}, {}
        for row in csv.DictReader(handle):
            offset = int(row["slot_offset"], 16)
            if row["class"] == "CWServer_Mod":
                mod[offset] = int(row["function_va"], 16)
            elif row["class"] in ("CWorld_ServerCore", "CWorld_ClientCore"):
                base_va.setdefault(row["class"], {})[offset] = int(row["function_va"], 16)
    core, client_core = {}, {}
    with WORLD_SLOTS.open() as handle:
        for row in csv.DictReader(handle):
            offset = int(row["slot_offset"], 16)
            if row["class"] == "CWorld_ServerCore":
                core[offset] = row
            elif row["class"] == "CWorld_ClientCore":
                client_core[offset] = row

    inherited = 0
    for offset, row in core.items():
        if offset in rows:
            continue
        if mod.get(offset) != base_va["CWorld_ServerCore"].get(offset):
            continue
        evidence = (f"inherited: this table holds 0x{base_va['CWorld_ServerCore'][offset]:08X}, the same "
                    f"function {row['class']} +0x{offset:03X} names {row['method']} "
                    f"({row['confidence']}); the body argument is the core row's and is not re-derived here")
        rows[offset] = (row["method"], row["source_file"], row["source_line"], row["confidence"], evidence)
        inherited += 1

    sibling = 0
    for offset, row in client_core.items():
        if offset in rows:
            continue
        if mod.get(offset) != base_va["CWorld_ClientCore"].get(offset):
            continue
        evidence = (f"inherited: this table holds 0x{base_va['CWorld_ClientCore'][offset]:08X} at the "
                    f"offset where the sibling CWorld_ClientCore row names {row['method']} "
                    f"({row['confidence']}); the server core table holds the same address but has no "
                    f"label there, CWorld_ClientCore repeats the CWorld_PhysState prefix, and the body "
                    f"argument is the client row's and is not re-derived here")
        rows[offset] = (row["method"], row["source_file"], row["source_line"], row["confidence"], evidence)
        sibling += 1
    return rows, inherited, sibling


def write_csv(path):
    rows, inherited, sibling = table_rows()
    with path.open("w", newline="") as handle:
        handle.write(HEADER + "\n")
        writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
        for offset in sorted(rows):
            method, source, line, confidence, evidence = rows[offset]
            writer.writerow(["CWServer_Mod", f"+0x{offset:03X}", method, source, line,
                             confidence, evidence])
    return len(rows), inherited, sibling


# VA -> (name, confidence, rationale). Only VAs that are their own function start and that
# no other table reuses; the shared stubs (0x00050610, 0x002F7550) and the shared MRTC
# prefix are named in the CSV only.
SYMBOLS_NEW = {
    0x0018EC60: ("cwserver_mod_get_runtime_class", "high",
                 "CWServer_Mod slot +0x000 (Mrtc.h:1828): mov eax,0x005462C8; ret, the class descriptor getter MRTC_DECLARE emits."),
    0x0018ECE0: ("cwserver_mod_destructor", "high",
                 "CWServer_Mod::~CWServer_Mod (WServerMod.h:45, implicit): calls 0x0018ED20 on this, frees through 0x00307C80 when the caller's bit 0 is set. Installed at +0x8."),
    0x0018EDC0: ("cwserver_mod_world_delete_save", "high",
                 "CWServer_Mod::World_DeleteSave (WServerMod.cpp:20): XDeleteSaveGame on the U: drive with the CStr argument. Installed at +0x3B0."),
    0x0018EE70: ("cwserver_mod_world_save_exist", "high",
                 "CWServer_Mod::World_SaveExist (WServerMod.cpp:49): reads GAMECONTEXT and walks its save-file array at +0x190 comparing names. Installed at +0x250."),
    0x0018EFC0: ("cwserver_mod_world_save", "high",
                 "CWServer_Mod::World_Save (WServerMod.cpp:67): copies the CStr and calls the delta-game-state saver 0x001CBAA0 with m_GameState (+0x338). Installed at +0x248."),
    0x0018F030: ("cwserver_mod_world_load", "high",
                 "CWServer_Mod::World_Load (WServerMod.cpp:82): ++m_Loading, loader 0x001CC100 on m_GameState, POSTWORLDLOAD message, --m_Loading. Installed at +0x24C."),
    0x0018F170: ("cwserver_mod_world_close", "high",
                 "CWServer_Mod::World_Close (WServerMod.cpp:102): base World_Close then clears the animation masks at +0x330/+0x334. Installed at +0x3A8."),
    0x0018F1C0: ("cwserver_mod_world_change", "high",
                 "CWServer_Mod::World_Change (WServerMod.cpp:115): m_Loading, base World_Change, message with Game_GetObjectIndex. Installed at +0x210."),
    0x0018F2C0: ("cwserver_mod_get_evaled_rpg_template", "high",
                 "CWServer_Mod::GetEvaledRPGTemplate (WServerMod.cpp:204): loop over +0x310, GetThisName (+0x158), CompareNoCase. Installed at +0x430."),
    0x0018F3F0: ("cwserver_mod_add_evaled_rpg_template", "high",
                 "CWServer_Mod::AddEvaledRPGTemplate (WServerMod.cpp:215): add to m_lspEvalRPGTemplates (+0x310) and release the sp. Installed at +0x434."),
    0x0018F470: ("cwserver_mod_add_anim_container_entry", "medium",
                 "CWServer_Mod::AddAnimContainerEntry (WServerMod.cpp:228): CAnimContainerCollector::AddEntry on m_AnimCollector (+0x318). Installed at +0x438; the body takes 16 bytes of arguments against the declared three."),
    0x0018F4E0: ("cwserver_mod_register_anim_graph2", "high",
                 "CWServer_Mod::RegisterAnimGraph2 (WServerMod.cpp:233): negative gate, duplicate scan of +0x320, append. Installed at +0x43C."),
    0x0018F550: ("cwserver_mod_load_animations", "high",
                 "CWServer_Mod::LoadAnimations (WServerMod.cpp:248): collector LoadData, m_liAnimGraph2 through GetResource_AnimGraph2 (+0x70), container triple loop. Installed at +0x440."),
    0x0018F880: ("cwserver_mod_add_item", "medium",
                 "CWServer_Mod::AddItem (WServerMod.h:79, commented out in 2006): appends to m_lItemAnimTypesNeeded (+0x328) unless the bit is set in +0x330. Installed at +0x444."),
    0x0018F910: ("cwserver_mod_add_extra_anim_set", "medium",
                 "CWServer_Mod::AddExtraAnimSet (WServerMod.h:80, commented out in 2006): the same adder against +0x334. Installed at +0x448."),
    0x0018F9A0: ("cwserver_mod_get_item_anim_types_needed", "high",
                 "CWServer_Mod::GetItemAnimTypesNeeded (WServerMod.cpp:461): lea eax,[ecx+0x328]; ret. Installed at +0x44C."),
    0x0018F9B0: ("cwserver_mod_get_item_anim_types", "medium",
                 "CWServer_Mod::GetItemAnimTypes (WServerMod.h:82, commented out in 2006): mov eax,[ecx+0x330]; ret, the mask member. Installed at +0x450."),
    0x00210590: ("cworld_servercore_con_svinfo", "high",
                 "CWorld_ServerCore::Con_svinfo (WServer_Cmd.cpp:6): the _Info==1 client walk through m_lspClientInfo (+0x2F8). Installed at +0x404."),
    0x002105E0: ("cworld_servercore_con_svsay", "high",
                 "CWorld_ServerCore::Con_svsay (WServer_Cmd.cpp:42): one call to Net_ConOut (+0x2A0). Installed at +0x408."),
    0x00210600: ("cworld_servercore_con_svvars", "high",
                 "CWorld_ServerCore::Con_svvars (WServer_Cmd.cpp:48): Registry_GetServer (+0x2B8) then the leaf walk. Installed at +0x40C."),
    0x00210640: ("cworld_servercore_con_svclvars", "high",
                 "CWorld_ServerCore::Con_svclvars (WServer_Cmd.cpp:62): Registry_GetClientVar (+0x2C4) then the leaf walk. Installed at +0x410."),
    0x00210690: ("cworld_servercore_con_svgame", "high",
                 "CWorld_ServerCore::Con_svgame (WServer_Cmd.cpp:78): stores the CStr argument in m_NextGameType (+0x234). Installed at +0x414."),
    0x002106B0: ("cworld_servercore_con_svrestart", "high",
                 "CWorld_ServerCore::Con_svrestart (WServer_Cmd.cpp:85): empty-world guard then World_Change (+0x210) with m_WorldName (+0x21C). Installed at +0x418."),
    0x00210750: ("cworld_servercore_con_svclientvar", "high",
                 "CWorld_ServerCore::Con_svclientvar (WServer_Cmd.cpp:94): Net_SetClientVar (+0x2A4) then Message_SendToTarget (+0x33C). Installed at +0x41C."),
    0x00210820: ("cworld_servercore_con_svset", "high",
                 "CWorld_ServerCore::Con_svset (WServer_Cmd.cpp:102): Registry_GetServer (+0x2B8), SetValue (+0x124), OnRegistryChanged (+0x204). Installed at +0x420."),
    0x002108A0: ("cworld_servercore_con_svphysrender", "high",
                 "CWorld_ServerCore::Con_svphysrender (WServer_Cmd.cpp:109): one store into m_PhysRenderFlags (+0x2D0). Installed at +0x424."),
    0x002108B0: ("cworld_servercore_con_svobjdestroy", "high",
                 "CWorld_ServerCore::Con_svobjdestroy (WServer_Cmd.cpp:123): a virtual tail jump to Object_Destroy (+0x30C). Installed at +0x42C."),
    0x00212AB0: ("cworld_servercore_message_queue_flush", "high",
                 "CWorld_ServerCore::MessageQueue_Flush (WServer_Core.cpp:828): drains the +0x28C ring buffer into Message_SendToObject (+0x334). Installed at +0x348."),
    0x00215610: ("cworld_servercore_netmsg_send_to_object", "high",
                 "CWorld_ServerCore::NetMsg_SendToObject (WServer_Net.cpp:1037): WPACKET_OBJNETMSG header then Net_PutMsgAll (+0x278). Installed at +0x34C."),
    0x002156D0: ("cworld_servercore_netmsg_send_to_class", "high",
                 "CWorld_ServerCore::NetMsg_SendToClass (WServer_Net.cpp:1056): WPACKET_NULLOBJNETMSG header and a class id, then Net_PutMsgAll. Installed at +0x350."),
    0x00215780: ("cworld_servercore_netmsg_send_to_client", "high",
                 "CWorld_ServerCore::NetMsg_SendToClient (WServer_Net.cpp:1082): Net_PutMsgAll for client -1, else Net_PutMsg. Installed at +0x35C."),
    0x00212DF0: ("cworld_servercore_render", "high",
                 "CWorld_ServerCore::Render (WServer_Core.cpp:977): context gate, capture/wire-container gate, wire container Render (+0x20). Installed at +0x38C."),
    0x0021A2D0: ("cworld_servercore_simulate_on_tick_up", "high",
                 "CWorld_ServerCore::SimulateOnTickUp (WServer_Simulate.cpp:27): m_SimulationTick++ (+0x2E0), m_SimulationTime += tick (+0x278). Installed at +0x3F4."),
    0x0020F2F0: ("cwserver_mod_create_client_update", "high",
                 "CWServer_Mod slot +0x3B4 (CWorld_ServerCore::CreateClientUpdate, WServer_Client.cpp:13): calls +0x3C8 Client_GetPVSPosition twice and walks m_lspObjects (+0x258), m_lspClients (+0x2F0) and m_lspClientInfo (+0x2F8). The same VA the server core table holds at the same offset."),
    0x0020F870: ("cwserver_mod_create_client_reg_update", "medium",
                 "CWServer_Mod slot +0x3B8 (CWorld_ServerCore::CreateClientRegUpdate, WServer_Client.cpp:263): builds one type-0xB packet per client from m_lspClients (+0x2F0) and m_lspClientInfo (+0x2F8). Medium because the 2004 body packs into a WPACKET where 2006 sends six zeroed dwords."),
    0x0020FBD0: ("cwserver_mod_client_get_pvs_position", "high",
                 "CWServer_Mod slot +0x3C8 (CWorld_ServerCore::Client_GetPVSPosition, WServer_Client.cpp:359): identity matrix, Game_GetObject (+0x37C), Player_GetObject on it, a 0x40-byte Message_SendToObject (+0x334) and row 3 as the result."),
}


def write_symbols(path):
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
            if va not in bodies:
                raise SystemExit(f"0x{va:08X} is not a function entry; refusing to seed it")
            writer.writerow([f"0x{va:08X}", name, "world", rationale, confidence, "",
                             f"src/recomp/gen/{bodies[va]['file']}"])
            added += 1
    return added


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", action="store_true", help="print body facts for every slot")
    parser.add_argument("--only", help="one slot offset, e.g. 0x430")
    parser.add_argument("--write", action="store_true", help="write known_cwserver_slots.csv")
    parser.add_argument("--write-symbols", action="store_true", help="append SYMBOLS_NEW to known_symbols.csv")
    args = parser.parse_args()
    if args.write:
        rows, inherited, sibling = write_csv(OUT)
        print(f"wrote {rows} rows to {OUT.relative_to(ROOT)} ({len(SLOTS)} derived from bodies, "
              f"{inherited} inherited from {WORLD_SLOTS.name}, {sibling} from its CWorld_ClientCore rows)")
        return
    if args.write_symbols:
        print(f"appended {write_symbols(SYMBOLS)} rows to {SYMBOLS.relative_to(ROOT)}")
        return
    bodies = base.load_bodies()
    symbols = base.load_symbols()
    strings = base.Strings(base.XBE)
    with VTABLES.open() as handle:
        table = [(int(row["slot_offset"], 16), int(row["function_va"], 16))
                 for row in csv.DictReader(handle) if row["class"] == "CWServer_Mod"]
    for offset, va in sorted(table):
        if args.only and offset != int(args.only, 16):
            continue
        if va not in bodies:
            print(f"+0x{offset:03X} 0x{va:08X} entry inside another function")
            continue
        print(base.format_facts(base.facts(va, bodies, symbols, strings), f"+0x{offset:03X}"))


if __name__ == "__main__":
    main()
