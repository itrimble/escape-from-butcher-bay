# The physics-object handler family: dispatch tables, 2026-12-05

The callee tranche (`callee-tranche2-20261205.md`, ranks 121-160) refused twelve bodies as "the
physics-object message handlers" because all twelve open the same way — `Object_GetCD`, then
`Phys_GetInterface` (the three-byte `mov eax,ecx; ret` at `0x0004F8C0`, reached as slot `+0x6C`),
then a virtual on the returned physics model — and "the reference tree has hundreds of
`OnMessage`/`OnClientMessage` bodies with that opening". This pass applies the method that
unlocked `CWObject_GameCore::OnMessage` at `0x0005B4C0`: settle the switch from the compiler's own
dispatch tables instead of reading the case code and hoping a literal names it.

One name comes out of the family, and it is the largest body in it: `0x0016C200` is
`CWObject_Character::OnMessage`. The other thirty-two are refused, and the tranche's label turns
out to be wrong for thirty-one of them: they are object and physics-model accessors, predicates
and snapshot helpers that *read* the message record, not handlers that dispatch on it.

| | |
|---|---|
| work list (observed, unnamed, shares the opening) | 33 |
| carry a compiler dispatch of any kind | 5 |
| carry a message-id dispatch | 2 |
| named | 1 |
| refused, with the fact that blocks each | 32 |
| `known_symbols.csv` rows appended | 1 (927 -> 928) |
| observed VAs named | 638 -> 639 |

## The work list

Built exactly as specified:

```
python3 - <<'EOF'
import sys, collections
sys.path.insert(0,'tools/function_names')
import coverage, name_from_profile as p
obs=coverage.load_dumps(); named={int(k,16):v for k,v in coverage.load_symbols().items()}
...
EOF
```

The script returns 33 VAs, not the twelve the tranche listed: the same opening also appears in
`Object_GetCD` callers that the tranche did not reach because their callee sets were two names
instead of three. Ranked by address:

`0x00039AF0 0x00048280 0x00051080 0x0008DF30 0x00095B70 0x00099630 0x00099B90 0x0009A4A0
0x0009B490 0x0009CD50 0x0009CE20 0x0009EDC0 0x0009EE90 0x000ABAD0 0x000AD620 0x000AF900
0x000AFB90 0x000B0490 0x000B0EE0 0x000B17F0 0x000B1B30 0x000B2B40 0x000BDEE0 0x000BE3F0
0x000BF670 0x000C0AA0 0x000C9420 0x000CF570 0x000D5E20 0x000D7C50 0x000E5BE0 0x00140900
0x0016C200`.

## Method

1. For every VA, the generated body was scanned for the two shapes an MSVC switch compiles to:
   `movzx r, byte ptr [r + T]` followed by `jmp dword ptr [r*4 + J]` (sparse: `sub eax, BASE`
   then a byte table), or a bare `jmp dword ptr [r*4 + J]` (dense: the id *is* the index). Both
   appear in the generated C as `ZX8(MEM8(reg + T))` and `MEM32(reg * 4 + J)`.
2. Every table address was resolved through the image with the `Original:` bounds of the body:
   `.text` 0x11000-0x44464C at bias 0x10000, `.rdata` 0x4EE380+ at bias 0xF380, `.data`
   0x536CC0+ at bias 0xECC0. All fourteen tables below are in `.text` next to their function,
   which is what this compiler does for a function-local switch table.
3. The base id was read from the `sub`/`add 0xFFFFxxxx` immediately before the table read, then the
   table was dumped entry by entry and each id mapped to its case target. The case target is the
   authority: the recompiler's `/* switch: N entries, M targets */` comment lists the *distinct*
   targets in ascending address order, not in table order, so the image was re-dumped for every
   one of them (that trap is what the first draft of this pass got wrong on `0x0016C200`).
4. Each case body was then read for what it does to the object, and the case set matched to a
   2006 handler. Where a body's ids agree with `WObj_Messages.h` the id is a second fact; where
   they do not (the primitive block here does not: `OBJMSGBASE_MISC + 0x0` is 0x16 in this
   build, and the game-message block is numbered differently again) only the payload counts.

## The one name

### `0x0016C200` -> `cwobject_character_on_message` (high)

`aint CWObject_Character::OnMessage(const CWObject_Message& _Msg)`,
`P5/Projects/Main/GameClasses/WObj_CharMsg.cpp:66`. 17,732 bytes, 4,729 instructions, thiscall
with one parameter (the message pointer), SEH frame, `and esp, -8`.

The prologue is a message handler's and nothing else's: `[esi+0x410]` — a member interface —
gets slot `+0x130` offered the message first, and the function returns that answer when it is
non-zero; the rest of the body is a switch on `[msg]`.

**Recovered id map.** Two levels. Direct compares cover the ids the compiler pulled out of the
table; the tables cover the rest.

Direct compares (`cmp eax, ID` -> target):

| id | target | payload |
|---|---|---|
| 0x106 | 0x0016CAC3 | `Physics_Kill(m_Param0, m_iSender)` |
| 0x1000 | 0x0016CBC3 | `ClientFlags() = (m_ClientFlags | m_Param0) & ~m_Param1` |
| 0x1009 | 0x0016CD5F | — |
| 0x100B | 0x0016CDBE | — |
| 0x100C | 0x0016CCA3 | — |
| 0x100D | 0x0016CD80 | — |
| 0x100E | 0x0016CDE9 | AI control toggle |
| 0x102D | 0x0016DDBE | `100 * Health / MaxHealth` |
| 0x1061 | 0x0016EDF4 | `OnCharUpdateItemDesc(msg, pCD)` |

`0x2000` (RPGOBJ base) also has its own compare at `0x0016EE12`.

Table 1 is the sparse primitive block: `eax - 0x20`, byte table at **0x170770** (227 bytes,
ids 0x20-0x102), jump table at **0x170744** (11 entries). Dumped from the image:

| id | case | target |
|---|---|---|
| 0x20 | 0 | 0x0016C2A6 |
| 0x21 | 1 | 0x0016C3A6 |
| 0x25 | 2 | 0x0016C3FB |
| 0x32 | 3 | 0x0016C508 |
| 0x36 | 4 | 0x0016C37B |
| 0x37 | 5 | 0x0016C761 |
| 0x88 | 6 | 0x0016CA72 |
| 0x89 | 7 | 0x0016CAA5 |
| 0x101 | 8 | 0x0016C4CF |
| 0x102 | 9 | 0x0016C49F |
| else | 10 | 0x00170704 |

Tables 2-5 are dense jump tables over the 0x1000 block, each preceded by its own `sub`:

| base | jump table | entries | first targets |
|---|---|---|---|
| 0x1009 | 0x170854 | 5 (0x1009-0x100D) | 0x1009->0x16CD5F, 0x100B->0x16CDBE, 0x100C->0x16CCA3, 0x100D->0x16CD80 |
| 0x100F | 0x170868 | 30 (0x100F-0x102C) | 0x100F->0x16DD9C, 0x1011->0x16D387, 0x1014->0x16D8E2, 0x1015->0x16D1F6 |
| 0x102E | 0x1708E0 | 50 (0x102E-0x105F) | 0x102E->0x16E82D, 0x102F->0x16EB85, 0x1030->0x16E883, 0x1032->0x16EC3A |
| 0x1062 | 0x1709AC | 83 (0x1062-0x10B4) | 0x1062->0x16F27D, 0x1063->0x16F394, 0x1066->0x16F08E, 0x1067->0x16F3F1 |
| 0x6604 | 0x170AF8 | 7 (0x6604-0x660A) | 0x6604->0x1706F0, 0x6605->0x170531, 0x6606->0x1703E0 |

So the body dispatches 0x20-0x102, 0x1000-0x10B4 and 0x6604-0x660A: primitives, the whole
player/character block and the 0x6604 custom block, with 0x2000 handled by its own compare.

**Case payloads, four of them read against the reference.** In the 0x1000 block this build's ids
agree with `WObj_CharMsg.h` (0x1000 `OBJMSG_CHAR_SETCLIENTFLAGS`, 0x100E `OBJMSG_CHAR_AICONTROL`,
0x102D `OBJMSG_CHAR_GETHEALTHPERCENT`, 0x1061 `OBJMSG_CHAR_UPDATEITEMDESC`, and 0x106
`OBJMSG_PHYSICS_KILL` in the shared block), so for these five the id, the table entry and the
payload all agree. The payload is still what is quoted, because the id alone would also fit any
handler that forwards these messages.

1. `0x106` -> `0x0016CAC3`:
   ```
   edx = MEM32(ebx + 4);            /* m_Param0 */
   ecx = (int32_t)SMEM16(ebx + 0xC);/* m_iSender, int16 */
   PUSH32(esp, edx); eax = esi; call 0x0015FA00;
   ```
   `WObj_CharMsg.cpp:1093`: `case OBJMSG_PHYSICS_KILL: return Physics_Kill(_Msg.m_Param0,
   _Msg.m_iSender);` — the argument order, the sign-extended sender and the `ret 4` all match.

2. `0x102D` -> `0x0016DDBE`:
   ```
   edx = MEM32(esi + 0x1E4);   /* Char() */
   eax = MEM32(edx + 0x20); eax = MEM32(eax + 0x18);
   ecx = SMEM16(eax + 2);      /* MaxHealth */
   eax = SMEM16(eax);          /* Health */
   eax = eax * 0x64; idiv ecx;
   ```
   `WObj_CharMsg.cpp:2824`: `int MaxHealth = Char()->MaxHealth(); int Health = Char()->Health();
   return 100 * Health / MaxHealth;` — multiply by 100 then divide, in that order, with
   MaxHealth as the divisor.

3. `0x1000` -> `0x0016CBC3`:
   ```
   MEM32(esi + 0x1CC) |= 1;
   ecx = (MEM32(esi + 0x134) | MEM32(ebx + 4)) & ~MEM32(ebx + 8);
   MEM32(esi + 0x134) = ecx;
   ```
   `WObj_CharMsg.cpp:1082`: `ClientFlags() = (m_ClientFlags | _Msg.m_Param0) & ~_Msg.m_Param1;`
   — and the extra `|= 1` at `+0x1CC` is the "client flags have been set once" latch the 2004
   build keeps for the client, which is why this case is not a pure two-line store.

4. `0x100E` -> `0x0016CDE9`:
   ```
   flags = MEM8(esi + 0x200);
   bit = (param0 == 1) << 2;
   MEM8(esi + 0x200) = flags ^ (bit & (flags ^ (bit & ...)));   /* sets bit 2 to (param0==1) */
   if (bit) MEM8(esi + 0x200) |= 8;                             /* ClientFlags |= SERVERCONTROL */
   if (MEM32(esi + 0x410)) ...                                   /* m_spAI->m_Script */
   ```
   `WObj_CharMsg.cpp:2736`: the `m_bAIControl` toggle (`(param0 == 1)`), the
   `PLAYER_CLIENTFLAGS_SERVERCONTROL` set, and `m_spAI->m_Script.Clear()` behind the same
   non-null test. The bit-twiddling is the compiler's `m_bAIControl = (x == 1)` bitfield store.

**Why not the neighbours.** `CWObject_Character::OnMessage` had no name; the two
`cwobject_character_on_client_message` rows already in the table (`0x0017B840`, `0x00148400`) are
a different virtual: `OnClientMessage` is thiscall with three parameters
`(CWObject_Client*, CWorld_Client*, const CWObject_Message&)` and this body has one.
`CWObject_CharPlayer_P6::OnMessage` (`WObj_CharPlayer_P6.cpp:450`, five cases) and
`CWObject_Spectator`/`CWObject_SpectatorIntermission` are small handlers that fall through to the
base; the case set above is the base's. The five-line `Char()` accessor (`+0x1E4`) and the AI
interface at `+0x410` are the same members the reference base implementation touches.

## The four other bodies that carry a dispatch, and why they stay open

### `0x0008DF30` — message handler, case set matches no single 2006 body

1126 bytes, thiscall 1 parameter. Compare chain (no table: the ids are sparse enough that the
compiler emitted tests): 0x101, 0x102, 0x110, 0x225, 3, 0x100B, 0x5002, 0x12005, default ->
`0x0008C6A0`.

The payloads: `0x101` and `0x102` require `m_DataSize == 0x1C` and `0x38`; `0x100B` spawns a
latched object (`MEM8(this+0x248) |= 1`, call `0x0008D920(sender)`, clear the bit on return);
`0x110`/`0x225` walk `m_pWServer->Object_GetCD(m_Param0)` and gate on `MEM8(obj+0x25) & 4` and
`SMEM16(obj+0x13C)` against a class id resolved by name string `0x4F5D48` through
`GetMapData()+0xAC`; the `0x225` case also builds message `0x103B` and sends it through
`[wserver+0x334]`.

Two readings fit and neither is alone: `CWObject_Destructable` (payload sizes, `+0x248` latch)
and `CWObject_WorldGlassSpawn` (`GetMapData` class-name test, `0x5002`). `CWObject_Object::
OnMessage` is ruled out on the first line — the 2006 body opens with
`if (m_Root.m_Flags & FLAGS_DESTROYED) return 0;` and the shipped one does not — and on the case
set, which has no hook-matrix cases. What would settle it: the class declaration of the member at
`+0x248` or the id `0x12005`, neither of which any body states.

### `0x00051080` — a selection broadcast, not an object handler

929 bytes, thiscall 3 parameters. Switch on `SMEM8(this+0x20)` with six targets
(jump table 0x51424, entries at `0x510E7 0x51108 0x51130 0x51150 0x51293 0x512ED`). It
constructs a `CWObject_Message` on the stack (`0x001D3FB0`), fills it per case and sends it to
every member of a selection (`this+0x1C` -> slots `+0x37C`, `+0x8C`, `+0x94`, `+0x334`), recursing
through its own address at `0x00051286`. It is a broadcast driver; the switched value is a
per-call mode (six message shapes), not an object message id, and `this` is a selection container,
not a `CWObject_CoreData`.

### `0x000AF900` and `0x000AFB90` — a physics-model type switch

Both open with the family's chain (`[this+0x1C]` object, `[this+0x20]` world server, `+0x2D4`
`Object_GetCD`, then `+0x70` and `+0x8C`, then a third slot) and both end in a dense switch on a
value the physics model returns from slot `+0x88`, bounded `cmp eax, 6`:

- `0x000AF900`: jump tables `0xAFB3C` (21 entries, used 0..6), `0xAFB58` (14), `0xAFB74` (7);
  cases write `XMM_SCALAR(MEMF(0x53A5D0..0x53A600))` and multiply the caller's float by it.
- `0x000AFB90`: jump tables `0xAFDC4` (21), `0xAFDE0` (14), `0xAFDFC` (7); same shape, plus
  `0x0009CE20`, `0x0009EDC0` and `0x000B1810` on the object.

The discriminator is a *model* value (0..6) read through the interface, not a message id: no
message record is touched anywhere in either body. They are per-material float selectors on a
physics model. Refused: the switch identifies the operation's *domain*, not one method, and the
0..6 enum is not in the 2006 tree under a name I can check.

## The twenty-eight with no dispatch at all

These carry no table and no compare chain on a message id. The switch the tranche's label
promised is simply not in the body; each is one of the following, read at the `Original:` range.
The middle column is what the body does in one line; the last is why it cannot be named.

| VA | what the body is | why it stays open |
|---|---|---|
| `0x00039AF0` | 7-argument body: `0x0003DD20`/`0x00308110` matrix work, four helpers | no message record, no switch; the 7-argument reference candidates are several |
| `0x00048280` | 225 B: `RailHandler` read through slot `+0x1C4`, stored at `+0x1EE` | one fact (the key name), the consumer is outside the body |
| `0x00095B70` | 178 B predicate: `[this+0xC]`, `Object_GetCD`, `+0x70`, `+0xB4`/`+0xB8`, compares the model result with `[this+0xC]` | predicate, not a handler; the compared model slot fixes no name |
| `0x00099630` | 325 B: `IsClient` at `+0x128`, then `+0x2D4`/`+0x70`/`+0xB8`, reads `+0x14`, `+8` | same |
| `0x00099B90` | 151 B twin of `0x00095B70` with `+0x28` where that one reads `+0x128` | same |
| `0x0009A4A0` | 561 B: two interfaces, `0x00172120`/`0x00172140`, CStr traffic | two readings (release pair / attribute copy) |
| `0x0009B490` | 207 B: `[model+0x128]` then `0x000BF840`, `0x000D82A0` | the dirty/queue helper is unnamed |
| `0x0009CD50` | 138 B: copies `+0xD8..0xE0` into three vec3s at `+0x14`/`+0x2C`/`+0x38`, sets bit 8 at `+9` | snapshot/reset helper; several reference bodies do exactly this |
| `0x0009CE20` | 36 B: three stores, no call | too small to have a unique reference |
| `0x0009EDC0` | 194 B: `+0x2D4` then `+0x9C` and four helpers | wrapper; the wrapped slot is unnamed |
| `0x0009EE90` | 136 B: same helper trio as `0x0009EDC0`, one argument | as above |
| `0x000ABAD0` | 2883 B character tick body | refused in `combined-match-20261205.md` (two reference functions fit) |
| `0x000AD620` | 843 B: builds and sends a message, `build_vec3_pair` | a relay; no immediate and no own field |
| `0x000B0490` | 172 B: `+0x2D4`, `+0x70`, one store | forwarder |
| `0x000B0EE0` | 44 B: `Object_GetCD`, `+0x70`, tail-jump `+0x8C` | four-step forwarder, no discriminator at all |
| `0x000B17F0` | 26 B: `0x000B16B0` and return | thunk |
| `0x000B1B30` | 256 B: two `Object_GetCD` calls, dispatches `+0x90`, `+0x6C`, `+0x8C` | two objects; which is the message one is not in the body |
| `0x000B2B40` | 63 B: `+0x9C` then the interface release `0x001720D0` | forwarder |
| `0x000BDEE0` | 176 B: `+0x64`, `+0x100` twice, `0x00172110`/`0x000B1DD0`/`0x000BDE60` | no literal, no constant |
| `0x000BE3F0` | 630 B: CStr traffic plus calls into `0x000B0EE0`/`0x000C0AA0` | the strings name a decision, not the operation |
| `0x000BF670` | 107 B: `+0x2D4`, one store | forwarder |
| `0x000C0AA0` | 289 B: `+0x2D4`, `+0x70`, several stores | stores only |
| `0x000C9420` | 273 B: reads `+0x128` and `+0x20`, calls `0x0009EDC0`/`0x0009BFE0`/`0x0009C2B0` | as `0x0009B490` |
| `0x000CF570` | 666 B: `0x0009CD50`, `0x0009EDC0`, `0x000AF900`, `0x000B17F0` | a driver over unnamed helpers |
| `0x000D5E20` | 140 B: `[edi+0x14]+0x888` through `0x0009EDC0`, then `+0x2D4`/`+0x70`/`+0x9C` | the `+0x888` bias is not a constant the reference states |
| `0x000D7C50` | 738 B: clears `+0xA8`/`+0xA4`, walks two CArrayData members, compares `+0x38` with 0x7F/0x7E | two readings (animation-event flush / script drain) |
| `0x000E5BE0` | 439 B: `0x0009C460`, `0x0009E830`, `0x0009EDC0`, `0x000BF5B0` | unnamed helper fan-out |
| `0x00140900` | 1970 B: `0x00151630`, `0x0016BD90`, message constructor | the two helpers are unnamed |

## What the family actually is

The shared opening is real, but it is an *accessor* chain, not a handler prologue: every member
resolves `m_pWServer->Object_GetCD(id)`, then a model through `+0x70`, then the physics interface
through the identity `Phys_GetInterface` at `+0x6C`, and then calls a physics-model slot. A
handler that dispatches on `_Msg.m_Msg` reads `[msg]` before it does any of that; only
`0x0016C200` and `0x0008DF30` in this set do. The other thirty-one start at the object and never
look at the message id, which is exactly why the tranche could not separate them: there was
nothing to separate them *with*.

The corollary matters for the next pass: "shares the opening" is not a family. A body belongs in
a handler family when its first instructions read the message id and index a table; that test is
cheap (one regex for `ZX8(MEM8(reg + T))` and `MEM32(reg*4 + J)`) and it would have cut this work
list from 33 to 2 before any code was read.

## Verification

```
python3 tools/function_names/coverage.py
  total recompiled functions : 24912
  observed (five dumps)      : 2871  (11.52% of total)
  named                      : 639  (22.26% of observed)
    symbol rows in the table  : 928  (289 name functions the dumps never saw)
  rejected                   : 2232  (77.74% of observed)
  named + rejected == observed: True
  reconciliation             : OK
```

`python3 tools/function_names/coverage.py --audit-parser` prints
`pause 548, move 442, interact 449, attack 818` and PASS; `--audit-csv` PASS; `--check` exits 0.
`python3 -m unittest discover -s tools/function_names/tests` runs 22 tests OK.

`known_symbols.csv`: 928 rows, 7 fields each, no short row, no duplicate VA. `0x0016C200` is a
generated function start in `name_from_profile.load_functions()` (`recomp_0018.c`, `Original:
0x0016C200 - 0x00170744`).

One correction worth recording: the recompiler's `/* switch: N entries, M targets */` comment
lists distinct targets in ascending address order, not in table order. A sparse switch whose
table order differs from that order (this one does, entries 1-9) will be mis-mapped if the
comment's `if` chain is paired with the byte-table values positionally. That is how the first
draft of this pass assigned the 0x101/0x102 cases to each other's bodies; the jump table has to
be dumped from the image.
