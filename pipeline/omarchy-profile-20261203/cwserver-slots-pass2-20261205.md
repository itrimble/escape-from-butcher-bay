# CWServer_Mod slots, pass 2: the copy test and the class's own tail, 2026-12-05

This is the pass the brief describes: copy a label wherever the function address is identical at the
identical offset, and read only the eight overrides and the class's own nine slots. It takes
`CWServer_Mod` from 178 of 277 slots to **221 (79.8%)** with 43 new rows, all of them copies. Two of the
brief's expectations did not survive contact with the tables, and both matter:

- the copy well is shallow here (36 rows from the server core, not "most of the base run"), because
  every one of the 99 unlabelled slots already holds the base class's address at the same offset - none
  is an override, the eight were read in pass 1 - and 59 of them sit in the `CWorld_PhysState` prefix,
  the region the server-core pass could not label from bodies;
- the last seven labels came from the sibling **client** core, not the server core. `CWorld_ClientCore`
  carries rows for `+0x100..+0x11C` and `+0x138` where `CWorld_ServerCore` has none, at the same addresses.

| | |
|---|---|
| CWServer_Mod table slots | 277 |
| labelled | 221 (was 178, 64.3%) |
| new rows this pass | 43 (23 high, 20 medium) |
| — copied from a `CWorld_ServerCore` row | 36 (22 high, 14 medium) |
| — copied from a `CWorld_ClientCore` row | 7 (1 high, 6 medium) |
| — read from a body | 0 |
| slots labelled per block | prefix `+0x000..+0x1FC` 97 of 128, server block `+0x200..+0x42C` 115 of 140, own `+0x430..+0x450` 9 of 9 |
| observed slot entries | 99 |
| — carrying a row now | 95 (was 50 at the end of pass 1) |
| — observed and still unlabelled | 4 (`+0x320`, `+0x324`, `+0x3F8`, `+0x3FC`) |
| `known_symbols.csv` rows appended | 3 (729 to 732) |

## Why the copy test paid 43 and not 99

Before this pass, 99 slots were unlabelled, and **all 99 hold the `CWorld_ServerCore` address at the same
offset**. There is no override among them: the eight base-run overrides (`+0x000`, `+0x008`, `+0x210`,
`+0x248`, `+0x24C`, `+0x250`, `+0x3A8`, `+0x3B0`) were read in pass 1. So the copy operation has one
job, and it can only transfer the core's coverage, not create any.

The core labels 36 of those 99, 21 in the prefix and 15 in the server block. The remaining 63 are the
core's own unresolved slots: 38 in the prefix (the group its pass 2 recorded as 54 observed slots and
left alone because the 2004 body set is larger than the 2006 label set) and 25 in the load, object and
render groups it also left open. Copying from a table that does not know the answer cannot produce one.

That is also why this pass adds no body reads. The brief's step 2 asks for the overrides and the
class's own tail, and both were already in the table from pass 1; I checked them against the bodies
and `/tmp/sbengine/.../WServerMod.h` rather than re-deriving them (see below). The other 56 unlabelled
slots are ones the server core has already refused from the body, and re-reading the same bodies here
would duplicate that work without new evidence. Each keeps its reason in the last section.

## The seven the client core supplied

`CWorld_ClientCore` repeats the `CWorld_PhysState` prefix, and for these seven offsets it holds the
same address with a label where the server core holds the same address without one. Same VA, same
offset, sibling class in the same chain: the row transfers.

| slot | VA | method | conf | source |
|---|---|---|---|---|
| `+0x100` | `0x00209E90` | `Object_ShortDeltaMove` (CPotColSet) | medium | WPhysState_Move.cpp:110 |
| `+0x108` | `0x0020AA10` | `Object_TraceDeltaMove` (CPotColSet) | medium | WPhysState_Move.cpp:409 |
| `+0x10C` | `0x0020AA10` | `Object_TraceDeltaMove` (CSelection) | medium | WPhysState_Move.cpp:453 |
| `+0x110` | `0x0020CE40` | `Object_MovePhysical` | high | WPhysState_Move.cpp:1487 |
| `+0x118` | `0x0020CE60` | `Object_MoveTo` | medium | WPhysState_Move.cpp:1493 |
| `+0x11C` | `0x0020D0A0` | `Object_MoveTo_World` | medium | WPhysState_Move.cpp:1537 |
| `+0x138` | `0x00209030` | `Phys_IntersectLine` (CSelection) | medium | WPhysState.h:472 |

The pair `+0x108`/`+0x10C` is one nine-byte body installed twice (a constant-float returner); the slot
position, not the body, separates the two `TraceDeltaMove` overloads, which is why both stay medium.
The same is true of the `+0x100`/`+0x104` pair, of which only `+0x104` was already labelled here.

The odd result is worth stating: in this block `CWServer_Mod` is now better labelled than its own base
class. `CWorld_ServerCore` still has no row for `+0x100`, `+0x108`, `+0x10C`, `+0x110`, `+0x118`,
`+0x11C` or `+0x138`. Of the core's 67 unlabelled slots, 56 remain unlabelled here too, 7 are closed
above, and the other 4 are the core's tail thunks at `+0x430..+0x43C`, which this class replaces with
its own methods.

## What the 36 core copies cover

The 36 fall into eight runs, and every one of them had a body argument in the core row that transfers
unchanged:

| run | slots | what it is |
|---|---|---|
| `+0x060..+0x07C`, `+0x084`, `+0x088` | 8 | the phys block: `Phys_IntersectWorld` (CPotColSet), `Phys_SetPosition`, `Phys_MovePosition`, the two `GetMovementBounds` overloads, `Selection_GetArray`, and the two eight-byte `Phys_Message*` thunks |
| `+0x0E8..+0x0FC` | 5 | the velocity and linkage run: `Object_AddVelocity`, `Object_AddRotVelocity`, `Object_AccelerateTo`, `Object_DisableLinkage`, `Object_EnableLinkage` |
| `+0x034`, `+0x040`, `+0x044` | 3 | `World_GetSceneGraph` and the `+0x1F4` dirty-mask setter/getter pair |
| `+0x300`, `+0x304` | 2 | the two `Object_Create` overloads (name+matrix, then position) |
| `+0x354..+0x364` | 4 | the `Culled` net-message pairs, each one body installed twice |
| `+0x36C`, `+0x370` | 2 | `Sound_On` (nine arguments) and `Sound_At` (seven) |
| `+0x3B4..+0x3D4` | 7 | `CreateClientUpdate`, `CreateClientRegUpdate`, `UnpackServerRegUpdate`, `Client_GetPVSPosition`, `Client_GetNumLagFrames`, `Client_Get`, `Client_GetInfo` |
| `+0x094`, `+0x0C4`, `+0x1F4..+0x1FC` | 5 | `Object_GetWorldspawnIndex`, `Object_SetPhysics_DoNotify`, and the three debug draw calls |

The strongest individual finds, in the sense of labelling the most code with the least new argument:

1. **`+0x300`/`+0x304` `Object_Create`.** The eight-argument body at `+0x304` builds an identity
   `CMat4Dfp32` (the `0x518EF8` constant is the 1.0 diagonal), writes its `CVec3Dfp32` into row 3 and
   calls `+0x300`, which is WServer_Obj.cpp:922 exactly (`Mat.Unit(); _Pos.SetMatrixRow(Mat,3); return
   Object_Create(...)`). `+0x300` is the `(const char*, const CMat4Dfp32&)` overload at line 881.
2. **`+0x3B4..+0x3D4`, the client-create block.** `CreateClientUpdate` calls `Client_GetPVSPosition`
   twice and walks the object, client and client-info arrays; `CreateClientRegUpdate` builds the type
   0xB packet; `Client_GetPVSPosition` is the identity-matrix + `Player_GetObject` + 0x40-byte message
   body. Seven labels in a row that no declaration order would have placed.
3. **`+0x060..+0x088`.** The ten slots of this phys run now all carry labels: the two intersect
   overloads, the two move overloads, both movement-bounds overloads, `Selection_GetArray` and the two
   message thunks. This was the core pass's headline result, and address identity carries it here with
   no body work.
4. **`+0x36C`/`+0x370` `Sound_On`/`Sound_At`.** The arities 9 and 7 are the only ones among the ten 2006
   sound services that match, and both bodies forward to `Sound_Play` (`0x00212CD0`).

One row is weaker than the rest and I am keeping it labelled for consistency, not certainty:
`+0x3BC` `UnpackServerRegUpdate` holds the three-byte `ret 8` stub `0x002F7550`, which 169 tables
install. The core row argues the 2006 `UnpackServerRegUpdate` body is entirely commented out, so the
stub is the implementation. That is a slot-level label on a shared stub, not a function identity.
`CWServer_Mod` also installs the same address at `+0x324`, where the slot's declared method is not
known; I did not copy the name to that second occurrence (see group 7 below).

## The eight overrides and the nine own slots

Re-read, no changes. The table agrees with `CWorld_ServerCore` in every one of its first 268 entries
except the eight that differ: the six header overrides plus the MRTC descriptor getter and destructor.

| slot | core VA | this table | what it is |
|---|---|---|---|
| `+0x000` | `0x00210E10` | `0x0018EC60` | descriptor getter, returns `0x005462C8` |
| `+0x008` | `0x00210FB0` | `0x0018ECE0` | deleting destructor |
| `+0x210` | `0x0021B130` | `0x0018F1C0` | `World_Change` |
| `+0x248` | `0x001B3540` | `0x0018EFC0` | `World_Save` (core: empty CStr stub) |
| `+0x24C` | `0x001B3540` | `0x0018F030` | `World_Load` (core: the same stub) |
| `+0x250` | `0x00210B70` | `0x0018EE70` | `World_SaveExist` (core: `return false`) |
| `+0x3A8` | `0x0021D1F0` | `0x0018F170` | `World_Close` |
| `+0x3B0` | `0x00210B70` | `0x0018EDC0` | `World_DeleteSave` (core: the same `return false`) |

At `+0x430..+0x43C` the table replaces the core's four stubs (`0x0030A530`, `0x001CAB60`,
`0x0038DF10`, `0x003695C0`) with its own methods, then runs five slots further, to `+0x450`.

`WServerMod.h` declares fifteen virtuals. Eight are base-run overrides and six of them reach a slot
(the table above); `World_TranslateSpawnFlags` and `World_GetCurrSpawnFlagsStr` have no body in this
build and no slot anywhere. The other seven declarations, plus the three the header comments out,
account for the nine slots at `+0x430..+0x450`: `AddAnimTypeItem` is the one declared method with no
slot, and `AddItem`, `AddExtraAnimSet` and `GetItemAnimTypes` fill slots from commented declarations.

## What is not settled: 56 slots in twelve groups

Each group holds addresses the server core also holds unlabelled, so the body facts are the same ones
its pass 2 recorded; the byte counts below are from the generated bodies. A sweep of every slot table
for these 56 addresses found labelled occurrences for six slots only, all of them three shared stubs:
`0x003EB340` (131 tables), `0x002F7550` (167) and `0x003DAE40` (659). The name on those addresses
changes with the slot - `ProcessCursor` at CMWnd `+0x020`, `GetTextureID` at CTextureContext `+0x048` -
so none of them transfers a name.

1. **`+0x030` (1, 94 bytes).** Walks sixteen eight-byte entries at `this+0x50`, calls `0x002F4CA0` or
   `0x000F0910` per entry, writes `+0x110`/`+0x114`. No 2006 `CWorld_PhysState` method has that body,
   and `SetMultiThreadState`, the only candidate before `World_GetSceneGraph`, is a one-store setter.
   A 2004-only virtual.
2. **`+0x0B8`, `+0x0C8`, `+0x0CC`, `+0x0D0`, `+0x0DC` (5, 104-204 bytes).** The
   `Object_SetPhysics`/`Object_SetPosition` overload run. The 2004 build has more of them than the 2006
   header names (three `SetPhysics`, three `SetPosition`, two `SetPositionNoIntersection`, `SetVisBox`
   against six slots) and the arities 6, 2, 2, 3, 2 do not line up one for one.
3. **`+0x13C`, `+0x140`, `+0x148`, `+0x14C`, `+0x150`, `+0x154`, `+0x158`, `+0x160`, `+0x16C`,
   `+0x178`, `+0x18C`, `+0x190`, `+0x198` (13, 30-630 bytes).** The object-hierarchy and selection
   helper run. The first-child field (`+0x12A`) and the sibling field (`+0x150`) are known; the parent
   field is not, so `Object_GetParent` cannot be told from `Object_IsParentOf` by body.
4. **`+0x174`, `+0x19C`, `+0x1A0` (3, one 166-byte body).** All three hold `0x003EB340`, the `Error`
   raiser that `CTextureContext +0x048`, `CWorld_ClientCore +0x2C0` and `CMWnd +0x020` also install.
   The body names nothing, and a shared raiser is not a function identity.
5. **`+0x1A4`, `+0x1A8`, `+0x1AC`, `+0x1B0`, `+0x1B4`, `+0x1B8`, `+0x1BC`, `+0x1C4`, `+0x1C8`
   (9, 46-221 bytes).** The `Selection_Add*`/`Remove*` run. The 2006 header declares 25 `Selection_*`
   methods and the arity pattern here (2, 2, 2, 2, 2, 2, 7, 1, 3) does not pin which nine they are.
6. **`+0x254`, `+0x258`, `+0x25C`, `+0x260`, `+0x264`, `+0x268`, `+0x26C` (7, 48-1,233 bytes).** The
   load and client-mirror block. The 1,233-byte body at `+0x254` calls `Create` (`+0x200`),
   `Client_Init` (`+0x3C0`), `Client_SetNumRegDirectories` (`+0x3C4`) and `Message_SendToTarget`
   (`+0x33C`), which makes it a client-connection routine; `Client_Connect` and `Client_ConnectLocal`
   both fit it.
7. **`+0x310`, `+0x314`, `+0x318`, `+0x31C`, `+0x320`, `+0x324`, `+0x328`, `+0x32C`, `+0x330`
   (9, 3-434 bytes).** The object and path group after `Object_Destroy`. `+0x324` is the three-byte
   `ret 8` stub `0x002F7550`; the 7-byte getters at `+0x318`/`+0x31C` are two of the three
   `Path_Get*` accessors and nothing in either body says which; `+0x330` is the by-name lookup that
   `Game_GetObjectIndex` calls with `__GAMECONTROL__`, unnamed in 2006. `+0x320` and `+0x324` are
   observed in the dumps. The client tables hold a different address at `+0x324`
   (`0x0022A7D0`, `Render_GetLastRenderViewport`), so the copy rule does not reach this slot at all.
8. **`+0x368` (1, 84 bytes).** A four-argument sound wrapper; no 2006 sound service takes four
   arguments.
9. **`+0x390`, `+0x394`, `+0x398` (3, 14, 8 and 167 bytes).** `+0x394` tail-jumps to `+0x390`, which
   tail-jumps to `[m_spMapData vtable +0x100]`; `+0x398` is a 167-byte one-argument body. No declared
   method is a pair like that.
10. **`+0x3E4`, `+0x3E8` (2, 573 and 1,197 bytes).** `+0x3E8` fits the seven-argument
    `Object_Create(const CRegistry&, ...)` with its `CLASSNAME` literal and registry walk, but it sits
    after `Object_CommitDeferredDestruction`, where the 2006 header has no create.
11. **`+0x3F8`, `+0x3FC` (2, the one-byte `ret` at `0x003DAE40`).** `ClearStatistics` and
    `ClearFrameStatistics` are the only zero-argument neighbours, but an empty body cannot say which is
    which. The core table names the same address `World_InitPlayers` at `+0x39C`; that is a slot label
    on a shared no-op (CMWnd uses the same address at six offsets), so I did not carry it across.
12. **`+0x400` (1, 144 bytes).** A two-argument body holding the literal `campaign`; no declared method
    has that body.

## Files and checks

- Changed: `tools/function_names/known_cwserver_slots.csv` — 184 rows (`+0x000..+0x450`), 40 derived
  from bodies in pass 1 and untouched, 137 inherited from `CWorld_ServerCore` rows (101 from pass 1,
  36 new), 7 inherited from `CWorld_ClientCore` rows. 137 high, 47 medium, seven fields, sorted,
  no duplicate `(class, slot_offset)`, no empty evidence.
- Changed: `tools/function_names/known_symbols.csv` — 3 rows appended (729 to 732), seven fields, no
  duplicate VA, every VA a function start in `name_from_profile.load_functions()` and a body entry in
  `src/recomp/gen/recomp_0029.c`:
  `0x0020F2F0 cwserver_mod_create_client_update`, `0x0020F870 cwserver_mod_create_client_reg_update`,
  `0x0020FBD0 cwserver_mod_client_get_pvs_position`. All three appear in all five dumps and none was
  named before. Eight of the 43 new rows are observed; five of those already carried symbols
  (`world_phys_message_queue_flush_thunk`, `vec3_add_offset_54`, `cworld_servercore_sound_on`,
  `cworld_servercore_sound_at`, `sound_ctx_noop_stub`), and the other three are the names above.
- Changed: `tools/function_names/cwserver_slots.py` — the inheritance step now takes the
  `CWorld_ClientCore` rows of `known_world_slots.csv` where the server core has no label, and
  `SYMBOLS_NEW` carries the three names. `--write` regenerates the table; the 137 core rows are
  generated, not hand-maintained, so the table cannot drift from `known_world_slots.csv`.
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_classes.csv`, `coverage.py`, the other slot tables, the five dumps and `/tmp/sbengine`. No git
  command was run and nothing was committed.
- `python3 scripts/gen_repo_map.py --check` exits 1, as it did before this pass: the previous pass added
  `cwserver_slots.py` without regenerating the map. This pass added no source file, so the staleness is
  not new, and the map was not edited here.
- `coverage.py` still reads its named figure from the committed disposition ledger, which predates these
  three names (it lists all three as `rejected`/`deferred`). It reports 448 of 2,871 named; the live
  symbol table intersects the observed set at 451. `coverage.py --write` would close that gap, and this
  pass did not run it.

```
python3 tools/function_names/cwserver_slots.py --write
wrote 184 rows to tools/function_names/known_cwserver_slots.csv (40 derived from bodies, 137 inherited
from known_world_slots.csv, 7 from its CWorld_ClientCore rows)

python3 tools/function_names/cwserver_slots.py --write-symbols
appended 3 rows to tools/function_names/known_symbols.csv

python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-cwserver2/symbols_diff.json --csv /tmp/efbb-cwserver2/symbols_diff.csv
pause: 548 functions (74 seeded, 474 review)
move: 442 functions (35 seeded, 407 review)
interact: 449 functions (38 seeded, 411 review)
attack: 818 functions (98 seeded, 720 review)
```

The action counts are unchanged, and so are the seeded counts: the three named addresses are in the
control dump as well as the four action dumps, so the control subtraction that builds the action diffs
removes them, and they never appear as seeded rows. `coverage.py` reports 2,557 of 11,893 vtable slots
labelled (21.50%), reconciliation OK, and its four audits pass:

```
== --audit-disposition   disposition audit : PASS
== --audit-classes       class-status audit: PASS
== --audit-parser        parser audit      : PASS
== --audit-csv           csv audit         : PASS
```

`known_cwserver_slots.csv` parses as 184 rows of exactly seven fields, offsets `+0x000`..`+0x450` in
table order and 4-aligned, no duplicate `(class, slot_offset)`, no empty evidence.
`known_symbols.csv` parses as 732 rows of seven fields with no duplicate VA; the two duplicate *names*
(`world_phys_intersect_world`, `world_phys_move_position`, on four distinct addresses) are pre-existing
and were left alone.
