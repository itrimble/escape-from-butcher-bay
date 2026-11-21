# Diary log

Update this when the port moves. The reader-facing story is `post.md`.
This file is the lab notebook. Do not publish it as the article.

## 2026-11-20 evening (this Mac, M4 Max)

Draft created. Not published. No branch, no push, no deploy.

Pictures included, all from the Linux desktop, all looked at before they went in:

- `linux-framebuffer-half.png` from `pipeline/perf-gen1.yFHF/fb_title.png`, 320x240, file time 15:41. Left half black, gate on the right.
- `linux-title-logo.png` from `pipeline/perf-res1.xClb/t.png`, 480x360, file time 16:54.
- `linux-main-menu.png` from `pipeline/perf-res1.xClb/m.png`, 480x360, file time 16:54.
- `linux-gameplay-streaks.png` from `pipeline/perf-gp9.lPJ6/gp0.png`, 480x360, file time 17:36.

Rejected: `pipeline/packed-stencil.121116/wall.png` and `pipeline/packed-stencil.112731/game-view.png` (full desktop, other windows, a username). `pipeline/packed-stencil.112731/title-now.png` is essentially black. The side-by-side `gp.png` files are the same frame twice.

Numbers in the draft are from `Handover.md` (20 November section) and the 19 November renderer line that names an Apple A18 Pro. Not re-measured in this session. This Mac has no native binary and no frame.

Code state at the end of this note: `CMakeLists.txt`, `src/main.c` and `src/nv2a_gl.c` were copied from `/tmp/efbb` onto the project tree. That includes the Apple context work from earlier in the day and the refusal added this sitting: if the resident draw declines, depth, stencil and occlusion stay on the CPU instead of the image/atomic path this Mac does not have. The vertex-program emitter, the Mac compile, and a boot were not done. Nothing was committed.

Next picture worth adding: the first frame this Mac actually presents, one window, with the title-bar frame rate in the caption. Until then do not write that the Mac runs the game.

## 2026-11-20 night, Mac compile

Ian asked for a Mac build on this machine, and to ignore the fleet. Configure succeeded with Apple clang, Homebrew epoxy 1.5.10, SDL2 2.32.74, OpenSSL 3.5.9, and HAVE_NV2A_GL. The first compile stopped in src/main.c because macOS rejects ucontext.h without _XOPEN_SOURCE. That include was unused; the fault handler already takes a void pointer. Removed it and restarted.

The retry linked. `ninja` exit 0. Binary is Mach-O 64-bit arm64, 36 MB, at `/tmp/efbb-build/EscapeFromButcherBay`, copied to `build/EscapeFromButcherBay.macos`. The Linux ELF at `build/EscapeFromButcherBay` was not replaced. `--probe-gpu` printed `[NV2A GL] offscreen renderer: Apple M4 Max` and exited 0. That is a context, not a frame.

A 35 second smoke boot opened the window, hit entry point `0x0041FB8A`, and was killed while caching level files. No fault.

A second run, about 56 seconds, with present-rate logging and a window capture: long stretch at 0 while files loaded, then the Universal logo. Window lines included guest 59.23 / SDL 58.24, and several seconds at about 59 guest and 56 to 58 presented, with dips to 50 and 51. Last line before the log ended was guest 59.00, SDL 58.00, during `Videos/universal_ntsc.xmv`. Not a cell measurement.

The process then aborted itself. Exit -6. Crash report `EscapeFromButcherBay-2026-11-20-201438.ips`: SIGABRT, `abort() called`, malloc "pointer being freed was not allocated", on the window thread inside the SDL event wait (nearest symbols around joystick/event conversion), `xbox_HostWindowMain`. Not fixed.

One Apple driver line before the logo: texture unit 0 unloadable as an unsigned-integer sampler, driver used a zero texture. The captured logo still shows the globe and the word UNIVERSAL.

Capture: `assets/mac-universal-logo.jpg`, scaled from a 3840x2300 BMP written at 20:14. Content is about 4:3 with a black strip on the right. Settings ask for 960x720. `host_px_scale()` multiplies windowed size on macOS too. Width matches scale 2 times a retina backing store. Height 2300 does not match 720 times 4. Looked at the JPEG before adding it. Not published.

## 2026-11-20 night, double-click app

An app icon and a launcher, in the same shape as Dante's Inferno.app. The picture is an original prison gate, not the retail box. The words BUTCHER BAY and RECOMP were drawn with DIN Condensed Bold so the spelling is exact. Icon source is `tools/mac/AppIcon-1024.png`.

`~/Applications/Escape from Butcher Bay.app` is ad-hoc signed. `open` on that bundle started `/tmp/efbb-build/EscapeFromButcherBay`, opened the framebuffer window, and loaded the XBE. A `--probe-gpu` through the same launcher printed the Apple M4 Max line and exited 0. The copy on the NAS project did not keep its signature (resource fork on the share). The one to double-click is in ~/Applications. The SDL abort from the earlier run is not fixed. Not published.
