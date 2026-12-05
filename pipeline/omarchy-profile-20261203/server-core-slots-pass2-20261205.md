# CWorld_ServerCore slots, pass 2: the copy test and the class's own tail, 2026-12-05

Pass 1 labelled 112 of 272 `CWorld_ServerCore` slots from their bodies. This pass ran the method that
took `CWClient_Mod` from 169 to 276 of 373: copy a label wherever the function address matches the base
table exactly, and read only the overrides and the class's own slots. It labels 54 more.

| | |
|---|---|
| `CWorld_ServerCore` slots | 272 |
| labelled | 203 (was 149: pass 1's 112 plus 37 `known_phys_slots.csv` rows at offsets pass 1 did not label) |
| new rows this pass | 54 (36 high, 18 medium) |
| copied from `CWServer_Mod` | 18 |
| copied from `CWClient_Mod` | 3 |
| copied from `CWorld_ClientCore` | 0 |
| read from the body | 33 |
| slots labelled per block | prefix 88 of 128, server block 115 of 144 |
| observed slot entries | 101 |
| — labelled | 95 (was 81) |
| — still unlabelled | 6 |
| `known_symbols.csv` rows appended | 2 |

## The copy test paid 21, not the 123 the brief expected

The brief expected the unlabelled slots to fall to base-table copies. They do not. Of the 123 slots
unlabelled at the start of this pass:

- **18 match `CWServer_Mod` at the same offset with the same address.** These are the `+0x30C` object
  destroy, the `+0x348..+0x35C` message-queue and net-message block, `+0x38C` `Render`, `+0x3F4`
  `SimulateOnTickUp` and the eleven `+0x404..+0x42C` `Con_sv*` console commands. Each row records the
  shared address and copies the mod row's method, source line and evidence.
- **3 match `CWClient_Mod` at the same offset** (`+0x1F4`, `+0x1F8`, `+0x1FC` =
  `Debug_RenderAABB`/`Debug_RenderOBB`/`Debug_RenderSkeleton`, all at `0x002098C0`, `0x00209930`,
  `0x00209970`). `CWClient_Mod` repeats the `CWorld_PhysState` block at the same offsets, which makes it
  a base table for the prefix even though it is a client class.
- **0 match `CWorld_ClientCore`.** This is the finding that decides the pass. The two cores share 104 of
  the 128 prefix addresses byte for byte, but at the start of the pass every shared address still
  unlabelled in the server was also unlabelled in the client — the client's table skips the same
  `CWorld_PhysState` bodies (one of them, `+0x074`, this pass then read from its own body instead). Where
  the client *does* carry a prefix label, the address differs (the server override) and the copy rule
  forbids the transfer. The 18 mod copies and the 3 client-mod copies are the whole of what exact-address
  copying buys here, which is why 33 of the 54 rows needed the body.

The 24 prefix addresses that differ from the client are the server's overrides:
`+0x000`, `+0x008`, `+0x014`, `+0x020`, `+0x024`, `+0x028`, `+0x02C`, `+0x060`, `+0x064`, `+0x068`,
`+0x06C`, `+0x070`, `+0x078`, `+0x07C`, `+0x080`, `+0x084`, `+0x088`, `+0x08C`, `+0x090`, `+0x09C`,
`+0x0A0`, `+0x0C4`, `+0x13C`, `+0x1CC`. Eight of them were unlabelled and are now read:
`+0x060`, `+0x068`, `+0x06C`, `+0x078`, `+0x07C`, `+0x084`, `+0x088`, `+0x0C4`.

## The eight-slot phys run, `+0x060..+0x07C`

This is the strongest result of the pass. The 2006 header declares eight methods between
`Phys_IntersectWorld` and `Phys_Message_SendToObject`, and the table holds exactly eight slots there.
Every arity matches one for one:

| slot | method | arity | what pins it |
|---|---|---|---|
| `+0x060` | `Phys_IntersectWorld` (CPotColSet) | 9 | the other nine-argument slot; `+0x064` is the `CSelection` body |
| `+0x064` | `Phys_IntersectWorld` (CSelection) | 9 | already labelled; its body is WServer_Phys.cpp:218 including the `m_nPrim` early-out |
| `+0x068` | `Phys_SetPosition` | 4 | `Object_GetCD`, `+0x64` intersect, `+0x54` insert, two selections read through `+0x1C0`, two `+0x344` messages: WServer_Phys.cpp:465 |
| `+0x06C` | `Phys_MovePosition` (CPotColSet) | 5 | calls `+0x60`; its twin `+0x070` calls `+0x64` |
| `+0x070` | `Phys_MovePosition` (CSelection) | 5 | already labelled; calls `+0x64` |
| `+0x074` | `GetMovementBounds` (CoreData*) | 4 | no read of `+0x258`, so it cannot index the object array |
| `+0x078` | `GetMovementBounds` (int) | 4 | reads `m_lspObjects` (`+0x258`) then runs the `+0x074` shape |
| `+0x07C` | `Selection_GetArray` | 6 | the only six-argument slot in the run |

The overload order inside each pair is the reverse of the 2006 header (`+0x060` PCS before `+0x064`
selection, `+0x06C` PCS before `+0x070` selection), the same reversal pass 1 found at `+0x048`/`+0x04C`
and `+0x0E0`/`+0x0E4`. The rows say so rather than pretending the header order holds.

## The velocity trio, `+0x0E8..+0x0F4`

Three labels that turn on the member map rather than on declaration order:

- `+0x0AC` `Object_GetVelocity` returns `obj+0x54`, `+0x0B4` `Object_GetRotVelocity` returns `obj+0x44`.
- `+0x0E8` adds its `CVec3Dfp32` argument to `obj+0x54` three floats wide: `Object_AddVelocity`.
- `+0x0F0` adds its `CAxisRotfp32` argument at `obj+0x44`: `Object_AddRotVelocity`.
- `+0x0F4` subtracts the current `+0x54` velocity, scales and writes it back: `Object_AccelerateTo`
  (medium, because the two vector arguments are not named in the body).

## The tail, read against the 2006 implementations

- **`+0x300` / `+0x304` `Object_Create`.** `+0x304` builds an identity `CMat4Dfp32` on the stack (the
  `0x518EF8` constant is the diagonal 1.0) and writes its `CVec3Dfp32` argument into row 3, which is
  `Mat.Unit(); _Pos.SetMatrixRow(Mat,3); return Object_Create(_pClassName, Mat, ...)` at
  WServer_Obj.cpp:922. It calls `+0x300`, so `+0x300` is the `const char*, const CMat4Dfp32&` overload,
  WServer_Obj.cpp:881: `m_spMapData` `CreateObject`, the template fallback, then a still-virtual
  `+0x308` `Object_Create`. Both slots take one argument fewer than 2006 because the 2004 build has no
  trailing `_GUID`.
- **`+0x348` `MessageQueue_Flush` and `+0x34C/+0x350/+0x35C` `NetMsg_SendToObject`/`SendToClass`/
  `SendToClient`**, copied from the mod. The four `Culled` overloads around them are new: `+0x354`/`+0x358`
  are one body (`0x00215760`) installed twice and forward to `+0x34C`; `+0x360`/`+0x364` are the same for
  `+0x35C`. Sharing a body is why they are medium: the slot position, not the body, picks CVec3 over CBox.
- **`+0x36C` `Sound_On` (9 arguments) and `+0x370` `Sound_At` (7 arguments).** Both forward everything to
  `Sound_Play` at `0x00212CD0`; `+0x370` copies its `CVec3Dfp32` position argument through, which is
  `Sound_At`'s only vector. Pass 1 left all three sound slots out because arity and declaration order
  disagreed; arity alone separates these two, and `+0x368` (four arguments) has no 2006 counterpart and
  stays out.
- **`+0x3B4/+0x3B8/+0x3BC` and `+0x3C8..+0x3D4`.** `+0x3B4` calls `+0x3C8` twice, which is
  `CreateClientUpdate`'s PVS lock plus visible-object enumeration (WServer_Client.cpp:13). `+0x3BC` is
  the empty forwarder `0x002F7550`, and WServer_Client.cpp:304 `UnpackServerRegUpdate` is entirely
  commented out, so the stub is the implementation. `+0x3C8` builds an identity matrix, fetches the game
  object, calls `Player_GetObject` on it, sends it as a `0x40`-byte message and returns row 3: WServer_Client.cpp:359
  `Client_GetPVSPosition` line for line. `+0x3CC`, `+0x3D0` and `+0x3D4` then fall out as
  `Client_GetNumLagFrames`, `Client_Get` (reads `m_lspClients`, `+0x2F0`) and `Client_GetInfo` (reads
  `m_lspClientInfo`, `+0x2F8`; `Object_GetPerClientData` at `+0x2DC` calls it).
- **`+0x040`/`+0x044` `Phys_SetDirtyMask`/`Phys_GetDirtyMask`**, **`+0x094` `Object_GetWorldspawnIndex`**
  and **`+0x084`/`+0x088` `Phys_Message_SendToSelection`/`Phys_MessageQueue_Flush`** are the small ones:
  a store and a return of `+0x1F4`, a 16-bit read paired with the `+0x098` store at `+0x1B0`, and two
  eight-byte thunks whose targets are `+0x344` and `+0x348`.
- **`+0x0C4` `Object_SetPhysics_DoNotify`.** Three arguments; `Object_Get`, `+0x64` intersect with the
  notify flags, `+0x54` insert, two selection buffers each read through `+0x1C0` and each sent one
  `+0x344` message — WServer_Obj.cpp:195 line for line. The client table holds the shared `Error` raiser
  in this slot, so the offset would have misled.

## What is still unresolved: 69 slots in fourteen groups

1. **`+0x030` (1).** A two-argument body that walks sixteen eight-byte entries at `this+0x50`, calls
   `0x002F4CA0` or `0x000F0910` per entry and then writes `+0x110`/`+0x114`. No 2006 `CWorld_PhysState`
   method has that body, and `SetMultiThreadState`, the only candidate for the slot before
   `World_GetSceneGraph`, is a one-store setter. A 2004-only virtual.
2. **`+0x0B8`, `+0x0C8`, `+0x0CC`, `+0x0D0`, `+0x0DC` (5).** The `Object_SetPhysics`/`Object_SetPosition`
   overloads. The bodies repeat (each fetches through `+0x90`, intersects through `+0x64`, inserts through
   `+0x54`) and the 2004 build has more of them than the 2006 header names: three `SetPhysics`, three
   `SetPosition`, two `SetPositionNoIntersection` and `SetVisBox` against six slots, with arities 6, 2, 2,
   3 and 2 that do not line up one for one.
3. **`+0x0F8`, `+0x0FC`, `+0x100`, `+0x108`, `+0x10C`, `+0x110`, `+0x118`, `+0x11C`, `+0x138` (9).** The
   run after the velocity trio. `+0x0F8` sets bit `0x40` of `obj+0x134` and `+0x0FC` tests `0x40` and
   clears `0x80` there, which is not the `DisableLinkage`/`EnableLinkage` pair the 2006 source shows (that
   pair sets and clears one bit and stores `m_iObject_DisabledLinkage`), so the run's alignment is not
   established and none of the nine is named. `+0x108` and `+0x10C` are one 28-line body installed twice.
4. **`+0x13C`, `+0x140`, `+0x148`, `+0x14C`, `+0x150`, `+0x154`, `+0x158`, `+0x160`, `+0x16C`, `+0x178`,
   `+0x18C`, `+0x190`, `+0x198` (13).** The object-hierarchy and selection-helper run: 43 to 380 lines,
   most of them two-argument walks that call `+0x150` (the sibling link) or `+0x90`. The 2006 header has
   eight one- and two-argument `Object_*Child`/`Object_GetParent`/`Object_Is*` methods and the bodies
   repeat; the first-child field (`+0x12A`) and the sibling field (`+0x150`) are known, the parent field is
   not, so `GetParent` cannot be told from `IsParentOf` by body.
5. **`+0x174`, `+0x19C`, `+0x1A0` (3).** All three hold `0x003EB340`, the 140-line `Error` raiser that
   `CTextureContext +0x048`, `CWorld_ClientCore +0x2C0` and `CMWnd +0x020` also install. The body names
   nothing.
6. **`+0x1A4`, `+0x1A8`, `+0x1AC`, `+0x1B0`, `+0x1B4`, `+0x1B8`, `+0x1BC`, `+0x1C4`, `+0x1C8` (9).** The
   `Selection_Add*`/`Remove*` run. Each body is a 52 to 247 line walk of the selection arrays at `+0x210`
   through register arguments; the 2006 header declares 25 `Selection_*` methods and the arity pattern here
   (2, 2, 2, 2, 2, 2, 7, 1, 3) does not pin which nine they are.
7. **`+0x254..+0x26C` (7).** The load and client-mirror block between `World_LoadObjects` and `Net_PutMsg`.
   The 2006 header puts 27 methods there (spawn flags, clean resources, saves, load progress, client
   update, client getters, `World_*Model`) against 10 slots. The 767-line body at `+0x254` calls `+0x200`
   `Create`, `+0x3C0` `Client_Init`, `+0x3C4` `Client_SetNumRegDirectories` and `+0x33C`
   `Message_SendToTarget`, which makes it a client-connection routine, but `Client_Connect` and
   `Client_ConnectLocal` both fit and the body does not say which.
8. **`+0x310`, `+0x314`, `+0x318`, `+0x31C`, `+0x320`, `+0x324`, `+0x328`, `+0x32C`, `+0x330` (9).** The
   object and path group after `Object_Destroy` (`+0x30C`). `+0x330` is the by-name lookup that
   `Game_GetObjectIndex` (`+0x0A0`) calls with `__GAMECONTROL__`, but no 2006 declaration names it.
   `+0x324` is the shared 16-byte forwarder `0x002F7550` (169 tables use it). The two 17-line getters at
   `+0x318`/`+0x31C` are two of the three `Path_Get*` accessors and nothing in either body says which.
9. **`+0x368` (1).** A four-argument sound wrapper; no 2006 sound service takes four arguments.
10. **`+0x390`, `+0x394`, `+0x398` (3).** `+0x394` tail-jumps to the `+0x390` body, which tail-jumps to
    `[m_spMapData vtable +0x100]`; `+0x398` is a 176-line one-argument body. No declared method is a pair
    like that.
11. **`+0x3E4`, `+0x3E8` (2).** `+0x3E8` is a 721-line seven-argument body with the `CLASSNAME` literal and
    the registry walk, which fits the seven-argument `Object_Create(const CRegistry&, ...)`; but the slot
    sits after `Object_CommitDeferredDestruction` and before `Object_DestroyDeferred_r`, where the 2006
    header has no create.
12. **`+0x3F8`, `+0x3FC` (2).** The empty stub `0x003DAE40`. `ClearStatistics`/`ClearFrameStatistics` are
    the only zero-argument 2006 methods in the neighbourhood, but an empty body cannot say which of the
    pair is which.
13. **`+0x400` (1).** A 106-line two-argument body holding the literal `campaign`; no declared method has
    that body.
14. **`+0x430..+0x43C` (4).** The shared thunks `0x0030A530`, `0x001CAB60`, `0x0038DF10` (`copy_vec3`) and
    `0x003695C0`. A 12-byte copy and 169-table forwarders name nothing; the mod's own tail starts at
    `+0x440`, so these are the base table's last four slots, while the 2006 header's last virtual is
    `Con_svcharacterpush`, one method against four slots.

Six of the 69 are observed in the dumps from a slot entry: `+0x320`, `+0x324`, `+0x3F8`, `+0x3FC`,
`+0x434` and `+0x438`. The other 63 never run behind their vtable in these five captures.

## Files and checks

- Changed: `tools/function_names/known_world_slots.csv` — 54 rows appended for `CWorld_ServerCore`
  (203 rows for the class, 166 of them in this file), the existing 275 rows byte-identical. Seven columns,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`; no duplicate
  `(class, slot_offset)`; the appended rows in table order; 36 high and 18 medium.
- Changed: `tools/function_names/known_symbols.csv` — 2 rows appended, `0x00212c20
  cworld_servercore_sound_on` and `0x00212c80 cworld_servercore_sound_at`. Both are function starts in
  `name_from_profile.load_functions()`, both appear in the attack dump, and neither address was seeded
  before. The other 52 addresses are unobserved in the dumps, so the rule "name the observed unnamed VAs"
  adds nothing for them. (`known_symbols.csv` already carries two duplicated *names*
  (`world_phys_intersect_world`, `world_phys_move_position`) on four distinct addresses from the phys
  pass; that row set was left alone.)
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_classes.csv`, `coverage.py`, the other slot tables, the five dumps and `/tmp/sbengine`.

```
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-sc2/symbols_diff.json --csv /tmp/efbb-sc2/symbols_diff.csv
```

The parser still reports **548 pause, 442 move, 449 interact and 818 attack** functions over the five
dumps; the seeded counts are 74/35/38/98. Only the attack figure moved (96 to 98): both sound
addresses appear in `dump.5.txt` and in none of the other three.
`known_world_slots.csv` parses as 329 rows of exactly seven fields with no duplicate
`(class, slot_offset)`, and `known_symbols.csv` as 729 rows of exactly seven fields with no duplicate VA.
`coverage.py` reports 2,447 of 11,893 vtable slots labelled (20.58%), 446 of 2,871 observed functions
named, and its reconciliation is `OK`; the disposition ledger is still the committed snapshot, so the
"named" figure moves with `coverage.py --write`, which this pass did not run.
