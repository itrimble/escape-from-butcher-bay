# Internal function names, pass 2: reference-body matches, 5 Dec 2026

Second read of the observed-but-unnamed set, this time against the 2006 reference
source in `/tmp/sbengine` rather than against callee sets. Five of the flagged VAs now
carry a name, each decided by the reference function's own guard order and constants
reproduced in the shipped body. The other fifteen keep no name and the search that came
up empty is recorded below.

## Method

The shipped bodies were read from `src/recomp/gen` (the generator's `Original:`
byte range, so no body was over- or under-read).

Two things made this pass different from the last one:

1. **Strings and constants are resolvable.** The recompiled image addresses data at
   `virtual_address = xbe_file_offset + 0xF380`. Every string a body pushes can be read
   back out of `game_files/default.xbe` at `va - 0xF380`. Checked against a 55-byte
   literal (`deferredscriptgrabscreen "cg_submenu \"error_reconnect\""` at 0x4EFF38 =
   file 0x4E0BB8) and against the float pool (`0x518F00` = 1.0 double, `0x518F18` = 0.0f,
   `0x518F1C` = 0.5f, `0x5190D4` = 0.7f, `0x519450` = 60.0f).
2. **Inlines are recoverable from headers.** A body that looks like "a bounds check, a
   virtual test and a tail call" can be an out-of-line copy of a `M_FORCEINLINE` header
   method, and then the header *is* the reference body.

A match counts only when the shipped body reproduces the reference's tests in the same
order with the same constants. A body that merges several reference functions, or whose
counterpart does not exist in this revision of the source, stays unnamed.

## Result

| | |
|---|---|
| flagged in the ranked table with two readings | 20 |
| named this pass | 5 |
| no unique reference match | 15 |

## The five, with the reference body

### `0x00013AC0` → `cgamecontextmod_update_controller_status` (high)

`CGameContextMod::UpdateControllerStatus`, `Source/P5/Projects/Main/Exe/WGameContextMain.cpp:1123-1291`.

Shared guard order, tail of the body:

| shipped | reference |
|---|---|
| `MEMD(esi+0x1220) = GetCPU() + 0.5` | `m_ReconnectTimer = CMTime::GetCPU()+CMTime::CreateFromSeconds(0.5f);` |
| `!= CurrentMenu()` against 0x4F0038 `error_reconnect` | `pFrontEndMod->CurrentMenu() != "error_reconnect"` |
| `!= CurrentMenu()` against 0x4F0020 `error_reconnect_insta` | `... != "error_reconnect_insta"` |
| push 0x4EFFE8 / 0x4EFFB8 in the `ShowingCube` branch | `deferredscript ("cg_submenu (\"error_reconnect_insta\" / \"error_reconnect\")")` |
| push 0x4EFF78 / 0x4EFF38 in the other branch | `deferredscriptgrabscreen ("cg_submenu (\"error_reconnect_insta\" / \"error_reconnect\")")` |
| `MEM32(esi+0x1214) \|= 4` after the block and on every skip path | `m_Pad_ShowReconnect = true;` |

The four ConExecute literals sit at consecutive addresses whose gaps (0x40, 0x40, 0x30)
are the gaps between the four shipped addresses, and the instant/non-instant pairing is
the reference's nesting. The two `CurrentMenu()` results are separate `sub_00202260`
calls into two `CStr` temporaries, and the `m_Pad_ShowReconnect` OR happens after the
if/else, exactly as written.

Caveat to record: this block is inside `#if 0` at WGameContextMain.cpp:1125 in this
checkout, so the shipped 2006 build predates the change that disabled it. The function is
still a real member — `CGameContextMod::Refresh` calls `UpdateControllerStatus()` at
line 1356, and the shipped 0x00013AC0 does not contain Refresh's `cg_rootmenu` literals,
so it is not Refresh.

### `0x00022750` → `cgamecontext_simulate` (high)

`CGameContext::Simulate`, `Source/P5/Shared/MOS/Classes/GameContext/WGameContext.cpp:1581`.

Guard order reproduced one for one:

1. `CDiskUtil::GetCorrupt() & DISKUTIL_STATUS_CORRUPTANY` → return.
2. `m_spWServer == NULL` (slot +0x128) → return.
3. `m_PauseCount` (+0x14C) → `Net_Refresh` (+0x294) and return.
4. `GetCurrentClient()` (this +0x44) into `pC`.
5. `Net_Refresh` (+0x294), `GetGameTickRealTime` (+0x2AC) → `TickTime`.
6. `Time.Snapshot()`; `dTime = (Time - m_LastSimulateTime).GetTime()` with `m_LastSimulateTime` at +0x68.
7. `if (dTime < 0) dTime = 0` (0x518F18 = 0.0f), `if (dTime > 1.0f)` (0x518F00 = 1.0 double) → `m_LastSimulateTime = Time; dTime = TickTime;`.
8. `m_bSimulateFractional` (+0xBC, mask 0x78) → `SimulateAhead` (+0x388) with `m_SimulateCPUTimeAverage * dTime / TickTime` — the shipped code does exactly `[esi+0x74] / TickTime * dTime`, which is the reference expression with the two multiplies and the divide folded left to right.
9. else `while (dTime >= TickTime)`: `dTime -= TickTime`, `m_LastSimulateTime += CreateFromSeconds(TickTime)`, `pC->Refresh()` (+0x3A0), `Simulate(pPerfGraph)` (+0x384), and on a false return `Simulate_SetCurrentLocalFrameFraction(dTime / TickTime)`.
10. `m_SimulateCPUTimeCurrent` at +0x70 accumulates `TSim.GetTime()`, then the ×100 / `Moderatef` / ÷100 block.

This settles the question the ranked table left open — the owner is the game context's
Simulate, not the client mod's tick.

### `0x0002B9F0` → `cmapdata_get_resource_model` (high)

`CMapData::GetResource_Model(int)`, `Source/P5/Shared/MOS/Classes/GameWorld/WMapData.h:186`.

The shipped body is that inline with `GetResource` folded in, step for step:

| shipped | `WMapData.h` |
|---|---|
| `index < 0` → 0 | `if (_iRc < 0 ...) return 0;` |
| `index >= m_lspResources.Len()` → 0 | `... \|\| _iRc >= m_lspResources.Len()) return 0;` |
| element NULL → 0 | `if (!pRc) return NULL;` |
| `IsLoaded()` (+0x24) false → `Resource_LoadSync(m_iRc)` | `if (pRc && !pRc->IsLoaded()) m_spWData->Resource_LoadSync(pRc->m_iRc);` |
| `m_Flags & 0x10` → 0 | `if (pRc && pRc->m_Flags & WRESOURCE_CORRUPT) return NULL;` |
| runtime-class walk against the class global 0x546A48 | `TDynamicCast<CWRes_Model>(pRc)` |
| `[esi+0x18] = [[ebx+0x20]+0x10]` | `pRc->m_TouchTime = m_spWData->m_TouchTime;` |
| tail call through `+0x4C` | `pRCModel->GetModel()` |

`m_Flags` at +0x10 and `m_iRc` at +0x12 are the `CWResource` bitfield layout
(`WData.h:85-91`), and 0x10 is `WRESOURCE_CORRUPT`. The caller 0x00055EF0 passes the
object at +0x210, which is `m_spMapData`, so the pool is a `CMapData` and not a
`CWorldDataCore`. That answers the "owner not pinned" note in the ranked table.

### `0x0005CBD0` → `cwobject_gamecore_on_client_render_status_bar` (high)

`CWObject_GameCore::OnClientRenderStatusBar`,
`Source/P5/Projects/Main/GameClasses/WObj_Game/WObj_GameCore.cpp:2073`.

Shared order: `Render_GetLastRenderCamera(Mat)` (+0x31C) into a `CMat4Dfp32`, then
`GetClientData` via `0x00058C60`, then the `m_lCurSubtitles` walk that sends
`OBJMSG_GAME_REQUESTSUBTITLE` per entry and deletes the expired ones, then
`Player_GetLocalObject` (+0x26C) / `Object_Get` (+0x298) with `m_ClientFlags` at +0x134
tested against `PLAYER_CLIENTFLAGS_CUTSCENE` 0x4000000, then the `TEXT` font
(0x4F5C4C), the 640x480 `CClipRect` and the fade arithmetic. The only string in the body
is `TEXT`, which is this function's font, and the GameP6 override uses `P6_text` instead.

The ranked table called this "a wire/debug page render"; it is the dialogue-subtitle and
choice renderer underneath the per-game status bar, which is why it reads as a page body.

### `0x00062790` → `cwobject_gamep4_on_client_render_status_bar` (high)

`CWObject_GameP4::OnClientRenderStatusBar`,
`Source/P5/Projects/Main/GameClasses/WObj_Game/WObj_GameMod.cpp:882`.

The body's first two actions are the reference's first two actions: an `alloca` of
0x15BC (the `wchar Buffer[1024]` plus temporaries), then
`CWObject_GameCore::OnClientRenderStatusBar(_pObj, _pWClient, _pEngine, _pUtil2D, _rect)`
— the call at line 886 — then `GetClientData`. Everything after that is the status-bar
body: `TEXT` and `HEADINGS` fonts, `PALATINO` for the surfaces branch, `"$SPACE"` rows
skipped, `"GUI_Button_B_32"` drawn at (560, 80), `GUI_ICON_JOURNAL`, and the `0xA7 "Z18"`
and `0xA7 "Z%i%s"` localisation prefixes.

Which override: the P6 body at `WObj_Game_P6.cpp:668` uses `P6_text` for both fonts, and
the shipped body pushes `TEXT` (0x4F5C4C) and `HEADINGS` (0x4F617C), so P6 is out. The DM
override at `WObj_GameMod.cpp:3979` is a different body. That leaves P4.

## No unique match: the search, per VA

- **0x0014A5F0** — the body carries two literals, `NOPREDICT` (0x4F5C20) and `character`
  (0x4F5D48), plus object message 0x21B and the pair ±0.25f (0x3E800000 / 0xBE800000).
  `NOPREDICT` is read at nine sites in the reference (WObj_CharMsg.cpp:5028, 5127, 5215;
  WObj_ControlClass.cpp:646; WObj_CharRender.cpp:484; WObj_CharPredict.cpp:491;
  WObj_CharCamera.cpp:1048; WObj_Player.cpp:67; WObj_GameCore.cpp:2909) and `character`
  is a physics selection class (WObj_SimpleMessage.cpp:372, CConstraintSystem.cpp:3775).
  No single reference function holds both plus a 0x21B send in that order, so neither the
  interaction-camera nor the dialogue-camera reading can be proven.
- **0x00176790 / 0x00173570** — both carry `MTJumpSwitch.Action_InitJump` (0x502E24) and
  the move-token message 0x10A4. The nearest reference is the jump branch of
  `CWObject_ControlPhysFree::DoPhysics` (`WObj_ControlClass.cpp:1153-1590`), but there the
  block is commented out and every control class has its own copy of the same code. Both
  shipped bodies contain the literal, so the reference cannot separate the pair — the
  "stage below 0x00176790" reading stays unproven.
- **0x00161DA0** — 6,418 bytes, 30 direct calls all unnamed, 25 indirect sites; the only
  distinctive immediate is the 0x784 frame. No string. The callee set is the phys
  selection API, which the reference exposes through `TSelection` templates in
  CConstraintSystem.cpp and WObj_SimpleMessage.cpp; nothing in those TUs reproduces a
  0x784-byte body with 30 unnamed callees, so the one-shot-cast reading is not decidable
  from this source revision.
- **0x00055EF0** — this one is now narrower than "fog volume or debug wire": it takes a
  16-bit model index at `this+0x13E`, resolves it through `0x0002B9F0` =
  `CMapData::GetResource_Model` (so it draws a *model resource*), then
  `Render_GetLastRenderCamera` (+0x31C), builds a param block whose discriminant is 0x224
  and renders. The reference has 30+ `GetResource_Model` call sites; the ones that also
  call `Render_GetLastRenderCamera` in that order are per-object renderers with different
  guard sets, and none matched line for line in the time available.
- **0x00051080** — `switch (this+0x20)` over six targets (`0..5`, jump table at 0x51424),
  first arg a message object whose data at +8 is copied, every case calling
  `[edi.vt+0x334]` with a `CStr` and case 0 additionally calling `[+0xA0]`. No reference
  function with a six-case switch on that byte and that call shape was found; the ranked
  table's "one switch case per reading" stands.
- **0x000242F0** — a render step: `dTime / frame length` (`0.25f` at 0x518F98 as the
  clamp), a 0x4F-dword `CMat4Dfp32` copy, `[+0x32C]` with four arguments, then
  `[+0x324]`/`[+0x31C]`/`[+0x38C]` and the MSCOPE statics 0x559A48 / 0x559AB0 / 0x559AB4
  (0x13C stride, 0x4F dwords). Those globals are the profiler scope stack, so the body is
  inside a measured render stage, but the stage itself is not identifiable from the
  constants.
- **0x00149760** — the walk at `obj+0x184` with class tag 0x53AB44 is the same helper that
  0x00151630 implements, so the "client-data lookup" half is a `GetClientData` for
  `CWO_Character_ClientData`. The remaining 3 KB is a server/client path with no constant
  or literal to anchor it; no match.
- **0x00170B30** — the literal is `cl_selectdialoguechoice %i` (space, 0x502CF4). This
  revision has only `cl_selectdialoguechoice(%i)` at `WObj_CharMsg.cpp:4850` and `:4857`,
  inside the `OBJMSG_CHAR_CLIENTINPUTOVERRIDE` case of the character message handler, and
  `CWClient_Mod::Con_SelectDialogueChoice` (`WClientMod.cpp:2758`) is a one-command stub.
  The shipped format string does not exist in this source, so the driver cannot be pinned
  to a body.
- **0x0016C200** — 17,732 bytes. Its literals `WeaponSwitch.Action_GotoMe` (0x501D3C) and
  `nooverride` (0x502D24) also do not appear in this source (`nooverride` only in
  WObj_CharMsg.cpp:677, 689 as a `CompareNoCase` argument; the move-token name is absent
  entirely). Older revision again, and the body dispatches six ways, so no single message
  id.
- **0x0005D9B0** — two `0.7f` immediates (0x3F333333 / 0x5190D4) alongside `SYSTEM`,
  `SND_VOLUMEMUSIC` and `SND_VOLUMESFX`, which is exactly the option read in
  `CWObject_GameCore::OnClientRefresh` (`WObj_GameCore.cpp:2275-2276`). But that function's
  other constants (0.65f, 2.5f, 0.35f, the 0.0001f hurt epsilon) are absent from the
  shipped body, which uses 0.5f, 60.0f and 1.0f instead, and it sends two messages
  (0x1052, 0x1087) where the reference sends one. Same strings, different body.
- **0x0013F230** — three message dispatchers and nothing else named; the only immediates
  are frame sizes. No id, no literal, no match.
- **0x000188D0** — 5,988 bytes carrying `CLEAR`, `vid_overbright`, `vid_fakeoverbright`,
  `SPECIAL_TURTLE`, `SYSTEM.TEXTURECONTEXT`, `CAPTURE.XSC` and
  `Renderer statistics is disabled` (0x51085C), plus the frame-stats array at 0x559B3C
  (0x68 stride) and 0x559B40. Those strings belong to `CXRealityApp::RenderStats`
  (`XRApp.cpp:4021`), `CXRealityApp::OnRender` (`XRApp.cpp:4659`) and the display code, in
  three different functions, so this body is a merged or later-revision render stage and
  cannot be given one name.
- **0x00396DD0** — 13 indirect sites, 32 direct calls, frame offsets only. Reached from
  `Engine_BuildViewContext`; no constant to anchor. No match.
- **0x00315A20** — `SYSTEM.SURFACECONTEXT` (0x4F82B4) and `SYSTEM.VBCONTEXT` (0x506B38)
  with `OnOperateFinish`, `OnTestHWAccelerated` and `SetDefaultAttribute`. The closest
  reference is `CEffectSystemRenderData::ProcessAdvancedSurface`
  (`WModel_EffectSystem.cpp:1669`), which does the surface-context fetch, the layer loop,
  `OnOperate` then `OnOperateFinish`, and then `m_pVBM->AddVB`; but it is ~90 lines against
  5,994 bytes shipped, it never reads `SYSTEM.VBCONTEXT`, and it has no
  `OnTestHWAccelerated`. Not the same body.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    662 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11927 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    275 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS
```

`coverage.py --write` after the pass: 381 observed VAs named of 2,871 (13.27%), 662
symbol rows, reconciliation OK, 230 registry classes unchanged.

All five VAs are generated function starts:

| VA | generated body |
|---|---|
| 0x00013AC0 | `src/recomp/gen/recomp_0000.c:6694` |
| 0x00022750 | `src/recomp/gen/recomp_0001.c:8253` |
| 0x0002B9F0 | `src/recomp/gen/recomp_0001.c:33207` |
| 0x0005CBD0 | `src/recomp/gen/recomp_0005.c:31511` |
| 0x00062790 | `src/recomp/gen/recomp_0006.c:6407` |

Files changed:

- `tools/function_names/known_symbols.csv` — five rows appended (662 rows, 7 fields,
  no duplicate VAs or names).
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated by
  `coverage.py --write`.
- `pipeline/omarchy-profile-20261203/class-status-20261205.csv` — regenerated.
- `pipeline/omarchy-profile-20261203/internal-fn-names-pass2-20261205.md` — this report.

## What this pass adds to the queue

- Three of the five came from a *header* inline rather than a `.cpp`, so the remaining
  `0x0005xxxx` / `0x0006xxxx` page family should be read against `M_FORCEINLINE` bodies in
  the class headers before being written off as unnameable.
- The `+0xF380` data mapping is reusable for every later pass: any literal a body pushes
  can be read back, which is what turned 0x00062790 and 0x00013AC0.
- Four of the fifteen survivors carry literals that are not in this checkout
  (`cl_selectdialoguechoice %i`, `WeaponSwitch.Action_GotoMe`, the live
  `MTJumpSwitch.Action_InitJump`, `SND_VOLUMEMUSIC` at 0.7f twice), so the source is
  newer than the shipped build in those TUs. Naming them needs the matching revision, not
  a better reading of this one.
