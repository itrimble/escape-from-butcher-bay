# The AI action tables, pass 2, 2026-12-05

The previous pass put 4 of the 43 action tables on classes and named 9 functions. This pass finishes
the map: all 43 tables are tied to a class, and 8 more slot functions are named from bodies that
agree with those classes.

The decisive find is in the retail image, not in the reference tree: `CAI_Action::ms_lStrID` is
present at `0x0053A658`, a 44-pointer array (`INVALID` plus 43 actions). `StrToType` at `0x000D1E..`
passes that exact address to the string translator and then bounds-checks the result against
`0x2C`, which is exactly the 44-entry `NUM_ACTIONS` of the shipped build. So the array order is the
action enum, and CreateAction's jump table is indexed by that enum. With the table fixed, the classes
named below come from the binary's own action list, not from a similarity score; the 2006 tree is
used as the second fact, to check constructor constants and override bodies.

## The 43-row table map

`entry` is the index in the CreateAction jump table at `0x000D1DDC`; `m_Type` is the byte the case
stores at `+0x08`. **42 of the 43 cases store their own entry number.** The single exception is
entry 18, which stores 19 (see the anomaly below); that exception is the reason the map was worth
checking byte by byte.

| entry | table | size | ctor | m_Type | class |
|---|---|---|---|---|---|
| 1 | 0x4fbfb0 | 44 | 0xd83f0 | 0x01 | `CAI_Action_IdleCall` |
| 2 | 0x4fbb78 | 3C | 0xd8c20 | 0x02 | `CAI_Action_Idle` |
| 3 | 0x4fb750 | 64 | 0xd93b0 | 0x03 | `CAI_Action_CheckDead` |
| 4 | 0x4fc150 | 44 | 0xda560 | 0x04 | `CAI_Action_Follow` |
| 5 | 0x4fb900 | 4C | 0xdbb70 | 0x05 | `CAI_Action_Hold` |
| 6 | 0x4fb680 | 54 | 0xdaf60 | 0x06 | `CAI_Action_Restrict` |
| 7 | 0x4fb7b8 | 40 | 0xdcca0 | 0x07 | `CAI_Action_PatrolPath` |
| 8 | 0x4fb468 | 5C | 0xdd9d0 | 0x08 | `CAI_Action_Roam` |
| 9 | 0x4fbd18 | 6C | 0xdedc0 | 0x09 | `CAI_Action_RunBehaviour` |
| 10 | 0x4fb970 | 5C | 0xdfd10 | 0x0A | `CAI_Action_SatisfyNeed` |
| 11 | 0x4fc1b8 | 2C | inlined | 0x0B | `CAI_Action_Look` |
| 12 | 0x4fbdf0 | 50 | 0xe0df0 | 0x0C | `CAI_Action_Scan` |
| 13 | 0x4fba40 | 4C | 0xe1730 | 0x0D | `CAI_Action_Observe` |
| 14 | 0x4fb4d0 | 110 | 0xe21f0 | 0x0E | `CAI_Action_Investigate` |
| 15 | 0x4fb618 | 78 | 0xe3a20 | 0x0F | `CAI_Action_InvestigateDeath` |
| 16 | 0x4fb5a0 | A0 | 0xe4500 | 0x10 | `CAI_Action_Search` |
| 17 | 0x4fc018 | 28 | inlined | 0x11 | `CAI_Action_Freeze` |
| 18 | 0x4fc080 | 48 | 0xec3b0 (+patch) | 0x13 | `CAI_Action_Identify` |
| 19 | 0x4fbe58 | 3C | 0xe5740 | 0x13 | `CAI_Action_Watch` |
| 20 | 0x4fbaa8 | 40 | 0xe5740 (+patch) | 0x14 | `CAI_Action_Threaten` |
| 21 | 0x4fbf38 | 44 | 0xe5740 (+patch) | 0x15 | `CAI_Action_Warn` |
| 22 | 0x4fb830 | 34 | 0xe7a60 | 0x16 | `CAI_Action_Evade` |
| 23 | 0x4fb400 | 38 | 0xe8100 | 0x17 | `CAI_Action_Pursue` |
| 24 | 0x4fb398 | 44 | 0xec3b0 | 0x18 | `CAI_Action_Close` |
| 25 | 0x4fbd88 | 74 | 0xed210 | 0x19 | `CAI_Action_Combat` |
| 26 | 0x4fb898 | 60 | 0xeed00 | 0x1A | `CAI_Action_DodgeRanged` |
| 27 | 0x4fbc48 | 64 | 0xe6920 | 0x1B | `CAI_Action_Avoid` |
| 28 | 0x4fbed0 | 38 | inlined | 0x1C | `CAI_Action_KeepDistance` |
| 29 | 0x4fbbe0 | 28 | inlined | 0x1D | `CAI_Action_MeleeInitiate` |
| 30 | 0x4fb9d8 | 28 | inlined | 0x1E | `CAI_Action_MeleeBreakOff` |
| 31 | 0x4fb6e8 | 28 | inlined | 0x1F | `CAI_Action_MeleeWait` |
| 32 | 0x4fb538 | 28 | inlined | 0x20 | `CAI_Action_WeaponWield` |
| 33 | 0x4fc0e8 | 3C | 0xe8d40 | 0x21 | `CAI_Action_WeaponAim` |
| 34 | 0x4fbcb0 | 40 | 0xe8d40 (+patch) | 0x22 | `CAI_Action_WeaponAttackRanged` |
| 35 | 0x4fbb10 | 78 | 0xe9bc0 | 0x23 | `CAI_Action_MeleeFight` |
| 36 | 0x4fc948 | 34 | inlined | 0x24 | `CAI_Action_CustomMeleeWait` |
| 37 | 0x4fc8e0 | 40 | 0xf17f0 | 0x25 | `CAI_Action_CustomMeleeAdvance` |
| 38 | 0x4fca80 | 44 | 0xf1d70 | 0x26 | `CAI_Action_CustomAttack` |
| 39 | 0x4fc878 | 2C | inlined | 0x27 | `CAI_Action_BigAlienSleep` |
| 40 | 0x4fc810 | 3C | 0xf0f90 | 0x28 | `CAI_Action_BigAlienPursue` |
| 41 | 0x4fcb50 | 28 | inlined | 0x29 | `CAI_Action_SmallAlienDodge` |
| 42 | 0x4fca18 | 44 | 0xec3b0 (+patch) | 0x2A | `CAI_Action_DwellerClose` |
| 43 | 0x4fc9b0 | 2C | inlined | 0x2B | `CAI_Action_FtbossMove` |

For the 20 actions with no 2006 declaration, the CamelCase spelling is only a rendering of the
shipped upper-case string (`DODGERANGED`, `FTBOSSMOVE`); the string and the case that builds the
table are attested, the exact source spelling is not.

11 cases build the object inline; the other 32 call a constructor, and four of those constructors
are shared (`0x000E5740` for Watch/Threaten/Warn, `0x000EC3B0` for Close/Identify/DwellerClose,
`0x000E8D40` for WeaponAim/WeaponAttackRanged). A shared constructor writes the base class's table
and `m_Type`; the case body then patches table, type, flags and members, which is how the derived
classes keep their own identity.

### The apparent rotation is a numbering artefact

The previous pass reported that "entries 22..27 construct types 27, 22, 23, 24, 25, 26". That
rotation disappears when the cases are numbered by the jump table instead of by code address. The
case bodies are laid out with type 27's body at `0x000D17CB`, before type 22's at `0x000D17FD`; a
list sorted by address therefore reads 27, 22, 23, 24, 25, 26. The table at `0x000D1DDC` is the
dispatch order, and it reads 22, 23, 24, 25, 26, 27:

```
index 22 -> 0xD17FD (m_Type 0x16)
index 23 -> 0xD182F (m_Type 0x17)
index 24 -> 0xD1861 (m_Type 0x18)
index 25 -> 0xD1893 (m_Type 0x19)
index 26 -> 0xD18C5 (m_Type 0x1A)
index 27 -> 0xD17CB (m_Type 0x1B)
```

The genuine quirk is entry 18, not 22..27. Entry 18 (`0x000D1693`) calls the Close constructor
`0x000EC3B0`, then overwrites the table with `0x004FC080`, `m_Type` with `0x13` (19) and
`m_TypeFlags` with 8. Entry 19 is the Watch class itself, and it also stores 19. So the build
contains two distinct classes that both claim `m_Type` 19; entry 18's class is a Close subclass
(it reuses Close's `+0x24`, `+0x38`, `+0x54`, `+0x58` bodies) and is Identify by switch position
and string table. The shipped Identify constructor copies Watch's type constant. That is recorded
as an image quirk, not used to move any entry.

## How the classes were fixed

The name table is one fact. A second fact of a different kind fixes each class:

- **The switch and the stored type.** Entry `n` allocates `n`'s class and the constructor stores
  `n`, for 42 of 43 entries.
- **The reference constructor constants.** Spot checks where the 2006 tree has the same action:
  Follow's `m_FindingRange` 1000, `m_Loyalty` 70 and `m_FollowRangeSqr` 10000 appear as ints at
  `+0x2C`, `+0x30` and `+0x34`; Watch's `m_MaxRange` `_FP32_MAX` at `+0x28`; Threaten's 96 at
  `+0x28` and Warn's 256 at `+0x28`; Investigate's `SEARCH|MOVE|DEATH` flag 0x68; KeepDistance's
  `MOVE|DEFENSIVE` 0x0C; Scan's `m_MaxRange` 512 at `+0x4C`; WeaponAim's `OFFENSIVE` flag 2 and
  WeaponAttackRanged's `SOUND|OFFENSIVE|ATTACK` 0x13; MeleeFight's 0x1F and its `0x132` device
  mask.
- **The class hierarchy.** Threaten and Warn call the Watch constructor `0x000E5740` and patch
  their own table, type and range, exactly as `CAI_Action_Threaten` and `CAI_Action_Warn` derive
  from `CAI_Action_Watch`. Identify and DwellerClose call the Close constructor `0x000EC3B0` and
  reuse Close's `SetParameter(vec)`, `IsValid(target)`, `OnStart` and `OnQuit` slots. BigAlienPursue
  (type 40) reuses all six of Pursue's `+0x18`..`+0x2C` methods (`0xE8190`, `0x2F7550`, `0xE7AE0`,
  `0xE8160`, `0xE8220`, `0xE8300`), and
  `CAI_Action_BigAlienPursue : public CAI_Action_Pursue` is declared that way in
  `AI_Action_Custom/AI_Action_BigAlien.h`.
- **Coverage of the reference tree.** 23 of the 43 shipped actions have a 2006 subclass of the
  same name. The other 20 are 2004-only actions: RunBehaviour, SatisfyNeed, Observe,
  InvestigateDeath, Search, Freeze, Identify, Evade, Pursue, DodgeRanged, Avoid, MeleeInitiate,
  MeleeBreakOff, MeleeWait, WeaponWield, CustomMeleeWait, CustomMeleeAdvance, CustomAttack,
  DwellerClose and FtbossMove. Conversely the 2006 tree's eleven later classes (EscalateOdd,
  EscalateThreat, Flee, Cover, CombatLeader, DarklingAttack, DarklingClose, MeatfaceClose,
  DarklingJumpClose, FlyCombat, AngelusAttack) have no shipped table, which is why the 43-row map
  is not a subset of the 2006 `CreateAction`.

Only the 23 overlapping names get a body-level check against the 2006 source; the 20 2004-only
names rest on the string table and the switch, which is still two independent facts (the array and
the case that builds the table).

## The slot map used

Same offsets the previous pass established; nothing here changes them.

| slot | method | anchor in this pass |
|---|---|---|
| `+0x030` | `GetPriority(bool)` | Watch/Threaten/Warn keep Watch's PRIO_IDLE test body |
| `+0x034` | `MandatoryDevices()` | Watch's table keeps the LOOK mask body, Follow's the MOVE body |
| `+0x038` | `IsValid(CAI_AgentInfo*)` | constant false 0x000CA180 in the tables that do not override it |
| `+0x03C` | `IsValid()` | Watch's override is the base chain plus `m_bBehaviourRunning` |
| `+0x040` | `GetEstimate()` | Look's 50/50, Watch's 30/5, Close's 60/10/-20/5 |
| `+0x044` | `VarietyReduction()` | already named, all 43 tables |
| `+0x048` | `OnTakeAction()` | Look's `m_iLookAtObject` arm, Watch's `FindTargetToWatch` |
| `+0x050` | `IsExpired()` | already named, 42 tables |
| `+0x054` | `OnStart()` | base 0x000D2800 in 22 tables |
| `+0x058` | `OnQuit()` | Watch's `m_iTarget = 0` then base tail |
| `+0x05C`..`+0x064` | CheckPrioClass / IsOverridableByActionOverride / OnDeltaLoad / OnDeltaSave | not named; bodies touch saved state |

## Names added (8)

| VA | name | conf | why two facts agree |
|---|---|---|---|
| 0x000E0D20 | `cai_action_look_get_estimate` | high | writes EXPLORATION 50 and VARIETY 50 (0x32 at estimate bytes 3 and 7) after the `+0x3C` IsValid call, the reference `Look::GetEstimate` pair; table 0x004FC1B8 is CreateAction entry 11 / `ms_lStrID[11]` = LOOK |
| 0x000E0D70 | `cai_action_look_on_take_action` | high | sets `m_ExpirationTick` -1, branches on AI+0x3B6 `m_iLookAtObject`, calls server `+0x2D4` Object_Get and AI `+0xFC` OnTrackObj with `m_TrackingTime` and AI+0x3B8 `m_bLookSoft`; the reference's look-at arm, in Look's table |
| 0x000E5B90 | `cai_action_watch_is_valid` | high | base IsValid guard chain then `AI()->m_bBehaviourRunning == 0` (byte AI+0x34), the reference's single Watch statement; fills `+0x3C` of Watch, Threaten and Warn, all Watch-derived |
| 0x000E5DA0 | `cai_action_watch_get_estimate` | high | bails on `m_bBehaviourRunning`, sets `m_iTarget` (+0x34) from `FindTargetToWatch` 0x000E5BE0, writes DEFENSIVE 30 and EXPLORATION 5; Watch's table |
| 0x000E5E20 | `cai_action_watch_on_take_action` | medium | starts from `FindTargetToWatch` and `m_iTarget`, then SetExpiration, animgraph activation, knowledge-base target and OnTrackAgent; 19 KB of inlined accessors rather than extra logic |
| 0x000E6010 | `cai_action_watch_on_quit` | high | `m_iTarget = 0` then the base OnQuit tail (GetAITick through server `+0x20`, `m_LastStopTick`, `m_bTaken`); the field the previous pass saw cleared is `m_iTarget` |
| 0x000EA5A0 | `cai_action_melee_fight_is_valid` | high | reference guard order: base IsValid, `m_MeleeRestrictSqr` (+0x38) vs 0, VALID_POS on `m_StartPos`, early true past the restrict radius, then `m_iOpponent`, FLAGS_PLAYERONLY, awareness, `m_MeleeMaxRange`; MeleeFight's table |
| 0x000EC8C0 | `cai_action_close_get_estimate` | high | AcquireTarget 0x000D5C80 + `IsValid(target)`, then OFFENSIVE 60, EXPLORATION 10, LAZINESS -20, VARIETY 5; Close's table, and the same body is inherited by DwellerClose |

Source lines: `Look::GetEstimate` AI_Action.cpp:9967, `Look::OnTakeAction` 10253,
`Watch::IsValid` 12392, `Watch::GetEstimate` 12468, `Watch::OnTakeAction` 12501,
`Watch::OnQuit` 12581, `MeleeFight::IsValid` 15439, `Close::GetEstimate` 16113.

## Refusals

Two observed slot bodies stay refused, both because the class name would be a guess even though
their tables are now known:

| VA | slot | tables | reason |
|---|---|---|---|
| 0x000E0480 | `+0x3C` IsValid | Look, SatisfyNeed, Identify | the body is the base IsValid guard chain copied verbatim (`m_bTaken`, 0x000D26F0, AI/m_pServer, `GetAITick` vs `m_LastStopTick + 4*m_MinInterval`) with no class statement; three unrelated classes hold it, so it is the base body, not any one class's override |
| 0x000E91D0 | `+0x3C` IsValid | Close, WeaponAim, DwellerClose | base guards, then `m_pAH->AcquireTarget` and this->IsValid(target) through `+0x38`; neither `Close::IsValid` (which tests `m_iTarget` and the knowledge base) nor `WeaponAim::IsValid` (which tests the weapon object first) has that body, and the same body in WeaponAim's table cannot be Close's name |

Two more observed values in Watch's `+0x68`/`+0x6C` (`0x000F0A70`, `0x000F0A80`) are not action
methods at all: they are the first two entries of a four-slot non-action table starting at
`0x004FBEC0` (`0xF0A70, 0xF0A80, 0xF0AB0, 0x3695C0`), which is why Watch's table ends at `+0x064`
like the other 42. They stay unnamed.

## Table ends used for the slot rows

- `0x004FC1B8` (Look), 26 slots, ends at `+0x064`; `0x004FC220` holds the string `MINAWARENESS`,
  not a code pointer.
- `0x004FBE58` (Watch), 26 slots; `0x004FBEC0` begins the four-slot non-action table above and
  `0x004FBED0` starts KeepDistance's.
- `0x004FB398` (Close), 26 slots; `+0x068` is `0x004FB400`, Pursue's table start.
- `0x004FBB10` (MeleeFight), 26 slots; `+0x068` is `0x004FBB78`, Idle's table start.

## Files

- `tools/function_names/known_symbols.csv` - 8 rows, 968 -> 976.
- `tools/function_names/known_families_slots.csv` - 8 rows (377 -> 385), one per named slot, each
  carrying the table end that proves the row.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - the 8 VAs moved from rejected to
  named (2,192 -> 2,184 rejected).
- `pipeline/omarchy-profile-20261203/coverage-20261205.md` - live figures brought to
  687 / 976 / 2,843.

## Verification

- `python3 tools/function_names/coverage.py --audit-parser` prints 548 / 442 / 449 / 818, PASS.
- `--check`, `--audit-disposition` and `--audit-csv` pass.
- `python3 -m unittest discover -s tools/function_names/tests` runs 22 tests, OK.

## What this pass leaves open

- `CAI_Action_Identify` (type 18) stores `m_Type` 19 in the retail image, the same value as Watch.
  Its table and constructor are distinct, and it is a Close subclass; the constant looks like a
  copy-paste in the 2004 source rather than a second Watch.
- The 20 shipped-only actions have no 2006 body to compare against. Their classes are fixed by the
  string table and the switch, and their overrides are named only where a reference subclass of the
  same name exists (none of the eight names above is in that group except Watch, Close, Look and
  MeleeFight).
- The inherited save-game slots `+0x05C`..`+0x064` remain unnamed; their bodies touch saved-state
  fields but no single reference method matches them at the two-fact bar.
