# Shoulder Cam — external gameplay camera offset

`mods/shoulder-cam/shoulder_cam.c` is the third external code mod.  It links no
game symbols, resolves `CWClient_Mod::Render_GetCamera` through `EfbbModApi` v1,
and replaces `0x00188870`.  The hook chains to the untouched function, then
translates the returned camera by a configurable world-space offset along its
own right and up axes.  The look direction and the 2D HUD are unchanged.

The shipped record is a camera-to-world matrix: rows 0/1/2 are right/forward/up,
row 3 is the eye position, and the offset is added to row 3.  A view matrix
(translation in column 3) is also handled; the layout is chosen from which
translation block is non-zero.

| | |
|---|---|
| Plugin | `mods/shoulder-cam/shoulder_cam.dylib` (`.so` on Linux) |
| Hook | `cwclient_mod_render_get_camera` @ `0x00188870`, `replace` |
| Offset | right `0.75`, up `0.25`, forward `0.0` world units |
| `RECOMP_CAM_RIGHT/UP/FORWARD` | override the three offsets |
| `RECOMP_CAM_TOGGLE` | gate file for a same-boot A/B |
| Isolation | only `mods/shoulder-cam` loaded (`RECOMP_MODS_DIR`) |
| Rate | `60.13 fps` after the flip; one 55.4 fps reallocation frame |
| Faults / strays | 0 / 0 |
| CTest | 10/10 |

`before.png` and `after.png` are `shot_scan_00020.bmp` and
`shot_scan_00021.bmp` from the same boot, same checkpoint, same pad timeline.
The pair differs by the camera offset alone.

```
pixel diff 9.18% (28194 / 307200 px, per-channel > 8)
mean abs diff 3.12   PSNR 33.53 dB
```

The 2D HUD stays put: the "Johns" caption and the "Help R" prompt keep their
screen positions; the 3D view shifts left (camera right) and down (camera up).
The corridor is dark and symmetric, so the change reads more clearly in the
comparison than in the two separate frames.

## A gate-cache bug worth keeping in the record

The first capture ran at `44.9 fps`, not 60.  The camera function is called
many times per frame, and the hook checked `RECOMP_CAM_TOGGLE` with `access(2)`
on every call.  Re-reading the gate every 64 calls (the capture flips it
seconds apart) restored the rate to `60.13 fps` and left the same proof pair.
Offsets are now read once in `efbb_mod_init`.

## Reproduce

```sh
cmake --build build --parallel 1
ctest --test-dir build --output-on-failure
mkdir -p /tmp/efbb-mods-shoulder
ln -sfn "$PWD/mods/shoulder-cam" /tmp/efbb-mods-shoulder/shoulder-cam
rm -f /tmp/cam-mac-on
EFBB_BIN=$PWD/build/EscapeFromButcherBay \
python3 tools/mac/capture_frames.py shoulder4 \
  --drive courtyard --ws-pair --ws-pair-press "" --settle 5 \
  --ws-pair-wait 2.5 --toggle-file /tmp/cam-mac-on -- \
  RECOMP_MODS_DIR=/tmp/efbb-mods-shoulder RECOMP_CAM_TOGGLE=/tmp/cam-mac-on

python3 tools/mac/compose_mod_proof.py \
  --before /tmp/efbb-cap-shoulder4-*/shot_scan_00020.bmp \
  --after  /tmp/efbb-cap-shoulder4-*/shot_scan_00021.bmp \
  --outdir pipeline/mod-shoulder-cam \
  --before-label "BEFORE - shipped camera" \
  --after-label "AFTER - shoulder cam (right 0.75, up 0.25)"
```

`run.log` is the full capture log, including the camera matrix, the chosen
layout, the offset, the 60 fps segments and the 0-fault tail.

## Caveats

- This is a translation, not an orbit: the camera keeps the shipped look
  direction, so the player is not re-centred.
- Offsets are world units and are not collision-checked; a large value can put
  the eye inside geometry.
- The hook applies whenever the gate is open; `RECOMP_CAM_TOGGLE` makes the
  before/after pair possible without a second boot.
