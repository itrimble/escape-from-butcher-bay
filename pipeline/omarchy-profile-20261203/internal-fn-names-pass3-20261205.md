# Internal function names, pass 3: reference-body matches, 5 Dec 2026

Third read of the observed-but-unnamed set, applied to ranks 41-80 of the
callee-ranked list (each entry calling three already-named functions). Three of the
forty now carry a name. All three were decided by a reference body reproduced line for
line in the shipped code, not by callee shape: one static message-branch helper, one
3.5 KB client-effects update, and one four-guard predicate whose guard order and bit
constants survive compilation unchanged.

## The list

Built exactly as specified (three committed callpair files, owner = containing generated
function, callee must already be in `known_symbols.csv`, VA must be in the five dumps):

```
python3 - <<'EOF'
import sys, collections
sys.path.insert(0,'tools/function_names')
import coverage, name_from_profile as p
obs=coverage.load_dumps(); named={int(k,16):v for k,v in coverage.load_symbols().items()}
fns=p.load_functions(); starts=[f['start'] for f in fns]
...
EOF
```

The forty, in rank order: `0x001961C0 0x0017C800 0x00175C40 0x00169590 0x00161300
0x00159140 0x00146560 0x001405A0 0x0013C680 0x000CF810 0x000BF880 0x000BE3F0 0x000AEA20
0x000AD620 0x000ABAD0 0x00090120 0x0008DF30 0x00062630 0x000556A0 0x00054380 0x00049A30
0x00043350 0x00042D70 0x00042CB0 0x0003D3F0 0x00039FA0 0x00037680 0x004068D0 0x003EEA70
0x003D58A0 0x003CBC00 0x003A5D00 0x00363960 0x0033B8D0 0x00320440 0x002FBD90 0x002F4920
0x002F1600 0x002F0D10 0x0023E960`.

## Method, unchanged from pass 2

1. Shipped bodies read from `src/recomp/gen` between the generator's `Original:` bounds.
2. Every data address a body pushes is read back out of `game_files/default.xbe` at
   `va - 0xF380`; the float pool resolves the same way (0x518EF8 = 1.0f, 0x518F58 = 20.0f,
   0x518FE8 = 0.05f, 0x5191D8 = 3.5f double, 0x5191DC = 4.0f, 0x4EE5DC = 255.0f).
3. The reference body in `/tmp/sbengine` is compared guard by guard: same tests, same
   order, same constants. A header inline counts as the reference body.

## Result

| | |
|---|---|
| in the ranked tranche | 40 |
| named this pass | 3 |
| no unique reference match | 37 |

## The three, with the reference body

### `0x00159140` → `cwobject_character_evaldialogue_link_client` (high)

`void CWObject_Character::EvalDialogueLink_Client(CWObject_CoreData*, CWorld_PhysState*, const CWRes_Dialogue::CRefreshRes&)`,
`Source/P5/Projects/Main/GameClasses/WObj_CharDialogue.cpp:1189`. Static member, three
arguments, cdecl — which is what the shipped header says.

| shipped | reference |
|---|---|
| `test MEM8(_Res), 1` → return | `if(_Res.m_Events & (1 << EVENTTYPE_SUBTITLE))` (the enum value is 0) |
| `0x00151630(_pObj)` then null → return | `pCD = GetClientData(_pObj); if (!pCD) return;` |
| `0x00015090(pCD+0x688, 0x4EFBAB)` | `pCD->m_DialogueInstance.m_Subtitle != ""` — 0x4EFBAB resolves to the empty literal |
| object manager 0x557AA4, slot +0x20, push `SYSTEM` 0x4F0230, class tag 0x53A210 | `MACRO_GetRegisterObject(CSystem, pSys, "SYSTEM")` |
| `switch (*(pCD+0x6A4) & 3)`, 4 targets, jump table 0x159418 | `switch (m_SubtitleFlags & SUBTITLE_TYPE_MASK)` |
| case 0 → `[options.vt+0x190]("GAME_SUBTITLE_CASUAL", 0)` | `case SUBTITLE_TYPE_IDLE` (0), `GetValuei("GAME_SUBTITLE_CASUAL", 0)` |
| case 1 → `("GAME_SUBTITLE_INTERACTIVE", 1)` | `case SUBTITLE_TYPE_INTERACTIVE` (1), `GetValuei(..., 0)` — the only value that differs between the two builds |
| case 2 → `("GAME_SUBTITLE_FIGHTING", 0)`, `bl = 1` | `case SUBTITLE_TYPE_AI` (2), default 0, `bBattle = true` |
| case 3 → `("GAME_SUBTITLE_CUTSCENE", 0)` | `case SUBTITLE_TYPE_CUTSCENE` (3), default 0 |
| `[eax+0x38] * (bl ? 0x5191D8 : 0x518EF8)`, `cvttss2si` | `(int)(pDialogue->m_SubtitleRange * (bBattle ? 3.5f : 1))` — 0x5191D8 is 3.5, 0x518EF8 is 1.0 |
| message id 0x12008, `Msg.m_iSender = _pObj->m_iObject (+0x138)` | `OBJMSG_GAME_ADDSUBTITLE` = 0x12000 + 8; `Msg.m_iSender = _pObj->m_iObject` |
| `[pWPhysState.vt+0xA0]()` then `[+0x80](index, &Msg)` | `Phys_Message_SendToObject(Msg, Game_GetObjectIndex())` |

The four strings sit in the reference's case order with the same defaults but one: the
shipped INTERACTIVE case passes 1 where the reference passes 0, which is the only value
that moved between the two builds. The AI case is the only one that sets `bBattle`. The
branch after the early return tests event bit 0x40, writes `pCD+0x90` from `_Res+0xC`
behind a `ucomiss` guard — the `EVENTTYPE_SETHOLD` branch, `pCD->m_VoCap.SetHold(...)`.

Caveat: the shipped body and this source both keep the subtitle branch and the next event
branch (SETHOLD in the reference) inside one function, but the event bit moved — 0x40 in
the shipped build against bit 23 here — so the enum index is a revision difference, not a
structural one.

### `0x00146560` → `cwobject_character_char_evolve_client_effects` (high)

`void CWObject_Character::Char_EvolveClientEffects(CWObject_Client*, CWorld_Client*)`,
`Source/P5/Projects/Main/GameClasses/WObj_CharAnim.cpp:2093`.

| shipped | reference |
|---|---|
| entry: `esi = eax` (this), `[this+0x184]` non-null, then the inlined GetClientData walk against tag 0x53AB44, null → return | `pCD = CWObject_Character::GetClientData(_pObj); if (!pCD) return;` |
| `test MEM8(pCD+0xA40), 0x10` → copy 4 bits of `+0x9BD` into `+0x9DC..+0x9DF` | `if (m_Item0_Flags & RPG_ITEM_FLAGS_RPGMODELFLAGS) for (iModel<4) m_Item0_Model.SetFlags(iModel, GetItemModelFlag(0, iModel))` |
| `test MEM8(pCD+0xAC8), 0x10` → bits 4,5,6 → `+0xA64, +0xA65, …` | the same loop for `m_Item1_Flags`, `GetItemModelFlag(1, iModel)` |
| `xmm5 = 4-term dot(Q, pCD+0x378)`; if `< 0.0f` negate all four | `if (Q.DotProd(pCD->m_Cam_Rot) < 0.0f) { Q.k[0..3] = -Q.k[...]; }` |
| `[pWClient.vt+0x280]()` → `GetValuei("DEMOFILTERROT" 0x501E9C, 0x80, 0)`, then `("DEMOFILTERMOVE" 0x501E8C, 0x80, 0)` | `RotFilter = pUserReg->GetValuei("DEMOFILTERROT", 128, 0); MoveFilter = …("DEMOFILTERMOVE", 128, 0);` |
| `0x0016B8A0(..., RotFilter)` then `0x0016BA10(..., MoveFilter)` | `ModerateQuat(pCD->m_Cam_Rot, Q, pCD->m_Cam_dRot, RotFilter); ModerateVec3f(..., MoveFilter);` |
| three `[pCD+0x9C8/+0xA50/+0xAD8].vt+0x14(_pObj, _pWClient, tick)` with `MEMF(pCD+0x24)` (m_PredictFrameFrac) saved and zeroed | `Old = m_PredictFrameFrac; m_PredictFrameFrac = 0; m_Item0/1/2_Model.Refresh(_pObj,_pWClient,m_GameTick); m_PredictFrameFrac = Old;` |
| `if (…m_bIsPredicting…) { tick = (m_GameTick(+0x20) + m_iObject(+0x138)) & 7; if (tick == 0) { [pObj.vt+0x31C](Mat); … } }` | `if(!pCD->m_bIsPredicting) { … int Tick = (pCD->m_GameTick + _pObj->m_iObject) & Mask, Mask = 7; if(Tick == 0) { … Render_GetLastRenderCamera … }` |

The unpacking is the header inline verbatim: `GetItemModelFlag` at
`WObj_CharClientData.h:1466` computes `shift = (_iModel & 3) + ((_iItem & 1) * 4)`, which is
why item 0 occupies bits 0-3 and item 1 bits 4-6/7 in the shipped body. `0x10` is
`RPG_ITEM_FLAGS_RPGMODELFLAGS` (`WRPGItem.h:22`). `DEMOFILTERROT`/`DEMOFILTERMOVE` occur at
one site in this checkout (`WObj_CharAnim.cpp:2198-2199`), inside this function.

Caveat: the shipped body is 2,400 bytes and folds the local-player camera-bob branch into
inlined arithmetic; the reference version carries more MSCOPE blocks. The identifying
sequence — the two item-flag blocks, the quat sign flip, the two registry filters and the
mouth/text tail — is unique to this function.

### `0x0017C800` → `cwobject_player_is_predicted` (high)

`bool CWObject_Player::IsPredicted(CWObject_Client*, CWorld_Client*)`,
`Source/P5/Projects/Main/GameClasses/WObj_Player.cpp:52`. 99 bytes, four guards, one string.

| shipped | reference |
|---|---|
| `[esi.vt+0x228]() == 2` → return 0 | `if (_pWClient->GetRecMode() == 2) return false;` |
| `[edi+0x138] != [esi.vt+0x26C]()` → return 0 | `if (!IsLocalPlayer(_pObj,_pWClient)) return false;` — `IsLocalPlayer` is `m_iObject == Player_GetLocalObject()` (WObj_Player.cpp:45) |
| `test [edi+0x134], 0x10000` → return 0 | `if (_pObj->m_ClientFlags & PLAYER_CLIENTFLAGS_SERVERCONTROL) return false;` (the flag is `1 << CWO_CLIENTFLAGS_USERSHIFT`) |
| `[esi.vt+0x280]()` null → return 1; else `[+0x188]("NOPREDICT", 0, 0) == 0` | `pUserReg = Registry_GetUser(); bNoPredict = (pUserReg) ? pUserReg->GetValuei("NOPREDICT") : 0; return bNoPredict == 0;` |

`NOPREDICT` is read at nine sites in this source, but only this one combines it with the
rec-mode test, the local-player test and the `SERVERCONTROL` bit in that order. The
`sbb`/`xor` pair at 0x17C819 is the compiler's `!=` for the unsigned compare.

## No unique match: the search, per VA

- **0x00169590** — the strongest near miss in the tranche. The body reads
  `Registry_GetClientVar(iClient)->GetValuei("control_camera_assist", 0, 0)`,
  `("control_target_assist", 1, 0)`, `("control_cameramode", 1, 0)` in that order (defaults
  0, 1 and `PLAYER_CAMERAMODE_NORMAL` = 0x01, `WObj_Char.h:577`) — the
  only site for those three keys is `CWObject_Character::OnRefresh_Mechanics`
  (`WObj_CharMechanics.cpp:7153-7199`) — then folds them into `m_ExtraFlags` with the
  header's own bits: `|= 8` / `&= ~8` (ASSISTCAMERA, `M_Bit(3)`), `|= 0x10` / `&= ~0x10`
  (ASSISTAIM, `M_Bit(4)`), `&= 0xFFFFFFF8` then `| cameramode` (MASK 7 at SHIFT 0, both
  confirmed in `WObj_Char.h:166-172`). The tail re-implements the same function's weapon
  auto-unequip block. It is still not named: the reference function writes
  `pCD->m_ExtraFlags = extraflags` only at line 7405, after the hurt-sound and weapon
  blocks, while the shipped body compares and stores at 0x001696AC, immediately after the
  bit math, and it omits the reload-flags test that opens the reference body. Two
  separated blocks of a 300-line function are not a whole-body match, so the owner stays
  unpinned by this revision.
- **0x00090120** — `ELECTROSHOCK` (0x4F916C) with the electroshock duration test
  (`> 4.0f`, 0x5191DC) and the `GetSC()->GetSurface("ELECTROSHOCK")` attach is
  `WObj_CharRender.cpp:932-945` in `CWObject_Character::OnClientRender` (starts line 442),
  and the 3-slot `GetResource_Model` surface loop that follows matches too. But the shipped
  symbol is a thiscall with one stack parameter over 808 bytes and reads m_ElectroShockTick
  off the object (+0x168), where the reference is a 4-argument static that reads it off the
  client data. Different signature and field owner, so the block does not pin the function.
- **0x0008DF30** — `character` (0x4F5D48) is passed to `[pWServer+0x210.vt+0xAC]` and
  compared with `m_iSelection (+0x13C)`; the body otherwise dispatches on message ids
  0x225, 0x102, 0x101 and 3. The nearest reference sites (`WObj_SimpleMessage.cpp:372`
  `Selection_AddClass(Selection,"character")`, `CConstraintSystem.cpp:3775`) are commented
  out or inside constraint code with no matching message switch, so no message id could be
  tied to a body.
- **0x00363960** — `SYSTEM.TEXTURECONTEXT` (0x4F0F88) plus `LIGHT_PHONG1` (0x5144E4).
  `LIGHT_PHONG1` occurs once in this source, in `CXR_Model_BSP::OnPrecache`
  (`WBSPModel.cpp:2862`), but that function pushes `SPECIAL_ATTENUATION3`,
  `SPECIAL_NORMALIZE0`, `CUBENOISE_01` and the eight `SPECIAL_SPECULAR*` names as well, and
  none of those literals is in the shipped body. What the shipped body does instead is loop
  over an internal name array (`[esi+0x90]`, CStr pointers indexed 4 bytes apart) and call `[vt+0x4C](name)` then
  `[vt+0x30](id, 1, 1)` — a precache loop — with a CStr built at 0x00364674 through
  0x2F3810/0x4252B0. Same revision gap as the pass-2 survivors, no counterpart.
- **0x00320440** — carries `SYSTEM.TEXTURECONTEXT` but the body is a vertex/attribute
  builder writing 16-bit pairs at `esi+0..0xA`, `0xFF808080` at +0xC/+0x10 and a
  4-way `>> 0x1C` type switch. No reference function with that write pattern plus that
  literal was found; the context object fetch alone is not decisive.
- **0x003D58A0** — `SYSTEM.EXCEPTIONLOG` (0x4F25D8) with the localised
  `"\xA7cf00ERROR: "` (0x516820), an SEH frame, an object-manager lock and a CStr
  refcount dance. `CCException::LogThis` (`MRTC_Exception.cpp:422`) builds
  `CFStrF("ERROR: %s", …)` and calls `pLog->LogException(m_Info)`, but the shipped body
  calls 0x2F18D0/0x2F1530 after the class-message lookup and never reaches a `LogException`
  slot; the merged SEH wrapper means it is a handler, not LogThis, and no other function
  owns both literals.
- **0x003CBC00** — `"Expected a ')'."` (0x5161F0) does not exist in this source
  (`grep -rn "Expected a"` finds nothing), so the parser routine it belongs to cannot be
  identified here. The body is the `(`/`)`/`0x2E`/`0x2D` branch chain of a script
  expression parser driving 0x3C90F0 (peek), 0x3CB180, 0x3CC080, 0x3C9E80 and 0x3CC760.
- **0x003A5D00** — constructs message id 0x200C (0x415E10) and walks a 0x38-stride array
  off `_pObj+0x2C`, calling `[vt+0x28]` with a promoted double. `0x200C` is not an object
  message in `WObj_GameMessages.h`, and no reference function builds it with that walk.
- **0x00062630** — 111 bytes, dispatches message 0x81 and 0x1201A, and on 0x1201A calls
  the P4 status bar (0x00062790). That is the shape of a game-mod override, but the base
  handler it delegates to for every other id (0x0005C8A0) is unnamed, and the two ids do
  not match any `OnClientRenderStatusBar` caller in `WObj_GameMod.cpp`, so which class
  (DM, P6, a demo subclass) cannot be decided.
- **0x00042CB0** — 182 bytes, one direct call (0x00042B80) and no literal; two candidates
  remain after reading the body and nothing separates them.
- **0x00037680** — 252 bytes, no direct calls at all; all work is through three virtual
  slots. Shape only.
- **0x003EEA70** — 101 bytes calling 0x003EE840 once after two null checks on
  `[esi+…]`; the sound-context pair (`sound_ctx_voice_destroy`,
  `sound_ctx_voice_is_playing_index`) appears in its ranked callee set, but a 101-byte
  forwarding body gives no reference-order evidence.
- **0x002F1600** — 62 bytes, one virtual call at `+0x48` and a null test. Nothing to match
  against; naming it would be shape only.
- **0x002F0D10** — 257 bytes around `cstr_str`/`cstr_str_w` (0x2F3810 and friends) with an
  SEH frame; a string accessor, and this source has dozens with identical structure.
- **0x0023E960** — 108 bytes, `CTexture_Context` flag fetch (`0x559AB8`, `+0x2C`, bit 8)
  then an index into `0x55DB28`; no string, no distinctive constant.
- **0x0033B8D0** — 86 bytes: `[vt+0x90]()` plus 0x20, then `[+4]`. Shape only.
- **0x004068D0** — 400 bytes over the same two sound-context helpers as 0x003EEA70 but
  with no literal and no named callee to anchor the slot.
- **0x002F4920** — 480 bytes, `copy_vec3`/`copy_vec4` plus 0x4252B0 (a CRT import);
  a vector copy wrapper with no distinguishing test.
- **0x002FBD90** — 1,506 bytes, 13 `CStr`/memory helpers and no data literal; the
  MSCOPE-style statics are absent.
- **0x000CF810 / 0x000BF880 / 0x000BE3F0 / 0x000AEA20 / 0x000ABAD0 / 0x000AD620** — the
  server-side cluster (`cworld_servercore_*` callees only, 18-31 of them, 630-3,325 bytes).
  Each is a message/refresh switch over ids in the 0x10xx range; none carries a string or a
  unique constant, and the reference equivalents are spread across `WObj_Game*.cpp`
  handlers with per-class copies of the same switch. `0x000AD620` is the closest to
  nameable — it builds one `CWObject_Message` (0x1D4030) and sends it — but the id it
  builds is a register value, so the message cannot be read from the body.
- **0x00043350 / 0x00042D70 / 0x0003D3F0 / 0x00039FA0 / 0x00049A30 / 0x00054380 /
  0x000556A0 / 0x0013C680 / 0x001405A0 / 0x00161300 / 0x00175C40 / 0x001961C0** — the
  remaining client-side overrides. Each was read to its end: callee sets are
  `GetResource_Model` + a renderer, or `GetClientData` + a message constructor, with stack
  sizes and dirty-flag masks as the only immediates. The one repeated pattern
  (`0x0002B9F0` then `0x00043E50`, in 0x0013C680, 0x00049A30, 0x00042D70) is
  `GetResource_Model(i)->Render...` and occurs in more than a hundred reference sites, so
  the callee order cannot separate them. Naming any of these would be shape only.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    665 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11927 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    275 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS
```

`coverage.py --write` after the pass: 384 observed VAs named of 2,871 (13.38%), 665 symbol
rows, reconciliation OK, 230 registry classes unchanged, 2,487 rejected of which 42
reviewed and refused.

All three VAs are generated function starts and appear as `named` in the disposition table:

| VA | generated body | disposition |
|---|---|---|
| 0x00159140 | `src/recomp/gen/recomp_0018.c:19430` | `named,…cwobject_character_evaldialogue_link_client` |
| 0x00146560 | `src/recomp/gen/recomp_0017.c:44048` | `named,…cwobject_character_char_evolve_client_effects` |
| 0x0017C800 | `src/recomp/gen/recomp_0018.c:92208` | `named,…cwobject_player_is_predicted` |

Files changed:

- `tools/function_names/known_symbols.csv` — three rows appended (665 rows, 7 fields, no
  duplicate VAs or names).
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated by
  `coverage.py --write`.
- `pipeline/omarchy-profile-20261203/class-status-20261205.csv` — regenerated.
- `pipeline/omarchy-profile-20261203/internal-fn-names-pass3-20261205.md` — this report.

## What this pass adds to the queue

- Two of the three came from a `.cpp` member and one from a 99-byte predicate; both the
  DEMOFILTER pair and the subtitle-option quartet were found by reading strings back out of
  the XBE, so the `-0xF380` mapping keeps paying.
- The `control_camera_assist` / `control_target_assist` / `control_cameramode` trio is the
  best-anchored unnamed body in the tranche. It needs the shipped build's revision of
  `WObj_CharMechanics.cpp`, not a better reading of this one.
- The rest of the tranche is dominated by client/server message switches whose ids are
  computed, not immediate: those need a message-id map for the shipped build (the
  `OBJMSG_*` enum in this checkout is already out of step, e.g. `EVENTTYPE_SETHOLD` at bit
  23 where the shipped body uses bit 6).
