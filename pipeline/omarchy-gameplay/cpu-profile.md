# omarchy — active gameplay and CPU profile

Host: omarchy (BOSGAME M5, Ryzen, Radeon RX 6600 XT, 2560x1600), Mesa 26.2.2,
desktop GL 4.6.  Build `build-default` at `d529f13` (the M1/M2 tree), configured
with `-DCMAKE_BUILD_TYPE=Release`.  The game files and generated guest C were
symlinked from the read-only checkout; the work tree is in `/tmp/efbb-work`.

## What was captured

`gameplay.png` is a real player-view frame from `Pa1_PrisonArea`, the tutorial
cell, with the "Info" journal prompt and the subtitle overlay.  The game window
was tiled by Hyprland into a 765x976 logical tile (1224x1561 physical); the
screenshot is cropped to the 4:3 game content (1224x919).  It is the frame from
the windowed run, not a title card or a cutscene.

Actual simulated rate, `[FBWIN] presented` over 2 s windows:

| run | scene | rate |
|---|---|---|
| windowed, 765x976 tile | Pa1_PrisonArea tutorial | 30-33 fps (one 51.9 burst) |
| fullscreen 1600x1000 attempt | Pa1_PrisonArea tutorial | 18-19 fps |
| windowed, 765x976 tile | Pa1_TheDream opening | **6.0 fps** (the ~7.5 cap) |

The fullscreen tutorial capture hit a transition and produced a corrupt frame,
so the valid image above is from the windowed run.  The profile logs are from
the fullscreen run and from `Pa1_TheDream`; both are retained.

## Method

`perf` is not installed and `kernel.perf_event_paranoid=2`; `eu-stack` is
blocked by Yama (`Operation not permitted` for a sibling process).  The profile
therefore uses the allowed per-thread wall-clock method: every 0.5 s for 20 s,
read `utime`/`stime` from `/proc/<pid>/task/<tid>/stat`, and normalize by
`SC_CLK_TCK=100` and the 20 s window.  The run also had `RECOMP_PB_TIMING=1`,
which reports the pushbuffer phase timers every 2 s.

`gameplay.png` and `profile-windowed.json` are the windowed tutorial run;
`profile-fullscreen.json` is the 1600x1000 tutorial run; `profile-thedream.json`
is the `Pa1_TheDream` cap.  Raw logs: `run-window.log`, `run.log`,
`run-thedream.log`.

## The ~7.5 FPS cap: Pa1_TheDream

6.0 fps, 2127 draws/frame, 20 s window, 27.86 CPU-seconds total:

| thread | CPU s | % of one core | % of all CPU |
|---|---:|---:|---:|
| `nv2a` (pushbuffer + vertex + texture) | 17.40 | **87.0** | 62.5 |
| `guest` (two busy recomp threads) | 2.88 | 14.4 | 10.3 |
| 16 x `raster` | 5.30 | 1.7 each | 19.0 |
| main / gdrv / audio / ktimer / ohci | <0.9 | <2.5 | <3.5 |

The `nv2a` thread is the cap.  Its two timers dominate the 2 s intervals:

```
[PB] interval vertex transform=1149-1231 ms runs=2.62M-2.84M reused=4.31M-4.68M
[NV2A GL] texture cache ... lookup=230-232 ms decode=667.3 ms
[PB] interval raster=46-52 ms scanout copy=3-4 ms
```

The CPU **vertex transform is 1.15-1.23 s of every 2 s** (57-62% of the wall),
and **texture decode is another 0.667 s** (33%).  The GPU rasteriser is only
2-3%; `ktimer`/`ohci`/present are background noise.  This is not a sync or
polling cap and not the guest recompiler.

The batch line explains it:

```
[NV2A] GPU batches drawn=406147 gpu_vsh=0 declined=0 ...
```

`gpu_vsh=0`: not one batch used the GPU vertex-shader path, even though every
batch reached the GPU (`declined=0`).  The backend is drawing pre-transformed
vertices; `try_gpu_vsh_draw()` in `nv2a_pb_exec.c` never takes the batch.

## The other regime: fullscreen tutorial

At 1600x1000 the picture changes: 18-19 fps, 80.1 CPU-seconds, and the **16
`raster` threads** take 4.1 s each (65 s, 81% of CPU; 3.25 cores), while `nv2a`
takes 12.7 s (63% of one core).  The phase timer is
`raster=580-663 ms` per 2 s and `vertex=332-396 ms`.  The batch line shows
`drawn=35-36k declined=23-24k`, with `depth=3.1k stencil=42`; the declined
batches fall back to the software rasteriser.  At this resolution the CPU
rasteriser, not the vertex transform, is the wall.

So the cap depends on the scene and the output size, but both regimes are
CPU-side: vertex transform at the small window, software raster at 1600x1000.

## Highest-leverage fixes, in order

1. **Make GPU VSH actually draw.**  It is zero today; the CPU vertex transform
   is 57-62% of the wall at the 7.5 cap.  This is the single highest-leverage
   change.  Removing it projects `167 ms -> ~67 ms`, about 6 -> 15 fps at
   `Pa1_TheDream`; combined with the next item, ~22 fps.
2. **Cut the 667 ms/2 s texture decode on the `nv2a` thread** (the second
   33%).  Decode once into the GL texture cache, or move the decode to a
   worker, so the pushbuffer thread stops doing it.
3. **Keep the declined batches on the GPU.**  At 1600x1000 22-24k batches
   decline (depth/stencil) to the 16-thread CPU rasteriser, which is 81% of
   CPU time.  A GL depth/stencil path for those batches is the fullscreen fix.

Do not spend time on `ktimer`/`ohci`/present sync, the guest recompiler, or the
GL presenter: together they are under 4% of the profile.  The 30-60 FPS goal
needs (1) and (2); (3) is what keeps it there at full resolution.

## Reproduce

```sh
# on omarchy, with /tmp/efbb-work and the game files present
cd /tmp/efbb-work
python3 /tmp/omarchy_m3.py --level Pa1_PrisonArea --profile-seconds 20
python3 /tmp/omarchy_m3.py --level Pa1_TheDream --profile-seconds 20 \
  --outdir /tmp/efbb-work/pipeline/omarchy-thedream

# the harness writes profile.json, run.log and gameplay.png in each directory
```

The harness launches with `HOME=/tmp/efbb-home`, `XDG_RUNTIME_DIR=/run/user/1000`,
`WAYLAND_DISPLAY=wayland-1`, `RECOMP_HOTKEY_LIVE=/tmp/hotkeys.txt`,
`RECOMP_PAD_LIVE=/tmp/pad.txt`, `RECOMP_NV2A_FIXED_DEPTH=1` and
`RECOMP_PB_TIMING=1`.  It warps with a `warp:<level>` hotkey, walks once, grabs
the window, samples the 20 s profile and sends SIGINT.  No stray process was
left after any run.

## Update 2026-12-06: GPU VSH unblocked

`gpu_vsh=0` was not a runtime rejection. The whole GL VSH implementation sat
behind `#ifdef __APPLE__` at `src/nv2a_gl.c:5753`; Linux linked the `#else`
stub at 7232, so `try_gpu_vsh_draw()` called a function that always returned 0
and every programmable batch took the CPU vertex transform. Compiling the same
GL 4.1 path on Linux, with no-op stubs for the macOS-only visibility/barrier
state, changes the result immediately.

| run | before | after |
|---|---:|---:|
| Pa1_TheDream, windowed | 6.0 fps | 41.6-59.4 fps |
| Pa1_PrisonArea, windowed | 30-33 fps | 42.9-59.2 fps |
| Pa1_PrisonArea, 1600x1000 | 18-19 fps | 59.4-59.6 fps |

`[NV2A] GPU batches` now has `gpu_vsh == drawn` (1.5M at TheDream, 516k at the
1600 prison run), `declined=0`, and `vsh ok=42 fail=0 prog=0 sparse=0 attr=0`.
The 22-24k fullscreen CPU-raster declines are gone. The CPU baseline for
`Pa1_PrisonArea` at 1600x1000 is 25.5 fps against the VSH 59.2-59.6 fps. The
prison's corrugated wall texture is striped in both the CPU and VSH frames;
that is the level art, not a VSH difference. `ctest` is 6/6 with no faults or
strays.

The texture numbers in the old profile were cumulative, not per 2 s.
`uploads=467/516` and `decode=445.3/503.6 ms` stay flat while `hits` climbs,
and `lookup` grows about 0.3 ms per interval. The 445-503 ms is a one-time
level-load decode, not a steady-state cost. The cache reaches roughly 4.1M
hits, 174 live entries and 640 MB hashed; there is no per-frame decode left,
so the `glCompressedTexImage2D`/`glTexStorage2D` rewrite is not on the
critical path. The old "667 ms/2 s" line is a misread of the cumulative
counter.

The 16:10 HUD scale is now in the GL flat shader: `ui_x = (4/3)/ws_aspect` is
applied only to the 2D flat path. The first attempt applied it to the 3D VSH
programs as well; that is why the 16:10 frame looked striped. The 3D programs
keep `ui_x=1.0`. At 16:10 the 1600x1000 run is 59.5 fps with `declined=0`.

Remaining: the 1600x1000 present is 59.4-59.6, not a locked 60; the windowed
run still varies 42.9-59.2 during level load and UI. The player-control claim
still needs a live input session. Screenshots: `gpu-vsh-prisonarea-16x10.png`,
`gpu-vsh-prisonarea-16x9.png`, `cpu-baseline-prisonarea.png` and
`gpu-vsh-thedream.png`.
