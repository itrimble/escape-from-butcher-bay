# Mod Engine Phase 2: ICALL code hook, proven with a camera-roll mod

The hook host in `src/recomp_hook.c` lets a `mod.ini` register a `before`,
`after` or `replace` body for an indirect guest call, by label or by guest VA.
`recomp_lookup_manual` consults it before its hand-written overrides, and the
trampolines leave generated guest C untouched. With no hooks registered the
ICALL path is one load of `g_recomp_hook_count` plus a not-taken branch.

The proof mod is `mods/dutch-angle/mod.ini`. It needs no game assets:

```ini
[hooks]
cwclient_mod_render_get_camera = replace camera_roll
```

`cwclient_mod_render_get_camera` resolves to guest VA `0x00188870`
(`CWClient_Mod` vtable +0x318) through `src/recomp_hook_symbols.inc`, which is
generated from `tools/function_names/known_symbols.csv`. `camera_roll` chains
to the untouched function, then rolls the camera basis 14 degrees about the
forward axis. The 3D world leans; the 2D HUD stays level.

## Recipe

Run on omarchy (RX 6600 XT, desktop GL, deferred colour) from the checkout,
with the same `Pa1_TheDream` warp in both runs. Baseline points
`RECOMP_MODS_DIR` at an empty directory; modded points it at `mods/`.

```sh
cd /home/ian/projects/escape-from-butcher-bay
: > /tmp/hotkeys.txt
HOME=/tmp/efbb-home XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 \
  RECOMP_NV2A_FIXED_DEPTH=1 RECOMP_HOTKEY_LIVE=/tmp/hotkeys.txt \
  RECOMP_MODS_DIR=$PWD/mods \
  RECOMP_FB_DUMP=/tmp/efbb-phase2/shot_ \
  RECOMP_FB_DUMP_FLIPS=/tmp/efbb-phase2/trigger \
  timeout 75 ./build-overlay/EscapeFromButcherBay > /tmp/efbb-phase2/run.log 2>&1 &
sleep 32; echo "warp:Pa1_TheDream" >> /tmp/hotkeys.txt
# wait for "[WARP] scene ready -> Pa1_TheDream", then:
sleep 3; : > /tmp/efbb-phase2/trigger
# the engine dumps complete BMPs of the scanout surface; stop after the first:
rm -f /tmp/efbb-phase2/trigger
```

Baseline used `RECOMP_MODS_DIR=/tmp/efbb-phase2/mods-off` (empty). Both runs
reached `scene ready -> Pa1_TheDream (req 1) frame 1905`, so the captures are
the same checkpoint and guest frame. The raw engine dumps are kept as
`capture-before.bmp` and `capture-after.bmp`.

```sh
python3 tools/mac/compose_mod_proof.py \
  --before pipeline/mod-phase2/capture-before.bmp \
  --after  pipeline/mod-phase2/capture-after.bmp \
  --outdir pipeline/mod-phase2 \
  --before-label "BEFORE - Dutch Angle mod disabled" \
  --after-label  "AFTER - Dutch Angle 14 deg enabled"
```

## Result

| file | contents |
|---|---|
| `before.png` | in-level frame with the mod directory empty |
| `after.png` | same checkpoint with `camera_roll` active |
| `comparison.png` | labelled side-by-side, pixel-diff caption |
| `metrics.json` | changed pixels, mean abs diff, MSE, PSNR |
| `baseline-run.log`, `modded-run.log` | full engine logs from both runs |

`metrics.json`: **144,447 / 307,200 pixels differ (47.02%)** at a per-channel
threshold above 8; mean absolute difference 8.77; PSNR 25.14 dB. The tilt, not
a HUD or screenshot rotation: the `Help` label stays level in both panels.

The modded log contains, in order:

```
[OVERLAY] code hooks: 1 applied, 0 rejected
[HOOK] first fire: replace cwclient_mod_render_get_camera @ 0x00188870 (dutch-angle)
[MOD] camera_roll input camera=0x00F7E36C
  row0 1.00000 0.00000 0.00000 0.00000     right
  row1 0.00000 0.00000 -1.00000 0.00000    forward
  row2 -0.00000 1.00000 0.00000 0.00000    up
  row3 -125.00594 97.70762 56.00560 1.00000
[MOD] camera_roll: applying 14.0 degrees
```

## Verification

- Both run logs contain zero fault, segmentation, SIGSEGV or abort lines.
- No `EscapeFromButcherBay` process remained on omarchy or the Mac.
- `ctest --test-dir build-overlay`: 5/5 passed, including `recomp_hook`.
- The standalone overlay test still prints `OK (0 failures)`.
- `python3 scripts/gen_hook_symbols.py --check` (the include now merges the
  per-function symbols with every labelled `Class::Method` vtable slot, and
  leaves out names shared by two addresses) and
  `python3 scripts/gen_repo_map.py --check` both pass.

The previously documented Mac 59.94 fps baseline was not re-measured here:
per instruction the build and the proof run were moved to omarchy. On this
deferred desktop-GL path `Pa1_TheDream` settles at about 7.5–8 presented and
content fps (final samples: baseline 7.81, modded 7.53, within run-to-run
variation), which is the known value for this level and backend. The hook does
not add a measurable frame cost; the host function-call overhead is two
lookups and a 14-degree matrix edit per camera fetch.
