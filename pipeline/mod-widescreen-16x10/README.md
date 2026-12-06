# Widescreen 16:10 FOV — visual proof

A real in-level FOV change driven by the `RECOMP_ICALL` hook host, captured on
the Mac Metal build at the deterministic `Pa1_TheDream` dialogue checkpoint.

## Result

| | |
|---|---|
| Hook | `wclient_render_modify_viewport` @ `0x0022A6D0` (vtable `+0x320`) |
| Implementation | `replace widescreen_16x10` |
| Viewport field | `FOV +0x04`: `90.0` → `100.3889` degrees |
| Aspect `+0x08` | left at `1.3333` so the 2D HUD keeps its screen anchors |
| Build | Mac Metal, `build/EscapeFromButcherBay`, ctest 10/10 |
| Guest rate | 59.94 fps (same as baseline) |
| Faults / stray processes | 0 / 0 |

`before.png` is the unmodified frame; `after.png` is the first frame after the
hook was enabled in the same boot, so camera, characters, lighting and HUD state
are identical. `comparison.png` is the labelled side-by-side with the pixel
diff. `metrics.json` holds the numbers; `capture-*.bmp` are the raw engine
dumps; `run.log` is the full run log.

```
pixel diff 32.76% (100628/307200 px, per-channel > 8)
mean abs diff 7.11   PSNR 26.47 dB
```

The 3D view gains visible corridor, ceiling and side geometry; the 2D "Johns"
caption and the HUD stay at the same screen position and remain readable.

## How it was captured

`tools/mac/capture_frames.py ws-enginepair --ws-pair --settle 6` boots from the
fixed save, drives to gameplay, then dumps the engine framebuffer twice from
the same boot. `RECOMP_WS_TOGGLE=/tmp/ws-mac-on` gates the hook: the file is
absent for the baseline dump and created for the modded dump. This avoids
run-to-run camera drift and is stricter than two separate boots.

The hook is a **replace** hook on the viewport record the engine is about to
copy into its render context. It chains to the original implementation, then
raises only the FOV field. The live record was confirmed with the
`viewport_dump` diagnostic before the change.

## Caveats

- This is a **uniform FOV widening**, not strict Hor+. Raising `VP_ASPECTRATIO`
  to `1.6` instead shifted and scaled the 2D HUD with the 3D viewport (tested),
  so the shipped hook leaves the aspect field at 4:3. On a 16:10 display this
  gives the horizontal coverage without stretching the HUD, but the vertical
  FOV grows as well. A strict Hor+ that keeps vertical FOV fixed needs a
  separate UI viewport.
- The capture harness runs offscreen, so `[FBWIN] presented` reads 0.00; the
  meaningful in-game rate is `guest 59.94 fps`, unchanged from baseline.
- The hook writes the viewport field after the game object's
  `Render_ModifyViewport` override, immediately before the engine copies it.
  It does not touch the camera matrix, so game logic sees the same camera.

## Reproduction

```sh
cmake --build build --parallel 1
EFBB_BIN=$PWD/build/EscapeFromButcherBay \
python3 tools/mac/capture_frames.py ws-enginepair --ws-pair --settle 6 -- \
  RECOMP_MODS_DIR=$PWD/mods RECOMP_WS_TOGGLE=/tmp/ws-mac-on
```

`mods/widescreen-16x10/mod.ini`:

```ini
[hooks]
wclient_render_modify_viewport = replace widescreen_16x10
```

`RECOMP_WS_FOV` overrides the angle (default 100.3889); `RECOMP_WS_TOGGLE`
names the gate file. The hook is inactive when the gate file is absent.
