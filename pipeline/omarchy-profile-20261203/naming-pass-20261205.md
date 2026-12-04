# Differential naming pass, 2026-12-05

Second pass over the `2026-12-03` omarchy capture. It reads the five dumps, reviews the
isolated `status=review` functions against their generated bodies, and promotes the ones the
code itself justifies.

## Reproduction

The parser has no `--out`; it writes through `--json` and `--csv`. Run from the project root:

```bash
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-name/symbols_diff.json --csv /tmp/efbb-name/symbols_diff.csv
```

Output matches the committed `symbols_diff.{json,csv}` row for row: 548 pause, 442 move, 449
interact, 818 attack, 2257 rows over 1094 distinct functions. One difference is real: the
committed artifacts were written before `0x0001EB40` and `0x00169C50` were seeded, so they
show one seeded function per window where the current table yields two. The five windows are
`dump.1` = control (first dump of the session), `dump.2` = `start:500` (pause), `dump.3` =
`b:500` then `lup:2000` (unpause plus look), `dump.4` = `a:500`, `dump.5` = `x:500`, in that
order in `run.log`.

567 functions are isolated to exactly one window (299 attack, 207 pause, 43 move, 18
interact), which is far more than a pass can read. Ranking is by isolation plus how much the
body says, because the profiler is a bitmap: it records that a direct call target was hit, not
how often. There are no counts in these dumps to rank by.

## Counts

72 isolated functions were read in the generated C: all 18 interact hits, 12 move hits, 17
pause hits and 25 attack hits. 26 are
accepted and appended to `tools/function_names/known_symbols.csv`; 46 are rejected. The
rejects fall into three groups: functions whose behaviour is a single load or store that
nothing distinguishes (`0x0018E740`, `0x0018E830` are both `return *this`), functions that mix
several subsystems so no one name is honest (`0x00181A90`, `0x000BCB30`, `0x000D0770`), and
DirectSound fragments entered at unaligned addresses where the body alone does not say what
the routine is for.

No name rests on the button that isolated it. Where the action agrees with the code it is
noted; where it does not, the name follows the code.

## Ten strongest additions

`0x00186CC0 controller_look_config_update` — reads CONTROLLER_SENSITIVITYX/Y, DEADZONE and
ACCELERATIONLX/Y and writes the scaled values to `+0x1CE4..+0x1D08`; the aim-tuning hook the
roadmap asks for.

`0x0008C7F0 quat_to_matrix4` — pairwise quaternion products building `1-2(y²+z²)` terms into
16 floats at `[eax]`, a textbook quaternion-to-rotation-matrix.

`0x001AC4B0 keyframe_lerp` — walks a float key table and interpolates
`(x - key[i-1]) / (key[i] - key[i-1])` into the value pair; the pause-window UI update at
`0x001AFEB0` calls it 19 times in one pass.

`0x003E6E80 pad_stick_normalize` — two integer axis values scaled to `[-1,1]` and clamped to
the unit circle, which is the thumbstick path a raw-mouse mod has to replace.

`0x0019C910 gui_element_property_parse` — resolves TEXTCOLOR_*, TEXTSTYLE, TEXT_CENTER,
TEXT_WORDWRAP, IMAGESTYLE, IMG_STRETCH* and IMAGESIZE onto an element.

`0x00187440 debug_screenshot_script` — issues the deferred script command
`deferredscriptgrabscreen` with `cg_cubeside`/`cl_invmesh` toggles. This corrects the first
batch, which named the same address for the `0x3F`-dword copy that merely precedes the call.

`0x003CC410 script_parse_number` — tests the next byte against `'0'..'9'` and raises
"Syntax error in script." when it is not a digit.

`0x001B4870 demo_mode_config` — UGLYDEMOHACK, INSTANTSHOW, SHOW_PRESSSTART, DISPLAYINFOFILE,
TIME and SCRIPT_TIMEOUT driving the attract/demo path.

`0x0002BF60 object_release` — virtual slot `+8`, then `+0x10`, then the pointer slot is
cleared: release and null.

`0x001D8C40 matrix4_identity_store` — writes 1.0 at 0, 4, 8, 0xC and 0.0 elsewhere into the
16-float matrix passed as its last argument.

## What the next capture pass needs

Counts. `src/recomp_profile.c` keeps a presence bitmap, so "meaningful counts" cannot be
answered from these dumps. A parallel `uint32_t` tally per VA, dumped as `va count`, would let
the next pass separate a function called twice from one called twenty thousand times.

A self-describing control window. `dump.1` is the first dump of the session and the log never
records the `SIGUSR1` that armed it, so its span is unknown; menu navigation (`start:500` at
19.9 s) ran earlier in the same process. A function is only kept when it appears in exactly
one action dump, so bleed from the previous window usually removes a candidate rather than
mislabels it, but no window is guaranteed to start from steady state. An arm/clear line in the
log plus two seconds of idle before each `SIGUSR1` would fix both.

A true idle control on `01.Escape` after loading, so steady-state camera and HUD traffic is
subtracted instead of landing in whichever window ran first.

Windows that are missing. There is no crouch toggle, no weapon switch, no melee attack (both
`a` and `x` were taken), and no look-only window without movement. `13.Abbott` still stalls on
the Linux loading screen, so nothing here is from inside a real level.

Direct-call coverage limits. Only `RECOMP_ABI_CALL` targets are recorded; every indirect and
vtable call is invisible. In the pause menu most work happens behind virtual dispatch, so the
bitmap only sees the direct helpers those handlers call, never the handlers themselves.
Covering vtable calls needs either `RECOMP_ICALL_FEEDBACK`-style counting on the guarded arms
or a separate hook in `recomp_lookup`.

The DirectSound block. Twenty-one isolated move-window functions sit in `0x0049xxxx` at
unaligned entry addresses and cannot be named from structure; they need the mixer's own
symbol table before another pass spends time on them.

## Table and tooling changes

`tools/function_names/known_symbols.csv` gains 26 rows. The header's fourth column is now
`rationale` rather than `comment`, with `confidence`, `actions` and `source` appended so a row
carries what the first batch carried; the existing 13 rows were not otherwise touched and
their text now lives under `rationale`. `name_from_profile.py` reads `rationale` and falls
back to `comment` — without that, a re-run would have put `high` in the rationale field for
every newly seeded row. Re-running the command above now reports 32 seeded rows (11 pause, 8
move, 5 interact, 8 attack); the committed `symbols_diff.{json,csv}` predate the additions
and are left as the record of the 2026-12-03 run.
