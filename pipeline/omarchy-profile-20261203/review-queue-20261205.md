# Deferred review queue, 2026-12-05

Every observed function has now been reviewed against its own body. `review_deferred.py`
turned the 2,409 never-reviewed dispositions into specific reasons and emitted the 70 rows that
carry reviewable evidence; this pass reads the 40 highest-scoring of those and names what the
evidence supports. Twelve clear the bar. Twenty-eight do not, and the reason for each is
recorded below rather than left as a generic deferral.

## Counts

| | |
|---|---|
| queue rows (all carry evidence) | 70 |
| read in this pass | 40 |
| named and appended | 12 |
| rejected, with a recorded reason | 28 |

## What the three matchers gave

`string_match.py`, `const_match.py` and `combined_match.py` were rerun before any body was
opened (each writes to a scratch path so the committed CSVs stay as they are).

- `string_match.py` proposes exactly one queue row: `0x00400A20` as
  `CDisplayContext::PageFlip`, high confidence, on `SYSTEM` and `T:\ScreenShots` in order. It
  was verified line for line and taken.
- `const_match.py` proposes four bodies and `combined_match.py` three; none of those seven is
  in the queue. The queue rows share no distinctive constant set with the 2006 tree, which is
  why they all arrived here on literals in the first place.
- The literal route is otherwise spent: of 2,419 unnamed observed functions, 75 carry at least
  one distinctive literal and only two of those get a unique candidate at all.

## Method

Each row was read as a body, not scored: the literal sites, the constants compared against them,
the virtual slots called with the literal in hand, the direct callees and the guard order. Where
a reference function exists in `/tmp/sbengine`, the two bodies were compared statement by
statement. A name was accepted only on a line-for-line reference match, or on two independent
facts inside the shipped body that fix one operation.

## The twelve names

1. `0x003CC970 script_compile_function_declaration` — the name it is handed is copied to a stack
   buffer and compared with the five bytes at `0x516150` (`main`); for that name only it raises
   `Main function may not have any parameters.` and `Main function may only return void.`, then
   registers the name through `0x003C8620` and compiles the body (`recomp_0046.c:15243`). Called
   only from `0x003CC800`, the text-compile entry.
2. `0x000C9650 cai_core_set_stealth_tension` — `CAI_Core::SetStealthTension` (`AICore.cpp:19757`)
   line for line: the `_Tension < 0 || _Tension > 3` guard, the tick from slot `+0x20`, the
   `CurTick > m_StealthTensionTime + m_Patience * 2.0f` test (`m_Patience` at `+0x348`, the
   constant `2.0f` at `0x518EF0`), then `+0x364`/`+0x368` store level and tick. The 2004 body adds
   a looped sound per level (`TENSION_HOSTILE sound`, `TENSION_WARY sound`,
   `TENSION_SCANNING sound`) and message `0x108B` at the top level, which the 2006 body answers
   with an idle stance instead.
3. `0x00400A20 cdisplaycontext_pageflip` — `CDisplayContext::PageFlip` (`MDisplay.cpp:113`) in
   full: `m_bPendingScreenshot` at `+0x30`, `SYSTEM` resolved through `0x557AA4` and checked
   against the `CSystem` descriptor `0x53A210`, the frame buffer written under `T:\ScreenShots`
   as `\Screen%.2d.TGA`, the counter cleared, `return 1`. The PC-only Z-buffer leg is absent, as
   `PLATFORM_CONSOLE` removes it from the reference too.
4. `0x003CB920 script_parse_mul` — parses the `/` level `0x003CBA10`, compares the next token with
   the two bytes at `0x4F2274` (`*`), rejects a void operand with the message at `0x516408`, and
   builds the node through `0x003D2C70` with operator byte `0x2A`.
5. `0x003CBA10 script_parse_div` — the same rung on `/` (`0x511474`), operator byte `0x2B`, left
   operand from `0x003CBB00`.
6. `0x003CBB00 script_parse_xor` — the rung on `^` (`0x516200`), operator byte `0x2C`, left
   operand from the atom parser `0x003CBC00`.
7. `0x003C9940 script_parse_statement` — `{` pushes a scope through virtual slot `+0x14` and
   recurses per statement until `}`, otherwise the expression goes through `0x003CB180` and must be
   followed by `}` or `;`, else `Expected a ';'.` at `0x5163CC`.
8. `0x003CC230 script_parse_int` — reads the current character, allows `-` only when the caller's
   flag byte is clear (`Must be a positive integer.`, `0x516194`), accumulates digits into an
   `ebp:edi` pair with `adc`, and raises `Too many digits.` (`0x516180`) past a 16-digit counter.
9. `0x003CC390 script_int_literal_emit` — calls `0x003CC230`, range-checks the 64-bit result
   against `0x7FFFFFFF`/`0x80000000` (`Integer too big.`/`Integer too small.`), then hands a
   type-9 tagged temporary to virtual slot `+0x14`.
10. `0x003D60F0 script_compile_main_wrapper` — builds `void main(){%s; }\n` (`0x5167F8`) around
    the body text and passes it to the text-compile entry `0x003CC800`, storing the compiled
    object through the caller's out pointer.
11. `0x003D46D0 script_compile_bindmain_wrapper` — the same shape on
    `void bindmain(int arg0, int arg1){%s; }\n` (`0x51684C`), compiled through `0x003CC800` and
    stored at `this+0xC`.
12. `0x003D58A0 exception_log_write_entries` — resolves `SYSTEM.EXCEPTIONLOG` (`0x4F25D8`),
    checks it against the `CCExceptionLog` descriptor `0x545AA8`, takes the object-manager lock,
    then loops while the log reports another entry: copy it, prefix `ERROR: ` (`0x516820`) and
    hand it to `0x003D5790`. Medium: the class identity is not claimed, only the operation.

Note on the compiler ladder: mul calls div calls xor calls the atom parser, so in this hand-written
compiler `/` binds tighter than `*` and `^` tighter still. The names record the operator each body
tests, not the precedence a C programmer would expect.

## The twenty-eight rejects

Grouped by what stopped them. Every row keeps its recorded reason in
`dispositions-20261205.csv`.

**Literals that label a decision, not an operation (7).**

| VA | why not |
|---|---|
| `0x000C4A40` | Seven AI trace strings (`Got idle search off`, `Response to found corpse`, `TENSION_HOSTILE sound`, ...) inside a 3,300-statement character update with 48 unnamed callees. The strings label branches; none occurs in the 2006 tree. |
| `0x0005B4C0` | `deferredscript "disconnect"`, `deferredscript "cg_rootmenu main"`, `loadgame "checkpoint"`, `Worlds\` are four separate console commands executed at four points in a 1,953-statement load flow. |
| `0x00061E60` | `changemap "`, `loadgame "`, `Checkpoint`, `deferredscriptgrabscreen`: command construction inside a flow function, same problem. |
| `0x00014120` | Picks `deferredscript "cg_rootmenu \"intro\""` or `... \"main\""` on state bits at `+0x1214` and runs it through `0x003C7F60`, but the receiver of that call is set from `esp` and its class is unresolved. |
| `0x002022A0` | `releaseall`, `pause 0`, `pause 1` and `SYSTEM` are built as strings at four points in a 1,269-statement body; the commands say what is sent, not what the function is. |
| `0x00170B30` | `cl_selectdialoguechoice %i` with `NOPREDICT`: one formatted command among 2,302 statements. |
| `0x0014A5F0` | `NOPREDICT` and `character`, 914 statements; neither fixes the handler. |

**One fact, not two (9).**

| VA | why not |
|---|---|
| `0x00158750` | Only `player`. 1,300 statements. |
| `0x0017B0E0` | `hud_heavy`, `hud_heavy_health`, `hud_heavy_text` are three widget names resolved by one helper and laid out with float math; the widget class and the layout role are both inferred, not read. |
| `0x001BE680` | `Button` twice, 172 statements, no callee to corroborate. |
| `0x00048280` | `RailHandler` read as a property through slot `+0x1C4` and stored at `+0x1EE`; what the handle is then used for is outside the body. |
| `0x003FA0D0` | `SYSTEM.TEXTURECONTEXT` in an initialiser that also writes a vtable (`0x517C08`) and a `-1`; the object being initialised is the unread part. |
| `0x003E6410` | `SYSTEM` alone, 1,102 statements. |
| `0x003E7820` | `CONTROLLER_VIBRATION` read with default `1` through slot `+0x18C`; the result only sets a local flag, and the 579-statement body does considerably more. |
| `0x003D6640` | Resolves `bindmain` through `0x003CD710`, but also writes a timer at `+0x78` and clears a flag bit at `+0x114`; "bind the entry point" would describe only the third of those. |
| `0x00417A24` | `(null)` and a `%`-conversion walker: the shape of a CRT formatted-output core, but printf, vsprintf and the engine's formatter all have it and the sibling entries are unnamed. |

**Two bodies, one description (6).**

| VA | why not |
|---|---|
| `0x003CB5C0` | With `0x003CB760` this is a mutually recursive pair; both compare `+` (`0x4F69B4`) and `-` (`0x4FF288`) and both build node kinds `0x28`/`0x29`. Neither body says which is the additive level and which the retry. |
| `0x003CB760` | As above. |
| `0x000A55E0` | Constructor that defaults three pointers to registry instances of `CWorld_NavGraph_Path` and `CWBN_SearchResult`. |
| `0x000A2580` | A second constructor of the same shape with the same two class names, differing in field init and one argument. The literals fix the class family, not which constructor this is. |
| `0x003E60F0` | `SYSTEM` then `STRINGTABLES` lookups. |
| `0x003E6230` | The same two lookups in the same order; the bodies differ only in the refcount and class-check choreography around them, which is not enough to separate two accessors. |

**Sibling scanners and parsers (4).**

| VA | why not |
|---|---|
| `0x003C95B0` | Skips whitespace, collects an identifier into `this+0x1C9`, toggles the quote flag at `+0x2C9`, raises `Error in grammar. (2)` at end of script. |
| `0x003C9520` | The same job minus the identifier collection, raising `Error in grammar. (1)`. `0x003C90F0` (peek), `0x003C9240` (advance) and `0x003C9310` (token read) share the same territory, so any name here would be a guess between five roles. |
| `0x003CBC00` | Handles `(`, a string literal, an identifier and a number, but the identifier path backs the token pointer up and calls the 3,563-statement `0x003C9E80`; "primary expression" would be a partial description. |
| `0x003CB180` | Carries `Can't change the value of a constant.` and `Can't use strings in numerical expressions.`, but calls `0x003C9E80` in both directions, so it is either the assignment level or a statement wrapper. |

**An ambiguous verb inside the body (2).**

| VA | why not |
|---|---|
| `0x003C8620` | Builds `Name '<x>' is already in use.` from the name its caller just parsed, then runs two map probes through virtual `+0x18` with an out-parameter. Insert, find and replace are all consistent with what is visible. |
| `0x0019F860` | Reads the `WINDOW` and `CLASSNAME` properties and builds `CMWnd_` + the class name, then hands the result to a slot on an object whose class the body does not pin. |

## Verification

- `python3 tools/function_names/coverage.py` after the additions: 2,871 observed, 463 named,
  2,408 rejected, reconciliation `True`, 744 symbol rows.
- `python3 tools/function_names/coverage.py --audit-parser`: pause 548, move 442, interact 449,
  attack 818, `PASS`.
- `/opt/homebrew/bin/python3.14 -m pytest tools/function_names/tests -q`: 19 collected, 19 passed.
  (The local `python3` is 3.15 and has no pytest; the repo `.venv` is a Linux venv and cannot run
  on this host.)
- No file under `src/`, `src/recomp/gen/`, the slot tables, the dumps or `/tmp/sbengine` was
  touched. `known_symbols.csv` gained 12 rows with no duplicate VAs or names (the two duplicate
  names in the table, `world_phys_intersect_world` and `world_phys_move_position`, predate this
  pass and are deliberate client/server pairs).
- `dispositions-20261205.csv` had its 12 rows flipped from rejected to named so the counts stay
  reconciled. `review-queue-20261205.csv` is left as it was written: it is this pass's input, and
  `review_deferred.py --write` would now emit an empty queue because nothing is marked deferred.
