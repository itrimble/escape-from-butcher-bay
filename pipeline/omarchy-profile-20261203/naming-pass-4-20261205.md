# Call-pair trace and naming pass 4, 2026-12-05

Pass 3 named 5 of 29 and left 24. The field map then named one more
(`0x001874D0`), leaving 23 dispatch handlers with no receiver class. This pass
adds the missing measurement instead of another static read: at every call site
the profiler now records `(caller, callee, count)`, so a handler's virtual
targets can be matched against `known_vtables.csv` and the receiver class read
off the callee's table row.

Four of the 23 met the naming bar. Six more have their receiver class pinned or
narrowed but not enough to name; the rest never ran in the capture, dispatch on
a class outside the mapped set, or have no receiver by construction. The sections
below separate those cases rather than filling the table.

## The trace format

`src/recomp_profile.c` gains one mode, `RECOMP_CALL_PAIRS=1`. It uses the same
hook the bitmap already uses (`recomp_call_profile_hit`), so no generated code
or runtime header changed.

- The callee is the hook argument, exactly as before.
- The caller is the guest return address the call site pushed. The generated
  `PUSH32(esp, RET)` runs immediately before `RECOMP_ABI_CALL`, and `g_esp` is
  thread-local, so `MEM32(g_esp)` at hook entry is the return address and no
  extra argument is needed. The call site itself is `RET` minus the instruction
  length; the analysis maps `RET` back through the generated
  `PUSH32(esp, RET); RECOMP_ICALL_SAFE_AT(..., SITE)` pair, e.g. site
  `0x001F2D55` is recorded as caller `0x001F2D58`.
- Pairs are aggregated in a fixed 1,048,576-entry open-addressed table
  (12 bytes a slot, 64 probes, atomic CAS on first insert). A full table drops
  new pairs and counts them; this run dropped none.
- A dump is one line per pair:

  ```
  0x003B2C34 0x0041EBE6 248
  ```

  `<caller> <callee> <count>`, uppercase hex, space separated. The file name
  follows the existing convention: `${RECOMP_TRACE_DUMP_PATH}.<n>.txt`.
- `SIGUSR2` writes the pair dump (and the bitmap only if it was armed by
  `SIGUSR1`); the same writer runs from `atexit`, so a clean exit always leaves
  a dump. The bitmap path is unchanged when `RECOMP_CALL_PAIRS` is unset.
- Direct and indirect calls both land in the table, because the macro cannot
  tell them apart. The analysis keeps only callers that match a generated
  `RECOMP_ICALL_SAFE_AT` return address; direct pairs are ignored.

The profile build recompiled `src/recomp_profile.c` only; no CMake
reconfigure was needed.

## Capture conditions

Build, from the project root on the Mac:

```bash
rsync -q src/recomp_profile.c omarchy:/tmp/efbb-work/src/
BUILDFLEET_LOCAL=1 ssh omarchy 'cd /tmp/efbb-work && cmake --build build-profile --parallel 1'
```

The link produced `build-profile/EscapeFromButcherBay`. The prescribed run:

```bash
cd /tmp/efbb-work
HOME=/tmp/efbb-home XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 \
RECOMP_NV2A_FIXED_DEPTH=1 RECOMP_CALL_PROFILE=1 RECOMP_CALL_PAIRS=1 \
RECOMP_TRACE_DUMP_PATH=/tmp/efbb-pairs/pairs \
RECOMP_HOTKEY_LIVE=/tmp/efbb-pairs/hotkeys \
./build-profile/EscapeFromButcherBay
```

`warp:Pa1_TheDream` was appended once the level switcher reported ready, about
25 s after launch; the scene was ready at frame 3435. Thirty seconds of in-level
traffic followed, then `SIGUSR2`. The run held 7.6-8.0 fps (`[PB] present`
lines), the same range as the earlier profile captures, so the per-call hash
insert is not visible in frame rate.

| capture | level | window | pairs | dump |
|---|---|---|---|---|
| prescribed | `Pa1_TheDream` | 30 s, no pad input | 29,462 | `callpairs-20261205.txt` (739 KB) |
| supplementary 1 | `Pa1_PrisonArea` | 45 s, move/look/A/attack/pause | 31,054 | `callpairs-prisonyard-20261205.txt` (782 KB) |
| supplementary 2 | `Pa1_Arrival` | 50 s, move/interact/attack | 30,405 | `callpairs-arrival-20261205.txt` (766 KB) |
| attempted, discarded | `Pa2_Courtyard` | — | — | none; the level reached wild `0xDDDDDDDD` icalls and the process died without a dump |

The prescribed tutorial window starts inside the dream cutscene and exercises
only eight of the 23 handlers, so the two supplementary runs exist to reach the
rest. They use the same build, the same environment and one game instance at a
time; only the level and the `RECOMP_PAD_LIVE` file differ. Merged, the three
dumps hold 33,244 distinct pairs and 640,206,527 call observations. The failed
Courtyard run contributes nothing and is not used below.

## Counts

| | |
|---|---|
| handlers in scope | 23 |
| named this pass | 4 |
| receiver class pinned, operation not | 2 |
| narrowed to a known class family | 3 |
| never executed in any capture | 4 |
| no receiver by construction | 4 |
| receiver class outside the mapped set | 6 |
| total | 23 |

## The ten strongest rows

The first four passed both tests: the callee table pins one receiver class and
the callee's implementation plus the handler body say what the operation is.
The other six are the strongest class evidence that did **not** justify a name.

1. **`0x00031770 sound_context_positional_update`** (appended). The entity's
   sound context at `this+0x33C` is dispatched at CSoundContext_Xbox `+0x54`
   (`0x003F0840`, site `0x00031A07`: 1 call) and `+0x50` (`0x00406DF0`, site
   `0x00031B28`: 4 calls); the second context at `this+0x32C` is dispatched at
   `+0x8C` (`0x003F1370`, site `0x0003193C`: 1 call) with the 24-byte block at
   `0x56C684`. The body fills that block with the emitter's parameters, converts
   the position triple through `0x004145F5`, starts the voice and stores the
   returned handle at `caller+0x1A8` (`recomp_0003.c:2504-2674`).

2. **`0x001B2920 sound_context_play_indexed`** (appended). Its only virtual
   call, site `0x001B2AB7`, goes through the context at `this+0x80B8` to
   CSoundContext_Xbox `+0x54` (`0x003F0840`, 147 calls). That callee allocates a
   0x58-byte voice from `[edi+0x268]` and seeds it from ten arguments; the
   handler builds those from the 11-entry halfword/float table at
   `this+0x8070`/`+0x8088`. Two front-end callers pass a sound index and a
   volume (`recomp_0022.c:30479`).

3. **`0x001FED60 wave_context_sample_duration`** (appended). Site `0x001FEDDE`
   dispatches `[world+0x28]` at CWorldDataCore `+0x68` (`0x001EF0D0`, 31 calls,
   lookup by index); site `0x001FEDFF` dispatches the result at CWRes_Sound
   `+0x4C` (`0x001FA120`, 31 calls, sample entry). The body walks the sample
   header and converts the duration returned by `0x003DA080` through
   `(x+0.4)*20` to an integer tick count (`recomp_0027.c:38040-38100`). The
   earlier "sample-length scan" description was right; the class was the missing
   half.

4. **`0x00188A40 gui_viewport_640x480_apply`** (appended). Site `0x00188AAB`
   calls CSystemWin32 slot 0 (`0x0002E760`, 203 calls, descriptor row
   `CSystemWin32 +0x000`) on the object resolved from `SYSTEM`; site
   `0x00188B12` dispatches `[system+0x28]` at CInputContext_XTL `+0x68`
   (`0x003DD9C0`, 203 calls), which clamps a rectangle against four bounds. The
   body builds a `0x280 x 0x1E0` rect, hit-tests the window at `scene+0x1784`
   and applies the result to world `+0x25C` (`recomp_0019.c:28825-28916`). That
   pins it as viewport application rather than a video-mode change.

5. **`0x00158370`** — receiver class pinned twice, operation still open. Site
   `0x00158394` calls `0x0014AC70` (283 calls), a two-instruction function that
   returns `0x53AB44`, the cell holding the `CWO_Character_ClientData` name
   pointer; sites `0x0015852A` and `0x0015853A` call CXW_Surface `+0x24`
   (`0x00356F20`, 173 calls each) on a stack argument. The body switches on an
   event id 1-13 and maps it to halfwords at client-data `+0xA42..+0xAD0`, but
   the dispatched surface is the caller's argument, not the handler's receiver,
   so a name would describe a parameter rather than the handler. Left unnamed.

6. **`0x0015A550`** — client-data class pinned, actor class not. Site
   `0x0015A56A` calls `0x0014AC70` (8 calls, the `CWO_Character_ClientData` tag
   above). The rest of the dispatch is world `+0x334`/`+0x2D4` and the actor's
   own slot `+0x60`, none of which identifies the actor. The body emits events
   `0x1049`/`0x1048` when client-data `+0x30E` changes. Naming it would guess
   which character event this is.

7. **`0x0008DF30`** — narrowed to the server world pair. Site `0x0008E23A` calls
   `0x002128E0` at `+0x334` (220 calls) and site `0x0008E266` calls `0x00215990`
   at `+0x2D4` (212 calls); both functions are installed only in
   `CWServer_Mod` and `CWorld_ServerCore`. The trace separates client from
   server but not the base class from the derived one, so two plausible classes
   remain.

8. **`0x00161300`** — same server pair, same limit. Site `0x00161312` calls
   `0x00215990` at `+0x2D4` (541 calls) and site `0x0016134C` calls
   `0x0020D1D0` at `+0xAC` (541 calls), the latter installed in all four world
   cores. The pair `CWServer_Mod`/`CWorld_ServerCore` is the narrowest honest
   statement.

9. **`0x0020A450`** — runs on both client and server, so no single class. Site
   `0x0020A466` calls `0x00226540` (client `+0x90`, 5,174 calls) and
   `0x00215990` (server `+0x90`, 1,300 calls); site `0x0020A5DE` calls
   `0x00228E00` (client `+0x70`, 5,174) and `0x00219C10` (server `+0x70`,
   1,300). The function is the shared `+0x104` implementation installed in all
   four world cores, and the receiver really is both families.

10. **`0x001B1450`** — the strongest false lead. Sites `0x001B14B3`,
    `0x001B14E6`, `0x001B1694`, `0x001B16DF` and `0x001B1720` all call
    `0x001ABEC0` (21,816 / 21,816 / 18,835 / 18,835 / 2,981 calls), which
    `known_vtables.csv` installs at `CWFrontEnd_Mod +0xF8`. But the call reads
    `MEM32([ebx+0x12AC] + 0x1C)`, a function pointer stored in a sub-object; the
    table row describes the callee, not the receiver. Treating it as a class
    would have been a guess.

## What is still unresolved, and why

**Never executed (4).** `0x00157970`, `0x0016A090`, `0x00161630` and
`0x001808B0` had no callers inside their generated ranges in any of the three
dumps. The old bitmap windows did hit them (`0x001808B0` in the interact
window, `0x0016A090` in the move window, `0x00157970` and `0x00161630` in
attack), but the tutorial capture spent its first
30 s in the dream cutscene and the two supplementary runs never reached a
target that satisfies their filters. `0x00161630`, for example, requires an
object at `+0x184` whose slot 0 matches the `CWO_Character_ClientData` tag and
a non-default value in the world query before it proceeds. A trace can only
name a receiver it saw.

**The `0x000Bxxxx` family (3).** `0x000B6800`, `0x000B6DD0` and `0x000B78E0`
call each other (`0x000B6DD0` at `+0x7C` calls `0x000B6800`; `0x000B78E0` at
`+0x8C` calls `0x000B6DD0`) and share slot 0 `0x00091DD0`, which is
`mov al, [ecx+8]; ret` -- a flag getter, not a class descriptor or name tag.
Their class is one of the five with no table in the map, so no callee row can
name it.

**Outside the mapped set (3).** `0x003B7FB0` dispatches only at `0x003BCFB0`
and `0x003BCF90` (allocator/container helpers); `0x00405270` dispatches the
codec interface thunks at `0xFE000000`/`0xFE000004`; `0x0017D030` dispatches
`0x001513A0` and `0x00329DB0`. None of those functions appears in any class
table.

**Class pinned, operation not (2).** `0x00158370` and `0x0015A550` in rows 5
and 6 above.

**Family ambiguous (3).** `0x0008DF30` and `0x00161300` cannot separate
`CWServer_Mod` from `CWorld_ServerCore`; `0x0020A450` demonstrably runs on both
client and server cores.

**No receiver by construction (4).** `0x001AF820`, `0x001B2160`,
`0x001AFC80` have no virtual calls at all, and `0x001B1450` calls a stored
function pointer. Naming these needs a read of the math or transfer function,
which is a different task.

A fourth pass would benefit most from a capture in a combat checkpoint where
`0x00161630`/`0x0015A550` actually run, and from table rows for
`CWO_Character_ClientData` and the `0x000Bxxxx` family so their slot 0 and
`+0x20/+0x7C` roles can be translated.

## Files and checks

- `src/recomp_profile.c`: pair mode added; bitmap behaviour unchanged with
  `RECOMP_CALL_PAIRS` unset.
- New dumps: `pipeline/omarchy-profile-20261203/callpairs-20261205.txt`,
  `callpairs-prisonyard-20261205.txt`, `callpairs-arrival-20261205.txt`.
- `tools/function_names/known_symbols.csv`: four rows appended in the existing
  seven-column layout, 67 symbol rows in all. No existing row changed.
- Verification: the CSV parses as 68 lines of exactly 7 fields with no duplicate
  VAs. `name_from_profile.py` over the original five dumps still reports 548
  pause, 442 move, 449 interact and 818 attack functions; seeded counts are now
  23, 12, 9 and 23.
- `src/recomp/gen/`, `known_vtables.csv`, `known_fields.csv` and `field_map.py`
  were not touched.

**Withdrawn precache duplicate (1).** `0x0033B990` carries the same `SPECIAL_WIREGREEN` literal as
`0x003398D0`, which the declaration order fixes as `CXR_EngineImpl::OnPrecache` at `+0x024`
(`Create`, `OnPrecache`, `SetDebugFont`, `RenderModel`, `Render_AddPortal` at `+0x020`..`+0x030`).
It was labelled from the literal and the label was withdrawn, so it is a different method the 2006
source does not name.
