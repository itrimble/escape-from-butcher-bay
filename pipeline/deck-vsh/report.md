# Deck 1280x800 benchmark, merged main (22f8b6c)

Build: `main` at `22f8b6c`, cross-built on omarchy-ai (x86_64, Release) as
`build-deck/EscapeFromButcherBay`, 48,503,688 bytes. `objdump -T` reports a
maximum requirement of `GLIBC_2.38`; the Deck carries 2.43, and `ldd` on the
Deck resolves every NEEDED library (SDL2, epoxy, EGL, libcrypto).

Deployed to `steamdeck.local:~/efbb/` together with
`mods/widescreen-16x10/widescreen_16x10.so` (Linux, built on omarchy) and its
`mod.ini`. Run inside the Deck's gamescope session (`-w 1280 -h 800`):

    DISPLAY=:0 XDG_RUNTIME_DIR=/run/user/1000 SDL_VIDEODRIVER=x11 \
    SDL_AUDIODRIVER=dummy RECOMP_PRESENT_VSYNC=1 RECOMP_WS_ASPECT=1.6 \
    RECOMP_MODS_DIR=mods ./EscapeFromButcherBay

The plugin loads: `[PLUGIN] loaded widescreen-16x10`, `[OVERLAY] code plugins:
1 loaded, 0 failed`, `[HOOK] first fire: replace wclient_render_modify_viewport`.

## What the frame is

The dumped frame is the **title screen**, not gameplay. The run boots to the
attract screen and the save sits behind the main menu; a pad timeline known to
load the *fps60* checkpoint was replayed, but on the Deck's own saves it walked
into the "new game will erase all your saves" confirmation instead. I stopped
there rather than risk the saves, so the numbers below describe the title
screen, not Pa1_PrisonArea or Pa1_TheDream. They still measure the renderer
(one static 3D scene, HUD, 8-9 fps), and the VSH blocker is scene-independent.

## Measured

| field | value |
|---|---|
| presented / guest FPS | 8.0–9.0, steady (was 1–3 on the 1 December build) |
| `gpu_vsh` batches | **0** |
| `declined` | 0 |
| batches drawn | 200,430, all on the flat path (`drawn_textured=200430`) |
| renderer | AMD Custom GPU 0405 (radeonsi, vangogh), Mesa 26.1.2, desktop GL 4.6 |
| audio | DSP stubbed passthrough, SDL2 backend, 0 underruns or errors |
| faults | 0 (run ended by the 135 s timeout, no panic or segfault) |
| stray processes | 0 (`ps -eo comm` shows no `EscapeFromButc`) |

## Why `gpu_vsh` is 0

`[NV2A GL] resident depth-stencil off` is the cause. `nv2a_gl_draw_vsh()`
begins with `if (initialized < 0 || !resident_on()) return 0;`, and the batch
loop counts that return as `gl-reject`. A traced run reports:

    [NV2A] vsh-skip gl-reject=9115
    [NV2A GL] vsh calls=9216 draws=0 verified=0 fail=0 prog=0 sparse=0 attr=0

so every VSH call is rejected before the program, sparse-range or attribute
checks (all zero), and the flat CPU-driven draw path does the work at 8–9 fps.
`resident_on()` on desktop GL requires deferred colour (on), clip control,
depth clamp and programs 3 and 4; one of those is not initialising on this Mesa
build. The 16:10 aspect is not the cause: the same rejection appears with
`RECOMP_WS_ASPECT` unset.

Raising the limit or forcing `RECOMP_NV2A_RESIDENT=1` does not help while the
underlying program is missing, so the VSH path stays off until the residency
setup is fixed. That is a renderer bug, not a deployment one.

## Screenshot

`deck-1280x800.png` is composed from the guest 640x480 framebuffer dump of this
run (`shot_scan_00331.bmp`, the title screen) scaled anamorphically to the
presenter's 1280x800 output, which is what gamescope displays. It is not a
literal panel capture; the run was driven over SSH, and the Deck's display was
in its game-mode session.

## Reproduce

1. Build `build-deck` on omarchy (`cmake -S . -B build-deck -G Ninja
   -DCMAKE_BUILD_TYPE=Release && cmake --build build-deck --target
   EscapeFromButcherBay --parallel 2`).
2. Copy the binary and `mods/widescreen-16x10/` to `~/efbb` on the Deck.
3. Run the command above for 135 s and read `/tmp/deck-run2.log`.
