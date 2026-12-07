# Deck 1280x800: resident depth, the real SIGFPE, and a gameplay frame

Build: branch `fix/deck-sigfpe-div-guard` — `main` at `22f8b6c`, the zoom-lens
and Deck-evidence commits of PR #3, the resident depth-stencil default of PR #4,
the SIGFPE guard, and a present-aspect fix — cross-built on omarchy (x86_64,
Release) as `build-deck`. Deployed to `steamdeck.local:~/efbb/` with
`mods/widescreen-16x10/widescreen_16x10.so`.

## Root cause: resident depth-stencil off on Linux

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
user value still wins). `src/nv2a_gl.c` says which gate failed and with what GL
state: `resident setup skipped: <reason> (gl error 0xNNNN)`, a one-line
`resident depth-stencil off:` summary of `fixed_depth`, `defer_color`,
`clip_control`, `read_depth_stencil`, `depth_clamp`, programs 3/4, plus the
`glCheckFramebufferStatus` enum when the resident framebuffer is incomplete and
the program info log when a link fails.

## The `SIGFPE`: a guest divide by zero, not the APU MMIO trap

The old gdb stop in `sub_004A0837+310` (`movzbl (%rdx,%rsi,1)`, `rsi=0xfe801100`)
is a normal trapped APU MMIO read: `0xFE801100` is inside the APU register
window, `rdx` is the APU RAM pointer (`0x7ffea8000000`), and gdb intercepts the
SIGSEGV before `on_fault()` can emulate it. With SIGSEGV and SIGBUS passed to
the title's own handler, gdb stops on the fault that actually ends the process:

    Thread 32 "guest" received signal SIGFPE, Arithmetic exception.
    0x0000555557a31b5b in sub_00416160 ()
    => 0x555557a31b5b <sub_00416160+810>:  div %rcx
    rax 0x0   rdx 0x0   rcx 0x0
    #0 sub_00416160  #1 sub_002FA840  #2 sub_002F3AA0  #3 sub_0041EAE0
    #4 bridge_run_thread_inline  #5 bridge_thread_main

`sub_00416160` is the lifted CRT 64-bit signed divide helper (`_alldiv`); the
call at `sub_002FA840+0x3BD` rounds a count up to `esi`, and `esi` is zero. The
faulting thread is a guest worker `PsCreateSystemThreadEx #5` started at
`0x0041EAE0` with context `0x002F3AA0` — not the DSOUND/APU thread of the earlier
stop. The lifter emits C
`/` and `%` for a guest `div`/`idiv`: arm64's `SDIV` returns 0 and the Mac
carries on, while x86-64 raises `#DE` and the process dies. It is a race with
the level stream — it hit twice in the previous session and once here — which is
why the same level sometimes loads and sometimes dies.

Evidence: `deck-gdb-sigfpe-20261207.log` (pre-fix binary, dies on the divide)
and `deck-gdb-divguard-20261207.log` (same delayed-warp recipe on this build,
runs to the timeout with no signal).

## Fix: complete the divide with the arm64 result

`xboxrecomp/src/platform/posix_div_guard.c`, called from the SIGFPE handler in
`src/main.c` before the generic crash path, decodes the faulting `div`/`idiv`.
When the divisor is zero it writes quotient 0 and remainder 0, advances RIP past
the instruction and resumes — the arm64 `SDIV` result, without editing re-lifted
C. Register operands only: that is the form every lifted divide materialises,
and anything else is still reported by the crash path. The first eight hits log
`[DIV] guest div by zero at host pc ... -> 0 (arm64 SDIV result)`.

The guard was exercised on the same binary in a Linux desktop run (RX 6600 XT,
Mesa 26.2.2) at 1280x800: two `[DIV]` lines appeared immediately after
`Pa1_TheDream` loaded, the guest continued, and the run held 59.68-60.04 fps for
60 s (5,942,660 batches, `gpu_vsh == drawn`, `declined=0`). Log:
`pipeline/linux-desktop-20261207.log`. That run loaded the repository's whole
mods directory, where `zoom-lens` takes the shared viewport hook from
`widescreen-16x10`, so its framing is not the 16:10 evidence.

## The 16:10 frame

The guest still renders its 16:10 projection into the 640x480 buffer. The
framebuffer window pinned the SDL logical size to 640x480, and sdl2-compat
letterboxes that 4:3 box inside a 16:10 window, so the Deck showed a pillarboxed
image and `SDL_RenderReadPixels` (which reads the viewport) returned a one-sided
crop. `fb_present_sdl.c` now sizes the logical box from `RECOMP_WS_ASPECT`
(640x400 at 1.6): a 1280x800 window takes the whole frame and the anamorphic
projection is undone exactly as on the Metal path. The capture uses the existing
`RECOMP_SDL_FRAME_CAPTURE` path; no new renderer or capture code.

## Verified

| host | result |
|---|---|
| macOS | `ctest` 10/10, Metal unchanged |
| omarchy (Mesa 26.2.2, RX 6600 XT) | `build-deck` and `build-default` clean, `ctest` 6/6; 1280x800 run at 59.68-60.04 fps, guard fired twice |
| Deck (Van Gogh, Mesa 26.1.2, GL 4.6) | 120 s fault-free `Pa1_TheDream` at 1280x800 |

Deck run, `Pa1_TheDream`, X11 backend in the Deck's 1280x800 desktop session with
the widescreen `.so` loaded and a throwaway data directory:

| `gpu_vsh` / `drawn` | depth writes | present | `declined` | duration |
|---|---|---|---|---|
| 14,849,389 / 14,849,389 | 985,570 | 59.80–60.05 fps | 0 | 120 s after scene ready |

There are zero `[FAULT]`/SIGFPE lines in the run. The guard did not have to fire
in this run (the race is nondeterministic); the same divide was reproduced on
the pre-fix binary under gdb; the guard implements that completion.

## Screenshot

During the 120 s run, with the same environment:

    RECOMP_SDL_FRAME_CAPTURE=/tmp/deck-gameplay.bmp
    RECOMP_SDL_FRAME_CAPTURE_REPEAT=1

The BMP was pulled to the Mac and checked: header `1280x800`, non-uniform
content across all 1280x800 pixels, a real guest frame (Riddick and the guards,
the subtitle "You don't move until I say so."). The widescreen hook logged
`FOV 90.0000 -> 100.3889, aspect 1.3333 -> 1.6000` in the same run, so the frame
is 16:10 Hor+. Converted to `pipeline/deck-vsh/deck-1280x800.png`; the run log
is `pipeline/deck-vsh/deck-run-sigfpe-20261207.log`.

## Verification checklist

- Mac `ctest --test-dir build`: 10/10.
- omarchy `ctest --test-dir build-default`: 6/6.
- `bash tools/ci/check_mods.sh`: 4 plugins compile and link no game symbols.
- Deck `UDATA`: 0 files newer than the run start.
- 0 stray `EscapeFromButcherBay` processes on all machines.

## Save safety

The save directory was backed up before the session:

    tar -czf /home/deck/efbb-saves-backup.tar.gz -C ~/.local/share xboxrecomp   # 1.8 GB, 182 entries

Every run used `XDG_DATA_HOME=/home/deck/efbb-test-saves`, a throwaway tree, and
selected `Pa1_TheDream` through the live hotkey file
(`RECOMP_HOTKEY_LIVE`, `warp:Pa1_TheDream`) after the intro was up, so no
synthetic keystrokes were needed. `~/.local/share/xboxrecomp/UDATA` has no file
newer than the run start; the game wrote only to the throwaway tree.

## Reproduce

1. Build `build-deck` on omarchy and copy the binary and `mods/widescreen-16x10/`
   to `~/efbb`.
2. Point `XDG_DATA_HOME` at a throwaway tree.
3. Launch in the desktop session:

       DISPLAY=:0 XAUTHORITY=/run/user/1000/xauth_kXvOwu SDL_VIDEODRIVER=x11 \
       RECOMP_WS_ASPECT=1.6 RECOMP_HOTKEY_LIVE=/tmp/hotkeys.txt \
       ./EscapeFromButcherBay

4. After ~120 s append `warp:Pa1_TheDream` to `/tmp/hotkeys.txt`.
5. Watch `[NV2A GL] resident depth-stencil on`, `[PB] present` near 60 fps, and
   `gpu_vsh` equal to `drawn` with `declined=0`.
