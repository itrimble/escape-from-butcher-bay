#!/usr/bin/env python3
"""Label CWorldDataCore's dispatch table from the bodies, and fix the table's length.

The committed ``known_vtables.csv`` row for CWorldDataCore lists 99 slots. The table that
the constructor ``0x001E9F90`` installs at ``0x0050D2F8`` ends at ``+0x120``; the 26
entries after it (``+0x124..+0x188``) are the vtables of the member arrays, of MRTC_Thread and
of CReferenceCount, which sit back to back in .rdata with no terminator, so the
"read until a non-code dword" rule in ``vtable_map.vtable_slots`` walked into them. The
boundary is not a judgement call:

* ``+0x124``'s slot 0 is ``0x002EC2F0``, which returns the *CObj* descriptor ``0x0053A1FC``,
  not this class's ``0x005469BC``. No class table repeats a foreign descriptor getter.
* The constructor stores ``0x50D41C`` (``0x50D2F8 + 0x124``) at ``this + 0x5C``, the vtable
  pointer of the ``TArray<CWD_ResourceClassDesc>`` member ``m_lClasses``; ``+0x124`` is a
  member's table, not a late slot of this one.

So the class has 73 slots (``0x000..0x120``), and 26 of the 99 committed rows belong to the
neighbours. ``--summary`` prints that check and the body facts for every slot.

The 2006 chain (CObj, CReferenceCount, NScript::CClient, CConsoleClient, CWorldData,
CWorldDataCore) declares 80 slots when ``CScriptClient`` is aliased to ``NScript::CClient``.
The 2004 image has 73, and the difference is accounted for exactly: CClient's
RegisterToParser/UnRegister pair (three slots), ResourceExistsPartial, GetResourceList, one of
the two world-open methods, and Con_RS_UpdateRegistry have no slot here. Two blocks are also
stored in a different order (Hash_Clear before Hash_Update is the declared order in both; the
GetResourceIndex/GetResource overloads are not), which is why a single offset shift cannot be
projected onto the table and each slot is read from its body.

``--write`` writes the table; ``--write-symbols`` appends ``SYMBOLS_NEW`` to
``known_symbols.csv``. Nothing here edits the generated C, the reference source or the
committed slot tables.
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
OUT = ROOT / "tools" / "function_names" / "known_datacore_slots.csv"
TABLE = 0x0050D2F8
TABLE_SLOTS = 73  # 0x120 / 4 + 1: the last real slot is Con_RS_ResourcesSorted at +0x120

HEADER = "class,slot_offset,method,source_file,source_line,confidence,evidence"
HDR = "P5/Shared/MOS/Classes/GameWorld/WDataCore.h"
BASE_HDR = "P5/Shared/MOS/Classes/GameWorld/WData.h"
MRTC = "P5/Shared/MCC/Mrtc.h"
CONSOLE = "P5/Shared/MSystem/Misc/MConsole.h"

# Member offsets this pass verified in the 2004 bodies (they differ from 2006 where noted):
# +0x10 m_TouchTime (CMTime, first half of the 8-byte pair at +0x70 is m_TimeLastRefresh),
# +0x20 m_Loader (CWorldDataLoader: vptr +0x20, queue TArray +0x28), +0x48 m_lspTC,
# +0x50 m_lspWC, +0x58 m_spTCVideo, +0x5C m_lClasses (data +0x60, 0x20-byte elements),
# +0x64 m_lspResources (data +0x68), +0x70 m_TimeLastRefresh, +0x78 m_TimeLastHibernate,
# +0x80 m_iLastHibernate, +0x84 m_lspResourceForceIncludeRef, +0x8C m_spHash,
# +0x90 m_spAsyncCopyContext, +0x94 m_AsyncDisable, +0x98 m_CachePath, +0xA0 m_lWorldPathes
# (data +0xA4), +0xA8 m_spGameReg, +0xAC m_lCreateFlagsStack / +0xBC m_iCreateFlagsStack,
# +0xCC/+0x1CC/+0x2CC m_WorldName/-Client/-Server (CFStr, 0x100 bytes each),
# +0x3CC/+0x3D0/+0x3D4 m_XDFSize_Server/-Precache/-MaxPos.
SLOTS = {
    # --- CObj / CReferenceCount prefix ------------------------------------------------
    0x000: ("MRTC_GetRuntimeClass", MRTC, 1828, "high",
            "seven bytes, mov eax,0x005469BC; ret: the CWorldDataCore registry descriptor and nothing else. MRTC_DECLARE at CObj is the declaration that emits the slot"),
    0x004: ("MRTC_VirtualCheck", MRTC, 1853, "high",
            "writes dword 0 to address 0 and returns (0x00015560), the body CObj::MRTC_VirtualCheck declares inline"),
    0x008: ("~CWorldDataCore", HDR, 169, "high",
            "deleting destructor: calls 0x001EA1D0 on this (the member destructors), then frees the block through 0x00307C80 when bit 0 of the caller's argument is set; ret 4"),
    0x00C: ("MRTC_ClassName", MRTC, 1855, "high",
            "calls slot 0 for the descriptor and returns its first field, the class name string (0x002EC2A0)"),
    0x010: ("MRTC_Delete", MRTC, 1969, "high",
            "calls slot 0, then slot 8 with argument 1, null guarded (0x002EC2D0); the one virtual CReferenceCount adds to CObj's four"),

    # --- NScript::CClient / CConsoleClient ---------------------------------------------
    0x014: ("Register", HDR, 325, "high",
            "registers the console commands through 0x003C8E30 with this and a member thunk per name: rs_updatesurfaces -> +0x108, rs_updateanims -> +0x10C, rs_updatemodels -> +0x110, rs_classes -> +0x114, rs_resources -> +0x118, rs_resourcesbyclass -> +0x11C, rs_resourcessorted -> +0x120, rs_asynccacheblock -> +0xAC (thunks 0x001F2120..0x001F2110 and 0x00346CE0). Eight commands; the 2006 body registers nine, adding rs_updateregistry"),
    0x018: ("AddToConsole", CONSOLE, 37, "high",
            "resolves SYSTEM.CONSOLE (0x4F1D78) through the system registry object, compares the result against the CConsole descriptor 0x00545B48, appends this to the console's subsystem TArray at +0x44 (0x003D7510) and registers its commands through 0x003C8960"),
    0x01C: ("RemoveFromConsole", CONSOLE, 38, "high",
            "the twin of +0x18 against 0x003D7560: unregisters through 0x003C8BF0 and removes this from the console's subsystem array"),

    # --- CWorldData, as declared in WDataCore.h ----------------------------------------
    0x020: ("Create", HDR, 170, "high",
            "builds m_lClasses from the literals CWRes_DLL/DLL, CWRes_Class/CLS, CWRes_Model_XW/BSP ... CWRes_Model_Glass/XGL and reads WORLDPATH, CACHEPATH, SYSTEM.TEXTURECONTEXT, SYSTEM.WAVECONTEXT, SYSTEM.SURFACECONTEXT and LOADRESOURCES; calls slot +0x18 (AddToConsole), as the 2006 body does"),
    0x024: ("OnRefresh", HDR, 171, "high",
            "snapshots the tick counter (0x002F3940 / 0x0002C750) into +0x70 and copies it to +0x10 (m_TimeLastRefresh, then m_TouchTime), calls slot +0xEC (Resource_AutoHibernate), then calls slot +0x9C (Resource_AsyncCacheRefresh) with an empty CStr when +0x94 (m_AsyncDisable) is zero: both halves of the 2006 body, PLATFORM_XBOX1 block included"),
    0x028: ("Hash_Clear", HDR, 146, "high",
            "locks m_WDataLock, releases the hash object at +0x8C through its slot +0x10 and nulls the field. No call to 0x001EEBB0, which is what separates it from +0x2C"),
    0x02C: ("Hash_Update", BASE_HDR, 216, "high",
            "same lock and release, then calls 0x001EEBB0 (Hash_Insert) with this: the extra call the 2006 Hash_Update makes and Hash_Clear does not"),
    0x030: ("ResolveFileName", HDR, 188, "high",
            "calls the CWorldData static resolver 0x001EDD30 with m_lWorldPathes.GetBasePtr() (+0xA4) and a path count derived from m_CachePath (+0x98) and the _bAllowCache argument, then CDiskUtil::FileExists / CreatePath / CpyFile and ConOutL on the cache-copy branch"),
    0x034: ("ResolvePath", HDR, 189, "high",
            "calls slot +0x30 and returns CStr::GetPath (0x002F2300) of the result"),
    0x038: ("ResolveDirectory", HDR, 190, "high",
            "walks m_lWorldPathes backwards, reads each directory through CDirectoryNode (0x002F6F30), splits archive from plain entries through 0x003076A0/0x003077E0 and appends to a TArray_SimpleSortable<CStr> (0x002F4920)"),
    0x03C: ("AddWorldPath", HDR, 192, "high",
            "TArray<CStr>::Add on the array at +0xA0 and returns true"),
    0x040: ("RemoveWorldPath", HDR, 193, "high",
            "scans the array at +0xA0 comparing each element through 0x002EDD90, deletes the match through 0x002F4B00 and returns true, else false"),
    0x044: ("GetBasePath", HDR, 196, "high",
            "returns m_lWorldPathes[0]: loads the array header at +0xA4, its list at +0x18 and copies element 0 through the CStr assign 0x002F1380"),
    0x048: ("GetGameReg", HDR, 200, "high",
            "returns [this+0xA8] and nothing else; the field the 2006 inline body returns and the one Resource_AsyncCacheRefresh dereferences for FindChild(\"AsyncCache\")"),
    0x04C: ("GetTextureContainers", HDR, 202, "high",
            "returns this+0x48, the address of the TArray<spCTextureContainer> member"),
    0x050: ("GetResourceClassName", HDR, 205, "high",
            "bounds-checks the index against the descriptor array at +0x60 (list at +0x18, 0x20-byte elements), raises GetResourceClassName's Error through 0x002F3910/0x004252B0, then returns the element's m_ClassName at +4"),
    0x054: ("GetResourceClassPrefix", HDR, 206, "high",
            "the same bounds check and Error, returning the element's m_Prefix at +0xC; the two adjacent descriptor getters"),
    0x058: ("ResourceExists", HDR, 208, "high",
            "locks, returns 0 when m_spHash (+0x8C) is null, fixes the name with StrFixFilename and returns m_spHash->GetIndex (0x00309B50) as (iRC >= 0) ? iRC : 0"),
    0x05C: ("AddResource", HDR, 209, "high",
            "locks, scans m_lspResources (+0x64, data +0x68) for a null slot from index 1, writes m_iRc into the resource and calls 0x001EEBB0 (Hash_Insert); falls back to TArray::Add (0x002F4920) and returns the index"),
    0x060: ("GetResourceIndex(const char*, CMapData*)", HDR, 214, "high",
            "checks StrLen >= 4 and name[3] == ':', loops the descriptor array at +0x60 comparing three-character prefixes through 0x00416045 and tail-calls the three-argument overload at +0x64. The 2004 table stores this overload before the other one, the reverse of the 2006 declaration order"),
    0x064: ("GetResourceIndex(const char*, int, CMapData*)", HDR, 213, "high",
            "calls ResourceExists (+0x58) first, validates the class index, creates the object through MRTC_GetObjectManager (0x00369250), applies m_lCreateFlagsStack[m_iCreateFlagsStack] at +0xAC/+0xBC, then AddResource (+0x5C) and Resource_Load (+0xD8) for a precache resource"),
    0x068: ("GetResource(int)", HDR, 216, "high",
            "locks, bounds-checks the index against m_lspResources (+0x68) and returns the element or 0; the 2004 table stores it one slot before the name-based GetResource"),
    0x06C: ("GetResource(const char*, int, CMapData*)", HDR, 215, "high",
            "calls slot +0x64 (GetResourceIndex) and passes the result to slot +0x68 (GetResource): the two-call body of the name-based getter"),
    0x070: ("GetResourceRef", HDR, 217, "high",
            "the same bounds check as +0x68, but copies the element into a TPtr, incrementing the reference count at +4 of the object"),
    0x074: ("XDF_GetSize", HDR, 245, "high",
            "returns [this+0x3CC] + [this+0x3D0] and nothing else: m_XDFSize_Server + m_XDFSize_Precache"),
    0x078: ("XDF_GetPosition", HDR, 246, "high",
            "compares CDiskUtil::XDF_GetCurrent().UpperCase() against \"PRECACHE.XDF\" (0x50D58C), adds m_XDFSize_Server (+0x3CC), keeps the maximum in m_XDFSize_MaxPos (+0x3D4) and returns it"),
    0x07C: ("Resource_WorldNeedXDF", HDR, 251, "medium",
            "builds \"XDF\\\" + name + \"_Precache.XDF\" with CStr::operator+ (0x002F18D0), resolves it through slot +0x30, reads XDF_PATH and XDF_CREATE through the SYSTEM registry object and calls the shared opener 0x001EFA10: the client precache-XDF path WorldNeedXDF owns. Caveat in the report: it never writes m_WorldNameClient, so the 2004 form took the world name as an argument"),
    0x080: ("Resource_WorldCloseClient", HDR, 253, "high",
            "clears the CFStr at +0x1CC through its slot +0x54 and calls 0x001F0040 (Resource_WorldClose), whose body tests +0x1CC and +0x2CC: the client branch"),
    0x084: ("Resource_WorldOpenServer", HDR, 255, "medium",
            "zeroes the three sizes at +0x3CC/+0x3D0/+0x3D4, builds \"XDF\\..._Server.XDF\" and \"_Server.XDL\" and calls 0x001EFA10; the 2006 Resource_WorldOpenServer zeroes the same three fields. Caveat: no write to m_WorldNameServer, unlike the 2006 body"),
    0x088: ("Resource_WorldCloseServer", HDR, 256, "high",
            "identical to +0x80 against the CFStr at +0x2CC, then Resource_WorldClose"),
    0x08C: ("Resource_GetCreateFlags", HDR, 259, "high",
            "returns m_lCreateFlagsStack[m_iCreateFlagsStack]: a byte load at this+0xAC indexed by the depth at this+0xBC"),
    0x090: ("Resource_PushCreateFlags", HDR, 260, "high",
            "locks, stores the argument at m_lCreateFlagsStack[++depth] (+0xAC/+0xBC) and raises Error(\"Resource_PopCreateFlags\", \"Stack overflow.\") past WRESOURCE_CREATEFLAGSSTACKDEPTH"),
    0x094: ("Resource_PopCreateFlags", HDR, 261, "high",
            "locks, decrements +0xBC and raises the same Error with \"Stack underflow.\" when it goes below zero"),
    0x098: ("Resource_GetMaxIndex", HDR, 263, "high",
            "returns m_lspResources.Len()-1: [this+0x68] header, length at +4, minus one"),
    0x09C: ("Resource_AsyncCacheRefresh", HDR, 281, "high",
            "returns true when m_AsyncDisable (+0x94) has bit 0, else FindChild(\"AsyncCache\") on m_spGameReg (+0xA8), creates the CAsyncCopy when the context at +0x90 is null, and sets +0x94 |= 1 when the copy is done or the key is missing"),
    0x0A0: ("Resource_AsyncCacheEnable", HDR, 284, "high",
            "for mask 0x70000000 with a live context it calls Resume (0x002FA050); otherwise it clears the bits in m_AsyncDisable (+0x94, and with ~mask) and resumes the context"),
    0x0A4: ("Resource_AsyncCacheDisable", HDR, 285, "high",
            "the mirror: calls Pause (0x002FA020) for the 0x70000000 case and ORs the mask into m_AsyncDisable otherwise"),
    0x0A8: ("Resource_AsyncCacheGetEnabled", HDR, 286, "high",
            "returns [this+0x94] and nothing else, m_AsyncDisable"),
    0x0AC: ("Resource_AsyncCacheBlockOnCategory", HDR, 282, "high",
            "the console thunk 0x00346CE0 (rs_asynccacheblock) tail-jumps here; the body locks, refreshes through +0x9C, returns when m_AsyncDisable has bit 0 and spins on CAsyncCopy::CategoryDone with OS_Sleep(1)"),
    0x0B0: ("Resource_AsyncCacheBlockOnFile", HDR, 283, "high",
            "calls slot +0xAC with _Category-1, refreshes through +0x9C, then SetPrio and a PrioDone sleep loop on the context at +0x90"),
    0x0B4: ("Resource_AsyncCacheCategoryDone", HDR, 287, "medium",
            "refreshes through +0x9C, returns true when m_AsyncDisable has bit 0, else returns CAsyncCopy::CategoryDone(_Category) through 0x001ED630"),
    0x0B8: ("Resource_AsyncCacheFileDone", HDR, 288, "medium",
            "calls slot +0xB4 with _Category-1, refreshes, then SetPrio (0x001ED6B0) and PrioDone (0x001ED7D0) on the context at +0x90"),
    0x0BC: ("Resource_GetFlags", HDR, 265, "high",
            "GetResource through slot +0x68 and returns the byte m_Flags at object+0x10"),
    0x0C0: ("Resource_IsValid", HDR, 266, "high",
            "locks, bounds-checks m_lspResources (+0x68) and returns true only when the element is non-null"),
    0x0C4: ("Resource_GetClass", HDR, 267, "high",
            "GetResource (+0x68) then the resource's virtual +0x20 (CWResource::GetClass)"),
    0x0C8: ("Resource_GetName", HDR, 268, "high",
            "GetResource (+0x68) then the resource's CStr name through its virtuals +0x1C and +0x14"),
    0x0CC: ("Resource_GetClassPrefix", HDR, 269, "high",
            "GetResource (+0x68), the resource's GetClass (+0x20) and this class's descriptor getter (+0x54)"),
    0x0D0: ("Resource_Delete", HDR, 270, "high",
            "locks, returns when slot +0xC0 (Resource_IsValid) is false, hands the resource to the loader's RemoveFromQueue ([this+0x20]+0x1C, 0x001F17F0), nulls the array element and removes the id from the hash"),
    0x0D4: ("Resource_Unload", HDR, 271, "medium",
            "locks, GetResource (+0x68), RemoveFromQueue on the loader at +0x20, the resource's OnUnload virtual and clears WRESOURCE_LOADED in its m_Flags"),
    0x0D8: ("Resource_Load", HDR, 272, "medium",
            "GetResource (+0x68), the CDiskUtil::GetCorrupt test, then m_Loader.AddToQueue(pRc, 0) through [this+0x20], folding m_Loader.m_Status into CDiskUtil::AddCorrupt"),
    0x0DC: ("Resource_LoadSync", HDR, 273, "medium",
            "the same entry with AddToQueue(pRc, 1), then a loop on the resource's IsLoaded with OS_Sleep(5) (0x002F94D0) and the corrupt checks inside it"),
    0x0E0: ("Resource_Precache", HDR, 274, "medium",
            "two arguments; GetResource, Resource_LoadSync (+0xDC) when the resource is not loaded, then the resource's OnPrecache with the engine pointer"),
    0x0E4: ("Resource_PostPrecache", HDR, 275, "medium",
            "two arguments; the same guards and the resource's OnPostPrecache virtual (+0x44) with the engine pointer"),
    0x0E8: ("Resource_Touch", HDR, 276, "medium",
            "GetResource (+0x68) then copies m_TouchTime (+0x10) into the resource's m_TouchTime"),
    0x0EC: ("Resource_AutoHibernate", HDR, 278, "high",
            "reads the CMTime pair at +0x70/+0x78, advances m_iLastHibernate (+0x80), walks m_lspResources calling slots +0x20/+0x24/+0x28/+0x30/+0x34/+0x68/+0xD4 and updates the class statistics; the address known_symbols.csv already names"),
    0x0F0: ("Resource_DeleteUnreferenced", HDR, 279, "medium",
            "walks m_lspResources testing m_Flags (+0x11) and the object reference count at +4 before deleting through slot +0xD0"),
    0x0F4: ("GetWCList", HDR, 291, "high",
            "copies the TArray at +0x50 (m_lspWC) into the caller's return slot through 0x001F18F0"),
    0x0F8: ("AddWC", HDR, 292, "high",
            "TArray::Add (0x002F4920) on the array at +0x50, then releases the temporary reference the added TPtr took"),
    0x0FC: ("RemoveWC", HDR, 296, "high",
            "scans the array at +0x50 comparing each element through 0x002EDD90 and calls TArray::Del (0x002F4B00) on the match"),
    0x100: ("ClearClassStatistics", HDR, 310, "high",
            "loops m_lspResources (+0x68) through slot +0x68, tests the resource's GetClass (+0x20) against 1 (WRESOURCE_CLASS_WOBJECTCLASS) and calls its ClearStats"),
    0x104: ("UpdateResourceClass", HDR, 314, "high",
            "loops m_lspResources calling Resource_GetClassPrefix (+0xCC), strcmp against the argument, Resource_Unload (+0xD4) and Resource_Load (+0xD8); then resolves SYSTEM and broadcasts CSS_MSG_PRECACHEHINT"),
    0x108: ("Con_RS_UpdateSurfaces", HDR, 317, "high",
            "the console thunk 0x001F2120 (rs_updatesurfaces) tail-jumps here: SYSTEM.SURFACECONTEXT, UpdateSurfaces(m_lWorldPathes[0]+\"Surfaces\\\") and ConOutL of the surface count"),
    0x10C: ("Con_RS_UpdateAnims", HDR, 318, "high",
            "thunk 0x001F2130 (rs_updateanims): UpdateResourceClass(\"ANM\") and (\"AMP\")"),
    0x110: ("Con_RS_UpdateXMD", HDR, 319, "high",
            "thunk 0x001F2140 (rs_updatemodels): UpdateResourceClass(\"XMD\"), (\"CTM\") and (\"CMF\")"),
    0x114: ("Con_RS_Classes", HDR, 321, "high",
            "thunk 0x001F2150 (rs_classes): clears m_MemUsed/m_nResources on every descriptor at +0x60, accumulates them from m_lspResources (+0x68) and prints one line per class"),
    0x118: ("Con_RS_Resources", HDR, 322, "high",
            "thunk 0x001F2160 (rs_resources): walks m_lspResources through slot +0x68 and prints id, class, flags, memory and name per resource"),
    0x11C: ("Con_RS_ResourcesByClass", HDR, 323, "high",
            "thunk 0x001F2100 (rs_resourcesbyclass): collects the resources of one class into a sortable array (0x00334130) and prints them in order"),
    0x120: ("Con_RS_ResourcesSorted", HDR, 324, "high",
            "thunk 0x001F2110 (rs_resourcessorted): for each class writes a LogFile rule and calls slot +0x11C"),
}

# The 26 rows after the table's end belong to other objects; the reason each is not a slot.
# 0x124..0x130 is the four-entry TArray<CWD_ResourceClassDesc> table the constructor installs
# at this+0x5C; 0x134..0x164 is the MRTC_Thread table, which starts at Thread_GetState (the
# four bodies there return m_Thread_State, m_Thread_pContext, state&1 and (state>>1)&1, i.e.
# MRTC_Thread_Core's first four virtuals); 0x168..0x178 is CReferenceCount; 0x17C..0x188 is
# the local CWD_ResourceClassDesc.
NEIGHBOURS = {
    "+0x124": "TArray<CWD_ResourceClassDesc> table (m_lClasses, installed at this+0x5C), slot 0",
    "+0x128": "m_lClasses array table, slot 1",
    "+0x12C": "m_lClasses array table, slot 2",
    "+0x130": "m_lClasses array table, slot 3",
    "+0x134": "MRTC_Thread table, Thread_GetState (returns m_Thread_State at +4)",
    "+0x138": "MRTC_Thread table, Thread_GetContext (returns +8)",
    "+0x13C": "MRTC_Thread table, Thread_IsCreated (state & 1)",
    "+0x140": "MRTC_Thread table, Thread_IsTerminating ((state >> 1) & 1)",
    "+0x144": "MRTC_Thread table, slot 4",
    "+0x148": "MRTC_Thread table, slot 5",
    "+0x14C": "MRTC_Thread table, slot 6",
    "+0x150": "MRTC_Thread table, slot 7",
    "+0x154": "MRTC_Thread table, slot 8 (an empty stub)",
    "+0x158": "MRTC_Thread table, slot 9 (the same empty stub)",
    "+0x15C": "MRTC_Thread table, slot 10",
    "+0x160": "MRTC_Thread table, slot 11",
    "+0x164": "MRTC_Thread table, slot 12",
    "+0x168": "CReferenceCount vtable (descriptor 0x0053A210), slot 0",
    "+0x16C": "CReferenceCount table, slot 1",
    "+0x170": "CReferenceCount table, slot 2",
    "+0x174": "CReferenceCount table, slot 3",
    "+0x178": "CReferenceCount table, slot 4",
    "+0x17C": "CWD_ResourceClassDesc vtable (CObj descriptor), slot 0",
    "+0x180": "CWD_ResourceClassDesc table, slot 1",
    "+0x184": "CWD_ResourceClassDesc table, slot 2",
    "+0x188": "CWD_ResourceClassDesc table, slot 3",
}

SYMBOLS_NEW = {
    0x001EBE80: ("cworld_datacore_on_refresh", "world",
                 "CWorldDataCore::OnRefresh (WDataCore.h:171): snapshots the tick counter into m_TimeLastRefresh and m_TouchTime, calls Resource_AutoHibernate (+0xEC) and Resource_AsyncCacheRefresh (+0x9C) when m_AsyncDisable (+0x94) is zero. Installed at +0x024.",
                 "high"),
    0x001EE7D0: ("cworld_datacore_get_resource_class_prefix", "world",
                 "CWorldDataCore::GetResourceClassPrefix (WDataCore.h:206): bounds-checks the index against the descriptor array at +0x60 and returns element.m_Prefix at +0xC, raising the method's Error first. Installed at +0x054.",
                 "high"),
    0x001EE820: ("cworld_datacore_resource_exists", "world",
                 "CWorldDataCore::ResourceExists (WDataCore.h:208): locks, fixes the name with StrFixFilename and returns m_spHash->GetIndex (+0x8C) as (iRC >= 0) ? iRC : 0. Installed at +0x058.",
                 "high"),
    0x001EEFE0: ("cworld_datacore_get_resource_index_by_name", "world",
                 "CWorldDataCore::GetResourceIndex(const char*, CMapData*) (WDataCore.h:214): matches the three-character class prefix against m_lClasses (+0x60) and tail-calls the three-argument overload at +0x64. Installed at +0x060.",
                 "high"),
    0x001EEDA0: ("cworld_datacore_get_resource_index", "world",
                 "CWorldDataCore::GetResourceIndex(const char*, int, CMapData*) (WDataCore.h:213): ResourceExists first, then creates the resource through MRTC_GetObjectManager with m_lCreateFlagsStack[m_iCreateFlagsStack] (+0xAC/+0xBC), AddResource (+0x5C) and Resource_Load (+0xD8). Installed at +0x064.",
                 "high"),
    0x001EF0D0: ("cworld_datacore_get_resource", "world",
                 "CWorldDataCore::GetResource(int) (WDataCore.h:216): locks, bounds-checks m_lspResources (+0x68) and returns the element or 0. Installed at +0x068.",
                 "high"),
    0x001EF140: ("cworld_datacore_get_resource_ref", "world",
                 "CWorldDataCore::GetResourceRef(int) (WDataCore.h:217): the same bounds check, returning a TPtr that increments the object's reference count at +4. Installed at +0x070.",
                 "high"),
    0x001ED8A0: ("cworld_datacore_resource_async_cache_get_enabled", "world",
                 "CWorldDataCore::Resource_AsyncCacheGetEnabled (WDataCore.h:286): returns m_AsyncDisable at +0x94 and nothing else. Installed at +0x0A8.",
                 "high"),
}


def load_rows():
    with open(VTABLES, newline="") as f:
        return [r for r in csv.DictReader(f) if r["class"] == "CWorldDataCore"]


def boundary():
    """Prove where the class table ends, from the image, not from the row count."""
    import vtable_map
    xbe = vtable_map.Xbe(ROOT / "game_files" / "default.xbe")
    first_foreign = TABLE + TABLE_SLOTS * 4
    desc = vtable_map.slot0_descriptor(xbe, first_foreign)
    print(f"table start        : 0x{TABLE:08X}")
    print(f"table end          : 0x{first_foreign:08X} ({TABLE_SLOTS} slots)")
    print(f"slot 0 descriptor  : 0x{vtable_map.slot0_descriptor(xbe, TABLE):08X} (CWorldDataCore)")
    print(f"next table slot 0  : 0x{desc or 0:08X} descriptor, i.e. CObj, not this class")
    ctor = base.load_bodies().get(0x001E9F90)
    stored = "0x50D41C" in (ctor["body"] if ctor else "")
    print(f"constructor stores 0x{first_foreign:08X} as a member vptr: {stored}")
    return desc, stored


def summary():
    bodies = base.load_bodies()
    symbols = base.load_symbols()
    strings = base.Strings(ROOT / "game_files" / "default.xbe")
    rows = load_rows()
    by_slot = {r["slot_offset"]: r for r in rows}
    labelled = 0
    for offset in range(0, TABLE_SLOTS * 4, 4):
        key = f"+0x{offset:03X}"
        row = by_slot.get(key)
        entry = SLOTS.get(offset)
        tag = "labelled" if entry else "UNRESOLVED"
        if entry:
            labelled += 1
        va = int(row["function_va"], 16) if row else 0
        line = f"{key} 0x{va:08X} {tag}"
        if entry:
            line += f" {entry[0]} [{entry[3]}]"
        print(line)
        if va in bodies:
            facts = base.facts(va, bodies, symbols, strings)
            detail = base.format_facts(facts, "facts").split("\n")
            for line_detail in detail[1:]:
                print(f"   {line_detail}")
    print(f"\nlabelled {labelled} of {TABLE_SLOTS} real slots; "
          f"{len(rows) - TABLE_SLOTS} of the {len(rows)} committed rows are neighbours")
    return labelled


def write_table():
    with open(OUT, "w", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(HEADER.split(","))
        for offset in sorted(SLOTS):
            method, path, line, confidence, evidence = SLOTS[offset]
            writer.writerow(["CWorldDataCore", f"+0x{offset:03X}", method, path, line,
                             confidence, evidence])
    return len(SLOTS)


def write_symbols():
    existing = set()
    with open(SYMBOLS, newline="") as f:
        reader = csv.DictReader(f)
        fields = reader.fieldnames
        for row in reader:
            existing.add(row["va"].lower())
    added = []
    with open(SYMBOLS, "a", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        for va in sorted(SYMBOLS_NEW):
            name, subsystem, rationale, confidence = SYMBOLS_NEW[va]
            if f"0x{va:08X}".lower() in existing:
                continue
            writer.writerow([f"0x{va:08X}", name, subsystem, rationale, confidence, "",
                             "tools/function_names/known_datacore_slots.csv"])
            added.append(name)
    return fields, added


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--summary", action="store_true")
    parser.add_argument("--boundary", action="store_true")
    parser.add_argument("--write", action="store_true")
    parser.add_argument("--write-symbols", action="store_true")
    args = parser.parse_args()
    if args.boundary:
        boundary()
    if args.summary:
        summary()
    if args.write:
        print(f"wrote {write_table()} rows to {OUT.name}")
    if args.write_symbols:
        fields, added = write_symbols()
        print(f"symbols.csv fields {len(fields)}; appended {len(added)}: {', '.join(added)}")
    if not any(vars(args).values()):
        boundary()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
