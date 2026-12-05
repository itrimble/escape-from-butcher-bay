# Review queue, pass 2, and the four classes' last observed slots — 2026-12-05

The first queue pass read the forty highest-scoring rows and named twelve. This pass reads the
thirty that were left (rows 41–70, scores 3 and 2) and the six observed-unnamed slot rows in
`CWClient_Mod`, `CWorld_ClientCore`, `CWorld_ServerCore` and `CWServer_Mod`. One queue row and
one of the four slot addresses clear the bar. The rest are recorded here with the two readings
that fit each body, so the next reviewer starts from the collision rather than from scratch.

| | |
|---|---|
| queue rows read | 30 |
| queue rows named | 1 |
| part B slot rows attempted | 6 (4 distinct addresses) |
| part B addresses named | 1 (`+0x320`, both server tables) |
| extra names from the twin comparison | 2 (`+0x328`, `+0x32C`, not observed) |

## The matchers, rerun first

Each of the three committed matchers was rerun to a scratch path before a body was opened.

- `string_match.py`: 2,407 unnamed observed bodies searched, 63 with a distinctive literal;
  exactly one proposal at medium or better, and it is in the queue — `0x000AF720` as
  `CAI_Core::HandleBrokenLights` on `Broken light`. Taken after a line-for-line read.
- `const_match.py`: five proposals (`0x00042CB0`, `0x00049D80`, `0x001B01D0`, `0x001C5B90`,
  `0x003FDEB0`), none of them a queue row.
- `combined_match.py`: three accepted rows (`0x0013DAF0`, `0x00315A20`, `0x00202960`), none of
  them a queue row.

So the literal and constant halves of the evidence were spent before this pass began: the
remaining rows carry one literal each that no 2006 function reproduces, or one pair of common
constants. Everything below is a body reading.

## The queue row that names

**`0x000AF720 cai_core_handle_broken_lights`** — `CAI_Core::HandleBrokenLights`
(`AICore.cpp:875`), high. The body is the reference function in order: it asks `this+0x888` for
the broken-light position (`0x000A00B0`), bails on an invalid position, a null `m_pGameObject`
(`+0x1C`), `m_StunTimeout` (`+0x9E8`) or a paused script (`0x000C0AA0` then `0x0009EDC0`),
takes the closest player and adds an agent (`0x0009E830`), squares the distance from the
object's base position (`+0xD8`) to the sound and compares it with `m_HearingRange` (`+0x304`),
accepts at most `1` (NOTICED) from `0x0009BFE0`, pauses `SEARCH_START` for `15.0f` through
`0x002F1030`, raises `Broken light` (`0x4FAB78`) through `0x000BC330` at the suspicious level,
then sets awareness (`0x0009C630`) and copies the sound position into the agent at `+0x38`. It
is called only from `0x000BF880`, the AI tick that also calls the other `CAI_Core` handlers.

## The twenty-nine rejects

Every row was read as a body: prologue, literal sites, constant compares, virtual slots called,
direct callees, and the caller set. The column on the right is the pair of operations the body
supports equally well.

### The script compiler's five scanners (3)

The 2004 listener has five bodies in the `0x003C90F0`–`0x003C95B0` band that share one
prologue, one `Unexpected end of script.` / `Error in grammar.` error path and one cursor at
`this+0xB8`/`+0xBC`. The 2006 tree has no equivalent (its script compiler was rewritten), so no
reference body can separate them.

| VA | what the body does | readings that collide |
|---|---|---|
| `0x003C90F0` | skips bytes `<= 0x20`, then `//` to end of line and `/* */`; sets `this+0xBC` at end of source | whitespace/comment skipper **vs** the first half of the token reader at `0x003C9310`, which repeats exactly this loop before collecting an identifier |
| `0x003C9240` | skips a `/* */` at the cursor, advances one character and stores the consumed byte at `this+0xC8` | `NextChar`/advance **vs** `0x003C9520`, which skips spaces, toggles the quote flag at `+0x2C9` and returns the previous character |
| `0x003C9310` | the same skip as `0x003C90F0`, then collects `[0-9A-Za-z_]` into `this+0xC9` and NUL-terminates | token/identifier reader **vs** `0x003C95B0`, 345 bytes against 524, which also skips spaces and collects an identifier but is called from `0x003C8E30`, a different entry |

`0x003C9520` and `0x003C95B0` themselves are not queue rows; they are named here because they
are what makes the three queue rows ambiguous.

### Debug renderers and texture/vertex plumbing (2)

| VA | evidence | readings that collide |
|---|---|---|
| `0x0033B990` | `SPECIAL_WIREGREEN` (`0x512BA4`); builds a `CRC_Attributes` (`0x003BE3C0`, `0x003BE480`) and renders through `0x003BF2A0` between two `0x00333BE0` calls, then decrements the debug depth at `0x559B3C` | a debug wire-line draw with the green wire material **vs** the begin/end half of a debug-render pair (the two `0x00333BE0` calls bracket the whole body) |
| `0x00320440` | `SYSTEM.TEXTURECONTEXT` (`0x4F0F88`), descriptor `0x545BD4`; reads element descriptors at `+0xE`, `+0x8`, `+0x7`, `+0xC`, `+0xD` and fills a 0x1C-byte record | vertex-declaration builder **vs** vertex-format converter; its five callers are unrelated loaders, so the caller does not fix the role |

### Console text and small lookups (4)

| VA | evidence | readings that collide |
|---|---|---|
| `0x002EF570` | `<NULL>` (`0x4F41F8`), width/size arguments, a space-fill loop before and after the text and a buffer bound | printf-style field formatter **vs** a fixed-width column padder — both write `0x20` to the pad bytes and stop at the same two bounds |
| `0x001C0970` | `SYSTEM.CONSOLE` (`0x4F1D78`), `CCConsole`-family descriptor `0x545B48`, CStrData refcount dance at object `+4`, returns the object or zero | `GetConsole()` accessor **vs** a cached console resolve inside an unnamed class; `this+0x15E` is the only field the body touches and it has no reference name |
| `0x00058CF0` | `WINDOW` (`0x4F5E50`), a `TPtr` at `+0x1D0`, `CStr` construction (`0x0015C70`), `0x002EDC10`/`0x002EDC80`, then `0x0058CB0` | `CWnd::EvaluateByKey`'s `WINDOW` branch **vs** window-create-from-registry; the two registry calls are consistent with either |
| `0x00013870` | `SYSTEM` (`0x4F0230`), descriptor `0x53A210`, the same refcount dance, returns the `CSystem` pointer or zero | `GetSystem()` **vs** a registry cache in a class the body never identifies; `this` is only used for its vtable |

### Packet and object-list decoders (4)

| VA | evidence | readings that collide |
|---|---|---|
| `0x001783E0` | `NOPREDICT` (`0x4F5C20`); walks a length-prefixed byte list at `arg1`, copies matrices, then calls `0x00177A80` | network snapshot decoder **vs** a prediction-flag message handler; the literal labels a branch, not the operation |
| `0x00177A80` | 2,381 bytes, no literal; reads one byte opcode after another from the same stream and applies transforms; called only by `0x001783E0` | snapshot application **vs** a message handler; two opcode paths, and the only caller is itself unnamed, so the caller-inheritance rule stops here |
| `0x001CFE20` | `GAMECONTEXT` (`0x4F0DF0`); walks `this+0x30`/`+0x34` (a TArray at +0x18) and builds 16-bit records with positions, then `0x001CDFA0` | object-list snapshot builder **vs** a game-context record enumerator; the array is written, not read, in the tail |
| `0x001B2AD0` | `GAMECONTEXT`; returns a `{byte, pointer}` pair, then reads `object+0x134` and checks it against descriptor `0x5464A8` | `GetGameObject()` **vs** a two-field game-context record accessor; the pair return fits both |

### The eight large game-side bodies (8)

| VA | evidence | readings that collide |
|---|---|---|
| `0x0024E460` | `Texture Loaded: %s`; 5,918 bytes, 1,682 instructions, D3D texture creation between `0x0023xxxx` helpers and two `present_d3d_kick` calls | texture loader **vs** the texture half of resource precache; seven callers feed it different resource types |
| `0x001435E0` | `CXR_SkeletonInstance` (`0x4F36F4`); 12,113 bytes, 2,397 instructions, model and skeleton work, 12 callers | skeleton render **vs** model-slot render; the only literal is the instance class name |
| `0x001516B0` | `CXR_SkeletonInstance`; creates a 0x11E0-byte instance through `0x0014AC80` and stores it at `+0x184` | `GetSkeletonInstance` **vs** create-on-demand; both create and return the same pointer |
| `0x00048D10` | `CXR_SkeletonInstance`; per-slot (0–2) lazy instance create, loads the model through `0x002B9F0`, two more copies of the same block | render-model-slot setter **vs** skeleton-instance loader; the body does both halves |
| `0x00176790` | `MTJumpSwitch.Action_InitJump` (`0x502E24`); 6 arguments, identity matrix, a movement-token string passed as data | movement-token handler **vs** character init step; the literal is an argument to a token call, not the function's own name |
| `0x001636D0` | `weapon_assaultrifle1` (`0x502C40`); impact distance against `0x60`, two hit positions, `0x002EE1C0`/`0x002EFBD0` on the weapon resource | weapon-impact handler **vs** decal/effect spawner; it is called only from `0x0013DAF0` (`OnPhysicsEvent`), which does both |
| `0x0011F540` | `GAMECONTEXT.CLIENT.WIRECONTAINER`; 2,205 bytes, camera FOV math, the wire container at `0x5511DC` and debug depth bookkeeping | render debug pass **vs** camera update; the wire container is fetched halfway through, after the camera math |
| `0x0013CE00` | `togglecrouch`; executes the command through `0x003C7F60`, then two branches over `0x000F45B0`/`0x000F4950` | `CWClient_Mod::Con_ToggleCrouch` **vs** a key-binding dispatcher; `Con_ToggleCrouch` does not re-execute its own command |

### The remaining small bodies (8)

| VA | evidence | readings that collide |
|---|---|---|
| `0x001AAF80` | `CTextureContainer_Screen`; lazy lookup into `+0x83CC`, power-of-two width/height loops, `0x0015990` | screen-texture getter **vs** a render-target allocator; the power-of-two loop writes a size the getter would not |
| `0x00187E20` | `FORCECAMERATARGET`; clears bit 0 of `+0x1CD0`, checks `m_spWnd`/`m_spEngine`, builds a 640×480 rect and calls `0x001A08D0` | the second half of `Render_GUI` (the hide-HUD and screen-grab legs) **vs** a debug-camera frame grab; `+0x3F4` already carries the first half of the same method |
| `0x0015EBA0` | `timeleap 0`; executes the command and clears bit 4 at `+0x1FC` | timeleap command callback **vs** a state clear that happens to execute it; 63 bytes is too little to prove either |
| `0x001BCF60` | `pause 0`; writes vtable `0x50A670` into the out pointer, executes `pause 0`, then `0x0019FA70`/`0x001C5640` | constructor of the pause-off command object **vs** a pause toggle; the vtable store decides constructor, the execute call decides callback |
| `0x001BCDB0` | `pause 1`; builds vtable `0x504D84` at `+0x10CC` and 400 random 16-bit entries, executes `pause 1` | constructor of the pause-on command object **vs** a pause-state initialiser; same split as `+0x1BCF60` |
| `0x00090120` | `ELECTROSHOCK`; packs three positions into a 4-byte-per-axis form, builds a descriptor | electroshock effect spawn **vs** damage impulse; the packed positions are used by both in 2006 |
| `0x00086AB0` | `SYSTEM.SURFACECONTEXT`; 1,140 bytes, surface create/resolve paths | surface creation **vs** render-target resolve; no reference declaration names either for this class |
| `0x0005A350` | `infoscreen`; calls `0x001CFE20` and `0x005A2A0`, reads timers at `+0x648`, sets `+0x638` | infoscreen update **vs** HUD panel refresh; the timer test is in both |

## Part B: the four classes' observed-unnamed slots

The brief's query yields six rows over four addresses:

| class | slot | VA | result |
|---|---|---|---|
| `CWClient_Mod` | `+0x338` | `0x0022B810` | left |
| `CWClient_Mod` | `+0x3F8` | `0x00187E20` | left (also a queue row, above) |
| `CWorld_ClientCore` | `+0x338` | `0x0022B810` | left |
| `CWorld_ServerCore` | `+0x320` | `0x00212460` | **named** `cworld_servercore_selection_add_target_name` |
| `CWorld_ServerCore` | `+0x434` | `0x001CAB60` | left |
| `CWServer_Mod` | `+0x320` | `0x00212460` | **named**, same address |

### What the twin comparison fixed: `+0x320`

The trick that worked at `+0x100..+0x11C` needs two sibling bodies that differ only in the
slots they call. In the server block it produced a cleaner result: `0x002126A0` and `0x002127C0`
are 279 bytes and 91 instructions each, and a line-for-line diff shows they differ in exactly
two branches — the null-object test and the `CStr` compare test. Both

- walk the ids at `[this+0x54+selection*8]+0x18` up to `this+0xD0[selection]`,
- skip the compare when `Object_Get` returns null,
- call `CStr::CompareNoCase` (`0x002ED710`/`0x002EDE30`) against the object name,
- compact the survivors in place and store the new count.

That is `Selection_RemoveOnTarget` and `Selection_RemoveOnNotTarget` (`WServer_Core.cpp:739` and
`:754`) and the branch polarity decides which is which: `0x002126A0` keeps the id when the
object is null or the names differ (`!(pObj && CompareNoCase == 0)`), `0x002127C0` keeps it only
when the names are equal. Both are high, and both are named even though the five dumps never
execute them — they are the evidence that fixes `+0x320`.

`+0x320` sits immediately above the empty `Selection_AddTransitZone` (`+0x324`, the shared
`ret 8` stub) and `Selection_RemoveOnTarget` (`+0x328`). Its body writes the same selection
stack: it takes a selection index and a name, rejects names longer than 15 bytes (the object
name limit), hashes the name, walks the name tree at `this+0x264`/`0x26C`, compares the stored
name at `node+0x190`, and appends `node+0x14 & 0x7FFF` at the count it just bumped. That is
`Selection_AddTarget`'s const-`char*` form. It is medium rather than high because the 2004 build
passes the selection as an index and compares names where 2006 passes a `CSelection&` and
compares hashes, which the body alone cannot reconcile.

### What stays, and why

**`+0x338 0x0022B810` (both client tables).** It takes two `CMat4Dfp32` pointers, a time scalar
and an output pointer, and the decompiler's four-argument signature does not account for the
float it reads at `esp+0x38`. It subtracts the translations of the two matrices, takes a fast
branch when they are equal, interpolates otherwise by a reciprocal-time factor, then builds a
relative transform from the difference of three row pairs and their cross products
(`0x00342A0`) and writes it through the output pointer. The first pass offered
`Interpolate2` against `Render_GetCameraVelocity`. The body now kills both: `Interpolate2` does
not build the cross-product rows, and `Render_GetCameraVelocity` reads and writes member state
(`m_CamWVel_LastGameTime`, `m_CamWVel_LastCamera`, `m_CamWVel_LastCmdTime`, `m_ClientMode`),
while this body touches `this` not at all and takes every operand as an argument. In 2006 the
camera-velocity body calls `InverseOrthogonal` and `Multiply`; here that work is inlined into a
pure function. With both candidates gone, the slot has no declaration.

**`+0x3F8 0x00187E20`.** The split is real and visible: the body clears bit 0 of `+0x1CD0`,
checks `m_spWnd` (`+0x1784`) and `m_spEngine` (`+0x284`), touches the `GAMECONTEXT`-side
globals at `0x559AB0`/`0x559B3C`, sets a 640×480 rect and calls `0x001A08D0`, then renders a
`FORCECAMERATARGET` line. The 2006 `CWClient_Mod::Render_GUI` contains the hide-HUD test, the
GAMECONTEXT lookup and the screen grab, but this body has none of the `RenderStatusBar` /
`RenderMultiplayerStatus` calls that follow them in the reference, and `+0x3F4` already carries
the viewport store, borders and env-box grab that start the same method. So it is either the
second half of `Render_GUI` or a debug-camera grab; the body does not say which, and naming it
after either would be a guess.

**`+0x434 0x001CAB60`.** A 24-byte `if (arg) free(arg)` through `0x00307C80`, installed at
eleven slot rows across ten classes in `known_vtables.csv` (`CRPG_Object +0x058`,
`CTextureContext +0x0FC`, `CWBN_SearchResult +0x044`, `CXR_Skeleton +0x018`,
`CXR_BlockNav_GridBuilder +0x07C/+0x08C/+0x09C` and others). The address is identical-code-
folded across all of them. Naming it after `CWorld_ServerCore`'s destructor slot would mislabel
every other table that points at it; the shared-thunk rule from the server-core pass still
stands.

## Verification

- `python3 tools/function_names/coverage.py`: 2,871 observed, **465 named**, 2,406 rejected,
  reconciliation `OK`, 748 symbol rows.
- `python3 tools/function_names/coverage.py --audit-parser`: pause **548**, move **442**,
  interact **449**, attack **818**, `PASS`.
- `python3 tools/function_names/coverage.py --audit-csv`: `PASS`; `known_symbols.csv` has 748
  rows of exactly seven fields, no short row and no duplicate VA.
- `/opt/homebrew/bin/python3.14 -m pytest tools/function_names/tests -q`: 19 collected, 19
  passed. (The repo `.venv` is a Linux venv and the local `python3` is 3.15 without pytest.)
- `dispositions-20261205.csv` had the two observed rows (`0x000af720`, `0x00212460`) flipped from
  rejected to named; the two twin names are not observed, so they add symbol rows only.

## Files changed

- `tools/function_names/known_symbols.csv` — 4 rows appended (748 total): one queue name, one
  slot name, and the two `Selection_RemoveOn*` twins. No duplicate VA or name; every appended VA
  is a generated function start.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — 2 rows flipped to named.
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `coverage.py`,
  `known_vtables.csv`, `known_classes.csv`, the slot tables, the five dumps and `/tmp/sbengine`.
