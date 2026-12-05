#!/usr/bin/env python3
"""Match CWClient_Mod vtable slots to 2006 method names from the slot bodies.

The 2006 header declares 392 virtuals across the chain and the 2004 image has 373 slots, so
the declared order cannot be walked onto the table. What does hold is the member layout the
bodies touch: CStr/CFStr is a pointer-sized handle, CMTime is an 8-byte double, and
CWClient_Mod's own fields begin at +0x1718, where the four shader bytes sit next to the six
m_Control_* floats at +0x1748..+0x175C and m_Control_Press at +0x1778. Every row below is
matched from its body; where two declarations have identical bodies the order is the only
discriminator and the row says so.

``--summary`` prints the fields, virtual calls, direct calls and strings of every slot;
``--write`` writes the curated table in SLOTS to ``known_cwclient_slots.csv``;
``--write-symbols`` appends the names in SYMBOLS_NEW to ``known_symbols.csv``. Parsing is
shared with ``cmwnd_slots``; nothing here edits the generated C or the reference source.
"""

import argparse
import csv
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cmwnd_slots as base

ROOT = base.ROOT
VTABLES = base.VTABLES
SYMBOLS = base.SYMBOLS
OUT = ROOT / "tools" / "function_names" / "known_cwclient_slots.csv"

HEADER = "class,slot_offset,method,source_file,source_line,confidence,evidence"
MOD = "P5/Projects/Main/GameWorld/WClientMod.h"
CLIENT = "P5/Shared/MOS/Classes/GameWorld/Client/WClient.h"
CORE = "P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.h"
MRTC = "P5/Shared/MCC/Mrtc.h"

# Field map used below (offsets observed in the 2004 bodies, not copied from 2006):
# +0x234 mode word (WCLIENT_MODE_*), +0x238 client state, +0x23C change-level state,
# +0x2A8/+0x2AC/+0x2B0/+0x2B4 registries, +0xB0C/+0xB18/+0xB1C object heap, +0xC2C view flags,
# +0x16FC record mode, +0x1718 m_bForceNoWorld, +0x1744..+0x1747 m_ShaderDiff/NV/Spec/SpecNV,
# +0x1748..+0x175C m_Control_Forward/Backward/Left/Right/Up/Down, +0x1760 m_Control_LookAdd,
# +0x1778 m_Control_Press, +0x1784 m_spWnd, +0x1988 m_InGameGUIWanted, +0x1990 m_InfoScreen,
# +0x1CC8/+0x1CCC m_TextureIDSneak0/m_TextureIDNVPerturb, +0x1CD0 the flag byte holding
# m_bRenderBorders..m_DebugCamera, +0x1CD4/+0x1CDC the look velocities, +0x1CEC/+0x1CF0 the
# pair of look scales.
SLOTS = {
    # --- CObj / CReferenceCount prefix -------------------------------------------------
    0x000: ("MRTC_GetRuntimeClass", MRTC, 1828, "high",
            "returns the CWClient_Mod registry descriptor 0x005462B4 and nothing else; MRTC_DECLARE at CObj (Mrtc.h:1828) is the declaration that emits this slot"),
    0x004: ("MRTC_VirtualCheck", MRTC, 1853, "high",
            "writes dword 0 to address 0 and returns, the deliberate null write CObj::MRTC_VirtualCheck declares inline"),
    0x008: ("~CWClient_Mod", MOD, 141, "high",
            "deleting destructor: the caller's bit 0 gates a free through 0x00307C80; one argument, ret 4"),
    0x00C: ("MRTC_ClassName", MRTC, 1855, "high",
            "calls slot 0 for the descriptor and returns its name field"),
    0x010: ("MRTC_Delete", MRTC, 1969, "high",
            "calls slot 0, then slot 8 with argument 1, null guarded"),
    0x014: ("Register", MOD, 325, "medium",
            "registers the Con_* command set into the environment registry through 0x003C8FE0 and 0x002F1530 and is reached from ClientCore::Create; WClientMod.h:325 declares Register for this class but not virtual, because the class that declares it virtual (CConsoleClient) is not in the tree"),

    # --- CWorld_Client, +0x200..+0x294 -------------------------------------------------
    0x200: ("Create", CLIENT, 124, "high",
            "an 18-line tail jump to 0x0021FF80, CWorld_ClientCore::Create, which builds the registries and the object heaps; the only CWorld_Client declaration that takes a CWC_CreateInfo"),
    0x204: ("Precache_Init", CLIENT, 126, "high",
            "resolves SYSTEM.TEXTURECONTEXT, loads SNEAKVIEW01 and SPECIAL_PBNVPerturb into +0x1CC8/+0x1CCC and calls wclient_precache_init"),
    0x208: ("Precache_Perform", CLIENT, 127, "high",
            "loads Content\\XDF\\%s.swwc through SYSTEM.WAVECONTEXT, walks the resource list and reports T:\\MemUsage\\; 1,644 lines, the largest slot in the block"),
    0x20C: ("Precache_GetItemName", CLIENT, 128, "high",
            "returns one of \"-\", \"resources\", \"textures\", \"sounds\" selected by the precache step"),
    0x210: ("Precache_GetProgress", CLIENT, 129, "high",
            "returns the progress counter at +0x28C scaled by the item count"),
    0x214: ("Precache_Status", CLIENT, 130, "high",
            "returns the precache step word at +0x28C"),
    0x218: ("SetViewFlags", CLIENT, 132, "high",
            "stores its two arguments at +0xC2C and +0xC30"),
    0x21C: ("GetViewFlags", CLIENT, 133, "high",
            "recomputed override: asks the window at +0x1784 and the object under the cursor and ORs the view flags; WClientMod.h:200 redeclares it without `virtual`, which is still an override"),
    0x220: ("GetClientMode", CLIENT, 137, "high",
            "returns [this+0x234], the word GetClientInfo also prints and GetLastSnapshotTime tests for WCLIENT_MODE_PAUSE (0x20)"),
    0x224: ("GetClientState", CLIENT, 138, "high",
            "returns [this+0x238]"),
    0x228: ("GetRecMode", CLIENT, 139, "high",
            "returns [this+0x16FC]"),
    0x22C: ("GetSplitScreenMode", CLIENT, 140, "high",
            "returns 1 unless the mode word at +0x238 says WCLIENT_MODE_SPLITSCREEN, and formats \"NOSPLIT\" for the dump"),
    0x230: ("GetClientInfo", CLIENT, 141, "high",
            "builds \"Client %s, S %d, CWS %d, Pl %s\" from +0x234, +0x238 and +0x23C, choosing PRIMARY or MIRROR"),
    0x234: ("CanRenderGame", CLIENT, 142, "high",
            "17-byte constant-returning stub, the inherited body of a pure declaration"),
    0x238: ("GetLastSnapshotTime", CLIENT, 143, "high",
            "returns the CMTime at +0x838, or +0x830 when WCLIENT_MODE_PAUSE is set in the low byte at +0x234; two returns, one argument because the CMTime is returned through a hidden pointer"),
    0x23C: ("GetLastCmdTime", CLIENT, 144, "high",
            "31-byte body returning a stored CMTime and doing nothing else"),
    0x240: ("GetInteractiveState", CLIENT, 145, "high",
            "compares the registry value against \"campaign\" and mixes in the state word at +0xB28"),
    0x244: ("HideHud", CLIENT, 147, "high",
            "returns bit 1 of the CWClient_Mod flag byte at +0x1CD0 (m_bHideHUD), which Con_ToggleShowHUD flips"),
    0x270: ("OnRegistryChange", CLIENT, 173, "high",
            "looks up WINDOW in the registry, calls wclient_on_registry_change and controller_look_config_update and rebuilds the window at +0x1784"),
    0x274: ("Registry_GetNum", CLIENT, 175, "high",
            "returns the child count of the registry at +0x2B4"),
    0x278: ("Registry_Get(int)", CLIENT, 176, "high",
            "67-byte bounds check and index into the registry at +0x2B4; byte-identical to +0x28C"),
    0x27C: ("Registry_GetRoot", CLIENT, 177, "high",
            "returns [this+0x2B4]; byte-identical to +0x290"),
    0x280: ("Registry_GetUser", CLIENT, 178, "medium",
            "returns [this+0x2B0]; the three registry getters at +0x280..+0x288 each return one fixed member, so only the declared order and the ascending offsets (+0x2B0, +0x2AC, +0x2A8) separate them"),
    0x284: ("Registry_GetGame", CLIENT, 179, "medium",
            "returns [this+0x2AC]; same caveat as +0x280"),
    0x288: ("Registry_GetEnvironment", CLIENT, 180, "medium",
            "returns [this+0x2A8]; same caveat as +0x280"),
    0x28C: ("Registry_GetNonConst(int)", CLIENT, 182, "high",
            "byte-identical body to +0x278, the non-const twin the header declares next to it"),
    0x290: ("Registry_GetRootNonConst", CLIENT, 183, "high",
            "byte-identical body to +0x27C"),
    0x294: ("IsClientObject", CLIENT, 188, "high",
            "bounds test against the object heap count at +0xB1C and a sign/extent check, no heap dereference"),
    0x298: ("Object_GetCD", CLIENT, 190, "high",
            "indexes the object heap at +0xB0C through the count at +0xB1C and returns the core-data pointer"),
    0x29C: ("Object_Get", CLIENT, 191, "medium",
            "the same heap index and the same two fields as +0x298; the bodies differ only in what they return, so the declared order is half the evidence"),
    0x2A0: ("Object_GetFirstCopy", CLIENT, 192, "medium",
            "heap index plus the copy list at +0xB18, returning the first copy; order is the only discriminator against +0x29C"),
    0x2A4: ("ClientObject_Get", CLIENT, 193, "high",
            "35-byte index into the client-object list, no heap walk and no field beyond the base"),
    0x2A8: ("Object_GetArray", CLIENT, 196, "medium",
            "returns the object TArray through a hidden pointer (ret 8); no other declared getter in this block returns the whole array"),

    0x3A0: ("Refresh", CLIENT, 298, "high",
            "reads \"WINDOW\" from the registry into m_spWnd (+0x1784), sets m_InGameGUIWanted (+0x1988), toggles WCLIENT_MODE_GUI in the mode word at +0x234, calls UpdateInGameGui (+0x504) and Net_UpdateLook (+0x4FC); every one of those is a line of CWClient_Mod::Refresh"),
    0x3B4: ("Dump", CLIENT, 310, "high",
            "1,172-line body that prints the CLIENT, REGISTRY, OBJECTS and CLIENTOBJECTS sections named by the WDUMP flags and calls the ClientCore dump it overrides; the only CWorld_Client declaration that takes a dump mask"),
    0x3BC: ("Execute", CORE, 377, "high",
            "resolves SYSTEM.CONSOLE and drives the console through slots 0, +0x10 and +0x20 inside an SEH frame, which is CWorld_ClientCore::Execute: ExecuteString wrapped so an exception returns false"),

    # --- CWClient_Mod's own new virtuals, 0x4FC..0x5D0 ---------------------------------
    0x4FC: ("Net_UpdateLook", MOD, 162, "high",
            "turns the accumulated look delta into slot +0x564 Con_Look, gated on the command time read through +0x248"),
    0x500: ("GUI_GetWindowsResource", MOD, 166, "high",
            "formats \"GUI\\CubeInv%d\" from m_ClientPlayerNr and resolves it through m_spGUIData"),
    0x504: ("UpdateInGameGui", MOD, 167, "high",
            "clears m_spWnd (+0x1784) and both window names when m_InGameGUIWanted (+0x1988) is clear"),
    0x508: ("SetInventoryWindow", MOD, 168, "high",
            "returns early when XWC_NOGUI is set in the environment, stores the ID, then creates the window from GUI_GetWindowsResource"),
    0x50C: ("SB_RenderInventory", MOD, 171, "high",
            "resolves SYSTEM and GAMECONTEXT, picks the window under the mouse through m_spWnd (+0x1784) and draws the inventory"),
    0x524: ("EnvBox_BeginCapture", MOD, 214, "high",
            "clears m_EnvBox_iFace at +0x1D0C and returns"),
    0x528: ("EnvBox_GetCamera", MOD, 215, "high",
            "reads m_EnvBox_iFace (+0x1D0C) and fills the caller's CMat4Dfp32, the only one of the four that writes a caller matrix"),
    0x52C: ("EnvBox_SetViewPort", MOD, 216, "high",
            "writes the face and size words (+0x1D0C/+0x1D10) and calls the 2D renderer"),
    0x530: ("EnvBox_CaptureFrame", MOD, 217, "high",
            "formats \"Screenshots\\EnvBox%.2d_%.1d.TGA\", resolves SYSTEM and saves the surface; the only EnvBox slot with a file name"),
    0x534: ("AddMoveCmd", MOD, 224, "high",
            "builds Move from the three control pairs, clamps each to +-1, scales by 256 and hands the CCmd to AddCmd (+0x480); the pairs are exactly the six floats +0x1748..+0x175C that the Con_Move* setters write"),
    0x538: ("Con_OverrideFilter", MOD, 240, "medium",
            "stores the single argument in the int at +0x1D20 and returns; m_OverrideFilter is declared immediately after the EnvBox block and this is the only one-argument int setter between AddMoveCmd and Con_MoveForward"),
    0x53C: ("Con_MoveForward", MOD, 241, "high",
            "stores the argument at +0x1748 and calls AddMoveCmd (+0x534)"),
    0x540: ("Con_MoveBackward", MOD, 242, "high",
            "stores at +0x174C and calls +0x534"),
    0x544: ("Con_MoveLeft", MOD, 243, "high",
            "stores at +0x1750 and calls +0x534"),
    0x548: ("Con_MoveRight", MOD, 244, "high",
            "stores at +0x1754 and calls +0x534"),
    0x54C: ("Con_MoveUp", MOD, 245, "high",
            "stores at +0x1758 and calls +0x534"),
    0x550: ("Con_MoveDown", MOD, 246, "high",
            "stores at +0x175C and calls +0x534"),
    0x554: ("Con_LookLeft", MOD, 247, "high",
            "m_Control_LookAdd[2] (+0x1768) += argument * the first look scale (+0x1CEC)"),
    0x558: ("Con_LookRight", MOD, 248, "high",
            "the same member with -=, which is the only difference from +0x554 and exactly the declared pair"),
    0x55C: ("Con_LookUp", MOD, 249, "high",
            "m_Control_LookAdd[1] (+0x1764) += argument * the second look scale (+0x1CF0)"),
    0x560: ("Con_LookDown", MOD, 250, "high",
            "the same member with -="),
    0x564: ("Con_Look", MOD, 250, "high",
            "two arguments; builds the 3-vector from the two scales, clears the aim-assist bit when it is set and sends the aim command through +0x480"),
    0x568: ("Con_LookVelocity", MOD, 251, "high",
            "two arguments; integrates m_Control_CurrentLookVelocity (+0x1CD4) into m_Control_TargetLookVelocity (+0x1CDC)"),
    0x56C: ("Con_LookVelocityX", MOD, 252, "high",
            "one argument, tail-calls +0x4FC Net_UpdateLook after the X update"),
    0x570: ("Con_LookVelocityY", MOD, 253, "high",
            "one argument, the same tail call for the other channel"),
    0x574: ("Con_ToggleCrouch", MOD, 254, "high",
            "toggles bit 8 of m_Control_Press (+0x1778) and sends the state bits; CONTROLBITS_CROUCH is 8, the mask Con_ReleaseAll keeps"),
    0x578: ("Con_Press", MOD, 258, "high",
            "ORs the argument into m_Control_Press (+0x1778) and sends the state bits"),
    0x57C: ("Con_PressAnalog", MOD, 259, "high",
            "rejects a channel outside 0..3 (MAX_ANALOGCHANNELS), builds the CONTROL_ANALOG CCmd (command 5, size 2) and stores the byte in m_Control_Analog"),
    0x580: ("Con_PressADC", MOD, 260, "high",
            "four arguments; compares the two floats and calls slot +0x578 Con_Press or +0x584 Con_Release, which are Con_PressADC's two branches"),
    0x584: ("Con_Release", MOD, 261, "high",
            "clears the argument's bits in m_Control_Press and sends the state bits"),
    0x588: ("Con_ReleaseAll", MOD, 262, "high",
            "keeps only bit 8 (mask 0xFFFFFFF7), clears the six control floats, both look velocities and the analog channels"),
    0x58C: ("Con_StringCmd", MOD, 263, "high",
            "int command plus string; rejects a length above 0xF0 through the Error helper (0x002F3910 + 0x004252B0) and forwards the string"),
    0x590: ("Con_StringCmdForced", MOD, 264, "high",
            "the same body as +0x58C without the length gate"),
    0x594: ("Con_GUI_Next", MOD, 265, "high",
            "one-byte CCmd with m_Cmd = 7, which is CONTROL_GUI_NEXT when CONTROL_GUI_PREV is CONTROL_LAST = 6, sent through AddCmd_Forced (+0x488)"),
    0x598: ("Con_GUI_Prev", MOD, 266, "high",
            "the same body with m_Cmd = 6 = CONTROL_GUI_PREV"),
    0x59C: ("Con_JoinGame", MOD, 267, "high",
            "reads SYSTEM and GAME_PROFILE, writes the profile name into the local player and finishes in Con_StringCmd (+0x58C)"),
    0x5A0: ("Con_AddItem", MOD, 268, "high",
            "returns on an empty string, otherwise calls Con_StringCmdForced (+0x590)"),
    0x5A4: ("Con_Summon", MOD, 269, "high",
            "returns on an empty string, otherwise calls Con_StringCmd (+0x58C)"),
    0x5A8: ("Con_MenuTrigger", MOD, 270, "high",
            "one-byte CCmd with m_Cmd = 10 = CONTROL_MENUTRIGGER, sent through AddCmd_Forced"),
    0x5AC: ("Con_ShowInfoScreen", MOD, 291, "high",
            "copies the argument into the CFStr at +0x1990 (0xFC bytes through rep movsd); m_InfoScreen is the only 252-byte string member this class assigns outright"),
    0x5B8: ("Con_ForceNoWorld", MOD, 297, "high",
            "read-modify-writes one byte at +0x1718 with the argument's zero flag, which is m_bForceNoWorld and the start of CWClient_Mod's own members"),
    0x5BC: ("Con_ToggleInvertMouse", MOD, 298, "high",
            "flips CONTROLLER_INVERTYAXIS through SYSTEM's options, calls UpdateControllerSettings and executes \"option_save\""),
    0x5C0: ("Con_ToggleShowHUD", MOD, 299, "high",
            "flips bit 1 of the flag byte at +0x1CD0, the bit HideHud (+0x244) reads"),
    0x5C4: ("Con_ShaderDiff", MOD, 303, "medium",
            "stores the low byte of the argument at +0x1744; the four setters +0x5C4..+0x5D0 are identical apart from the offset, so the mapping rests on declaration order and member order agreeing, which they do"),
    0x5C8: ("Con_ShaderDiffNV", MOD, 304, "medium",
            "stores at +0x1745; same caveat as +0x5C4"),
    0x5CC: ("Con_ShaderSpec", MOD, 305, "medium",
            "stores at +0x1746; same caveat as +0x5C4"),
    0x5D0: ("Con_ShaderSpecNV", MOD, 306, "medium",
            "stores at +0x1747; same caveat as +0x5C4"),
}

# New symbol rows: VA -> (name, confidence, rationale). Only VAs that are their own function
# start are listed; every one is a slot of the table, and rows already in known_symbols.csv are
# skipped on write.
SYMBOLS_NEW = {
    0x00015560: ("cobj_mrtc_virtual_check", "high",
                 "CObj::MRTC_VirtualCheck (Mrtc.h:1853): writes dword 0 to address 0 and returns; installed at +0x4 of the CWClient_Mod table."),
    0x001868B0: ("cwclient_mod_destructor", "high",
                 "CWClient_Mod::~CWClient_Mod (WClientMod.h:141): deleting destructor, frees through 0x00307C80 when the caller's bit 0 is set. Installed at +0x8."),
    0x0018D0A0: ("cwclient_mod_register", "medium",
                 "CWClient_Mod::Register (WClientMod.h:325): registers the Con_* command set into the environment registry through 0x003C8FE0 and 0x002F1530, reached from ClientCore::Create. Installed at +0x14; the base that declares it virtual (CConsoleClient) is not in the reference tree."),
    0x00186AA0: ("cwclient_mod_create", "high",
                 "CWClient_Mod::Create (WClient.h:124): tail jump to CWorld_ClientCore::Create at 0x0021FF80. Installed at +0x200."),
    0x00187010: ("cwclient_mod_precache_init", "high",
                 "CWClient_Mod::Precache_Init (WClient.h:126): SYSTEM.TEXTURECONTEXT, SNEAKVIEW01 and SPECIAL_PBNVPerturb into +0x1CC8/+0x1CCC, then wclient_precache_init. Installed at +0x204."),
    0x00229550: ("cworld_client_core_precache_perform", "high",
                 "CWorld_ClientCore::Precache_Perform (WClient.h:127): loads Content\\XDF\\%s.swwc through SYSTEM.WAVECONTEXT. Installed at +0x208."),
    0x00229E90: ("cworld_client_core_precache_get_item_name", "high",
                 "CWorld_ClientCore::Precache_GetItemName (WClient.h:128): returns \"-\", \"resources\", \"textures\" or \"sounds\" by precache step. Installed at +0x20C."),
    0x00229F50: ("cworld_client_core_precache_get_progress", "high",
                 "CWorld_ClientCore::Precache_GetProgress (WClient.h:129): progress counter at +0x28C over the item count. Installed at +0x210."),
    0x0018EAB0: ("cworld_client_core_set_view_flags", "high",
                 "CWorld_ClientCore::SetViewFlags (WClient.h:132): stores the two arguments at +0xC2C and +0xC30. Installed at +0x218."),
    0x00220BC0: ("cworld_client_core_get_client_info", "high",
                 "CWorld_ClientCore::GetClientInfo (WClient.h:141): \"Client %s, S %d, CWS %d, Pl %s\" from +0x234/+0x238/+0x23C. Installed at +0x230."),
    0x00048490: ("cworld_client_core_can_render_game", "high",
                 "CWorld_ClientCore::CanRenderGame (WClient.h:142): 17-byte constant-returning stub. Installed at +0x234."),
    0x00220E50: ("cworld_client_core_get_last_snapshot_time", "high",
                 "CWorld_ClientCore::GetLastSnapshotTime (WClient.h:143): +0x838 or +0x830 chosen by WCLIENT_MODE_PAUSE. Installed at +0x238."),
    0x00220E80: ("cworld_client_core_get_last_cmd_time", "high",
                 "CWorld_ClientCore::GetLastCmdTime (WClient.h:144): returns the stored CMTime. Installed at +0x23C."),
    0x00220F60: ("wclient_registry_get_num", "high",
                 "CWorld_Client::Registry_GetNum (WClient.h:175): child count of the registry at +0x2B4. Installed at +0x274."),
    0x00220FE0: ("wclient_registry_get_game", "medium",
                 "CWorld_Client::Registry_GetGame (WClient.h:179): returns +0x2AC. Installed at +0x284; the registry getters return fixed members, so order and offset carry this one."),
    0x00220FD0: ("wclient_registry_get_environment", "medium",
                 "CWorld_Client::Registry_GetEnvironment (WClient.h:180): returns +0x2A8. Installed at +0x288; same caveat as Registry_GetGame."),
    0x00226500: ("wclient_is_client_object", "high",
                 "CWorld_Client::IsClientObject (WClient.h:188): bounds test against the heap count at +0xB1C. Installed at +0x294."),
    0x00226540: ("wclient_object_get_cd", "high",
                 "CWorld_Client::Object_GetCD (WClient.h:190): heap index through +0xB0C/+0xB1C returning the core-data pointer. Installed at +0x298."),
    0x002265C0: ("wclient_object_get", "medium",
                 "CWorld_Client::Object_Get (WClient.h:191): the same heap index as Object_GetCD with a different return. Installed at +0x29C; the declared order is half the evidence."),
    0x00226690: ("wclient_object_get_first_copy", "medium",
                 "CWorld_Client::Object_GetFirstCopy (WClient.h:192): heap index plus the copy list at +0xB18. Installed at +0x2A0; order is the only discriminator against Object_Get."),
    0x0018E970: ("wclient_client_object_get", "high",
                 "CWorld_Client::ClientObject_Get (WClient.h:193): 35-byte index into the client-object list. Installed at +0x2A4."),
    0x002269A0: ("wclient_object_get_array", "medium",
                 "CWorld_Client::Object_GetArray (WClient.h:196): returns the object TArray through the hidden pointer. Installed at +0x2A8."),
    0x0018BF90: ("cwclient_mod_net_update_look", "high",
                 "CWClient_Mod::Net_UpdateLook (WClientMod.h:162): turns the accumulated look delta into Con_Look (+0x564). Installed at +0x4FC."),
    0x001873B0: ("cwclient_mod_gui_get_windows_resource", "high",
                 "CWClient_Mod::GUI_GetWindowsResource (WClientMod.h:166): \"GUI\\CubeInv%d\" resolved through m_spGUIData. Installed at +0x500."),
    0x00186C00: ("cwclient_mod_update_in_game_gui", "high",
                 "CWClient_Mod::UpdateInGameGui (WClientMod.h:167): clears m_spWnd (+0x1784) and the window names. Installed at +0x504."),
    0x001874D0: ("cwclient_mod_set_inventory_window", "high",
                 "CWClient_Mod::SetInventoryWindow (WClientMod.h:168): XWC_NOGUI gate, then the window create. Installed at +0x508."),
    0x00188A40: ("cwclient_mod_sb_render_inventory", "high",
                 "CWClient_Mod::SB_RenderInventory (WClientMod.h:171): SYSTEM + GAMECONTEXT, mouse pick through m_spWnd, draws the inventory. Installed at +0x50C."),
    0x0018B9A0: ("cwclient_mod_envbox_begin_capture", "high",
                 "CWClient_Mod::EnvBox_BeginCapture (WClientMod.h:214): clears m_EnvBox_iFace (+0x1D0C). Installed at +0x524."),
    0x0018B9E0: ("cwclient_mod_envbox_get_camera", "high",
                 "CWClient_Mod::EnvBox_GetCamera (WClientMod.h:215): fills the caller's CMat4Dfp32 from m_EnvBox_iFace. Installed at +0x528."),
    0x0018BB00: ("cwclient_mod_envbox_set_view_port", "high",
                 "CWClient_Mod::EnvBox_SetViewPort (WClientMod.h:216): writes +0x1D0C/+0x1D10 and calls the 2D renderer. Installed at +0x52C."),
    0x0018BC60: ("cwclient_mod_envbox_capture_frame", "high",
                 "CWClient_Mod::EnvBox_CaptureFrame (WClientMod.h:217): writes Screenshots\\EnvBox%.2d_%.1d.TGA. Installed at +0x530."),
    0x0018C040: ("cwclient_mod_refresh", "high",
                 "CWClient_Mod::Refresh (WClient.h:298): WINDOW from the registry, m_InGameGUIWanted (+0x1988), WCLIENT_MODE_GUI in +0x234, UpdateInGameGui (+0x504) and Net_UpdateLook (+0x4FC). Installed at +0x3A0."),
    0x00223680: ("wclient_dump", "high",
                 "CWorld_Client::Dump (WClient.h:310): prints the CLIENT, REGISTRY, OBJECTS and CLIENTOBJECTS sections named by the WDUMP flags. Installed at +0x3B4."),
    0x003C7F60: ("cworld_client_core_execute", "high",
                 "CWorld_ClientCore::Execute (WClient_Core.h:377): SYSTEM.CONSOLE driven through slots 0, +0x10 and +0x20 inside an SEH frame. Installed at +0x3BC."),
    0x0018D050: ("cwclient_mod_con_override_filter", "medium",
                 "CWClient_Mod::Con_OverrideFilter (WClientMod.h:240): stores the int argument in m_OverrideFilter at +0x1D20. Installed at +0x538."),
    0x0018C250: ("cwclient_mod_add_move_cmd", "high",
                 "CWClient_Mod::AddMoveCmd (WClientMod.h:224): three control pairs clamped to +-1, scaled by 256, handed to AddCmd (+0x480). Installed at +0x534."),
    0x0018C390: ("cwclient_mod_con_move_forward", "high",
                 "CWClient_Mod::Con_MoveForward (WClientMod.h:241): m_Control_Forward (+0x1748) = argument, AddMoveCmd. Installed at +0x53C."),
    0x0018C3B0: ("cwclient_mod_con_move_backward", "high",
                 "CWClient_Mod::Con_MoveBackward (WClientMod.h:242): +0x174C. Installed at +0x540."),
    0x0018C3D0: ("cwclient_mod_con_move_left", "high",
                 "CWClient_Mod::Con_MoveLeft (WClientMod.h:243): +0x1750. Installed at +0x544."),
    0x0018C3F0: ("cwclient_mod_con_move_right", "high",
                 "CWClient_Mod::Con_MoveRight (WClientMod.h:244): +0x1754. Installed at +0x548."),
    0x0018C410: ("cwclient_mod_con_move_up", "high",
                 "CWClient_Mod::Con_MoveUp (WClientMod.h:245): +0x1758. Installed at +0x54C."),
    0x0018C430: ("cwclient_mod_con_move_down", "high",
                 "CWClient_Mod::Con_MoveDown (WClientMod.h:246): +0x175C. Installed at +0x550."),
    0x0018C450: ("cwclient_mod_con_look_left", "high",
                 "CWClient_Mod::Con_LookLeft (WClientMod.h:247): m_Control_LookAdd[2] += argument * look scale. Installed at +0x554."),
    0x0018C480: ("cwclient_mod_con_look_right", "high",
                 "CWClient_Mod::Con_LookRight (WClientMod.h:248): the same member with -=. Installed at +0x558."),
    0x0018C4B0: ("cwclient_mod_con_look_up", "high",
                 "CWClient_Mod::Con_LookUp (WClientMod.h:249): m_Control_LookAdd[1] += argument * look scale. Installed at +0x55C."),
    0x0018C4E0: ("cwclient_mod_con_look_down", "high",
                 "CWClient_Mod::Con_LookDown (WClientMod.h:250): the same member with -=. Installed at +0x560."),
    0x0018C510: ("cwclient_mod_con_look", "high",
                 "CWClient_Mod::Con_Look (WClientMod.h:251): two arguments, aim command through +0x480. Installed at +0x564."),
    0x0018C5B0: ("cwclient_mod_con_look_velocity", "high",
                 "CWClient_Mod::Con_LookVelocity (WClientMod.h:252): integrates +0x1CD4 into +0x1CDC. Installed at +0x568."),
    0x0018C700: ("cwclient_mod_con_look_velocity_x", "high",
                 "CWClient_Mod::Con_LookVelocityX (WClientMod.h:253): one argument, tail-calls Net_UpdateLook (+0x4FC). Installed at +0x56C."),
    0x0018C730: ("cwclient_mod_con_look_velocity_y", "high",
                 "CWClient_Mod::Con_LookVelocityY (WClientMod.h:254): the same tail call for the other channel. Installed at +0x570."),
    0x0018C760: ("cwclient_mod_con_toggle_crouch", "high",
                 "CWClient_Mod::Con_ToggleCrouch (WClientMod.h:255): toggles CONTROLBITS_CROUCH (8) in m_Control_Press (+0x1778). Installed at +0x574."),
    0x0018C7F0: ("cwclient_mod_con_press", "high",
                 "CWClient_Mod::Con_Press (WClientMod.h:258): ORs the argument into m_Control_Press and sends the state bits. Installed at +0x578."),
    0x0018C870: ("cwclient_mod_con_press_analog", "high",
                 "CWClient_Mod::Con_PressAnalog (WClientMod.h:259): channel 0..3 gate and a CONTROL_ANALOG command (5, size 2). Installed at +0x57C."),
    0x0018C8E0: ("cwclient_mod_con_press_adc", "high",
                 "CWClient_Mod::Con_PressADC (WClientMod.h:260): compares the two floats and calls Con_Press (+0x578) or Con_Release (+0x584). Installed at +0x580."),
    0x0018C930: ("cwclient_mod_con_release", "high",
                 "CWClient_Mod::Con_Release (WClientMod.h:261): clears the argument's bits in m_Control_Press. Installed at +0x584."),
    0x0018C9C0: ("cwclient_mod_con_release_all", "high",
                 "CWClient_Mod::Con_ReleaseAll (WClientMod.h:262): keeps only CONTROLBITS_CROUCH (mask 0xFFFFFFF7) and clears the control state. Installed at +0x588."),
    0x0018CBB0: ("cwclient_mod_con_string_cmd", "high",
                 "CWClient_Mod::Con_StringCmd (WClientMod.h:263): length gate through the Error helper, then the string command. Installed at +0x58C."),
    0x0018CC50: ("cwclient_mod_con_string_cmd_forced", "high",
                 "CWClient_Mod::Con_StringCmdForced (WClientMod.h:264): the same body without the gate. Installed at +0x590."),
    0x0018D000: ("cwclient_mod_con_gui_next", "high",
                 "CWClient_Mod::Con_GUI_Next (WClientMod.h:265): one-byte CCmd, m_Cmd = CONTROL_GUI_NEXT (7), AddCmd_Forced. Installed at +0x594."),
    0x0018CFB0: ("cwclient_mod_con_gui_prev", "high",
                 "CWClient_Mod::Con_GUI_Prev (WClientMod.h:266): the same body with m_Cmd = CONTROL_GUI_PREV (6). Installed at +0x598."),
    0x0018CDA0: ("cwclient_mod_con_join_game", "high",
                 "CWClient_Mod::Con_JoinGame (WClientMod.h:267): GAME_PROFILE into the local player, then Con_StringCmd (+0x58C). Installed at +0x59C."),
    0x0018CCF0: ("cwclient_mod_con_add_item", "high",
                 "CWClient_Mod::Con_AddItem (WClientMod.h:268): empty-string guard, then Con_StringCmdForced (+0x590). Installed at +0x5A0."),
    0x0018CD20: ("cwclient_mod_con_summon", "high",
                 "CWClient_Mod::Con_Summon (WClientMod.h:269): empty-string guard, then Con_StringCmd (+0x58C). Installed at +0x5A4."),
    0x0018CD50: ("cwclient_mod_con_menu_trigger", "high",
                 "CWClient_Mod::Con_MenuTrigger (WClientMod.h:270): one-byte CCmd, m_Cmd = CONTROL_MENUTRIGGER (10). Installed at +0x5A8."),
    0x0018C1F0: ("cwclient_mod_con_show_info_screen", "high",
                 "CWClient_Mod::Con_ShowInfoScreen (WClientMod.h:291): copies the argument into m_InfoScreen at +0x1990. Installed at +0x5AC."),
    0x0018C230: ("cwclient_mod_con_force_no_world", "high",
                 "CWClient_Mod::Con_ForceNoWorld (WClientMod.h:297): read-modify-write of the m_bForceNoWorld bitfield at +0x1718. Installed at +0x5B8."),
    0x0018CE60: ("cwclient_mod_con_toggle_invert_mouse", "high",
                 "CWClient_Mod::Con_ToggleInvertMouse (WClientMod.h:298): flips CONTROLLER_INVERTYAXIS and saves the options. Installed at +0x5BC."),
    0x0018CF90: ("cwclient_mod_con_toggle_show_hud", "high",
                 "CWClient_Mod::Con_ToggleShowHUD (WClientMod.h:299): flips m_bHideHUD, bit 1 of the byte at +0x1CD0. Installed at +0x5C0."),
    0x0018D060: ("cwclient_mod_con_shader_diff", "medium",
                 "CWClient_Mod::Con_ShaderDiff (WClientMod.h:303): stores the argument byte at +0x1744. Installed at +0x5C4."),
    0x0018D070: ("cwclient_mod_con_shader_diff_nv", "medium",
                 "CWClient_Mod::Con_ShaderDiffNV (WClientMod.h:304): +0x1745. Installed at +0x5C8; the four setters are identical but for the offset."),
    0x0018D080: ("cwclient_mod_con_shader_spec", "medium",
                 "CWClient_Mod::Con_ShaderSpec (WClientMod.h:305): +0x1746. Installed at +0x5CC; same caveat."),
    0x0018D090: ("cwclient_mod_con_shader_spec_nv", "medium",
                 "CWClient_Mod::Con_ShaderSpecNV (WClientMod.h:306): +0x1747. Installed at +0x5D0; same caveat."),
}


def table_rows():
    rows = []
    for offset in sorted(SLOTS):
        method, source, line, confidence, evidence = SLOTS[offset]
        rows.append(["CWClient_Mod", f"+0x{offset:03X}", method, source, line, confidence, evidence])
    return rows


def write_csv(path):
    generated = {f"+0x{off:03X}" for off in SLOTS}
    kept = []
    if path.exists():
        with path.open() as handle:
            for row in csv.DictReader(handle):
                if row["class"] == "CWClient_Mod" and row["slot_offset"] in generated:
                    continue
                kept.append([row[key] for key in
                             ("class", "slot_offset", "method", "source_file", "source_line",
                              "confidence", "evidence")])
    kept.sort(key=lambda row: (row[0], int(row[1], 16)))
    with path.open("w", newline="") as handle:
        handle.write(HEADER + "\n")
        writer = csv.writer(handle, quoting=csv.QUOTE_MINIMAL)
        writer.writerows(table_rows())
        writer.writerows(kept)
    return len(SLOTS)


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
            writer.writerow([f"0x{va:08X}", name, "ui", rationale, confidence, "",
                             f"src/recomp/gen/{bodies[va]['file']}"])
            added += 1
    return added


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", action="store_true", help="print body facts for every slot")
    parser.add_argument("--only", help="one slot offset, e.g. 0x534")
    parser.add_argument("--write", action="store_true", help="write known_cwclient_slots.csv")
    parser.add_argument("--write-symbols", action="store_true", help="append SYMBOLS_NEW to known_symbols.csv")
    args = parser.parse_args()
    if args.write:
        print(f"wrote {write_csv(OUT)} rows to {OUT.relative_to(ROOT)}")
        return
    if args.write_symbols:
        print(f"appended {write_symbols(SYMBOLS)} rows to {SYMBOLS.relative_to(ROOT)}")
        return
    bodies = base.load_bodies()
    symbols = base.load_symbols()
    strings = base.Strings(base.XBE)
    with VTABLES.open() as handle:
        table = [(int(row["slot_offset"], 16), int(row["function_va"], 16))
                 for row in csv.DictReader(handle) if row["class"] == "CWClient_Mod"]
    for offset, va in sorted(table):
        if args.only and offset != int(args.only, 16):
            continue
        if va not in bodies:
            print(f"+0x{offset:03X} 0x{va:08X} entry inside another function")
            continue
        print(base.format_facts(base.facts(va, bodies, symbols, strings), f"+0x{offset:03X}"))


if __name__ == "__main__":
    main()
