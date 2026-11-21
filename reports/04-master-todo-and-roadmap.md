# Escape from Butcher Bay — Takeover Master TODO & Best Path Forward

> [!IMPORTANT]
> **Status:** Takeover plan ready for review before modifying code or launching builds. No game instance is running, and `/Volumes/nas/projects/escape-from-butcher-bay` is untouched pending your approval.

This plan consolidates every vetted finding from our four research passes ([01-recomp-approach-audit.md](file:///Volumes/nas/projects/escape-from-butcher-bay/reports/01-recomp-approach-audit.md), [02-macos-port-and-peer-recomp-research.md](file:///Volumes/nas/projects/escape-from-butcher-bay/reports/02-macos-port-and-peer-recomp-research.md), [03-steam-deck-port-plan.md](file:///Volumes/nas/projects/escape-from-butcher-bay/reports/03-steam-deck-port-plan.md)), Grok's handover research notes ([external-techniques.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/external-techniques.md), [current-renderer.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/current-renderer.md), [visual-gaps.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/visual-gaps.md)), live M4 Max OpenGL 4.1 probes, and live M4 Max `nv2a_ack_thread` CPU samples ([efbb-sample.txt](file:///tmp/efbb-sample.txt), [efbb-sample2.txt](file:///tmp/efbb-sample2.txt)).

---

## 1. Evidence Check: What `external-techniques.md` & Live M4 Max Data Tell Us

### Where the M4 Max Actually Spends Its Time (`nv2a_ack_thread` Gameplay Samples)

| Bucket (Verified from [efbb-sample.txt](file:///tmp/efbb-sample.txt) `1,271` samples / [efbb-sample2.txt](file:///tmp/efbb-sample2.txt) `645` samples) | Share of `nv2a` Thread | Root Cause in Code |
| --- | ---: | --- |
| **CPU Vertex Programs** (`vx_transform_job` → `vsh_run_decoded` + `fetch_attr`) | **38.1% – 40.5%** | [nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c) transforms `1.49B` vertices on CPU; mean batch is `108` indices so the `>= 1024` worker pool almost never wakes |
| **CPU Clipping & Triangle Setup** (`raster_xf_clipped` + `raster_xf_triangle`) | **10.0% – 10.2%** | Runs on CPU solely because vertices aren't in clip space on the GPU |
| **GPU Resident Draw + RT Copies + Hashing** (`draw_resident`) | **15.4% – 15.7%** | `glDrawArrays` (~5%), `glCopyTexSubImage2D` (`1,184,768` copies = `361.75B` px = `18.1%` of draws, ~4% CPU + GPU overhead), `glTexSubImage2D` seeds (~2.3%), `hash_bytes` (`66.7 GB` total hashed) |
| **CPU Software Raster Fallback** (`xf_rows_parallel` + `sync_software_xf`) | **13.3% – 14.1%** | `288,512` (`4.23%`) `combiners` early-outs in `xf_try_flat_draw` drop back to CPU rasterization |
| **Synchronous `glReadPixels`** (callbacks + `NV2A_FLUSH_DMA_KICK`) | **6.4% – 8.3%** | `nv2a_pb_method_callback_step` (`4.5%–5.2%`) + `NV2A_FLUSH_DMA_KICK` (`1.2%–2.0%`) pull color targets back to CPU RAM (`-[AGXG16XFamilyTexture getBytes]`) |
| **Idle Yield, Occlusion Stalls, Log `fprintf`** | **~4.0%** | `126,124` `glGetQueryObjectuiv` stalls (`0.9%–1.4%`), `cthread_yield` (`2.2%`), `[GPU] draw #` `fprintf` every 200 draws (`0.9%`) |

### Key Takeaways from [external-techniques.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/external-techniques.md), [current-renderer.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/current-renderer.md), and [visual-gaps.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/visual-gaps.md)

1. **xemu Proves One Shared GLSL Generator Works for Both GL 4.0/4.1 and Vulkan:**
   - xemu's `pgraph_glsl_gen_vsh` (`vsh.c` + `vsh-prog.c`, commit `0103939`) translates NV2A Kelvin MAC+ILU programs into `#version 400` for OpenGL and `#version 450` (with `std140` UBOs) for Vulkan from **one code generator**.
   - It does **not** need `GL_ARB_clip_control` on OpenGL: it snaps `oPos.xy` to 1/16 px, undoes the screen-space divide (`oPos.xyz *= oPos.w`), and remaps GL clip Z via `vec4(oPos.x, oPos.y, 2.0 * oPos.z - oPos.w, oPos.w)`.
   - Crucially, Apple's `4.1 Metal - 90.5` driver on this M4 Max **already exposes and passes live probes (`err = 0x0`) for every primitive required**: GLSL 410, `bitfieldExtract` / `glVertexAttribIPointer` (`11:11:10` packed normals), `GL_BGRA` (`D3DCOLOR`), `GL_CLIP_DISTANCE0` + `GL_DEPTH_CLAMP` simultaneously, `GL_ARB_texture_storage`, `GL_ARB_separate_shader_objects`, `GL_NV_texture_barrier`, and **Transform Feedback** (with a complete FBO bound).
2. **Important Correction on `glCopyTexSubImage2D` & Feedback Loops:**
   - [external-techniques.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/external-techniques.md#L105-L125) rightly flags that while ANGLE's Metal test suite says `glCopyTexSubImage2D` breaks a render pass, Apple has no public doc confirming that behavior on `4.1 Metal - 90.5`. Regardless of Metal encoder internals, we *do* have hard numbers proving `1,184,768` full-frame copies (`361.75B` pixels, ~4% CPU + heavy GPU copy work) happen today.
   - xemu skips copies whenever `surface->draw_time == snode->draw_time` (unchanged since last sample) and only blits into a separate texture on dirty self-reads. When `target != draw_target` or `color_mask == 0`, no copy is needed at all.
3. **Zero Measured Gameplay FPS Exists on This M4 Max Yet:**
   - [current-renderer.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/current-renderer.md#L55-L97) confirms the 20:53 run reached `pa1_thedream`, but never enabled `RECOMP_PRESENT_FPS_LOG=1` — so we still have no `[FBWIN]` gameplay FPS baseline on M4 Max. Measuring that first is mandatory.
4. **Major Visual Clue Surfaced by [visual-gaps.md](file:///Volumes/nas/projects/escape-from-butcher-bay/research_notes/Butcher%20Bay%2060fps%20path/visual-gaps.md#L70-L95):**
   - Beyond `ds_read_framebuffer == 0`, missing face culling, and `stage_mode > 5` returning `vec4(0)`, **55.5% of accepted draws (`3,620,814 / 6,527,844`) did not use the generic register combiner** — they fell into hardcoded 1/2/3/4-texture formulas in [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L497-L533) (such as collapsing 2 textures to `vec4(inv * inv)`). Auditing why those draws bypass the generic combiner is a prime suspect for the washed/salmon frames alongside `stage_mode > 5`.

---

## 2. Decision: Best Path Forward

We evaluated three architectural paths:

| Option | Verdict | Why |
| --- | --- | --- |
| **A. Rewrite to Metal or Vulkan *first*** (before GPU VSH / combiner / RT-copy fixes) | **Reject** | Does **0%** to remove the 50% CPU vertex+clip bottleneck, 13.5% CPU combiner fallback, or visual bugs (`stage_mode > 5`, non-generic shaders, culling). Forces debugging a brand-new graphics backend and a brand-new Kelvin shader compiler at the same time with no working baseline. Metal-only also splits macOS from Linux Neo and Steam Deck. |
| **B. Stay on Apple OpenGL 4.1 + Linux GLES 3.1 *permanently*** | **Reject** | Leaves macOS on Apple's deprecated `4.1 Metal` layer without native `[0,1]` depth (`ARB_clip_control`), `vkCmdCopyImage`, compute, or zero-copy swapchain presentation, and creates divergence for Steam Deck (`RADV`) high-res `1280×800` scaling. |
| **C. Two-Stage Portable Path (RECOMMENDED):**<br>1. **Phases 0–5 on current CGL GL 4.1** using **backend-agnostic NV2A GLSL emitters** + Transform Feedback oracle to hit verified **60 FPS & clean visuals** first.<br>2. **Phase 6 Unified Vulkan Backend** (`RADV` / `Honeykrisp` / `MoltenVK` or `KosmicKrisp`) + **Steam Deck `1280×800` UI-scaled port**. | **Choose This** | **Zero throwaway work, fastest time to real 60 FPS, lowest risk.** Just like xemu, the Kelvin VSH translator (`DecIns` → GLSL), dependent texture combiner stages, `draw_time` RT-tracking, culling, and OHCI/APU fixes are 100% portable. GL 4.1 on M4 Max already supports every feature needed to build, verify (via Transform Feedback), and benchmark them in days—then Phase 6 carries the *already-proven* translators cleanly into one Vulkan backend for Mac, Neo, and Steam Deck (with `glslang` + `spirv-cross` already installed on this Mac if a native Metal escape hatch is ever needed). |

```mermaid
flowchart LR
    P0["Phase 0: Clean Build Setup & M4 Max FPS Baseline"]
    P1["Phase 1: Day-1 Crash & Bug Fixes (SIGABRT, FBO 0, YUV/16b, HiDPI)"]
    P2["Phase 2: Portable DecIns->GLSL VSH + Transform Feedback Oracle (-50% CPU)"]
    P3["Phase 3: RT Copy draw_time, Combiner Fallbacks, Readbacks, Queries (-30%+)"]
    P4["Phase 4: Visual Parity (Culling, Non-Generic Audit, stage_mode > 5)"]
    P5["Phase 5: OHCI/XInput HLE, Kill 3 Busy-Spins, ICALL 0x41A0D4 (60 FPS Gate)"]
    P6["Phase 6: Unified Vulkan Backend + Steam Deck 1280x800 Hor+ & Scaled HUD"]

    P0 --> P1 --> P2 --> P3 --> P4 --> P5 --> P6
```

> [!TIP]
> **Why the GPU VSH Emitter Is Safe Under This Plan:** Grok rightly warned that a buggy vertex shader moves every triangle in the level. We eliminate that risk with a **hardware Transform-Feedback verification oracle**: on first compile of each unique Kelvin vertex program, we run a sample of the batch's actual vertices through the generated GLSL shader (`GL_RASTERIZER_DISCARD` + complete FBO bound) and compare `oPos`, colors, fog, and texcoords against `vsh_run_decoded`. Only verified programs run on GPU; any mismatch logs the exact opcode/delta and stays safely on the CPU interpreter.

---

## 3. Master TODO Checklist (Complete Backlog)

### Phase 0 — Takeover Hygiene, Clean Build Path & Honest M4 Max Baseline
- [ ] **0.1 Canonical Build Dir without Drift**: Configure local fast-disk CMake build (`cmake -S /Volumes/nas/projects/escape-from-butcher-bay -B /tmp/efbb-mac-build -G Ninja -DCMAKE_BUILD_TYPE=Release`, built with `--parallel 1` per `AGENTS.md`) and verify `tools/mac/launch` / `tools/mac/make-mac-app.sh` run this binary rather than a stale `/tmp/efbb-build` copy.
- [ ] **0.2 Capture First Real M4 Max Gameplay Baseline**: Run with `RECOMP_PRESENT_FPS_LOG=1` into `pa1_thedream`, save log under a distinct filename (e.g., `logs/m4max-baseline-phase0.log`), and record real `[FBWIN]` guest/SDL FPS + a fresh `sample` profile.
- [ ] **0.3 Add Gated Diagnostic Histograms** (zero overhead when off):
  - `copy_deferred_color_view`: count `target == draw_target` vs `!=`, `color_mask == 0`, and unchanged `draw_time`.
  - `xf_try_flat_draw` `combiners` early-outs: count exact rejection reasons (YUV/16-bit, `CLAMP_TO_BORDER`, multi-cubemap, etc.).
  - `stage_mode` (`0..31`) histogram & generic vs non-generic (`55.5%`) draw-reason breakdown.
  - `sync_color` caller counts (`NV2A_FLUSH_DMA_KICK` vs callback vs scanout vs software fallback).

### Phase 1 — Day-1 Stability, Correctness & Low-Hanging Bug Fixes
- [ ] **1.1 Fix `sdl2-compat` `SIGABRT` Double-Free Crash** ([xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L225)): Stop calling `SDL_NumJoysticks()` / `refresh_controllers_locked()` from OHCI Thread 13; perform joystick enumeration/polling strictly on Thread 0 (`xbox_InputSdlEvent`) and expose a locked/atomic pad state snapshot to OHCI.
- [ ] **1.2 Fix `ds_read_framebuffer == 0`** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2881-L2909)): Create `ds_read_framebuffer` with `glGenFramebuffers(1, ...)` so `1,575+` depth/stencil exports stop failing with `GL_INVALID_OPERATION (0x502)` and corrupting CPU depth/stencil RAM.
- [ ] **1.3 Fix Dead `texture_source_bytes()` Path** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L948-L973)): Add byte-size calculation for YUV (`0x24`/`0x25` XMV FMV) and all 8 16-bit formats (`0x02..0x05`, `0x10..0x11`, `0x1C..0x1D`) so `fast_decode()` executes on GPU instead of dropping to CPU software raster.
- [ ] **1.4 Fix macOS/Deck HiDPI Window Scaling & `hyprctl` Shell-Out** ([host_window.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L71-L116)): Return `1` from `host_px_scale()` on `__APPLE__` and under `SteamDeck=1` / `GAMESCOPE_WAYLAND_DISPLAY` (fixing the `3840×2300` clamped window), and gate Linux `hyprctl` calls behind `HYPRLAND_INSTANCE_SIGNATURE`.
- [ ] **1.5 Fix Apple Startup `usampler2D` Unit-0 Warning** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L412-L470)): Strip unused software depth/stencil samplers and branches under `#ifndef RESIDENT`.
- [ ] **1.6 Silence Hot `[GPU] draw #` `fprintf` Spam**: Gate the every-200-draws `fprintf` behind an env var (recovers ~1% of `nv2a` thread and stops 3.6 MB log bloat).
- [ ] **1.7 Re-measure M4 Max Baseline** after Phase 1 (verify zero `SIGABRT`, zero `GL_INVALID_OPERATION`, zero `usampler2D` warning, clean 4:3 window, reduced CPU fallback count).

### Phase 2 — GPU Vertex Programs (`DecIns` → GLSL + Transform Feedback Oracle)
- [ ] **2.1 Build Shared Backend-Agnostic `DecIns` → GLSL Emitter** (new module `src/nv2a_vsh_glsl.c`, targeting `#version 410 core` with a `vulkan` option flag for `#version 450` reuse in Phase 6):
  - Implement full Kelvin MAC + ILU opcode set matching [nv2a_vsh_interp.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_vsh_interp.c).
  - Emulate paired MAC+ILU concurrency with `_temp_vec`, `_temp_addr`, and `_temp_r12` (incorporating xemu commit `0103939` so same-slot writes don't clobber reads).
  - Match exact interpreter edge semantics: `_ARL = int(floor(src + 0.001))`, `_EXP` 4-component result, `_RCC` via `clampAwayZeroInf` `[2^-64, 2^64]`, `_RCP`, `_RSQ`, `_LOG`, `_LIT`, constant-file `-96..95` → `0..191` mapping in `std140` `vec4 c[192]` UBO.
  - Convert screen-space `oPos` to GL 4.1 clip space: 1/16-px snap, `w` clamp, NDC remap, `oPos.xyz *= oPos.w`, `gl_Position = vec4(oPos.x, oPos.y, 2.0 * oPos.z - oPos.w, oPos.w)`, plus `gl_ClipDistance[0] = oPos.z` with `GL_CLIP_DISTANCE0` + `GL_DEPTH_CLAMP` enabled.
- [ ] **2.2 Implement Direct GPU Vertex Attribute & Stream Submission**:
  - Upload raw guest vertex/index slices via persistent/unsynchronized ring VBO/IBO (`glMapBufferRange(WRITE|UNSYNC|INVAL_RANGE)`), skipping per-vertex `vsh_run_decoded` and CPU triangle clipping (`raster_xf_clipped` / `raster_xf_triangle`).
  - Bind NV2A attribute formats directly on GPU: `glVertexAttribIPointer` + bit-shift/`bitfieldExtract` unpack for `type 6` (`11:11:10` packed normals), `GL_BGRA` normalized for `type 0` (`D3DCOLOR`), float/short/ubyte streams, and inline constant defaults (`glVertexAttrib4fv`) for disabled arrays.
  - Support both programmable (`(xf_mode & 3) == 2`) and fixed-function batches cleanly.
- [ ] **2.3 Implement Transform-Feedback Verification Oracle**:
  - On first use of each cached vertex shader hash, execute a sample of live batch vertices with `GL_RASTERIZER_DISCARD` + `glBeginTransformFeedback(GL_POINTS)` (**with a complete FBO bound**) and compare every output varying (`oPos`, `oD0/oD1`, `oT0..oT3`, `oFog`, `oPts`) against `vsh_run_decoded`.
  - Mark program `VERIFIED` only on full match; on any mismatch, log hash + offending delta and fall back transparently to CPU `vsh_run_decoded`.
- [ ] **2.4 Benchmark & Verify Phase 2 on M4 Max**: Record `[FBWIN]` gameplay FPS, shader verification pass rate (`verified / total`), and fresh `sample` profile confirming ~50% CPU vertex+clip slice drops off `nv2a_ack_thread`.

### Phase 3 — Eliminate Remaining GPU/CPU Pipeline Bottlenecks
- [ ] **3.1 Eliminate Redundant Deferred Color RT Copies (`1,184,768` copies / `361.75B` px)**:
  - Add monotonic `draw_time` tracking per resident render target (xemu pattern).
  - Bind `target->tex` directly (zero copy) whenever `target != draw_target` or `color_mask == 0`.
  - For true self-sampling (`target == draw_target` with color writes): skip copy whenever `draw_time` has not advanced; when dirty, test `glTextureBarrierNV()` (inter-draw barrier) vs xemu-style FBO-blit/dirty-rect snapshot and pick the fastest visually clean path.
- [ ] **3.2 Move Remaining Combiner Fallbacks (`288,512` batches = `13.5%` CPU raster) to GPU**:
  - Act on Phase 0's rejection histogram: add `GL_CLAMP_TO_BORDER` + `GL_TEXTURE_BORDER_COLOR`, per-stage cubemap sampler bindings, and any remaining texture format gaps so `xf_rows_parallel` drops to ~0%.
- [ ] **3.3 Kill Unnecessary Synchronous `glReadPixels` (`~7–8%` of `nv2a` thread)**:
  - Stop unconditional color sync on `NV2A_FLUSH_DMA_KICK` ([xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1620)) and audit `nv2a_pb_method_callback_step` (`5.2%` of thread) so GPU color targets stay GPU-resident until actual CPU readback or scanout.
- [ ] **3.4 Coalesce Occlusion Queries (`126,124` `glGetQueryObjectuiv` stalls)**:
  - Keep one active `GL_SAMPLES_PASSED` query per `CLEAR_REPORT_VALUE`..`GET_REPORT` window instead of per-draw query start/end (prevents 256-slot overflows and synchronous stalls).
- [ ] **3.5 Replace `66.7 GB` CPU Texture Hashing**:
  - Replace full-surface per-draw `hash_bytes` with dirty-page write tracking (or guest-write/DMA invalidation flags) with fast coarse hashing fallback.
- [ ] **3.6 Eliminate Present-Path `glReadPixels → memcpy → SDL_UpdateTexture`**:
  - Short-term Mac option: direct GPU presentation (IOSurface/CGL blit or GL window swapchain) to remove per-frame `640×480` readback + SDL Metal re-upload; or keep deferred to Phase 6 Vulkan swapchain if present overhead is already negligible at 60 FPS.
- [ ] **3.7 Benchmark Phase 3 on M4 Max**: Record `[FBWIN]` FPS in `pa1_thedream` and cell blocks; log verified measurements in [LOG.md](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/LOG.md) (never publish/push).

### Phase 4 — Visual Correctness & Fidelity (Streaks, Holes, Salmon Wash, Shadows)
- [ ] **4.1 Hardware Face Culling & Winding**: Wire `GL_CULL_FACE` / `glCullFace` / `glFrontFace` from NV2A state and verify `RECOMP_STRIP_ALT_WINDING` (required for two-pass stencil shadow volumes + halves fragment overdraw).
- [ ] **4.2 Audit the `55.5%` Non-Generic Combiner Path** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L497-L533)): Inspect why `3.62M / 6.53M` draws use hardcoded 1/2/3/4-texture shaders (including `vec4(inv * inv)`) instead of the generated register combiner, and route them through accurate combiner generation.
- [ ] **4.3 Implement NV2A Dependent & Dot-Product Texture Stages (`stage_mode > 5`)**:
  - Wire `0x1E74` (`SET_DOT_RGBMAPPING`) and `0x1E78` (`SET_SHADER_OTHER_STAGE_INPUT`) and implement the exact `stage_mode > 5` modes Riddick uses (`DOT_PRODUCT`, `DOT_ST`, `DOT_STR_3D`, `DOT_STR_CUBE`, `DOT_REFLECT_*`, `DEPENDENT_AR/GB`, `BUMPENVMAP`) based on Phase 0's histogram.
- [ ] **4.4 Verify Depth/Clip/AA Edge States**: Audit `0x0290` (`SET_CONTROL0` `Z_PERSPECTIVE_ENABLE` / stencil write), `0x0398`/`0x0394` (`SET_CLIP_MIN`/`MAX`), and `xbox_FramebufferWindowSetAA` (`2×` height AA surface handling in [fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L100-L102)).
- [ ] **4.5 Side-by-Side Reference Frame Check**: Compare intro ship shot, `pa1_thedream`, and arrival interior screenshots against retail Xbox / xemu captures to verify accurate colors, lighting, shadows, and clean geometry.

### Phase 5 — Runtime Stability, Power Discipline & 60 FPS Acceptance Gate
- [ ] **5.1 Eliminate 1-in-3 OHCI USB Hang** (`sub_004ED180` / MIE off): Implement clean XPP HLE overrides (`XInputOpen`, `XInputGetState`, `XInputSetState`, `XGetDevices`) in [recomp_manual.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_manual.c) (retiring fragile OHCI ED/TD polling, matching peer recomps), or synchronize `ohci_walk_eds` if keeping OHCI fallback.
- [ ] **5.2 Eliminate All 3 CPU Busy-Spin Loops** (essential for Mac thermals and mandatory for Steam Deck's 15W APU budget):
  - `mcpx_apu_frame_thread`: replace `SwitchToThread()` 74%-core spin with condvar/timed audio callback pacing (also fixing `[SDL2] underrun x2466`).
  - Guest `sub_004B6210`: block on `nv2a_ack_thread` condvar while waiting on pushbuffer `PUT/GET` instead of spinning 95% of a core.
  - `nv2a_ack_thread`: sleep on doorbell condvar when idle instead of `Sleep(0)` / `cthread_yield`.
- [ ] **5.3 Investigate Hot Unresolved ICALL `0x0041A0D4`**: Profile and resolve the `2,048+` unresolved indirect-call hits observed in `perf-gp9`.
- [ ] **5.4 Pass [Playability.md](file:///Volumes/nas/projects/escape-from-butcher-bay/Playability.md) Gate on M4 Max**: Sustained `>= 59.5 FPS` across 30 consecutive gameplay samples in `pa1_thedream` and cell blocks, zero crashes across 5 consecutive cold boots, clean audio, responsive gamepad + keyboard/mouse.

### Phase 6 — Unified Vulkan Backend + Steam Deck (`1280×800`, Resized UI/HUD) Port
- [ ] **6.1 Unified Vulkan Renderer (`src/nv2a_vk.c` + `volk` + `VMA`)**:
  - Reuse the Phase 2–4 `DecIns` → GLSL (`#version 450`) and register-combiner generators compiled to SPIR-V (`glslang` already installed; `spirv-cross` ready for optional Metal backend if ever needed).
  - Target **Steam Deck (`RADV`)**, **Linux Neo (`Honeykrisp`)**, and **macOS (`KosmicKrisp` / `MoltenVK`)** with native `[0,1]` clip depth, `vkCmdCopyImage`, zero-copy swapchain presentation (`FIFO`/`MAILBOX`), and internal resolution scaling (`1×`, `2×`, native `1280×800`).
- [ ] **6.2 Steam Deck `x86_64` Runtime Readiness**:
  - Audit and unit-test [mmio_decode_x86_64.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/mmio_decode_x86_64.h) + `x86_64` `SIGSEGV` MMIO handler against all NV2A/APU/OHCI access patterns Riddick emits.
  - Verify `CLOCK_MONOTONIC` suspend/resume delta clamping (Steam Deck sleep/wake), PipeWire audio, Steam Input + rumble (`XInputSetState`), and `XDG_DATA_HOME` save directory (`~/.local/share/ButcherBayRecomp/`).
- [ ] **6.3 Steam Deck `1280×800` (16:10) Widescreen & UI/HUD Resizing**:
  - *Tier 1*: Native `1280×800` internal render target with crisp 4:3 pillarbox + `host_px_scale() == 1` under Gamescope.
  - *Tier 2*: Hor+ `16:10` 3D projection scaling (`1.2×` horizontal FOV) while keeping 2D ortho HUD/menus/FMVs unstretched.
  - *Tier 3*: Scaled legible HUD fonts/prompts (`1.15×–1.35×` for 7"/7.4" Deck screen), corner-anchored HUD widgets inside `1280×800` safe zones, and a gamepad-navigable Quick Settings overlay (`aspect`, `HUD scale`, `res scale`, `40/45/60` FPS cap, `rumble`).
- [ ] **6.4 Steam Deck Packaging**: Build portable tarball / `.AppImage` inside **Steam Linux Runtime 3.0 (`sniper`)** for clean SteamOS Game Mode launch + controller layout profile.

---

## 4. Open Questions Before Starting Phase 0 & Phase 1

1. **Approve the Two-Stage Path (Option C)?** Start immediately with **Phase 0 (Baseline + Diagnostics) → Phase 1 (Day-1 Stability/Bug Fixes) → Phase 2 (Portable `DecIns`→GLSL VSH + Transform Feedback Oracle)** on the existing Mac CGL GL 4.1 path before building Phase 6's unified Vulkan backend?
2. **Save a copy of this roadmap into `reports/04-master-todo-and-roadmap.md`** (alongside Reports 01–03) once we begin?
3. **Phase 5 OHCI vs XInput HLE preference**: When we reach Phase 5, would you prefer we replace OHCI polling with direct XPP `XInput*` HLE overrides in [recomp_manual.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_manual.c) (cleanest & fastest fix for the 1-in-3 USB hang + Steam Input rumble), or fix the OHCI ED/TD race in-place?
