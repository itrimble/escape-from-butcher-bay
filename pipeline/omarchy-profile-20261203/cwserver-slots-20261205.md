# CWServer_Mod slots from the bodies, 2026-12-05

The client twin's table splits cleanly and this one does too, but not at the same offsets:
`CWServer_Mod`'s dispatch table is 277 slots, the base chain fills `+0x000..+0x42C`, and the
class's own virtuals are the nine at `+0x430..+0x450`. This pass labels 141 of the 277 - 40
established from the body, 101 carried across from `known_world_slots.csv` because the table
holds the identical function - and it settles the save block the server-core pass had to leave
medium or unresolved (`World_Save`, `World_Load`, `World_SaveExist`, `World_DeleteSave`,
`World_Close`), the whole `sv_*` console block, and the class's own animation block.

| | |
|---|---|
| CWServer_Mod table slots | 277 |
| rows in the new table | 141 |
| — established from the body | 40 (34 high, 6 medium) |
| — inherited, address-identical to the core row | 101 |
| server-block slots labelled | 100 of 140 |
| prefix slots labelled | 32 of 128 |
| own slots labelled | 9 of 9 |
| observed slot entries | 99 |
| — carrying a row now | 50 (41 already, 9 new from the body) |
| — observed and still unlabelled | 47 |
| `known_symbols.csv` rows appended | 33 (412 to 445) |

One correction to the brief before anything else: it says 90 of the class's slot entries were
observed and remain unnamed. The committed tables do not support that number. 99 of the 277
slots hold a VA that appears in the five dumps, and before this pass 52 of those had no symbol;
after it, 47. The rest of the 90 are either slots the dumps never reached (the eleven `sv_*`
commands are console-only, and the nine appended slots were never entered) or slots that already
carried a name. I have quoted the measured figures in the table above.

## What the table is

The constructor `0x0018EC70` installs `0x00503C90` on the object and nothing else, so this is a
single-inheritance chain with no secondary subobjects - unlike the client, which installs three
tables. The 2006 header gives the chain: `CWServer_Mod : CWorld_ServerCore : CWorld_Server :
CWorld_PhysState`, with `CConsoleClient` above `CWorld_PhysState`.

The base class has its own table at `0x0050EE70`, found by the slot-0 rule (its slot 0,
`0x00210E10`, returns descriptor `0x00546BEC`, which is `CWorld_ServerCore`). It is 272 slots,
and it agrees with this table in every one of its first 268 entries except the eight that are
`CWServer_Mod`'s own overrides:

| slot | core table | this table | what it is |
|---|---|---|---|
| `+0x000` | `0x00210E10` | `0x0018EC60` | descriptor getter, returns `0x005462C8` |
| `+0x008` | `0x00210FB0` | `0x0018ECE0` | deleting destructor |
| `+0x210` | `0x0021B130` | `0x0018F1C0` | `World_Change` |
| `+0x248` | `0x001B3540` | `0x0018EFC0` | `World_Save` (core: empty CStr stub) |
| `+0x24C` | `0x001B3540` | `0x0018F030` | `World_Load` (core: the same stub) |
| `+0x250` | `0x00210B70` | `0x0018EE70` | `World_SaveExist` (core: `return false`) |
| `+0x3A8` | `0x0021D1F0` | `0x0018F170` | `World_Close` |
| `+0x3B0` | `0x00210B70` | `0x0018EDC0` | `World_DeleteSave` (core: the same `return false`) |

Everything below `+0x430` that this table has and the core does not override is inherited, which
is why 101 rows could be carried across on address identity rather than re-derived: the same VA
means the same function, so the core row's body argument holds unchanged. Past `+0x42C` the two
tables part company: this one holds nine functions from this class's translation unit, the core
one holds four short library bodies at `+0x430..+0x43C` and stops. Both facts are in the table
above and the caveat below; the nine are this class's own either way.

## The member check

Four layout facts were validated in this class's bodies before any row was written:

- **`CMTime` is an 8-byte double.** `SimulateOnTickUp` (`0x0021A2D0`) advances `+0x278` with
  `fld qword` / `fadd qword [0x519440]` / `fstp qword`, and `World_Load`'s message path copies
  the same 8 bytes. `+0x278` is `m_SimulationTime`.
- **`CStr` is a pointer-sized handle.** `Con_svgame` (`0x00210690`) passes one stack word and the
  member address `+0x234` to the CStr assign helper `0x002F1640`; `Con_svsay` (`0x002105E0`)
  forwards one word to `Net_ConOut`. Two strings' worth of argument is two words, not four.
- **`TArray` is vptr + `m_pData` at `+0x04`, with length at `[m_pData+4]` and the list at
  `[m_pData+0x18]`.** `AddEvaledRPGTemplate` (`0x0018F3F0`) does exactly that on `+0x310`
  (`m_lspEvalRPGTemplates`), `RegisterAnimGraph2` (`0x0018F4E0`) on `+0x320` (`m_liAnimGraph2`),
  `GetItemAnimTypesNeeded` (`0x0018F9A0`) returns `lea eax,[ecx+0x328]`
  (`m_lItemAnimTypesNeeded`), and `LoadAnimations` walks `m_AnimCollector`'s container array at
  `+0x318` with a 0x1C-byte stride.
- **`CFStr`'s 252-byte inline buffer does not appear.** This class has no `CFStr` member; the
  only string it stores by value is the `CStr` at `+0x234`. The check that mattered instead was
  the directory of its own members: `+0x310` is the first offset no base-class body touches (the
  base's highest confirmed member is the spawn-prefix `TArray` at `+0x300`), and every one of the
  nine appended slots reads or writes `+0x310..+0x338`.

The own-member map that came out of the bodies, in order:
`+0x310 m_lspEvalRPGTemplates`, `+0x318 m_AnimCollector`, `+0x320 m_liAnimGraph2`,
`+0x328 m_lItemAnimTypesNeeded`, `+0x330 m_ItemAnimTypes`, `+0x334 m_ExtraAnimSetTypes`,
`+0x338 m_GameState`.

## The boundaries

| region | slots | how it was fixed |
|---|---|---|
| MRTC prefix | `+0x000..+0x010` | descriptor `0x005462C8`, the null write `0x00015560`, the deleting destructor, the name getter, the delete thunk |
| `CConsoleClient` | `+0x014` | `Register`, the only body with thirteen `RegFunction` calls, and the same VA the core table holds |
| `CWorld_PhysState` | `+0x018..+0x1FC` | not attacked this pass; see what is not settled |
| `CWorld_Server` / `CWorld_ServerCore` | `+0x200..+0x42C` | `Create` at `+0x200` is the first slot of the `CWorld_Server` declaration block (pure there, implemented in the core); the split between the two classes cannot be computed and is not claimed |
| `CWServer_Mod` | `+0x430..+0x450` | the nine slots whose bodies touch the class's own members `+0x310..+0x338`. Six of the fifteen virtuals the 2006 header declares here are overrides of base slots (`+0x210`, `+0x248`, `+0x24C`, `+0x250`, `+0x3A8`, `+0x3B0`); of the rest, `AddAnimTypeItem`, `World_TranslateSpawnFlags` and `World_GetCurrSpawnFlagsStr` have no body in this build, and the slots hold `AddItem`/`AddExtraAnimSet`/`GetItemAnimTypes`, which 2006 carries commented out (see the caveat below) |

## The `sv_*` block, `+0x404..+0x42C`

This is the result that makes the tail readable. `Register` (`0x002108C0`) binds thirteen commands
in order: `sv_info<i_expr>`, `sv_say <str_expr>`, `sv_vars`, `sv_clvars<i_expr>`,
`sv_game<str_expr>`, `sv_restart`, `sv_clientvar<i_expr>,<str_expr>,<str_expr>`,
`sv_set<str_expr>,<str_expr>`, `sv_physrender<i_expr>`, `sv_perfgraph<i_expr>`,
`sv_objdestroy<i_expr>`, `sv_clearstats`, `sv_dumpstats`.

Eleven slots follow `+0x404`, and their arities are 1, 1, 0, 1, 1, 0, 3, 2, 1, 1, 0 - the first
eleven of those thirteen in order, exactly. The bodies then confirm ten of them outright and the
first by position:

- `+0x404` is the one positional match: 2006 `Con_svinfo`'s `_Info == 1` client loop, without the
  per-client print, which is why it is medium and the rest are high.
- `+0x408` forwards to `Net_ConOut` (`+0x2A0`): `Con_svsay` is one line in 2006.
- `+0x40C` and `+0x410` are the two registry leaf walks, through `Registry_GetServer` (`+0x2B8`)
  and `Registry_GetClientVar` (`+0x2C4`); `+0x410` reads `m_iRConClient` at `+0x250` and ignores
  its argument, which is what the 2006 `Con_svclvars` does.
- `+0x41C` calls `Net_SetClientVar` (`+0x2A4`) then `Message_SendToTarget` (`+0x33C`), and is the
  only `Con_sv*` with three arguments.
- `+0x420` calls `Registry_GetServer` then `SetValue` (`+0x124`) then `OnRegistryChanged`
  (`+0x204`).
- `+0x418` compares `m_WorldName` (`+0x21C`) against the empty string and calls `World_Change`
  (`+0x210`) with it.
- `+0x424` is a single store into `+0x2D0`.
- `+0x428` is the empty 16-byte stub `0x00050610` - precisely the body 2006 produces when
  `DEF_DISABLE_PERFGRAPH` is set, and `Render` at `+0x38C` has its perfgraph arm compiled out
  too, so the two facts corroborate each other.
- `+0x42C` is a bare virtual tail jump to `+0x30C`, and 2006 `Con_svobjdestroy` is one line:
  `Object_Destroy(_iObj)`. That is the one inference in the block: `+0x30C` is `Object_Destroy`,
  which is why that row is medium.

Eleven slots against thirteen registrations: `Con_svcharacterpush` has no slot and is absent from
the image, and `sv_clearstats`/`sv_dumpstats` bind `ClearStatistics` and `DumpStatistics`, whose
only candidates in the block are the two empty `0x003DAE40` slots at `+0x3F8`/`+0x3FC`. A stub is
not a proof, so neither is labelled.

## The nine appended slots, `+0x430..+0x450`

| slot | function | method | conf |
|---|---|---|---|
| `+0x430` | `0x0018F2C0` | `GetEvaledRPGTemplate` | high |
| `+0x434` | `0x0018F3F0` | `AddEvaledRPGTemplate` | high |
| `+0x438` | `0x0018F470` | `AddAnimContainerEntry` | medium |
| `+0x43C` | `0x0018F4E0` | `RegisterAnimGraph2` | high |
| `+0x440` | `0x0018F550` | `LoadAnimations` | high |
| `+0x444` | `0x0018F880` | `AddItem` | medium |
| `+0x448` | `0x0018F910` | `AddExtraAnimSet` | medium |
| `+0x44C` | `0x0018F9A0` | `GetItemAnimTypesNeeded` | high |
| `+0x450` | `0x0018F9B0` | `GetItemAnimTypes` | medium |

`AddAnimTypeItem`, which the 2006 header declares between `LoadAnimations` and
`GetItemAnimTypesNeeded`, has no slot; the two slots that would hold it are the mask-testing
adders instead, which is why it and not one of them is the one missing. Several other 2006 methods
have no body this pass could match anywhere in the table, and each one's distinguishing literal
is absent from the image, which is why they were not matched rather than merely unnamed:
`World_TranslateSpawnFlags` (its flag table contains `commentary`), `World_GetCurrSpawnFlagsStr`,
`Con_svcharacterpush`, and the mod console commands `mp_getgamemode`, `sv_dialogueinfo`,
`sv_executetestrun` and `sv_glasswire`.

**One caveat, stated rather than smoothed over.** The core class's own table does not stop at
`+0x42C`; it carries four more entries at `+0x430..+0x43C` (`0x0030A530` a helper call,
`0x001CAB60` a refcount release, `0x0038DF10` a 12-byte copy, `0x003695C0` a getter that returns
the literal `Unknown type`). Those bodies do not have the arities of the four methods
that sit at the same offsets in this table, so either the 2004 base class declares four virtuals
of its own that these are the defaults for, or the core table's last four entries are not core
virtuals at all. That question does not change any row here - the nine bodies are what they are -
but the claim "`CWServer_Mod` appends exactly nine" rests on the own-member evidence above, not
on the core table's slot count. What would settle it: a caller of `GetEvaledRPGTemplate` through
a `CWorld_ServerCore*`, or the 2004 `WServer_Core.h`.

## The ten strongest rows

1. **`+0x404..+0x42C`.** The arity run 1,1,0,1,1,0,3,2,1,1,0 against the thirteen strings
   `Register` pushes in order, then ten body confirmations and one positional match. Two signals
   that could have disagreed, and they agree slot for slot; the marginal one is `+0x404`, which
   keeps 2006's client loop but not its print, so it is medium.
2. **`+0x24C` `World_Load`.** `++m_Loading` at `+0x2DC`, the CStr copy, the loader `0x001CC100`
   on `m_GameState` (`+0x338`) - it reads `SAVEINFO`, `PLAYERS`, `PRECACHEINFO` - then a 0x18-byte
   `CWObject_Message` into `Message_SendToObject` and `--m_Loading`. It is the only save-block
   method that touches `m_Loading`, which is what makes the pair readable at all.
3. **`+0x248` `World_Save`.** The core table holds the empty CStr stub here and at `+0x24C`, which
   the server-core pass could not separate. The override separates them: this body calls the
   delta-game-state saver `0x001CBAA0`, the one whose records include `Checkpoint`.
4. **`+0x250` `World_SaveExist`.** Reads `GAMECONTEXT` from the registry and walks the save-file
   array at `+0x190` comparing names case-insensitively; the 2006 loop, character for character.
5. **`+0x34C` `NetMsg_SendToObject`.** `WPACKET_OBJNETMSG`, `AddInt8(type)`, `AddInt16(object)`,
   `AddInt16(class)`, `AddData`, `Net_PutMsgAll` - and `Object_Get` (`+0x2D4`) as the guard. The
   class field comes off the object, so the packet cannot be anything else.
6. **`+0x348` `MessageQueue_Flush`.** A ring buffer drain at `+0x28C`: producer and consumer words
   at `+0x10`/`+0x14`, 0x34-byte records, each handed to `Message_SendToObject` (`+0x334`).
   `MessageQueue_Flush` is that while loop; `MessageQueue_SendToObject` is the Put side and is not
   in this table.
7. **`+0x3F4` `SimulateOnTickUp`.** `m_SimulationTick++` at `+0x2E0`, `m_SimulationTime +=` the
   tick at `+0x278` with qword FP, and a `CPerfGraph*` argument that is never read because
   `SERVER_STATS` is off. The server-core pass saw the body and had no declaration with a
   parameter; it does, and it is this one.
8. **`+0x38C` `Render`.** Context gate, then `m_spCapture` (`+0x2D4`) or `m_spWireContainer`
   (`+0x208`), the inverse-orthogonal matrix, the capture buffer's `Render` (`+0x20`) and the
   wire container's `Render` (`+0x4C`). Both arms of the 2006 body are present.
9. **`+0x430` `GetEvaledRPGTemplate`.** A loop over `m_lspEvalRPGTemplates`, a virtual
   `GetThisName` (`+0x158`) through a hidden CStr return, the case-insensitive compare at
   `0x002ED710` (it folds `A-Z` by subtracting 0x20, visible in the body), and the element
   pointer as the result. No other declared method of this class returns one of those elements.
10. **`+0x440` `LoadAnimations`.** Collector `LoadData` on the map data, then `m_liAnimGraph2`
   through `CMapData::GetResource_AnimGraph2` (`+0x70`) and `ClearAnimSequenceCache` (`+0x4C`),
   then the container triple loop that calls `SetAnimContainerResource` (`+0x10`) with the
   container name and its resource index.

## What is not settled

- **`+0x018..+0x1FC`, `CWorld_PhysState` (54 observed slots, 32 labelled and all of them
  inherited).** Same stall the client pass recorded: the 2004 body set is larger than the 2006
  label set and the order does not project. The observed unnamed ones here are
  `+0x038`, `+0x03C`, `+0x048`, `+0x04C`, `+0x050`, `+0x054`, `+0x058`, `+0x05C`, `+0x064`,
  `+0x070`, `+0x080`, `+0x088`, `+0x08C`, `+0x098`, `+0x0D4`, `+0x0D8`, `+0x0E0`, `+0x0E4`,
  `+0x0EC`, `+0x104`, `+0x114`, `+0x120`, `+0x124`, `+0x128`, `+0x12C`, `+0x130`, `+0x134`,
  `+0x144`, `+0x15C`, `+0x164`, `+0x168`, `+0x170`, `+0x17C`, `+0x180`, `+0x184`, `+0x188`,
  `+0x194`, `+0x1C0`. They are the `WServer_Phys.cpp` translation unit (0x0020xxxx), and the
  bodies are selection and physics walks of 200-2,700 lines. What would settle them: matching
  the 2006 `WPhysState_*.cpp` bodies one by one the way the server `.cpp` bodies were matched
  here, or a caller that treats one result as a `CSelection`/`CPotColSet`.
- **`+0x320` and `+0x324`.** A 305-line body that indexes the per-object arrays at `+0x54` and
  `+0xD0`, walks a template registry at `+0x264`, compares names and either calls `+0x170` or
  appends to both arrays; `+0x324` is the shared 16-byte forwarder `0x002F7550` (169 tables use
  it). Neither has a declaration that fits without the `CWObject` field map. What would settle
  them: the 2004 `CWObject_CoreData` layout, or a caller that logs its arguments.
- **`+0x36C` and `+0x370`.** Nine and seven arguments, both forwarding into `Sound_Play`
  (`0x00212CD0`, which checks `m_bSkipSound` at `+0x240`). The arities match `Sound_On` and
  `Sound_At` exactly - but they also match in the reverse order to the 2006 declaration, and
  `+0x368` next to them takes four arguments, which no declared sound method has. Order and
  arity disagree, so all three are left out. What would settle them: a caller of `Sound_At` with
  its constant material argument logged.
- **`+0x3B4`, `+0x3B8`, `+0x3BC`, `+0x3C8`.** 843, 225, 16 and 126 lines. `+0x3BC` is the same
  shared forwarder as `+0x324`. `+0x3B8` builds a `WPACKET` (type 0xB) per client from
  `m_lspClientInfo` (`+0x2F8`) and a parallel array at `+0x2F0`, which is what
  `CreateClientUpdate` would look like, but the 2006 signature has three arguments and this body
  has two. `+0x3B4` is three arguments and touches the tick, the client array and the object
  array; it fits `Phys_SetPosition` on shape alone, which is not enough. `+0x3C8` builds an
  identity matrix, fetches the game object, dirties it and sends a 0x20-byte message, then writes
  a Vec3 back to the caller - no declared method in the block does all four.
- **The four core-table tail entries at `+0x430..+0x43C`**, as described above.
- **`+0x438`, `+0x444` and `+0x448` rest partly on fields, not arity.** `+0x438` consumes 16 bytes
  of arguments against the three the 2006 declaration has, and the two adders consume 12 against
  two, which is why those rows are medium. The fields they touch are unambiguous - the collector
  at `+0x318`, the list at `+0x328`, the masks at `+0x330`/`+0x334` - so the method family is not
  in doubt, only which name goes on which of the pair. What would settle the pair: the 2004
  `WServerMod.h`, or a caller that passes a container name to one of them.
- **`+0x450`** is the same kind of medium for a different reason: the getter body is decisive
  (`mov eax,[ecx+0x330]`), but the only declaration that names it is commented out in 2006, so
  the name is inherited from a comment rather than from a live declaration.

## Files

- New: `tools/function_names/cwserver_slots.py`. Parses the CWServer_Mod rows of
  `known_vtables.csv`, reads each body out of `src/recomp/gen`, and prints fields, virtual calls,
  direct calls and string constants (`--summary`, `--only 0x430`); `--write` emits the CSV;
  `--write-symbols` appends the new names. It reuses `cmwnd_slots.py` instead of copying it, and
  generates the inherited rows from `known_world_slots.csv` so they cannot drift silently.
- New: `tools/function_names/known_cwserver_slots.csv`, 141 rows,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`.
- Changed: `tools/function_names/known_symbols.csv`, 33 rows appended (412 to 445), seven fields
  each, no duplicate VA or name, every VA a function start in `name_from_profile.load_functions()`.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_classes.csv`, `coverage.py`, the three existing slot tables, the five dumps and
  `/tmp/sbengine`. No git command was run and nothing was committed. Other naming passes were
  writing in the same tree while this one ran, which is why `AUDIT_DRIFT.md`, `REPO_MAP.md` and the
  client tables carry fresh timestamps that are not from this pass.
- Two follow-ups this pass deliberately did not take. `coverage.py`'s `SLOT_TABLES` is a fixed
  tuple of four paths, so it still reports 1,499 labelled vtable slots and `known_classes.csv`
  still says `CWServer_Mod` has 0 labelled slots; adding the fifth table is a one-line edit to a
  file this pass was told not to touch. And `python3 scripts/gen_repo_map.py --check` now exits 1
  because `cwserver_slots.py` is a new hand-written source file and `REPO_MAP.md` was not
  regenerated here; `python3 scripts/gen_repo_map.py` fixes that in one command.
- The nine shared-stub slots (`0x00015560` at `+0x004`, `0x002EC2A0`/`0x002EC2D0` at
  `+0x00C`/`+0x010`, `0x00050610` at `+0x428`, `0x002F7550` at `+0x324`/`+0x3BC`) carry no new
  symbol because 169 to 472 tables share each of those addresses; the slot table names them, the
  symbol table cannot.

## Checks

```
python3 tools/function_names/cwserver_slots.py --write
python3 tools/function_names/cwserver_slots.py --write-symbols
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-cwserver/symbols_diff.json --csv /tmp/efbb-cwserver/symbols_diff.csv
```

The parser over the five dumps still reports **548 pause, 442 move, 449 interact and 818 attack**
functions, and the seeded counts read 49, 17, 20 and 63. None of the 33 new names sits on a VA the
dumps recorded - the eleven console commands and the nine appended slots are never reached in
these five captures - so this pass does not move those counts. It moves the non-observed set,
which is where this class actually lives: 243 of the 445 symbol rows name functions the dumps
never saw.

`known_cwserver_slots.csv` parses as 141 rows of exactly seven fields, offsets `+0x000`..`+0x450`
in table order and 4-aligned, no duplicate `(class, slot_offset)`, 114 high and 27 medium, no
empty evidence. `known_symbols.csv` parses as 445 rows of seven fields with no duplicate VA and
no duplicate name. `coverage.py` still reconciles (`named + rejected == observed` is 202 + 2669 =
2871) and its four audits pass:

```
== --audit-disposition   disposition audit : PASS
== --audit-classes       class-status audit: PASS
== --audit-parser        parser audit      : PASS
== --audit-csv           csv audit         : PASS
```
