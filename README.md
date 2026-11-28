# Escape from Butcher Bay — Native macOS (Metal) & POSIX Recompilation Runtime

Static recompilation runtime, native Apple Silicon **Metal / MetalFX / Hybrid RT** NV2A renderer, OpenGL/GLES fallback, input layer, and tooling for *The Chronicles of Riddick: Escape from Butcher Bay* (Original Xbox), built on [`xboxrecomp`](xboxrecomp/).

<p align="center">
  <img src="docs/screenshots/butcher-bay-4k-metal-johns.jpg" alt="Butcher Bay Correctional Facility gate rendered in 4K via native Apple Silicon Metal, MetalFX, and Hybrid RT Shadows" width="100%">
  <br>
  <sub><em>Butcher Bay Correctional Facility gate running on Apple M4 Max — native Metal NV2A backend at 1920×1080 (16:9 Hor+) with 4× MSAA, MetalFX 4K spatial upscaling, CAS sharpening, and Hybrid Metal Ray-Traced Shadows. Earlier 60 FPS measurements predate the November 28 cache change.</em></sub>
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
| Geometry | 30 opaque 3D draws/frame → per-frame instance TLAS over a 256-entry BLAS cache (100% steady-state hit rate after warm-up) |
| Trace | MSL 3.1 `rayQuery` shadow rays, 960×540 half-res mask, sun direction plus Starbreeze Kelvin VSH dynamic point/spot lights when the level records them (this arrival view is sun-only) |
| Denoise | 3×3 depth-aware bilateral, `Depth32Float_Stencil8` resolved depth |
| Composite | `mix(1.0, mix(1.0 - strength, 1.0, vis), lit_weight)` on lit pixels only, so stencil shadows are not crushed twice and 2D HUD rects are skipped |
| Cost | **+0.52 ms** GPU at 4K (4.37 → 4.89 ms total, 100% BLAS hit) — see the benchmark matrix below |
| Captures | `tools/mac/capture_rt_showcase.py` (A/B, mask and 4K stills) and `tools/mac/compose_rt_assets.py` (figures); raw runs in `pipeline/rt-showcase-*.log` |

The same TLAS also consumes Starbreeze's per-light Kelvin VSH point/spot batches when a level
records them, so dynamic lamp light casts shadows through the identical pass; this arrival view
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
| **macOS Phase 5.2** | CGL OpenGL 4.1 · 640×480 | Non-blocking PFB flush, targeted scanout, VBO/shader caches | **59.93 fps** *(59.5–60.1)* | NV2A encode `3.77 ms/frame`; `nv2a_ack` CPU `57.6% → 27.6%` |
| **Metal Stage 4 (Sync VSync)** | Native Metal · 1080p → 4K | 4× MSAA, MetalFX 4K, CAS, Hybrid RT (main-thread VSync) | **57.0 fps** *(48.9–60.0)* | Main-thread `nextDrawable` stalls & double-VSync spikes |
| **November 27 baseline (Decoupled)** | **Native Metal · 1080p → 4K EDR** | **Dedicated `USER_INTERACTIVE` presenter, late-latching, Dynamic RT, XDR HDR, Game Mode** | **60.00 fps** *(59.88–60.00)* | **`0.06–0.10 ms` publish→commit · `0.01 ms` `nextDrawable` · `0` skipped stale · `5.12 ms` total GPU** |

### Resolution & Settings Matrix (November 27 Baseline on Apple M4 Max)

Measured live in `pa1_thedream` courtyard gameplay (`~1,200` steady-state frames per preset) via [`tools/mac/bench_matrix.py`](tools/mac/bench_matrix.py) using Metal hardware GPU counters (`MTLCommandBuffer.GPUEndTime - GPUStartTime`). Raw results archived in [`pipeline/bench-matrix-m4max-20261127.json`](pipeline/bench-matrix-m4max-20261127.json).

<p align="center">
  <img src="docs/screenshots/bench-gpu-frametime-matrix.png" alt="Apple M4 Max hardware GPU frame time across 480p, 720p, 1080p, and 4K presets with and without Hybrid RT and XDR HDR" width="100%">
  <br>
  <sub><em>Stacked hardware GPU execution time (Scene GPU + Present/MetalFX/CAS GPU) across resolutions and visual presets vs. the 16.67 ms (60 FPS) frame budget.</em></sub>
</p>

| Preset | Internal Res | Output Res | MSAA / AF | Features | FPS (Med / Min) | GPU Time *(Scene / Present / Total)* | NV2A Encode | Publish→Commit | Peak RSS |
|---|---|---|---|---|---|---|---|---|---|
| **480p OpenGL Fallback (CGL)**\* | 640×480 (4:3) | 640×480 | 1× / 1× | Legacy CGL 4.1 (`RECOMP_NV2A_BACKEND=gl`) | **59.99** / 58.88 | n/a *(OpenGL)* | 3.77 ms | n/a | ~420 MB |
| **480p Metal Low (1×)** | 640×480 (4:3) | 1280×720 | 1× / 1× | MetalFX Off · CAS Off · RT Off | **60.00** / 59.88 | 1.22 / 0.06 / **1.27 ms** *(7.6%)* | 2.70 ms | 0.06 ms | 460 MB |
| **720p Metal Balanced (2×)** | 1280×720 (16:9) | 1280×720 | 2× / 8× | MetalFX + CAS · Detail On · RT Off | **60.00** / 59.94 | 1.77 / 0.08 / **1.85 ms** *(11.1%)* | 2.89 ms | 0.07 ms | 469 MB |
| **1080p Windowed + RT (3×)** | 1920×1080 (16:9) | 1280×720 *(1×)* | 4× / 16× | MetalFX + CAS + Hybrid RT (100% BLAS hit) | **60.00** / 59.88 | 3.64 / 0.34 / **3.98 ms** *(23.9%)* | 2.92 ms | 0.08 ms | 474 MB |
| **1080p → 1440p Retina + RT**\*\* | 1920×1080 (16:9) | 2560×1440 *(2×)* | 4× / 16× | Default Retina Windowed + MetalFX + CAS + RT | **60.00** / 59.94 | — | — | 0.08 ms | — |
| **1080p → 4K UHD (RT Off)** | 1920×1080 (16:9) | 3840×2160 | 4× / 16× | MetalFX 4K + CAS + Detail · RT Off | **59.88** / 57.94 | 3.50 / 0.86 / **4.37 ms** *(26.2%)* | 3.54 ms | 0.10 ms | 435 MB |
| **1080p → 4K UHD + Hybrid RT (SDR)** | 1920×1080 (16:9) | 3840×2160 | 4× / 16× | MetalFX 4K + CAS + Dynamic Hybrid RT | **59.97** / 59.88 | 3.81 / 1.08 / **4.89 ms** *(29.3%)* | 2.93 ms | 0.10 ms | 478 MB |
| **1080p → 4K UHD + RT + XDR HDR** | 1920×1080 (16:9) | 3840×2160 EDR | 4× / 16× | MetalFX 4K + CAS + Hybrid RT + `RGBA16F` HDR | **59.97** / 59.88 | 4.06 / 1.07 / **5.12 ms** *(30.7%)* | 3.09 ms | 0.09 ms | 475 MB |

<sub>\* CGL OpenGL 4.1 gameplay reference from [`pipeline/m4max-cap-opt-default-timing-20261123-152750.log`](pipeline/m4max-cap-opt-default-timing-20261123-152750.log) & [`pipeline/m4max-cap-final-windowed-60fps-20261123-153216.log`](pipeline/m4max-cap-final-windowed-60fps-20261123-153216.log). \*\* 2× Retina windowed preset from [`pipeline/metal-retina-windowed-60fps-20261124.log`](pipeline/metal-retina-windowed-60fps-20261124.log).</sub>

### Measured Feature Cost & Stability Takeaways

- **Hybrid Metal Ray-Traced Shadows (`+0.52 ms` GPU at 4K):** Comparing identical 4K UHD runs (`4.37 ms` RT Off vs. `4.89 ms` RT On) shows Hybrid RT adds only `+0.31 ms` scene trace/TLAS + `+0.22 ms` prescale mask composite, with a **100.0%** steady-state BLAS cache hit rate in gameplay.
- **macOS XDR / EDR HDR Output (`+0.23 ms` GPU at 4K):** Switching `CAMetalLayer` from `BGRA8Unorm` SDR (`4.89 ms`) to `RGBA16Float` Extended Linear sRGB (`5.12 ms`) stays locked at `59.97–60.00 fps` with `0.09 ms` publish→commit latency.
- **MetalFX 4K Spatial Upscaling (`+0.91 ms` GPU):** Scaling from `1280×720` (`3.98 ms`) to `3840×2160` 4K (`4.89 ms`) keeps total GPU load at **29.3%–30.7%** of the `16.67 ms` budget (>3.2× GPU headroom on M4 Max).
- **Decoupled Presenter & Soak Reliability:** Across all 6 live Metal matrix runs, `skipped_stale = 0` and `nextDrawable avg = 0.01–0.03 ms`. A 13-minute continuous playtest recorded **46,200 VBlanks**, **4,148,763 GPU draws**, **0 declined shaders**, and **0 late VBlank acks** (`16.7–16.7 ms` steady pacing).

To reproduce the matrix on your own Apple Silicon Mac:
```sh
python3 tools/mac/bench_matrix.py --measure 20
```

## Highlights (Apple Silicon macOS)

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
(`CGameContextMod::Simulate`), runs it through the engine's `ConExecute` path, and tracks
the active package from `Command_ChangeMap`, so the UI follows natural transitions,
checkpoints and warps. The per-frame pad poll drains the same queue, which is what makes a
switch work while the title is paused. Nothing in `game_files` is edited, and every
controller binding stays stock (R3 still toggles night vision).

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
queue drains on the next frame, so mashing the keys does not wedge the title. The loaded
package is reported by the `Command_ChangeMap` hook rather than assumed from the request.

Verified end-to-end in one boot by `tools/mac/test_level_switcher.py`: F4 → F4 → F3, a warp
from the pause menu, a menu selection, and direct `warp:<package>` commands for
`Pa1_PrisonArea`, `I1_Abbott` and `Pa1_Infirmary` all open their `*_Server.XDF` and present
a lit frame, with `game_files/Config_Xbox_1.mpp` unchanged.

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
- [`reports/`](reports/README.md) & [`blog/`](blog/2026-11-20-butcher-bay-on-a-mac/README.md) — Porting diary and deep-dive graphics reports

## License

The embedded `xboxrecomp` toolkit is licensed under the MIT License (see [`xboxrecomp/LICENSE`](xboxrecomp/LICENSE) and [`xboxrecomp/NOTICE`](xboxrecomp/NOTICE)). All game trademarks and assets belong to their respective owners and are excluded from this repository.
