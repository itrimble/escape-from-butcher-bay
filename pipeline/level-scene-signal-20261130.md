# Guest load-completion and scene-identity signal — 2026-11-30

This is the result of step 1 of `level-selector-research-20261129.md`: find and validate a
real guest load-completion / scene identity signal, plus explicit request ids, failure /
timeout and supersession.

## The problem

The level switcher reported the active map from `CGameContext::Command_ChangeMap`
(0x000258B0). That hook fires when the guest *asks* for a map change, so the line
`[WARP] active map -> Pa2_Courtyard` was a request, not a load. The level sweep used it as
readiness and could therefore select a frame from the old level or from the loading screen.

## What the guest actually does

Measured on a live boot (probe log in `pipeline/level-scene-signal-20261130/`):

| guest frame | event |
|---|---|
| 2319 | `Command_ChangeMap` — the request. The host logs it. |
| 2320 | the engine rewrites the level name it keeps and swaps the level's world pointer; the level-load counter goes 0 → 1 |
| 2320–2333 | the loading screen is on screen; the presented frame rate collapses to 9–10 fps |
| 2333 | the level-load counter goes back to 0 |
| 2334 | the new level's camera block is initialised |
| ≈2337 | the first frame of the new scene is presented |

So the request, the package open and the engine's own idea of "which level am I in" all
happen within one frame of each other, and the scene appears about 15 frames later. A signal
taken at request time cannot separate those.

## The two signals

### Scene identity — the map name the engine keeps

`CGameContext+0x128` points at the guest's level object. That object carries a Starbreeze
`CStr` at offset `+0x21C` holding the map name. The neighbouring fields are `+0x224`
`CWClient_Mod` and `+0x22C` `campaign`, which is what identifies the field: the level's own
name sits just before the zone name.

The CStr layout is `{ u32 vtable; u32 pData; }`, with the characters at `pData+2` — see
`sub_002F1380` in `src/recomp/gen/recomp_0035.c`, which writes `0x511238` into the vtable
slot and copies the data pointer from `src+4`.

The engine rewrites this field when it accepts a map change, and it names exactly the level
the engine switched to: observed as `pa1_intro`, `pa1_thedream` and `Pa2_Courtyard` for the
three transitions in the capture, each matching the requested package (case-insensitively;
the guest uses the file's own case, `pa1_intro_Server.XDF` and `Pa2_Courtyard_Server.XDF`).

This field is the engine's own answer to "which level am I in". It is not a host guess.

### Load completion — the level-load reference counter

`CGameContext+0x14C` is a reference count for level loads:

- `sub_00022660` (`src/recomp/gen/recomp_0001.c:8036`) opens a level-load scope. It
  increments the counter at line 8085 and calls the level object's virtual at vtable
  `+0x21C` with `1`.
- `sub_000226B0` (`src/recomp/gen/recomp_0001.c:8122`) closes one, calling the same virtual
  with `0`.
- `sub_0001FC40` brackets a level load between the two: begin at `recomp_0001.c:405`, end
  at `recomp_0001.c:545`.

The counter is therefore non-zero exactly while the guest is loading a level, and zero once
every load scope has closed.

### What is implemented

`src/warp_probe.c` reads both (`efbb_warp_probe_read_level_name`,
`efbb_warp_probe_load_in_progress`); `src/warp_hotkeys.c` tracks the request and closes it
when the engine reports the requested level with the counter back at zero:

```
[WARP] map request -> Pa2_Courtyard (req 3) frame 2319
[WARP] scene ready  -> Pa2_Courtyard (req 3) frame 2334
```

Requests carry an id so evidence from one transition cannot be attributed to another. A
request the engine honours differently reports `scene mismatch`, one that never completes
reports `scene timeout` (3600 guest frames), and one a newer request overtakes reports
`scene superseded`.

`tools/mac/test_level_switcher.py` and the capture tools (`rt_level_sweep.py`,
`bench_matrix.py`, `capture_clip.py`, `rt_color_probe.py`) now key off the scene-ready line
instead of the request. The package open and fresh frames are kept as corroboration.

## What this does and does not prove

It proves the engine finished loading the level it was asked for, and that the level is the
one that was requested. It does not prove the frame on screen is that level's geometry, that
the spawn point or quest flags are right, or that the capture is reproducible. The rendered
scene is still reviewed by eye, and the package open plus fresh frames remain corroboration
rather than proof.

## Does the picture match the signal?

The signal is a statement about the engine. Whether the screen shows the level that was
asked for is a separate question, and it was checked on 2026-11-30 with
`tools/mac/verify_scene_ready.py`. Each level gets its own boot. The tool frames the scene
it is leaving, issues the switch, waits for the guest's scene-ready line for that request,
lets the new scene settle, and frames the scene it arrived at. The two frames are put next
to that level's reference frame from `pipeline/level-smoke-frames/`.

A frame counts only when two consecutive lit snapshots have been presented, so a frame
caught mid-fade is not mistaken for a settled scene.

| Level | Status | Diff before/after | Against the earlier reference frame |
|---|---|---|---|
| `Pa1_Arrival` | captured | 35.57 | same level, different camera |
| `Pa1_PrisonArea` | captured | 22.49 | essentially the same frame |
| `Pa1_Aquila` | captured | 18.46 | essentially the same frame |
| `Pa2_Courtyard` | captured | 16.46 | essentially the same frame |
| `Pa2_Hangar` | captured | 22.25 | essentially the same frame |
| `Pa2_Diner` | captured | 25.28 | essentially the same frame |
| `Pa3_CorpOffice` | captured | 39.82 | essentially the same frame |
| `Pa3_CryoPyramids` | captured | 53.30 | essentially the same frame |
| `I1_Pigsville` | captured | 29.92 | essentially the same frame |
| `I1_Abbott` | no frame after scene ready | — | no frame exists |
| `Pa2_PrisonExit` | captured | 16.31 | no reference frame |
| `Pa2_Rail` | captured | 98.13 | no reference frame |
| `Pa1_Infirmary` | captured | 25.13 | no reference frame |

Twelve of the thirteen transitions landed on the requested level's geometry. Nine of them
have a reference frame from the earlier coverage sweep; eight of those nine match it
essentially frame for frame — the same door, the same sign, the same corridor. `Pa1_Arrival`
matches the reference level but not the reference camera, so the two frames differ in
framing.

The frames and the side-by-side comparisons are in
`pipeline/level-scene-signal-20261130/visual-verify/`.

### Three results that change the earlier record

**`I1_Abbott` is a false pass, not a success.** The guest reports the scene ready and then
the presentation collapses to zero frames per second and never recovers:

```
  [WARP] scene ready -> I1_Abbott (req 3) frame 1927
[ICALL] target 0xBEEF0001 is not code -- skipped 1 time(s) ...
  [FBWIN] presented 0.00 fps, guest 0.00 fps, fresh 0.00 fps
```

The switcher had reported this level as `ok`. Its check accepts a single lit snapshot, and
the snapshot it accepted was a close-up of a door captured while the level was still
loading (`snap_007.bmp` in the switcher's run). One lit frame is not a rendered level. This
is the case the scene-ready signal alone cannot catch, and it is why the picture still has
to be checked.

**`Pa1_Infirmary` does load.** In an isolated boot the guest opens its package, reports the
scene ready, and presents the infirmary: a green tiled corridor with a heavy metal door and
a medical display above it. The stall in the switcher run was a property of that boot's
state, not of the package.

**`Pa2_PrisonExit` and `Pa2_Rail` render as well.** The coverage sweep recorded both as
black. Here they present geometry: a corridor with a "LOADING DOCKS" sign, and a mine
tunnel with rails and hazard-striped walls. `Pa2_Rail`'s frame is far brighter than every
other level and looks over-exposed; the geometry is right, the lighting is not.

The three levels the earlier sweep could not present were all reached through a different
request path: the coverage sweep rewrites a config bind to `changemap "<level>", 0`, while
this run uses the in-game `warp:<level>` deferred script. That difference is the likely
reason for the disagreement, but it was not isolated here, so it stays a lead.

### One level per boot

The first attempt drove all thirteen levels through a single boot and wedged. The guest was
asked to switch to the level it was already in, and after that the next load never finished:
the guest spun in a kernel loop and presented zero frames per second. One boot per level
avoids the problem and gives every transition the same starting point, so that is how the
tool works.

## How the fields were found

Static reading gave the candidate offsets but could not say when they moved, so the fields
were measured. `src/warp_probe.c` (enabled with `RECOMP_WARP_PROBE=1`) samples the game
context, the level object and the zone list once per frame and logs only what changed.
Scanning a guest object for the Starbreeze CStr vtable `0x511238` lists every string field
an object owns with its offset, which is how the map-name field was identified without
guessing at the layout.

## Still open

- A single host-side proof that the presented frame belongs to the requested level, without
  reading the picture. The visual check reads the picture; it does not derive the answer
  from engine state.
- Why the coverage sweep's `changemap` bind and the in-game `warp:` deferred script disagree
  about `I1_Abbott`, `Pa1_Infirmary`, `Pa2_PrisonExit` and `Pa2_Rail`.
- Whether the request path is the reason, or whether the boot state is. The three levels
  above were not run through both paths.
- `Pa2_Rail` renders geometry but far too brightly. Whether that is a fade-in caught early
  or a lighting fault is not established.
- The remaining twenty-six shipped packages were not run through the visual check.

## Validation

`tools/mac/test_level_switcher.py` on one boot, 2026-11-30: 8 of 9 steps passed. Raw log,
result and the request/ready timeline are in `pipeline/level-scene-signal-20261130/`.

```
boot: ok Pa1_TheDream          map request -> pa1_intro (req 1) frame 1508
                                 scene ready  -> pa1_intro (req 1) frame 1513
F4 next: ok Pa1_Arrival         map request -> Pa1_Arrival (req 3) frame 2177
                                 scene ready  -> Pa1_Arrival (req 3) frame 2186
F4 next (2): ok Pa1_PrisonArea  map request -> Pa1_PrisonArea (req 4) frame 2425
                                 scene ready  -> Pa1_PrisonArea (req 4) frame 2438
F3 previous: ok Pa1_Arrival     map request -> Pa1_Arrival (req 5) frame 2648
                                 scene ready  -> Pa1_Arrival (req 5) frame 2657
F4 while paused: ok Pa1_PrisonArea
F2 menu load: ok Pa1_Aquila
warp:Pa1_PrisonArea: ok
warp:I1_Abbott: ok            <- see below: the picture says otherwise
warp:Pa1_Infirmary: FAIL  waiting for scene ready
```

The Infirmary failure is a finding, not a regression. The guest opens
`Pa1_Infirmary_Server.XDF`, then calls a null function pointer:

```
[WARP] map request -> Pa1_Infirmary (req 10) frame 3858
[FILE] D:\Content\XDF\Pa1_Infirmary_Server.XDF (disp 1 opts 0x48 ...) -> 0x00000000
[ICALL] target 0x00000000 is not code -- skipped 1 time(s) ...
[FBWIN] presented 1.00 fps, guest 0.00 fps, fresh 1.00 fps
[PB] present 35.00 fps (3784 pcrtc flips), content 0.00 fps
[GPU] 0 pixels written; ...
```

so the level never finishes loading and the guest's presentation stops. The coverage sweep
already listed `Pa1_Infirmary` as one of the two packages that stall; the old readiness
check passed it anyway, because the request line and the package open were enough. The
scene-ready signal reports it as what it is.

That was the right reading of *this* boot, but not the whole story: in an isolated boot the
infirmary loads and presents. See "Does the picture match the signal?" above.

The `warp:I1_Abbott: ok` line is a false pass that the visual check caught. The guest
reported the scene ready and then stopped presenting entirely, but the switcher's check
only asks for one lit snapshot and found a door close-up captured mid-load. The step is
recorded here as it was run; the picture check supersedes it.

The run also hit the presentation stall once while sitting in `Pa1_TheDream` (the
`[PRESENT] spin empty` spin documented in `Handover.md`). It is intermittent and it is not
caused by this work: the pre-change switcher check, run against the same binary, reached
the same stall.

## Visual validation

`tools/mac/verify_scene_ready.py`, 2026-11-30: 13 levels, one boot each, 12 of 13 scene-ready
transitions landed on the requested level's geometry and 1 (`I1_Abbott`) presented no settled
frame at all. Frames, side-by-side comparisons, contact sheets, the per-level game logs and
the manifest are in `pipeline/level-scene-signal-20261130/visual-verify/`.

```
$ tools/mac/verify_scene_ready.py --out /tmp/efbb-verify
[verify] (1/13) Pa1_Arrival
[verify]   captured req=3 diff=35.57
...
[verify]   no frame after scene ready req=3 diff=None
...
[verify] 12/13 transitions captured a changed scene
```

