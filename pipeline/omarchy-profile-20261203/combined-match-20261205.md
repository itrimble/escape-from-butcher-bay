# Combined constant and call-graph matches, 5 Dec 2026

The string pass (`string_match.py`) names a body from its literals; the constant pass
(`const_match.py`) names one from its numeric literals, and drops every tie. This pass adds a
third, independent signal: the 2006 reference body must call a function whose shipped name is
one of the shipped body's direct callees. A name is accepted only when the constants and the
call graph agree and no other reference function fits both.

Three names cleared the gates. That is a small number, and it is the honest result: of the
2,434 unnamed observed bodies in the queue, only 344 share two constants with any reference
body, and most shipped callees have no name yet, so the call graph can only corroborate a
handful.

## Counts

| | |
|---|---|
| observed, unnamed (after this pass) | 2,436 (was 2,439) |
| queue: observed bodies with a generated function, minus `const_matches.csv` claims | 2,434 |
| ... sharing at least two distinctive constants with some reference body | 344 |
| ... with both constant and call-graph evidence, at the best constant score, explaining 20% | 3 |
| accepted, one body per reference function | **3** |
| names appended to `known_symbols.csv` | 3 |
| `const_match.py` raw queue, `--min-coverage 0 --allow-duplicates` | 57 (58 before these three names) |
| `const_matches.csv` after regenerating against the current table | 4 |

The brief's 1,296 bodies with a distinctive constant and 1,177 without a unique claim are the
pre-add state; the same scan now reports 1,258 with at least one distinctive constant, and 344
of those share at least two with the same reference body. The 344 is this pass's queue
denominator, not the 1,177: a body can share one constant with a dozen references and still
have nothing to break the tie.

The 93-row raw queue and 37-row `const_matches.csv` in `const-match-20261205.md` are stale:
most of those rows have since been named, including all nine of that report's strongest
(for example `0x000171A0` is now `feed`, `0x00038E30` is
`cwobject_crow_check_wall_collision`, `0x0003D5D0` is
`mrtc_system_info_cpu_detect`). Regenerating the table rewrites it to the four rows the
current symbol table still leaves open. The literal "raw queue minus claims" set was 54
bodies before this pass (53 after); only one accepted row (`0x00202960`) is in it, and the
other two come from the broader 344-body set that the raw queue discards as ties.

## Method

1. **Queue.** Every observed VA that has no row in `known_symbols.csv`, mapped to its
   generated body (`const_match.load_generated`, body starts deduplicated), minus the VAs and
   body starts `const_matches.csv` already claims. Bodies carried by a mid-function observed
   VA are represented by their start, and only a body start is ever named.
2. **Shipped callees.** Two committed sources are unioned: the
   `RECOMP_ABI_CALL(0x...u, sub_...)` sites in the generated C (static direct calls), and
   `pipeline/omarchy-profile-20261203/callpairs-*.txt`, whose first column is the return
   address and whose second is the callee. `const_match.containing` maps the return address
   to the generated body that made the call, so an indirect call through a slot is recovered
   when the static call list cannot see it. A callee counts as evidence only if it has a
   `known_symbols.csv` row.
3. **Reference callees.** Each candidate reference body's call tokens are parsed. A qualified
   token (`Class::Method(...)`) names itself; an unqualified token resolves to every
   *qualified* definition of that method in the reference tree. The shipped callee's
   normalized name must end with the same method and start with the same class, allowing a
   leading `C` to differ and a derived class to extend the reference class
   (`CWFrontEnd_Mod` for `CWFrontEnd`). Method names shorter than six letters and a
   stop-list of generic spellings (`Get`, `Init`, `Update`, `Process`, ...) are not
   evidence. A known symbol whose rationale states a qualified reference identity uses that
   identity as an alias, which covers shipped names that abbreviate the class (`wclient_*`
   for `CWorld_ClientCore`). A call to the candidate's own method is ignored.
4. **Gates.** The candidate must explain at least 20% of the reference body's distinctive
   constants (the `const_match.py` coverage gate), must be the unique reference with both
   evidence for that body, and may not score more than one shared constant below the body's
   best constant candidate. Finally one reference function names at most one shipped body:
   when several bodies claim it, all are dropped. The order-slack rule is what stops a
   message-id dispatcher's 18-constant hub match from being renamed to a stats renderer by an
   incidental `Message_SendToObject` call.
5. **Writing.** `--write-symbols` appends accepted rows only when the VA is the generated body
   start, the VA is not already in the table and the generated name is not already used.
   Reruns reproduce the same queue (rows whose `source` is `combined_matches.csv` are treated
   as this pass's own output) and add nothing.

Reference bodies are parsed exactly as `const_match.py` parses them for constants and calls
(`string_match.brace_pairs` / `definition`, the same comment stripper, the same
`body_numbers`). Definition names for the call graph get one extra scan over
`--source`, with a small scanner that lets `//` win over a `/*` inside it: the committed
stripper can read a `/*` inside a line comment as a block comment and blank a live region,
which is why `CWorld_ServerCore::GetGameTick` initially looked like a definition. It sits
inside a `/* ... */` block in `WServer_Core.cpp`, so it is correctly *not* evidence. Only
qualified definitions are indexed; methods defined inline in a class body without their class
(`IsClient` in `WServer_Core.h`) are deliberately left out because a classless method name is
too weak.

## The accepted set

Only three rows cleared both evidence kinds and every gate; there is no fourth, so this is the
whole "ten strongest" list rather than a top ten.

| VA | score | coverage | reference function | source |
|---|---|---|---|---|
| `0x0013DAF0` | 4 | 50% | `CWObject_Character::OnPhysicsEvent` | `WObj_CharPhys.cpp:2006` |
| `0x00315A20` | 4 | 50% | `CXR_Util::Render_Surface` | `XRUtilRS.cpp:573` |
| `0x00202960` | 2 | 40% | `CWFrontEnd::OnRender` | `WFrontEnd.cpp:324` |

The first two are recorded `high` (three or more constants in order); the third is `medium`
(two constants). `known_symbols.csv` follows the constant pass's convention there.

**`0x0013DAF0` → `cwobject_character_on_physics_event` (game).** 4,858-byte body.
Constants `f:0.05;f:20;f:5;f:60`, score 4, 4 of the reference body's 8 capturable
constants. The reference is 588 lines and calls `Char_FindStuff` at `WObj_CharPhys.cpp:2103`;
the shipped body calls `0x00161DA0 cwobject_character_char_find_stuff` both statically and in
the pair files. That callee is itself named from `CWObject_Character::Char_FindStuff`
(`WObj_CharMechanics.cpp:4514`). The four constants sit at `:2112`, `:2136`, `:2491` and
`:2566` in the reference body. This is the strongest row: four constants in order, a
half-body match, and a game-logic callee that the physics handler would plausibly use.

**`0x00315A20` → `cxr_util_render_surface` (renderer).** 5,994-byte body.
Constants `i:4294967295;f:-0.5;f:8;i:4278190080`, score 4, 4 of 8. The reference is
`CXR_Util::Render_Surface` at `XRUtilRS.cpp:573` (1,405 lines) and calls
`OnTestHWAccelerated` at `:889`; the shipped body reaches
`0x0010F820 cxr_vboperator_on_test_hw_accelerated` through the `+0x028` operator slot (the
call is in the pair files, not in the generated direct-call list). The same-named
`CXR_Util::Render_Surface` at `PS2XRUtilRS.cpp:437` shares only two constants and does not
make that call, so the call graph breaks the duplicate-name tie.

**`0x00202960` → `cwfrontend_on_render` (ui).** 665-byte body.
Constants `i:640;i:480`, score 2, 2 of 5. The reference is `CWFrontEnd::OnRender` at
`WFrontEnd.cpp:324` (94 lines) and calls `OnPostRenderInterface` at `:396`; the shipped body
reaches `0x001ABB60 cwfrontend_mod_on_post_render_interface` through its slot. This is the
weakest row and the one to doubt first: 640 and 480 are screen dimensions with a reference
document frequency of 76 and 77, so the constant evidence alone is thin. It wins because
`CWClient_Mod::SB_RenderInventory`, which shares the same two constants and covered 100% of
its own two-constant body, does not call the front-end post-render hook.

## Rejected near misses

These had both evidence kinds at some stage and were dropped. They are the useful negative
results.

- **`0x0016C200`.** Shares 18 constants with `CWO_SimpleMessage::GetMessageDebugName`, a
  message-id hub, and the call graph would happily agree with several `OnMessage` bodies
  through `Message_SendToObject`. The best agreeing candidate, `CXRealityApp::RenderStats`,
  explains only 21% of its reference body and scores 7 against the hub's 18, outside the
  one-constant slack. The body stays unnamed. Without the slack, this 17,732-byte
  dispatcher would have been named after the debug stats overlay.
- **`0x000AFB90`.** Two of the 11 constants of `CWObject_Character::OnMessage`, a 3,920-line
  dispatcher, and it calls `Object_GetCD`; coverage is 18%, below the gate. A single message
  case calling a server-core accessor is not the dispatcher.
- **`0x000ABAD0` and `0x0013F230`.** Two and five reference functions respectively fit both
  evidence kinds, so no unique claim exists. They stay in the deferred set.
- **The `CheckWallCollision` family.** In a method-only version of this pass, four bodies
  (`0x0003EC60`, `0x0005A350`, `0x000CF810`, `0x0015E0E0`) shared
  `CWObject_Crow::CheckWallCollision` and each called `GetGameTick`. The server-core
  `GetGameTick` is commented out in `WServer_Core.cpp`, so the class-qualified definition
  index rejects that agreement; and `0x00038E30` already carries the name, so the one-claim
  rule would reject a second claimant anyway. The four remain unnamed.

## False-positive risks

**Hub constants.** `CWO_SimpleMessage::GetMessageDebugName` is a 137-case message-id switch;
it shares a handful of ids with any dispatcher. The coverage gate and the order slack are
what keep `0x0016C200` and its neighbours out, not the callee agreement. A future reference
body whose callee list overlaps the hub will need the same scepticism.

**Generic callees.** `IsClient`, `GetGameTick`, `Object_Get`, `Message_SendToObject` and
`Object_GetCD` are called all over the game classes. A callee match is only convincing when
the method is distinctive or when it breaks a tie between otherwise equal constant
candidates, which is why the method length and stop-list filters exist. `0x00202960` rests on
640/480 and a virtual post-render call; read it as a lead until the body is read by hand.

**Two-constant rows.** One of the three accepted rows rests on two constants. The constant
report already flagged two-constant rows as the first to doubt, and the same applies here
even with a callee.

**Virtual dispatch.** A pair-file callee is the function actually entered. If the reference
body calls a base virtual and the shipped slot holds a derived override whose class name does
not extend the base name textually, the match is missed (recall), not wrong. The opposite
error, a same-named method on an unrelated class, is limited by the class-prefix rule but not
eliminated when the shipped class shares a prefix with the reference class.

**Reference parser limits.** The constant and call parse is byte-identical to
`const_match.py`, so it inherits the brace-pair and comment-stripper limits. The extra
definition scan recovers qualified signatures that the brace walk misses, but it does not
recover initializer-list constructors, methods declared inline without a class qualifier, or
definitions behind a macro. Bodies inside a `/* ... */` block are correctly excluded, which
means a shipped call to a commented-out reference method cannot be evidence. That is the right
conservative answer, and it is why the earlier method-only `CheckWallCollision` lead
disappeared.

**Callee naming coverage.** The symbol table has 716 rows, 281 of which name functions the
five dumps never observed. Most shipped callees are still `sub_XXXXXXXX`, so the call graph is
silent for them. The method has no answer for a body whose only callees are unnamed; that is
the main reason the accepted set is three and not thirty.

## Reproduce

```
python3 tools/function_names/combined_match.py                 # ~44 s, writes combined_matches.csv
python3 tools/function_names/combined_match.py --write-symbols # appends accepted rows
python3 tools/function_names/const_match.py                    # ~20 s, rewrites const_matches.csv
```

Runtime 44.5 s wall on the M4 Max for the combined pass (19.5 s for the constant pass, most of
the rest is the second reference-tree walk and the callpair scan). The pass reads
`game_files/default.xbe`, `/tmp/sbengine/Source`, the generated C, the five dumps and the
three pair files; it writes nothing outside `tools/function_names/` and
`pipeline/omarchy-profile-20261203/`.

## Verification

- `python3 tools/function_names/coverage.py --audit-parser` → `548 / 442 / 449 / 818`, PASS.
- `python3 -m unittest discover -s tools/function_names/tests -v` → 18 tests, OK.
- `python3 tools/function_names/coverage.py --audit-csv` → PASS (716 symbol rows, 7 fields,
  no duplicate VA).
- `python3 tools/function_names/coverage.py --audit-disposition` → PASS after regenerating
  `dispositions-20261205.csv` (named 432 → 435, rejected 2,439 → 2,436).
- `combined_match.py` rerun without `--write-symbols` reproduces the same three rows;
  `--write-symbols` then adds zero.

## Files

- `tools/function_names/combined_match.py` — new matcher, no third-party dependencies,
  reuses the committed parsers rather than copying them.
- `tools/function_names/combined_matches.csv` — new, three rows with constants, shared
  callees and coverage.
- `tools/function_names/known_symbols.csv` — three appended rows:
  `0x0013DAF0 cwobject_character_on_physics_event`,
  `0x00315A20 cxr_util_render_surface`, `0x00202960 cwfrontend_on_render`.
- `tools/function_names/const_matches.csv` — regenerated against the current table (37 stale
  rows to 4).
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated so the
  disposition counts match the new symbol rows.
