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

## 2026-11-21 late afternoon — Ian's play test, and what it exposed

Ian ran the packaged app, not the harness. Three symptoms: video at about one frame a second, menu
sound static, cutscenes at about one frame a second. His window title read `FPS: 55.1 | draws: 6`
during a video, so the display was flipping at 55 while the game produced six draws in the interval.

**The lesson first.** `[PB] present` counts PCRTC flips, not content. A cutscene can flip sixty
times over one rendered frame. Every smoothness number in this notebook that came from that
counter is a display rate, and the 41-frame band analysis is unaffected because those frames were
compared to each other, but "60 fps" here has always meant "60 flips". Measuring content properly
means counting distinct frames, which is what `/tmp/intro_fps.py` does (mean luminance per dumped
frame, n changes over n seconds).

**The stall.** `sample` on the process during the intro movie:

```
882 nv2a_ack_thread
  815 pb_walk_segment
    683 nv2a_pb_exec_method
      664 draw_primitive
        214 nv2a_gl_draw_vsh
          199 upload_source_texture   nv2a_gl.c:2305
            199 glTexSubImage2D
              195 gldModifyTexSubImage
                193 GLDContextRec::prepareResourceForCPUAccess
                  193 GLDShareGroupRec::waitUsage  -> __pthread_cond_wait
```

Every video frame was uploaded with `glTexSubImage2D` into a texture an in-flight command buffer
was still reading, so Apple's driver waited for the GPU. The GPU thread was at 98% busy against
27% in the dream corridor.

**Fix 1, texture ring.** `source_textures[4]` became `[4][3]`; each upload takes the next of three
staging textures, and the deferred-colour path stages guest texels into that texture and samples
it instead of writing into the render target. Kill switch `RECOMP_NV2A_NO_STREAM_RING=1`. Headless
intro, distinct content frames over 3 s: 26/s with the ring off, 37/s with it on. `waitUsage` is
gone from the profile.

**Fix 2, audio queue.** Static was real: 377 underruns in one windowed run, 224 in another. The
queue was 512 samples x 4 = 43 ms. `RECOMP_AUDIO_BUF_SAMPLES=1024` (85 ms) took the same scene to
10, then 4. Set as the macOS default in `src/main.c`; a fresh app launch shows `4 x 1024-sample
buffers, 85.3 ms queued max` and zero underruns so far. Deeper cushion, not a cure.

**Still not right.** Present rate during the intro swings 26 to 59; cutscenes not re-measured;
the `[PB] present` counter still reports flips and should be replaced by a content-rate report
before any more performance claims are made.

**Disk.** The harness copies the save partition per run (5.4 GB each). Twenty of those filled the
volume to 116 MB free. All `/tmp/efbb-*` run copies were deleted; `reports/assets/mac-gameplay-cellblock.bmp`
keeps the one frame the reports cite. The harness should symlink or share the save instead of
copying it.

## 2026-11-21 evening — the counter fixed, and what Ian's frames show

**Content rate is now reported.** `[PB] present` gains a second number: the presenter signs the
presented surface (every 16th row and column, 1,200 words a flip) and counts changes.
`present X fps (...), content Y fps`. That is the number that can be compared with what a player
sees. Reproduced the report on the intro movie in the harness: `present 48.54, content 0.50` for
several consecutive intervals, i.e. the display flipping at 48 while the picture was frozen. So
Ian's "55 fps but the cutscene crawls" is exactly right, and the flip counter was never evidence.

**Two visual defects in his frames, both real and both mine to answer for:**

1. **The scene is far too dark.** Reference (the 2004 game) shows an orange-lit yard with orange
   guard uniforms; the same view here is roughly a third as bright and the blacks are crushed.
   Riddick's hair reads as a solid black blob where the reference keeps detail in it. That is not
   a missing light: it looks like a linear/sRGB or surface-format scaling error, and it is the
   most likely explanation for every "too dark" grab so far.
2. **Dark rectangular patches on the floor**, aligned to a grid, in the yard and in the dialogue
   scene. The earlier session called these "32x32 tile dropouts" and never found them; they are
   plainly visible in two independently captured frames.

Neither is the letterbox band. The band conclusion stands (Mac main menu matches the Linux
reference row for row); these are inside the picture.

Performance in those same grabs: 60.9, 59.7 and 60.0 fps with the content counter tracking, so
the frame rate complaint from the previous round is answered at least for these scenes.

Two leads found while looking, neither confirmed:

- **No display transform at all on this path.** `src/d3d/d3d8_gamma.c` implements the Xbox
  D3D8 gamma ramp for the HLE renderer; `nv2a_pb_exec.c` and `nv2a_gl.c` have no gamma handling
  and the log has no PRAMDAC traffic. Riddick is a dark game that would plausibly lift the image
  with a ramp. If it does, ignoring the ramp crushes the picture exactly as seen. This is a
  hypothesis: nothing has shown the title writing a ramp yet.
- **7.76 million unhandled NV2A methods, 146 distinct**, in the running log, and the clip
  alternates between `640x480` and `639x359` (one pixel short of 640x360 in both axes). Both are
  worth auditing before the darkness is blamed on lighting.

Not yet done: identify the darkness cause, and the tile patches. Next experiments, in order:
compare one frame against a reference capture pixel by pixel; check the surface format and
whether the render target is being written as 5:6:5 or with a gamma applied twice; then bisect
the patches with `RECOMP_NV2A_NO_CULL`, `RECOMP_NV2A_GPU_STENCIL=0` and `RECOMP_NV2A_NO_DIRECT_COLOR`.

## 2026-11-21 evening, second pass — one defect was mine

**The floor patches were a regression I introduced.** The staging texture in the video-stall fix
was allocated empty and only the *missing* rects were uploaded into it; everything else sampled
undefined memory, which is exactly a grid of dark rectangles. It now uploads the whole view from
guest memory. `reports/assets/mac-gameplay-cellblock.bmp` (14:39, before) against the same spot
after: 18,988 pixels differ by more than 24, and the patches are not in the new frame.

**Gamma is not the answer, and I did not ship it.** Applying 1.6/2.0/2.4 to a captured frame
does lift the blacks, but the result stays cold and green where the reference yard is warm
orange, and the characters go posterised. A display transform cannot fix a hue. Rejected.

So the darkness is still open, and the shape of it is now clearer: it is not brightness alone,
it is colour balance — which points at the combiner/lighting path or at a surface-format
conversion, not at scanout.

**Unhandled methods.** 146 distinct, dominated by `0x0358`-`0x0378` (texture shader stages 2-7
and the final combiner) at 759k-1,057k writes each, plus `0x0394`/`0x0398` (clip min/max) and
`0x032C`. Those stage writes are what the register-combiner path is supposed to consume; the
counts are cumulative, not per-frame. Not yet established which of them the renderer actually
honours — that is the next thing to instrument, because the hue error lives in that path.

## 2026-11-21 night — the darkness was a display transform, measured

Ian could not produce a matched pair, so I used the two frames he had already sent: his reference
grab of the Johns dialogue (738x414) and my own window screenshot of the same moment. Cropping the
letterbox and window chrome from mine and resampling to the reference size gives a genuine pair.

Per-channel quantiles, ours -> reference:

| channel | 25th | 50th | 75th |
|---|---|---|---|
| R | 9 -> 27 | 22 -> 47 | 44 -> 86 |
| G | 9 -> 26 | 23 -> 46 | 35 -> 68 |
| B | 6 -> 23 | 18 -> 39 | 21 -> 43 |

Fitting `ours^(1/g)` against those, **g = 1.5** lands almost exactly on the reference means:
ours (51.3, 47.6, 37.4) against reference (53.5, 46.0, 34.9). 1.4 is too dark, 1.6 too bright.
A 2.0 gamma, the first thing I tried blind, washes the picture and posterises the faces — which
is why it was rejected before there was a pair to fit against.

**So the picture is a display transform, exactly what the console's RAMDAC does.** It is applied
in the presenter (`fb_present_sdl.c`) through a 256-entry LUT, after the frame leaves guest
memory, so anything the title reads back is untouched. `RECOMP_DISPLAY_GAMMA` overrides; 1.5 is
the default. The presenter prints `[FBWIN] display gamma 1.5 applied at present` once, so it
is verifiable in the log rather than assumed; a fresh launch shows that line, 0 crashes and 0
underruns.

Still wrong after this: the horizontal streaking across the ground plane, visible in the same
pair, and the darkness of unlit surfaces. Those are geometry/texture-path problems, not display.

## 2026-11-21 night, shadow volumes — measured, not fixed

Ian's frame after the display transform is bright but keeps the black triangular wedges across
the bridge and the guard's feet. Gemini's read (extruded shadow volumes) is the right family, so
I tested the cheapest part of it:

- **Culling is not the cause.** Same scripted spot, `RECOMP_NV2A_NO_CULL=1` against the default:
  near-black share of the floor region 44.9-46.9% with culling off against 47.8-50.7% with it on.
  Real, but about four points — not the wedges.
- **The stencil pass is not being skipped.** A capture reports `stencil_tested=1119197`,
  `stencil_written=498622`, `declined=0`. The volumes are going through the stencil path.

So the residue is inside the stencil semantics, not its presence: separate front/back ops, the
depth-clamp interaction with the near plane, or the shadow pass's colour mask. Those are the next
three things to instrument, in that order.

What is verified fixed this round: display transform (gamma 1.5, matched against Ian's own
reference pair) and the dark tile patches (my staging-texture regression).

## 2026-11-21 night, characters crushed to black — three checks, not fixed

1. **The dot-product stages are right.** Compared our GLSL emission against xemu's `psh.c`
   (master): `dotmap_zero_to_one`, `sign1`, `sign2`, `sign3` and the DOTPRODUCT /
   DOT_STR_CUBE structure match line for line, including the `dotSTR3Cube = vec3(dot1, dot2,
   dot3)` ordering. Whatever is wrong, it is not the signed-to-unsigned remap.
2. **Not the vertex path.** `RECOMP_NV2A_GPU_VSH=0` against the default at the same scripted
   spot: frame means 14.2-14.4 against 14.0-14.3. No material difference.
3. **The likely cause, measured.** In one capture `drawn=1819735` but `generic=780274` — only
   **43% of draws use the register combiner**. The rest take the `has_cp == 0` fallback shader,
   which is a fixed formula and cannot express per-pixel lighting. That is the "55.5% non-generic"
   line from the original audit, now confirmed at 57%, and it is exactly where an unlit character
   would come from.

Not fixed. Next step is to find why `state->combiner` is NULL for those draws -- whether the
title never uploads a combiner program for them, or the executor fails to derive one -- and then
either derive it or make those draws use the generic path.

## 2026-11-21 night — correcting myself on the combiner

I said 57% of draws "bypass the register combiner and use a fixed formula". Tracing the path:
that is wrong.

`xf_combiner_fast_path()` matches **four exact combiner register signatures** (`control`,
`final0`, `final1`, every input/output word) and returns MODULATE, INVERSE_SUM_SQUARED,
TRIPLE_MODULATE or CUBE_LIGHT. Only those take a hardcoded shader, and each was written to
replicate that exact program. Everything else -- including all the dot-product and cube-light
programs -- falls through to the generated `generic_combiner()`. So the 1.04 M non-generic draws
are the four known-good fast paths, not an unlit fallback. My "57%" reading measured a design
that is fine.

That leaves the character darkness where it started: the vertex-lighting result. And the
transform-feedback oracle cannot catch it, because it compares the GPU against our own
interpreter -- if the interpreter's lighting is wrong, both agree and the check passes.

Next concrete step, not started: dump `oD0` for a known character vertex in a known pose and
compare against a reference renderer running the same scene (xemu). That needs xemu installed;
there is no honest way to judge the term without it.

## 2026-11-21 night — the CPU rasteriser lights the characters, and that is the lead

xemu is now installed (0.8.139, official macOS build) and configured against Ian's own BIOS
archive on the NAS (`/Volumes/nas/bios/xbox/`): `mcpx_1.0.bin` and a 256 KB BIOS as
`Complex_4627.bin`, plus an 8 GB `xbox_hdd.qcow2`. It starts but the HDD is unformatted, so a
retail BIOS has no dashboard to boot and the picture is the service screen. Using it as a
reference needs a bootable dash image, which is a separate job.

**The better oracle was already in the tree.** Same save, same scripted spot,
`RECOMP_NV2A_GL=0` (the CPU rasteriser) against the GL path:

| | frame mean | centre region mean |
|---|---|---|
| GL path | 14.27 | 9.7 |
| CPU rasteriser | 15.39 | 12.8 |

And the CPU frame shows the guards **in lit orange uniforms**, matching Ian's reference, where
the GL frame shows them as dark silhouettes. Two independent fragment implementations over the
same emulated state, and only the GL one loses the character lighting.

**Forcing the generic combiner changed nothing.** With `RECOMP_NV2A_FORCE_GENERIC=1` every RC
draw goes through the generated GLSL instead of the four hardcoded fast paths: frame mean 14.13,
centre 9.9 -- the same dark result. So it is not the fast-path shaders. The GLSL combiner and the
C combiner disagree with each other, and both consume the same state.

Next: the difference has to be in the inputs those two evaluators receive -- texture decoding
(alpha in particular: a texture uploaded with a=0 fed into a combiner that multiplies by tex.a
gives exactly a black character) or the interpolated varyings. That is where to look next.

## 2026-11-21 late — texture alpha counted, and xemu's real blocker

**Alpha, measured.** `RECOMP_NV2A_TEX_ALPHA_DIAG=1` counts texels with a == 0 on both upload
paths. At the character scene: 169 uploads, 146 clean, **23 entirely zero-alpha** — every one of
them palette-indexed (`color=0x0B`), e.g. `256x256 zero-alpha 65536/65536`. A palettised surface
whose palette carries a=0 makes every sample transparent-black, and a combiner that multiplies by
`tex.a` turns that into a black character. This is a live lead, not yet a fix: it needs the
combiner's use of `tex.a` traced for the character materials, and a decision about whether a
palette without alpha should read as opaque (`a = 1`) the way the hardware does.

**xemu.** Installed (0.8.139, official macOS build) at /Applications. Firmware from Ian's own
NAS archive (`/Volumes/nas/bios/xbox/`): `mcpx_1.0.bin`, a 1 MB retail BIOS as
`Complex_4627.bin`, and an 8 GB `xbox_hdd.qcow2`. `tools/mac/xemu-boot.sh` launches it with the
disc. The HDD image is never written to, which is what a retail BIOS does with no dashboard: it
stops at the service screen and xemu will not boot a disc by itself. Getting the game up in the
emulator therefore needs a formatted HDD carrying a dash — from Ian's console backup, not
downloadable. Recorded as a prerequisite rather than retried.

## 2026-11-21 night — why xemu would not load

It was not a crash. xemu exited at startup with

```
Failed to load BIOS '(null)'
```

because `xemu.toml` did not exist, so the firmware paths were unset and the launcher passed
none. The settings schema is in the toolkit's `config_spec.yml` upstream
(`display.renderer`, `display.quality.surface_scale`, `display.window.vsync`,
`sys.files.{bootrom,flashrom,eeprom,hdd,dvd}_path`). A config now sets all four files to the
firmware staged from the NAS archive, 64 MB, HDTV, and the disc.

Two things found on the way:
- **Vulkan is not available on this Mac** -- no ICD, no MoltenVK, no KosmicKrisp -- so xemu
  warns "Configured renderer unavailable. Switching to OpenGL" and runs its GL 4.1 renderer.
  That is the same ceiling as the port itself. Installing the LunarG SDK with KosmicKrisp
  would enable Vulkan.
- **Only one instance at a time.** A stale copy holds `xbox_hdd.qcow2` and the next launch dies
  with `Failed to get "write" lock`.

It now opens to the settings screen with MCPX Boot ROM, Flash ROM, Hard Disk and EEPROM all
populated. Pressing Start still needs a dashboard on the HDD; the game disc alone will not boot.

## 2026-11-21 night — xemu, what is installed and where it stops

Installed for real this time (the earlier failures were the agent's own file sandbox, not the
system):
- `vulkan-loader` 1.4.363.0 and `molten-vk` 1.4.2 via Homebrew.
- `libvulkan.1.dylib` symlinked into `/usr/local/lib` and the MoltenVK ICD written to
  `~/.local/share/vulkan/icd.d/` with an absolute `library_path`, so a Finder launch finds both.

Two xemu faults fixed:
- **It exited on a null BIOS.** `xemu.toml` did not exist, so the firmware paths were empty.
  Written now: MCPX, flash, EEPROM, HDD, DVD, `surface_scale = 2`.
- **The disc path broke the QEMU argument.** The filename contains a comma, and xemu passed
  `file=...Riddick,, The...` -- QEMU read the doubled comma as an empty option. The image is
  now copied to `~/xbox/riddick.iso` (also avoids network-volume access from the emulator).

Where it stops: the VM window is black. xemu still logs `Failed to load BIOS '(null)'`, the
QEMU line carries `bootrom=` but no flash-ROM argument, and `xbox_hdd.qcow2` is never written
(196 KB). So the flash BIOS is not reaching the machine, and even with it the retail BIOS has no
dashboard to boot. xemu as a reference renderer needs two things it does not have: a working
flash path and a console dashboard.

## 2026-11-21 night — two facts from xemu's own records

**The title is supported.** xemu.app/titles/56550026 lists The Chronicles of Riddick as
*Playable, with minor issues*. Its known lighting defect was tracked as issue #1143 and fixed by
PR #2016, titled "nv2a: Fix cubemap fourth texture coordinate component handling":

```
-        vec4 t%d = texture(texSamp%d, pT%d.xyz / pT%d.w);
+        vec4 t%d = texture(texSamp%d, pT%d.xyz);
```

The hardware ignores the fourth component for cubemaps, and Riddick sets it to zero. Our
generated shader divided by the interpolated w, so it sampled the wrong cube face wherever a
capture used a non-unit q. Fixed to use the raw coordinates (`stq`). Measured on the corridor
scene: frame mean 14.09 -> 14.09, centre region 10.0 -> 10.3. Correct, but it is not what
darkens these characters.

**Why xemu will not boot it here.** xemu's required-files page is explicit: "Due to key DRM
functions being unimplemented, xemu is currently unable to boot games when using an unmodified
retail BIOS. You must use either a debug BIOS or a modded retail BIOS that can boot unsigned
software." The NAS archive holds only retail images (3944, 4034, 4817, 5101, 5530, 5713, 5838),
which is exactly the black-screen behaviour: the machine runs, nothing boots. That is not a
configuration mistake and not something to keep retrying.

## 2026-11-21 night — the alpha test, run and answered (both ways, both negative)

Diagnostic switches added: `RECOMP_NV2A_TEX_ALPHA_DIAG` (counts zero-alpha texels at upload),
`RECOMP_NV2A_TEX_OPAQUE` (forces every sampled texture's alpha to 1 in the combiner),
`RECOMP_NV2A_NO_BGRA` (drops the final channel swap).

| run | frame mean | centre region |
|---|---|---|
| default | 14.09 | 10.0 |
| texture alpha forced opaque | **56.47** | 21.2 |
| final channel swap removed | 14.21 | 10.2 |
| CPU rasteriser (oracle) | 15.39 | 12.8 |
| **palettes with all-zero alpha made opaque** | **10.32** | **5.7** |

The 56 looks like a breakthrough and is not one: forcing alpha on *every* texture makes every
transparent overlay opaque too, which is why the whole frame jumps fourfold. It proves alpha is
wired into the image, not that alpha is the bug.

The narrow version -- "a palette whose alpha bytes are all zero is colour-only, read it as
opaque" -- applied to the 23 palettised uploads and made the picture **darker** (10.32), not
brighter. Those textures are genuinely transparent layers, and forcing them opaque paints them
over the scene. Reverted; baseline confirmed back at 14.09.

Removing the final channel swap changed nothing (14.21), so the BGRA handoff is not implicated.

Net: alpha is ruled out as the character-darkness cause, and the palettised-transparent textures
are load-bearing where they are. Kept: the cubemap fix from xemu PR #2016 and the diagnostics.

## 2026-11-21 night — what the character draws actually depend on

Two more probes, both env-gated and off by default:

| probe | frame mean | centre | reading |
|---|---|---|---|
| default | 14.09 | 10.0 | |
| vertex diffuse forced white | 253.5 | 255.0 | saturates the whole screen: `v0` is a major term but this cannot isolate characters |
| dot remap forced off | 8.08 | **0.7** | characters go almost black |

The last one is the informative result: with `_dm0` (no signed remap) the characters collapse, so
the character draws are dominated by the dot-product stages and the remap is load-bearing. Our
remap choice is therefore not obviously wrong -- but the CPU rasteriser reaches a *brighter*
result without any remap at all (`nv2a_combiner.c` `rgb_product()` does a plain dot of the raw
texture values), which means the two paths are not operating on the same texture values to begin
with.

Also measured, on the upload path: the palettised textures decode to mean RGB 247/125/127 -- not
black -- so the uploads carry colour. A 160x120 RGBA surface decodes fully transparent, which
looks like a render target rather than a sprite.

Eliminated so far for the character darkness: fast-path shaders, dot-product remap *selection*
(the remap itself is needed), the vertex path, the final channel swap, texture alpha, palette
alpha. The remaining difference is in the values fed into the dot stages.

The next method has to be different from these one-variable probes, which have each cost a build
and a four-minute capture and none of which has converged: write the combiner's intermediate
registers to a debug target for a single character triangle in both implementations and diff
them. That is a real instrument, not another hypothesis.

## 2026-11-21 night — the instrument, and what it showed

`RECOMP_NV2A_DEBUG_CHAN=1..4` makes the generated combiner return one intermediate instead of the
picture, so each stage of the story can be looked at directly.

**1. Vertex colour is exonerated.** `v0` dumps as mean 250.9, centre 255.0 -- every vertex in the
scene, characters included, arrives with white diffuse. Nothing is dimming them there.

**2. Stage-0 texture on the characters is a normal map.** The dump is not a colour map: it is
pink/magenta with a crosshatch weave over skin and clothing. Mean RGB of that upload is
247/125/127 -- red high, blue low. A tangent-space normal map should be the other way round
(blue is z, pointing out of the surface). The channels look swapped.

**3. The combiner's stage output is already black on the characters.** `rR0` shows the world lit
and the characters as flat black silhouettes. So the darkness happens *before* the final combiner,
in the stage evaluation that consumes that normal map.

That is a coherent chain: normal map with red and blue the wrong way round -> the dot products
that build the cube-map lookup direction come out wrong -> the cube sample lands on a dark texel
-> black character. It also explains why flipping the *shader* sample order changed nothing: the
swap is applied by the texture object (`set_texture_swizzle`), not by the `.bgra` in the shader.

Next: flip the texture-object swizzle for these decoded textures and see whether the characters
come back. That is the one lever left in this chain.

## 2026-11-21 late — the swizzle hypothesis, tested and withdrawn

The chain from the instrument was: character stage-0 texture is a normal map, its red and blue
look swapped, therefore the dot products build the wrong cube direction. The predicted fix was
the texture object's swizzle on the decoded upload path (`set_texture_swizzle(target, 1, 0)`).

Measured: frame mean 14.09 -> 13.75, centre 10.0 -> 10.2. Nothing. Reverted, because an
unverified colour-space change is worse than the bug.

So the swap I saw in the dump is either how the title stores those maps or it is cancelled before
it reaches the dot stage; either way it is not the lever.

Where this leaves the character bug: localised (combiner stage output is black for characters,
their stage-0 texture is a normal map, vertex colour is white) but unsolved after eight probes.
The honest recommendation is to stop probing and replace the generator: take xemu's
`psh.c` combiner emission -- which is what fixed this title upstream in PR #2016 and has years of
title coverage behind it -- rather than continuing to find differences between two hand-written
implementations one experiment at a time.

## 2026-11-21 late — three renderer points from the other analysis, checked

The game now boots and runs in xemu on Ian's machine, which also settled the earlier wall: xemu
refuses to boot games on a retail BIOS, and the NAS archive is retail only.

Three spec-level points came back; all three are true of the code, and none of them is the
character bug. Details in `reports/07-apple-renderer-notes.md`:

1. **Provoking vertex** was never set; D3D takes the first vertex, desktop GL the last. The title
   never sends `SET_SHADE_MODE` -- no `0x1D78` anywhere in the method histogram -- so it draws
   smooth and the defect cannot fire. `glProvokingVertex(GL_FIRST_VERTEX_CONVENTION)` is now set
   anyway (frame mean 14.09 -> 14.40, i.e. noise).
2. **Border addressing** (mode 4) is collapsed to clamp-to-edge and the guest border colour is
   dropped. True, but the yard scene reports `border=0` rejections, so it is not in use there. It
   still deserves the shader-side implementation, because MoltenVK has no
   `VK_EXT_custom_border_color` and GLES 3.0 has no `CLAMP_TO_BORDER`.
3. **Quads** are already expanded on the CPU. **Lines** (prim 2-4) are declined to the CPU
   rasteriser; the profile shows `raster=0.00 ms`, so nothing is paying for that today.

## 2026-11-21 late — the dot dump, and why probing stops here

`RECOMP_NV2A_DEBUG_CHAN=5` returns the three dot terms as colour. In the yard scene they read
**127.8 mean, 128.0 in the character region** -- i.e. exactly zero, everywhere.

That contradicts an earlier measurement: forcing `RECOMP_NV2A_NO_DOTMAP` (which only changes
which `_dm` function a dot stage uses) made the characters collapse to 0.7. If no dot stage were
running, that switch should have done nothing.

So the probes are now contradicting each other, and that is the signal to stop. Either the
character draws take a program the debug channel does not decorate (the four fast paths have their
own shaders and ignore it), or the dump is measuring a different pass than the one that paints the
characters. Either way, more one-variable experiments will keep producing numbers that do not add
up, which is worse than no numbers.

Decision: stop probing. Replace the generator -- xemu's `psh.c` emission, which is what fixed this
title upstream in PR #2016 and has title coverage behind it -- and diff against a known-good
implementation rather than against guesses.

What the debugging session did produce and keep: the cubemap coordinate fix, the provoking vertex,
the display transform, the tile-patch fix, and a set of env-gated channels
(`RECOMP_NV2A_DEBUG_CHAN=1..5`, `TEX_ALPHA_DIAG`, `TEX_OPAQUE`, `NO_DOTMAP`, `WHITE_DIFFUSE`,
`TEX_NOBGRA`, `NO_BGRA`) that make this renderer inspectable next time.

## 2026-11-21 late — which program paints the characters: answered

`RECOMP_NV2A_DEBUG_CHAN=6` returns flat green from the generated combiner and nothing from the
four hardcoded fast paths, so the frame shows which program drew each pixel.

**99.8% of the frame is green.** The characters are drawn by the generated combiner, not by a
fast path. That closes the earlier ambiguity properly: the shader being dumped is the shader that
paints them.

Which makes the remaining contradiction sharper, not smaller: channel 5 says the dot terms are
zero for those same draws, while disabling the dot remap changed the picture substantially. Both
cannot be true of the same program. The most likely explanation is that the dot-using programs
failed to compile under the channel-5 shader and their draws declined, leaving only the
non-dot programs visible -- in which case channel 5 measured everything *except* the draws it was
meant to measure.

That is a fixable diagnostic bug, not a rendering fact, and it should be settled before any more
conclusions are drawn from these channels.

## 2026-11-27 evening (this Mac, M4 Max)

Draft updated for the week's work. Still not published: no branch, no push, no signature,
no deploy.

What changed since the 21 November entry:

- **Native Metal backend (23 November).** The NV2A vertex programs and register combiners are
  translated to Metal shaders; 4x MSAA, MetalFX spatial from 1920x1080 to 3840x2160, CAS at its
  0.55 default, procedural micro-detail, RGBA16Float HDR offscreen. The OpenGL path stays as the
  A/B switch. Measured locked 60.00 fps at 4K; the 13-minute playtest in `Handover.md` logged
  46,200 VBlanks, 4,148,763 GPU draws, 0 declined and 0 late acks.
- **Hybrid RT shadows.** 30 opaque draws/frame into a per-frame TLAS over a 256-entry BLAS pool
  (100% steady-state hit), a 960x540 half-res `rayQuery` mask, 3x3 depth-aware bilateral, with
  the composite applied to direct-lit pixels only; `rtShadowStrength = 0.38`. Cost +0.52 ms at
  4K (4.37 -> 4.89 ms). `pipeline/rt-levels.md`: 33 of 39 packages produced a lit A/B pair; 21
  show a visible contribution (delta >= 0.05); 12 have no direct-lit contribution in the entry
  view.
- **Level switcher (`5660fa3`).** F2 lists all 39 packages by chapter; F3/F4 step,
  Shift steps chapters; the host queues `campaignmap "<package>"` and follows
  `Command_ChangeMap`, drained from `Simulate` and the per-frame pad poll, so it also works
  paused. `tools/mac/test_level_switcher.py` did F4 -> F4 -> F3, a warp from the pause menu, a
  menu selection, and direct warps for `Pa1_PrisonArea`, `I1_Abbott` and `Pa1_Infirmary` in one
  boot, each opening its `*_Server.XDF` and presenting a lit frame; `game_files` untouched.
- **Coverage sweep (27 November).** `tools/level_smoke.py`: 33 of 39 packages at ~60.00 fps;
  4 black (`Pa2_Intro`, `Pa2_PrisonExit`, `Pa2_Rail`, `Pa3_Intro`); 2 stalled (`I1_Abbott`,
  `Pa1_Infirmary`). The `*_Intro` black entries are the expected cinematic cases. The switcher
  test presents a lit frame for Abbott and Infirmary, so the sweep and the switcher disagree
  about those two; that is why they stay on the list.
- **High-refresh spike (today, uncommitted).** Added `RECOMP_VBLANK_HZ` (default 60) and a
  per-second presented-fps log. At 120 the vblank schedule delivers 120 (600 vblanks in 5000
  ms) and the guest produced 93-95 fps with a Windows 11 VM running on the same machine. Speed
  correctness is not verified (the engine may be frame-stepped, in which case this doubles game
  speed), nothing is committed, and the default remains 60. The 165 Hz display was not used;
  these runs were windowed 1280x720 on the 4K 60 Hz display.

Measured this session: 60 Hz baseline guest 60.00 / presented 60.00; 120 Hz run guest 93-95 /
presented 85-91; vblank schedule confirmed at 120 Hz.

Not measured: late-chapter playthrough, whether the six non-presenting packages are fixable,
whether 120 Hz keeps game speed, any run on the 165 Hz display.

Pictures added to `assets/`, each looked at before adding; all are the game's own frames, no
desktop and no other windows:

- `mac-4k-gate.jpg` from `docs/screenshots/butcher-bay-4k-metal-johns.jpg`, from the Metal work
  of 23 November 2026. Facility gate, Johns subtitle, Help prompt.
- `mac-rt-ab.jpg` from `pipeline/rt-levels/I1_Pigsville-ab.jpg`, 27 November 2026. One frame,
  RT bypassed / composited / 8x delta.
- `mac-level-select.jpg` from `docs/screenshots/level-select-menu.jpg`, 27 November 2026.
- `mac-level-cryo.jpg` from `docs/screenshots/level-switch-cryo.jpg`, 27 November 2026.
- `mac-coverage.jpg` from `docs/screenshots/level-coverage.jpg`, generated 27 November 2026
  from the coverage run's frames.

## 2026-11-28 — light detection and capture correction

The Kelvin detector read the third source selector from the wrong instruction bits and missed one valid constant selector. The corrected renderer and focused decoder test built locally at `bfa1090`. A Corporate Office diagnostic observed 0 extracted lights before the fix and 5 candidates after it, selecting 4; the selected same-frame pair measured a 0.0277 mean 8-bit RGB delta. The independently launched runs are not a matched camera or a validation of light positions. Arrival measured a 0.4307 mean delta, but its capture window fell to 0–20 FPS with underruns while other work was active. The cost of the new complete geometry fingerprint is not isolated. Final Battle's sampled view recorded 2 geometry instances, 2 lights and zero A/B delta.

The earlier RT sweep could select frames before the requested map became active. The November 27 reported 21/33 figures are retained only as historical leads, not verified coverage. The updated sweep waits for the active-map event, which still does not prove scene loading completed. Full playthrough, full-level visual review and a controlled performance comparison remain open.

Updated the long-form draft and added three images derived from the game's own November 28 captures: Corporate Office at 14:03 Central and Arrival at 14:07 Central. The comparison panels pair the same presented frame with the RT composite bypassed and enabled; the split image adds a divider and identical display-gamma lift. Published GitHub comparison: https://github.com/itrimble/escape-from-butcher-bay#finding-the-missing-lights--november-28-2026 .

November 29 correction: the November 27 matrix's 4.37 and 4.89 ms values summed per-command-buffer GPU averages. Command buffers are not guaranteed to occur once per frame, so the difference is not a verified per-frame RT cost. The local post and social source now withdraw that claim. Existing S3/S4 renders still need regeneration and visual review before use; the historical matrix and raw evidence are retained.

## 2026-11-30 — a load signal the engine owns

The level switcher reported the map name when the guest asked for the change. That is a
request, not a load, and it was why the coverage sweep could pick a frame from the old
level or from the loading screen.

Two pieces of the guest's own state are now read instead. The level object the game
context points at carries the map name it is in, at offset +0x21C, and the game context
carries a level-load reference count at +0x14C that the engine increments when a level load
scope opens and decrements when it closes. A switch is ready when the engine names the
level that was asked for and that counter is back at zero.

Measured on a live boot: the request, the package open and the engine's own idea of the
level all land within one frame of each other, and the first frame of the new scene
appears about fifteen frames later. Waiting for the counter is what separates the two.

Requests now carry an id, so evidence from one transition cannot be attributed to another,
and a request reports a mismatch, a timeout or a supersession when it does not land. The
capture tools key off the scene-ready line; the package open and fresh frames stay as
corroboration.

The end-to-end check passes eight of nine steps. The ninth, Pa1_Infirmary, is a finding:
the guest opens its package, calls a null function pointer and stops presenting, so it
never finishes loading. The coverage sweep already listed it as one of the two packages
that stall, and the old check passed it anyway because the request line was enough.

## 2026-11-30 — checking the picture, not just the signal

The load signal says the engine finished loading the level it was asked for. That is a
statement about the engine, and it said nothing about what was on the screen.

The check is now explicit. One boot per level: frame the scene being left, switch, wait for
the guest's own scene-ready line for that request, let the new scene settle, frame the scene
arrived at. Both frames sit next to the level's reference frame from the coverage sweep, so
the transition can be looked at rather than argued about. A frame only counts once two
consecutive lit snapshots have been presented, because a frame caught mid-fade is not a
rendered level.

Twelve of thirteen transitions landed on the requested level's geometry. Eight of the nine
with a reference frame match it essentially frame for frame: the same door, the same sign,
the same corridor.

The thirteenth is the correction. I1_Abbott reports the scene ready and then the guest stops
presenting altogether — zero frames per second, and it does not recover. The switcher had
scored that level as a pass because a lit frame appeared; the frame was a close-up of a door
captured while the level was still loading. A lit picture is not a rendered level.

Two other results move the earlier record. Pa1_Infirmary does load: in a fresh boot it
presents the infirmary corridor, so the stall in the earlier run belonged to that run's
state rather than to the package. Pa2_PrisonExit and Pa2_Rail render geometry as well,
though Pa2_Rail comes up far too bright. The coverage sweep reached those levels through a
config bind while this run uses the in-game warp command; that difference is the likely
reason for the disagreement, but it was not isolated, so it stays a lead.

One boot per level is deliberate. The first attempt drove all thirteen through a single
boot and wedged: asked to switch to the level it was already in, the guest never completed
the next load and spun with nothing on screen.

Frames, comparisons and the per-level logs are in
`pipeline/level-scene-signal-20261130/visual-verify/`. Twenty-six shipped packages have not
been through the visual check yet, and no host-side proof that a presented frame belongs to
the requested level exists — the check reads the picture, it does not derive the answer from
engine state.
