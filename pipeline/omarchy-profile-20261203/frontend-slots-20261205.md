# The 20 unnamed CWFrontEnd_Mod slots, 2026-12-05

The `CWFrontEnd_Mod` row of `known_vtables.csv` is 65 slots long and contributes 20
observed-but-unnamed entries. This pass read all 20 bodies against `WFrontEnd.h`,
`WFrontEndMod.h`, `Mrtc.h` and `MConsole.h`, and named 17 of them. The other three keep
their reason.

| | count |
|---|---|
| targets from the worklist | 20 |
| named from a declaration | 17 |
| left unnamed with a reason | 3 |

The table is `tools/function_names/known_frontend_slots.csv`, and the 17 names are
appended to `tools/function_names/known_symbols.csv` with
`source = tools/function_names/known_frontend_slots.csv`.

## What fixed the slot order

`known_classes.csv` calls this class "multiple inheritance; declaration order not
projectable", but the class has one base: the runtime record at 0x005464A8 chains to
`CWFrontEnd` (0x0053BD70), `CReferenceCount` (0x0053A210) and `CObj` (0x0053A1FC). The
parser fails the chain only because `CConsoleClient : CScriptClient` names a typedef, not a
class in the tree.

The vtable is 0x00506BD8 (65 slots), installed by the constructor at 0x001B3020 into an
0x8430-byte object. The head is CObj's four slots, `MRTC_Delete` at +0x010, `Register` at
+0x014, `AddToConsole`/`RemoveFromConsole` at +0x018/+0x01C, then the class's own
virtuals. From +0x024 the reference order holds for every slot this pass could confirm:
`Create` (+0x024), `GetDesktop` (+0x028), `GetRenderMode` (+0x02C), `SetWindow` (+0x030),
`ProcessKey` (+0x038), `GrabScreen` (+0x03C), `DoPrecache` (+0x040), `GetCursorWindow`
(+0x044), `OnPrecache` (+0x048), `OnRender` (+0x04C), `OnPostRenderInterface` (+0x050).
The one exception is +0x034, where the reference has the empty `OnNewGame` and the shipped
slot (0x001B3540) calls a CStr helper instead; nothing in this worklist depends on it. The
`Con_CG_*` block follows at +0x054..+0x06C, then the `CWFrontEnd_Mod` block from +0x08C.

The object layout the bodies pin down, which several labels rest on:

| offset | member | proof |
|---|---|---|
| +0x0C | `m_spDesktop` | `SetWindow` releases and nulls it; `GetDesktop` returns it |
| +0x14 | `m_pGameContext` | `Cube_ShouldWorldRender` reads `m_lspWClients` at +0x130 through it |
| +0x2E8 / +0x2EC | `m_QueuedSide` / `m_bSwapSide` | `Con_CG_CubeSide` and `SetWindow` store one byte each |
| +0x2F0 | `m_LoadingTimeout` | `Cube_LoadingIsTakingToMuchTime` subtracts it from `CMTime::GetCPU` |
| +0x83C4 / +0x8400 | `m_ShouldRender` / `m_bGrabScreen` | `Cube_ShouldRender` and `GrabScreen` are one read and one store |
| +0x8424 | `m_CachedCommand` | `Con_CacheCommand`/`Con_DoCacheCommand` assign and execute it |

## Resolved

| slot | address | method | confidence |
|---|---|---|---|
| +0x000 | 0x001AC0B0 | `MRTC_GetRuntimeClass` | high |
| +0x028 | 0x00340340 | `GetDesktop` | high |
| +0x02C | 0x000435D0 | `GetRenderMode` | high |
| +0x030 | 0x001A8FB0 | `SetWindow` | high |
| +0x038 | 0x001A8220 | `ProcessKey` | high |
| +0x03C | 0x001AAF70 | `GrabScreen` | high |
| +0x044 | 0x00202940 | `GetCursorWindow` | medium |
| +0x04C | 0x001AAA50 | `OnRender` | high |
| +0x050 | 0x001ABB60 | `OnPostRenderInterface` | high |
| +0x068 | 0x00202CC0 | `Con_CG_rootmenu` | medium |
| +0x08C | 0x001A9330 | `Cube_Render` | medium |
| +0x090 | 0x001A9DF0 | `Cube_ShouldWorldRender` | high |
| +0x098 | 0x001AA8E0 | `Cube_Update` | medium |
| +0x09C | 0x001A9ED0 | `Cube_Raise` | high |
| +0x0A0 | 0x001AAA40 | `Cube_ShouldRender` | high |
| +0x0A4 | 0x001A9D80 | `Cube_SetSecondaryRect` | medium |
| +0x0A8 | 0x001A9DC0 | `Cube_SetSecondary` | high |

### The strongest ten

1. `+0x000` `MRTC_GetRuntimeClass` (0x001AC0B0). `mov eax,0x5464A8; ret`, and 0x005464A8
   is the class's own runtime record, whose name field reads "CWFrontEnd_Mod".
2. `+0x02C` `GetRenderMode` (0x000435D0). `xor eax,eax; ret`. The declaration is the only
   one in the class documented as returning a mode constant, and it documents 0 for
   overlay.
3. `+0x03C` `GrabScreen` (0x001AAF70). One byte store of 1 to +0x8400; `GrabScreen()` in
   WFrontEndMod.cpp:1791 is `m_bGrabScreen = true;`.
4. `+0x0A8` `Cube_SetSecondary` (0x001A9DC0). Two int arguments written at +0x10E4/+0x10E8
   of `this+0x1B40 + 0x10EC*[this+0x1B38]`. That is `m_aSides[m_CurrentSide].SetSecondary(a,b)`
   with the CSide record stride visible in the arithmetic.
5. `+0x0A0` `Cube_ShouldRender` (0x001AAA40). `mov al,[ecx+0x83C4]; ret`; the declaration
   returns `m_ShouldRender`.
6. `+0x090` `Cube_ShouldWorldRender` (0x001A9DF0). Builds `CWObject_Message{0x83, bool}`
   and loops `m_pGameContext->m_lspWClients` sending it, the OBJMSG_GAME_SETRENDERWORLD
   fan-out in the source.
7. `+0x050` `OnPostRenderInterface` (0x001ABB60). Seven argument dwords (pointer, pointer,
   the by-value `CClipRect`, pointer) forwarded to this object's own slot +0xB8, which is
   0x001AB4E0, the help-button layout. That is exactly
   `if (m_spDesktop) RenderHelpButtons(m_spDesktop, _pRCUtil, _Clip, _pScale)`.
8. `+0x09C` `Cube_Raise` (0x001A9ED0). Rejects a window with no parent (+0x38) or
   WSTYLE_HIDDENFOCUS (+0x50), then walks `m_AbsPos` (+0x84/+0x8C) in 480/CUBE_RES and
   640/CUBE_RES steps — Cube_Raise's double loop.
9. `+0x030` `SetWindow` (0x001A8FB0). Stores 1 to +0x2EC and builds
   `CMWnd_Message{WMSG_COMMAND, "Init", 0}` from string 0x506A94. `"Init"` appears once in
   the front-end source, in `SetWindow`.
10. `+0x038` `ProcessKey` (0x001A8220). Key code and flags from the `CScanKey` argument,
    the Konami counters in globals 0x55790C/0x557910, then the front-end update call. The
    scan-key pair is the only two-pointer virtual in the block.

The medium four rest on position plus a partial body match: `GetCursorWindow` forwards to
the desktop's +0x10C when `m_spDesktop` is set but the generated call shows no argument
setup; `Con_CG_rootmenu` sits between the two `Con_CG_prevmenu*` setters and the
`m_GameIsLoading`-gated `Con_CG_rootmenu_ingame`; `Cube_Update` sits exactly where the
declaration order puts it but does not contain the side-swap code; `Cube_Render` is the
first `CWFrontEnd_Mod` virtual and the only render-sized body, but the shipped body inlines
far more than the reference wrapper around `CCube::Render`.

## Unresolved, with reasons

| slot | address | body | why no name |
|---|---|---|---|
| +0x0E8 | 0x003DAE40 | `ret` | The empty body 662 tables share. It sits past the last declared `CWFrontEnd_Mod` virtual (`Con_CG_CubeSeq` at +0x0D4, confirmed by the `"inside"`/`"startup"` strings). Neither `CWFrontEnd` nor `CWFrontEnd_Mod` declares an empty no-argument virtual at that offset. |
| +0x0F4 | 0x001B35C0 | `or eax,-1; ret 4` | Returns -1 and pops one stack argument. The class declares no int-returning one-argument virtual, and the slot is past the last declared `Con_*` method. |
| +0x0F8 | 0x001ABEC0 | `mov eax,[ecx+eax*4+0xC]; ret 4` | An indexed getter over a table at +0x0C. No `CWFrontEnd` or `CWFrontEnd_Mod` declaration has that shape. |

The three sit in the table's tail, after a scalar deleting destructor at +0x0E4
(0x001ABFF0). The vtable also ends at +0x100 with a dword of 0 and a run of small
integers, not code pointers, so the tail is either a second interface the 2004 class
carried or a run of entries the extractor merged. Either way the reference tree has no
declarations for it, and a positional guess would be the only evidence.

## Where the reference header and the 2004 build drift

Two discoveries shaped the labels and are worth recording:

- `Cube_UpdateMouse`, `Cube_MouseClick` and `Cube_IsMouseOver` are declared in
  `WFrontEndMod.h:160..162` but are not in the shipped table. +0x0AC is
  `Cube_InitLoadingCubeRemoval` (stores `&m_Cube.m_Seq_removeloading` at +0x810C and
  zeroes +0x8110), +0x0B0 is `Cube_DoLoadingLayout` (allocates 0x12E8 bytes for a
  `CMWnd_CubeLayout`), +0x0B4 is `Cube_LoadingIsTakingToMuchTime` (subtracts
  `m_LoadingTimeout` and compares against a constant).
- `OnRefresh` and `LoadAllResources` are virtual in the reference but do not occupy the
  reference offsets: +0x048 holds `OnPrecache` (the `GUI_Splash02_01/02`, `GUI_Button_*`,
  `Special_*` and `MINIFONT2` precache set) and +0x04C holds `OnRender`. The shipped
  `OnRender` also carries the attract timer and `cg_rootmenu("attract")` path that the
  reference keeps in `OnRefresh`.

## Verification

`python3 tools/function_names/coverage.py --audit-parser` still prints pause 548, move
442, interact 449, attack 818, PASS. `--audit-csv` still reports 7 fields, 0 short rows,
0 duplicate keys for `known_symbols.csv` (633 rows, up from 616) and PASS. The new
`known_frontend_slots.csv` is 20 rows with 7 fields and no duplicate slot. The
disposition table under `pipeline/` has not been regenerated, so `coverage.py`'s "named"
count still reflects the previous pass until the next `--write`.
