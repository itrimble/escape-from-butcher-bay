# World-core slots from the member layout, 2026-12-05

The CMWnd pass worked because the member layout held while the declaration order did not. This pass
applies the same lever to `CWorld_ClientCore`: read the constructor to get field offsets, validate
them against bodies that can be trusted, then identify a slot only where a body uses a field, string
or call that exactly one declared method fits.

The lever works. The layout reproduces the 2006 declarations field for field and three independent
bodies confirm the key offsets. But the table does **not** follow the 2006 declaration order over
most of its length, and the drift is not a constant shift, so only 43 of the 319 slots can be
labelled without guessing. That is the honest headline: **43 of 319**, 26 high and 17 medium.

| | |
|---|---|
| `CWorld_ClientCore` slots | 319 |
| labelled | 43 |
| high confidence | 26 |
| medium confidence | 17 |
| `CWorld_ServerCore` rows written | 0 (two slots examined, see below) |
| `CWorld_BlockNav_Impl` rows written | 0 |
| dispatch handlers newly named | 0 |

## The member-offset check

`CWorld_ClientCore : CWorld_Client : CWorld_PhysState : CConsoleClient : NScript::CClient :
CReferenceCount : CObj`, plus `CXR_EngineClient` and `CSubSystem` as secondary bases. Under `M_RTM`,
`CObj` is a bare vtable pointer, so the first data member of the chain sits at +0x04.

The constructor at **0x0021F950** is the ground truth. It writes `[this] = 0x0050F8F0` (the class's
own table, the one this CSV describes), then the two secondary-base tables — `0x502FF0` at **+0x214**
(`CXR_EngineClient`) and `0x50F8E0` at **+0x218** (`CSubSystem`) — and then the members. Two
CStr members receive the CStr vtable `0x511238` at **+0x224** and **+0x22C**, which fixes the start
of the core's own members at **+0x220**.

| offset | member | where a 2004 body proves it |
|---|---|---|
| +0x214 | `CXR_EngineClient` vptr | ctor stores 0x502FF0 |
| +0x218 | `CSubSystem` vptr | ctor stores 0x50F8E0 |
| +0x220 | `m_pClientRef` | ctor stores 0 |
| +0x224 / +0x22C | `m_CmdPrefix` / `m_CmdPrefix_Controls` | ctor stores the CStr vtable 0x511238 twice |
| +0x234 | `m_ClientMode` | `GetClientMode` 0x0018EAA0 is `return [this+0x234]`; `GetInteractiveState` 0x00220CD0 tests bit 0x40 (`WCLIENT_MODE_GUI`) on it |
| +0x238 | `m_ClientState` | `GetClientState` 0x0018EA90 is `return [this+0x238]`; `Refresh` 0x0022C1F0 compares it with 3 (`WCLIENT_STATE_INGAME`) |
| +0x244..+0x248 | `m_ClientPlayerNr`, `m_iPlayerObj` | ctor zeroes both; `OnRegistryChange` 0x00220EE0 stores the PLAYEROBJ key at +0x248 |
| +0x24C | `m_iGameObj` | `OnRegistryChange` stores the GAMEOBJ key here; `Game_GetObjectIndex` 0x00220ED0 returns it |
| +0x280 | `m_LastEngineRefresh` (CMTime) | ctor stores the double constant 0x518F90 |
| +0x28C | `m_MaxRecurseDepth` | ctor stores 0; `Create` 0x0021FF80 sets it from `XR_MAXRECURSE` (WClient_Core.cpp:280) |
| +0x2B8 / +0x2EC | `CWObjectUpdateBuffer` pair | two TPtr constructors 0x0022E450, 0x34 bytes apart |
| +0x328..+0x338 | `m_hChannels[5]` | ctor zeroes five dwords, `WCLIENT_NUMCHANNELS` is 5 |
| +0x340..+0x350 | five consecutive float members, zeroed by the ctor | ctor stores five floats in a row; `Sound_SetVolume` (+0x2D4) writes the last three (+0x348/+0x34C/+0x350) |
| +0x360 | `m_Util2D` | ctor runs 0x001A09E0 on it |
| +0x850 | `m_bNetShowMsg` | `OnRegistryChange` stores the CL_SHOWMSG key here |
| +0x16FC | `m_RecMode` | `GetRecMode` 0x0018EA80 is `return [this+0x16FC]` |

Object size is at least 0x1700 bytes: the demo block's members (`m_RecFile`, `m_RecStream`) sit past
+0x16FC, and the class is dominated by the base classes' arrays (`m_lspObjects`,
`m_lspClientObjects`, `CWC_Player m_LocalPlayer`, `m_Util2D`).

Three confirmations are independent of each other and of the declaration order:

1. `Game_GetObjectIndex` returns +0x24C, and `OnRegistryChange` writes the key literally named
   `GAMEOBJ` into +0x24C.
2. `GetClientState` returns +0x238, and `Refresh` compares +0x238 with 3, the value
   `WCLIENT_STATE_INGAME` has in the same header.
3. `GetClientMode` returns +0x234, and `GetInteractiveState` tests `WCLIENT_MODE_GUI` (0x40) on it.

Where the 2004 layout differs from 2006: the `CClient` block is shorter — console registration stands
at +0x014 and `IsServer`/`IsClient` at +0x028/+0x02C, so `RegisterToParser` and the two `UnRegister`
overloads are not four separate slots here — and the `CWorld_PhysState` block is 16 slots shorter
than the 2006 declarations project. The 2006 `Debug_Render*` family (15 wrappers) is the largest
group with no counterpart: the only body in the table that resolves
`GAMECONTEXT.CLIENT.WIRECONTAINER` is +0x3A4, and nothing after it builds the wire-render calls those
wrappers make.

## What the table looks like

The 319 rows are one table, confirmed by reading the image: 319 dwords at 0x0050F8F0, the last one
0x0021EC60 (`Con_Team`), then padding. Three structural facts fall out of comparing the four
world-core tables row by row:

- **+0x000..+0x02C is the base prefix.** Rows 0-4 are the `CObj`/`CReferenceCount` quartet plus the
  destructor; +0x014 is `Register`; +0x018/+0x01C are the `CConsoleClient` pair; +0x028/+0x02C are
  `IsServer`/`IsClient`, and the client and server tables hold those two addresses **swapped**. That
  swap is the strongest single piece of evidence in this pass.
- **+0x030..+0x1FC is the `CWorld_PhysState` block.** 116 slots. 99 of them hold the same address in
  the client table and `CWorld_ServerCore`, and the 17 that differ are the pure virtuals each concrete
  class must implement. The block is 16 slots shorter than the 2006 header projects.
- **+0x200..+0x378 is `CWorld_Client`'s block and +0x37C..+0x4F8 is `CWorld_ClientCore`'s own.** The
  first client slot is `Create` (string evidence below); the last four are `Con_Set`,
  `Con_OpenGameMenu`, `Con_Name`, `Con_Team`. The 96-slot core block is the same 96 the 2006 header
  declares for the class's own new virtuals once `EngineClient_EnumerateView` and
  `EngineClient_Refresh` are excluded: those two belong to the `CXR_EngineClient` secondary base, and
  the constructor installs its table (0x502FF0) at +0x214. Its slot 0, 0x0022A020, is a 522-line
  three-argument function that walks the engine's view list, and it appears nowhere in the primary
  table.

Inside `CWorld_Client`, the declaration order holds from `Create` at +0x200 to `GetClientInfo` at
+0x230 without a break (that is a run of 13 methods into 13 slots), holds again through the registry
block (+0x274..+0x290), and then breaks. The `Sound_*` group that the header puts after the object
group is nowhere near where the count projects, and at least one body in the object group is an
`Error` stub (`+0x2C0`, 0x003EB340) that fits `Object_SetBox`, the one method the header marks
`// N/A`. The object/physics span +0x294..+0x4B8 therefore cannot be walked by position, and it is
left out of the CSV.

## The strongest identifications

1. **+0x028 `IsServer` / +0x02C `IsClient`.** The client table holds 0x00050600 (`xor al,al; ret`,
   false) at +0x028 and 0x00048490 (`mov al,1; ret`, true) at +0x02C; `CWorld_ServerCore` holds the
   same two addresses the other way round. Nothing else in the phys-state chain returns a constant.
2. **+0x270 `OnRegistryChange`.** Reads the three game-registry keys `CL_SHOWMSG`, `PLAYEROBJ` and
   `GAMEOBJ` and stores them at +0x850, +0x248 and +0x24C — the three fields those keys name.
3. **+0x240 `GetInteractiveState`.** Calls slot +0x220 and tests `WCLIENT_MODE_GUI`, calls slot +0x224
   and compares with 3 (`WCLIENT_STATE_INGAME`), then calls slot +0xA0 (`Game_GetObjectIndex`) and
   requires a positive index. Three different named slots, three different named constants.
4. **+0x278 +0x28C and +0x27C +0x290.** `Registry_Get` and `Registry_GetNonConst` compile to one
   function (both slots hold 0x00220F80); so do `Registry_GetRoot` and `Registry_GetRootNonConst`
   (0x00211F10). The two pairs are exactly five slots apart, which is the number of declarations
   between them, and the four getters between them fill +0x280..+0x288 in declared order.
5. **+0x200 `Create`, +0x204 `Precache_Init`, +0x4F0 `Con_OpenGameMenu`.** Each carries string
   constants that the 2006 sources place in exactly one function: `XR_MAXRECURSE` at
   WClient_Core.cpp:280 inside `Create`, `SYSTEM.TEXTURECONTEXT` at WClient_Precache.cpp:41 inside
   `Precache_Init`, `GAMEMENU` and the `cg_cubeseq`/`cg_rootmenu` literals inside `Con_OpenGameMenu`.
6. **+0x4F4 `Con_Name` / +0x4F8 `Con_Team` / +0x4EC `Con_Set`.** Each builds a CStr (`"NAME"`,
   `"TEAM"`, or its two arguments) and calls slot +0x38C with it, which is `Net_SetClientVar`'s
   signature and is what the `Con_*` setters do.
7. **+0x2CC `Sound_UpdateVolume` / +0x2D4 `Sound_SetVolume`.** +0x2CC reads the `SND_VOLUMESFX`
   key — the one string WClient_Sound.cpp:56 reads inside `Sound_UpdateVolume` — and passes the
   values it read to +0x2D4, which compares three floats against three consecutive members,
   stores only the ones that changed, and notifies. Two bodies that call and are called in the
   declared direction.

## Everything unresolved

**The object/physics span, +0x294..+0x4B8 (137 slots).** The bodies are all there and readable — they
touch +0xB10/+0xB18 (the client-object arrays), +0xAC8..+0xAD4 and the sound volume block — but the
2006 declaration order does not project onto them: the header puts 16 object methods and 27 sound
methods in that span and the bodies show a different count. Two specific misfits:

- the sound block begins at +0x2CC (see +0x2CC/+0x2D4 above), one or two slots away from where the
  object group's declared length puts it, so one of the object methods between +0x294 and +0x2C8 is
  missing from this build and every name in that run is uncertain even though its neighbours are
  pinned;
- `Sound_SetVolume` writes the *last three* of the five consecutive floats at +0x340..+0x350, not the
  first three, which is why the row is medium and not high: either the 2004 build carries only
  ambient/sfx/voice and the two floats at +0x340/+0x344 belong to something else, or it carries all
  five and this slot sets a different trio;
- **+0x0A0 is `Game_GetObjectIndex`** and **+0x090 is `Object_GetCD`**, so the phys block's object
  accessors are pinned, but the client block repeats them at +0x294..+0x2A8 with folded bodies
  (0x00226540 appears at both +0x090 and +0x298), which means position alone cannot say which of
  `Object_Get`/`Object_GetCD` sits at +0x298.

What would settle it: a 2004-era `WClient.h`/`WClient_Core.h` (the 2006 headers have been edited in
the object and sound declarations), or a debugger breakpoint on 0x0022C130 with its three arguments
logged. The pair dumps do contain the call — `0x0022C0D5` inside a neighbouring slot and
`0x000292DA` both reach 0x0022C130 — so the volume fields can be read off a live run without
recompiling, and a resolved `Sound_SetVolume` would then fix the whole 27-slot sound run by count.

**The `Net_*` and `Demo_*` run, +0x3A8..+0x4E8 (81 slots).** Several bodies are unambiguously net
handlers (`SYSTEM`/`NET_RATE`/`RATE`; a pause pair that calls `Refresh` through +0x380) but the 2004
build has fewer `Net_OnMessage_*` entries than 2006 declares, and I could not count how many without
naming the slots in between, so nothing in this run was written.

**+0x018 / +0x01C (medium).** `AddToConsole`/`RemoveFromConsole` are the only two declared
`CConsoleClient` methods and the only two slots in the region, and both cores install the same
address, but the two bodies differ only in their tails; the assignment rests on declaration order.

## The dispatch handlers

**No handler was named.** The reason is specific and worth recording.

Pass 4 pinned the unresolved handlers' receivers as world cores and left them because the *slots*
they dispatch on were unnamed. This pass names 43 slots and now explains one of those slots — the
client's `+0x2D4` is `Sound_SetVolume` — but the handlers run on the **server** core, whose index
space past +0x1FC is a different table. That turned out to matter: the client's +0x2D4 is a
three-float sound setter and the server's +0x2D4 is an object fetch, so pass 3's "these slots exist
only on the four world cores" pinned the receiver class and misled about the method.

What the server's two most-used slots do, read off their bodies:

- `CWorld_ServerCore +0x2D4` (0x00215990) is a bounds-checked object fetch: null-check
  `[this+0x258]`, range-check the index against `[[this+0x258]+4]`, then index `[[this+0x258]+0x18]`
  — the `TArray` accessor shape, returning NULL for an out-of-range index. `0x00161300` calls it with
  the object index in `edx` and then tests `WORD[obj+0x24] & 0x802`, which is the phys-model flag
  pair.
- `CWorld_ServerCore +0x334` (0x002128E0) is that same fetch followed by a two-argument forward to
  the object's own slot +0x60 — the shape of `Phys_Message_SendToObject(msg, iObj)`.

That translates the *dispatch* in `0x0008DF30` and `0x00161300` ("fetch object N, check its physics
flags, send it something") but not the handler's own operation, and the brief's bar is the operation.
Naming these two server slots is what a fifth pass should do first: with them, and the receiver
class of the acting object (`CWO_Character_ClientData`, still unmapped), four of the six remaining
handlers become nameable.

## Files and checks

- New: `tools/function_names/world_slots.py`. Generalises `cmwnd_slots.py`: `--class` picks the
  table out of `known_vtables.csv`, `--summary` prints the fields, virtual calls, direct calls and
  string constants of each body, `--ref` matches those strings against the 2006 `.cpp` tree and
  brackets the method, `--members` prints the member-offset table above, `--write` emits the CSV,
  `--write-symbols` appends the new names. Standard library only; reads the XBE for string constants;
  edits nothing but its own CSV and `known_symbols.csv`.
- New: `tools/function_names/known_world_slots.csv`, 43 rows,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`.
- Changed: `tools/function_names/known_symbols.csv`, 17 rows appended (120 to 137), seven fields each,
  no duplicate VAs or names, all at their own function start.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_source_slots.csv`, `known_cmwnd_slots.csv`, `cmwnd_slots.py`, `known_fields.csv`, and the
  2006 tree at /tmp/sbengine.

```
python3 tools/function_names/world_slots.py --write
python3 tools/function_names/world_slots.py --write-symbols
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-world/symbols_diff.json --csv /tmp/efbb-world/symbols_diff.csv
```

The parser still reports **548 pause, 442 move, 449 interact and 818 attack** functions over the five
dumps; the seeded counts rise to 41, 12, 9 and 37. `known_world_slots.csv` parses as 43 rows of
exactly seven fields with no duplicate `(class, slot_offset)` — 26 high, 17 medium.
`known_symbols.csv` parses as 137 rows of seven fields with no duplicate VA or name.

## What this changes for the next pass

1. The `CWorld_PhysState` block is 116 slots at +0x030..+0x1FC and is **shared byte for byte** with
   `CWorld_ServerCore` except where a class overrides. A pass that names those 116 once names them
   for both cores, and most of the remaining 278 client rows are `CWorld_Client`'s block, which is
   only 95 slots.
2. The server's index space past +0x1FC is independent of the client's: `+0x2D4` is a three-float
   sound setter on the client and an object fetch on the server. Pass 3's "these slots exist only on
   the four world cores, so the receiver is a world core" was right about the receiver and wrong
   about the method — the four classes share the *index*, not the method.
3. `CWorld_BlockNav_Impl` (47 slots) was not attempted. Its two named slots from pass 3 (+0x4C cell
   walk, +0x60 world position to cell) show the class is small enough to finish in one pass.
