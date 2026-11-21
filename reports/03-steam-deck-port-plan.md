# Steam Deck Port Research & Engineering Blueprint: *Escape from Butcher Bay*

> [!NOTE]
> **Scope & Method:** Strictly read-only audit of `/Volumes/nas/projects/escape-from-butcher-bay` (no source files or active sessions modified), combined with vetted research on SteamOS / Gamescope, AMD Van Gogh APU (`Zen 2` + `RDNA 2`), Mesa `radeonsi`/`RADV`, Valve's Steam Deck Verified UI legibility guidelines, Steam Linux Runtime 3.0 (`sniper`), retail Xbox *Riddick* display/control quirks, and peer static recompilation ports on Steam Deck (*DefJamFFNY-recomp*, *Zelda 64 Recompiled*, *Ship of Harkinian*, *UnleashedRecomp*).

---

## 1. Executive Summary: How Ready Is This Codebase for Steam Deck?

**The short answer: Surprisingly close on CPU/OS fundamentals, and architecturally aligned with your Mac + MacBook Neo work — with 5 clear Steam Deck-specific engineering tasks.**

1. **x86-64 Linux runtime is ALREADY built into `xboxrecomp`:** Unlike macOS ARM64 (which required Darwin `SIGBUS` + `mach_vm_map` + 16 KiB page care), `xboxrecomp` already ships a complete Linux x86-64 trapped-MMIO decoder ([mmio_decode_x86_64.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/mmio_decode_x86_64.h)) wired into APU ([apu_mmio_hook.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/apu/apu_mmio_hook.c#L124-L180)), AC'97 ([xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L661-L728)), and OHCI ([ohci.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/usb/ohci.c#L12-L30)). Steam Deck also uses native **4 KiB pages** (matching Original Xbox) and native x86-64 floating-point semantics.
2. **One unified Vulkan backend now covers ALL THREE of your target devices:**
   - **Steam Deck (SteamOS / RDNA 2)** → Native Mesa **RADV** Vulkan (Valve's primary Gamescope/Fossilize path)
   - **MacBook Neo (Asahi Linux / A18 Pro)** → Native Mesa **Honeykrisp** Vulkan
   - **MacBook Pro (macOS / M4 Max)** → **KosmicKrisp / MoltenVK** Vulkan via `volk`
   *(Short-term, Steam Deck's Mesa `radeonsi` also supports the existing Linux GLES 3.1/EGL path in [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c), so you can bring up a Steam Deck prototype before writing Vulkan — provided the bugs below are fixed first.)*
3. **Resizing UI & filling the `1280×800` (16:10) 7" screen is completely achievable without breaking the game:** Retail Xbox *Riddick* already has a **native 16:9 anamorphic widescreen mode** gated on `XC_VIDEO_FLAGS_WIDESCREEN` (currently off in [kernel_xbox.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/kernel_xbox.c#L222-L226)), and moving rendering to native `1280×800` (`2×` internal resolution, direct GPU swapchain blit) + a 2D HUD scale/margin pass + a gamepad-native quick-settings overlay gives a clean, Verified-grade 7" handheld experience.
4. **The #1 silent Steam Deck killer in the current tree is CPU busy-spinning:** Pinning 3 of the Deck's 4 Zen 2 cores (`guest` 95%, `mcpx_apu_frame_thread` 74%, `nv2a_ack_thread` `Sleep(0)`) inside the shared **15W APU TDP** will starve the RDNA 2 GPU of wattage, throttle GPU clocks, max out the fan, and halve battery life.

---

## 2. Steam Deck Hardware & OS Reality Check vs. This Codebase

| Subsystem | Steam Deck Spec (LCD / OLED) | Current Codebase State | Gap / Action Required |
|---|---|---|---|
| **CPU & Pages** | AMD Zen 2, 4C/8T (2.4–3.5 GHz), x86-64, **4 KiB pages** | Lifted C is arch-neutral; [mmio_decode_x86_64.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/mmio_decode_x86_64.h) already wired for Linux x86-64. | Fix 6-core assumption in [main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L180-L181) (`== 6` misses Deck's 8 threads); fix CPU busy-spin loops (Section 4). |
| **GPU & Driver** | AMD Van Gogh RDNA 2 (8 CUs, 1.0–1.6 GHz), Mesa **RADV** (Vulkan) + **radeonsi** (GL 4.6 / GLES 3.2) | [main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L186-L191) only enables `RECOMP_NV2A_GL=1` + resident flags on `#ifdef __APPLE__`! | Bake GPU defaults on Linux too; fix `ds_read_framebuffer` & `texture_source_bytes` bugs (Pass 2); move to GPU VSH + unified Vulkan backend. |
| **Display & Compositor** | `1280×800` (16:10), 60 Hz LCD / 90 Hz OLED, **Gamescope** (Gaming Mode) & KDE Wayland (Desktop) | [host_window.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L86-L116) shells out to `/usr/bin/hyprctl` on Linux borderless and multiplies size by `host_px_scale()`. [fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L57-L58) hardcodes `640×480` 4:3. | Detect `SteamDeck=1` / `GAMESCOPE_WAYLAND_DISPLAY`; remove `hyprctl` outside Hyprland; default to native `1280×800` fullscreen; add 16:9 / 16:10 presentation & HUD scaling (Section 3). |
| **Memory** | 16 GB LPDDR5 unified RAM (1–4 GB dynamic VRAM) | Guest uses 64 MB RAM + 4 GB VA span (`RECOMP_EXT_VMA=1`). | Fits trivially; `RECOMP_EXT_VMA=1` already works on Linux x86-64. |
| **Power / Thermals** | **15W shared APU TDP**, 40 Wh (LCD) / 50 Wh (OLED) | 3 threads busy-spin (`sub_004B6210`, `mcpx_apu_frame_thread`, `nv2a_ack_thread`). | **Must convert spins to blocking waits** so GPU isn't power-starved and battery holds 3–4+ hours (Section 4). |
| **Input** | Steam Input (Xbox layout + `L4/R4/L5/R5` + gyro + trackpads + haptics) | [xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L331-L372) maps `BLACK→LB`, `WHITE→RB`, triggers, rumble. | Fix off-main-thread `SDL_NumJoysticks` race; fix/retire OHCI 1-in-3 hang; add pause/quit menu + gyro/deadzone options (Section 5). |
| **Audio** | **PipeWire** (`pipewire-pulse`) | [apu_sdl2.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/apu/apu_sdl2.c#L110) opens default SDL2 audio; APU spins with `underrun x2466`. | Fix APU pacing/callback so PipeWire runs underrun-free and survives Deck suspend/resume. |
| **OS & Saves** | Immutable read-only SteamOS rootfs; persistent `$HOME` | [kernel_path.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/kernel_path.c#L776-L779) stores saves in `$XDG_DATA_HOME/xboxrecomp`. | Package via **Steam Linux Runtime 3.0 (`sniper`)** + **AppImage** / self-contained dir with `$ORIGIN` libs (Section 6). |
| **Suspend / Resume** | Kernel freeze via Power button | [host_time.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/host_time.c#L48) uses `CLOCK_MONOTONIC` (pauses during Linux suspend!). | Good baseline; verify PipeWire stream resume + OHCI timeout guards on wake. |

---

## 3. Resolution, 16:10 (`1280×800`) Widescreen & UI Resizing Blueprint

Because the Steam Deck has a **7.0" (LCD) / 7.4" (OLED) 1280×800 16:10 display** viewed at ~30 cm (12 inches), Valve's Steam Deck Verified guidelines establish:
- **Hard legibility floor:** `≥ 9 px` tall for smallest essential text at `1280×800`
- **Recommended floor:** `≥ 12 px` tall for body/HUD text, with optional `100%–135%` UI scale

### 3.1 Visual Audit of Riddick's Actual Xbox UI
Inspecting the captured renders in [linux-main-menu.png](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/assets/linux-main-menu.png) and [linux-gameplay-streaks.png](file:///Volumes/nas/projects/escape-from-butcher-bay/blog/2026-11-20-butcher-bay-on-a-mac/assets/linux-gameplay-streaks.png):
- **Main Menu:** A 3D diegetic metal-tile grid (`New Game`, `Checkpoints`, `Options`, `Change Profile`, `Extra Content`, `Friends`) with `Not Signed In` top-left and `Select (A)` bottom-right. Primary menu labels are generous (~22–30 px when scaled to 800p), **but** secondary text (`Not Signed In`, Options rows, checkpoint descriptions, dialogue subtitles, and item pickup prompts) sits around `8–11 px` in original `640×480` coordinates.
- **Gameplay HUD:** Minimalist by design (`Help` prompt top-right, contextual health bars, stealth indicator, ammo/weapon prompt, subtitles). That makes *Riddick* **much easier to adapt cleanly to a 7" handheld** than dense RPG/RTS UIs — **provided** we eliminate two blur sources:
  1. Scaling a `640×480` CPU-readback framebuffer linearly onto `1280×800`.
  2. Starbreeze's **built-in dynamic horizontal resolution scaler**, which drops internal width below 640 during heavy lighting/combat on 2004 hardware to hold 30 FPS (causing shimmering/soft text and edges).

### 3.2 Three-Tier Display & UI Scaling Plan

#### Tier 1 — Immediate (Zero Guest Code Surgery): Unlock Retail Xbox Widescreen + Clean Aspect Presentation
- **Retail Xbox quirk (vetted):** *Escape from Butcher Bay* has native anamorphic **16:9 widescreen** built into the game (with proper horizontal FOV expansion and widescreen HUD proportions), toggled via Xbox EEPROM `XC_VIDEO_FLAGS_WIDESCREEN` (`0x00010000`) and the in-game Audio/Video Options menu. **Important hardware caveat:** on original Xbox, enabling `480p` (`0x00080000`) *simultaneously* with `WIDESCREEN` triggers a well-documented Starbreeze bug that forces the game back into 4:3!
- **Change required:**
  1. Make [kernel_xbox.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/kernel_xbox.c#L225) (`XC_VIDEO` & line 316) configurable (defaulting to `XC_VIDEO_FLAGS_60Hz | XC_VIDEO_FLAGS_WIDESCREEN` on widescreen/Steam Deck displays, **without** `XC_VIDEO_FLAGS_HDTV_480p` unless verified not to regress to 4:3).
  2. Replace the hardcoded `SDL_RenderSetLogicalSize(ren, 640, 480)` in [fb_present_sdl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/fb_present_sdl.c#L384) with an explicit presentation aspect mode (`4:3`, `16:9` anamorphic stretch to `1280×720` with thin 40px bars on Deck, or `16:10` fill).

#### Tier 2 — The Recomp Sweet Spot: True `1280×800` (2×) Internal Rendering + 16:10 Hor+ & Resizable HUD
Once the GPU renderer owns swapchain presentation directly (no `glReadPixels` into `fb_present_sdl.c`) and vertex programs run on the GPU:
1. **Decouple GPU render target size from guest `640×480` pitch:** Render color & `DEPTH24_STENCIL8` targets at native **`1280×800`** (or `2×` scale `1280×960` / `1422×800` cropped/fitted), immediately eliminating 480p pixelation and making small text razor-sharp on the Deck's 204–215 PPI display.
2. **Neutralize Starbreeze's dynamic resolution drop:** On an RDNA 2 GPU (8 CUs, 1.6 TFLOPS vs. NV2A's ~20 GFLOPS), Riddick never needs to drop internal width below 640. Keep viewport clip/scale clamped to full resolution (or intercept the dynamic-res scale variable in lifted C).
3. **True 16:10 Hor+ 3D Projection (Zero Stretching):**
   - For 3D perspective draws (distinguishable cleanly from 2D UI draws by perspective `w != 1.0` / non-ortho projection, or directly at Starbreeze's camera projection function in `src/recomp_manual.c`), adjust horizontal projection scale from `4:3` (`1.333`) or `16:9` (`1.778`) to exact **`16:10` (`1.600`)**, plus expose a **FOV slider** (handheld players sit closer to the screen and often prefer +5° to +15° Hor+ FOV).
4. **Separate 2D UI / HUD Scaling & Edge Anchoring (the *Ship of Harkinian* / *Zelda64Recomp* pattern):**
   - Tag 2D orthographic / screen-space quads (pre-transformed vertices with `w == 1.0` / orthographic viewport passes):
     - **Menus, Title Card, & FMVs (`vug_new.xmv`, `universal_ntsc.xmv`, `intro.xmv`):** Keep centered at their native aspect ratio inside `1280×800` so the diegetic 3D menu cube and movies never stretch.
     - **Corner-anchored HUD elements (`Help`, health blocks, ammo, stealth indicator, subtitles):** Apply a user-configurable **HUD Scale (`100%–135%`)** around each element's corner/bottom-center anchor plus a **HUD Safe-Zone Margin** (e.g., 16–24 px inset on `1280×800`), so elements push naturally to the 16:10 corners while keeping all text well above Valve's **12 px** readability target.
5. **Gamepad-Native Quick-Settings / Pause Overlay (Dear ImGui or lightweight GPU overlay):**
   - Triggered by a Steam Deck chord (e.g., `Back + Start` or `L5`) without needing a keyboard:
     - **Display:** Resolution (`Native 1280×800` / `640×480`), Aspect (`16:10 Hor+` / `16:9` / `4:3`), **UI/HUD Scale (`100%–135%`)**, **HUD Safe Margin**, Brightness/Gamma (important on dark prison levels, especially Deck OLED!).
     - **Performance:** Frame-rate cap (`40` / `45` / `60` / `90 Hz` for Deck OLED!), VSync, Dynamic Res override.
     - **Controls:** Stick deadzone & curve, Invert Y, Look sensitivity, **Gyro aim toggle & sensitivity**, Black/White button swap.
     - **Audio & System:** Master/SFX/Voice volume, **Quit to Steam** (clean `_Exit(0)` so players never have to force-close via the Steam overlay).

#### Tier 3 — Optional High-DPI Font & Button-Glyph Replacement
- Because [nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L1994-L2030) already hashes every guest texture by content, you can optionally support a tiny **texture-replacement table** keyed by 64-bit content hash to swap Riddick's low-res Xbox bitmap font atlas and Original Xbox Black/White button prompts for crisp `2×` high-DPI fonts and Steam Deck `LB`/`RB` glyphs — zero modifications to lifted game logic required.

---

## 4. Steam Deck Performance, Graphics Backend & 15W Power Budget

### 4.1 Fixing the Three Busy-Spin Loops (Critical for 15W Shared TDP)
On Steam Deck, the 4C/8T Zen 2 CPU and 8-CU RDNA 2 GPU share **one 15W power pool**. Three known spinning threads from Pass 1 will directly sabotage Steam Deck performance and battery life:
1. **Guest main thread (`94.9%` in `sub_004B6210`):** Spins waiting for the GPU semaphore/pushbuffer progress. Add a brief condvar wait / `nanosleep` backoff on the semaphore/reserve loop (as already done for `recomp_present_spin_yield` in [CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L58-L65)).
2. **`mcpx_apu_frame_thread` (`74.2%` in `sched_yield` / `SwitchToThread()`):** Replace the 32-sample yield loop in `xboxrecomp/src/apu/apu_core.c:1279-1281` with SDL audio callback / condition-variable pacing.
3. **`nv2a_ack_thread` (`Sleep(0)` tight loop):** [xbox_memory_layout.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/kernel/xbox_memory_layout.c#L1681) calls `Sleep(0)` (`sched_yield()`) continuously polling `DMA_PUT` and `KeTickCount`. Replace idle polling with a 0.25–1 ms sleep or event wakeup on pushbuffer kicks (when `PUT == last_put`), immediately freeing a full Zen 2 core.

With those three loops sleeping cleanly + GPU vertex programs running on RDNA 2, *Escape from Butcher Bay* (a 2004 Xbox game) should run locked at **60 FPS (or 90 FPS on Deck OLED) at ~7–9W total APU draw**, yielding **3.5–5 hours of battery life** and a quiet fan.

### 4.2 Graphics Driver Path on Steam Deck (`radeonsi` vs. `RADV`)
- **Immediate bring-up (`src/nv2a_gl.c` on Mesa `radeonsi`):**
  - Steam Deck's Mesa `radeonsi` exposes OpenGL ES 3.2, `GL_EXT_clip_control`, `GL_EXT_depth_clamp`, `GL_NV_read_depth_stencil`, S3TC, and `EGL_MESA_platform_surfaceless`.
  - **Required quick fixes before testing on Deck:**
    1. Enable `RECOMP_NV2A_GL=1`, `DEFER_COLOR=1`, `DEFER_VISIBILITY=1`, `FIXED_DEPTH=1` by default on Linux too in [main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L186-L191) (not just `#ifdef __APPLE__`).
    2. Fix `ds_read_framebuffer == 0` ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2881), [L2909](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L2909)) and `texture_source_bytes` missing YUV/16-bit formats ([nv2a_gl.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/nv2a_gl.c#L948-L973)).
    3. Guard `/usr/bin/hyprctl` in [host_window.h](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/video/host_window.h#L86-L102) behind `getenv("HYPRLAND_INSTANCE_SIGNATURE") != NULL`, and skip `host_px_scale()` when `getenv("SteamDeck") != NULL` or `getenv("GAMESCOPE_WAYLAND_DISPLAY") != NULL`.
- **Target production backend (Vulkan via Mesa `RADV`):**
  - Matches `DefJamFFNY-recomp`, `gladius-recomp`, `ReXGlue`, `UnleashedRecomp`, and `xemu-macos`.
  - On Steam Deck specifically, Vulkan on `RADV` unlocks **direct Gamescope zero-copy swapchain presentation** (killing the `glReadPixels → memcpy → SDL_UpdateTexture` round-trip), **persistent Vulkan `VkPipelineCache`** on disk (eliminating shader stutter on the Deck's Zen 2 CPU), clean **40/45/60/90 Hz OLED frame pacing**, and **one unified graphics codebase** across Steam Deck + MacBook Neo + macOS M4 Max.

### 4.3 Gamescope & SDL2 Windowing Behavior
- Detect Gaming Mode via `getenv("SteamDeck")` (set to `"1"` by Steam in Game Mode) and/or `getenv("GAMESCOPE_WAYLAND_DISPLAY")`.
- In Gaming Mode, **always start in `SDL_WINDOW_FULLSCREEN_DESKTOP`** (do not open a 960×720 windowed frame or rely on `F11` toggles — the Deck has no `F11` key!).
- Leave `SDL_VIDEODRIVER` unset by default so SDL uses Gamescope's standard XWayland path (which gives the most reliable Steam Overlay, Steam Input virtual keyboard, and MangoHud integration under SDL2; Wayland can be opt-in once tested or after migrating to SDL3).

---

## 5. Controls, Audio & Handheld UX (Steam Input, PipeWire, Suspend/Resume)

### 5.1 Controls & Steam Input
- **Original Xbox → Steam Deck mapping:**
  - In *Escape from Butcher Bay*, **Black = Weapon Zoom** and **White = Flashlight**.
  - [xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L331-L333) already maps `XBOX_BUTTON_BLACK → LB` (`SDL_CONTROLLER_BUTTON_LEFTSHOULDER`) and `XBOX_BUTTON_WHITE → RB` (`SDL_CONTROLLER_BUTTON_RIGHTSHOULDER`), analog triggers `LT/RT`, and dual-motor rumble via `SDL_GameControllerRumble` ([xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L371-L372)). That maps directly onto Steam Deck's physical shoulders and haptics without weird chords!
  - **Steam Input bonus:** Players can bind `L4`/`R4` to Jump/Crouch or Zoom/Flashlight and enable **Gyro-to-Right-Stick** (or Gyro-to-Mouse if a mouse-look camera hook is added later) directly in Steam Input's native Deck configurator.
  - **Profile name entry:** Riddick has an in-game controller-driven letter wall (no keyboard required), making it immediately handheld-friendly.
- **Must-fix input reliability blockers:**
  1. Fix the [xinput_device.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/input/xinput_device.c#L225) off-main-thread `SDL_NumJoysticks()` race (protects both macOS `sdl2-compat` and modern Linux `sdl2-compat`/SDL3).
  2. Fix the **1-in-3 OHCI USB hang** — or better, **HLE `XInputOpen` / `XInputGetState` / `XGetDevices`** in [recomp_manual.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/recomp_manual.c) like `DirectXbox-Recomp` / `gladius-recomp` so the Deck never suffers a dead controller freeze requiring a forced restart.

### 5.2 Audio (PipeWire) & Suspend/Resume
- SteamOS routes all audio through **PipeWire** (`pipewire-pulse`). [apu_sdl2.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/apu/apu_sdl2.c#L110) already opens the default SDL audio device cleanly; fixing the APU pacing loop removes buffer underruns and audio crackling.
- **Suspend/Resume:** Because [host_time.c](file:///Volumes/nas/projects/escape-from-butcher-bay/xboxrecomp/src/platform/host_time.c#L48) uses `CLOCK_MONOTONIC` (which freezes during Linux system suspend), `GetTickCount()` and `KeTickCount` will **not** leap forward by hours on wake — preventing physics explosions or timeout crashes. Verify on hardware that `SDL_PauseAudioDevice` / PipeWire stream recovery resumes cleanly after a 5+ minute sleep and that `ohci.c` watchdog timers don't trip on wake.

---

## 6. Building & Packaging for Immutable SteamOS

SteamOS has a **read-only root filesystem** that wipes `pacman`-installed system packages on OS updates, and building on a rolling Arch machine (like Omarchy) links against a newer `glibc` that may fail on SteamOS's runtime.

### Recommended Build & Distribution Pipeline (Proven by `DefJamFFNY-recomp` & Valve SDK)
1. **Compile inside Valve's Steam Linux Runtime 3.0 (`sniper`) SDK container:**
   - Image: `registry.gitlab.steamos.cloud/steamrt/sniper/sdk` (`x86_64`, `glibc 2.31` baseline).
   - Can be run on any x86-64 Linux box, CI runner, or directly on Apple Silicon macOS via Docker/OrbStack/Colima (`--platform linux/amd64`).
   - Remember from [AGENTS.md](file:///Volumes/nas/projects/escape-from-butcher-bay/AGENTS.md) and [CMakeLists.txt](file:///Volumes/nas/projects/escape-from-butcher-bay/CMakeLists.txt#L87-L90): the 100 generated C files (`3.14M` lines) need `-O1` and limited parallelism (`--parallel 1` or `2` depending on container RAM) to avoid OOM during compilation.
2. **Self-contained runtime dependencies (zero SteamOS rootfs edits):**
   - Runtime `.so` footprint is tiny: `libSDL2-2.0.so.0`, `libepoxy.so.0` (or `libvulkan.so.1` from host SteamOS once on Vulkan), `libcrypto.so.3` (or statically linked `libcrypto.a`).
   - Ship either:
     - **Option A — `.AppImage` (best single-file UX on Steam Deck, used by `DefJamFFNY-recomp`):** Bundles the executable + `libepoxy` + `libcrypto` + `SDL2`, uses `$ORIGIN` RPATH, and keeps `game_files/` + `settings.ini` outside the AppImage in a persistent user directory (e.g., `~/Games/EscapeFromButcherBay/` or `$XDG_DATA_HOME/escape-from-butcher-bay/`).
     - **Option B — Self-contained portable folder (`EscapeFromButcherBay/`, `lib/`, `game_files/`, `launch.sh`):** Trivial to `rsync` onto the Deck (`~/Games/EscapeFromButcherBay/`), add `EscapeFromButcherBay` directly as a **Non-Steam Game** in Steam, set custom artwork (grid/hero/logo), and launch in Gaming Mode with **Steam Linux Runtime 3.0 (Sniper)** compatibility (or native host execution).
3. **Working directory & asset path resilience:**
   - Currently [main.c](file:///Volumes/nas/projects/escape-from-butcher-bay/src/main.c#L33-L34) expects relative `"game_files/default.xbe"` and `"settings.ini"` in the current working directory. On Steam Deck, Non-Steam shortcuts occasionally launch with `$HOME` as CWD if "Start In" isn't configured properly. Resolve `game_files/` and `settings.ini` relative to `/proc/self/exe` (the binary's own directory) with fallback to `$XDG_DATA_HOME/escape-from-butcher-bay/` and CWD.

---

## 7. Phased Steam Deck Execution Roadmap

1. **Milestone 1 — First Boot & 60 FPS Menus on Steam Deck (Minimal Diff):**
   - Fix `ds_read_framebuffer`, `texture_source_bytes` (YUV/16-bit), `xinput_device.c` main-thread race, and `host_window.h` (`hyprctl` guard + `SteamDeck=1` fullscreen default).
   - Enable `RECOMP_NV2A_GL=1` + resident flags by default on Linux in `src/main.c`, and resolve `game_files/` relative to `/proc/self/exe`.
   - Build `x86_64` in the `sniper` SDK container, drop onto the Deck as a Non-Steam Game, and verify boot, audio, and controls in Gaming Mode.
2. **Milestone 2 — 60 FPS Gameplay & 15W Battery Discipline (Shared with Mac & Neo):**
   - Land GPU Vertex Program translation (`DecIns`), hardware face culling, dependent texture stages (`0x1E74`/`0x1E78`), single-query `ZPASS`, zero-copy non-self-sampled RTs, and `mprotect` dirty-page texture invalidation.
   - Eliminate all 3 busy-spin loops (`sub_004B6210`, `mcpx_apu_frame_thread`, `nv2a_ack_thread`) and fix/bypass OHCI so total APU draw sits comfortably below 10W at 60 FPS.
3. **Milestone 3 — Unified Vulkan (`RADV` / `Honeykrisp` / `KosmicKrisp`) + Native `1280×800` 16:10 UI Polish:**
   - Pivot the GPU backend to Vulkan with direct swapchain presentation + on-disk `VkPipelineCache`.
   - Enable `1280×800` (2×) internal resolution, disable dynamic resolution drops, apply `16:10` Hor+ 3D projection, add the 2D HUD Scale (`100%–135%`) & Safe-Zone Margin pass, and ship the gamepad-native Pause/Quick-Settings overlay (including Quit to Steam, OLED 45/60/90 Hz caps, gamma, and gyro/deadzone controls).
   - Package as a reproducible `sniper`-built `.AppImage` / portable bundle and verify full suspend/resume cycling.
