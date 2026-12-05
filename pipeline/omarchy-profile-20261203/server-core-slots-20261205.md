# CWorld_ServerCore slots from the bodies, 2026-12-05

The server core has 272 slots and none of them were labelled. This pass labels 112: 89 high and
23 medium, 32 in the shared prefix and 80 in the block past `+0x1FC`. Of the 101 slot entries the
five dumps observed, 44 now carry a slot label, 36 of them for the first time.

| | |
|---|---|
| `CWorld_ServerCore` slots | 272 |
| labelled | 112 (was 0) |
| — high | 89 |
| — medium | 23 |
| slots labelled per block | prefix 32 of 128, server 80 of 144 |
| observed slot entries | 101 |
| — labelled | 44 (8 already had a symbol) |
| — still unlabelled | 57 |
| `known_symbols.csv` rows appended | 98 (314 to 412) |

The method was the same as the client pass: read the body, name the fields, strings and calls it
touches, and accept a declared method only when its signature and its subject agree. The
declaration order was used as a hypothesis and quoted only where a body confirmed it — and past
`+0x1FC` it frequently did not, because the 2004 `CWorld_Server`/`CWorld_ServerCore` headers are
not the 2006 ones. Two new levers made the server block tractable: the 2006 `.cpp` tree carries
the implementation of most of these methods, and several bodies contain a literal that occurs in
exactly one function (`SERVERFLAGS`, `CLIENTMIRROR%d`, `NETREG%d`, `RCON_PASSWORD`,
`GAMECONTEXT.SERVER.WIRECONTAINER`, `LEVELKEYS`).

## The prefix, `+0x000..+0x1FC`

The two cores share 104 of these 128 slot addresses byte for byte. That makes twelve slots a
translation rather than fresh work: `+0x004`, `+0x00C`, `+0x010` (the MRTC quartet),
`+0x018`/`+0x01C` (`AddToConsole`/`RemoveFromConsole`), and `+0x0A4`..`+0x0C0` (the object
getters and the two `Object_SetPhysics` overloads). Each row records the shared address, and
`+0x0BC`/`+0x0C0` keep the names the client rows already gave them.

The 24 addresses that differ are the server's own overrides or its copy of a virtual the client
core implements separately. Eleven of them fell to their bodies — the eight in the table below,
plus `+0x09C` `Object_SetDirty`, `+0x0A0` `Game_GetObjectIndex` and `+0x1CC` `Debug_GetRender`:

| slot | method | why the body says so |
|---|---|---|
| `+0x000` | `MRTC_GetRuntimeClass` | returns the server descriptor `0x00546BEC` |
| `+0x008` | `~CWorld_ServerCore` | calls `0x002113E0`, then frees when bit 0 is set |
| `+0x014` | `Register` | the ten `sv_*<i_expr>` format strings of `WServer_Cmd.cpp:Register` |
| `+0x020` | `GetGameTick` | returns `[this+0x2E0]`, the `m_SimulationTick` the constructor zeroes |
| `+0x024` | `GetGameTime` | moves the 8-byte double at `+0x278` into the caller's `CMTime` |
| `+0x028` | `IsServer` | `mov al,1; ret` at `0x00048490`; the client holds this stub at `+0x02C` |
| `+0x02C` | `IsClient` | `xor al,al; ret` at `0x00050600`; the mirror of `+0x028` |
| `+0x090` | `Object_GetCD` | bounds-checks `m_lspObjects` (`+0x258`) and returns element i |

`+0x09C` `Object_SetDirty`, `+0x0A0` `Game_GetObjectIndex` and the tail pair `+0x1CC`/`+0x1D0`
(`Debug_GetRender`/`Debug_GetWireContainer`) are server bodies that the client pass had left
open; the last two are one-line field returns (`+0x2D4` and `+0x208`) and every `Debug_Render*`
wrapper calls `+0x1D0` before its wire-container call.

The eight `Debug_Render*` wrappers at `+0x1D4..+0x1F0` are a clean run: each calls
`Debug_GetWireContainer` and then one consecutive `CWireContainer` slot. The call targets
(`+0x20`, `+0x24`, `+0x28`, `+0x2C`, `+0x30`, `+0x34`, `+0x38`, `+0x3C`) and the wrapper arities
(5, 4, 5, 6, 4, 5, 5, 4) agree slot for slot with `CWireContainer`'s table, whose bodies at
`0x00203280..0x00203FE0` have the same arities. `+0x1E0` is the six-argument matrix overload and
`+0x1E4` the four-argument one; `+0x1E8`/`+0x1EC` are `medium` because the quaternion/axis-rot
order is the 2006 declaration order rather than a body difference.

**What is still open in the prefix: 96 slots, 22 of them observed.** The bodies at `+0x030..+0x08C`
and `+0x0C8..+0x1C8` are the `CWorld_PhysState` selection, physics and debug surface. The same
stall the client pass recorded applies: the 2004 header's declaration order does not project from
the 2006 one, the block is 16 slots shorter than 2006 declares, and the `+0x048..+0x070` bodies
are 300-1,400-line selection walks whose count matches the `Selection_*`/`Phys_Intersect*` run but
whose order does not. A 2004 `WPhysState.h`, or a caller that treats one result as a
`CSelection`/`CPotColSet`, is what settles them.

## The server block, `+0x200..+0x43C`

Eighty of 144 slots are labelled, in seven groups. The bodies and the 2006 implementations agree
closely enough that most of these are `high`.

**World lifecycle and spawning, `+0x200..+0x250` (19 rows).** `Create` reads `CLIENTCLASS` and
`DEFAULTGAME` and calls `OnRegistryChanged` and `Registry_ClearWorld`; `World_Change` carries
`SYSTEM.VBMCONTAINER` and `pause 1`; `World_ChangeFromGame` builds `WORLDS\...xw` and
`XDF\..._Server.xdf` and the `changemap` deferred script call. The spawn-prefix group then reads
and writes the `TArray` at `+0x300` (`%s%s` for the push, a `Del` for the pop, a last-element copy
for the getter), and `World_SpawnObjectFromKeys` is the only body with the `SERVERFLAGS` literal.
`World_LoadObjects` adds `OBJECTATTRIBS` and `.XW`.

**Networking, `+0x270..+0x2A4` (14 rows).** The call graph fixes the block: `Net_PutMsgEx` calls
`Net_PutMsg`, `Net_PutMsgAll` calls `Net_PutMsgEx`, `Net_FlushMessages` loops `Net_FlushClientMsg`,
`Net_ClientCommandAll` sends through `Net_PutMsg`, and `Net_ConOut` is the only body with the
literal `echo "%s"`. `Net_OnMessage` holds `RCON_PASSWORD` and the four rate strings;
`Net_Refresh` is the caller that loops the clients and reaches all of the above.

**Time and registry, `+0x2A8..+0x2D0` (15 rows).** `GetTimeScale` returns `+0x270`, which is the
float the constructor initialises to 1.0 and `OnRegistryChanged` reads for `TIMESCALE`.
`GetGameTickRealTime` divides `GetGameTickTime` by it, and `GetGameTickTime` returns the constant
at `0x518FE8`. The four getters that follow read `+0x2B4`, `+0x2B8`, `+0x2BC` and `+0x2CC`, which
are the four registries `OnRegistryChanged` and `World_SetGame` write, and each carries its own
error string (`No game/server/world/template-registry created.`). `Registry_GetLevelKeys` is the
only body with `LEVELKEYS`.

**Objects, `+0x2D4..+0x308` (11 rows).** `Object_Get` (bounds fetch), `Object_GetWithGUID` (GUID
hash at `0x00210B80` on `+0x260`, then the object array), `Object_GetPerClientData` (calls
`Client_GetInfo` at `+0x3D4`, then indexes `m_lObjInfo`), `Object_GetGUID` (`[pObj+0x1C4]`),
`Object_GetIndex` (hash only), `Object_SetDirtyTree` (recurses through `+0x2E8`, reading the first
child at `pObj+0x12A` and walking siblings with `+0x150`), `Object_GetName` (`pObj+0x190`),
`Object_SetName` (releases and rewrites `pObj+0x1A4`), the two indexed setters that write
`pObj+0x13E+2*i` and `pObj+0x152+2*i`, and the registry-driven `Object_Create`.

**Messages, `+0x334..+0x344` (5 rows).** `Message_SendToObject` fetches with `Object_Get` and
forwards to the object's slot `+0x60`; `Message_SendToObjectGUID` does the same through
`Object_GetWithGUID`. The two `Message_SendToTarget` overloads and `Message_SendToSelection` follow
in declaration order, which is why they are `medium` rather than `high`.

**Game, simulation and world init/close, `+0x374..+0x3AC` (9 rows).** `Game_Register` and
`Game_Unregister` are one store each into `+0x2D8`; `Game_GetObject` chains
`Game_GetObjectIndex` into `Object_Get`; `Simulate_SetCurrentLocalFrameFraction` is the one store
into `+0x284`; `Simulate` is the body with `GAMECONTEXT.SERVER.WIRECONTAINER`, `SYNC` and
`UPDATEDIVIDE`. `World_Init` holds `MINIFONT2`, `$WORLD`, `CXR_BlockNav_Impl` and
`CWorld_Navgraph_Pathfinder_AStar`; `World_InitGameObject` holds `GameClass`/`GameCore` and
`__GAMECONTROL__`; `World_Close` calls `Game_GetObject` and clears the registry and array members.
`World_InitPlayers` is an empty body and `World_DoOnSpawnWorld` is the selection walk with two
`Object_Get` passes.

**Client mirrors, registry keys and deferred destruction, `+0x3C0..+0x3F0` (8 rows).**
`Client_Init` is the only body with `CLIENTMIRROR%d`, `Client_SetNumRegDirectories` the only one
with `NETREG%d`; `Registry_ClearWorld`/`OnReadWorldKeys`/`OnWriteWorldKeys` are the three
`+0x2BC`/`+0x2E4` bodies with `WORLD`/`NEXTGUID`; `Object_DestroyDeferred_r` is the recursive body
and `Object_CommitDeferredDestruction` the loop that calls it.

## The ten strongest rows

1. **`+0x21C` `World_Pause`.** Masks the `0x80` PAUSE bit out of `[this+0x248]`, sets it back,
   and sets `m_bEatAllInput` (`+0x230`) on every `m_lspClientInfo` entry: the source line for line.
2. **`+0x210` `World_Change`.** `SYSTEM.VBMCONTAINER`, `pause 1`, the four context keys,
   `m_Loading++` at `+0x2DC` and `SERVER_MODE_NOCONNECT` in `m_ServerMode` at `+0x248`.
3. **`+0x238` `World_SpawnObjectFromKeys`.** The only body with `SERVERFLAGS`; it reads `EVALED`,
   follows `TEMPLATES`, tests `m_CurSpawnMask` and calls `Object_Create` at `+0x308`.
4. **`+0x290` `Net_OnMessage`.** `RCON_PASSWORD`, `Remote control not enabled.`, `Invalid
   password.`, `RATE` and `Network rate changed to %d` in one body.
5. **`+0x2BC` `Registry_GetWorld`.** Guards `+0x2BC` and raises `No world-registry created.`; its
   three neighbours guard `+0x2B4`/`+0x2B8`/`+0x2CC` with the matching server/template strings.
6. **`+0x2E8` `Object_SetDirtyTree`.** Object fetch, `Object_SetDirty` at `+0x9C`, first child at
   `pObj+0x12A`, recursive call to itself, `+0x150` between siblings — `Object_SetDirtyTree`'s
   loop exactly.
7. **`+0x380` `Simulate_SetCurrentLocalFrameFraction`.** One store, `[this+0x284]`, and nothing
   else.
8. **`+0x3A4` `World_InitGameObject`.** `GameClass`/`GameCore` through `Registry_GetServer`,
   `Object_Create`, `Object_SetName(__GAMECONTROL__)`.
9. **`+0x3C4` `Client_SetNumRegDirectories`.** `NETREG%d` and the create/get loop.
10. **`+0x1D0` `Debug_GetWireContainer` and `+0x1CC` `Debug_GetRender`.** Two one-line returns,
    `[this+0x208]` and `[this+0x2D4]`, and every `Debug_Render*` body calls the first before its
    `CWireContainer` call.

## Two corrections and one ambiguity

**`Object_Get` and `Object_GetCD` compile to one address.** In this build both are the same
bounds-checked fetch (`0x00215990`), so the table holds it at `+0x090` (`CWorld_PhysState`'s
`Object_GetCD`) and again at `+0x2D4` (`CWorld_Server`'s `Object_Get`). The CSV carries both rows;
`known_symbols.csv` carries one symbol (`cworld_servercore_object_get_cd`) because two names on
one VA would break the no-duplicate-VA rule. The same fold explains why `World_SaveExist` (`+0x250`)
and `World_DeleteSave` (`+0x3B0`) share `0x00210B70`: two `return false` bodies with a `CStr`
argument. Those two rows are `medium` because the position, not the body, separates them.

**`+0x248`/`+0x24C` are a pair of empty CStr-argument stubs (unresolved).** Both slots hold
`0x001B3540`, which constructs an empty `CStr` in the argument slot and destroys it; the `ret 8`
means a `void(CStr)` signature. `World_Load` is the only 2006 method of that shape, and the 2004
build may also have had a one-argument `World_Save` next to it. Nothing in either body says which
is which, so both are left out of the CSV. What would settle them: a caller that passes a save
name, or the 2004 `WServer.h`.

## What is still unresolved

- **The `CWorld_PhysState` prefix, 96 slots (22 observed).** As above: the 2004 body set is
  larger than the 2006 label set and the order is not projectable. The blocks to attack next are
  `+0x030..+0x08C` (the physics tree and selection helpers) and `+0x0C8..+0x1C8` (object
  movement, mediums and selection), where the 2006 `WPhysState_*.cpp` bodies can be matched one by
  one the way the server `.cpp` bodies were matched here.
- **`+0x254..+0x26C` (7 slots, 3 observed).** These sit between `World_LoadObjects` and
  `Net_PutMsg` and include a 767-line body with `__GAMECONTROL__` and the base `Client_Connect`
  family. The bodies are client-mirror construction but which of `Client_Connect`,
  `Client_ConnectLocal`, `Client_GetPlayer`, `Client_SetPlayer`, `Client_GetPing`,
  `Client_GetCount` and `Client_ClientsToWaitFor` each one is cannot be read off the body without
  the `CWServer_ClientInfo` field map. What would settle them: a caller of `Client_Connect` with
  its argument logged, or the `CWServer_ClientInfo` declaration walked field by field.
- **`+0x2FC..+0x330` and `+0x348..+0x370` (about 12 slots).** The object-creation overloads,
  the message-queue pair and the `NetMsg_Send*`/`Sound_*` run. Arity narrows some of them
  (`+0x304` is a 69-line forwarder to `+0x300`; `+0x36C` takes nine arguments and forwards to
  `0x00212CD0`), but the 2004 signatures have fewer defaulted parameters than 2006, so the arity
  match is not unique.
- **`+0x3B4..+0x3BC`, `+0x3C8..+0x3D4`, `+0x3E4..+0x3F4` (about 10 slots).** `+0x3B4` is a
  843-line three-argument body whose shape fits `Phys_SetPosition`, but its neighbours are not
  physical and the match is not exclusive — left out. `+0x3F4` increments `m_SimulationTick`
  (`+0x2E0`) and adds the tick constant to `m_SimulationTime` (`+0x278`); no declared zero-argument
  method has that body, and `SetGameTick(int)` takes an argument, so it is left out.
- **`+0x3F8`/`+0x3FC` and `+0x424..+0x43C` (8 slots).** Empty stubs and shared thunks
  (`0x003DAE40`, `0x00050610`, `0x0030A530`, `0x001CAB60`, `0x0038DF10`, `0x003695C0`). Naming a
  stub needs its caller; the table alone cannot say whether it is an unimplemented console command
  or an empty `ClearStatistics`.

## Files and checks

- Changed: `tools/function_names/known_world_slots.csv` — 112 rows appended for
  `CWorld_ServerCore`, the existing 129 client rows untouched. Seven columns,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`; no duplicate
  `(class, slot_offset)`; offsets in table order; 89 high and 23 medium.
- Changed: `tools/function_names/known_symbols.csv` — 98 rows appended (314 to 412), seven fields
  each, no duplicate VA or name, every new VA a function start in
  `name_from_profile.load_functions()`. Two candidate VAs were skipped as aliases (the shared
  `Object_Get`/`Object_GetCD` body and the shared `World_SaveExist`/`World_DeleteSave` body), and
  twelve were skipped because an earlier pass had already seeded them.
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_classes.csv`, `coverage.py`, the five dumps and `/tmp/sbengine`.

```
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-server/symbols_diff.json --csv /tmp/efbb-server/symbols_diff.csv
```

The parser still reports **548 pause, 442 move, 449 interact and 818 attack** functions over the
five dumps; the seeded counts rise from 48/16/16/52 to 49/17/19/61. `known_world_slots.csv` parses
as 241 rows of exactly seven fields (129 client, 112 server) and `known_symbols.csv` as 412 rows of
exactly seven fields with no duplicate VA or name. `coverage.py` reports 1,499 of 12,035 vtable
slots labelled (12.46%, up from 1,387), its reconciliation is `OK`, and its disposition ledger
still prints 167 of 2,871 observed because the ledger is a committed snapshot; `coverage.py
--write` was not run.
