# The AI action subclasses, 2026-12-05

The base `CAI_Action` methods were named from their bodies alone: `VarietyReduction` at `+0x44`,
`IsExpired` at `+0x50`, `OnStart` at `+0x54` and `OnQuit` at `+0x58`, plus `CAI_Action_Hold`'s
`OnTakeAction` at `+0x48`. What was missing was the class side: which table belongs to which of the
43 action classes, so an override can be named after its class instead of described. This pass
builds that map from the retail image and uses it to name 9 more slot functions and to record 10
refusals with their reasons.

The short version: the 43 tables are found, positioned and tied to their constructors; their
identity comes from the constructors, not from slot 0, because every one of the 43 returns the same
`CReferenceCount` record; and the class of a table is only claimed where a second fact (a
constructor constant, a type-flag mask or a method body) agrees.

## How the tables and the class evidence fit together

- **The 43 tables.** In `.rdata` from `0x004FB398` to `0x004FCB50`, every table begins with the
  same five-slot prefix `0x0002C370, 0x00015560, 0x0002EBFA0, 0x0002EC2A0, 0x0002EC2D0`
  (`CReferenceCount::MRTC_GetRuntimeClass`, `CObj::MRTC_VirtualCheck`, the deleting destructor,
  `Object_GetClassName`, `Object_DeleteThis`), then 21 CAI_Action slots at `+0x14`..`+0x64`.
  Slot 0 returns `0x0053A210`, the `CReferenceCount` class record, for all 43: the action classes
  declare no `MRTC_DECLARE` and inherit that body, so **slot 0 carries no class identity here**.
  That is why the constructors, not the tables, are the anchor.
- **The constructors.** Each table is installed by a constructor that stores it at the object's
  first dword. 31 tables have their own constructor; the other 12 are installed by constructors
  inlined into `CAI_Action::CreateAction` (`0x000D12A0`). Every constructor also stores the object's
  type at `+0x08` (from a constant, or from the type passed in where the constructor is shared), its `m_TypeFlags` at `+0x0C`, its default priority at `+0x14` and its
  distinctive constants (ranges, stances, target limits) throughout the object.
- **`CreateAction`.** `0x000D12A0` switches on `_Type - 1` through a 43-entry jump table at
  `0x000D1DDC`, and every entry allocates a class-sized object and calls its constructor. That is
  the table-to-class link the folded slot bodies lack.

Two quirks of the shipped switch, both visible in the jump table and confirmed in the case bodies:

- Entry 18 constructs an object whose `m_Type` is 19, and entry 19 also constructs a type-19
  object; there is no type-18 object in the build.
- Entries 22..27 construct types 27, 22, 23, 24, 25, 26 — a rotation, not the entry order.

So the map below records both the switch entry and the `m_Type` the constructor actually stores;
the stored type is the one that belongs to the class.

## The table map

`entry` is the `CreateAction` switch index, `table` the installed vtable, `size` the allocated
object size, `ctor` the constructor (or `inlined`), `m_Type` the byte the constructor stores at
`+0x08`. `class` is filled only where an independent fact fixes the 2006 class.

| entry | table | size | ctor | m_Type | class |
|---|---|---|---|---|---|
| 1 | 0x4fbfb0 | 44 | 0xd83f0 | 1 | |
| 2 | 0x4fbb78 | 3C | 0xd8c20 | 2 | `CAI_Action_Idle` |
| 3 | 0x4fb750 | 64 | 0xd93b0 | 3 | `CAI_Action_CheckDead` |
| 4 | 0x4fc150 | 44 | 0xda560 | 4 | |
| 5 | 0x4fb900 | 4C | 0xdbb70 | 5 | `CAI_Action_Hold` |
| 6 | 0x4fb680 | 54 | 0xdaf60 | 6 | |
| 7 | 0x4fb7b8 | 40 | 0xdcca0 | 7 | |
| 8 | 0x4fb468 | 5C | 0xdd9d0 | 8 | |
| 9 | 0x4fbd18 | 6C | 0xdedc0 | 9 | |
| 10 | 0x4fb970 | 5C | 0xdfd10 | 0xA | |
| 11 | 0x4fc1b8 | 2C | inlined | 0xB | |
| 12 | 0x4fbdf0 | 50 | 0xe0df0 | 0xC | |
| 13 | 0x4fba40 | 4C | 0xe1730 | 0xD | |
| 14 | 0x4fb4d0 | 110 | 0xe21f0 | 0xE | |
| 15 | 0x4fb618 | 78 | 0xe3a20 | 0xF | |
| 16 | 0x4fb5a0 | A0 | 0xe4500 | 0x10 | |
| 17 | 0x4fc018 | 28 | inlined | 0x11 | |
| 18 | 0x4fc080 | 48 | 0xec3b0 | 0x13 | |
| 19 | 0x4fbe58 | 3C | 0xe5740 | 0x13 | |
| 20 | 0x4fbaa8 | 40 | 0xe5740 | 0x14 | |
| 21 | 0x4fbf38 | 44 | 0xe5740 | 0x15 | |
| 22 | 0x4fbc48 | 64 | 0xe6920 | 0x1B | |
| 23 | 0x4fb830 | 34 | 0xe7a60 | 0x16 | |
| 24 | 0x4fb400 | 38 | 0xe8100 | 0x17 | |
| 25 | 0x4fb398 | 44 | 0xec3b0 | 0x18 | |
| 26 | 0x4fbd88 | 74 | 0xed210 | 0x19 | |
| 27 | 0x4fb898 | 60 | 0xeed00 | 0x1A | |
| 28 | 0x4fbed0 | 38 | inlined | 0x1C | |
| 29 | 0x4fbbe0 | 28 | inlined | 0x1D | |
| 30 | 0x4fb9d8 | 28 | inlined | 0x1E | |
| 31 | 0x4fb6e8 | 28 | inlined | 0x1F | |
| 32 | 0x4fb538 | 28 | inlined | 0x20 | |
| 33 | 0x4fc0e8 | 3C | 0xe8d40 | 0x21 | |
| 34 | 0x4fbcb0 | 40 | 0xe8d40 | 0x22 | |
| 35 | 0x4fbb10 | 78 | 0xe9bc0 | 0x23 | `CAI_Action_MeleeFight` |
| 36 | 0x4fc948 | 34 | inlined | 0x24 | |
| 37 | 0x4fc8e0 | 40 | 0xf17f0 | 0x25 | |
| 38 | 0x4fca80 | 44 | 0xf1d70 | 0x26 | |
| 39 | 0x4fc878 | 2C | inlined | 0x27 | |
| 40 | 0x4fc810 | 3C | 0xf0f90 | 0x28 | |
| 41 | 0x4fcb50 | 28 | inlined | 0x29 | |
| 42 | 0x4fca18 | 44 | 0xec3b0 | 0x2A | |
| 43 | 0x4fc9b0 | 2C | inlined | 0x2B | |

The class column is deliberately sparse. The 2006 `CreateAction` has 31 cases (its enum carries 32
actions, but `FLY_ROAM` is never constructed there), and its numbers do not line up with the
shipped types: the shipped build has ten more action types, entry
numbers are rotated in 22..27, and the flags alone do not identify classes (type 35 stores
`m_TypeFlags` 0x1F, which is MeleeFight's mask, while type 31 stores 0x04 and shares MeleeFight's
device mask). Class identity for the other 39 tables needs a constructor-by-constructor reading
against the reference, which this pass did not finish; they stay blank rather than guessed.

### The four class anchors in detail

| class | table | facts |
|---|---|---|
| `CAI_Action_Idle` | 0x004FBB78 | ctor 0x000D8C20 stores `m_Type` 2, `m_TypeFlags` 0, `m_MinInterval` 0x96 (150 ticks); 150 is what `SetParameter(PARAM_INTERVAL, 30.0f)` produces at five ticks per second in `CAI_Action_Idle::CAI_Action_Idle` (AI_Action.cpp:6237), and `GetEstimate`'s two non-zero defaults (LAZINESS 20, VARIETY -10) are the two bytes the body writes |
| `CAI_Action_CheckDead` | 0x004FB750 | ctor 0x000D93B0 stores `m_Type` 3, `m_TypeFlags` 0x60 (TYPE_SEARCH\|TYPE_DEATH), `m_Relation` 2 and `m_MaxRange` 640.0f, exactly `CAI_Action_CheckDead` (AI_Action.cpp:6560), and `+0x3C` already holds the labelled `IsValid` 0x000D98A0 |
| `CAI_Action_Hold` | 0x004FB900 | ctor 0x000DBB70 stores `m_Type` 5 and `m_TypeFlags` 8 (TYPE_MOVE); `+0x48` already holds the labelled `OnTakeAction` 0x000DC730 and `+0x58` the labelled `OnQuit` 0x000DCB30 |
| `CAI_Action_MeleeFight` | 0x004FBB10 | ctor 0x000E9BC0 stores `m_Type` 0x23 (35) and `m_TypeFlags` 0x1F (TYPE_SOUND\|TYPE_OFFENSIVE\|TYPE_ATTACK\|TYPE_DEFENSIVE\|TYPE_MOVE); `+0x34` returns 0x132, MeleeFight's `MOVE\|WEAPON\|ITEM\|MELEE`; `+0x40` writes OFFENSIVE 75 and zeros, MeleeFight's estimate |

### The slot map this pass establishes

The offsets below are fixed by the base bodies' signatures and by the slots the reference declares
per class. They are the ones the names use:

| slot | method | evidence |
|---|---|---|
| `+0x030` | `GetPriority(bool)` | base 0x000D26E0 returns `m_Priority` (`+0x14`); the override 0x000E5B70 returns PRIO_IDLE for `_bTest` |
| `+0x034` | `MandatoryDevices()` | Hold's 1<<MOVE is 0x000A7730 returning 2 (AI_Action.cpp:8445) |
| `+0x038` | `IsValid(CAI_AgentInfo*)` | 0x000CA180 is `xor al,al; ret 4`, a one-argument bool that returns false; it takes the slot the reference's `IsValid(CAI_AgentInfo*)` (AI_Action.cpp:695) holds in the base chain, but the constant-false body is not the 2006 implementation, so it is not named |
| `+0x03C` | `IsValid()` | 0x000E8C80 is the base body; CheckDead's 0x000D98A0 sits here |
| `+0x040` | `GetEstimate()` | hidden-pointer return of the 8-byte `CAI_ActionEstimate`; CheckDead's 0x000D9930 writes 10/50/10 |
| `+0x044` | `VarietyReduction()` | already named; all 43 tables |
| `+0x048` | `OnTakeAction()` | Hold's 0x000DC730 |
| `+0x050` | `IsExpired()` | already named; 42 of 43 tables |
| `+0x054` | `OnStart()` | 0x000D2800 in 22 tables, Hold's 0x000DCB10 at the same offset |
| `+0x058` | `OnQuit()` | 0x000D9370 in 17 tables, Hold's 0x000DCB30 at the same offset |

`+0x5C`..`+0x64` are three more inherited methods whose bodies read and write `m_Priority`,
`m_ID`, `m_MinInterval` and `m_iSpeech` (0x000D28F0/0x000D2950 behind `CCFile` calls) and are not
named here.

## Names added (9)

| VA | name | conf | why two facts agree |
|---|---|---|---|
| 0x000D26E0 | `cai_action_get_priority` | high | base body returns `m_Priority` (`+0x14`), one bool argument; the only CAI_Action virtual that returns it |
| 0x000E8C80 | `cai_action_is_valid` | high | the reference `IsValid` guard chain in order (taken byte, device check through `+0x34`, AI/server, tick < laststop + interval); the labelled CheckDead `IsValid` sits in the same slot |
| 0x000D9160 | `cai_action_idle_get_estimate` | high | Idle's two default scores (20, -10) in the body; Idle's interval 150 ticks in the same table's constructor |
| 0x000D9930 | `cai_action_check_dead_get_estimate` | high | `GetFirstMatchingDead(m_Dead, m_Relation, m_MaxRange)` and the 10/50/10 score set; CheckDead's constructor values in the same table |
| 0x000DC560 | `cai_action_hold_get_estimate` | high | Hold's two score sets (10/75 then 5/5/20/20/0) and the `m_HoldPosition` fallback; table is Hold's |
| 0x000DCB10 | `cai_action_hold_on_start` | high | calls base `OnStart` then stores `GetIdleStance()` at `m_OrgStance`; `+0x54` in Hold's table (the existing `Hold::OnQuit` note already names this address) |
| 0x000E5B70 | `cai_action_check_dead_get_priority` | medium | CheckDead's documented `GetPriority(true)` = PRIO_IDLE, in CheckDead's `+0x30`; the same body is folded into four other tables |
| 0x000E8AB0 | `cai_action_melee_fight_mandatory_devices` | medium | returns 0x132 = MOVE\|WEAPON\|ITEM\|MELEE, the reference's four terms including the commented-out MOVE; type 35's flag mask 0x1F matches MeleeFight's constructor |
| 0x000EA700 | `cai_action_melee_fight_get_estimate` | medium | writes OFFENSIVE 75 and zeros, MeleeFight's estimate; same table's constructor flags 0x1F and device mask 0x132 |

## Refusals (10)

Every one of these is an observed function that fills an action-table slot, so the *method* is
known from its offset in most cases; the class is not, and a class-qualified name would be a guess.

| VA | slot | method | reason it stays refused |
|---|---|---|---|
| 0x000E0480 | `+0x3C` | IsValid | a near-copy of the base body (0x000E8C80) with the tick branch laid out the other way; no class-specific statement to anchor it, and the three tables that hold it (types 10, 11, 18) have no fixed class |
| 0x000E0D20 | `+0x40` | GetEstimate | returns the empty estimate with no call and no score store; the class of table 0x004FC1B8 (0x2C bytes, flags 0) is not fixed |
| 0x000E0D70 | `+0x48` | OnTakeAction | reads AI+0x3B6 and calls server `+0x2D4`; no reference `OnTakeAction` with that sequence matched, and the class is unfixed |
| 0x000E5B90 | `+0x3C` | IsValid | base guards plus an `AI+0x34 == 0` tail; the tail matches neither `Close::IsValid` nor `Combat::IsValid`, and the folded body serves three tables |
| 0x000E5DA0 | `+0x40` | GetEstimate | writes DEFENSIVE 30 and calls one helper; no reference estimate with that single score was found at the two-fact bar |
| 0x000E5E20 | `+0x48` | OnTakeAction | 19 KB with ten calls; no line-for-line match to a reference `OnTakeAction` |
| 0x000E6010 | `+0x58` | OnQuit | the base `OnQuit` tail plus one field clear at `+0x34`; too generic to say which class |
| 0x000E91D0 | `+0x3C` | IsValid | base guards then a virtual `IsValid(target)` call, a one-line wrapper; which class's wrapper is not fixed |
| 0x000EA5A0 | `+0x3C` | IsValid | 11 KB in the MeleeFight table, far larger than the reference's `MeleeFight::IsValid`; refused rather than named on the table's class alone |
| 0x000EC8C0 | `+0x40` | GetEstimate | the shared combat score set (60/0/10/0/-20/0/5) that seven reference `GetEstimate` bodies use; folded, no class anchor |

## Files

- `tools/function_names/known_symbols.csv` - 9 rows, 959 -> 968.
- `tools/function_names/known_families_slots.csv` - 9 rows (368 -> 377 rows in that table), one
  per named slot, each with the table end that proves the row: 0x004FB398/0x004FB750/0x004FBB10/
  0x004FBB78 end at `+0x064` where the next table begins, and 0x004FB900 has 27 slots (its
  `+0x068` is 0x000DBC20, the next dword is zero, and 0x004FB970 starts the next table).
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - those 9 VAs moved from rejected to
  named (2,201 -> 2,192 rejected), and the coverage report's live figures were brought to
  679 / 968 / 2,835 so its consistency tests still hold.

## Verification

- `python3 tools/function_names/coverage.py --audit-parser` still prints 548 / 442 / 449 / 818, PASS.
- `--check`, `--audit-disposition` and `--audit-csv` pass.
- `python3 -m unittest discover -s tools/function_names/tests` runs 22 tests, OK.

## What this pass leaves open

- 39 of the 43 tables have no class name. Their constructors are listed above with addresses, so the
  next pass can read them one by one; the entry-number rotation at 18/19 and 22..27 has to be
  resolved against constructor bodies, not the switch order.
- The ten extra 2004 action types (types 33..43) have no 2006 class in `CreateAction`. Type 35 is
  MeleeFight; the other ten need either a 2004 header or a body-by-body reading of their
  constructors against the classes the 2006 tree does define.
- `+0x5C`..`+0x64` are three inherited methods still unnamed; their bodies touch the saved-state
  fields, which suggests the `OnDeltaLoad`/`OnDeltaSave`/`CheckPrioClass` pair, but that is one fact
  each and was not written down as a name.
