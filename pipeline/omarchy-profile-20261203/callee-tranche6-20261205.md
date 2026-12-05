# Callee tranche, ranks 281-320: CAI_Path, the CAI_Action base virtuals and one AI core entry, 5 Dec 2026

Ninth read of the observed-but-unnamed set, applied to ranks 281-320 of the callee-ranked list.
Every body here has exactly **one** already-named callee, so the callee set still carries no
discriminating evidence; what made this window readable is something the earlier tranches had no
use for: **the table a body is installed in, and the constructor that installs that table.** The
forty sit in three groups. Three are path methods (two `CAI_Path`, one `CAI_Pathfinder::GetPath`),
whose member offsets reproduce the 2006 declaration order field for field. Seven are `CAI_Action`
bodies — four base virtuals, the `CAI_Action_Hold` TakeAction/Quit pair, and
`CAI_Action_CheckDead::IsValid` — identified by the action table they fill and by the subclass
constructor's `m_Type` and default fields. Two are `CAI_Core` entries: `OnImpulse`, proved by the
`ACTION_OVERRIDE_ENUM_BASE` window constants, and `Perception_Awareness`, proved by the three
awareness enum values it returns. The other twenty-eight are refused with the body fact that
stopped each one.

Twelve of forty. The previous tranche managed four, and the reason is not a better eye: it is that
ranks 241-280 were physics and window constructors behind folded `CReferenceCount` tables, while
this window starts inside two class families whose tables can be attributed from the image —
`CAI_Action` tables sit in one contiguous 0x68-byte pack, and most of them name their class from
the constructor that installs them or, for the factory-built ones, from the factory branch's
`m_Type` store.

## The list

Built exactly as specified (three committed callpair files, owner = containing generated function,
callee must already be in `known_symbols.csv`, VA must be in the five dumps), and written to
`/tmp/ranks-281.txt` **before any body was opened**:

```
python3 - <<'EOF' > /tmp/ranks-281.txt
import sys, collections
sys.path.insert(0,'tools/function_names')
import coverage, name_from_profile as p
obs=coverage.load_dumps(); named={int(k,16):v for k,v in coverage.load_symbols().items()}
fns=p.load_functions(); starts=[f['start'] for f in fns]
def owner(va):
    f=p.containing(fns,starts,va); return f['start'] if f else va
callees=collections.defaultdict(set)
for fn in ('callpairs-20261205.txt','callpairs-prisonyard-20261205.txt','callpairs-arrival-20261205.txt'):
    for line in open('pipeline/omarchy-profile-20261203/'+fn):
        q=line.split()
        if len(q)!=3: continue
        try: a,b=int(q[0],16),int(q[1],16)
        except ValueError: continue
        if b in named: callees[owner(a)].add(named[b])
obs_i={int(v,16) for v in obs}
for n,a in sorted(((len(s),a) for a,s in callees.items() if a in obs_i and a not in named), reverse=True):
    print(f'{n} 0x{a:08X}', ' '.join(sorted(callees[a])[:4]))
EOF
sed -n '281,320p' /tmp/ranks-281.txt
```

The snapshot has 361 rows, every one at a single named callee. The forty, in rank order, with the
callee the ranking credits (it is the same fact for all of them, and it is used below only where it
identifies a *dispatch*):

| # | VA | callee |
|---|---|---|
| 281 | `0x000E6010` | `cworld_servercore_get_game_tick` |
| 282 | `0x000E5BE0` | `cworld_servercore_object_get_cd` |
| 283 | `0x000E5B90` | `cworld_servercore_get_game_tick` |
| 284 | `0x000E0480` | `cworld_servercore_get_game_tick` |
| 285 | `0x000DCB30` | `cworld_servercore_get_game_tick` |
| 286 | `0x000DC730` | `cworld_servercore_get_game_tick` |
| 287 | `0x000D98A0` | `cworld_servercore_get_game_tick` |
| 288 | `0x000D9370` | `cworld_servercore_get_game_tick` |
| 289 | `0x000D5EB0` | `cworld_servercore_get_game_tick` |
| 290 | `0x000D4410` | `array_data_free_scalar` |
| 291 | `0x000D2800` | `cworld_servercore_get_game_tick` |
| 292 | `0x000D27C0` | `cworld_servercore_get_game_tick` |
| 293 | `0x000D2750` | `cworld_servercore_get_game_tick` |
| 294 | `0x000D0CF0` | `cai_core_on_look` |
| 295 | `0x000CF570` | `cworld_servercore_object_get_cd` |
| 296 | `0x000C9540` | `cai_core_set_stealth_tension` |
| 297 | `0x000C1070` | `cstr_val_int` |
| 298 | `0x000BF840` | `cworld_servercore_is_server` |
| 299 | `0x000BF670` | `cworld_servercore_object_get_cd` |
| 300 | `0x000BEC50` | `cworld_servercore_message_send_to_object` |
| 301 | `0x000BE9C0` | `cworld_servercore_get_game_tick` |
| 302 | `0x000BE8A0` | `cworld_servercore_get_game_tick` |
| 303 | `0x000BE670` | `cworld_servercore_get_game_tick` |
| 304 | `0x000BE3A0` | `cworld_servercore_get_game_tick` |
| 305 | `0x000BDE60` | `cai_core_on_look` |
| 306 | `0x000BDE40` | `cai_core_on_look` |
| 307 | `0x000BCB30` | `cworld_servercore_message_send_to_object` |
| 308 | `0x000BC780` | `cworld_servercore_get_game_tick` |
| 309 | `0x000B6DD0` | `cxr_model_electric_fill_beam_strip_array` |
| 310 | `0x000B2C20` | `cworld_servercore_game_get_object` |
| 311 | `0x000B2BC0` | `cworld_servercore_game_get_object` |
| 312 | `0x000B1F50` | `cworld_servercore_message_send_to_object` |
| 313 | `0x000B1E50` | `cxr_model_bsp4_phys_get_interface` |
| 314 | `0x000B17F0` | `cworld_servercore_object_get_cd` |
| 315 | `0x000B1330` | `world_phys_intersect_line_exclude` |
| 316 | `0x000B0490` | `cworld_servercore_object_get_cd` |
| 317 | `0x000A81C0` | `object_delete_this` |
| 318 | `0x000A56E0` | `cworld_nav_graph_path_get_length` |
| 319 | `0x000A5470` | `world_blocknav_units_per_cell` |
| 320 | `0x000A4630` | `cai_path_build` |

All forty are generated function starts (`src/recomp/gen/recomp_0010.c` to `recomp_0013.c`) and all
forty are in the five dumps.

The window moves as it is filled: the twelve names below remove twelve rows and raise the
named-callee count of their callers, so a rebuild of the same list now puts twelve different VAs
into ranks 281-320. This report is written against the pre-pass snapshot, which is the only stable
reading of "ranks 281-320".

## Method

1. The three matchers ran first, on the pre-pass table. `string_match.py`: 3,844 image strings, 48
   bodies with a distinctive literal, 0 high and 0 medium. `const_match.py`: the same 4 rows as the
   last four passes (`0x00049D80 0x003FDEB0 0x00042CB0 0x001C5B90`), none in this tranche.
   `combined_match.py`: the same 5 rows (`0x0013DAF0 0x00315A20 0x00202960 0x000BF880 0x00170B30`),
   none in this tranche. Every name here is manual.
2. Bodies were decoded from `game_files/default.xbe` with capstone 5.0.7 (`/tmp/csvenv`), at the
   per-section shifts the section table gives and the last two tranches verified: `.text` at
   `va - 0x10000`, `.rdata` at `va - 0xF380`, `.data` at `va - 0xECC0`.
3. **Class identity came from the image, not from the slot number.** For each VA the raw image was
   scanned in `.rdata` for a dword equal to it, each hit was walked back to the nearest table start
   whose slot 0 is a descriptor stub, and then the generated C was searched for the function that
   stores that table address — the constructor. Each constructor fixes the class by its stores:

   | table | constructor | m_Type (+0x08) | class-specific stores |
   |---|---|---|---|
   | `0x004FB900` | `0x000DBB70` | 5 | +0x0C = 8 (TYPE_MOVE), two `CVec3Dfp32` at +0x28/+0x34, m_UpdateTick +0x44 = 0, m_Stance/m_OrgStance +0x48/+0x49 = 0xFF |
   | `0x004FB750` | `0x000D93B0` | 3 | +0x0C = 0x60 (TYPE_SEARCH\|TYPE_DEATH), +0x48 = 640.0f (0x005194E0), +0x4C = 2 (NEUTRAL), +0x30 = -1 |
   | `0x004FBAA8` `0x004FBE58` `0x004FBF38` | factory `0x000D12A0`, `0x000E5740` | 0x14, 0x13, 0x15 | see the refusals; the 2004 enum cannot be aligned at 19 |
   | `0x004FA0C0` `0x004FAC58` `0x004FAE28` `0x004FAFA8` `0x004FB120` | `0x000B2C90`/`0x000B4220`/`0x000B56E0`, factory `0x000C8FA0` | — | the five AI core tables; the bodies raise the receiver itself |

   The action tables are a contiguous pack at 0x004FB398 + 0x68·k, twenty-six slots each (five
   `CReferenceCount` + twenty-one derived). The virtual that fills the same slot across the pack is
   the base `CAI_Action` implementation; a table whose slot differs at the same offset is an
   override. That is the second fact used for the seven action names, and it is what makes them
   provable: `0x000DCB30` fills +0x58 of `0x004FB900` where `0x000D9370` fills +0x58 of the other
   seventeen, and its body ends by inlining exactly `0x000D9370`'s statements.
4. **The calling convention is not `thiscall` and the receiver register is not fixed.** The shipped
   2004 build passes the receiver and arguments in registers the recompiler then reads as guest
   registers (`ecx`, `esi`, `edi`, `eax`, `ebx` all appear as receivers in this tranche), so every
   name below is stated in terms of the fields the body touches and the calls it makes, never in
   terms of a parameter list. Two bodies here pass a vector reference in `eax` and another in `ecx`
   (`0x000A5470`), which no standard x86 convention does.
5. **The folding caveat still applies**, and it decided four refusals. `0x000E0480` (a bare
   `return CAI_Action::IsValid()`) is installed at +0x3C of the Look, Scan and 0x4FC080 tables;
   `0x000D27C0`, `0x000D2800`, `0x000D2750` and `0x000D9370` are installed in every action table
   because they *are* the base class's, which is a claim about the class, and those four are named
   as base methods for that reason; `0x000A81C0` is the smart-pointer release folded across every
   `TPtr` instantiation and is refused.

## The twelve

### `0x000A4630` → `cai_pathfinder_get_path` (high)

`CAI_Pathfinder::GetPath(CAI_Path*)` (`AI_Pathfinder.cpp:1447`), followed statement for statement.

| shipped | reference |
|---|---|
| reject when `[this+0x30]` (m_pAI) is null, `[this+0x24]` (m_pGridPF) is null, or the argument (`_pPath`) is null; also when `test byte [[this+0x30]+0xA79], 1` | `if (!IsValid() \|\| !_pPath \|\| (m_pAI->m_UseFlags & CAI_Core::USE_NOPATHFINDING)) return false;` |
| `[this+0x5C] == 3` (m_SearchStatus == FOUND_PATH): `byte [this+0x3C]` (m_bStraightPath) → `Build(_pPath, this, &[this+0x4C], 0, 0, 1)` | `if (m_bStraightPath) _pPath->Build(this, m_Destination);` |
| else `[this+0x68] == 0xC` (m_SearchMode == MODE_GRIDSEARCH_ONLY, the thirteenth entry) → `Build(..., 0, [this+0x38] /*m_spGridPath*/, 0)` | `else if (m_SearchMode == MODE_GRIDSEARCH_ONLY) _pPath->Build(this, m_Destination, m_spGridPath);` |
| else → `Build(..., [this+0x34] /*m_spGraphPath*/, [this+0x38], byte [this+0x94])` | `else _pPath->Build(this, m_Destination, m_spGraphPath, m_spGridPath, m_bStraightToStartNode);` |
| `byte [this+0x58]` (m_bPartialPath) branch: grid-only → `m_pGridPF->Search_Get(m_iGridPFInstance +0x28, m_spGridPath, true)` when `GetLength()` is 0, then `GetNode(len-1).GetPosition()` and `Build(...)`; else `CAI_Path::Reset` (0x000A5320, and the ranking's callee is `cai_path_build` because three of the four paths reach it) | the reference's partial branch, including `Search_Get(m_iGridPFInstance, m_spGridPath, true)` |
| graph branch: `GetLength()` on m_spGraphPath; when 0 and `m_SearchMode == 6` and `[this+0x1C] != -1` → `m_pGraphPF->Search_Get(m_iGraphPFInstance, m_spGraphPath, true)`; then `m_pGridPF->GetBlockNav() (slot +0x64)` → `GetWorldPosition(GetNodePosition(len-1))` | `m_pGraphPF->Search_Get(...)`, `GetBlockNav()->GetWorldPosition(m_spGraphPath->GetNodePosition(...))` |

Two independent facts. The statement sequence is the reference's, and the field offsets are the
2006 declaration order exactly: m_pGraphPF `+0x18`, m_iGraphPFInstance `+0x1C`, m_pGridPF `+0x24`,
m_iGridPFInstance `+0x28`, m_pAI `+0x30`, m_spGraphPath `+0x34`, m_spGridPath `+0x38`,
m_bStraightPath `+0x3C`, m_Origin `+0x40`, m_Destination `+0x4C`, m_bPartialPath `+0x58`,
m_SearchStatus `+0x5C`, m_SearchMode `+0x68`. The already-named `CAI_Path::Build` (0x000A55E0)
takes its `_pPF` from the same object and its `_Dest` from `+0x4C`, which is what fixes that offset
independently of this body.

### `0x000A5470` → `cai_path_grid_node_dist_sqr` (high)

`CAI_Path::GridNodeDistSqr(const CVec3Dfp32&, const CVec3Dfp32&)` (`AI_Pathfinder.cpp:2299`).

| shipped | reference |
|---|---|
| three floats: `Pos1 - Pos2` componentwise, x86 `fld`/`fsub` for z and `subss` for x/y | `CVec3Dfp32 Diff = _Pos1 - _Pos2;` |
| `fabs` on z, then `call [vt+0x68]` on `[[this]+0x24]` — m_pPathfinder, then m_pGridPF — then `fsubr`: `fabs(dz) - UnitsPerCell` | `M_Fabs(Diff[2]) - m_pPathfinder->GridPF()->GetBlockNav()->UnitsPerCell()` |
| `fld 0.0f` (0x00518F18), `fcompi`, `ja` → keep zero when the difference is negative | `Max(0.0f, ...)` |
| three `mulss` and two `addss` over the three components | `return Diff.LengthSqr();` |

Two independent facts: the statement sequence, and the dispatch. The runtime callee the ranking
credits to this body is `world_blocknav_units_per_cell` (0x001DD7B0, `CWorld_BlockNav_Impl` slot
+0x68), reached at the one call in the body, which is the reference's `UnitsPerCell()`. No other
`CAI_Path` method subtracts a cell size from the z difference.

### `0x000A56E0` → `cai_path_is_valid` (high)

`CAI_Path::IsValid()` (`AI_Pathfinder.cpp:2432`): four null tests — m_pPathfinder `+0`,
m_spGraphPath `+0x14`, m_spCurGridPath `+0x18`, m_spNextGridPath `+0x1C` — then
`m_bDirectPath (+0x10) || m_spGraphPath->GetLength() || m_spCurGridPath->GetLength()`.

Two independent facts: the doubled length test (graph path through its vtable at +0x24, grid path
inlined as array data at +0x18 and count at +4) exists only in `IsValid`; and the five fields are
the ones `Reset` (0x000A5320) and `Build` (0x000A55E0), already named, write in the same order. The
ranking's callee for this body is `cworld_nav_graph_path_get_length`, which is that virtual.

### `0x000C1070` → `cai_core_on_impulse` (high)

`CAI_Core::OnImpulse(int, int, int, const CVec3Dfp32&, void*)` (`AICore.cpp:14647`).

| shipped | reference |
|---|---|
| `ret 0x14` — five stack arguments | the five-parameter signature |
| `if (![this+0x20] \|\| ![this+0x1C]) return false;` | `if (!m_pServer \|\| !m_pGameObject) return false;` |
| `push 2; call [vt+0x164]` | `SetActivationState(STATE_ACTIVE);` |
| `edi = _iImpulse; if (edi >= 0x40 && edi < 0x60) { ... }` — the branch builds a CStr from `_pData`, calls virtual +0x10C with the impulse and ends in 0x000ADB10 — then a dispatch table over 0..0x7F | `if ((_iImpulse >= ACTION_OVERRIDE_ENUM_BASE) && (_iImpulse < PERSONALITY_ENUM_BASE))` — 64 and 96 in `AI_Def.h:21-22` |
| the switch arms: `$this`, `$activator`, `$player`, `$allplayers` (0x004F4B00-0x004F4EA0), `-1`, and the `WALK SLOW` / `WALK` / `WALK FAST` ladder at 0x004FAB30 | `IMPULSE_IDLEMAXSPEED`'s `SpeedStr.CompareNoCase(...)` chain, and the target-name arms |

Two independent facts: the argument count plus the exact 64/96 window constants, and the literal
set. The one-argument `OnMessage` (`AICore.cpp:16415`) carries the same `WALK SLOW` ladder, so the
literal alone would be a tie; `ret 0x14` against `ret 4`, and the `m_pServer`/`m_pGameObject` entry
test against `switch(_Msg.m_Msg)`, separate them.

### `0x000D2750` → `cai_action_variety_reduction` (high)

`CAI_Action::VarietyReduction()` (`AI_Action.cpp:737`).

| shipped | reference |
|---|---|
| guard on `[[this+0x10]+0x14]` (AI()) and `[AI+0x20]` (m_pServer) | `if (AI() && AI()->m_pServer)` |
| `if (m_LastStartTick +0x1C > m_LastStopTick +0x20) goto compute;` else `if (m_LastStopTick > GetAITick()-2) goto compute; else return 0.0f` | `if ((m_LastStartTick > m_LastStopTick) \|\| (m_LastStopTick > AI()->GetAITick() - 2))` |
| `ecx = GetAITick(); eax = m_LastStartTick; ecx += 1 - eax`, then `imul 0x51EB851F / sar 7` and the sign fixup, then `fild` | `int Ticks = AI()->GetAITick() - m_LastStartTick + 1; return Ticks / 400;` |

Two independent facts: the two-condition guard with its very unusual "stop within two ticks"
clause, and the division. 0x51EB851F >> 39 is exactly 1/400, so the constant is the reference's
400 and not a near neighbour.

### `0x000D27C0` → `cai_action_is_expired` (high)

`CAI_Action::IsExpired()` (`AI_Action.cpp:762`): `!AI() || !AI()->m_pServer` → true;
`m_ExpirationTick (+0x18) == -1` → false; else `GetAITick() > m_ExpirationTick`.

Two independent facts: the three-statement body, and the table position — it fills `+0x50` of
forty-two of the forty-three action tables while the two virtuals after it (`+0x54` OnStart, `+0x58`
OnQuit) are the next two methods the reference declares. `m_ExpirationTick` is also the field every
action constructor stores 0 into (`ET_EXPIRED`).

### `0x000D2800` → `cai_action_on_start` (high)

`CAI_Action::OnStart()` (`AI_Action.cpp:781`): guard on AI()/m_pServer, then

```
if (m_LastStartTick (+0x1C) == ET_EXPIRED || GetAITick() - 1 > m_LastStopTick (+0x20))
{
    m_LastStartTick = GetAITick();
    if (m_iSpeech (+0x0A) >= 0)
        UseRandom(Reason, m_iSpeech, GetPriority());
}
```

The `Reason` CStr is the SEH-framed temporary the body builds at `[esp+8]` (table 0x00511238,
constructor 0x002F1380, destructor 0x002F1530) and passes to 0x000BC330 with the speech id — the
`#ifndef M_RTM` `GetDebugString()` assignment is stripped, so the string is empty but the object is
still constructed, which is why the frame and the destructor call are there.

Two independent facts: the statement sequence (including the "started within the last tick is not a
new start" clause), and the override relation — `CAI_Action_Hold::OnStart` (0x000DCB10) calls this
body first and then writes `GetIdleStance()` into m_OrgStance `+0x49`, which is exactly the
reference override's two statements.

One difference from the 2006 text: the reference's `m_bTaken = true;` has no counterpart here. In
this build the constructor initialises the byte at `+0x24` to 1, so `+0x24` is not m_bTaken and the
missing store is not evidence against the match; see the OnQuit row.

### `0x000D9370` → `cai_action_on_quit` (high)

`CAI_Action::OnQuit()` (`AI_Action.cpp:806`): guard on AI()/m_pServer, then
`if (m_LastStopTick (+0x20) <= GetAITick()) m_LastStopTick = GetAITick();`.

Two independent facts: this is the exact tail that `CAI_Action_Hold::OnQuit` (0x000DCB30, named in
this pass from its own table) inlines after its five statements, and it fills `+0x58` — the slot
Hold overrides — of the seventeen action tables that do not override it.

The final byte store is `[this+0x24] = 1`, where the reference sets `m_bTaken = false`. Recorded
rather than smoothed over: every action constructor also stores 1 there, so the shipped field is
not `m_bTaken`, and the name rests on the tick field, not on that byte.

### `0x000D98A0` → `cai_action_check_dead_is_valid` (high)

`CAI_Action_CheckDead::IsValid()` (`AI_Action.cpp:6731`).

| shipped | reference |
|---|---|
| `if ([this+0x30] == -1) { [AI+0x888].Global_SetCareAboutDeath((int8)[this+0x4C]); [this+0x30] = 0; }` through 0x000A0270 | `if (m_Dead.m_iVictim == -1) { pAI->m_KB.Global_SetCareAboutDeath(m_Relation); m_Dead.m_iVictim = 0; }` |
| the base `CAI_Action::IsValid` inlined (paused byte, 0x000D26F0, the server/interval test) | `if (!CAI_Action::IsValid()) return(false);` |
| `byte [this+0x50] \|\| 0x000A0FD0(AI+0x888) > 0 \|\| [this+0x30] > 0` | `(m_bFoundCorpse)\|\|(pAI->m_KB.NbrOfValidDead() > 0)\|\|(m_Dead.m_iVictim > 0)` |

Two independent facts: the two-step `m_iVictim == -1` handshake (which only this action performs),
and the class, which its table fixes: `0x004FB750` is installed by 0x000D93B0, which sets
m_Type = 3 (CHECKDEAD), m_TypeFlags = 0x60 (`TYPE_SEARCH|TYPE_DEATH`), m_Relation = 2 (NEUTRAL),
m_Dead.m_iVictim = -1 and m_MaxRange = 640.0f. The 2006 body's stealth-tension early-out and the
`m_CurPrioClass` test are absent from the shipped one; both are extra guards, not different
statements.

### `0x000DC730` → `cai_action_hold_on_take_action` (high)

`CAI_Action_Hold::OnTakeAction()` (`AI_Action.cpp:8502`).

| shipped | reference |
|---|---|
| `if (m_Stance +0x48 > -1) { if (m_Stance > [AI+0x720]) [AI+0x714].SetIdleStance(m_Stance) }` (0x00094240) | `if ((m_Stance > -1)&&(m_Stance > pAI->m_DeviceStance.GetIdleStance())) SetIdleStance(m_Stance);` |
| `test byte [this+0x4A], 1` (FLAGS_NOPOS) and `GetAITick() > m_UpdateTick +0x44` | `if (!(m_Flags & FLAGS_NOPOS)&&(pAI->GetAITick() > m_UpdateTick))` |
| `INVALID_POS(m_Destination +0x28)` → 0x000A4AF0 with `[AI+0x90]` and `[m_pGameObject+0xD8]`, `and byte [this+0x4A], 0xFD`, `byte [this+0x40] = 1` | `GetPathPosition(m_pGameObject)`, `m_Flags &= ~FLAGS_ATPOS`, `m_bPathPos = true` |
| else 0x000A4AF0 with `(m_Destination, -1, 10)` and the same FLAGS_ATPOS clear | `GetPathPosition(m_Destination, -1, 10)` then the same clear |
| `[this+0x34]` valid → `push 0xA; push -1;` 0x000A4AF0 → `OnTrackDir` | `if (VALID_POS(m_LookDir)) OnTrackDir(m_LookDir, 0, 10);` |

Two independent facts: the statement sequence, and the class, fixed by table `0x004FB900` and
constructor 0x000DBB70 (m_Type = 5 HOLD, m_TypeFlags = 8 TYPE_MOVE, two `CVec3Dfp32` at +0x28 and
+0x34, m_UpdateTick +0x44, m_Stance/m_OrgStance = -1 — the declaration order of `CAI_Action_Hold`).
Note the 2004 body stores `m_bPathPos = true` where the 2006 text stores a bool into
`m_Destination`).

### `0x000DCB30` → `cai_action_hold_on_quit` (high)

`CAI_Action_Hold::OnQuit()` (`AI_Action.cpp:8610`), line for line:

| shipped | reference |
|---|---|
| `if (m_Stance +0x48 != -1 && m_OrgStance +0x49 != -1) [AI+0x714].SetIdleStance(m_OrgStance)` | `if ((m_Stance != -1)&&(m_OrgStance != -1)) pAI->m_DeviceStance.SetIdleStance(m_OrgStance);` |
| `byte [this+0x49] = 0xFF` | `m_OrgStance = -1;` |
| three `FP32_MAX` dwords at `[AI+0x3E8]` | `pAI->m_PathDestination = CVec3Dfp32(_FP32_MAX);` |
| `call [AI vt+0x58]`, `dword [AI+0xA90] = 0` | `pAI->ResetPathSearch(); pAI->ActivateAnimgraph();` |
| `and byte [this+0x4A], 0xFD` | `m_Flags &= ~FLAGS_ATPOS;` (0x2) |
| the base `CAI_Action::OnQuit` inlined (0x000D9370) | `CAI_Action::OnQuit();` |

Two independent facts: the sequence with its 0xFD mask (`~FLAGS_ATPOS`) and the -1 stance reset,
and the same table/constructor as the TakeAction row.

### `0x000B0490` → `cai_core_perception_awareness` (high)

`CAI_Core::Perception_Awareness(int)` (`AICore.cpp:1364`).

| shipped | reference |
|---|---|
| `if (![this+0x1C] \|\| ![this+0x20]) return -1;` then `Object_Get (server slot +0x2D4)` → `if (!pObj) return -1;` | `CVec3Dfp32 ObjPos = GetBasePos(_iObj); if (INVALID_POS(ObjPos)) return CAI_AgentInfo::AWARENESS_INVALID;` |
| squared distance between `[this+0x1C]+0xD8` and `[pObj+0xD8]` | `(GetBasePos()).DistanceSqr(ObjPos)` |
| `if (Sqr([this+0x2F8]) > d2) return 3; return 0;` | `if (... < Sqr(m_Awareness)) return CAI_AgentInfo::SPOTTED; else return CAI_AgentInfo::NONE;` |

Two independent facts: the three return values are exactly the awareness enum of
`AI_KnowledgeBase.h:40-47` (`AWARENESS_INVALID = -1`, `NONE = 0`, `SPOTTED = 3`) — no other pair of
constants in that enum is (-1, 0, 3) in that order — and the receiver is a CAI_Core table member
(`+0x44` of all five AI core tables) whose m_pGameObject/m_pServer offsets match the already-named
`cai_core_handle_broken_lights`. The slot is one earlier than a count of the thirteen
speed/size getters preceding `Perception_Awareness` in the 2006 header would predict, so the slot
is corroboration here, not the source of the name; the body alone decides it.

## The twenty-eight refusals

Each row is the body fact that stopped the reading.

| VA | size | why it stays unnamed |
|---|---|---|
| `0x000E6010` | 60 | An action `OnQuit` shape: one class-specific store (`dword [this+0x34] = 0`) then the base OnQuit. Its constructor 0x000E5740 sets m_Type 0x13 and m_TypeFlags 0x20 (TYPE_SEARCH) — not the 2006 CLOSE flags — and two shipped tables carry type 0x13 (0x004FBE58 and 0x004FC080) while only one 2006 class sets CLOSE, so the 2004 enum cannot be aligned at 19. One field clear is one fact. |
| `0x000E5BE0` | 439 | Seven calls (0x000D5EB0, 0x0009EF60, 0x000C0AA0, 0x0009EDC0, 0x0009E830, 0x0009C460, 0x000BF5B0), the 10000.0f budget (0x0051925C), reads this+0x10/+0x2C/+0x30/+0x38 and the agent block AI+0x888. Reading: a sight/hearing pass with a time budget. No AICore.cpp body makes that sequence in that order; the two closest (Perception_Sight, HandleBrokenLights) differ in argument order, and the second is already named. |
| `0x000E5B90` | 75 | Base `CAI_Action::IsValid` inlined, then `return AI()->+0x34 == 0`. The byte at AI+0x34 is identified by no named body (the named neighbours anchor +0x1C, +0x20, +0x2F8, +0x304, +0x348, +0x364, +0x368), and its three tables carry shipped types 0x14/0x13/0x15 whose 2006 names are not fixed. |
| `0x000E0480` | 63 | `return CAI_Action::IsValid();` and nothing else, folded across the Look, Scan and 0x004FC080 tables. Four reference classes have exactly that one-line IsValid (Follow 7531, EscalateOdd 10801, Flee 12991, and PatrolPath's first half 8729). The body proves a method shape, never a class. |
| `0x000D5EB0` | 563 | Four stack arguments (`ret 0x10`), reads `[this+0x14]+0x20` (the world), the agent block +0x888, +0xCC/+0xD0 and 10000.0f; calls 0x0009EDC0, 0x000D5E20, 0x0009EE90, 0x0009BFE0, 0x0009C460. That is the sight/hearing path (0x9BFE0 returns NOTICED, 0x9C460 agent info), so Perception_Sight, Perception_Hearing and the InsideFOV pair all remain live candidates. |
| `0x000D4410` | 1998 | SEH-framed, twenty calls, walks the array at this+0xE4 clearing byte +0x25 and incrementing each entry's reference count, zeroes this+0xF8, then calls the behaviour/move helpers. OnRefresh, OnRefreshBehaviours and RefreshMechanics share this outline; nothing in the body picks one. |
| `0x000D0CF0` | 54 | Forwards to its own virtual +0x30 with `(0,0)`, then calls AI slot +0xF0 with four arguments and a `< 0x60` priority compare. The OnTrackPos/OnTrackDir/aim-command family; the argument registers are not recoverable, so which command it issues is not fixed. |
| `0x000CF570` | 666 | Its table 0x004FB120 is installed by the AI-type factory 0x000C8FA0 (which also installs 0x004FAC58/0x004FAE28/0x004FAFA8), so the class is one of the CAI_Core subclasses the 2006 tree does not declare. The body (an SP-relative volume test through 0x0009CD50 and 0x000AF900) matches no named reference method. |
| `0x000C9540` | 247 | Computes a 0..3 level through a jump table on a byte at AI+0x10 and passes it to `cai_core_set_stealth_tension` (0x000C9650), gated by byte +0x976 and the array at +0x894. GetStealthTension (AICore.cpp:19599) is the nearest reference body but walks the agent list and returns m_StealthTension; this body has no such loop, so which driver it is stays open. |
| `0x000BF840` | 60 | `if (!m_pServer \|\| !m_pGameObject \|\| ![this+0x1F4]) return false; if (_bStrict && !m_pGameObject->vt+0x9C()) return false; return true;`. IsValid(bool), IsActive and CanAttack all fit; the +0x9C slot and the +0x1F4 field are identified by no named body. |
| `0x000BF670` | 107 | `Object_Get(arg)` then the squared distance between the object's +0xD8 position and m_pGameObject's, FP32_MAX when either is missing. SqrDistanceToUs, the GetBasePos helpers and the distance half of IsValid(AgentInfo) all fit; no second fact. |
| `0x000BEC50` | 190 | Fills a 0x48-byte message on the stack (id 0x220 at +0x1C, word 0xFFFF at +0x28, a 12-byte payload, four arguments) and sends it through server slot +0x334. The message id is the whole discriminator and it is a bare immediate with no named body to read it against. |
| `0x000BE9C0` | 112 | Refreshes this+0x9EC from the tick, the global counter at 0x558418 and a rand-based offset (0x0009F150, 0x000BE8A0), stepping a level 0..3 from the counter's magnitude. Its only discriminator is a call to 0x000BE8A0, which is itself in this tranche and unnamed: two unnamed bodies cannot corroborate each other. |
| `0x000BE8A0` | 276 | Writes this+0x9E4 from its argument and this+0x9EC from GetAITick() plus `rand()*3.05e-5` scaled by 50/80/100 per a 0..3 switch, with a 10-tick floor and a 0x518F4C (100) ceiling. "Schedule the next X" — but AICore.cpp has several such schedulers (patience, hurt, search) using 50/100/80 in the same order; the body picks none of them. |
| `0x000BE670` | 552 | Long body cycling through 0x000B0EE0, 0x000C0AA0, 0x000C98E0, 0x000C0C90 and the CStr helpers, keyed on `this+0x3D8 % 10` and this+0x9CC, with 10000.0f. A periodic re-evaluation of the current target; no reference body matches statement for statement. |
| `0x000BE3A0` | 66 | `if (this+0x9CC == 4) return false; if (mode == 2 \|\| (mode == 3 && this+0x9CC != 3)) this+0x9D8 = GetGameTick(); this+0x9CC = mode; return true;`. A mode setter with a tick stamp; the +0x9CC/+0x9D8 pair is identified by nothing named, and the reference has no function with this three-branch stamp. |
| `0x000BDE60` | 128 | Calls its own virtual +0x64 for a position, then 0x000B1070/0x000B1130 with FP32_MAX and 0x7F7FFFFF, then forwards five arguments to virtual +0xF0. An aim/face command built from two path positions; AddAimAtPositionCmd and AddFacePositionCmd differ only in the virtual it ends in, which the table cannot settle. |
| `0x000BDE40` | 25 | `call [vt+0xF0]` with `(FP32_MAX, FP32_MAX, 1, 0, 1)`. Same family as the row above; the five-push order cannot be resolved against either candidate's parameter list. |
| `0x000BCB30` | 386 | Iterates the global object array at 0x55838C (count +4, data +0x18), skips 0x558394, tests 0x000BED40 and sends each remaining object a message through server slot +0x334, in three modes off the argument. The team/detect broadcast family; the message id is built in a local, never as an immediate. |
| `0x000BC780` | 315 | Four arguments (`ret 0x10`): stamps this+0x370 with `GetAITick()+10+rand()*20`, stores this+0x374 = 0x64A1, the mode at +0x37C, an object id word at +0x380/+0x382 and a 12-byte position at +0x384, refusing when +0x374 already holds 0x64A0/0x64A5/0x64A6/0x64A7. Those are object-message ids; without the message enum the queued command is not fixed. |
| `0x000B6DD0` | 1745 | The largest body in the tranche: constants 0.5, 4, -1, 0.2, 32, 12, a doubled destination, calls 0x000B2800/0x000A5730/0x000924D0. A move/steering step — OnMove, OnFollowPath and OnEscapeSequenceMove share the constants and none matches the full sequence. |
| `0x000B2C20` | 102 | Loops over the objects behind server slot +0x37C (Game_GetObject), comparing each element's +0x11C with `m_pGameObject->m_iObject (+0x138)`. "Is this bot one of them"; the array at +0x1E0/+0x18 and the id at +0x11C are anchored by no named body. |
| `0x000B2BC0` | 93 | The same loop against the argument. The two are halves of one predicate, and neither has a second fact. |
| `0x000B1F50` | 485 | Builds a 0x98-byte message on the stack (id 0x21F at +0x2C, word 0xFFFF at +0x38, a position, and the count 8 at +0x58) and sends it through server slot +0x334. Same reason as 0x000BEC50: the id is not readable against any named body. |
| `0x000B1E50` | 241 | Takes its own virtual +0x70 (a target), tests virtual +0x9C, reads a position through +0x94 and writes the 0.5f midpoint between it and this+0x2C to the output argument. Three unidentified virtual offsets. |
| `0x000B17F0` | 26 | `Object_Get(arg)` then 0x000B16B0 with `(this, the object)`. A two-step helper whose second half is unnamed and outside the tranche: one statement, one fact. |
| `0x000B1330` | 48 | `if (!m_pServer) return false;` then server virtual +0x134 with `(0, 0x26, 3, arg, arg)` (`ret 0x0C`). The slot and the constants 0x26/3 are unidentified; IsCharacter is the nearest reference shape but goes through a static call, not a virtual. |
| `0x000A81C0` | 48 | `if (p) { rc = p->m_RefCount (+4); p->m_RefCount = rc-1 (the xor/and-0x7FFFFFFF/xor idiom); if (!rc) { p->DeleteThis() (slot +0x10); holder->p = 0; } }`. The `TPtr` release-and-clear, folded across every instantiation: the template argument and the operator cannot be recovered, and the runtime callee (`object_delete_this`) is the same fact as the slot call, not a second one. |

## What the next tranche looks like

The rebuilt window holds twenty-eight of the pinned forty. The twelve names raise the named-callee
count of their callers, so twelve new rows enter ranks 281-320, and the named count over the
observed set moves from 658 to 670 (23.34%). Two structural lessons carry forward:

- **A table plus its constructor is a second fact.** The action pack made six names possible
  because each constructor records `m_Type` and the subclass defaults; the physics and window
  constructors of the last tranche failed because their tables answer `CReferenceCount` and their
  constructors were folded. Where a class has a registry record or a per-class constructor, look
  for it before reading the body.
- **The 2004 action enum drifts from the 2006 one somewhere before 19.** Type 5 is HOLD and type 3
  is CHECKDEAD, both confirmed by fields; type 19 is carried by two tables and its flags are
  `TYPE_SEARCH`, which no 2006 CLOSE has. Any future pass that names actions by type number
  instead of by body will be wrong in that range.

## Post-checks

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    959 fields 7 short 0 dupe-key 0  ok
csv audit                      : PASS

$ python3 tools/function_names/coverage.py --audit-disposition
disposition audit              : PASS

$ python3 tools/function_names/coverage.py --audit-classes
class-status audit             : PASS

$ python3 -m unittest discover -s tools/function_names/tests -q
Ran 22 tests
OK
```

`coverage.py --write` after the pass: 670 observed VAs named of 2,871 (23.34%), 959 symbol rows,
2,201 reviewed refusals, none deferred. `known_classes.csv` and `class-status-20261205.csv` were
rewritten by the same run and are byte-identical to their previous state (md5
`ec4b3d5921c2b05fca72168a973f520c` before and after), so the class view is unchanged.
`coverage-20261205.md` carries the new counts in both of its denominators and a new audit-trail row.
