# Escape from Butcher Bay — Native macOS (Metal) & Linux/Steam Deck Recompilation Runtime

Static recompilation runtime, native Apple Silicon **Metal / MetalFX / Hybrid RT** NV2A renderer, an OpenGL backend that now holds **60 fps on the Steam Deck**, input layer, and tooling for *The Chronicles of Riddick: Escape from Butcher Bay* (Original Xbox), built on [`xboxrecomp`](xboxrecomp/).

<p align="center">
  <a href="assets/trailer/landscape.mp4"><img src="assets/trailer/landscape-poster.jpg" alt="Escape from Butcher Bay — the correctional facility gate, from the 23-second trailer" width="100%"></a>
  <br>
  <sub><em>▶ <a href="assets/trailer/landscape.mp4">Watch the 23-second trailer</a> (1080p, sound on). Real captures from the Mac build; the port is a work in progress. The 4K 60 FPS measurements on Apple M4 Max predate the November 28 cache change and need a fresh run.</em></sub>
</p>

> **No copyrighted game assets or lifted guest code are included in this repository.**
> You must provide your own legally obtained retail Xbox copy of *The Chronicles of Riddick: Escape from Butcher Bay* to extract `game_files/` and generate `src/recomp/gen/` and `src/recomp_missing_entries.c` locally.

## Screenshots

### Native Apple Silicon 4K Metal + MetalFX + Hybrid RT

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/butcher-bay-4k-metal-courtyard.jpg" alt="Butcher Bay arrival walkway with mission overlay in 4K Metal" width="100%">
      <br>
      <sub><strong>Arrival Walkway &amp; Zero-Spill 2D HUD Isolation</strong> — 16:9 Hor+ widescreen with mission briefing UI isolated from Hybrid RT shadow darkening and CAS oversharpening inside the single 4× MSAA render pass.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/butcher-bay-4k-metal-barbedwire.jpg" alt="4K MetalFX and 4x MSAA razor wire and facility entrance detail" width="100%">
      <br>
      <sub><strong>4K MetalFX + CAS + 4× MSAA Detail</strong> — Alpha-tested razor wire, volumetric facility lighting, and Hybrid Metal RT contact shadows upscaled cleanly to 3840×2160.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/butcher-bay-main-menu.png" alt="3D metallic cube main menu at locked 60 FPS" width="100%">
      <br>
      <sub><strong>3D Metallic Cube Main Menu</strong> — Interactive 3D cube menu rendered with accurate NV2A depth/stencil sorting and locked 60 FPS pacing.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/butcher-bay-controls-xbox.png" alt="In-game Xbox controller configuration diagram" width="100%">
      <br>
      <sub><strong>Original Xbox Controls Screen</strong> — Authentic Xbox controller configuration diagram and button prompts preserved when playing with an Xbox controller (or <code>glyphStyle = xbox</code>).</sub>
    </td>
  </tr>
</table>

### Steam Deck — 1280×800 at 60 fps

<p align="center">
  <img src="pipeline/deck-vsh/deck-1280x800.png" alt="Escape from Butcher Bay running on a Steam Deck at 1280x800 with the 16:10 widescreen mod" width="100%">
  <br>
  <sub><em><code>Pa1_TheDream</code> on the Deck's 1280×800 screen, 120 s fault-free: 14,849,389 batches, <code>gpu_vsh</code> equal to <code>drawn</code>, <code>declined=0</code>, 59.80–60.05 fps. The widescreen mod raises the FOV from 90° to 100.3889° at aspect 1.6000 (Hor+).</em></sub>
</p>

The Linux path runs the same NV2A GPU VSH and resident depth-stencil code as the Mac, through SDL2 and OpenGL. The 120-second run also fixed the Deck-only crash: a guest `idiv` by zero now completes with the arm64 `SDIV` result instead of raising `#DE` on x86-64. Logs, root cause and the 1280×800 capture are in [`pipeline/deck-vsh/report.md`](pipeline/deck-vsh/report.md).

### External code mods

The port loads out-of-tree `.dylib` / `.so` mods through a versioned C API. Two of them change the camera:

<p align="center">
  <img src="pipeline/mod-gallery/ws-comparison.png" alt="Widescreen 16:10 before and after: the default 90 degree FOV against the 16:10 100.4 degree FOV" width="100%">
  <br>
  <sub><em><strong>Widescreen 16:10</strong> — the same scene at the shipped 90° FOV and at 100.3889°, keeping the vertical framing while widening the horizontal view.</em></sub>
</p>

<p align="center">
  <img src="pipeline/mod-zoom-lens/comparison.png" alt="Zoom Lens before and after: the shipped 90 degree FOV against a 58.5 degree zoomed view" width="100%">
  <br>
  <sub><em><strong>Zoom Lens</strong> — narrows the FOV to 65% while its gate file exists, the way an aim-down-sights lens would.</em></sub>
</p>

### Auto-Switching Procedural HD PlayStation & Computer (PC) Glyphs

Powering on a PlayStation controller, using an Xbox gamepad, or touching the mouse/keyboard automatically swaps all in-game button icons (`GUI_Button_{A,B,X,Y}_32`) and the 15-callout controls diagram (`GUI_Controller01`) live at texture-bind time (or cycle manually with `F12`).

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/glyphs-playstation-hd.png" alt="Procedural HD PlayStation DualShock diagram and face button glyphs" width="100%">
      <br>
      <sub><strong>PlayStation Mode (Auto on DualShock 4 / DualSense)</strong> — Mipmapped 128×128 ✕ ○ □ △ glass domes and 1024×512 DualShock diagram aligned to all 15 in-game callout boxes.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/glyphs-computer-pc-hd.png" alt="Procedural HD Computer PC Keyboard and Mouse diagram and keycap glyphs" width="100%">
      <br>
      <sub><strong>Computer (PC) Mode (Auto on Mouse + Keyboard)</strong> — Mipmapped 128×128 keycaps (<code>SPC</code>, <code>R</code>, <code>E</code>, <code>Q</code>) and 1024×512 WASD + Mouse diagram matching native FPS controls.</sub>
    </td>
  </tr>
</table>

### Porting Progression: Early Bring-Up vs. Native Apple Silicon 4K Metal

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/early-linux-bringup.png" alt="Early Linux GLES bring-up showing horizontal streaks and dark lighting" width="100%">
      <br>
      <sub><strong>Before (Early Bring-Up)</strong> — Initial 480p GLES bring-up on Linux with horizontal scanout banding, incomplete NV2A combiners, and uncalibrated lighting.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/butcher-bay-4k-metal-johns.jpg" alt="Final native Apple Silicon 4K Metal gameplay" width="100%">
      <br>
      <sub><strong>After (Apple Silicon 4K Metal)</strong> — Native Metal NV2A backend with full Kelvin VSH + register combiner translation, 4× MSAA, MetalFX 4K, Hybrid RT shadows, and locked 60.00 FPS.</sub>
    </td>
  </tr>
</table>

### Ray Tracing & Light Effects — Before / After

The before/after images below are the **same presented frame** with the ray-traced visibility
term bypassed and then composited. `RECOMP_METAL_SNAP_RT_AB=1` re-runs only the pre-scale pass, so camera
position, character animation, lamp flicker and the 4× MSAA resolve are byte-identical on both
sides; the only difference is the ray-traced shadow term. The captures use
`rtShadowStrength = 1.0` (shipped default `0.38`) so the term stays legible in a still.

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/raytracing-before.jpg" alt="Butcher Bay arrival walkway with the ray-traced shadow term bypassed" width="100%">
      <br>
      <sub><strong>Before — RT Composite Bypassed</strong> — pre-scale image of the same frame with the visibility mask forced to fully lit: sun-only shading, no ray-traced wire or structural shadowing.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/raytracing-after.jpg" alt="Butcher Bay arrival walkway with hybrid Metal ray-traced shadows composited" width="100%">
      <br>
      <sub><strong>After — Hybrid RT Shadows</strong> — the current frame's TLAS traced against the cached BLAS pool at 960×540, denoised with a 3×3 depth-aware bilateral, and composited on lit pixels only. Barbed wire, gate frame and gantry now throw shadows the guest's stencil pass never drew.</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="docs/screenshots/raytracing-toggle.gif" alt="Animated 2x toggle of the barbed-wire shadow between RT bypassed and RT composited" width="100%">
  <br>
  <sub><em>Same frame, toggled (2× detail, 1.2 s per state): the barbed-wire shadow disappears and reappears as the ray-traced term is bypassed and composited. The animated flip makes the static shadow term obvious where a side-by-side pair reads as almost identical.</em></sub>
</p>

<table>
  <tr>
    <td width="62%" align="center" valign="top">
      <img src="docs/screenshots/raytracing-before-after-detail.jpg" alt="2x detail of the barbed-wire shadow before and after ray tracing" width="100%">
      <br>
      <sub><strong>2× Detail — Barbed-Wire Shadow</strong> — at strength 1.0 the ray-traced wire shadow lands as a hard diagonal across the wall and the <code>Johns</code> subtitle; the left panel has no such shadow. At the shipped 0.38 strength the same shadow is present but subtle by design (see the delta panel).</sub>
    </td>
    <td width="38%" align="center" valign="top">
      <img src="docs/screenshots/raytracing-delta.jpg" alt="8x amplified difference showing the ray-traced wire shadow" width="100%">
      <br>
      <sub><strong>8× RT Delta</strong> — absolute difference between the two panels. The isolated diagonal is essentially the entire ray-traced contribution in this crop.</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="docs/screenshots/raytracing-shadow-mask.jpg" alt="Ray-traced shadow visibility mask tinted red over the 4K courtyard frame" width="100%">
  <br>
  <sub><em>Ray-traced shadow visibility mask (red = occluded, 1 ray per half-res pixel) over the 4K Metal composite. Wire runs on the walkway, the left gantry's lattice, and the facility gate's frame all resolve as ray-traced shadow; this view is ~3.0% occluded, which is why the final composite darkens only a small part of the frame.</em></sub>
</p>

| Hybrid RT pass | Implementation |
|---|---|
| Geometry | Opaque 3D draws → per-frame instance TLAS over a 256-entry BLAS cache; coverage and cache behavior vary by scene |
| Trace | MSL 3.1 `rayQuery` shadow rays, 960×540 half-res mask, sun direction plus Starbreeze Kelvin VSH dynamic point/spot lights when the level records them (this arrival view is sun-only) |
| Denoise | 3×3 depth-aware bilateral, `Depth32Float_Stencil8` resolved depth |
| Composite | `mix(1.0, mix(1.0 - strength, 1.0, vis), lit_weight)` on lit pixels only, so stencil shadows are not crushed twice and 2D HUD rects are skipped |
| Cost | Per-frame GPU cost is unverified; the November 27 total added command-buffer averages that cannot be treated as a frame time |
| Captures | `tools/mac/capture_rt_showcase.py` (A/B, mask and 4K stills) and `tools/mac/compose_rt_assets.py` (figures); raw runs in `pipeline/rt-showcase-*.log` |

The same TLAS can use candidate Starbreeze Kelvin VSH point/spot lights when a level
records them. Correct dynamic lamp shadows still need visual validation; this arrival view
is sun-only (`lights=0/0` in the run log). XDR HDR output (`Shift+F5`, `RGBA16Float` EDR drawable)
is exercised by the renderer but is not representable in the 8-bit BMP snapshots used above, so
these figures are SDR.

### Finding the Missing Lights — November 28, 2026

I found two mistakes in the Kelvin vertex-shader light detector: it read one source selector from the wrong bits and missed a valid constant selector. The corrected detector is in [`bfa1090`](https://github.com/itrimble/escape-from-butcher-bay/commit/bfa1090); the same change also fingerprints vertex positions and indices for the ray-tracing geometry cache. The build and a focused decoder test passed.

In one Corporate Office entry view, the earlier diagnostic run reported **zero** extracted local lights. After the fix, a separate run recorded **five candidate lights**, of which the pass selected four. This is encouraging, not proof that those positions or shadows are correct throughout the level. The RT-on/off difference in the selected Corporate Office frame was small: **0.028 mean 8-bit RGB levels**, with **0.20%** of the mask below half visibility.

![Corporate Office frame with RT bypassed, RT composited and eight-times amplified difference](docs/screenshots/rt-corporate-20261128.jpg)

*Corporate Office entry frame, captured November 28, 2026 at 2:03 p.m. Central. Left: RT composite bypassed; middle: composite enabled; right: 8× amplified same-frame difference. Both images use the same camera and the default 0.38 strength.*

![Arrival frame with RT bypassed, RT composited and eight-times amplified difference](docs/screenshots/rt-arrival-20261128.jpg)

*Arrival entry sequence, captured November 28, 2026 at 2:07 p.m. Central. The same-frame comparison shows a 0.431 mean 8-bit RGB difference; 3.4% of pixels changed by more than 6 levels in at least one channel. The title overlay is part of this captured frame.*

![Animated wipe of the Arrival frame with RT bypassed and composited](docs/screenshots/rt-arrival-20261128-wipe.gif)

*Animated comparison of the same Arrival still, captured November 28, 2026. The moving divider is an edit; this is not gameplay video. Both sides receive the same display-gamma lift. [Watch the MP4 version](docs/screenshots/rt-arrival-20261128-wipe.mp4) or see the [full-resolution split still](docs/screenshots/rt-arrival-20261128-split.jpg).*

I also checked Final Battle: its sampled entry view reported two local lights and two RT geometry instances, but no visible RT difference. Some Mine Rift, Tower 19 and Mine Exit captures were too dark to judge. An earlier 33-package sweep could select frames before the requested map became active; its results remain historical leads, not proof of level-wide coverage. The updated [`rt_level_sweep.py`](tools/mac/rt_level_sweep.py) waits for the requested active-map event and flags dark views, though that event alone still does not prove a level finished loading.

Performance is open. Arrival fell to 0–20 FPS with audio underruns during capture under heavy concurrent load. The cost of the new full-geometry fingerprints and the effect of system load have not been isolated. I have not completed a controlled benchmark, a full playthrough, or visual review of the other levels.

### Sliced Enables — Same Frame, One Seam

A 50/50 slice is the clearest way to show a renderer toggle: both halves are the **same
presented frame**, so the seam isolates the feature and nothing else. The animated wipes move
the divider, making differences that a still hides obvious. RT slices use
`rtShadowStrength = 1.0` (shipped default `0.38`) for visibility; the MetalFX slices use the
shipped preset.

<p align="center">
  <img src="docs/screenshots/raytracing-slice-wipe.gif" alt="Sweeping wipe between hybrid ray-traced shadows bypassed and composited" width="100%">
  <br>
  <sub><em><strong>Hybrid RT Shadows</strong> — the divider sweeps the arrival walkway; the right half picks up the ray-traced barbed-wire shadow on the wall and the contact darkening on Johns.</em></sub>
</p>

<p align="center">
  <img src="docs/screenshots/raytracing-detail-slice-wipe.gif" alt="2x ray-tracing detail wipe across the barbed-wire shadow" width="80%">
  <br>
  <sub><em><strong>RT Detail, Wiped</strong> — the same 2× crop with the divider sweeping; the wire shadow appears with the RT side.</em></sub>
</p>

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/raytracing-detail-slice-split.jpg" alt="2x detail slice of ray-traced barbed-wire shadow, off on the left and on the right" width="100%">
      <br>
      <sub><strong>RT Shadows — 2× Detail</strong> — the wire shadow exists only on the right (RT composited) half; the left half is the same frame with the visibility term forced lit.</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/metalfx-slice-split.jpg" alt="MetalFX off on the left and on on the right, with a 2x seam loupe on barbed wire" width="100%">
      <br>
      <sub><strong>MetalFX Spatial Upscaling</strong> — 1080p bilinear upscale (left) vs MetalFX 4K (right); CAS is on for both sides, and the inset magnifies the seam across the barbed wire.</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/pipeline-scene-slice-split.jpg" alt="Full scene at 1920x1080 bilinear without CAS on the left and MetalFX 4K plus CAS on the right" width="100%">
      <br>
      <sub><strong>Full Pipeline — Full Scene</strong> — raw 1920×1080 internal resolve upscaled bilinearly with CAS off (left) vs MetalFX 4K + CAS (right).</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/screenshots/pipeline-slice-split.jpg" alt="2x seam loupe of the full pipeline comparison on barbed wire" width="100%">
      <br>
      <sub><strong>Full Pipeline — 2× Seam</strong> — the same pair with the seam loupe on the wire; the barbs and the gate's engraving show the resolved detail.</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="docs/screenshots/pipeline-scene-slice-wipe.gif" alt="Sweeping wipe between the raw bilinear pipeline and MetalFX 4K plus CAS" width="100%">
  <br>
  <sub><em><strong>Raw vs. Full Pipeline</strong> — the same frame wiped from 1080p bilinear (no CAS) to MetalFX 4K + CAS.</em></sub>
</p>

Slices are built from same-frame diagnostic dumps: `RECOMP_METAL_SNAP_RT_AB=1` re-runs the
pre-scale pass with the RT term bypassed, and `RECOMP_METAL_SNAP_FX_AB=1` re-runs the final
present pass with MetalFX and CAS individually bypassed. `tools/mac/compose_slices.py` turns
any such pair into the split still and the sweep GIF above.

## Benchmarks

These historical measurements predate the November 28 geometry-cache change and do not establish current performance. All macOS numbers were measured on an **Apple M4 Max** (14-core CPU, 36 GB Unified Memory, macOS 26.6.2) in live `pa1_thedream` Butcher Bay courtyard gameplay. The Original Xbox guest is VBlank-paced at **60.00 Hz** (`16.67 ms` frame budget).

### Before → After Optimization Progression

<p align="center">
  <img src="docs/screenshots/bench-before-after-fps.png" alt="Before and after FPS progression chart from 9.95 FPS Linux bring-up to locked 60.00 FPS 4K Metal with Hybrid RT and XDR HDR" width="100%">
  <br>
  <sub><em>Live gameplay frame-rate progression from initial bring-up (9.95 FPS) through CGL OpenGL optimizations to the decoupled native 4K Metal + MetalFX + Hybrid RT + XDR HDR renderer (locked 60.00 FPS).</em></sub>
</p>

| Milestone | Backend & Output | Key Engineering Change | Gameplay FPS | Latency / Notes |
|---|---|---|---|---|
| **Early Linux Bring-Up** | GLES / llvmpipe · 640×480 | Initial pushbuffer blit & SDL dummy bring-up | **9.95 fps** *(8.39 min)* | Software rasterization; horizontal scanout streaks |
| **macOS Phase 1 Baseline** | CGL OpenGL 4.1 · 640×480 | First macOS boot; CPU vertex shader interpreter | **15.6 fps** *(15.4–15.8)* | `~64 ms/frame`; CPU vertex path saturated |
| **macOS Phase 2** | CGL OpenGL 4.1 · 640×480 | Kelvin VSH → GLSL GPU translation | **19.8 fps** *(18.2–20.2)* | Eliminated CPU vertex shading bottleneck |
| **macOS Phase 3** | CGL OpenGL 4.1 · 640×480 | Batching & redundant state-change elimination | **33.9 fps** *(31.8–35.8)* | Cut GL driver submission overhead |
| **macOS Phase 3.5** | CGL OpenGL 4.1 · 640×480 | Cubemap & blend-path shader specialization | **44.8 fps** *(43.4–46.2)* | Reduced generic combiner fallbacks |
| **macOS Phase 4.5** | CGL OpenGL 4.1 · 640×480 | Async visibility queries, HW culling, dot-cube stages | **54.2 fps** *(51.7–57.2)* | `0` combiner rejects |
| **macOS Phase 5.2** | CGL OpenGL 4.1 · 640×480 | Non-blocking PFB flush, targeted scanout, VBO/shader caches | **59.93 fps** *(59.5–60.1)* | Historical run; CPU and draw timing need a fresh audit |
| **Metal Stage 4 (Sync VSync)** | Native Metal · 1080p → 4K | 4× MSAA, MetalFX 4K, CAS, Hybrid RT (main-thread VSync) | **57.0 fps** *(48.9–60.0)* | Main-thread `nextDrawable` stalls & double-VSync spikes |
| **November 27 baseline (Decoupled)** | **Native Metal · 1080p → 4K EDR** | **Dedicated `USER_INTERACTIVE` presenter, late-latching, Dynamic RT, XDR HDR, Game Mode** | **60.00 fps** *(59.88–60.00)* | Historical sample; per-frame GPU cost is unverified |

### Historical benchmark correction (November 27)

The original matrix is retained in [`pipeline/bench-matrix-m4max-20261127.json`](pipeline/bench-matrix-m4max-20261127.json). Its GPU “total” added average scene and presentation command-buffer times, even though command buffers do not necessarily correspond one-to-one with presented frames. The resulting totals, frame-budget percentages, claimed RT/HDR/upscaling costs, and headroom figures are withdrawn. The NV2A “ms/frame” estimate also divided an interval total by an assumed frame count; it is not a verified per-frame measurement. The earlier FPS readings are historical samples, not a guarantee for the current build.

The updated benchmark labels GPU timings as command-buffer averages and leaves per-frame totals unset. It records host draw time per report interval without assuming how many frames occurred. A controlled, scene-matched performance test remains open.

To reproduce the matrix on your own Apple Silicon Mac:
```sh
python3 tools/mac/bench_matrix.py --measure 20
```

## Highlights

- **Steam Deck / Linux GL** — the same NV2A VSH and resident depth-stencil path at 1280×800 and 60 fps, with the 16:10 widescreen mod; a 120 s fault-free `Pa1_TheDream` run drew 14.8M batches with `declined=0` ([report](pipeline/deck-vsh/report.md)).
- **Earlier 4K 60 FPS measurements on Apple M4 Max** (current performance needs a fresh benchmark), with native **macOS Game Mode** (`Game Mode: On` in Fullscreen Space) via a direct arm64 Mach-O `.app` bundle.
- **Native Metal NV2A Backend (`src/nv2a_metal.mm`, `src/nv2a_vsh_msl.c`, `src/nv2a_combiner_msl.c`)**:
  - 4× MSAA `RGBA16Float` + `Depth32Float_Stencil8` rendering at `1920×1080` (16:9 Hor+) or `1920×1440` (4:3), upscaled to 4K via `MTLFXSpatialScaler` + Contrast Adaptive Sharpening (CAS).
  - Decoupled `QOS_CLASS_USER_INTERACTIVE` triple-buffered `CAMetalLayer` presenter (`src/metal_present.mm`).
  - Dynamic light-aware **Hybrid Metal Ray-Traced Shadows** (`src/nv2a_metal_rt.mm`) driven by Kelvin VSH light constant extraction (`ADD`/`MAD` + 1-hop `MOV` tracking) and zero-spill 2D HUD/UI isolation.
  - Optional **macOS XDR / EDR HDR** output (`MTLPixelFormatRGBA16Float`, `ExtendedLinearSRGB`, live `Shift+F5` toggle).
- **Controls & Instant-Switching HD Button Glyphs (`src/nv2a_glyphs.mm`, `xboxrecomp/src/input/`)**:
  - Automatic glyph & controller diagram replacement (`Auto`, `PlayStation`, `Computer (PC)`, `Xbox`) with instant Bluetooth/USB connect detection and Native-4K toast notification.
  - Native macOS Mouse + Keyboard FPS controls (`WASD` + captured mouse look, matching `Config_Xbox_1.mpp`) alongside 500 Hz PlayStation/Xbox gamepad polling with radial deadzone/curve shaping.
- **Persistent Live Native-4K OSD & Hotkeys**: All live toggles (`F5`–`F12`, `Shift+F5`, `Shift+F7`/`F8`, `Shift+F12`) persist atomically to `settings.ini`.
- **Click-Free CoreAudio (`xboxrecomp/src/apu/apu_sdl2.c`)**: `6 × 1024` ring cushion (`128 ms` max) with silence pre-prime and smooth underrun recovery ramp.

## Prerequisites & Generating Local Guest Code

1. **Dependencies (macOS via Homebrew):**
   ```sh
   brew install cmake ninja pkg-config sdl2 libepoxy openssl
   ```
2. **Extract your own retail Xbox ISO into `game_files/`:**
   ```sh
   python3 tools/extract_xiso.py /path/to/your-retail-disc.iso game_files/
   ```
3. **Generate `src/recomp/gen/` and `src/recomp_missing_entries.c` locally from `game_files/default.xbe`:**
   - Run the `xboxrecomp` lifter against `game_files/default.xbe` to populate `src/recomp/gen/` (see [`xboxrecomp/README.md`](xboxrecomp/README.md)).
   - Lift runtime-discovered missing entry points:
     ```sh
     python3 tools/lift_missing_entries.py
     ```

## Build, Package & Test

```sh
# Configure & build (single-job compile keeps memory usage low for generated guest chunks)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 1

# Run directly from the project root
./build/EscapeFromButcherBay

# Or package a self-contained macOS .app bundle into /Applications
cp build/EscapeFromButcherBay build/EscapeFromButcherBay.macos
./tools/mac/make-mac-app.sh
open "/Applications/Escape from Butcher Bay.app" --args --metal-hud
```

### Toolkit C Regression Tests

```sh
for t in fb_window_shutdown input_keyboard_sdl input_sdl_hotplug input_mkb_tuning nv2a_ffp_backend apu_phys nv2a_pb_walk; do
    cmake -S "xboxrecomp/tests/$t" -B "/tmp/efbb-test-$t" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "/tmp/efbb-test-$t" --parallel 1
    ctest --test-dir "/tmp/efbb-test-$t" --output-on-failure
done
```

## Live Hotkeys

| Hotkey | Action |
|---|---|
| `F2` | Toggle the Level Select overlay |
| `F3` / `F4` | Previous / next level in campaign order |
| `Shift+F3` / `Shift+F4` | Previous / next chapter |
| `F5` / `Shift+F5` | Toggle Hybrid RT Shadows / Toggle macOS XDR EDR HDR Output |
| `F6` | Toggle MetalFX 4K Spatial Upscaling |
| `F7` | Cycle CAS Sharpness (`Off` → `0.35` → `0.55` → `0.80`) |
| `F8` | Toggle Procedural Micro-Detail |
| `Shift+F7` / `Shift+F8` | Decrease / Increase Active Aim Sensitivity (Mouse or Stick, ±0.10×) |
| `F9` / Left-Click | Lock / Release Mouse + Keyboard FPS Capture |
| `F10` | Toggle Native-4K Live Settings & Controls Overlay |
| `F11` / `Cmd+F` / `Alt+Enter` | Toggle macOS Fullscreen Space (`Game Mode: On`) |
| `F12` / `Shift+F12` | Cycle Button Glyphs (`Auto` / `PS` / `PC` / `Xbox`) / Toggle Aspect (`16:9` ↔ `4:3`) |

## Level Switching — Native In-Engine

The retail XBE keeps its console command system, and `campaignmap "<package>"` is the
engine's own chapter transition. The host queues that command on the guest main thread
(`CGameContextMod::Simulate`), runs it through the engine's `ConExecute` path, and then
waits for the guest's own state to say the level is up, so the UI follows natural
transitions, checkpoints and warps. The per-frame pad poll drains the same queue, which is
what makes a switch work while the title is paused. Nothing in `game_files` is edited, and
every controller binding stays stock (R3 still toggles night vision).

<p align="center">
  <img src="docs/screenshots/level-select-menu.jpg" alt="Native-4K level select overlay listing all 39 packages by chapter" width="100%">
  <br>
  <sub><em>F2 Level Select — four chapter tabs, all 39 packages by title and package id, active level marked.</em></sub>
</p>

| Input | Action |
|---|---|
| `F2` | Open / close the Level Select |
| `F3` / `F4` | Previous / next level in campaign order |
| `Shift+F3` / `Shift+F4` | Previous / next chapter |
| `Up` / `Down`, `W` / `S`, wheel | Move the row |
| `Left` / `Right`, `1`–`4`, `Tab` | Chapter |
| `Enter` / `Space` / click / pad A | Load the selection |
| `Esc` / `Backspace` / pad B / Start | Close |
| D-pad, shoulders, A / B | The same navigation on a controller; pad input is held off the guest while the menu is open |
| `--level <package>` or `EFBB_START_LEVEL` | Boot straight into a package |

<table>
  <tr>
    <td width="50%">
      <img src="docs/screenshots/level-select-act4.jpg" alt="Level Select on the Facility and Finale chapter with Cryo Pyramids highlighted" width="100%">
      <br>
      <sub><strong>Chapter navigation</strong> — the Facility &amp; Finale tab, Cryo Pyramids highlighted; chapters 1–4 are one key or shoulder press apart.</sub>
    </td>
    <td width="50%">
      <img src="docs/screenshots/level-switch-cryo.jpg" alt="Cryo Pyramids running with the New Mission HUD after a level switch" width="100%">
      <br>
      <sub><strong>Where the switch lands</strong> — Cryo Pyramids presenting with its mission HUD and "Saving" banner after the load, no restart and no config edit.</sub>
    </td>
  </tr>
</table>

F3/F4 queue the transition immediately; rapid presses coalesce to the last target and the
queue drains on the next frame, so mashing the keys does not wedge the title.

#### Load completion and scene identity

`Command_ChangeMap` fires when the guest *asks* for a map change, so the host used to report
the requested package at that point. That is a request, not a load, and a capture that
waited only for it could pick a frame from the old level or from the loading screen.

The switcher now reads two pieces of the guest's own state instead:

| Signal | Where | Meaning |
|---|---|---|
| Level identity | map name in the level object at `CGameContext+0x128`, offset `+0x21C` | which level the engine switched to |
| Load counter | `CGameContext+0x14C` | the engine's level-load reference count |

`sub_00022660` opens a level-load scope and increments that counter; `sub_000226B0` closes
one and decrements it. The counter is non-zero exactly while the guest is loading a level
and zero once every scope has closed. The host waits for the engine to report the requested
level **and** the counter to be back at zero, then emits:

```
[WARP] map request -> Pa2_Courtyard (req 3) frame 2319
[WARP] scene ready  -> Pa2_Courtyard (req 3) frame 2334
```

Requests carry an id, so evidence from one transition can never be attributed to another.
A request that the engine honours differently reports `scene mismatch`, one that never
completes reports `scene timeout`, and one that a newer request overtakes reports
`scene superseded`. The capture tools (`rt_level_sweep.py`, `bench_matrix.py`,
`capture_clip.py`, `rt_color_probe.py`) now key off the scene-ready line rather than the
request, with the package open and fresh frames kept as corroboration.

The scene-ready line says the engine finished loading the level it was asked for. It is
not, by itself, a picture of that level. The presenter now writes a 72-byte stamp beside
each snapshot (`snap_NNN.stamp`) from guest state sampled on the guest thread: the level
name, the load refcount, the request id, and how many frames have been presented since
that request became ready. `verify_scene_ready.py` fails the run when the stamp is missing,
names a different level, shows a non-zero load count, or when presented fps falls to 0
after the scene-ready line and does not recover. The picture is still reviewed as well.
The 2026-11-30 numbers below were captured before that stamp existed.

Verified end-to-end in one boot by `tools/mac/test_level_switcher.py`: F4 → F4 → F3, a warp
from the pause menu, a menu selection, and direct `warp:<package>` commands for
`Pa1_PrisonArea` and `I1_Abbott` all report the scene ready for their own request id and
present a lit frame, with `game_files/Config_Xbox_1.mpp` unchanged. `Pa1_Infirmary` did not
finish loading in that shared boot: the guest opened its package and then called a null
function pointer. An isolated boot later did reach scene ready and presented the infirmary.
Raw log in `pipeline/level-scene-signal-20261130/`.

#### Checking the picture behind the signal

The signal says the engine finished loading the level it was asked for. It does not say what
is on the screen. `tools/mac/verify_scene_ready.py` checks that part: it boots the game once
per level, takes a frame of the scene it is leaving, issues the switch, waits for the guest's
own scene-ready line for that request, lets the new scene settle, and takes another frame.

```bash
tools/mac/verify_scene_ready.py --out /tmp/efbb-verify
```

Each level's two frames are put next to that level's reference frame from
`pipeline/level-smoke-frames/`, so the transition can be judged by eye: the frame after the
switch has to show the requested level's geometry and not the geometry of the level it came
from. A frame is only accepted once two consecutive lit snapshots have been presented, so a
frame caught mid-fade is not mistaken for a settled scene, and a level whose picture did not
change is reported as `unchanged across transition` rather than as a success.

Every level gets its own boot. A guest that wedges on one switch then cannot spoil the levels
after it, and each transition is measured from the same starting point.

Run on 13 levels on 2026-11-30, 12 of the 13 scene-ready transitions landed on the requested
level's geometry, and 8 of the 9 that have a reference frame match it essentially frame for
frame. The one failure is the interesting one: `I1_Abbott` reports the scene ready and then
the guest's presentation collapses to zero frames per second and never recovers, so no
settled frame exists. The switcher had scored that level as `ok` on the strength of a single
lit snapshot, which turned out to be a close-up of a door captured while the level was still
loading. The stamp check fails that case from the log without another look at the picture.
Frames, comparisons, contact sheets and the per-level logs are in
`pipeline/level-scene-signal-20261130/visual-verify/`.

`warp:` is not a spelling of the coverage sweep's `changemap "<level>", 0` bind. `warp:`
runs `campaignmap` (one string, sets `DEFAULTGAME`, no integer) after clearing menus and
unpausing. `changemap` takes the level and an integer. Both open `I1_Abbott` and then the
presentation dies. `Pa2_PrisonExit` and `Pa2_Rail` stay black under `changemap` and show
geometry under `campaignmap`; Rail comes up far too bright, and that exposure is not yet
explained. Detail is in `pipeline/level-scene-signal-20261130.md`.

### Automation fallback: config bind

For scripted sweeps that cannot press host keys, the 39-level coverage run rewrites a spare
pad binding to `changemap "<level>", 0` instead:

```bash
tools/debug_levels.py --list                  # enumerate game_files/Content/XDF
tools/debug_levels.py --level Pa3_RecArea     # R-stick click -> changemap Pa3_RecArea, 0
tools/debug_levels.py --chapters              # Pa1/Pa2/Pa3 starts on R-stick/Black/White
tools/debug_levels.py --restore               # byte-identical stock config
```

It edits only the local `game_files/Config_Xbox_1.mpp`, keeps a one-time `.bak`, and rewrites
the existing binding in place; a bind appended later in the file (after the `bindrep` lines)
did not take effect in testing. R-stick click normally toggles night vision (Black/White are
zoom/flashlight), so these runs trade those controls, and they should use a copy of the save
tree (`XDG_DATA_HOME=...`) so checkpoints stay clean. `tools/level_smoke.py` builds on this
path.

| `--input` | Stock binding |
|---|---|
| `rthumb` | Night vision |
| `black` | Zoom |
| `white` | Flashlight |
| `back` | Objectives |
| `lthumb` | Crouch |

## Level Coverage — All 39 Packages

The earlier `tools/level_smoke.py` sweep reported **33 of 39** packages rendered at around 60 FPS, four black and two stalled. These are historical entry-view results, not verified level-wide coverage; the level identity and settling checks require further validation. The contact sheet below is retained as a record of that run:

<p align="center">
  <img src="docs/screenshots/level-coverage.jpg" alt="Contact sheet of all 39 shipped level packages with status and guest FPS" width="100%">
  <br>
  <sub><em>One captured frame per shipped package, green = rendered at ~60 FPS, red = black or stalled. The full-size per-level table and failure logs are linked below.</em></sub>
</p>

| Result | Count | Packages |
|---|---|---|
| Rendered at ~60 FPS | 33 | All campaign chapters, the DLC/extras packages and the `Pa2_M_*` sub-levels that spawn into a playable view |
| Black for 40 s | 4 | `Pa2_Intro`, `Pa2_PrisonExit`, `Pa2_Rail`, `Pa3_Intro` |
| Transition stalled (0 FPS) | 2 | `I1_Abbott`, `Pa1_Infirmary` |

Full per-level table with FPS, frame mean and evidence: [`pipeline/level-smoke.md`](pipeline/level-smoke.md)
(failure logs in [`pipeline/level-smoke-logs/`](pipeline/level-smoke-logs/), frames in
[`pipeline/level-smoke-frames/`](pipeline/level-smoke-frames/)).

The `*_Intro` black entries are the expected cinematic cases. `Pa2_Rail` and
`Pa2_PrisonExit` are the interesting black targets (they never produce a lit frame from a
fresh warp), `Pa1_Infirmary` never opens its package, and `I1_Abbott` opens it and then stops
presenting. Those six are the remaining level-specific triage list.

## Documentation

- [`Handover.md`](Handover.md) — Current architecture, configuration table, build/test commands, and engineering history
- [`Playability.md`](Playability.md) — Playability notes and verification status
- [`AGENTS.md`](AGENTS.md) — Repository layout and coding guidelines
- [`assets/trailer/`](assets/trailer/) — The 23-second trailer spec, poster, music and rendered MP4
- [`pipeline/deck-vsh/report.md`](pipeline/deck-vsh/report.md) — Steam Deck 1280×800 verification, crash root cause and logs
- [`reports/`](reports/README.md) & [`blog/`](blog/2026-11-20-butcher-bay-on-a-mac/README.md) — Porting diary and deep-dive graphics reports

## License

The embedded `xboxrecomp` toolkit is licensed under the MIT License (see [`xboxrecomp/LICENSE`](xboxrecomp/LICENSE) and [`xboxrecomp/NOTICE`](xboxrecomp/NOTICE)). All game trademarks and assets belong to their respective owners and are excluded from this repository.
