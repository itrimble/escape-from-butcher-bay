# Pass 2 Audit: Native macOS Port & How Other Xbox-to-Mac Recomps Handle Our Issues

> [!NOTE]
> **Audit constraints:** Strictly read-only inspection of `/Volumes/nas/projects/escape-from-butcher-bay` (no workspace files modified, no builds run, no active Grok session disturbed), supplemented by read-only empirical queries against this Mac's `OpenGL.framework` (`Apple M4 Max`, OpenGL `4.1 Metal - 90.5`), the 20:14 crash report, and primary research on active Original Xbox / console-to-macOS recompilation projects and `xemu`.

---

## 1. Executive Verdict on the New Mac Work

Grok made genuine, honest progress since Pass 1: the project now compiles and links a native Mach-O `arm64` binary ([EscapeFromButcherBay.macos](file:///Volumes/nas/projects/escape-from-butcher-bay/build/EscapeFromButcherBay.macos)), initializes an Apple M4 Max CGL OpenGL 4.1 Core context, boots to entry `0x0041FB8A`, and presents the Universal logo video at ~59 guest / ~58 presented FPS ([LOG.md](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/LOG.md#L25-L39)).

However, forensic inspection of the new code, live M4 Max OpenGL 4.1 tests, and the 20:14 macOS crash report (`EscapeFromButcherBay-2026-11-20-201438.ips`) uncovered **six concrete, verified bugs** — including the exact root causes of **all three** issues Grok logged from the first Mac boot, plus **two silent bugs affecting both Linux and Mac** (one of which means the "59 FPS Universal logo" was actually brute-forced on 4+ CPU software rasterizer threads rather than the GPU, and another that has been silently corrupting depth/stencil exports on every declined draw).

Meanwhile, comparing this codebase against other real Xbox-to-Mac static recomps (**`DirectXbox-Recomp`**, **`gladius-recomp`**, **`DefJamFFNY-recomp`**, **`kungfuchaos-recomp`**, **`xboxrecomp-conker`**, **`ReXGlue`**, **`RT64`**, and **`xemu-macos`**) reveals a clear pattern:
- **Grok is right** to keep NV2A pushbuffer execution for Riddick (at least for graphics) and right to build the vertex-program translator from the proven `DecIns` interpreter rather than the broken Win32 `d3d8_vsh.c`.
- **Staying on macOS OpenGL 4.1 is fine as a short-term bring-up bridge, but a dead end for 60 FPS gameplay + GPU vertex programs.** Almost every active Xbox-to-Mac static recomp and modern `xemu-macos` has moved off OpenGL 4.1 onto **Vulkan (via MoltenVK or Mesa KosmicKrisp on macOS)** or **native Metal**, and avoids offscreen `glReadPixels` presentation and OHCI USB emulation wherever possible.

---

## 2. Vetted Audit of Grok's New macOS Changes

### 2.1 What Is Being Done Correctly

1. **Pragmatic CGL OpenGL 4.1 Core bring-up — and every shader compiles cleanly on M4 Max**
   - [CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L94-L116) compiles the same [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c) on both Linux (`egl` + `epoxy`) and macOS (`epoxy` + `-framework OpenGL`), and [main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L186-L191) bakes the 4 resident GPU env flags (`RECOMP_NV2A_GL`, `DEFER_COLOR`, `DEFER_VISIBILITY`, `FIXED_DEPTH`) as overridable macOS defaults.
   - **Empirically verified on this M4 Max (`Apple M4 Max`, `4.1 Metal - 90.5`, GLSL `4.10`)**:
     - All 6 macOS `#version 410 core` shader programs (`prog0`, `prog2_fixed`, `prog3_resident`, `prog3_generic`, `depth_import`, `depth_export`) compile and link with `link_ok=1`.
     - Contrary to outdated Intel-era macOS lore, Apple Silicon's OpenGL `4.1 Metal - 90.5` **does** expose `GL_ARB_texture_storage` (`glTexStorage2D` succeeds with `GL_NO_ERROR` for both `GL_RGBA8` and `GL_DEPTH24_STENCIL8`), `GL_EXT_texture_compression_s3tc`, `GL_ARB_texture_swizzle`, `GL_ARB_sampler_objects`, `GL_DEPTH_CLAMP` (core), `GL_SAMPLES_PASSED` (core), `glReadPixels(GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8)` (returns exact `0x7fffffab`), `glMapBufferRange(WRITE|UNSYNC|INVALIDATE_RANGE)`, and even `GL_NV_texture_barrier`.
     - Confirmed `GL_ARB_clip_control` / `GL_EXT_clip_control` is **absent** (`False`).
2. **Hardware `GL_SAMPLES_PASSED` on macOS removes a Linux CPU-fallback pathology**
   - On Linux GLES 3.1, [draw_resident](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3251-L3254) had to reject alpha-tested and combiner clip-stage (`stage_mode == 5`) draws to the CPU rasterizer whenever `zpass_enable` was on (because GLES 3.1 used `layout(early_fragment_tests)` + `atomicCounterIncrement`).
   - On macOS ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3246-L3250)), hardware `GL_SAMPLES_PASSED` counts post-discard fragments natively, keeping alpha-test and clip-stage draws on the GPU.
3. **Strong macOS ARM64 low-level runtime foundations already in `xboxrecomp`**
   - `mach_vm_map(..., VM_FLAGS_FIXED)` in [win32_compat.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/win32_compat.c#L1535-L1562) cleanly implements non-replacing fixed mappings on Darwin (which lacks `MAP_FIXED_NOREPLACE`).
   - [mmio_decode_a64.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/mmio_decode_a64.h#L31-L45) handles Darwin `SIGBUS` + `uc_mcontext->__ss` for AArch64 MMIO traps (APU/AC'97/OHCI).
   - [fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L252-L262) propagates main-thread `qos_class_t` onto the guest pthread so macOS does not exile lifted guest code to efficiency cores.
4. **Correctly declining `d3d8_vsh.c` in favor of `nv2a_vsh_interp.c`'s `DecIns`**
   - Inspection of [d3d8_vsh.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/d3d/d3d8_vsh.c#L120-L198) confirms Grok's note in [post.md](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/post.md#L86): `d3d8_vsh.c` targets Win32 `D3DCompile`/D3D11 and has mismatched register-type encodings (`0=temp, 1=input, 2=const` at lines 265–283) and bitfield offsets compared to the working [nv2a_vsh_interp.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_vsh_interp.c#L272-L343).

---

### 2.2 Six Vetted Bugs & Traps Found in the Current Port

> [!CAUTION]
> Bugs #1, #2, and #3 are **live correctness/crash bugs** verified directly from the 20:14 crash dump and live M4 Max OpenGL tests. Bugs #2 and #3 also affect the Linux build.

#### Bug 1 — Exact Root Cause of the 20:14 macOS `SIGABRT` Crash (`sdl2-compat` Joystick Race)
From `/Users/ian/Library/Logs/DiagnosticReports/EscapeFromButcherBay-2026-11-20-201438.ips`:
- **Thread 0 (Main / Window thread)** aborted inside `libsystem_malloc` (`POINTER_BEING_FREED_WAS_NOT_ALLOCATED`):
  `xbox_HostWindowMain` → `SDL_WaitEventTimeout_REAL` → `Event3to2` → `SDL_NumJoysticks_REAL` → `abort()`
- **Thread 13 (OHCI USB thread)** was simultaneously inside the **exact same function**:
  `ohci_thread` → `ohci_walk_eds` → `usb_gamepad_report` → `xbox_InputGetState` → `refresh_controllers_locked` ([xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L225)) → `SDL_NumJoysticks_REAL` → `libSDL3.0.dylib:SDL_GetJoysticks_REAL`.
- **Why:** Homebrew links `sdl2-compat` (`2.32.74`) over `libSDL3.0.dylib`. In `sdl2-compat`, `SDL_NumJoysticks_REAL()` frees and replaces a global joystick array without a lock. Although [xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L184-L199) skips `SDL_GameControllerUpdate()` when `xbox_InputSetMainPump(1)` is active, [controller_for_port_locked](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L249-L256) **still calls `refresh_controllers_locked()` → `SDL_NumJoysticks()` on every OHCI poll whenever no gamepad is attached**, racing directly with `Event3to2` on Thread 0 and causing a heap double-free.
- **Fix:** Never call `SDL_NumJoysticks()` / `SDL_GameControllerOpen()` / `SDL_GameControllerClose()` off the main thread when `g_main_pump` is set; handle controller attach/detach in `xbox_InputSdlEvent` on Thread 0 and snapshot pad state under a mutex (or atomics) for the OHCI thread.

#### Bug 2 — Silent Depth/Stencil Export Corruption on Both Linux and Mac (`ds_read_framebuffer == 0`)
- [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2881) declares `static GLuint ds_read_framebuffer;`, and [export_depth_target](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2909-L2926) binds it and attaches `dt->tex` to read back depth/stencil into CPU RAM — **but `glGenFramebuffers(1, &ds_read_framebuffer)` is never called anywhere in `src/nv2a_gl.c`**.
- **Empirically verified on M4 Max:** `glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, ...)` on FBO `0` fails with **`GL_INVALID_OPERATION` (`0x502`)**.
- **Impact:** Every single one of the `1,888` depth exports in `perf-gp9` silently failed (`export_depth_target` never checks `glGetError()`), leaving `ds_transfer` holding zeroes/stale bytes, overwriting CPU `dt->zbuf` and `dt->stencil` with garbage before CPU-rasterized draws, and then uploading that corrupted depth/stencil right back to the GPU (`seeds=1894`) on the next resident draw.

#### Bug 3 — The "59 FPS Universal Logo on Mac" Actually Ran on CPU Software Raster Workers (Dead YUV & 16-bit Decoders)
- In the 20:14 Mac crash report during `Videos/universal_ntsc.xmv`, **Thread 5** (`nv2a_ack_thread`) was inside `draw_primitive → xf_queue_flush → xf_rows_parallel`, and **four software rasterizer worker threads (T23, T24, T27, T31)** were actively running `rc_stage_fetch → rc_texel → rc_tent → sample_tex` on the CPU despite `RECOMP_NV2A_GL=1`.
- **Root cause:** [texture_source_bytes](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L948-L973) returns `0` for `0x24`/`0x25` (YUY2/UYVY FMV video) and all eight 16-bit formats (`0x02..0x05`, `0x10..0x11`, `0x1C..0x1D`). Then [upload_source_texture](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L1977-L1979) checks `if (!bytes ...) return 0;` *before* reaching [fast_decode](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L1836-L1874).
- **Impact:** Both `lut16_for()` and `yuv_to_argb()` in `src/nv2a_gl.c` are **unreachable dead code**, forcing every XMV cutscene frame and every 16-bit texture batch onto the CPU rasterizer.

#### Bug 4 — Root Cause of the Apple Driver Warning (`usampler2D` Type Mismatch)
- [LOG.md](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/LOG.md#L37) notes Apple's driver warning about an unloadable unsigned-integer sampler.
- [fragment_source](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L413) unconditionally declares `uniform highp usampler2D stencil_values;` and references `texelFetch(stencil_values, ...)` at line 469 even under `#define RESIDENT` (where hardware stencil is used and unit 8 still has default texture `0`, a non-integer texture, bound). Stripping the software depth/stencil `if`-blocks and samplers under `#ifndef RESIDENT` fixes both the driver warning and unnecessary validation/branching on every fragment.

#### Bug 5 — Exact Math Behind the `3840×2300` Window & Black Strip
- [host_window.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L71-L84) (`host_px_scale()`) multiplies [settings.ini](file:///Volumes/nas/projects/escape-from-butcher-bay/settings.ini) (`960×720`) by `2` on macOS, requesting `1920×1440` **logical points** from Cocoa (unlike Linux Wayland SDL2, Cocoa already expects logical points).
- macOS clamps the oversized window height to the panel's usable logical height (`1150` pt), keeping width at `1920` pt. With `SDL_WINDOW_ALLOW_HIGHDPI` (2× Retina), `1920×1150` pt becomes **`3840×2300` pixels** (1.67:1), causing the black strip next to the 4:3 `SDL_RenderSetLogicalSize(640, 480)` image in [mac-universal-logo.jpg](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/assets/mac-universal-logo.jpg). Fix: `#ifdef __APPLE__ return 1; #endif` in `host_px_scale()`.

#### Bug 6 — Visibility Query Storm & 256-Slot Forced Stalls in the New macOS Path
- [draw_resident](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3354-L3415) begins and ends a **new** `GL_SAMPLES_PASSED` query on **every draw call** when `zpass_enable` is set (100% of draws in `perf-gp9` gameplay!), and synchronously stalls all 256 queries via `glGetQueryObjectuiv(..., GL_QUERY_RESULT)` ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2415-L2426)) every 256 draws.
- In `perf-gp9/run.log`, across 9,216 consecutive gameplay visibility batches (`504832` → `514048`), `maps` rose by `46` — meaning **`36 / 46` (~78%) of all GPU pipeline stalls** were forced solely by the 256-slot limit, *not* by the game emitting `NV097_GET_REPORT`.
- OpenGL 4.1 allows a **single** `GL_SAMPLES_PASSED` query to remain open across consecutive counting draws (closing only on `CLEAR_REPORT_VALUE`, `GET_REPORT`, or `!zpass_enable`), eliminating both the per-draw visibility-buffer churn on Apple Silicon TBDR and the 256-slot forced mid-frame stalls.

---

## 3. Research: How Other Xbox-to-Mac Recomps & `xemu` Solve Our Exact Issues

### 3.1 Landscape of Vetted Peer Projects

| Project | Scope | macOS Graphics Stack | Input & Audio | Key Architectural Contrast vs. Butcher Bay |
|---|---|---|---|---|
| **`sp00nznet/xboxrecomp`** (v0.17.0 — our toolkit) + ports (*Burnout 3 / Takedawn*, *Kung Fu Chaos*, *Conker*) | OG Xbox static recomp | Win: D3D11 (`d3d8_d3d11`); POSIX: OpenGL (`d3d8_gl`) or pushbuffer (`nv2a_pb_exec`). Community ports like `xboxrecomp-conker` target Vulkan / Metal. | Mix: D3D8/XInput/DSound HLE where symbols match; OHCI + MCPX APU fallback for raw-hardware/LTCG titles. | Upstream v0.17.0 has no GPU pushbuffer backend of its own — Grok wrote `src/nv2a_gl.c` locally for Riddick. |
| **`phobos665/DirectXbox-Recomp`** & **`gladius-recomp`** (*Gladius*, *Forza Motorsport*, *TimeSplitters 2*, *Max Payne*) | OG Xbox static recomp (macOS ARM64 `.app` builds) | **Vulkan via MoltenVK** on macOS (D3D11 on Windows); HLSL shader generators compiled to DXBC / SPIR-V via DXC. | **XAPI/XInput HLE** + **DirectSound HLE** (no OHCI, no MCPX APU MMIO traps). | Intercepts statically linked D3D8 at the C API boundary rather than executing raw NV2A pushbuffers. |
| **`vyanhursky/DefJamFFNY-recomp`** (*Def Jam: Fight for NY*) | OG Xbox static recomp (Win/macOS/Linux) | **Vulkan via MoltenVK** on macOS (shared renderer across Linux/macOS; D3D11 on Windows), SPIR-V/DXC pipeline with precompilation. | **SDL3** audio/CoreAudio + SDL gamepad HLE. | Same Vulkan+MoltenVK pattern so macOS shares 100% of renderer fixes without maintaining a separate OpenGL 4.1 path. |
| **`ReXGlue`** (*ForzaRecomp*, *pinyon-shift*) & **`UnleashedRecomp`** (macOS ports) | Xbox 360 static recomp on Apple Silicon | **Vulkan via MoltenVK** (`ReXGPU-Xenos` / `plume`) presenting directly to a `CAMetalLayer` via SDL Cocoa. | SDL gamepad + native host audio. | Proves direct `CAMetalLayer` presentation + Mach-O symbol overrides (`musttail` weak thunks) on Apple Silicon. |
| **`N64Recomp` + `RT64`** (*Zelda 64*, *GoldenEye*, *MK64*) | N64 static recomp on macOS 13+ | **Native Metal** (Argument Buffers Tier 2, direct `CAMetalLayer`, ubershaders / precompiled PSOs). | Native host audio/input. | Gold standard for zero-translation-overhead macOS Apple Silicon performance when maintaining a dedicated Metal backend is viable. |
| **`xemu` & `MichaelJSr/xemu-macos`** | OG Xbox hardware-level NV2A emulator | Moving off deprecated OpenGL 4.1 onto **Vulkan** via runtime-loaded (`volk`) **MoltenVK** or LunarG's Mesa **KosmicKrisp** (`libvulkan_kosmickrisp.dylib`, Vulkan 1.4 on Metal 4). | Full hardware emulation (OHCI/APU) for universal compatibility. | **Closest direct technical match to Riddick's NV2A pushbuffer path** (same NV2A VSH, register combiners, dependent texture stages, `SurfaceBinding`, `ZPASS`, and Riddick-specific Issue #2041). |

---

### 3.2 Issue-by-Issue Comparison: How They Solve What We Hit

#### 1. Raw NV2A Pushbuffers vs. D3D8 API-Boundary HLE
- **How `DirectXbox-Recomp` / `gladius-recomp` / `DefJamFFNY-recomp` avoid our pain:** They match XDK D3D8 function signatures inside the XBE and intercept at the D3D8 C API boundary (`DrawIndexedVertices`, `SetRenderState`, `Present`). That gives them clean vertex buffers, explicit `Present()` boundaries, and no pushbuffer ring wrapping or self-modifying 1×1 `NV09F` return jumps.
- **Why Butcher Bay can't trivially copy that for graphics:** Riddick links XDK 1.0.5849 D3D (`[6] D3D VA=0x004B4820`, 75.6 KB) and Starbreeze builds directly on pushbuffer mechanics (packing its 16-slot present callback into clear method `0x1D8C`, patching external pushbuffer jumps with `NV09F SRCCOPY` blits). **Grok's choice to stay at the NV2A pushbuffer layer for graphics is technically justified** — it is the same layer `xemu` works at, and Riddick already boots into gameplay on it.
- **Opportunity missed by all-or-nothing thinking:** Even when graphics stay at the NV2A pushbuffer layer, **input (`XInput`) and audio (`DirectSound`) do not have to**. Other Xbox recomps HLE `XInputGetState` / `DirectSound` independently of graphics.

#### 2. macOS Graphics API: OpenGL 4.1 vs. Vulkan (MoltenVK / KosmicKrisp) vs. Native Metal
- **Why peer projects abandoned macOS OpenGL 4.1:**
  - **No `GL_ARB_clip_control` (verified `False` on this M4 Max):** Right now `src/nv2a_gl.c` transforms vertices on the CPU and passes post-divide `position.z` with `w = 1.0`, so mapping `[0, 1]` to `[-1, 1]` via `2z - 1` works *temporarily*. **The moment Grok moves NV2A vertex programs onto the GPU** (letting the GPU perform homogeneous clipping on `(x, y, z, w)`), the lack of `GL_ARB_clip_control` forces `z_clip` remapping (`2*z - w`) which degrades depth precision near `z = 0` / `z = w` and mismatches NV2A's `[0, w]` clip volume. Notably, *Escape from Butcher Bay* is a known depth-precision stress test in `xemu` (**Issue #2041**: flickering blood decals/walls from slope-scaled polygon offset & depth precision).
  - **Apple GL 4.1 geometry-shader cliff:** When `xemu` added geometry shaders for accurate NV2A depth/primitive handling, Apple Silicon OpenGL 4.1 performance collapsed (*Halo* dropped from ~60 FPS to ~7 FPS on M-series Macs), accelerating `xemu-macos`'s shift to **Vulkan via MoltenVK and Mesa KosmicKrisp**.
  - **No compute / image load-store / SSBOs / explicit render-pass barriers:** Forces awkward workarounds (dropping `IMAGE_WRITES`, using separate CGL + SDL Metal contexts that require `glReadPixels` to present).
- **The unique architectural advantage of Vulkan (MoltenVK / KosmicKrisp) for *this* exact project:**
  - Ian is actively developing on **two Apple Silicon machines**: this **macOS M4 Max** and an **Asahi Linux MacBook Neo (A18 Pro with Mesa Honeykrisp Vulkan)**.
  - A **single Vulkan backend** runs natively on Honeykrisp on the Neo **and** via **MoltenVK** or LunarG's Vulkan 1.4 **KosmicKrisp** driver on this macOS M4 Max (using `volk` runtime loading, just like `xemu-macos`), with native `[0, 1]` depth clip space, native `vkCmdBeginQuery`, native UBOs/SSBOs/compute, and native `CAMetalLayer` / Wayland swapchain presentation — eliminating the Linux-GLES-3.1 vs. macOS-GL-4.1 `#ifdef __APPLE__` split completely.

#### 3. Frame Presentation (`glReadPixels` → `memcpy` → `SDL_UpdateTexture` vs. Direct GPU Present)
- **What we do now:** [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1620) flushes color via `glReadPixels` on every DMA kick (`3,097` flushes in `perf-gp9`), and presentation does another `glReadPixels` (`3,646` flushes) → CPU `memcpy` in [fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L151) → `SDL_UpdateTexture` back to SDL's separate Metal renderer!
- **How `ReXGlue`, `DirectXbox-Recomp`, `DefJamFFNY-recomp`, `RT64`, and `xemu` do it:** Zero CPU readback on present. The GPU backend owns the window swapchain (`CAMetalLayer` via SDL Cocoa on macOS) and blits/presents the resident color target matching `PCRTC_START` directly on the GPU. That also unlocks crisp internal resolution scaling (2×/4×) without ever enlarging guest RAM.
- **Even if staying on OpenGL briefly:** Dropping the unconditional `NV2A_FLUSH_DMA_KICK` color sync at [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1620) (only syncing on actual CPU/texture/present reads) and sharing an OpenGL window context (or `IOSurface` bridge on macOS) cuts thousands of GPU pipeline stalls immediately.

#### 4. GPU Vertex Program Translation (Our #1 Gameplay Bottleneck: 45% of `nv2a` Thread)
- **How `xemu` (`hw/xbox/nv2a/pgraph/glsl/vsh.c`) and `DirectXbox-Recomp` do it:**
  - Emit GPU shader code directly from decoded NV2A 128-bit microcode (Grok's plan to emit from `DecIns` in [nv2a_vsh_interp.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_vsh_interp.c) is the right approach), upload the 192 `vec4` constants via a UBO, upload raw guest vertex/index slices directly to a streaming GPU ring buffer, and cache compiled programs by microcode hash.
  - **Key `xemu` lessons to bake in from day 1:**
    1. **Paired MAC+ILU semantics:** Read all 3 source operands into temporaries *before* writing either MAC or ILU destination in the same instruction slot.
    2. **NV2A math quirks:** Preserve `RCC` clamping (`[5.42101e-20, 1.884467e19]`), `ARL` (`int(floor(a.x + 0.001))` clamped to `[0, 191]`), `oD0`/`oD1` `[0, 1]` clamping, and `NaNToOne`/inf-safe fog handling (`vsh.c` specifically needed these on macOS drivers).
    3. **Viewport-transform reversal into clip space:** Because NV2A vertex shaders often output post-viewport-scaled `oPos` (`oPos.xyz * vp_scale + vp_offset` or pre-divided), `xemu` converts `oPos` back into host clip space using the NV2A viewport scale/offset and `clipRange` uniforms so hardware clipping, perspective-correct interpolation, and `GL_DEPTH_CLAMP` work properly.
    4. **Face culling & triangle strip winding:** Remember from Pass 1 that neither `nv2a_pb_exec.c` nor `src/nv2a_gl.c` currently enables `glEnable(GL_CULL_FACE)` / `glCullFace` / `glFrontFace` — fixing this alongside GPU VSH halves shadow-volume/geometry overdraw and fixes two-pass stencil shadow volumes.

#### 5. Dependent Texture Shader Stages (`0x1E74` `SET_DOT_RGBMAPPING`, `0x1E78` `SET_SHADER_OTHER_STAGE_INPUT`)
- **How `xemu` (`hw/xbox/nv2a/pgraph/glsl/psh.c`) handles it:** Translates all 18 `PS_TEXTUREMODES` (including `DOT_PRODUCT`, `DOT_ST`, `DOT_STR_3D`, `DOT_STR_CUBE`, `DOT_REFLECT_SPECULAR`, `DEPENDENT_AR`/`GB`, `BUMPENVMAP`) using `other_stage_input` (`0x1E78`) and the 3-bit signed/unsigned range converters from `0x1E74` (`dotmap_minus1_to_1_d3d`, etc.).
- **Why this matters specifically for Butcher Bay:** In `perf-gp9/run.log`, `0x1E78` (53,340 calls) and `0x1E74` (53,339 calls, `last=0x00000111` = `MINUS1_TO_1_D3D` on stages 1–3) are the #2/#3 unhandled methods, and [generate_combiner](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2595-L2597) currently emits `rT = vec4(0.0)` for all `stage_mode > 5`. Implementing these ~6 dot-product modes in `generate_combiner()` (straight from `xemu`'s `psh.c` math) is likely the single biggest visual correctness win for Riddick's normal-mapped lighting.

#### 6. Render Target Sampled as Texture (~358 Copies/Frame)
- **What we do now:** [copy_deferred_color_view](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L1457-L1614) allocates a snapshot ring texture and executes a full `glCopyTexSubImage2D` (`93,440` copies / `27 billion` pixels in `perf-gp9`) whenever a dirty `ColorTarget` is sampled — **even when that `ColorTarget` is NOT the currently bound draw target**.
- **How `xemu` (`pgraph/gl/surface.c`, `pgraph/vk/surface.c`) handles it:** Tracks `SurfaceBinding`s by physical address/pitch. When a rendered surface is sampled while a *different* target is bound for drawing, it binds the resident GPU texture **directly with zero copy** (just a layout/memory barrier in Vulkan, nothing extra in OpenGL). A copy (or `glTextureBarrierNV()`, which we verified is live on this M4 Max's OpenGL 4.1 driver!) is only needed on a true **self-sampling** feedback loop where `target == bound_target`.

#### 7. Texture Cache Invalidation (5 GB CPU Hashing vs. Dirty Page Tracking)
- **What we do now:** [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1532) bumps the global write epoch on every pushbuffer segment kick, forcing [upload_source_texture](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2016-L2020) to re-hash `5,066 MB` of static textures (`1,916 ms`) even though `99.93%` (`716,288 / 716,800`) are unchanged cache hits.
- **How `xemu` & `ReXGlue` / `RT64` handle it:** Page-level dirty tracking (`mprotect(PROT_READ)` write-watch faults or host dirty bitmaps) marks only the specific guest RAM pages actually modified by CPU/DMA writes. `xboxrecomp` already has a working Darwin/Linux `mprotect` + `SIGBUS`/`SIGSEGV` watch mechanism in [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L2134-L2152) — extending that pattern (page-aligned to 16 KiB on Apple Silicon) to track guest writes to cached texture pages drops texture validation from ~10% of `nv2a` thread time to near zero.

#### 8. Occlusion / `ZPASS_PIXEL_COUNT` Queries
- **How `xemu` (`pgraph/gl/reports.c`, `pgraph/vk/reports.c`) handles it:** Keeps occlusion queries scoped to actual `CLEAR_REPORT_VALUE` → `GET_REPORT` report intervals rather than opening a separate query per draw call and draining every 256 draws. Switching [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3354-L3415) to one active `GL_SAMPLES_PASSED` query per report span eliminates ~78% of visibility stalls immediately.

#### 9. Input: XInput HLE vs. OHCI Hardware Emulation
- **How `DirectXbox-Recomp`, `gladius-recomp`, `DefJamFFNY-recomp`, and `kungfuchaos-recomp` avoid the 1-in-3 USB hang AND the macOS `sdl2-compat` crash:** They hook XAPI's `XInitDevices` / `XGetDevices` / `XInputOpen` / `XInputGetState` / `XInputSetState` in HLE and never emulate OHCI hardware registers, ED/TD linked lists, or USB DPCs at all.
- **Options for Butcher Bay:**
  - *Immediate (10-minute fix):* Fix the `xinput_device.c:225` off-main-thread `SDL_NumJoysticks()` race so macOS stops crashing with `SIGABRT`, and serialize `ohci_walk_eds` ED/TD writes against guest DPC execution to kill the 1-in-3 hang.
  - *Cleaner long-term (peer-proven):* Identify Riddick's XPP `XInputOpen` / `XInputGetState` / `XGetDevices` entry points and HLE them in [recomp_manual.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_manual.c), letting you pass `RECOMP_USB=0` permanently and retire the OHCI thread altogether.

#### 10. Audio: MCPX APU Spin Loop vs. DirectSound HLE / Event-Driven Pacing
- In the 20:14 Mac crash report, **Thread 12** (`mcpx_apu_frame_thread`) was caught in `cthread_yield` (`swtch_pri`), confirming the same busy-yield pathology seen on Linux (`74.2%` of the APU thread in `sched_yield`, `[SDL2] underrun x2466`).
- Peer macOS recomps (`gladius-recomp`, `DefJamFFNY-recomp`) either HLE DirectSound straight into SDL3/CoreAudio or pace audio via blocking condition variables / SDL audio callbacks rather than `SwitchToThread()` spin loops every 32 samples.

---

## 4. Recommended Path Forward (Pragmatic, Non-Dogmatic Priority Order)

### Phase A — Unblock & Stabilize the Native Mac Build Today (High ROI, Low Effort)
1. **Fix `xinput_device.c` main-thread SDL safety** ([xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L213-L256)): Stops the 20:14 `SIGABRT` crash under Homebrew `sdl2-compat` immediately.
2. **Fix `ds_read_framebuffer` (`glGenFramebuffers(1, &ds_read_framebuffer)`)** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L848-L855)): Eliminates silent `GL_INVALID_OPERATION` depth/stencil corruption on both Linux and Mac.
3. **Add `0x24`/`0x25` (YUV) and 16-bit formats to `texture_source_bytes()`** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L948-L973)): Unlocks the already-written `yuv_to_argb` and `lut16_for` decoders so XMV videos and 16-bit textures actually run on the GPU instead of 4 CPU software threads.
4. **Fix `host_px_scale()` on `__APPLE__`** ([host_window.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L71-L84)) & **strip `stencil_values` / `depth_values` under `#ifndef RESIDENT`** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L412-L496)): Fixes the `3840×2300` clamped Retina window and removes Apple's `usampler2D` driver warning.
5. **Coalesce `GL_SAMPLES_PASSED` to one query per report span** and **skip `copy_deferred_color_view` copies when `target != bound_target`**: Huge immediate frame-time win on Apple Silicon TBDR with minimal code churn.

### Phase B — Unlock 60 FPS Gameplay & Visual Correctness
1. **Move NV2A Vertex Programs (`DecIns`) to the GPU** (eliminating the ~45% CPU vertex interpreter bottleneck), paired with **hardware face culling (`GL_CULL_FACE` / `glFrontFace`)** and **xemu-style viewport-to-clip-space reversal**.
2. **Implement NV2A dependent/dot-product texture stages (`0x1E74` / `0x1E78`)** in `generate_combiner()` and capture **one xemu reference frame** of the cell block to diagnose the horizontal streaks and magenta tint objectively.
3. **Replace per-segment texture hashing with `mprotect` dirty-page tracking** (or write-hook-only invalidation) and **remove the unconditional `NV2A_FLUSH_DMA_KICK` color readback**.
4. **Fix or bypass OHCI** (either synchronize `ohci_walk_eds` or HLE `XInputGetState` like `DirectXbox-Recomp`), and replace `mcpx_apu_frame_thread`'s `SwitchToThread()` spin with timed/callback blocking.

### Phase C — Strategic Backend Decision (Don't Over-Invest in OpenGL 4.1)
Once Phase B proves GPU vertex programs and visual correctness, **do not pour months into fighting macOS OpenGL 4.1's missing `GL_ARB_clip_control`, deprecated driver overhead, and `glReadPixels` presentation ceiling.** Follow the proven path of `DirectXbox-Recomp`, `gladius-recomp`, `DefJamFFNY-recomp`, `ReXGlue`, and `xemu-macos`:
- **Best unified target for both the M4 Max Mac and the Asahi Linux MacBook Neo:** **Vulkan** (`volk` runtime-loading **KosmicKrisp** / **MoltenVK** on macOS, native **Honeykrisp** on the Linux Neo), with direct `CAMetalLayer`/Wayland swapchain presentation, native `[0, 1]` clip depth, and zero `glReadPixels` on present.
- **Alternative if macOS-only becomes the sole target:** A thin **native Metal** backend (`CAMetalLayer` + MSL emitted directly from `DecIns` and `Nv2aCombiner`), matching `RT64`'s Apple Silicon ceiling with zero translation layer.
