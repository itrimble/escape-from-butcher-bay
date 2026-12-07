# Deck 1280x800 after the resident depth-stencil fix

Build: `main` at `22f8b6c` plus the resident-default fix, cross-built on
omarchy-ai (x86_64, Release). Deployed to `steamdeck.local:~/efbb/` with
`mods/widescreen-16x10/widescreen_16x10.so`.

## Root cause

`src/main.c` seeded `RECOMP_NV2A_FIXED_DEPTH` and `RECOMP_NV2A_GPU_STENCIL`
inside `#ifdef __APPLE__`. On Linux neither was set, so `prepare_fixed_depth()`
returned at its first guard, programs 3 and 4 were never built,
`resident_on()` stayed false, and `nv2a_gl_draw_vsh()` rejected every batch as
`gl-reject` for the flat CPU path. The Deck's `[NV2A GL] resident depth-stencil
off` was that missing default, not a driver limitation: with
`RECOMP_NV2A_FIXED_DEPTH=1` on the unmodified binary, `gpu_vsh` immediately
equalled `drawn`.

## Fix

`src/main.c` seeds both defaults on every platform (overwrite 0, so an explicit
user value still wins). `src/nv2a_gl.c` now says which gate failed and with what
GL state: `resident setup skipped: <reason> (gl error 0xNNNN)`, a one-line
`resident depth-stencil off:` summary of `fixed_depth`, `defer_color`,
`clip_control`, `read_depth_stencil`, `depth_clamp`, programs 3/4, plus the
`glCheckFramebufferStatus` enum when the resident framebuffer is incomplete and
the program info log when a link fails.

## Verified

| host | result |
|---|---|
| macOS | `ctest` 10/10, Metal unchanged |
| omarchy (Mesa 26.2.2, RX 6600 XT) | `ctest` 6/6, builds clean |
| Deck (Van Gogh, Mesa 26.1.2, GL 4.6) | `[NV2A GL] resident depth-stencil on`, `gpu_vsh` equals `drawn` |

Deck numbers at 1280x800 with the widescreen `.so` loaded and the game in its
gamescope session (X11 backend), started with a throwaway data directory:

| level | `gpu_vsh` / `drawn` | depth writes | FPS |
|---|---|---|---|
| `Pa1_Intro` | 688,188 / 688,188 | 139,519 | 60 |
| `Pa1_Pit` | 2,134,343 / 2,180,939 | 265,615 | 19–36 |
| `Pa1_TheDream` (before the crash) | 682,380 / 682,380 | 140,308 | 60 |

`declined=0` throughout and the only non-VSH batches are ones the GL VSH path
cannot represent (`drawn - gpu_vsh` is 0.0–2.1%); this is the first time the
Deck has drawn the world through the GPU VSH path at all.

## The crash this uncovered

`Pa1_TheDream` and `Pa1_PrisonArea` both load, render at 60 fps, then the
process dies 10–20 s later with SIGFPE (exit 136), sometimes SIGSEGV. gdb on
the Deck stops in guest DSOUND code:

    #0 sub_004A0837  #1 sub_004A092F  #2 sub_004A09AC
    #3 sub_0049B6FE  #4 sub_00499982  #5 sub_00499ABB

`sub_004A0837+310` reads `(%rdx,%rsi,1)` with `rsi=0xfe801100` (the Xbox MMIO
window) and `rdx=0x7ffea8000000`, i.e. a guest pointer used as a host offset.
It is **not** caused by the VSH fix: `RECOMP_NV2A_GPU_VSH=0` reproduces it, and
`Pa1_Pit` survived one 70 s run and crashed on the next, so it is
nondeterministic. That is a separate guest/HLE bug; it is why this report has no
fault-free gameplay benchmark and no gameplay screenshot.

## Screenshot status

No new Deck screenshot. The guest framebuffer dump (`RECOMP_FB_DUMP`) is black
under the VSH path: the GL backend renders into its own framebuffer and
presents it directly, so guest scanout RAM is never written. Host capture failed
three ways on SteamOS: `ffmpeg -f x11grab` on `:0` returns black (gamescope
composites outside Xwayland's root), `gamescopectl` 3.16.30.1 has no screenshot
command, and `XGetImage` on the game window fails `BadMatch`. The earlier
`deck-1280x800.png` came from the flat path, before this fix.

## Save safety

The Deck's save directory was backed up first:

    tar -czf /home/deck/efbb-saves-backup.tar.gz -C ~/.local/share xboxrecomp   # 1.8 GB, 182 entries

Every run used `XDG_DATA_HOME=/home/deck/efbb-test-saves`, a throwaway tree,
and selected levels through the in-game F2 switcher with `xdotool`.
`~/.local/share/xboxrecomp/UDATA` is byte-identical to the backup afterwards
(`diff -r` clean, 0 files newer than the run start); only level cache files
under `Cache/` were rewritten, which the game regenerates.

## Reproduce

1. Build `build-deck` on omarchy and copy the binary and `mods/widescreen-16x10/`
   to `~/efbb`.
2. Back up the saves as above and point `XDG_DATA_HOME` at a throwaway tree.
3. Launch inside gamescope (`DISPLAY=:0`, `SDL_VIDEODRIVER=x11`,
   `RECOMP_WS_ASPECT=1.6`), wait ~100 s, send `F2`, `2`, `1`, then `Down` × N and
   `Return` with `xdotool key` to load a level.
4. Watch `[NV2A GL] resident depth-stencil on` and the `gpu_vsh` counter.
