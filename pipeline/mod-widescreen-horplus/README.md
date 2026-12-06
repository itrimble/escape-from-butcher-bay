# Widescreen 16:10 — strict Hor+ with a 4:3 HUD pillarbox

`widescreen_16x10` is now an external code mod, not a host-compiled hook.  A
single boot of the Mac Metal build at the deterministic `Pa1_TheDream` courtyard
checkpoint dumps the guest frame before and after the mod, so the camera, the
characters and the lighting state are the same on both sides.

## Result

| | |
|---|---|
| Plugin | `mods/widescreen-16x10/widescreen_16x10.dylib` (`.so` on Linux) |
| Hook | `wclient_render_modify_viewport` @ `0x0022A6D0`, `replace` |
| Guest write | `+0x04` horizontal FOV `90.0` → `100.3889`; `+0x08` aspect `1.3333` → `1.6` |
| Formula | `tan(new_fov/2) = tan(old_fov/2) * new_aspect / old_aspect` |
| Host target | `RECOMP_WS_ASPECT=1.6` → `1920x1200` internal, presenter `1.6` |
| 2D HUD | NDC x scaled by `(4/3)/aspect = 0.8333` about screen centre |
| Mac rate after the flip | `60.44 fps` (`[PB] present`), one 53.8 fps reallocation frame |
| Faults / strays | 0 / 0 |
| CTest | 10/10 |

The guest still emits a 640x480 anamorphic frame.  The proof canvas is the
16:10 display, 768x480: `before` is the unmodified 4:3 frame centred with 64 px
pillarbox bars, `after` is the modded frame stretched horizontally by 1.2 — the
same stretch the presenter applies.  The central 640 px of the after frame is
therefore the same 90° field as the before frame, while the side bands are new.

```
total diff          17.35%   (63954 / 368640 px, per-channel > 8)
central 4:3 window   5.58%
left / right bands  82.66% / 69.69%
PSNR                29.26 dB
HUD caption bbox    x 107..156, y0 345 on both; width delta 0, y delta 0
```

`before.png`, `after.png`, `comparison.png` and `metrics.json` are here;
`run.log` is the full capture log.  The source frames are
`shot_scan_00018.bmp` (baseline) and `shot_scan_00019.bmp` (modded) in
`/tmp/efbb-cap-ws1610final-20261205-204122/` on the capture machine.

## Why a renderer-side HUD toggle

`tools/function_names/known_symbols.csv` has no clean 2D ortho pass to hook:

- `projection_matrix_build` (`0x001ACEA0`) is called directly from
  `0x001A9DB2`, so an `RECOMP_ICALL` hook would not fire.
- `cwclient_mod_render_gui` (`0x00187D90`) is reachable through the vtable, but
  it receives the same `CRC_Viewport` the 3D view uses and copies it into the
  client (`+0x1B8C`) before calling the render slots.  Changing that viewport
  changes the HUD's projection but cannot place it in a centred 4:3 region once
  the presenter stretches the 640x480 buffer to 16:10.
- `cwclient_mod_render_set_viewport` (`0x00188850`) is the engine viewport
  setter, again shared by the 3D and GUI paths.

The minimal fix is therefore in the renderer, not in a guest call: the shared
vertex shader multiplies NDC x by `(4/3)/aspect` for depth/stencil-free draws,
which is the existing 2D-UI heuristic in `nv2a_metal.mm`.  `RECOMP_WS_TOGGLE`
gates the guest hook and this scale together, so one boot can capture both
states.  Nothing here changes generated guest C or direct-call sites.

## Reproduce

```sh
cmake --build build --parallel 1
ctest --test-dir build --output-on-failure

rm -f /tmp/ws-mac-on
EFBB_BIN=$PWD/build/EscapeFromButcherBay \
python3 tools/mac/capture_frames.py ws1610final \
  --drive courtyard --ws-pair --ws-pair-press "" --settle 5 \
  --ws-pair-wait 2.5 --toggle-file /tmp/ws-mac-on -- \
  RECOMP_MODS_DIR=$PWD/mods RECOMP_WS_TOGGLE=/tmp/ws-mac-on RECOMP_WS_ASPECT=1.6

python3 tools/mac/compose_ws_proof.py \
  --before /tmp/efbb-cap-ws1610final-*/shot_scan_00018.bmp \
  --after  /tmp/efbb-cap-ws1610final-*/shot_scan_00019.bmp \
  --outdir pipeline/mod-widescreen-horplus --aspect 1.6
```

`RECOMP_WS_ASPECT` also accepts any aspect in `1.0..3.0`; the plugin publishes
the default `1.6` before the host render config is read, so enabling the mod in
`mod.ini` is enough.  `mods/widescreen-16x10/mod.ini` has `plugin =
widescreen_16x10` and no `[hooks]` section.

## Caveats

- The Linux desktop-GL backend builds the same `.so` and uses the plugin's
  guest write, but the 2D HUD scale is wired into the Metal vertex shaders only;
  the GL pillarbox uniform is still open.
- The renderer-side scale applies to every depth/stencil-free draw, including
  full-frame 2D effects on the VSH path.  Flat full-screen draws are excluded by
  their bounds; a VSH full-screen wash would be compressed horizontally.
- The capture is offscreen, so `[FBWIN] presented` is 0.00; the meaningful rate
  is `[PB] present`, which is 60.44 fps after the flip.
