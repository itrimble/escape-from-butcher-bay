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

## 2026-11-21 afternoon (this Mac, M4 Max)

Grok's session was still live, so this began as a read-only audit; the audit is
`reports/05-approach-review-2026-11-21.md`. Then Ian asked for the takeover, and for the
toolkit merge.

**The black band was not a bug.** Three measurements, all on this machine:

- Same build with `RECOMP_NV2A_GL=0` (the CPU rasteriser) on the same menu screen leaves the
  identical 34-row band. Two independent rasterisers, same result.
- The Mac main menu and `assets/linux-main-menu.png`, both resampled to 480x360, match row by
  row down to the band: 45.6/45.4, 43.5/43.0, 39.3/38.2, 14.9/14.9, 7.4/7.3, 3.1/3.2, then zero
  in both from y≈341.
- 41 consecutive presented gameplay frames: 0 with a band of 8 rows or more.

The earlier metric counted near-black pixels in the bottom rows, which cannot tell a fault from
a dark floor or a menu that ends there. Four diagnostic rounds were aimed at a non-defect.
The intermittent 32-row case from the older `phase52-pfb-kevent` build did not reproduce.

**Gameplay on this Mac, measured.** `pa1_thedream`, the dream cell block: 59.16 to 60.25 frames
a second over 30 consecutive presented frames; 2,554,863 batches, 0 declined, 0 combiner
rejects, every vertex transformed on the graphics chip. Windowed run (a real SDL window, not
offscreen): 59.0 to 60.2, no fault. A 200-second idle soak stayed up at 58.8 to 60.0 with no
crash report written. CoreAudio came up at 48 kHz, the APU started, and the log has zero
`underrun` lines; the old `underrun x2466` spam is gone.

One automated soak exited after about four minutes. No crash report; the log ends on a normal
periodic report. The run was pressing the pad into menus, so it most likely took a quit path.
The idle soak above is the stability evidence.

**Added.** `tools/mac/capture_frames.py`: fixed save, fixed pad timeline, N consecutive
presented frames, reports the bottom band and pairs each BMP with the scanout that wrote it.
Boot to the first interactive screen is about 95 s, which the old harness did not know, so its
presses landed in different menus each run. `RECOMP_NV2A_SCANOUT_TRACE` in `src/nv2a_gl.c`
and in the executor logs the guest address and the dirty rect actually written back; every
flush is `0,0-640,480`, which killed the dirty-rect theory. The tree is under git now
(`git init`); it had none.

**Merged from upstream v0.18.0.** Our `nv2a_pb_exec.c` differs from v0.17.0 by 2,226 lines, so
the three NV2A hunks were applied by hand rather than patched: pre-transformed vertices whose
w is +inf are drawn at w = 1 (#343, the 2D quads and movie frames), fog at infinite distance
follows xemu (#343), and a colour clear marks the drawn surface (#332). `kernel_path.c` was
pristine v0.17.0, so the whole file was replaced with the v0.18.0 one for the macOS
case-folding fix (#317). Not merged: the 64 KB virtual-memory alignment, the heap-split and
APU pacing work (larger blast radius, and `xbox_memory_layout.c` is locally modified).

Verified after the merge: 0 declines, 59.2 to 59.9 frames a second, no band regression, and the
main menu moved closer to the Linux reference (pixels more than 24 away fell from 0.75% to
0.56%). The menu changed by 8,756 pixels, which is the fog fix landing on the 3D panel.

**Headline changed** from `The Mac Played the Logo, Then Aborted` to `The Mac Draws the Cell Block at Sixty`, at Ian's instruction; the abort stays in the body as the 20 November result.

**Picture added**: `assets/mac-gameplay-cellblock.png`, 640x480, read from the game's own
framebuffer during the run at 14:39 on 21 November 2026. Looked at before adding. It is the
framebuffer dump, not a photo of a window: no desktop, no title bar.

**Packaging fixed.** The app bundle now embeds the binary instead of pointing at a build tree,
so a packaged app runs the build it was packaged with: `tools/mac/launch` checks
`Contents/MacOS/EscapeFromButcherBay` first, and `tools/mac/make-mac-app.sh` copies the built
binary in, ad-hoc signs the bundle, and installs to `/Applications` (falling back to
`~/Applications`). Installed and launched at 15:05; the running process is
`/Applications/Escape from Butcher Bay.app/Contents/MacOS/EscapeFromButcherBay`, the renderer
line names the Apple M4 Max, CoreAudio opened, and presented frames ran 50.8 to 59.2 while the
arrival level (`Pa1_Arrival`, `Pa1_Infirmary`, `Pa1_Aquila`) streamed. The embedded binary's
SHA-256 matches the working build exactly. The older bundle in `~/Applications` is now
redundant; not removed.

**Not fixed / not done.** The GL and CPU rasterisers still
differ by about 26,000 pixels in the menu panel region with no user-visible symptom tied to it.
One `unloadable texture` line on unit 1 in a three-minute run. No full playthrough; the
opening block and a `Pa3_*` stream are all that has been run.
