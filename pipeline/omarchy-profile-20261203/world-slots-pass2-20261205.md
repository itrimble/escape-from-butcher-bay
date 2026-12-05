# World-core slots, pass 2: the Con_*, Net_* and time blocks, 2026-12-05

Pass 1 left two thirds of `CWorld_ClientCore` unlabelled and named the object/physics span
(+0x294..+0x4B8) and the `Net_*`/`Demo_` run (+0x3A8..+0x4E8) as the two places it could not
finish. This pass re-read every body in those spans and labelled what the bodies pin. It also
closed most of the prefix (+0x020..+0x0C4) and the ten time/player slots in front of
`OnRegistryChange`.

| | |
|---|---|
| `CWorld_ClientCore` slots | 319 |
| labelled | 129 (was 43) |
| — high | 88 |
| — medium | 41 |
| new rows this pass | 86 (62 high, 24 medium) |
| observed slot entries | 139 |
| — labelled | 58 (was 23) |
| — still unlabelled | 81 |
| slots labelled per block | prefix 20 of 128, client 56 of 95, core 53 of 96 |
| `known_symbols.csv` rows appended | 79 |

The two blocks pass 1 despaired of came apart once the **signature shape** was used as the
lever instead of the declaration order. A console wrapper that takes one `CStr` and calls
`Net_PutMsg` is `Con_Say`; a setter that stores its only argument at a fixed member is
`Con_NoDraw` and can be told from `Con_ShowObjPhys` by *which* member it writes. Once eight of
those setters resolved, the `Con_*` block located itself, and the net handlers followed from the
dispatcher that calls them.

## How the three clusters resolved

**The Con_* block, +0x48C..+0x4E8 (24 rows, plus the three helpers at +0x480..+0x488).** The
block ends where pass 1 said it did (`Con_Set`, `Con_OpenGameMenu`, `Con_Name`, `Con_Team` at
+0x4EC..+0x4F8). Reading backwards from there, +0x4AC..+0x4E8 is a run of console commands that
take a single argument each, bar `Con_HeadLightIntensity`'s three floats, and their bodies are
unambiguous:

- four setters store their argument at +0x250, +0x254, +0x258 and +0x25C
  (`Con_NoDraw`, `Con_ShowObjPhys`, `Con_ShowGraphs`, `Con_PhysRender`), which is exactly the
  member order the constructor zeroes and the order the 2006 header declares them in;
- `Con_NetLoad` (+0x4AC) and `Con_NetShowMsg` (+0x4B0) write +0x854 and +0x850, the two
  network-display flags, and `Con_NetRate` (+0x4B4) is the only body in the class holding
  `NET_RATE`, `RATE` and `%d`;
- `Con_TimeScale` (+0x4DC) stores a non-zero float at +0x870, the same field `GetTimeScale`
  returns — two bodies agreeing on one member without either being a getter;
- `Con_RCon_Password` (+0x4E0) assigns the CStr at +0x848 and `Con_RCon` (+0x4E4) builds a
  0x13 message carrying it.

The eight `Con_Cmd*` wrappers at +0x48C..+0x4A8 then fall out by arity: one, two, three and
four arguments twice over, the first four calling slot +0x484 and the second four slot +0x488.
Those two slots are `AddCmd` and `AddCmd_Forced`, and +0x480 is the `GetCmdDeltaTime` all eight
call to build their timestamps.

**The Net_ handlers, +0x424..+0x454 (15 rows).** +0x454 is a 202-line dispatcher: it
calls twelve consecutive slots, +0x424 through +0x450, once each. Each of those twelve bodies
matches one case of the 2006 switch on its own evidence:

| slot | body evidence |
|---|---|
| +0x428 `Net_OnMessage_World` | calls +0x7C, +0x408 and +0x404 (`World_Close`, `World_InitClientExecuteObjects`, `World_Init`), then writes +0x238=1, +0x240=0, +0x28C=0 |
| +0x42C `Net_OnMessage_ResourceID` | requires +0x238==1 and m_spMapData; stores the message's 16-bit id at +0x240 |
| +0x430 `Net_OnMessage_DoPrecache` | `SYSTEM`, `rs_preload_textures`, `"1"`, then +0x204 (`Precache_Init`) and +0x238=2 |
| +0x434 `Net_OnMessage_EnterGame` | +0x238 is 1 or 2 → 3, and two rdtsc time stamps |
| +0x438 `Net_OnMessage_DeltaFrame` | +0x414, then Appends into m_lspFrameIn (+0x808) at +0x820 |
| +0x43C `Net_OnMessage_DeltaRegistry` | +0x37C (`Net_UnpackClientRegUpdate`) then +0x270 (`OnRegistryChange`) |
| +0x440 `Net_OnMessage_Command` | `SYSTEM.CONSOLE` and three console slots inside an SEH frame |
| +0x448 `Net_OnMessage_NullObjNetMsg` | m_spMapData +0x210, a class index, a callback with a null object |
| +0x44C `Net_OnMessage_Pause` | one-byte payload straight into a virtual (`World_Pause`) |
| +0x450 `Net_OnMessage_LocalFrameFraction` | stores the payload at +0x884 |

Two of the twelve were not what pass 1 assumed. The "pause pair that calls `Refresh` through
+0x380" is not a pause pair at all: +0x4BC and +0x4C0 build a 0x1A message with the channel
word set to 0 and to 1 and call +0x380, which makes them `Con_Say` and `Con_SayTeam` and makes
+0x380 `Net_PutMsg`. And the handler at +0x450 writes m_LocalFrameFraction, so this build has
`Net_OnMessage_LocalFrameFraction` and no compiled `Net_OnMessage_SingleStep`.

**The time and player group, +0x248..+0x26C (10 rows).** Nine of the ten are one-liners on
members the 2004 build kept from the commented-out 2006 block, and the tenth is arithmetic that
names two of its neighbours:

- +0x254 returns the float at `0x518FE8` and touches no field. The 2006 `GetGameTickTime` is
  `return (1.0f / 20.0f)`;
- +0x250 divides that constant by +0x870, and +0x24C returns +0x870: `GetGameTickRealTime` and
  `GetTimeScale` over one member;
- +0x260 multiplies +0x258's result by the same constant: `GetInterpolateTime`;
- +0x258 is `if (m_RecMode != 2 && GetClientMode() & 0x80) return [this+0x884]; else return
  [this+0x880];` — the exact body of the commented-out `GetRenderTickFrac`, with
  `WCLIENT_MODE_LOCAL` as the 0x80 bit, which also fixes +0x880/+0x884 as the two fractions;
- +0x268 returns `this+0x6E0`, an interior address, and +0x26C returns +0x248, the field
  `OnRegistryChange` fills from the `PLAYEROBJ` key: `Player_GetLocal` and
  `Player_GetLocalObject`.

## The strongest ten identifications

1. **+0x258 `GetRenderTickFrac`.** Two field reads, one bit test and one member compare that
   reproduce the 2006 comment block line for line, including the `m_RecMode != 2` guard.
2. **+0x4B4 `Con_NetRate`.** m_spNetwork (+0xB20) and m_hConnection (+0xB24), the 500..1000000
   range check, `NET_RATE` in the environment and `Net_SetClientVar("RATE", "%d")` through
   +0x38C. Four literals, one function.
3. **+0x430 `Net_OnMessage_DoPrecache`.** `SYSTEM`, the `rs_preload_textures` key, the literal
   `"1"`, `Precache_Init` and `m_ClientState = 2`. No other function reads that key.
4. **+0x2F8 `Sound_Kill`.** Object fetch, two voice handles at pObj+0x19C/+0x1A0 destroyed and
   set to -1, then pObj+0x1A8: `m_hVoice[2]` plus the dialogue voice.
5. **+0x3D4 `Sound_UpdateVolume`.** Five context calls, one per channel handle at
   +0x330..+0x340, each with a volume × m_Sound_VolumeGameMaster product. Five channel handles
   in one body is the whole of `Sound_UpdateVolume`.
6. **+0x4AC/+0x4B0/+0x4B8/+0x4C4/+0x4C8/+0x4D0 `Con_NetLoad`/`Con_NetShowMsg`/`Con_NoDraw`/
   `Con_ShowObjPhys`/`Con_ShowGraphs`/`Con_PhysRender`.** Six stores of one argument each into
   +0x854, +0x850, +0x250, +0x254, +0x258 and +0x25C: the six members those six console
   commands set.
7. **+0x2D8 `Sound_SetGameMasterVolume`.** Compare against +0x354, store only when different,
   call `Sound_UpdateVolume`. The 2006 source is the same three statements.
8. **+0x29C `Object_Get` / +0x298 `Object_GetCD`.** Both bodies are the full base-split object
   fetch with the m_iClass/m_iObject null tests; +0x298 is folded with the phys-state +0x090
   (one address, 0x00226540) and +0x29C is the copy that the client block keeps for itself.
9. **+0x454 `Net_OnProcessMessage`.** Twelve calls, twelve message types, one boolean result.
10. **+0x020 `GetGameTick` / +0x024 `GetGameTime`.** A getter that returns +0x874 and a
    converter that multiplies that same field by `GetGameTickTime` — the tick/time pair the
    `PHYSSTATE_TICKS_TO_TIME` macro at WPhysState.h:43 still calls `CreateFromTicks` with.

## One row that needs correcting, not rewriting

Pass 1 wrote **+0x2CC = `Sound_UpdateVolume`** and quoted WClient_Sound.cpp:56 as the evidence.
Line 56 is inside `Sound_SetSoundContext`, and the body agrees with the line rather than the
name: it null-checks m_spSound, calls `Sound_KillVoices`, loops the five channel handles calling
`Chn_Free` and setting each to -1, assigns the new context and then `Chn_Alloc`s the five
channels. That is `Sound_SetSoundContext`; `Sound_UpdateVolume` is +0x3D4.

The row was left as it stands because this pass was told not to rewrite the first 43, so the CSV
now carries the name `Sound_UpdateVolume` at both +0x2CC and +0x3D4. The replacement is one row:

```
CWorld_ClientCore,+0x2CC,Sound_SetSoundContext,P5/Shared/MOS/Classes/GameWorld/Client/WClient_Core.h,523,high,
  "guards on m_spSound (+0x32C), calls slot +0x2E4 (Sound_KillVoices), frees the five channel handles at +0x330..+0x340 through Chn_Free and sets them to -1, assigns its argument, then Chn_Alloc's the five channels with the WCLIENT_NVOICES counts and reads SND_VOLUMESFX (WClient_Sound.cpp:56) to force a volume refresh"
```

## What is still unresolved

**The prefix, +0x030..+0x1FC (108 slots, 44 of them observed).** The object getters
+0x0A4..+0x0B4 and the time pair +0x020/+0x024 are done, but the rest of `CWorld_PhysState`'s
128-slot block is the same table `CWorld_ServerCore` carries, and its 2004 declaration order does
not project from the 2006 header (the header's `M_Profile`/`SERVER_STATS`/`_DEBUG` conditionals
each add or remove slots, and the block is 16 slots shorter than 2006 declares). Two specific
stalls:

- +0x0B8 has two arguments and the shape of `Object_SetPhysics(_iObj, _PhysState)`, including a
  call that copies the physics state into pObj+8, but `Object_SetPhysics_ObjectFlags` has the
  same arity and copies the state too. Either the two-argument `Object_SetPhysics` or
  `Object_SetPhysics_ObjectFlags` is missing from this build and the surviving slot cannot say
  which it is without watching the store that follows the copy.
- +0x048..+0x070 are eleven slots of 100-1500 lines that walk selections and TArrays
  (`+0x48`, `+0x4C`, `+0x90`, `+0x9C`) and match the `Phys_IntersectWorld`/`Selection_*` run by
  count but not one by one.

What would settle the prefix: the 2004 `WPhysState.h`. Failing that, a breakpoint on
+0x0B8 with the object's `m_PhysState.m_ObjectFlags` watched tells the two overloads apart in
one step, because only the flag setter writes the flags after the copy.

**The client block between +0x2A0 and +0x378 (39 unlabelled slots, 19 of them observed).** +0x2A0
is the objects-only object fetch, which is the body of `Object_GetFirstClientType` — but that
method is declared *after* `ClientObject_Get`, and +0x2A4 is `ClientObject_Get` on its own
evidence. One of the two is not where the header says. The render group (+0x2FC..+0x360) is the
other gap: the bodies are 900-1300 lines and the strings (`MINIFONT2`, `VID_BORDERX`,
`CXR_EngineImpl`) hit `Render` and `Render_GetEngine`, but the arities scatter over four, four,
four and five arguments where 2006 declares five, so the 2004 `Render` signature differs and
position cannot separate `Render`, `Render_World` and `Render_GUI`.

**The core block (43 unlabelled slots, 18 of them observed), chiefly the run from +0x37C to
+0x3D0 and the demo group at +0x458..+0x47C.**
The `Demo_*` group is the largest piece left. The body at +0x3A8 writes m_RecMode (+0x16FC) and
m_RecNumMsg (+0x1700) and holds `DEMO`/`MESSAGESTREAM`, which is `Demo_Start`'s shape, but it
takes two arguments where 2006 declares one; +0x3B4 holds `CLIENTOBJECTS` and is the most likely
`Demo_ReadInitialState`, and the three `CLIENTOBJECTS` bodies at +0x464/+0x468/+0x3B4 cannot be
ordered from their strings alone.

What would settle the demo block: a run that records a demo and breaks on the `DEMO` file entry,
which selects `Demo_Start` from the call stack in one hit.

## Files and checks

- Changed: `tools/function_names/world_slots.py` — 86 new entries in `SLOTS`, 79 in
  `SYMBOLS_NEW`, 21 new member-offset rows in `MEMBERS`, and the `WClient_*.cpp` source paths
  written as literals in `SLOTS` so the module gains no new exported names.
- Changed: `tools/function_names/known_world_slots.csv` — 129 rows, the first 43 unchanged and
  still in offset order. `class,slot_offset,method,source_file,source_line,confidence,evidence`;
  no duplicate `(class, slot_offset)`; 88 high and 41 medium.
- Changed: `tools/function_names/known_symbols.csv` — 79 rows appended (235 to 314), seven
  fields each, no duplicate VA or name, every VA a real function entry in
  `name_from_profile.load_functions()`. Four candidate VAs were already seeded and were skipped:
  0x00226500, 0x00226540, 0x0018E970 (the object group, seeded by an earlier pass) and
  0x003EB340, the shared `Error` raiser the two `Object_Set*` stubs use.
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
  `known_classes.csv`, `coverage.py`, the five dumps and `/tmp/sbengine`.

`scripts/gen_repo_map.py --check` reports `REPO_MAP.md` stale after this pass, and the diff is
the line-count statistic only: `tools/function_names/world_slots.py` grew by 367 lines and the
exported-symbol total is unchanged at 7,073. `REPO_MAP.md` was on this pass's do-not-edit list,
so the regeneration is left for whoever owns the next commit.

```
python3 tools/function_names/world_slots.py --write
python3 tools/function_names/world_slots.py --write-symbols
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-world2/symbols_diff.json --csv /tmp/efbb-world2/symbols_diff.csv
```

The parser still reports **548 pause, 442 move, 449 interact and 818 attack** functions over the
five dumps; the seeded counts rise from 41/12/9/37 to 48/16/16/52. `known_world_slots.csv` parses
as 129 rows of exactly seven fields, `known_symbols.csv` as 314 rows of exactly seven fields.

`coverage.py` counts 1,387 of 12,035 vtable slots labelled (11.52%, up from 1,301). Its
disposition ledger still prints 134 named of 2,871 observed because the ledger is a committed
snapshot: a fresh count against the same dumps gives **167**, the 33 additional names being
observed slot entries this pass labelled. Regenerating the ledger with `coverage.py --write` is
the next pass's call, not this one's.
