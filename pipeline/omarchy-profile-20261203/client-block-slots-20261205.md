# The remaining CWClient_Mod and CWorld_ClientCore slots, 2026-12-05

The prefix passes left 52 distinct guest addresses in these two tables still unnamed: the
`CWorld_Client` block from +0x2BC to +0x3B4, the ClientCore block from +0x3C0 to +0x4F8, the
appended `CWClient_Mod` virtuals at +0x510..+0x520, and two strays in the phys prefix at +0x084
and +0x088. This pass read every one of those bodies and labelled 48 of them. Four are left with
their reason.

| | |
|---|---|
| distinct unnamed target VAs | 52 |
| labelled this pass | 48 |
| rows written | 78 (34 new in `known_world_slots.csv`, 44 new in `known_cwclient_slots.csv`) |
| — high | 63 |
| — medium | 15 |
| symbols appended | 44 |
| left unresolved | 4 |

The two tables agree slot for slot outside thirty override offsets, which the earlier CWClient
pass established, so a shared address is one method and needs one reading. Where a slot differs
between the tables the two bodies are an override pair, and that pair is the strongest evidence in
this pass: a base body that does nothing and a derived body that does the work name each other.

## How the block came apart

**The render group, +0x318..+0x338.** `CWClient_Mod::Render_GetCamera` (0x00188870) calls
0x0022A530 directly, which both identifies the base method and confirms the CWClient slot at
+0x318 is the override. From there the group fell out in order: +0x31C copies 16 dwords out of
+0x564 (`_Camera = m_LastRenderCamera`), +0x320 sends `OBJSYSMSG_GETVIEWPORT` twice and stores
+0x5A4, +0x324 copies 0x4F dwords out of that same member, +0x328 builds engine time, sets
`m_RenderTickFrac`, `m_RenderTime` and `m_LastEngineRefresh`, pulls the MINIFONT2 font and calls
the engine with `m_spSceneGraphInstance` and `m_spTMDC` (`Render_World`), +0x32C is the frame body
that reads `VID_BORDERX`/`VID_BORDERY` (`Render`), and +0x330 creates `CXR_EngineImpl`
(`Render_GetEngine`). `CWClient_Mod::Render` (0x001879B0) calls 0x0022AD70 directly, the same way
its camera override does, so the 32C pair is settled without the arity argument the earlier pass
was stuck on. The 2004 signatures are shorter than 2006's — `Render_World` takes three arguments
where the header declares five — and the rows say so.

**The sound run, +0x300..+0x314.** `WClient_Sound.cpp` was read method by method against the
bodies. Two are one-liners that cannot be anything else: +0x308 is a single `movss [ecx+0x358]`
(`Sound_SetSoundVolumesVolume`), and +0x314 is the two identical `Chn_SetVolume` calls with no
comparison, which is `Sound_SetSoundChannelVolume`'s deliberate double call. +0x304 is
`Sound_UpdateSoundVolumes` — the 256-object index-pool enumeration, the deletion-flag pass and the
per-object falloff loop are all there. +0x300 and +0x30C are medium: the first passes two pointers
and a literal `true` to one `CSoundContext` call after the `m_spSound` and `Sound_IsActive` gates
(`Sound_MultiStream_Volumes`, whose 2004 call is one argument shorter than 2006's), the second is
the tracking-sound loop with `UpdateTrackingSound` inlined and its 2006 orientation call dropped.

**The net and local block, +0x350..+0x460.** Ten of these are named by a helper they call and one
more by a helper that calls them. +0x380 `Net_PutMsg` calls +0x384 `Net_FlushMessages` on overflow;
+0x384 calls +0x410 `Local_InitQueues`; +0x388 `Net_OnMessage` calls +0x454 `Net_OnProcessMessage`
with both byte counters added first; +0x3A0 `Refresh` polls +0x420 `Net_GetMsg`, sends through
+0x45C `Net_SendClientVars` and +0x460 `Net_SendControls`, then unpacks through +0x41C and flushes
through +0x384. That chain is self-consistent and matches the 2006 bodies statement for statement,
which is why every one of them is high. +0x374 is the `while (m_iFrameInTail != m_iFrameInHead)
Net_UnpackGameFrame()` loop (`Net_FlushGameFrames`), and +0x35C/+0x360 are the local out-queue pair
over `+0xA9C`, `Empty` inlined and `Get` reached by tail call.

**The object block, +0x2BC..+0x2CC.** `Object_ForcePosition_World` (+0x2BC) is the parent-transform
variant of the two `Object_ForcePosition` overloads at +0x2B4 and +0x2B8: it reads the parent index
at `pCD+0x128`, multiplies by the parent's inverse through 0x00308110 and writes the same 16-dword
member both neighbours write, then calls +0x3CC. `Object_Link` (+0x3CC) is its own proof — the
scene-graph null test, `Phys_InsertPosition` at +0x54, the MIRROR gate and the two pool inserts at
+0xAD8 and +0xAA0 with the client-flag and object-flag tests are `Object_Link` line for line.
`Object_SetActiveClientCopy` (+0x3C8) writes `pObj+0x1AC` inside the heap bounds and then refreshes
the position. `ClientMessage_SendToObject` (+0x2C8) is `Object_GetCD` plus a send through
`[pCD+0x130]`, and the +0x080 thunk in the phys table jumps to it.

**The override pairs, +0x39C..+0x3FC.** Six slots where the base body is a folded stub and the
derived body is real: `IsFullScreenGUI` (`return false` against `m_spWnd != NULL`), `IsCutscene`
(`return false` against the `PLAYER_CLIENTFLAGS_CUTSCENE` bit), `Render_SetViewport` (a jump table
between `EnvBox_SetViewPort` and the base), `Render_GUI` (the empty header body against the
viewport store, borders and env-box grab), `Render_World_AllowTextureLoad` (`return false` against
`m_WorldName == CAMPAIGN`). `CanRenderWorld` (+0x3C0) is the one with a registry branch, and the
`FORCECAMERATARGET` literal is unique to it. `ProcessKey` (+0x39C) forwards to `m_spWnd`'s
`ProcessKey` and sits immediately above `Refresh`, which is the 2006 declaration order.

## The rows

| slot | VA | method | class | conf |
|---|---|---|---|---|
| +0x084 | `0x000F8570` | `Phys_MessageQueue_SendToObject` | both | medium |
| +0x088 | `0x003DAE40` | `Phys_MessageQueue_Flush` | both | high |
| +0x2BC | `0x00226C80` | `Object_ForcePosition_World` | both | high |
| +0x2C8 | `0x00220FF0` | `ClientMessage_SendToObject` | both | high |
| +0x300 | `0x0022D2C0` | `Sound_MultiStream_Volumes` | both | medium |
| +0x304 | `0x0022D340` | `Sound_UpdateSoundVolumes` | both | high |
| +0x308 | `0x0022DD00` | `Sound_SetSoundVolumesVolume` | both | high |
| +0x30C | `0x0022CFF0` | `Sound_UpdateTrackSounds` | both | medium |
| +0x314 | `0x0022D300` | `Sound_SetSoundChannelVolume` | both | high |
| +0x318 | `0x0022A530` | `Render_GetCamera` | CWorld_ClientCore | high |
| +0x318 | `0x00188870` | `Render_GetCamera` | CWClient_Mod | high |
| +0x31C | `0x0022A6B0` | `Render_GetLastRenderCamera` | both | high |
| +0x320 | `0x0022A6D0` | `Render_ModifyViewport` | both | high |
| +0x324 | `0x0022A7D0` | `Render_GetLastRenderViewport` | both | high |
| +0x328 | `0x0022ABD0` | `Render_World` | both | medium |
| +0x32C | `0x0022AD70` | `Render` | CWorld_ClientCore | high |
| +0x32C | `0x001879B0` | `Render` | CWClient_Mod | high |
| +0x330 | `0x0022A3E0` | `Render_GetEngine` | both | high |
| +0x350 | `0x002220E0` | `World_EnumerateVisible` | both | high |
| +0x35C | `0x00224470` | `Local_OutQueueEmpty` | both | high |
| +0x360 | `0x00224490` | `Local_GetOutMsg` | both | high |
| +0x374 | `0x00224D90` | `Net_FlushGameFrames` | both | high |
| +0x380 | `0x00224FE0` | `Net_PutMsg` | both | high |
| +0x384 | `0x00225130` | `Net_FlushMessages` | both | high |
| +0x388 | `0x00225B40` | `Net_OnMessage` | both | high |
| +0x39C | `0x0018BF60` | `ProcessKey` | CWClient_Mod | medium |
| +0x3A0 | `0x002224D0` | `Refresh` | CWorld_ClientCore | high |
| +0x3A4 | `0x0018C1E0` | `Debug_GetWireContainer` | CWClient_Mod | medium |
| +0x3C0 | `0x00186F10` | `CanRenderWorld` | CWClient_Mod | high |
| +0x3C8 | `0x002266E0` | `Object_SetActiveClientCopy` | both | high |
| +0x3CC | `0x00226B10` | `Object_Link` | both | high |
| +0x3DC | `0x0022CB80` | `Sound_UpdateObject` | both | high |
| +0x3E0 | `0x000435D0` | `IsFullScreenGUI` | CWorld_ClientCore | high |
| +0x3E0 | `0x00187900` | `IsFullScreenGUI` | CWClient_Mod | high |
| +0x3E4 | `0x000435D0` | `IsCutscene` | CWorld_ClientCore | high |
| +0x3E4 | `0x00187910` | `IsCutscene` | CWClient_Mod | high |
| +0x3F0 | `0x00188850` | `Render_SetViewport` | CWClient_Mod | high |
| +0x3F4 | `0x00187D90` / `0x00050610` | `Render_GUI` | both | medium |
| +0x3FC | `0x00188800` | `Render_World_AllowTextureLoad` | CWClient_Mod | high |
| +0x40C | `0x00221FF0` | `World_Pause` | both | high |
| +0x420 | `0x00225070` | `Net_GetMsg` | both | high |
| +0x454 | `0x00187250` | `Net_OnProcessMessage` | CWClient_Mod | high |
| +0x45C | `0x00225D10` | `Net_SendClientVars` | both | high |
| +0x460 | `0x00225E50` | `Net_SendControls` | both | high |
| +0x4CC | `0x00050610` | `Con_PerfGraph` | both | medium |
| +0x514 | `0x0018B590` | `SB_RenderMainStatus` | CWClient_Mod | high |
| +0x518 | `0x0018B6B0` | `RenderStatusBar` | CWClient_Mod | medium |
| +0x520 | `0x00188080` | `Render_Borders` | CWClient_Mod | high |

"both" means the same address occupies the same offset in both tables; the row set carries one
row per class, which is 78 rows for 48 methods. `known_world_slots.csv` already carried
`+0x4CC Con_PerfGraph`, so the world file took 34 rows and the CWClient file 44.

## What is still unresolved, and why

Four addresses stay unnamed. Each has a body that two declarations fit, and nothing in the body
or the table separates them:

- **+0x338 `0x0022B810` (both).** Four arguments (ret 16). It subtracts the translation of two
  `CMat4Dfp32` arguments, compares them and either copies one of them out or interpolates both by
  a factor derived from the fp32 fourth argument, writing the result through the third. That is
  `Interpolate2(Ret, A, B, t)`'s shape, but `Interpolate2` is a free function in 2006 and does not
  own a slot; `Render_GetCameraVelocity` owns a slot and takes two arguments. The slot sits among
  the render accessors, so a declaration that is one of the two would settle it.
- **+0x3F8 `0x00187E20` (CWClient_Mod).** One argument, 602 bytes, a standard frame. It writes the
  `m_bHideHUD` byte at `+0x1CD0`, reads `m_spWnd` and `m_spEngine` (+0x284), uses
  `FORCECAMERATARGET` and calls the 2D util helpers and two engine entry points. That set belongs
  to `Render_GUI`'s second half — the front-end hide test, the post-process and the multiplayer
  status — but +0x3F4 already carries the viewport store, borders and env-box grab that start the
  same method, and `RenderMultiplayerStatus` has no other candidate. The pair is a split of one
  2006 body across two 2004 slots, and which half is which cannot be read from either alone.
- **+0x400 `0x002F7550` (both).** A bare `ret 8`: an empty two-argument function, identical-code
  folded with the empty `CSoundContext` slots at +0x038 and +0x080. It sits between the
  `Render_World_AllowTextureLoad` slot and `World_Init`, where 2006 declares no empty two-argument
  method; the 2004 class evidently has one that the reference header does not.
- **+0x510 `0x00188D40` (CWClient_Mod).** One argument, 3,656 decompiled lines, with the literals
  `CL_NODAMNGLOW`, `GAMECONTEXT`, `SYSTEM` and `CTextureContainer_Blur`. The three renderers that
  compete for the +0x50C..+0x520 block — `SB_RenderInventory`, `RenderStatusBar` and
  `RenderMultiplayerStatus` — do not separate: +0x514 is `SB_RenderMainStatus` (the
  `ICONNETTIMEOUT` draw is its body) and +0x518 is `RenderStatusBar` (it sends
  `OBJMSG_GAME_RENDERSTATUSBAR` = 0x81), which leaves this one called both from
  `RenderStatusBar`'s tail and from `Render_GUI`'s hide-HUD branch. A run that opens the
  inventory would settle it in one breakpoint.

Two addresses were deliberately left out of `known_symbols.csv` even though their slots are
labelled: `0x003DAE40`, `0x000435D0` and `0x00050610` are identical-code-folded bodies shared
with `CMWnd`, `CInputContext_XTL` and a dozen resource classes. Naming the address after one
caller's method would mislabel every other table that points at it, so the rows in the slot tables
carry the identification and the symbol table does not. That is also why one of the +0x088 rows is
marked high while its address has no name.

## Files and checks

- Changed: `tools/function_names/known_world_slots.csv` — 34 rows appended, 275 total, seven fields
  each, no duplicate `(class, slot_offset)`, existing rows untouched and still in offset order up to
  the append point.
- Changed: `tools/function_names/known_cwclient_slots.csv` — 44 rows appended, 132 total, same
  shape checks.
- Changed: `tools/function_names/known_symbols.csv` — 44 rows appended (547 to 591), seven fields
  each, no duplicate VA or name, every appended VA a function start in
  `name_from_profile.load_functions()`.
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_classes.csv`, `coverage.py`, the other slot tables, the five dumps and `/tmp/sbengine`.
  `tools/function_names/world_slots.py` and `cwclient_slots.py` were also left alone: the rows were
  appended to the committed tables directly, as the brief asked, so those modules no longer
  regenerate the full tables and the next pass that runs `--write` must fold these rows into their
  `SLOTS` dicts first.

```
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-clientblock/symbols_diff.json --csv /tmp/efbb-clientblock/symbols_diff.csv
```

The parser still reports **548 pause, 442 move, 449 interact and 818 attack** functions over the
five dumps; the seeded counts are 51, 24, 25 and 73, against 49, 22, 23 and 70 when the same run is
given the 547-row table this pass started from. The seeded figure counts only the functions a dump
hits and the control dump does not, which is why 44 new names move it by nine; no name moved a
total, so nothing had to be removed.

`coverage.py --audit-parser` prints `PASS`, `coverage.py --audit-csv` prints `PASS` with the two
tables at 275 and 132 rows of exactly seven fields and no duplicate keys, and `coverage.py --check`
exits 0. The summary now reads 591 symbol rows, 275 named of 2,871 observed (9.58%) and 1,960 of
12,035 vtable slots labelled (16.29%). Two duplicate names in `known_symbols.csv`
(`world_phys_intersect_world`, `world_phys_move_position`) and one row whose VA is not a function
start (`0x00355600`) are older than this pass and were left as they stand.

`known_classes.csv` and `pipeline/omarchy-profile-20261203/coverage-20261205.md` are modified in
the working tree; neither was edited by this pass and both were left untouched. `REPO_MAP.md` is
also stale by line count, which this pass did not regenerate because it was on the do-not-edit
list.
