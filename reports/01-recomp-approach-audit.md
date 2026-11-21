# Architectural & Performance Audit: *Escape from Butcher Bay* Recompilation for Mac

> [!NOTE]
> **Read-only audit.** No workspace files were modified, no builds were launched, and no active sessions or processes were touched. Every claim below is verified directly against the current repository state, `xboxrecomp` diffs, [Handover.md](file:///Volumes/nas/projects/escape-from-butcher-bay/Handover.md), and [pipeline/perf-gp9.lPJ6/](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/run.log).

---

## Executive Verdict

**The static-recompilation and pushbuffer-execution foundation is the right approach — and the bring-up discipline has been strong. However, the current GPU backend strategy (`src/nv2a_gl.c` via EGL + GLES 3.1 + CPU readback) has two major strategic flaws:**

1. **If "for the Mac" means native macOS (Darwin ARM64):** The entire GPU acceleration work in [src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c) is a **hard dead end**. It is compiled out on non-Linux (`if(CMAKE_SYSTEM_NAME STREQUAL "Linux")` in [CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L92-L107)) and relies on EGL, OpenGL ES 3.1 (`atomic_uint`, `imageLoad`/`imageStore`), `GL_EXT_clip_control`, and `GL_NV_read_depth_stencil` — none of which exist in native macOS OpenGL (frozen and deprecated at OpenGL 4.1 Core). Meanwhile, ~80% of `xboxrecomp`'s non-GPU runtime *already* supports macOS ARM64.
2. **Even on the Apple MacBook Neo running Asahi/Omarchy Linux:** Moving vertex programs to GLES (the planned next step in [Handover.md](file:///Volumes/nas/projects/escape-from-butcher-bay/Handover.md#L85-L90)) is **necessary, but nowhere near sufficient** for a correct 60 FPS. Vetted telemetry from [perf-gp9/run.log](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/run.log) and [perf-gp9/wallrep.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/wallrep.txt) exposes **four additional multi-hundred-millisecond bottlenecks** and **two major NV2A correctness omissions** (zero face culling and dropped dependent texture shader stages) that explain both the low FPS and the visual corruption seen in [gp.png](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/gp.png).

---

## 1. Clarifying the Target: Asahi Linux-on-Mac vs. Native macOS

Right now, the repository builds a **Linux ARM64 ELF binary** (`build/EscapeFromButcherBay`, linked against `libEGL_mesa`, `libGLESv2`, `libgallium-26.3.0-devel.so`, `libSDL2`) targeting the **Apple MacBook Neo running Omarchy Linux / Hyprland / Asahi Apple A18 Pro GPU** ([Handover.md](file:///Volumes/nas/projects/escape-from-butcher-bay/Handover.md#L350), [perf-gp9/maps.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/maps.txt)).

Because "getting the game to be recomped for the Mac" can mean **(A) Linux on Apple Silicon**, **(B) native macOS on Apple Silicon**, or **(C) both**, the analysis below explicitly separates what works on both from what blocks native macOS.

---

## 2. What Is Being Done Correctly (Verified Strengths)

### 2.1 Pushbuffer Execution Over D3D8 API Interception
- *Escape from Butcher Bay* statically links XDK 1.0.5849 Direct3D (`[6] D3D VA=0x004B4820`, 75,660 bytes in [perf-gp9/run.log](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/run.log)). It emits raw NV2A pushbuffer commands rather than calling an external `d3d8.dll` COM vtable.
- `xboxrecomp`'s POSIX D3D8 layer ([d3d8_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/d3d/d3d8_gl.c#L1-L22)) is a minimal fixed-function COM stub that this title never touches. Driving the pushbuffer executor ([nv2a_pb_scan.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_scan.c) + [nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c)) directly from statically lifted code is the right architectural choice.

### 2.2 Clean Lifting and Non-Destructive Bring-Up Hygiene
- All **24,909 / 24,909 functions** lifted cleanly (`0` failures, 3,147,811 lines of C across 100 chunks, [pipeline/recomp.log](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/recomp.log)).
- Keeping `src/recomp/gen/` untouched and routing fixes through [src/recomp_manual.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_manual.c), [src/recomp_missing_entries.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_missing_entries.c), and configure-time present-queue wrapping in [CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L33-L69) avoids fragile edits to generated C.
- Compiling lifted chunks at `-O1 -fno-strict-aliasing` ([CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L88-L90)) to stay within the 8 GiB host RAM while compiling hot runtime files ([nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/CMakeLists.txt#L62-L63) at `-O3`, [src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L103) at `-O2 -g`) is pragmatic — and confirmed not to be the bottleneck (`guest` thread spends 94.9% waiting on NV2A in [wallrep.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/wallrep.txt#L299-L300)).

### 2.3 Hard Xbox Runtime Bugs Were Diagnosed With Evidence, Not Hacks
- **`NtPulseEvent` waiter loss** fixed in [win32_compat.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/win32_compat.c) (stopped 1-second stalls per read).
- **Atomic `lock cmpxchg8b qword ptr [edi]`** on TLS guest registers in [recomp_manual.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_manual.c#L71-L105).
- **Riddick's `0x1D8C`/`0x1D90` present callback + `PCRTC_START` scanout** properly decoded, bounds-checked against exact `recomp_lookup` + slot count ([nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L5330-L5426)), and mutex-serialized against vblank retirement (`sub_00241B70`) and swap-chain reset (`sub_00240B00`).
- **4 KiB guest pages mapped onto 16 KiB ARM64 host pages** via `RECOMP_EXT_VMA` ([guest_vmem.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/guest_vmem.c#L87-L140)), which carries directly over to Apple Silicon macOS (also 16 KiB pages).
- **Profile-driven methodology**: Distinguishing guest FPS from SDL present FPS, running isolated-data replays, and wall-clock sampling with [wallprof.c](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/fps60-tools/wallprof.c) rather than guessing. *(Note one profiler caveat: [symlib.py](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/fps60-tools/symlib.py#L14-L44) falls back to `nm -D` on stripped shared libraries and snaps PCs to the nearest preceding dynamic symbol — that is why sleeping `libc` threads display `sem_trywait@GLIBC_2.17` and Mesa Gallium frames display `kopperGetSyncValues`. Installing debuginfo or ignoring dynsym names in stripped `.so`s avoids misreading driver hotspots.)*

### 2.4 Real GPU Gains Already Landed
- Dynamic GLSL register-combiner generation (`generate_combiner`, [src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2380-L2547)), resident GPU color/depth-stencil attachments, GPU clears (`nv2a_gl_clear`), `GL_EXT_depth_clamp` for extruded shadow volumes, and direct S3TC/DXT uploads with RB swizzle already lifted title/menu performance from **7–19 FPS to ~60 FPS** ([Handover.md](file:///Volumes/nas/projects/escape-from-butcher-bay/Handover.md#L5-L7)) and kept texture decoding to only `215.2 ms` cumulative across 716k requests ([perf-gp9/run.log](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/run.log)).
- Correctly identifying **CPU vertex-shader interpretation** as the single largest current gameplay hotspot: `5.10 s` per 10-second interval (`45.1%` cumulative in `vx_transform_job`, [wallrep.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/wallrep.txt#L417-L447)).

---

## 3. Opportunities & Bottlenecks (All Vetted Against Code & Logs)

### 3.1 Even After GPU Vertex Shaders, Four Bottlenecks Will Still Block 60 FPS

In [perf-gp9/run.log](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/run.log), gameplay runs at **~1.5–2.0 FPS** (`~500–650 ms/frame`, `~1,300–1,700` draw calls/frame). Eliminating 100% of CPU vertex transformation (`~51%` of wall time) only brings frame time down to **~250–320 ms/frame (~3–4 FPS)** — far from the `16.6 ms` budget for 60 FPS. Here is where the rest of that time is going:

| Bottleneck | Vetted Evidence (`perf-gp9`) | Root Cause in Code | High-Leverage Fix |
|---|---|---|---|
| **1. 100% of draws run with visibility counting (`atomic_uint`)** | `resident draws=507904`, `visibility batches=507904`, `maps=6234`; `alpha=933`, `stencil=933`, `query=933`, `depth exports=1888`, `interval raster=685 ms` | Every draw runs with `s_gpu.zpass_enable != 0` ([nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L3807)). `draw_resident` runs `atomicCounterIncrement` per fragment, stalls synchronously via `glMapBufferRange(GL_MAP_READ_BIT)` every 256 draws (~6–8 stalls/frame, [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2253-L2275)), and **rejects every alpha-tested or clip-plane draw** ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3063-L3064)), forcing full GPU→CPU depth/stencil readback + CPU rasterization + re-upload. | Audit whether `0x17CC` actually stays on during normal draws or if counts are only read around specific `0x17C8`/`0x17D0` occlusion tests. Replace shader `atomic_uint` with hardware occlusion queries (`GL_SAMPLES_PASSED` in Desktop GL / `VK_QUERY_TYPE_OCCLUSION` in Vulkan / `MTLVisibilityResultModeCounting` in Metal), which work natively with `discard`/alpha test and never contend on per-pixel global atomics. |
| **2. ~350+ full-screen RT copies per frame** | `deferred color sampled as texture copies=93440`, `pixels=26,998,987,200` (~288,944 px/copy ≈ full 640×480; +3,584 copies in ~10 frames ≈ **358 copies/frame** = 110M px/frame) | [copy_deferred_color_view](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L1301-L1458) copies the entire sampled render target via `glCopyTexSubImage2D` every time `target->serial` advances (e.g., `0x80094000` sampled across 22,094 batches). On an Apple Silicon TBDR GPU, each copy forces a full tile flush/reload render-pass break. | First, **never copy** when `target != bound_target` (bind `target->tex` directly once valid!). When `target == bound_target` (true self-sampling feedback), copy only the dirty/draw bounding rectangle instead of 640×480 — or use programmable blending / framebuffer fetch (`EXT_shader_framebuffer_fetch` / Metal `[[color(0)]]`). |
| **3. Synchronous `glReadPixels` on EVERY DMA kick and EVERY present** | `color readback reasons tex0=219 software=463 present=3646 dma=3097`; `drmIoctl` = `17.1%` of `nv2a` thread | [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1620) calls `nv2a_pb_sync_for(NV2A_SYNC_COLOR, NV2A_FLUSH_DMA_KICK)` after *every* pushbuffer segment (3,097 full readbacks + CPU `target_guest_hash`!). Presentation ([nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L5305), [L5414](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L5414)) does GPU→CPU `glReadPixels` → CPU `memcpy` ([fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L151-L153)) → CPU→GPU `SDL_UpdateTexture` ([L483](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L483)). | Stop blindly flushing color on `DMA_KICK` (guest CPU almost never reads mid-frame render targets; use page-fault readback if/when guest CPU actually reads a GPU-resident surface address). Present directly from the GPU render-target texture / swapchain instead of bouncing through guest RAM. |
| **4. 5+ GB of redundant CPU texture hashing** | `texture cache hits=716288 uploads=512 live=273 hashed=5066 MB lookup=1915.8 ms`; `upload_source_texture` = `10.3%` cum of `nv2a` thread | [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1532) bumps the write epoch on *every* pushbuffer segment, forcing `hash_bytes()` over megabytes of static textures on every kick despite a **99.93% cache hit rate**. | Protect cached texture guest pages as `PROT_READ` and clear dirty bits on write faults in `on_fault` (the standard xemu/Dolphin/RPCS3 pattern — the signal fault infrastructure already exists in [src/main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L57-L71)). |

### 3.2 Per-Draw CPU Pipeline Overhead (Solved Together With GPU Vertex Shaders)
Right now, every triangle in a GPU-rendered batch pays for:
`fetch_attr` → CPU VSH → `raster_xf_clipped` (`7.5%` cum) → `raster_xf_triangle` (`3.7%` self, computing CPU barycentric edge equations `dl[3][2]` and `inv_area` even when the GPU renders it, [nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L4001-L4005)) → copy to `s_xfq` → copy to 188-byte `Nv2aAccelVertex` → `isfinite()` loop over every float of every vertex ([src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3300-L3338)) → `glMapBufferRange` + `memcpy`.

**Two key notes when implementing GPU VSH:**
- **NV2A vertex shaders include the viewport scale (`c[58]`), offset (`c[59]`), and `1/w` divide** ([nv2a_vsh_interp.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_vsh_interp.h#L29-L32)). To let hardware clip triangles properly (replacing CPU Sutherland-Hodgman), the generated GPU vertex shader must convert post-viewport `oPos` back to clip-space `(ndc * w, w)` (handling `oPos.w == 0` and negative `w` as xemu's `vsh.c` does) and keep a CPU fallback only for `s_cxt_write` (vertex state programs writing `c[]`).
- **Don't forget indexed draws & raw VB caching**: Riddick's small per-draw vertex counts (`<1024`) left the 3 CPU vertex worker threads **99.2–99.3% idle** ([wallrep.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/wallrep.txt#L1-L60)). Uploading raw guest vertex/index streams (cached by page-dirty tracking) and drawing via `DrawElements` eliminates vertex duplication (`reused=4.47M` vs `runs=2.75M`) and the 188-byte/vertex expansion entirely.

---

### 3.3 Major Rendering Correctness Gaps (Fix Before Chasing Final FPS)

[Handover.md](file:///Volumes/nas/projects/escape-from-butcher-bay/Handover.md#L94-L96) notes there is **no reference frame yet** and gameplay shows horizontal bands and a magenta cast (clearly visible in [gp.png](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/gp.png)). Our audit found **three concrete missing NV2A pipeline features** directly exercised by Riddick:

1. **Backface Culling Is Completely Ignored (Breaks Stencil Shadow Volumes & Doubles Overdraw)**
   - [nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L964-L966) populates `state->cull_enable`, `state->cull_face`, and `state->front_face` from `s_reg[]`.
   - Yet neither `raster_xf_triangle` ([nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L3920-L3924)) nor [src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c) **ever applies culling** (zero calls to `glCullFace`, `glFrontFace`, or `GL_CULL_FACE` anywhere in `src/nv2a_gl.c`).
   - *Escape from Butcher Bay* relies heavily on real-time stencil shadow volumes (front-face vs. back-face stencil passes). Drawing both faces on every shadow pass corrupts the stencil shadow buffer and roughly doubles fragment shading work across all closed 3D geometry. *(Note: when enabling culling, `RECOMP_STRIP_ALT_WINDING` at [nv2a_pb_exec.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L4489) must also be enabled so odd triangle-strip triangles keep consistent winding.)*

2. **Dependent / Dot-Product Texture Shader Stages (`0x1E74`, `0x1E78`) Are Silently Zeroed**
   - In [perf-gp9/run.log](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/run.log), the #2 and #3 most frequent unhandled methods (after `0x0110 WAIT_FOR_IDLE`) are:
     - `0x1E78` (`NV097_SET_SHADER_OTHER_STAGE_INPUT`): **53,340 calls**
     - `0x1E74` (`NV097_SET_DOT_RGBMAPPING`): **53,339 calls** (`last=0x00000111`)
   - Both [rc_stage_fetch](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/nv2a_pb_exec.c#L2823-L2828) and [generate_combiner](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2397-L2428) only handle `SHADER_STAGE_PROGRAM` modes `0..5` and return `vec4(0.0)` for all modes `> 5` (`BUMPENVMAP`, `DOT_PRODUCT`, `DOT_PRODUCT_TEXTURE_2D`, `DOT_PRODUCT_TEXTURE_CUBE_MAP`, `DOT_PRODUCT_REFLECT_CUBE_MAP`, `DOT_PRODUCT_DEPTH_REPLACE`, etc.).
   - Riddick's signature per-pixel normal-mapped lighting and dependent lookups rely on these stages; zeroing them breaks lighting/material shaders and contributes directly to wrong tinting/shading.

3. **Other Ignored Hot NV2A States Observed in `perf-gp9`**
   - `0x0394`/`0x0398` (`SET_CLIP_MIN`/`SET_CLIP_MAX`): **37,812 calls each**, ignored by `nv2a_gl.c`.
   - `0x0290` (`SET_CONTROL0`, `last=0x00110001`): `STENCIL_WRITE_ENABLE` + `Z_PERSPECTIVE_ENABLE` (w-buffering vs. z-buffering, [nv2a_regs.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/nv2a/nv2a_regs.h#L901-L904)), currently ignored.
   - Non-`GL_FUNC_ADD` blend equations and `GL_CONSTANT_COLOR` (`0x8001..0x8004`) are rejected to CPU ([src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L775-L779), [L3296](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L3296)).

> [!TIP]
> **Capture a reference frame from xemu right away** (same opening courtyard scene as [gp.png](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/gp.png)) and log distinct `0x1E70` (`SET_SHADER_STAGE_PROGRAM`) values. Comparing against xemu prevents optimizing broken shader/shadow passes.

---

### 3.4 Runtime CPU Waste, the 1-in-3 USB Freeze, and Unresolved ICALLs

- **APU thread burning ~74% of a CPU core in `sched_yield()`**: [wallrep.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/pipeline/perf-gp9.lPJ6/wallrep.txt#L478-L480) shows `mcpx_apu_frame_thread` spending **74.2%** in `sched_yield` (`SwitchToThread()` every 32-sample / 0.67 ms audio frame in [apu_core.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/apu/apu_core.c#L1279-L1281)), while `perf-gp9/run.log` still reports `[SDL2] underrun x2466`. On a 6-core host, that wastes nearly a full core alongside the main guest thread busy-spinning (`94.9%` in `sub_004B6210`).
- **OHCI USB 1-in-3 hang (`sub_004ED180` / MIE stuck off)**: [ohci_walk_eds](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/usb/ohci.c#L733-L792) walks and mutates guest ED `head` and TD `NextTD` pointers asynchronously from the `ohci` host thread **with no mutual exclusion against the guest CPU or XPP DPC**, and [ohci.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/usb/ohci.c#L1261-L1309) forcibly injects/clears WDH on timeout. A race updating `ed+8`/`td+8` while XPP's done-queue DPC walks the TD list explains why the DPC gets stuck looking for bit 1 at `td+0x1C` even when `cc == 0`. Two options:
  - *Toolkit-level fix*: Serialize OHCI list walks against guest OHCI register/DPC state (or run OHCI ticks cooperatively at IRQL < DISPATCH_LEVEL).
  - *Game-level pragmatic bypass*: Override XAPI's `XInputGetState` / `XGetDevices` in `recomp_manual.c` (as noted in [gap-analysis.md](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/docs/technical/gap-analysis.md#L83)) to eliminate the 1-in-3 freeze immediately.
- **Hot unresolved indirect call (`0x0041A0D4`)**: Hit **2,048+ times** in `perf-gp9/run.log`. Inspection of [recomp_0052.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp/gen/recomp_0052.c#L15945-L15970) shows it sits between `sub_0041A0C8` (an x87 `fxch/fstp/ret` stub) and `sub_0041A0D6` — another missed entry point trivial to verify and recover via `tools/lift_missing_entries.py`.

---

## 4. Native macOS (Darwin ARM64) Readiness Gap

A major positive finding: **`xboxrecomp`'s core runtime already has substantial native macOS ARM64 support**, so porting the non-GPU half to macOS is small work:

| Subsystem | Native macOS ARM64 Status | Evidence / Required Fix |
|---|---|---|
| **ARM64 MMIO trap handler** | **Ready** | [mmio_decode_a64.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/mmio_decode_a64.h#L31-L45) handles Darwin `SIGBUS` & `uc_mcontext->__ss`. |
| **Virtual memory & 16 KiB pages** | **Ready** | `mach_vm_map(VM_FLAGS_FIXED)` ([win32_compat.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/win32_compat.c#L1535-L1562)), `shm_open` ([L2059-L2069](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/win32_compat.c#L2059-L2069)), `VirtualQuery` registry ([L2194](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/win32_compat.c#L2194)), `guest_vmem.c` 16 KiB alignment. |
| **Main-thread AppKit / SDL2 loop** | **Ready** | [fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L4-L18), [L252-L262](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L252-L262) already invert main/guest threads and propagate Apple QoS. |
| **Window HiDPI scaling** | **Bug on macOS** | [host_window.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L71-L84), [L110-L116](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L110-L116) multiplies windowed sizes by `host_px_scale()` for Linux Wayland; macOS Cocoa SDL2 already expects logical points (will open 2× too large). Guard with `#if defined(__linux__)`. |
| **`src/main.c` headers** | **Minor fix** | `#include <ucontext.h>` ([src/main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L12)) requires `#define _XOPEN_SOURCE` or `#include <sys/ucontext.h>` on Darwin. |
| **Unused `xbox_d3d8` + `epoxy` dep** | **Minor CMake tweak** | Passing `-DXBOXRECOMP_BUILD_D3D8=OFF` ([xboxrecomp/CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/CMakeLists.txt#L40)) avoids linking unused `d3d8_gl.c` + `epoxy`. OpenSSL needs Homebrew `OPENSSL_ROOT_DIR` (or CommonCrypto). |
| **GPU Backend (`src/nv2a_gl.c`)** | **Blocked / Incompatible** | Linux-only (`CMakeLists.txt:92`). Requires EGL + GLES 3.1 + `GL_EXT_clip_control` + `GL_NV_read_depth_stencil`, none of which exist natively on macOS. |

---

## 5. Strategic Path Comparison (No Dogma — Concrete Tradeoffs)

| Strategy | Works on Asahi Linux (MacBook Neo)? | Works on Native macOS (M-series)? | Engineering Effort | Architectural Assessment |
|---|---|---|---|---|
| **A. Keep extending `src/nv2a_gl.c` (GLES 3.1 → Desktop GL 4.5)** | Yes | **No** (dead end on macOS; ANGLE Metal lacks robust GLES 3.1 / `NV_read_depth_stencil`) | Lowest short-term | Only sensible if **Asahi Linux is the sole target**. Even then, switch from GLES 3.1 to **Desktop GL 4.5+** (Mesa AGX supports 4.6) to get hardware `GL_SAMPLES_PASSED`, eliminate `atomic_uint`, fix `copy_deferred_color_view`, drop `DMA_KICK` readbacks, and present directly from a shared GL texture instead of `glReadPixels` → `SDL_UpdateTexture`. |
| **B. New Vulkan NV2A backend** *(recommended for cross-platform + both Macs)* | **Yes** (native **Honeykrisp** Vulkan ICD) | **Yes** (via **MoltenVK** or **KosmicKrisp** → Metal) | Medium–High upfront | Best long-term ROI. Matches xemu's proven NV2A architecture: native `[0, 1]` depth, hardware `VK_QUERY_TYPE_OCCLUSION`, direct swapchain present (zero `glReadPixels`), explicit TBDR render passes, and one codebase for macOS + Asahi Linux + Windows/Linux. |
| **C. Native Metal NV2A backend** | **No** | **Yes** (first-class, zero translation) | Medium | Fastest and cleanest *if native macOS is the sole/primary target*: unified-memory zero-copy vertex/texture buffers, native `[0, 1]` depth, `MTLVisibilityResultModeCounting`, and **Apple Silicon programmable blending (`[[color(0)]]`)** that wipes out the 350/frame feedback copies at zero bandwidth cost. |
| **D. Reuse xemu's NV2A shader generators (`vsh.c` + `psh.c`) inside B or C** | Yes | Yes | Saves weeks vs. hand-rolling | `xboxrecomp` already embeds xemu's APU and NV2A register headers under LGPL-2.1 ([xboxrecomp/NOTICE](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/NOTICE)). Borrowing xemu's tested VSH→GLSL and PSH (combiners + dependent texture stage modes `6..18`) generators instead of re-deriving NV2A edge cases one visual bug at a time is the fastest path to accurate Riddick rendering. |

---

## 6. Recommended Priority Order (Regardless of Whether You Stay on GL or Pivot to Vulkan/Metal)

1. **Decide the target OS first** (Asahi Linux only vs. native macOS vs. both) *before* investing heavily in writing a VSH→GLSL310 compiler inside the Linux-only [src/nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c).
2. **Capture a xemu reference frame** and fix the two major rendering omissions (**face culling + `RECOMP_STRIP_ALT_WINDING`**, and **dependent texture shader stages `0x1E74`/`0x1E78` / modes `> 5`**).
3. **Kill the three hidden GPU/driver stalls in parallel with GPU VSH**:
   - Replace per-pixel `atomic_uint` visibility counting with hardware occlusion queries (and verify why `0x17CC` is enabled on 100% of draws).
   - Eliminate unnecessary `glCopyTexSubImage2D` copies in `copy_deferred_color_view` (358 full-screen copies/frame).
   - Remove unconditional `NV2A_FLUSH_DMA_KICK` color readbacks (`3,097` flushes) and present directly on the GPU instead of `glReadPixels` → `memcpy` → `SDL_UpdateTexture`.
4. **Replace per-kick texture hashing (5+ GB) with `mprotect` write-watch dirty bits**, fix `mcpx_apu_frame_thread`'s 74% `sched_yield` spin, recover missed ICALL `0x0041A0D4`, and resolve or HLE-bypass the OHCI 1-in-3 race.
