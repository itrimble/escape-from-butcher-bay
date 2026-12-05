# CWClient_Mod slots from the bodies, 2026-12-05

The 2006 header carries 392 virtual declarations across the chain and the 2004 image has 373
slots, so the declaration order cannot be walked onto the table. This pass does what the CMWnd
pass did: read each body, name the member offsets it touches, and accept a declared method only
when its body fits. It labels 89 of the 373 slots - 77 high, 12 medium - and 13 of the 133
unnamed entries the profiler observed. That is progress on the largest family, not a solution of
it, and the section on what is left says exactly which body or header would finish each gap.

| | |
|---|---|
| CWClient_Mod table slots | 373 |
| labelled | 89 |
| high confidence | 77 |
| medium confidence | 12 |
| unresolved | 284 |
| of the 133 unnamed observed slot entries | 13 named, 120 left |

## What the table is

The constructor `0x00186660` installs three tables on the object: `0x00502FF8` at offset 0 (373
entries), `0x00502FF0` at +0x214 (two entries, `CXR_EngineClient`) and `0x00502FE0` at +0x218
(`CSubSystem`). So the primary table is the single-inheritance chain
`CWClient_Mod : CWorld_ClientCore : CWorld_Client : CWorld_PhysState : CConsoleClient`, and the
other two bases are secondary subobjects that do not contribute slots to it.

`known_vtables.csv` also carries the `CWorld_ClientCore` table: 319 slots, and it agrees with
this one in all but 30 places. Those 30 are exactly the overrides - `+0x000` (the descriptor),
`+0x008` (destructor), `+0x014`, `+0x200`, `+0x204`, `+0x21C`, `+0x22C`, `+0x240`, `+0x244`,
`+0x270`, `+0x318`, `+0x32C`, `+0x34C`, `+0x37C`, `+0x39C`, `+0x3A0`, `+0x3A4`, `+0x3C0`,
`+0x3E0`..`+0x3FC`, `+0x404`, `+0x454`, `+0x458`, `+0x4F0`. Everything below `+0x4FC` is
inherited, and `CWClient_Mod` appends exactly 54 slots at `+0x4FC`..`+0x5D0`. That split is the
structural result of this pass and the reason the tail could be solved in one go: those 54 are
one class's own new virtuals, emitted by the compiler in declaration order.

## The boundaries

| region | slots | how it was fixed |
|---|---|---|
| MRTC prefix | `+0x000`..`+0x010` | descriptor `0x005462B4`, the deliberate null write, the deleting destructor, the name getter, the delete thunk |
| `CConsoleClient` | `+0x014` | `Register`: the body registers the whole `Con_*` set into the environment registry; it differs from `CWorld_ClientCore`'s table there, which is what an override looks like |
| `CWorld_PhysState` | `+0x018`..`+0x1FC` | not labelled; the last slot is a five-argument `Debug_Render*` (`0x00209970`) that calls `+0x1D0` and `+0x1D4`, the `Debug_GetRender`/`Debug_GetWireContainer` pair |
| `CWorld_Client` | `+0x200`..`+0x3B4` | `Create` at `+0x200` is an 18-line tail jump to `0x0021FF80`, `CWorld_ClientCore::Create`; from there the 13 getters and setters run in declaration order to `HideHud` at `+0x244`, and `Dump` at `+0x3B4` is the 1,172-line body that prints the `WDUMP` sections |
| `CWorld_ClientCore` | `+0x3B8`..`+0x4F8` | only `+0x3BC` (`Execute`) is labelled; the rest needs the ClientCore header walked on its own |
| `CWClient_Mod` | `+0x4FC`..`+0x5D0` | the 54 appended slots; 47 of them are labelled here |

## The member check

Three size facts from the 2004 bodies, all visible in the generated C:

- `CMTime` is an 8-byte double: `GetLastSnapshotTime` (`0x00220E50`) moves one with `fld qword`
  and `GetLastCmdTime` does the same.
- `CStr` is a pointer-sized handle: `Con_StringCmd(int, CStr)` is 8 bytes of argument, which is
  why the disassembly calls it a two-parameter function.
- `CFStr` carries an inline buffer: `Con_ShowInfoScreen` copies 0xFC bytes into the member with
  `rep movsd`, so `m_InfoScreen` is a 252-byte field, not a pointer.

With those, the class's own members start at `+0x1718` and the declared order lands where the
bodies touch it:

| offset | member | what proves it |
|---|---|---|
| +0x1718 | `m_bForceNoWorld` | `Con_ForceNoWorld` (`0x0018C230`) read-modify-writes one byte there with the argument's zero flag; bitfield assignment, not a store |
| +0x1720..+0x1740 | the four `CMTime` members | 8 bytes each; the padding after the bitfield puts the first at +0x1720 |
| +0x1740 | `m_ShadesLevel` | the float immediately before the shader bytes |
| +0x1744..+0x1747 | `m_ShaderDiff`, `_NV`, `m_ShaderSpec`, `_NV` | four slots (`+0x5C4`..`+0x5D0`) store one argument byte each, in that order |
| +0x1748..+0x175C | `m_Control_Forward`, `_Backward`, `_Left`, `_Right`, `_Up`, `_Down` | `AddMoveCmd` subtracts the pairs (+0x1748-+0x174C, +0x1750-+0x1754, +0x1758-+0x175C) into Move[0..2], and the six setters at `+0x53C`..`+0x550` store into those six addresses in order |
| +0x1760 | `m_Control_LookAdd` | `Con_LookLeft/Right` add to +0x1768 (`[2]`), `Con_LookUp/Down` to +0x1764 (`[1]`) |
| +0x1778 | `m_Control_Press` | `Con_Press` ORs into it, `Con_Release` AND-NOTs, `Con_ToggleCrouch` flips bit 8, `Con_ReleaseAll` keeps only bit 8 (mask `0xFFFFFFF7`) |
| +0x1784 | `m_spWnd` | `UpdateInGameGui` clears it, `SetInventoryWindow`/`SB_RenderInventory`/`Refresh` read it |
| +0x1988 | `m_InGameGUIWanted` | `UpdateInGameGui` and `Refresh` write one byte there |
| +0x1990 | `m_InfoScreen` | `Con_ShowInfoScreen` copies the 0xFC-byte `CFStr` there |
| +0x1CC8 / +0x1CCC | `m_TextureIDSneak0` / `m_TextureIDNVPerturb` | `Precache_Init` stores `SNEAKVIEW01` and `SPECIAL_PBNVPerturb` into them |
| +0x1CD0 | the flag byte holding `m_bRenderBorders`..`m_DebugCamera` | `HideHud` tests bit 1, `Con_ToggleShowHUD` flips bit 1 |
| +0x1CD4 / +0x1CDC | `m_Control_CurrentLookVelocity` / `_TargetLookVelocity` | `Con_ReleaseAll` clears four dwords starting there; `Con_LookVelocity` integrates one into the other |
| +0x1CEC / +0x1CF0 | the two look scales | `Con_LookLeft` multiplies by `[+0x1CEC]`, `Con_LookUp` by `[+0x1CF0]` |

On the client side the bodies give: `+0x234` the mode word (`GetClientMode` returns it,
`GetClientInfo` prints it, `GetLastSnapshotTime` tests `WCLIENT_MODE_PAUSE` in its low byte),
`+0x238` the client state, `+0x23C` the change-level state, `+0x2A8/+0x2AC/+0x2B0/+0x2B4` the
registries, `+0xB0C/+0xB18/+0xB1C` the object heap, `+0xC2C` the view flags, `+0x16FC` the
record mode.

One caveat, stated rather than smoothed over: the two look scales at `+0x1CEC`/`+0x1CF0` sit
where the 2006 declaration puts `m_LookAcceleration`, not `m_Sensitivity`, because the 2004 body
spends two `CVec2Dfp32` on the look velocities. Either the 2004 field order differs or the 2004
`Con_LookLeft` scaled by acceleration. The slot mapping does not depend on which; the member name
in the table above does, so I describe it as "the two look scales".

## The 54 appended slots

`+0x4FC`..`+0x5D0`, with what each body does. This is the part of the table that is now nearly
complete: 47 of 54.

| slot | function | method | conf |
|---|---|---|---|
| +0x4FC | `0x0018BF90` | `Net_UpdateLook` | high |
| +0x500 | `0x001873B0` | `GUI_GetWindowsResource` | high |
| +0x504 | `0x00186C00` | `UpdateInGameGui` | high |
| +0x508 | `0x001874D0` | `SetInventoryWindow` | high |
| +0x50C | `0x00188A40` | `SB_RenderInventory` | high |
| +0x510 | `0x00188D40` | - | - |
| +0x514 | `0x0018B590` | - | - |
| +0x518 | `0x0018B6B0` | - | - |
| +0x51C | `0x00187940` | - | - |
| +0x520 | `0x00188080` | - | - |
| +0x524 | `0x0018B9A0` | `EnvBox_BeginCapture` | high |
| +0x528 | `0x0018B9E0` | `EnvBox_GetCamera` | high |
| +0x52C | `0x0018BB00` | `EnvBox_SetViewPort` | high |
| +0x530 | `0x0018BC60` | `EnvBox_CaptureFrame` | high |
| +0x534 | `0x0018C250` | `AddMoveCmd` | high |
| +0x538 | `0x0018D050` | `Con_OverrideFilter` | medium |
| +0x53C..+0x550 | `0x0018C390`.. | `Con_MoveForward`..`Con_MoveDown` | high |
| +0x554..+0x560 | `0x0018C450`.. | `Con_LookLeft`..`Con_LookDown` | high |
| +0x564..+0x570 | `0x0018C510`.. | `Con_Look`, `Con_LookVelocity`, `_X`, `_Y` | high |
| +0x574 | `0x0018C760` | `Con_ToggleCrouch` | high |
| +0x578 | `0x0018C7F0` | `Con_Press` | high |
| +0x57C | `0x0018C870` | `Con_PressAnalog` | high |
| +0x580 | `0x0018C8E0` | `Con_PressADC` | high |
| +0x584 | `0x0018C930` | `Con_Release` | high |
| +0x588 | `0x0018C9C0` | `Con_ReleaseAll` | high |
| +0x58C | `0x0018CBB0` | `Con_StringCmd` | high |
| +0x590 | `0x0018CC50` | `Con_StringCmdForced` | high |
| +0x594 | `0x0018D000` | `Con_GUI_Next` | high |
| +0x598 | `0x0018CFB0` | `Con_GUI_Prev` | high |
| +0x59C | `0x0018CDA0` | `Con_JoinGame` | high |
| +0x5A0 | `0x0018CCF0` | `Con_AddItem` | high |
| +0x5A4 | `0x0018CD20` | `Con_Summon` | high |
| +0x5A8 | `0x0018CD50` | `Con_MenuTrigger` | high |
| +0x5AC | `0x0018C1F0` | `Con_ShowInfoScreen` | high |
| +0x5B0 | `0x0018CDF0` | - | - |
| +0x5B4 | `0x0018CE40` | - | - |
| +0x5B8 | `0x0018C230` | `Con_ForceNoWorld` | high |
| +0x5BC | `0x0018CE60` | `Con_ToggleInvertMouse` | high |
| +0x5C0 | `0x0018CF90` | `Con_ToggleShowHUD` | high |
| +0x5C4..+0x5D0 | `0x0018D060`.. | `Con_ShaderDiff`, `_NV`, `Con_ShaderSpec`, `_NV` | medium |

The order is not the 2006 order. `Con_Press` follows `Con_ToggleCrouch` directly at `+0x578`,
so `Con_Lean` and `Con_Walk` have no slot in this build; `Con_ShowInfoScreen` sits where
`Con_DebugMsg` and `Con_SelectItemType` would be, so those have none either; and the block ends
at the shader quartet, so `Con_NVViewScale`, the five vision commands, `Con_ToggleDebugCamera`,
`Con_DumpTextureUsage` and the three `Con_Set*Model/Team` string setters are all absent. That is
consistent with `WADDITIONALCAMERACONTROL` and `M_RTM` being undefined: the nine
`WADDITIONALCAMERACONTROL` methods and the seven `#ifndef M_RTM` methods the 2006 header declares
have no slot here, and `CONTROL_LAST` reads 6 in the command enum, which is only true without the
three additional-camera entries.

## The ten strongest rows

1. **`+0x534` `AddMoveCmd`.** Reads the three control pairs, clamps each to ±1, multiplies by
   256 and passes a five-dword `CCmd` to `AddCmd` at `+0x480`. That is `AddMoveCmd` line for
   line, including the `Max(-1.0f, Min(1.0f, Move[k]))` loop and the 256 scale.
2. **`+0x580` `Con_PressADC`.** Compares its two floats, then calls slot `+0x578` or `+0x584`.
   The 2006 source calls `Con_Press` and `Con_Release`, and those two slots are independently
   identified by their bodies, so the call graph and the name agree.
3. **`+0x3A0` `Refresh`.** Reads `"WINDOW"` from the registry, sets `m_InGameGUIWanted`
   (+0x1988), flips `WCLIENT_MODE_GUI` in `+0x234`, calls `UpdateInGameGui` (`+0x504`) and
   `Net_UpdateLook` (`+0x4FC`). Five lines of the 2006 body, five features in the 2004 code.
4. **`+0x57C` `Con_PressAnalog`.** Rejects a channel outside 0..3, which is
   `MAX_ANALOGCHANNELS`, then builds a command with `m_Cmd` 5 (`CONTROL_ANALOG`) and `m_Size` 2.
5. **`+0x238` `GetLastSnapshotTime`.** Tests `WCLIENT_MODE_PAUSE` (0x20) in the low byte of the
   mode word and returns one of two 8-byte `CMTime` members - the only method in the block whose
   result is a `CMTime` chosen by a mode bit.
6. **`+0x208` `Precache_Perform`.** Loads `Content\XDF\%s.swwc` through `SYSTEM.WAVECONTEXT`,
   walks the resource list and reports `T:\MemUsage\`; 1,644 lines, and the declaration is the
   only `Precache_Perform(CRenderContext*, fp32)`.
7. **`+0x594`/`+0x598` `Con_GUI_Next`/`Con_GUI_Prev`.** Two one-byte `CCmd` bodies that differ
   only in `m_Cmd` 7 and 6. With `CONTROL_LAST` = 6, those are `CONTROL_GUI_NEXT` and
   `CONTROL_GUI_PREV`, and the declaration order is Next then Prev.
8. **`+0x500` `GUI_GetWindowsResource`.** Formats `"GUI\CubeInv%d"` from `m_ClientPlayerNr` and
   resolves it through `m_spGUIData`; the string is unique in the image.
9. **`+0x5B8` `Con_ForceNoWorld`.** The body reads, masks and rewrites one byte at `+0x1718`,
   which is exactly what assigning a one-bit field compiles to, and `+0x1718` is the first
   member this class owns.
10. **`+0x3B4` `Dump`.** Prints the `CLIENT`, `REGISTRY`, `OBJECTS` and `CLIENTOBJECTS` sections
    named by the `WDUMP` flags. It is the last declaration in `WClient.h` and the only one that
    takes a dump mask.

## What is not settled

- **`+0x018`..`+0x1FC`, `CWorld_PhysState` (44 observed slots).** Its 2006 header declares 132
  virtuals and the block has room for about 120, so a dozen are either overrides of
  `CConsoleClient` or absent from the 2004 build, and the first boundary cannot be computed.
  Two anchors exist - `+0x1D0`/`+0x1D4` are the `Debug_GetRender`/`Debug_GetWireContainer` pair
  the `Debug_Render*` bodies call - but they sit at the modern end of the block. What would
  settle it: `CConsoleClient`'s declaration, which is not in the reference tree.
- **`+0x248`..`+0x26C` (10 slots for 8 declarations).** `GetGraph`, `AddGraphPlot`, `GetTime`,
  `GetRenderTime`, `GetInterpolateTime`, `GetModeratedFramePeriod`, `Player_GetLocal`,
  `Player_GetLocalObject`, plus two slots the 2006 header does not have. The bodies are all
  thin time accessors: `+0x24C` returns a float member, `+0x254` returns a global constant,
  `+0x260` divides one by the other, `+0x26C` returns a pointer member. What would settle it: a
  caller that treats one result as a `CPerfGraph*` or a `CWC_Player*`, or a 2004 header.
- **`+0x2AC`..`+0x2C0`.** The declaration arithmetic holds to `IsClientObject` at `+0x294` and
  `Object_GetCD` at `+0x298`, then breaks: `+0x2C0` holds the shared Error stub `0x003EB340`,
  which is what an unimplemented method looks like, while `Object_SetBox` is the declaration
  marked "N/A" yet its neighbour at `+0x2C4` is a heap walk. One of the `ClientObject_Create`
  overloads or `Object_Destroy` must be missing or reordered. What would settle it: a caller of
  `ClientObject_Create` (`0x002F18D0` is the factory) or a 2004 header.
- **`+0x3C0`..`+0x4F8`, `CWorld_ClientCore` (about 60 observed slots).** 79 slots against 94
  declarations, and the two anchors are `Dump` at `+0x3B4` and `Execute` at `+0x3BC`. The
  ClientCore header has to be walked as its own pass; the drift between it and the table is
  not constant.
- **`+0x510`..`+0x520` (5 slots).** Six declarations compete -
  `SB_RenderMainStatus`, `RenderStatusBar`, `RenderMultiplayerStatus`, `Render_SetViewport`,
  `Render_GUI`, `Render_Borders` - and `+0x51C` is an SEH-prologue stub with `ret 8`, so
  `Render_SetViewport`, the obvious one-argument dispatcher, is not there. `+0x514` carries
  `ICONNETTIMEOUT`, which is a status-bar icon and points at `RenderMultiplayerStatus`, but one
  string is not a proof. What would settle it: reading the four bodies against the 2006
  implementations of the status bar.
- **`+0x5B0` and `+0x5B4`.** A one-byte `CCmd` with `m_Cmd` 12, and an empty zero-argument body.
  In the 2006 enum 12 is `CONTROL_SETNAME`, but this class declares no `Con_SetName`; the empty
  one could be `Con_DumpTextureUsage` or `Con_OpenGameMenu`. What would settle it: the 2004
  `WClientMod_Defines.h`, or a caller.
- **`+0x5C4`..`+0x5D0`.** The four setter bodies are identical apart from the offset, so the
  shader-quartet mapping rests on declaration order and member order agreeing. They do, which is
  why the rows are medium rather than unresolved.

## Five existing rows the bodies contradict

I did not rename these, because step 4 of this brief is to append and the earlier passes' dated
notes cite the old names. Each is a placeholder that this pass's slot table replaces:

| VA | old name | what the body is |
|---|---|---|
| `0x001874D0` | `frontend_text_update` | `+0x508 SetInventoryWindow`: the `XWC_NOGUI` gate, then `GUI_GetWindowsResource` and the window create |
| `0x00188A40` | `gui_viewport_640x480_apply` | `+0x50C SB_RenderInventory`: `SYSTEM` + `GAMECONTEXT`, mouse pick through `m_spWnd` |
| `0x0018C250` | `object_box_extent_compute` | `+0x534 AddMoveCmd`: three control pairs, clamp, 256, `AddCmd` |
| `0x0018C390` | `set_float_1748_and_refresh` | `+0x53C Con_MoveForward`: `m_Control_Forward` = argument, `AddMoveCmd` |
| `0x0018C3F0` | `set_float_1754_and_refresh` | `+0x548 Con_MoveRight`: `m_Control_Right` = argument, `AddMoveCmd` |

Two more, not contradicted but worth re-checking: `+0x028` `cworld_client_core_hide_hud`
(`0x00050600` is an empty stub shared with other slots; the real `HideHud` is at `+0x244`), and
`+0x02C` `cworld_client_core_can_render_game` (`0x00048490` is the stub `CanRenderGame` really
uses at `+0x234`, so the name is right but the slot is not).

## Files

- New: `tools/function_names/cwclient_slots.py`. Parses the CWClient_Mod rows of
  `known_vtables.csv`, reads each body out of `src/recomp/gen`, and prints fields, virtual calls,
  direct calls and string constants (`--summary`, `--only`); `--write` emits the CSV;
  `--write-symbols` appends the new names. It reuses the parsing in `cmwnd_slots.py` instead of
  copying it.
- New: `tools/function_names/known_cwclient_slots.csv`, 89 rows,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`. `source_file` is
  relative to the source root, as in `known_source_slots.csv`.
- Changed: `tools/function_names/known_symbols.csv`, 63 rows appended (174 to 237), seven fields
  each, no duplicate VA or name, every one at its own function start.
- Not touched: `src/`, `src/recomp/gen/`, `known_vtables.csv`, `known_source_slots.csv`,
  `known_classes.csv`, `coverage.py`, the five dumps, and `/tmp/sbengine`.
- `coverage.py`'s committed disposition table still says 123 named functions; it is regenerated
  only by `coverage.py --write`, which this pass did not run because it rewrites the committed
  tables. Everything else in it still reconciles.

## Checks

```
python3 tools/function_names/cwclient_slots.py --write
python3 tools/function_names/cwclient_slots.py --write-symbols
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-cwclient/symbols_diff.json --csv /tmp/efbb-cwclient/symbols_diff.csv
```

The parser over the five dumps still reports 548 pause, 442 move, 449 interact and 818 attack
functions. The seeded counts rise to 47, 14, 13 and 46 (from 41, 12, 9 and 36). No name moved a
count, so nothing had to be removed.

`known_cwclient_slots.csv` parses as 89 rows of exactly seven fields, offsets inside the table,
no duplicate `(class, slot_offset)`, confidence 77 high and 12 medium. `known_symbols.csv`
parses as 237 rows of seven fields with no duplicate VA and no duplicate name.
`python3 tools/function_names/coverage.py` still reconciles, and its four audit modes exit 0.
