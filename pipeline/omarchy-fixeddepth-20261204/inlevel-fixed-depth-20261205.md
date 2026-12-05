# In-level fixed-depth run on omarchy, 2026-12-05

Re-check of the D24S8 crash fixed in `87fd4df`, after the overlay work. Build
`build-overlay` on the omarchy checkout, desktop GL 4.6 (Core Profile), Mesa 26.2.2,
AMD Radeon RX 6600 XT (radeonsi, navi23, ACO, DRM 3.64).

Command (from the project root on the box):

```sh
HOME=/tmp/efbb-home XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 \
RECOMP_NV2A_FIXED_DEPTH=1 MESA_DEBUG=1 RECOMP_EFBB_TRACE=1 \
RECOMP_HOTKEY_LIVE=/tmp/hotkeys.txt timeout 85 ./build-overlay/EscapeFromButcherBay
```

`warp:Pa1_TheDream` was appended to the hotkey file at 45 s. The process ran the full
85 s and was stopped by `timeout`; exit 124 means it never crashed.

| check | result |
|---|---|
| warp | `[WARP] scene ready -> Pa1_TheDream (req 1) frame 2666` |
| crash / fault lines | 0 |
| Mesa or GL errors | 0 |
| `[NV2A GL] ordered path` lines | 0 |
| `[FRAME]` lines | 73 over 82.7 s |
| frame cadence | 1148 ms mean, 0.87 fps |
| stray processes | none (`pgrep -fa build-overlay/EscapeFromButcherBay`) |

The renderer reported `context: desktop GL 4.6 (Core Profile) Mesa 26.2.2-arch1.1`.
So the packed depth-stencil readback crash is gone with the fix in `87fd4df`, and the
remaining gap against the 60 FPS target is throughput: ~0.87 fps here with tracing and
fixed-depth on, against the ~1.7 fps recorded earlier without tracing.

Raw log: `/tmp/fixeddepth-check.log` on omarchy (not committed).
