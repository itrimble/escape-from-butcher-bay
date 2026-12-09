# Handover: Escape from Butcher Bay (native aarch64 and x86-64)

## Current Status — Deck verified, SIGFPE fix, page and trailer (2026-12-07)

This supersedes the 2026-12-06 section. `main` is at `1e1a8ca`, the squash of
PR #6; `settings.ini` is modified locally and deliberately uncommitted.

**The Deck crash was a guest divide by zero, not the APU MMIO trap.** The old
gdb stop in `sub_004A0837+310` was a normal trapped APU read at `0xFE801100`.
With SIGSEGV and SIGBUS passed to the title's handler, gdb stops on
`div %rcx` at `sub_00416160+810` (`_alldiv`) with `rax=rdx=rcx=0`, reached from
`sub_002FA840` on a guest worker. The lifter emits C `/` and `%`, so x86-64
raises `#DE` where arm64 `SDIV` returns 0; the race appears during level
streaming. `xboxrecomp/src/platform/posix_div_guard.c` completes a
register-operand `div`/`idiv` by zero with quotient 0, remainder 0 and
`RIP += length`, and logs the first eight `[DIV]` hits. The guard fired twice
in the Linux desktop run below.

**Deck run.** `Pa1_TheDream`, 1280x800, X11/Plasma, widescreen `.so`, throwaway
`XDG_DATA_HOME`: 120 s fault-free after scene ready, 14,849,389 batches,
`gpu_vsh == drawn`, `declined=0`, depth 985,570, present 59.80-60.05 fps.
SIGFPE/FAULT lines 0; `[DIV]` 0 in that run (the race is
nondeterministic). FOV 90 -> 100.3889, aspect 1.3333 -> 1.6. Evidence:
`pipeline/deck-vsh/report.md`, `deck-run-sigfpe-20261207.log`,
`deck-gdb-sigfpe-20261207.log`, `deck-gdb-divguard-20261207.log` and
`pipeline/deck-vsh/deck-1280x800.png`.

**16:10 present.** `fb_present_sdl.c` pinned the SDL logical box to 640x480, so
sdl2-compat pillarboxed the 16:10 frame and the SDL capture was a crop. It now
sizes the logical box from `RECOMP_WS_ASPECT` (640x400 at 1.6); a 1280x800
window takes the full frame. The capture uses the existing
`RECOMP_SDL_FRAME_CAPTURE` path.

**Linux desktop.** 1280x800, RX 6600 XT / Mesa 26.2.2: 59.68-60.04 fps over
60 s, 5,942,660 batches, `declined=0`, and the guard logged two `[DIV]` hits
right after the level loaded, then the guest continued. Log:
`pipeline/linux-desktop-20261207.log`.

**Mod compose (PR #8, open, green).** Both zoom-lens and widescreen replace
`Render_ModifyViewport` (`0x0022A6D0`); zoom-lens forced the slot and silently
disabled the 16:10 FOV when the repo's whole `mods/` loaded. Zoom-lens now
registers a BEFORE hook (capture the viewport pointer at `[esp+4]`; the callee
pops it with `ret 4`) and an AFTER hook (narrow the FOV that the game or
widescreen filled). With all four mods: no CONFLICT, widescreen 90 -> 100.3889,
zoom 65.3 (= 100.3889 x 0.65). `zoom_lens` is now in the top-level CMake build.

**GitHub page and trailer (PR #9, open, green).** The README now opens with a
23-second 1080p trailer (poster links to `assets/trailer/landscape.mp4`), a
Steam Deck 1280x800 section with the verified frame and numbers, and the
widescreen/zoom before/after captures. The trailer is rendered with
`~/projects/conductor/scripts/render_trailer.py` from
`assets/trailer/trailer.toml` (title card, 4K gate still, level select,
corporate office, final battle, work-in-progress end card); the music is
synthesised by `assets/trailer/make_music.py` and no licensed track is used.
Lifecycle `development`, no store link. All 31 relative README references
resolve.

**Verification.** macOS `ctest` 10/10; omarchy `build-deck` and `build-default`
clean and `ctest` 6/6; `tools/ci/check_mods.sh` 4 plugins; Deck UDATA 0 files
newer than the run, 0 stray processes on Mac/omarchy/Deck. The deployed Deck
binary md5 is `a13be7fe73b394a71965f71c96be4fa1`.

**Open work.** PR #8 and #9 are green and waiting to merge; PR #3 and #4 are
superseded by #6 and can be closed. Steam packaging (appid/depots/Steam Linux
Runtime), the Windows host port, and a fresh 4K macOS benchmark are untouched.

## Current Status — gallery, HUD, and the scene gate (2026-12-06)

The 2026-12-07 section above supersedes this one and the sections below; those
are the 2026-12-05 record and their numbers are historical. The Linux 16:10 HUD
and the Mac 4K both-plugin frame remain the latest evidence for that date.

**16:10 HUD (Linux, `Pa1_PrisonArea`).** `ui_x = (4/3) / ws_aspect` is
0.8333 at 1.6 and is applied only to the 2D flat program; the 3D VSH
programs stay at 1.0. The first attempt applied it to both and produced the
striped frame; the stripes that remained are the prison's corrugated-metal
texture, visible identically in the CPU baseline. At 1600x1000 the run
holds 59.4-59.6 fps with `declined=0`, `gpu_vsh=516123/516123`,
`vsh ok=42 fail=0`; the CPU baseline is 25.5 fps and the VSH path 59.2.
TheDream moves 41.6-59.4 fps; texture decode is 445.3/503.6 ms cumulative,
a level-load cost.

**Mac 4K both.** `pipeline/mod-gallery/mac4k-both.png` is the complete
`shot_scan_00008`, not the truncated 00009: 3,998,298 GPU VSH batches,
60.00 guest fps, `declined=0`, 0 faults, 0 strays. The capture is offscreen,
so `[FBWIN] presented` is 0.00; the guest/vblank rate is the valid number.

**Dutch Angle, current build.** The latest Mac 4K-target pair is
`pipeline/mod-gallery/dutch-latest-before.png` / `dutch-latest-after.png`:
`[PLUGIN] loaded dutch-angle`, 3,714,700 GPU VSH, `declined=0`, present
59.89-60.10 fps (one 49.48 sample during the run). The older 960x720
`dutch-before/after.jpg` from `mod-phase2` is historical.

**Gallery.** `pipeline/mod-gallery/index.html` is local and uncommitted:
four before/after sliders (shoulder, Dutch, CPU/VSH, font), a four-image
same-level quad (4:3 shipped, 100.4° wide, 16:10, 4K both) with a click
lightbox, and 19 images. Headless check: 0 broken, 4 sliders, 4 quad
frames, 0 page errors. The page uses only Escape from Butcher Bay frames.
The old `hud-16x9.png` was a desktop capture with Meridian on the left and
`thedream.png` was the same desktop; neither is referenced now.
`thedream-clean.png` is the Butcher Bay crop; `hud-16x10.png` and
`cpu-baseline.png` are the same prison frame on the two raster paths.

**Function mapping.** Vtable labels are 10,826 of 11,580 (93.49%); 165 classes
are solved and 70 unsolvable, all with unlabelled slots. Seven batches landed: the 621-row
`known_model_slots.csv` labels the `CXR_Model_*` subclasses, the 769-row
`known_slot_labels.csv` labels 601 observed and 168 unobserved slots whose
target already had a settled symbol, a table-end correction removed 152
phantom rows from 20 classes, the override pass added 47 aligned
subclass overrides, and five missing tables were recovered (`CXR_Model_BSP2`
87 slots, plus four 5-slot interfaces) for 107 slots. The vtable total is now
11,580 after four phantom CRPG base rows were trimmed, and five BSP2 overrides
were named from the aligned BSP4 table. The CRPG item block was then filled
for its fifteen descendants (78 slots).
Observed names are now 706 (24.59%) and labels 10,826 (93.49%), with 165 classes solved (71.74%). Twenty-seven wrong
`CXR_VBOperator` labels were corrected after folded bodies proved the earlier
names impossible: eighteen `+0x038` slots are `OnDebugDump` (`0x0034FC10`)
and nine `+0x03C` slots are `UVW_AddTransform` (`0x003496A0`). Twenty-four
classes were completed at their last slots, including four CMWnd subclasses
whose single appended virtual was proved from the declaration and body.
`CXR_Model_FogVolume` is 34 of 34 and the `CWRes_*` family is complete. `coverage.py` now credits a label only when the vtable table has
the matching row; 22 labels on classes without tables no longer count.
`pipeline/omarchy-profile-20261203/mapping-progress-20261206.md` records the
ten-minute progress table. The work is on branch `naming/model-subclass-slots`
and merges through a pull request; `coverage.py --check` passes, 22 naming
tests pass, and the citation audit stands at 3 unresolved and 345 uncited.

**The scene gate fails 1/2.** Running
`python3 tools/mac/verify_scene_ready.py --levels Pa1_PrisonArea Pa1_TheDream`
gave:

- `Pa1_PrisonArea` — captured; 60.0 fps; mean 36.58; diff 21.1.
- `Pa1_TheDream` — `same-level skipped`; the boot was already in
  `pa1_thedream` at about 51.6 s, so the warp is refused and no after frame
  is captured.
- Result: **1/2 transitions captured; the tool exits 1.**

`Pa1_TheDream` is not in `DEFAULT_LEVELS` for the same reason: it is the boot
level, and a warp to the level the guest is already in is refused. The
gallery's TheDream stills are capture-level evidence, not gate-verified
scene stamps; do not present them as the gate. The open work is a boot-level
capture path that writes a scene stamp without a warp. The 13-level picture
set has still not been re-run with the stamp. The gallery's "60 fps" numbers
are capture numbers, not the Playability gate (`tools/benchmark_gameplay.py`:
30 samples >= 59.5 fps, live audio and pad); that gate has not been run.

## Current Status — strict Hor+ 16:10 as an external plugin (2026-12-05)

`widescreen_16x10` left the host binary.  It is now
`mods/widescreen-16x10/widescreen_16x10.c`, a CMake `MODULE` that links no game
symbols and replaces `wclient_render_modify_viewport` (`0x0022A6D0`) through
`EfbbModApi` v1.  The hook keeps the shipped vertical framing and writes the
horizontal FOV from the old and new aspect
(`tan(new/2) = tan(old/2) * new_aspect / old_aspect`), with the aspect
configurable through `RECOMP_WS_ASPECT` (default 1.6).

The host renderer uses the same variable: `1920x1200` internal at 1.6, a 1.6
presenter aspect, and an NDC-x scale of `(4/3)/aspect` in the shared Metal
vertex shaders so the 2D HUD sits unstretched in a centred 4:3 safe area.

A manifest may name a hook target three ways: a reviewed per-function label
(`cwclient_mod_render_get_camera`), a `Class::Method` vtable slot
(`CTextureContext::GetName`), or a raw guest VA.  `scripts/gen_hook_symbols.py`
now merges both label sources, so the table carries 10,996 entries: the 1,223
per-function symbols plus 9,773 `Class::Method` names.  A name that would resolve
to more than one address (a C++ overload) is deliberately absent, and a
per-function symbol wins a clash; `tools/function_names/tests/test_hook_symbols.py`
pins that.  A
same-boot pair at `Pa1_TheDream` is in `pipeline/mod-widescreen-horplus/`:
17.35% total pixel change, 5.58% inside the central 4:3 window, 82.7%/69.7% in
the new side bands, HUD bbox width and y identical, 60.44 fps after the flip,
0 faults, 0 strays, ctest 10/10.

The third external plugin, `mods/shoulder-cam`, replaces
`cwclient_mod_render_get_camera` (`0x00188870`) and translates the
camera-to-world matrix by `right 0.75, up 0.25` world units
(`RECOMP_CAM_RIGHT/UP/FORWARD`).  Its isolated Mac pair is in
`pipeline/mod-shoulder-cam/`: 9.18% pixel change, the 2D HUD unchanged,
60.13 fps after the flip, 0 faults, 0 strays.  The first version checked its
gate with `access(2)` on every camera call and held the guest at 44.9 fps;
re-reading the gate every 64 calls restored 60 fps.

On omarchy, the latest tree builds as `build-default` and reaches the
`Pa1_PrisonArea` tutorial with the player view and the "Info" HUD
(`pipeline/omarchy-gameplay/gameplay.png`).  The simulated rate is 30-33 fps
windowed, 18-19 fps at 1600x1000, and 6.0 fps in the `Pa1_TheDream` opening.
The 20 s per-thread profile in `pipeline/omarchy-gameplay/cpu-profile.md` is
`nv2a` 87% of one core, `guest` 14%, and 16 `raster` threads 19%; the CPU vertex
transform is 1.15-1.23 s of every 2 s and texture decode 0.67 s, while
`gpu_vsh=0`.  The highest-leverage fix is to make the GPU vertex-shader path
actually draw; the fullscreen CPU raster decline is the next.

## Current Status — Linux desktop GL, function map and mod overlay (2026-12-05)

The Mac path below is unchanged. This section is the state of the second front: the
Linux desktop OpenGL renderer, the function-naming pipeline and the mod overlay.

| Area | State |
|---|---|
| Linux crash | Fixed (`87fd4df`). The fault was ours: `sync_depth()` wrote a 640×480 export into a 926,720-byte buffer, and a strided upload left `GL_UNPACK_ROW_LENGTH` at 1280. An 85 s in-level run with `RECOMP_NV2A_FIXED_DEPTH=1` logged no faults, no Mesa errors and no ordered-path draws |
| Linux speed | Deferred colour and visibility are the desktop-GL default (`16a710a`). `Pa1_TheDream` moved from about 2 to about 7.5 scene updates per second on the RX 6600 XT. The target is 60; that work is open |
| Display correctness | The first deferral default was wired wrong: the surface-sync hook was registered only when the environment variable was set, so the window showed stale guest RAM (2,112 scanout requests, 0 published frames). `16a710a` seeds the variables before registration. The level now renders correctly |
| Gameplay verification | The captures show the level's opening sequence (corridor, Riddick, two guards). Player control has not been demonstrated, so the frame rate is a render rate, not a gameplay measurement |
| Function naming | 694 of 2,871 observed functions named (24.17%); 1,212 rows in the table; 9,937 of 11,580 class entries labelled (85.81%); 85 classes solved; 145 unsolvable; all 2,178 unnamed observed functions reviewed with written reasons |
| Mod overlay | Single-folder mode and a multi-mod loader with `mod.ini` manifests, priority, `load_order.txt` and conflict logging. The first visible mod (font swap on the title screen) is proven by two screenshots |
| Tests | 22 naming tests pass; the standalone mod overlay test prints `OK (0 failures)` |

Recent commits: `16a710a` (deferred default + sync hook), `0c90b47` (crash-free fixed-depth evidence),
`21a1438` (class table refresh), `eaa1f24` (multi-mod loader), `da9dbc1` (first visible mod),
`481545a` (POSIX hook), `87fd4df` (Linux crash), plus the naming passes below.

### Linux bench: omarchy

- Host: `omarchy-ts` over Tailscale (the plain `omarchy` ssh alias cannot resolve `omarchy.local`).
  RX 6600 XT, Mesa 26.2.2, desktop GL 4.6 Core Profile, Hyprland on Wayland.
- Checkout: `/home/ian/projects/escape-from-butcher-bay` with `game_files/`.
  Builds: `build-overlay` (current), `build-perf` (`-pg` profile build), `build-default` (older).
- Build (the fleet hook requires the prefix, see `BUILDFLEET_LOCAL`):

```sh
ssh omarchy-ts
cd /home/ian/projects/escape-from-butcher-bay
BUILDFLEET_LOCAL=1 cmake --build build-overlay --parallel 1
```

- Run in-level with the hotkey file. Append the warp line after the game is up:

```sh
HOME=/tmp/efbb-home XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 \
  RECOMP_NV2A_FIXED_DEPTH=1 RECOMP_HOTKEY_LIVE=/tmp/hotkeys.txt \
  timeout 110 ./build-overlay/EscapeFromButcherBay > /tmp/run.log 2>&1 &
sleep 35; echo "warp:Pa1_TheDream" >> /tmp/hotkeys.txt
XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 grim /tmp/frame.png
```

- The window title's `present 60.0` is the display loop refreshing the last frame.
  The real number is `[PB] present … content … fps` with `RECOMP_PB_TIMING=1` for the
  per-phase timers and rejection histogram, and `RECOMP_NV2A_SCANOUT_TRACE=1` for the
  scanout flush and miss lines.
- `RECOMP_NV2A_DEFER_COLOR=0` and `RECOMP_NV2A_DEFER_VISIBILITY=0` restore the old
  immediate-publication behavior.
- Do not run two instances. Check for strays with `ps -eo pid,args | awk '$2=="./build-overlay/EscapeFromButcherBay"'`;
  `pgrep -f` also matches the shell that launched it.

### Function naming and mod overlay commands

```sh
python3 tools/function_names/coverage.py          # counts, dispositions, audits
python3 tools/function_names/coverage.py --check  # exits non-zero on inconsistency
python3 tools/function_names/audit_names.py       # citation audit
for f in tools/function_names/tests/test_*.py; do python3 "$f"; done

/usr/bin/clang -std=c11 -I src -o /tmp/test_mod_overlay tests/test_mod_overlay.c \
    src/mod_overlay.c src/mod_catalog.c && /tmp/test_mod_overlay
```

Mod overlay: `RECOMP_MOD_OVERLAY=<dir>` serves one overlay directory;
`RECOMP_MODS_DIR=<dir>` (or a `mods/` folder beside the executable) loads
`<dir>/<name>/mod.ini` plus `files/`. Both are read-only and refuse directory opens.

### Evidence

- `pipeline/omarchy-profile-20261203/coverage-20261205.md` — naming coverage and class status.
- `pipeline/omarchy-fixeddepth-20261204/inlevel-fixed-depth-20261205.md` — crash-free run.
- `pipeline/omarchy-fixeddepth-20261204/deferred-sync-bug-20261205.md` — the stale-window bug,
  with the two frames.
- `pipeline/mod-overlay/first-visible-mod/` — the font swap and both crops.
- `docs/MOD_ENGINE_RESEARCH.md` — overlay design and verification.

## Current Status — macOS Apple Silicon (2026-11-26)

**Playable at locked 4K 60.00 FPS on Apple M4 Max with macOS Game Mode active**, native Metal NV2A backend, MetalFX 4K spatial upscaling, CAS sharpening, optional macOS XDR/EDR HDR output (`RGBA16Float` Extended Linear sRGB), dynamic light-aware Hybrid Metal Ray-Traced Shadows, zero-spill 2D UI isolation, native macOS Mouse + Keyboard FPS controls, instant-switching HD PlayStation & Computer (PC) button/diagram glyphs, persistent live Native-4K OSD/hotkeys, click-free 6×1024 CoreAudio output, and a fully self-contained `/Applications/Escape from Butcher Bay.app` bundle.

- **Git state:** `main` (pushed to `github.com/itrimble/escape-from-butcher-bay`, clean source-only history excluding `game_files/`, `src/recomp/gen/`, `src/recomp_missing_entries.c`, and `pipeline/fps60-saves/`). Recent milestones:
  - `52996c6` — Native Metal NV2A backend, 4K `MTLFXSpatialScaler` + CAS presenter, Hybrid RT shadows
  - `5ccf759` — Decoupled `QOS_CLASS_USER_INTERACTIVE` presenter pthread, late-latching, 500 Hz main-thread input polling
  - `63a03fd` — Native Retina windowed scaling, macOS Fullscreen Space hotkeys, PS4 HIDAPI enhanced mode & BT rumble dedup
  - `2f2ffcb` — Direct arm64 Mach-O `CFBundleExecutable` with `macos_bundle_bootstrap()` so Apple `gamepolicyd` activates `Game Mode: On`
  - `f3f6d69` — Tracks 2, 3, 4 & PlayStation/Computer glyphs (dynamic RT lights, 2D UI isolation, PlayStation+PC HD glyphs & `GUI_Controller01` diagrams, native macOS MKB controls, radial stick tuning, Native-4K CoreGraphics OSD + live hotkeys, CoreAudio fade-in ramp, self-contained `.app` with embedded Frameworks)
  - Polish pass 1–3 — instant Bluetooth connect glyph switch + toast, `settings.ini` persistence for all live hotkeys & sensitivity (`Shift+F7`/`F8`), full `.xtc` glyph audit (100% of game controller/button textures covered), fixed Kelvin `ADD`/`MAD` + 1-hop `MOV` dynamic RT light extraction, optional XDR/EDR HDR display mode (`Shift+F5`), 6×1024 CoreAudio buffer cushion + silence pre-prime, updated `input_sdl_hotplug` + new `input_mkb_tuning` unit tests (9/9 passing across 7 suites)
- **Local ignored files (kept on disk, never committed):** `game_files/` (local disc files), `src/recomp/gen/` and `src/recomp_missing_entries.c` (generated guest C lifted from `default.xbe`), `pipeline/fps60-saves/` (local Xbox save partitions).

### Quick Build, Run, Package & Test

```sh
# 1. Stop any running instance before relinking
pkill -f EscapeFromButcherBay 2>/dev/null || true

# 2. Incremental local single-job build (do NOT use Build Fleet)
BUILDFLEET_LOCAL=1 cmake --build /tmp/efbb-mac-build --parallel 1
cp /tmp/efbb-mac-build/EscapeFromButcherBay build/EscapeFromButcherBay.macos

# 3. Package self-contained /Applications/Escape from Butcher Bay.app (embeds 4 dylibs + deep ad-hoc sign)
BUILDFLEET_LOCAL=1 ./tools/mac/make-mac-app.sh

# 4. Launch packaged app (optional --metal-hud / --metal-hud-log)
open "/Applications/Escape from Butcher Bay.app" --args --metal-hud

# 5. Offline diagnostics
/tmp/efbb-mac-build/EscapeFromButcherBay --probe-gpu
/tmp/efbb-mac-build/EscapeFromButcherBay --dump-glyphs /tmp/glyphs-preview

# 6. Toolkit C regression suites (9/9 tests passing across 7 suites)
for t in fb_window_shutdown input_keyboard_sdl input_sdl_hotplug input_mkb_tuning nv2a_ffp_backend apu_phys nv2a_pb_walk; do
    BUILDFLEET_LOCAL=1 cmake -S "xboxrecomp/tests/$t" -B "/tmp/efbb-test-$t" -G Ninja -DCMAKE_BUILD_TYPE=Release
    BUILDFLEET_LOCAL=1 cmake --build "/tmp/efbb-test-$t" --parallel 1
    ctest --test-dir "/tmp/efbb-test-$t" --output-on-failure
done
```

### Live Hotkeys & Controls (All Toggles Auto-Saved to `settings.ini`)

| Hotkey | Action |
|---|---|
| `F5` / `Shift+F5` | Toggle Hybrid RT Shadows / Toggle macOS XDR EDR HDR Output |
| `F6` | Toggle MetalFX 4K Spatial Upscaling |
| `F7` | Cycle CAS Sharpness (`Off` → `0.35` → `0.55` → `0.80`) |
| `F8` | Toggle Procedural Micro-Detail |
| `Shift+F7` / `Shift+F8` | Decrease / Increase Active Aim Sensitivity (Mouse or Controller Stick, ±0.10×) |
| `F9` / Left-Click | Lock / Release Mouse + Keyboard FPS Capture |
| `F10` | Toggle Native-4K Live Settings & Controls Overlay |
| `F11` / `Cmd+F` / `Alt+Enter` | Toggle macOS Fullscreen Space (`Game Mode: On`) |
| `F12` | Cycle Button Glyphs (`Auto` → `PlayStation` → `Computer (PC)` → `Xbox`) |
| `Shift+F12` | Toggle Aspect Ratio (`16:9 Hor+` ↔ `4:3`) |

- **Computer (PC) MKB layout (`xboxrecomp/src/input/mkb_input_sdl.c`, matches `Config_Xbox_1.mpp`)**: `WASD` Move, Mouse Look (captured via `F9`/click), `LMB` Primary Fire/Punch (`RT`), `RMB` Secondary Fire/Block (`LT`), `Space` Jump/Menu Select (`A`), `R`/`Backspace` Reload/Menu Back (`B`), `E` Use/Interact (`X`), `Q`/Wheel Next Weapon (`Y`), `Z`/`MMB` Zoom (`Black`), `F`/`Mouse X1` Flashlight (`White`), `C`/`Ctrl` Crouch/Stealth (`L3`), `V`/`Shift` Nightvision/Eyeshine (`R3`), `Tab` Objectives (`Back`), `Esc`/`Enter` Pause/Start (`Start`), Arrow Keys D-Pad. Auto-releases mouse capture on focus loss or gamepad activity.
- **PlayStation / Xbox / PC Auto-Glyph Switching**: Default `Auto` mode detects Sony controllers (`SDL_CONTROLLER_TYPE_PS3/PS4/PS5` or vendor `0x054C`) → **PlayStation** (`✕ ○ □ △` + DualShock diagram), non-Sony gamepads → **Xbox** (original Xbox icons & controller diagram), and keyboard/mouse input → **Computer (PC)** (`SPC R E Q` keycaps + Keyboard/Mouse diagram). Powering on / pairing a PS4 or Xbox controller mid-session switches glyphs **immediately** upon connect and displays a Native-4K toast notification (`Controller Connected: ...`). Full audit across all `game_files/Content/**/*.xtc` archives confirmed these 5 textures (`GUI_Button_{A,B,X,Y}_32` and `GUI_Controller01`) are the complete set of controller/button prompt assets in the game.

### Configuration (`settings.ini` & Environment Overrides)

| `settings.ini` key | Environment variable | Default | Purpose |
|---|---|---|---|
| `backend` | `RECOMP_NV2A_BACKEND` | `metal` | `metal` or `gl` (CGL fallback) |
| `widescreen` | `RECOMP_WIDESCREEN` | `1` | `1` = 16:9 Hor+ (`1920×1080` → 4K), `0` = 4:3 (`1920×1440` → `2880×2160`) |
| `msaaSampleCount` | `RECOMP_MSAA` | `4` | `1`, `2`, or `4` |
| `maxAnisotropy` | `RECOMP_MAX_ANISO` | `16` | `1..16` |
| `enableMetalFXSpatial` | `RECOMP_METALFX` | `1` | `MTLFXSpatialScaler` upscaling |
| `enableCAS` / `casSharpness` | `RECOMP_CAS` / `RECOMP_CAS_SHARPNESS` | `1` / `0.55` | Contrast Adaptive Sharpening |
| `enableProceduralDetail` | `RECOMP_PROCEDURAL_DETAIL` | `1` | Distance-faded surface micro-detail |
| `enableHybridRTShadows` / `rtShadowStrength` | `RECOMP_HYBRID_RT` / `RECOMP_RT_SHADOW_STRENGTH` | `1` / `0.38` | Dynamic light-aware Metal RT shadows |
| `enableHDRDisplay` | `RECOMP_HDR_DISPLAY` | `0` | `1` = macOS XDR/EDR `RGBA16Float` Extended Linear sRGB (`Shift+F5`) |
| `target4KPresent` | `RECOMP_TARGET_4K` | `0` | `0` = native Retina windowed / 4K fullscreen; `1` = force 4K in windows |
| `metalDrawableCount` | `RECOMP_METAL_DRAWABLES` | `3` | `2` or `3` (with `RECOMP_PRESENT_VSYNC=0` default on Metal) |
| `glyphStyle` | `RECOMP_GLYPHS` | `auto` | `auto`, `ps`, `pc`, or `xbox` |
| `stickDeadzone` / `stickCurve` / `stickSensitivity` | `RECOMP_STICK_DEADZONE` / `_CURVE` / `_SENS` | `0.08` / `1.0` / `1.0` | Radial stick shaping (`llround` precision; eliminates DS4 idle drift) |
| `mkbSensitivity` / `mkbInvertY` | `RECOMP_MKB_SENS` / `RECOMP_MKB_INVERT_Y` | `1.0` / `0` | Mouse aim sensitivity & Y-inversion (`RECOMP_MKB=0` disables MKB) |

### Architecture Summary — Tracks 2, 3, 4, Glyphs & Polish (2026-11-25–26)

- **Dynamic Light-Aware Hybrid RT Shadows & Zero-Spill 2D UI Isolation (`src/nv2a_metal_rt.{h,mm}`, `src/nv2a_metal.mm`, `src/metal_present.{h,mm}`)**:
  - One-time Kelvin VSH analysis (`detect_vsh_light_const()`) decodes Kelvin `ADD` (`mac == 3`, slots 0 & 2), `MAD` (`mac == 4`), and 1-hop `MOV` (`mac == 1`) temp register provenance to identify per-light object-space light constant registers (`c[k]`) on lighting and shadow-volume passes, transforming up to 4 dominant view-space point/spot lights per frame into `rt_shadow_trace_cs` (bounded 1-ray-per-pixel trace with smooth fallback to the world-locked directional key light).
  - Screen-space 2D HUD/UI bounding rects (`MetalUiRect[32]`) are coalesced per frame without splitting the 4× MSAA render pass (zero TBDR tile spills), skipping Hybrid RT darkening in `prescale_fs` and softening CAS sharpening to `0.18×` inside UI/text/glyph regions in `cas_present_fs`.
  - Optional XDR/EDR HDR display output (`Shift+F5` / `RECOMP_HDR_DISPLAY=1`) configures `CAMetalLayer` with `MTLPixelFormatRGBA16Float`, `wantsExtendedDynamicRangeContent = YES`, and `kCGColorSpaceExtendedLinearSRGB`, smoothly boosting bright 3D highlights above `0.72` luminance up to `1.85×` SDR white while keeping 2D HUD and Native-4K CoreGraphics OSD at clean reference luminance.
- **Procedural HD PlayStation & Computer (PC) Button Glyphs + Controls Diagrams (`src/nv2a_glyphs.{h,mm}`, `src/nv2a_metal.mm`)**:
  - Matches Riddick's exact `GUI.xtc` mip-0 FNV-1a hashes (`GUI_Button_A/B/X/Y_32`: `0x84e36b39eca09b5f`, `0x019d7efa3e89e12b`, `0x50b8192c76a58c9b`, `0x86531afa3f9db02c`; `GUI_Controller01`: `0x175b20c98aa894ff`) and swaps them live at texture-bind time with mipmapped HD CoreGraphics/CoreText textures (`128×128` button domes/keycaps + `1024×512` DualShock and Keyboard+Mouse diagrams aligned to all 15 `CubeWnd.xcr` boxes).
- **Native-4K CoreGraphics OSD, Persistent Settings & Live Hotkeys (`src/nv2a_glyphs.mm`, `src/nv2a_render_config.{h,c}`, `src/metal_present.mm`, `src/main.c`, `xboxrecomp/src/video/{video_player.h,fb_present_sdl.c}`)**:
  - Premultiplied-alpha CoreGraphics OSD & 2.6 s fading Toast Banner composited at native 4K/Retina resolution inside the final `CAMetalLayer` pass after CAS (re-rendered only on state/text change; SDR and HDR-linearized PSOs precompiled).
  - `nv2a_render_config_save()` persists live hotkey changes atomically to `settings.ini` while preserving `window_mode`, `window_w`, `window_h`, and any user-defined keys.
  - `macos_bundle_bootstrap()` in `src/main.c` only redirects stdout/stderr to `~/Library/Application Support/ButcherBayRecomp/logs/ButcherBay-latest.log` when launched from Finder/LaunchServices (preserving CLI `> log` redirects).
- **Audio Cushion, Anti-Pop Recovery & Self-Contained `.app` Bundle (`xboxrecomp/src/apu/apu_sdl2.c`, `src/main.c`, `tools/mac/make-mac-app.sh`)**:
  - macOS defaults to `6 × 1024` CoreAudio buffers (`128 ms` max / `64 ms` low mark), pre-primes 2 buffers of silence on `xa2_init()`, and applies a 64-sample (`1.33 ms`) linear fade-in ramp after any underrun or pause drain.
  - `tools/mac/make-mac-app.sh` embeds `libcrypto.4.dylib`, `libepoxy.0.dylib`, `libSDL2-2.0.0.dylib`, and `libSDL3.0.dylib` (+ `libSDL3.dylib`) into `Contents/Frameworks/` with `@executable_path/../Frameworks/` & `@loader_path/` install names and deep ad-hoc code signing (verified 0 `/opt/homebrew` refs; removed obsolete `tools/mac/launch`).

### Verification Evidence (2026-11-26)

- **C Regression Tests (9/9 passed across 7 suites)**: `fb_window_shutdown` 1/1, `input_keyboard_sdl` 1/1, `input_sdl_hotplug` 1/1 (updated for main-thread snapshot + PS4 family/toast + radial deadzone/rounding), `input_mkb_tuning` 1/1 (MKB bindings, mouse capture, invert-Y, focus release, auto-glyph), `nv2a_ffp_backend` 3/3, `apu_phys` 1/1, `nv2a_pb_walk` 1/1.
- **Self-Contained `.app` Bundle**: `otool -L` confirms 0 non-system `/opt/homebrew` references; `codesign --verify --deep --strict` valid; `--probe-gpu` and `--dump-glyphs` pass cleanly; all 10 PlayStation and Computer glyph PNGs visually verified.
- **Live 13-Minute Playtest (`ButcherBay-latest.log`)**: `46,200` VBlanks, `4,148,763` GPU draws, `0` declined, `0` late acks, locked `16.7–16.7 ms` (60.00 FPS), seamless 4K fullscreen ↔ Retina windowed switching and MKB capture.
- **Live 75 s Verification (`pipeline/polish-1-3-verify.log`, `RECOMP_HDR_DISPLAY=1`)**: `6 × 1024` CoreAudio (`128.0 ms` max), locked **`59.88–60.00 fps`**, `publish->commit avg=0.06 ms (max 0.09 ms)`, `nextDrawable avg=0.01 ms (max 0.02 ms)`, `skipped_stale=0`, `0` shader/PSO/Metal errors.

### Level Switching and Scene Verification (2026-11-30)

- **What the guest actually says.** `Command_ChangeMap` fires when the guest *asks* for a
  map change, so the old `[WARP] active map` line was a request, not a load. The host now
  reads two pieces of the guest's own state: the map name in the level object at
  `CGameContext+0x128` → `+0x21C`, and the engine's level-load reference count at
  `CGameContext+0x14C` (incremented by `sub_00022660`, decremented by `sub_000226B0`). A
  switch is ready when the engine names the requested level **and** that count is back at
  zero, which lands about 15 guest frames before the new scene's first frame.
- **Signal shape.** `[WARP] map request -> <level> (req <n>)` and
  `[WARP] scene ready -> <level> (req <n>) frame <f>`. Requests carry an id, so evidence
  from one transition cannot be attributed to another. A request the engine honours
  differently reports `scene mismatch`, one that never completes reports `scene timeout`,
  one a newer request overtakes reports `scene superseded`.
- **Checked against the picture.** `tools/mac/verify_scene_ready.py` boots once per level,
  frames the scene it is leaving, switches, waits for the scene-ready line for that request,
  lets the scene settle, and frames the scene it arrived at. A frame counts only after two
  consecutive lit snapshots, so a frame caught mid-fade is not mistaken for a settled
  scene. Evidence: `pipeline/level-scene-signal-20261130/visual-verify/`.
- **Result.** 12 of 13 scene-ready transitions landed on the requested level's geometry;
  8 of the 9 with a reference frame match it essentially frame for frame.
- **Three corrections to the earlier record.** `I1_Abbott` is a false pass: the guest
  reports the scene ready and then the presentation collapses to 0 fps and never recovers,
  so the switcher's single-lit-frame check had scored a door close-up captured mid-load as a
  success. `Pa1_Infirmary` does load in an isolated boot. `Pa2_PrisonExit` and `Pa2_Rail`
  render geometry, though `Pa2_Rail` comes up far too bright.
- **One boot per level.** Driving all thirteen through a single boot wedged the guest:
  asked to switch to the level it was already in, the next load never finished and nothing
  was presented. `queue_level_locked` now refuses that request and logs
  `[WARP] same-level warp ignored`. The first warp of a boot, before any level name can be
  read, is still sent.
- **Host stamp.** Each presented snapshot now gets a 72-byte `snap_NNN.stamp` written by
  the Metal presenter from a record the guest thread publishes every Simulate frame:
  level name (`CGameContext+0x128` → `+0x21C`), load refcount (`+0x14C`), request id, and
  how many frames have been presented since that request became ready. The 8-byte GPU
  frame marker is unchanged. `verify_scene_ready.py` fails the process when the stamp is
  missing, not ready, the load count is not zero, the name disagrees, `post` is still 0,
  or presented fps falls to 0 after the scene-ready line and does not recover. The
  2026-11-30 picture set was not re-run after this check was added.
- **`changemap` and `warp:` are different commands.** `warp:` queues
  `deferredscript "cg_clearmenus; pause 0; campaignmap \"LEVEL\""` and `ConExecute`s it.
  `campaignmap` is `sub_00013A00`: one string, writes `DEFAULTGAME` through vtable+0x124
  on `this+0x40` using the literal `campaign`, then console-executes a second string
  (vtable+0x88). It does not take an integer. The coverage sweep fires
  `changemap "LEVEL", 0` from a pad bind, with no deferred script, no menu clear and no
  `pause 0`. `changemap` is `sub_00029480`: string plus integer, parsed with `%i`, then
  `sub_000200E0` after vtable+0x24. The integer is a real second argument
  (spawn/checkpoint-style). Coverage passes 0. One checkpoint path hardcodes
  `changemap ".", 4`. What that integer selects inside `sub_000200E0` was not read
  line by line.
- **`I1_Abbott` dies after scene ready, on both paths.** The warp log reports scene ready
  at guest frame 1927, then `sub_00306F20` at `0x003073A6` indirect-calls through a
  zeroed script object. The target `0xBEEF0001` is not code, the call is skipped, and
  presented, guest and fresh fps go to 0 and stay there. The changemap smoke log also
  recorded 0 fps after the package opened. The stall is that script object, not which
  command asked for the load. Whether `0xBEEF0001` was planted by the host bridge or was
  leftover guest state is not established. The new 0 fps check is what fails this level
  without a person looking at the picture.
- **`Pa2_PrisonExit` and `Pa2_Rail` diverge by entry command.** Changemap coverage:
  black frames at about 60 fps, mean luminance about 0.4, so presentation was alive and
  the picture was black. `campaignmap`: geometry, PrisonExit mean about 38, Rail mean
  130.89 with std 67.06, and fps stayed near 60 through the 3 second settle. Rail is
  high-key geometry, not a one-frame white fade. Which of the command differences makes
  it that bright, versus a Metal lighting fault, was not settled. No paired A/B was run,
  and the harness does not fail Rail for brightness.
- **Still open.** 26 of the 39 shipped packages have not been through the visual check.
  The 13-level picture set was not captured again with the stamp in place. Rail's
  exposure and the exact meaning of `changemap`'s integer are still unexplained.

### Remaining Optional Follow-Up

- **Full campaign playthrough**: Play through deeper Butcher Bay chapters (Single Max, Courtyard riot, Pit/Dwellers, Tower 17, Mining Core, Heavy Guard mech) to verify zero late-game VSH/combiner, shadow-volume, cutscene, or checkpoint edge cases.

---

## macOS, M4 Max — Native Metal 4K 60 FPS + MetalFX + CAS + Hybrid RT (2026-11-23)

The macOS build now defaults to a **native Apple Metal NV2A backend** with a
direct triple-buffered 4K `CAMetalLayer` presenter (`MTLFXSpatialScaler` +
Contrast Adaptive Sharpening + procedural micro-detail + optional Hybrid Metal
Ray-Traced Shadow pass) while preserving the CGL OpenGL 4.1 backend intact as
an A/B fallback (`RECOMP_NV2A_BACKEND=gl`).

**Architecture & New Modules:**
- **`src/nv2a_render_config.{h,c}`**: Centralized feature flags loaded from
  `settings.ini` and overridable via environment variables:
  - `RECOMP_NV2A_BACKEND=metal|gl` (`backend = metal|gl`)
  - `RECOMP_WIDESCREEN=1|0` (`widescreen = 1|0`; default `1` → 16:9 Hor+ `1920×1080` → `3840×2160` 4K; `0` → 4:3 `1920×1440` → `2880×2160` 4K, strictly respecting Starbreeze's `<= 2048px` internal width projection cap)
  - `RECOMP_INTERNAL_SCALE=1..3` (`internal_scale`, default `3`)
  - `RECOMP_MSAA=1|2|4` (`msaaSampleCount`, default `4`)
  - `RECOMP_MAX_ANISO=1..16` (`maxAnisotropy`, default `16`)
  - `RECOMP_HDR_FBO=1|0` (`hdrOffscreen`, default `1` → `MTLPixelFormatRGBA16Float`)
  - `RECOMP_METALFX=1|0` (`enableMetalFXSpatial`, default `1`)
  - `RECOMP_CAS=1|0` + `RECOMP_CAS_SHARPNESS=0..1` (`enableCAS`, `casSharpness`, default `1` / `0.55`)
  - `RECOMP_PROCEDURAL_DETAIL=1|0` + `RECOMP_DETAIL_STRENGTH/SCALE/FADE_NEAR/FADE_FAR` (`enableProceduralDetail`, default `1` / `0.045`)
  - `RECOMP_HYBRID_RT=1|0` + `RECOMP_RT_SHADOW_STRENGTH=0..1` (`enableHybridRTShadows`, `rtShadowStrength`, default `1` / `0.38`)
  - `RECOMP_SHADOW_DEPTH_BIAS` / `RECOMP_SHADOW_SLOPE_BIAS` (default `+1.5, +0.5`)
- **`src/nv2a_vsh_msl.{h,c}` & `src/nv2a_combiner_msl.{h,c}`**: Kelvin VSH and
  register-combiner/texture-shader translators targeting MSL 3.1 with
  Programmable Vertex Pulling (PVP), native `[0.0, 1.0]` NDC depth, top-down Y,
  shadow-volume near-cap protection, true RGBA throughout, safe normal
  re-normalization, negative LOD bias (`-0.35`) for MetalFX input, and
  distance/luminance-masked procedural micro-detail (disabled on 2D/UI draws).
- **`src/nv2a_metal.{h,mm}`**: Full `nv2a_backend.h` Metal implementation using
  `MTLPixelFormatDepth32Float_Stencil8` + `MTLDepthClipModeClamp` + hardware
  depth bias, `4× MSAA` (`MTLStorageModePrivate` + `StoreAndMultisampleResolve`
  + `MTLMultisampleDepthResolveFilterMin`), full guest mipmap chain uploads +
  GPU mipmap generation + 16× anisotropic trilinear samplers, coalesced
  `MTLRenderCommandEncoder`, 3-slot VBO/IBO/Uniform rings with 2-way VBO slice
  dedup, async `MTLVisibilityResultModeCounting` occlusion queries, and a
  zero-readback 3-slot GPU present ring.
- **`src/nv2a_metal_rt.{h,mm}`**: Optional Hybrid Metal Ray-Traced Shadow pass
  (`MTLDevice.supportsRaytracing` gated). Caches 256 LRU `MTLPrimitiveAccelerationStructure`
  (BLAS) entries from live opaque 3D draws, builds a per-frame view-space
  `MTLInstanceAccelerationStructure` (TLAS) directly from Starbreeze's rigid
  `c[4..6]` object-to-view matrices, traces half-resolution world-locked
  shadow rays against resolved `Depth32Float_Stencil8` with min-diff normal
  reconstruction and distance-scaled bias, softens via 3×3 depth-aware bilateral
  compute, and outputs a triple-buffered `R8Unorm` mask composited onto lit
  pixels only (no stencil double-darkening) prior to `MTLFXSpatialScaler`.
- **`src/metal_present.{h,mm}` & `xboxrecomp/src/video/{video_player.h,fb_present_sdl.c,host_window.h}`**:
  Dedicated low-latency `QOS_CLASS_USER_INTERACTIVE` Metal presenter pthread
  with late-latching (`[layer nextDrawable]` acquired off the SDL main thread
  before latching the newest published frame, `maximumDrawableCount = 3` /
  `RECOMP_METAL_DRAWABLES=2|3`, immediate WindowServer mailbox handoff
  `RECOMP_PRESENT_VSYNC=0` default on Metal while the guest stays strictly
  VBlank-paced at 60.00 Hz, zero per-frame `waitUntilCompleted()`), executing
  PreScale+RT Composite → `MTLFXSpatialScaler` → CAS + CRT-to-sRGB gamma lift →
  aspect-fit present. Windowed mode defaults to native Retina backing resolution
  (`RECOMP_TARGET_4K=0`, e.g., `1920×1080 → 2560×1440` MetalFX in a `1280×720`
  window, cutting WindowServer compositing load ~55%) while fullscreen
  automatically scales up to full `3840×2160` 4K (`RECOMP_TARGET_4K=1` forces
  4K supersampling in smaller windows). `F11`, `Alt+Enter`, or `Cmd+F` toggles
  macOS Fullscreen Space (`SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES=1`, activating
  Game Mode + Direct scanout), and `SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE=1` +
  rumble deduplication eliminate PS4 HIDAPI poll spikes and redundant Bluetooth
  output traffic. Decoupling presentation from the SDL main thread lets
  `fb_present_sdl.c` and `xboxrecomp/src/input/xinput_device.c` poll controller
  and keyboard state at <= 2 ms (500 Hz+) with throttled hotplug rescans,
  eliminating main-thread `nextDrawable` input starvation and CoreAnimation
  double-VSync frame queuing (`publish->commit` avg `0.11–0.14 ms`,
  `nextDrawable` avg `0.02 ms`, locked `59.94–60.00 fps` with `0` steady-state
  dropped frames; see `pipeline/metal-lat-d3-vsync0-20261123.log`). `host_window_save()`
  now preserves renderer keys in `settings.ini` across window resizes.
- **Widescreen 480p & macOS Game Mode (`xboxrecomp/src/kernel/{kernel_xbox.c,kernel_hal.c}`, `src/main.c`, `tools/mac/{Info.plist,make-mac-app.sh}`)**:
  Both `ExQueryNonVolatileSetting(XC_VIDEO)` and `AvSendTVEncoderOption(AV_OPTION_QUERY_AVPACK)`
  report `XC_VIDEO_FLAGS_WIDESCREEN | XC_VIDEO_FLAGS_HDTV_480p` when
  `RECOMP_WIDESCREEN=1`. `tools/mac/Info.plist` sets `CFBundleExecutable = EscapeFromButcherBay`
  (direct arm64 Mach-O bundle, with `--metal-hud`, log redirection, and project-root
  discovery built into `macos_bundle_bootstrap()` in `src/main.c`) alongside
  `LSApplicationCategoryType = public.app-category.games`, `LSSupportsGameMode = true`,
  `CFBundleInfoDictionaryVersion = 6.0`, and `CFBundleSupportedPlatforms = [MacOSX]`,
  verified to activate macOS Game Mode (`xcrun gamepolicyctl game-mode status` → `Game mode is on`).

**Verification Evidence (2026-11-23):**
- **Build & Probes**: Clean zero-warning build in `/tmp/efbb-mac-build/EscapeFromButcherBay`,
  packaged to `build/EscapeFromButcherBay.macos` and `/Applications/Escape from Butcher Bay.app`.
  `--probe-gpu` passes for Metal + Hybrid RT (`Apple M4 Max`, `raytracing=YES`,
  `metalfx=YES`, `depth_resolve=YES`), all feature-flag toggles (`4:3`, `metalfx=0`,
  `cas=0`, `detail=0`, `rt=0`, `msaa=1`, `aniso=8`, `hdr=0`), and GL fallback (`RECOMP_NV2A_BACKEND=gl`).
- **Unit Tests**: `nv2a_ffp_backend` 3/3, `apu_phys` 1/1, `nv2a_pb_walk` 1/1 (100%).
- **Live 4K `pa1_thedream` Gameplay + Hybrid RT (`pipeline/metal-stage4-4k-bench-60fps-20261123.log`, `pipeline/metal-stage4-4k-rt-on-20261123.log`)**:
  - `1,612,434` GPU batches drawn, `0` declined, `0` shader/PSO errors, `vblank gap 16.7-16.7 ms` (`ack give-ups 0`, `late acks 0`).
  - Sustained **`presented 60.00 fps, guest 60.00 fps, fresh 60.00 fps`** at `1920×1080 → 3840×2160` 4K (`MTLFXSpatialScaler` + CAS + 4× MSAA + 16× AF + Hybrid RT).
  - Hybrid RT BLAS cache hit rate **99.47%** in steady-state gameplay (`+17,633` hits vs `+93` builds across frames 1500–2100).
  - 4K captures archived in `pipeline/m4max-metal4k-rt-courtyard-20261123.png`, `pipeline/m4max-metal4k-rt-johns-20261123.png`, `pipeline/m4max-metal4k-rt-barbedwire-20261123.png` — zero shadow-volume combing, zero near-plane cap wedges, razor-sharp 16× AF floors and barbed wire, clean 4K UI typography.

---

## macOS, M4 Max — Prior GL/Audio/Wrap Fixes (2026-11-23)

The game boots through the intro XMV cinematics, menus, intro cutscene, and
prison courtyard at a sustained **60 FPS** in windowed Metal with continuous
courtyard floor, clean character lighting/depth, working video playback, clean
sound effects, and zero bottom black band.

**Current work is local and uncommitted.** Build the existing local tree with
`BUILDFLEET_LOCAL=1 cmake --build /tmp/efbb-mac-build --parallel 1` after
stopping only the instance being rebuilt. Do not use Build Fleet for this task.
The local binary `/tmp/efbb-mac-build/EscapeFromButcherBay`,
`build/EscapeFromButcherBay.macos`, and `/Applications/Escape from Butcher Bay.app`
have been updated with the fixes below. Run captures from the project root with
`tools/mac/capture_frames.py`; it clones saves per run. Its defaults are
headless: specify `SDL_VIDEODRIVER=cocoa SDL_RENDER_DRIVER=metal
SDL_AUDIODRIVER=coreaudio RECOMP_FB_WINDOW=1 RECOMP_PRESENT_VSYNC=1` for
windowed Metal measurements. `MTL_HUD_ENABLED=1` enables the Metal HUD.

**Fixed: courtyard black floor band & character Z-fighting.**
1. **Multi-pass viewport/scissor divergence (`src/nv2a_gl.c`, `src/nv2a_vsh_glsl.c`):**
   Riddick renders Pass 1 (Z-prepass) with `SET_SURFACE_CLIP = 640x480+0+0`
   (`GL_LEQUAL`) and Pass 2+ (shadow volumes & lighting) with
   `SET_SURFACE_CLIP = 639x479+0+0` (and narrower local-light clip rects) using
   `GL_EQUAL`. Previously, `use_target()` changed `glViewport` and
   `surface_size` whenever the clip rect changed, causing triangles crossing the
   bottom (`y=479`) clip boundary to interpolate slightly different 24-bit depth
   values across passes and fail `GL_EQUAL` on the foreground floor tile.
   Keeping `glViewport` and `surface_size` fixed at `(target->tex_w, target->tex_h)`,
   enforcing `SET_SURFACE_CLIP_*` via `glScissor`, and adding `invariant gl_Position;`
   to non-TF vertex shaders eliminates the floor band completely (`0/13` frames
   with a `>=8`-row bottom band in `pipeline/m4max-courtyard-fixed-60fps-20261123.png`).
2. **Perspective W-depth enabled by default (`src/nv2a_gl.c`):**
   Riddick sets NV2A `SET_CONTROL0` bit 16 (W-buffering) on 24-bit fixed-point
   zeta surfaces (`z` clusters near `1.65e7..1.67e7` while `w` spans `3000..1.67e7`).
   Perspective W-depth is now enabled by default when depth test or depth write
   is active (`RECOMP_NV2A_W_DEPTH=0` or `RECOMP_NV2A_W_DEPTH_EXPERIMENT=0`
   disables it). This eliminates character Z-fighting speckling while leaving
   depth-disabled 2D/UI draws untouched. Full depth investigation history is in
   `pipeline/depth-investigation-20261123.md`.

**Fixed: sustained 60 FPS & CPU headroom.**
- **Targeted scanout flush (`xboxrecomp/src/kernel/nv2a_pb_exec.c`):**
  `nv2a_pb_present_pcrtc()` now flushes only the presented framebuffer range
  `(va, pitch * h)` instead of `(0, 0)`, cutting per-frame `glReadPixels` from
  5 targets (including 3 bloom buffers) down to 1 and cutting `nv2a_pb_present_pcrtc`
  CPU share from 5.6% to 1.0%.
- **Content-verified 2-way VBO slice cache + attrib state cache + O(1) shader/program hint caches (`src/nv2a_gl.c`):**
  Eliminates ~90–92% of per-draw `glMapBufferRange`/`memcpy`/`glUnmapBuffer`
  calls (`vbo=3426787/3809280`) and redundant `glVertexAttribPointer` / linear
  shader cache scans, plus gates high-frequency GL stats `fprintf` lines on
  `RECOMP_PB_TIMING` / `RECOMP_NV2A_DIAG`.
- **Pushbuffer bulk fast paths & scan gating (`xboxrecomp/src/kernel/nv2a_pb_scan.c`, `nv2a_pb_exec.c`, `nv2a_vsh_interp.c`):**
  Gated `note()` on `RECOMP_PB_SCAN` and added bulk paths for `ARRAY_ELEMENT16`,
  `ARRAY_ELEMENT32`, `INLINE_ARRAY`, and `SET_TRANSFORM_CONSTANT`, cutting
  non-draw `pb_walk_segment` CPU share from 12.7% to 2.8%.
- **Idle backoff on `nv2a_ack_thread` (`xboxrecomp/src/kernel/xbox_memory_layout.c`):**
  Moved `GetTickCount()` behind the trace guard in `framebuffer_probe_tick()`,
  reused `now_ms` when idle, and backed off to 100 µs `nanosleep` after 16
  consecutive idle spins, dropping busy-spin overhead from 41.2% to 0.3% and
  total `nv2a_ack_thread` active CPU from 57.6% to 27.6% (~3.8 ms GPU/frame).

**Fixed: intro XMV cinematics, staticy sound effects, and indoor border-clamp stutters.**
1. **Intro XMV cinematics frozen (`src/nv2a_gl.c`):**
   `upload_source_texture()` omitted linear YUV formats `0x24` (`YUY2`), `0x25`
   (`UYVY`), `0x10`, and `0x13` from `is_linear_2d`. XMV decoded video frames
   hit the `static_fresh` fast path and were not re-hashed/re-uploaded for 240
   epochs (~4 seconds/frame, `content 0.00–0.50 fps`). Adding those formats to
   `is_linear_2d` restores smooth 24–30 fps playback across all five intro XMVs
   (`vug_new.xmv`, `universal_ntsc.xmv`, `tigon.xmv`, `sbz.xmv`, `intro.xmv`).
2. **Staticy sound effects (`xboxrecomp/src/kernel/guest_vmem.{h,c}`, `xboxrecomp/src/apu/{apu_core.c,apu_state.h,apu_vp.c}`):**
   Riddick allocates SFX banks in `NtAllocateVirtualMemory` (`RECOMP_EXT_VMA=1`,
   `0x74xxxxxx`–`0x75xxxxxx`), which `xbox_MmGetPhysicalAddress()` passes
   through unchanged into the APU SGE table. `mcpx_apu_phys()` masked off the
   top nibble (`& 0x0FFFFFFFu`) and wrapped addresses `>= 64 MB` into low RAM
   (`& 0x03FFFFFFu`), decoding XBE `.text` machine code as ADPCM static
   (`rms=20,000..32,520`). Added lock-free `guest_vmem_page_committed()` and
   resolved committed `guest_vmem` pages in `mcpx_apu_phys()` /
   `mcpx_apu_phys_class()` before masking. Also fixed `hrtf_filter_set_target_params()`
   (`break` → `continue` so channel 1 HRIR normalization is not skipped) and
   kept `container_size` synchronized after `seg_cs` overrides in `apu_vp.c`.
   Result: `wrap=0` across 1,407 voice samples (`154` `vmem` SFX voices at
   median `rms=1,216`), menu SFX `jumps>12k` dropped from `1,106` to `0`, and
   `underruns=0`.
3. **Indoor room `CLAMP_TO_BORDER` FPS dips (`xboxrecomp/src/kernel/nv2a_backend.h`, `nv2a_pb_exec.c`, `src/nv2a_gl.c`):**
   Indoor projected lights/shadows use `CLAMP_TO_BORDER` with border color,
   which previously triggered `combiner rejects border=128940` and `5545`
   software-rasterizer `glReadPixels` readbacks (`~53.8 fps`). Added
   `border_mask` and `border_color[4][4]` to `Nv2aCombinerProgram` and emitted
   shader-side border bounds selection (`rc_border_color[4]`) in `src/nv2a_gl.c`,
   eliminating non-cube border fallbacks (`border=0`, `software=0` readbacks).

**Fixed: menu tile flicker, pushbuffer wrap draw drops, and in-game Controller Configuration corruption.**
1. **Multi-buffered VSH ring pools with `GLsync` fences (`src/nv2a_gl.c`):**
   Replaced single-buffer `glBufferData(..., NULL, GL_STREAM_DRAW)` mid-frame
   orphaning with fence-rotated pools (`VSH_VBO_POOL=3` × 32 MB,
   `VSH_EBO_POOL=4` × 4 MB, `VSH_UBO_POOL=4` × 4 MB) and removed
   `GL_MAP_INVALIDATE_RANGE_BIT` so Apple's OpenGL-on-Metal driver never
   recycles an in-flight streaming buffer.
2. **Pushbuffer wrap with SRCCOPY-patched indirect pushbuffers (`xboxrecomp/src/kernel/nv2a_pb_scan.c`, `xboxrecomp/tests/nv2a_pb_walk/nv2a_pb_walk_test.c`):**
   XDK `RunPushBuffer` reuses static indirect pushbuffers (`0x010C2048`,
   `0x010CF264`, `0x01784DA4`, etc.) by emitting a `subch 2/3` `1×1` NV09F
   SRCCOPY right before `JUMP indirect` to patch the indirect buffer's tail
   return jump at execution time. During `nv2a_pb_scan_wrap()`'s read-only
   probe, those pending SRCCOPYs had not yet executed, so tail jumps still held
   older ring addresses (`< previous_put`) and caused infinite loops /
   `FAIL jump_range` (`150/154` failures in menus, `1204/1234` in gameplay),
   falling back to `put_hi` and dropping 1–185 draws per wrap. Added a
   read-only `PbBlitState` tracker + generation-tagged O(1) 8,192-slot patch
   overlay (`PB_WRAP_PATCH_SLOTS`) in `nv2a_pb_scan_wrap()` and raised
   `probe_limit` to `0x400000` (4 MB). Result: wrap resolution jumped from
   2.5% to **100.0%** (`340/340` wraps succeeded, `0` failures, `0` `ind_fail`)
   across menus, loading, and `pa1_thedream` gameplay, with `0/153` main-menu
   flicker anomalies.
3. **Stale deferred `ColorTarget` discard on free/repurpose (`xboxrecomp/src/kernel/nv2a_backend.h`, `nv2a_pb_exec.c`, `xbox_memory_layout.c`, `src/main.c`, `src/nv2a_gl.c`):**
   With scanout flushes narrowed to `(va, pitch * h)`, dead 320×240 bloom
   render targets stayed `has_dirty = 1` in `color_targets[]`. When Riddick
   paused and loaded the `1024×512` DXT5 Controller Configuration texture
   (`fmt 0x0F`) at `0x82249B80` (or vertex buffers at `0x822C9700`),
   `upload_source_texture()` / `sync_color()` read the stale bloom target back
   over guest RAM, wiping the top 312 scanlines of the controller texture.
   Fixed with three complementary layers: (a) a thread-safe contiguous-free
   queue (`nv2a_pb_note_contig_free` / `nv2a_pb_drain_contig_frees`) hooked from
   `xbox_ContiguousFree()` to `nv2a_gl_discard_range()`, (b) discarding
   overlapping `ColorTarget`s whenever sampling non-renderable formats
   (`0x0B/0x0C/0x0E/0x0F/0x24/0x25` or 6-face cubemaps), and (c) a 3-row
   guest-RAM fingerprint (`dirty_guest_hash`) that discards repurposed
   `ColorTarget`s instead of overwriting new textures or vertex buffers on
   non-scanout flushes. Result: the in-game pause menu *Game Controller
   Configuration* screen renders cleanly and completely
   (`pipeline/m4max-ingame-controller-fixed-20261123.png`).

**Verification evidence (2026-11-23):**
- **Phase C wrap + controller + gameplay verification** (`pipeline/m4max-cap-phasec-verify-20261123-1748.log`,
  `pipeline/m4max-cap-ctrl-fix-20261123-1733.log`,
  `pipeline/m4max-ingame-controller-fixed-20261123.png`,
  `pipeline/m4max-gameplay-phasec-20261123.png`):
  `340/340` pushbuffer wraps succeeded (`0` `FAIL`, `0` `ind_fail`);
  `869,818` GPU draws with `declined=0`; sustained `59.5–60.9 fps` present &
  content; `[NV2A GL] discarded repurposed ColorTarget va=822C9700 320x240 (reason=5)`
  confirmed live vertex-buffer protection; in-game pause menu *Game Controller
  Configuration* renders the full controller + all 15 callout boxes cleanly.
  Prior 153-frame main-menu burst (`pipeline/m4max-cap-verify-wrap-ctrl-20261123-164956.log`)
  measured `0/153` flicker anomalies (`min=28.15, max=28.33`).
- **XMV + APU + border verification** (`pipeline/m4max-cap-fix-phaseb-verify-20261123-160624.log`):
  Intro XMVs animate at `24.2–30.3 fps` content (up from `0.00–0.50 fps`);
  `[APU-VSTAT]` shows `0` `wrap` voices (`win=1006`, `named=247`, `vmem=154`),
  menu SFX `jumps>12k` dropped `1,106 → 0`, `underruns=0`; `combiner rejects`
  `border=0`, `software=0` readbacks, `vsh ok=60 fail=0`, `declined=0`;
  gameplay frames `3/3` distinct, `0/3` with a `>=8`-row bottom band.
- **Windowed Metal 60 FPS run** (`pipeline/m4max-cap-final-windowed-60fps-20261123-153216.log`,
  `pipeline/m4max-courtyard-fixed-60fps-20261123.png`):
  49 consecutive 1-second courtyard `[FBWIN]` samples: **median 60.00 fps**
  (`presented`, `guest`, and `fresh`), min 58.88 fps (48/49 samples at
  59.94–60.10 fps), 13/13 visually distinct captured frames, `0/13` with a
  `>=8`-row bottom band. Intro 3D cutscene (88 samples): median 60.00 fps fresh.
- **Headless timing run** (`pipeline/m4max-cap-opt-default-timing-20261123-152750.log`):
  `[PB] present 59.99 fps, content 59.99 fps`, `[NV2A] GPU interval 452 ms / 2s`
  (~3.77 ms/frame), 1 `[SCANOUT] flush` per flip, `vsh ok=56 fail=0`, `declined=0`.
- **Main menu check** (`pipeline/m4max-cap-menu-check-20261123-153739.log`,
  `pipeline/m4max-menu-fixed-60fps-20261123.png`):
  59.97–60.07 fps present & content, clean 3D cube menu and background art.
- **Unit tests** (`/tmp/efbb-ffp-check`, `/tmp/efbb-apu-phys-check`, `/tmp/efbb-pb-walk-check`):
  `ctest --output-on-failure` passed 3/3 (`nv2a-ffp-backend`,
  `nv2a-present-sync`, `nv2a-ffp-backend-strip-winding`), 1/1 (`apu_phys`),
  and 1/1 (`nv2a-pushbuffer-walk`, including indirect-jump & SRCCOPY-patched
  wrap regressions).

**Profiler security.** An earlier local Instruments trace captured an
inherited Gemini API key in tool output; the key needs rotation. The trace is
permission-restricted under `/tmp` and must not be shared or committed. Later
capture launches filter credential variables from the child environment.

## macOS, M4 Max (2026-11-21) — historical state

This section is historical; use the November 23 section above for current
status. Everything below it is the Omarchy/Linux
bring-up from 2026-11-19/20 and is kept as history; the port now builds and
runs on this Mac. The tree is no longer only on the Neo.

**Where we are.** The game boots, plays its menus, and runs gameplay in the
dream cell block at **59.2–60.3 guest fps** with sound and no crashes. It is
not finished: characters render too dark, shadow volumes leave black wedges,
and some ground surfaces streak horizontally. Those three are visual faults,
not performance ones.

**Machine and paths.** MacBook Pro, Apple M4 Max, macOS 26.6.2, OpenGL
`4.1 Metal - 90.5` via CGL (no EGL). Tree at
`/Users/ian/projects/escape-from-butcher-bay` on local NVMe. The NAS copy at
`/Volumes/nas/projects/escape-from-butcher-bay` is stale and was wiped once
already; do not treat it as authoritative. `game_files/` was re-extracted from
the disc and is git-ignored.

**Build and run.**

```sh
cmake -S /Users/ian/projects/escape-from-butcher-bay \
      -B /tmp/efbb-mac-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/efbb-mac-build --parallel 1
cp /tmp/efbb-mac-build/EscapeFromButcherBay build/EscapeFromButcherBay.macos
bash tools/mac/make-mac-app.sh          # embeds the binary, signs, installs
```

`tools/mac/make-mac-app.sh` now embeds the built binary into
`/Applications/Escape from Butcher Bay.app` and `tools/mac/launch` prefers the
copy inside the bundle, so a packaged app runs the build it shipped with. A
`--probe-gpu` run prints `[NV2A GL] offscreen renderer: Apple M4 Max`.

**The tree is under git as of this session** (`git init`, generated C included
because it is the only copy). Build trees and `game_files/` are ignored.

### Fixed, with the measurement for each

| Fix | Evidence |
|---|---|
| `sdl2-compat` SIGABRT (joystick enumeration on two threads) | no abort across ~15 launches |
| `ds_read_framebuffer` never created | zero `GL_INVALID_OPERATION` depth exports |
| YUV/16-bit `texture_source_bytes` returned 0 | FMV frames no longer fall to 4 raster workers |
| HiDPI double scaling, `hyprctl` shell-out | window opens at settings size |
| GPU vertex programs + Transform Feedback oracle | `gpu_vsh=2554863`, `declined=0`, CPU vertex time 0 |
| async visibility, hardware culling, `m14`/`m17` stages | `combiner rejects ... all 0` |
| XPP XInput HLE, non-blocking PFB flush | no 1-in-3 USB hang, no 30k/s ping-pong |
| texture re-hashing | 20,413 MB → ~240 MB hashed |
| **display transform** | gamma 1.5 fitted to a matched pair; `[FBWIN] display gamma 1.5 applied at present` |
| **dark tile patches** | was my own staging-texture regression; now fills the whole view |
| **video stall** | three-deep texture ring; intro content 26 → 37 distinct frames/s |
| **audio static** | queue 512→1024 samples (43→85 ms); underruns 377 → 0 |
| cubemap fourth texcoord (xemu PR #2016) | Riddick sets q=0; cube sampled the wrong face |
| D3D provoking vertex | set for correctness; this title never sends `SET_SHADE_MODE` |

### Still wrong

1. **Characters too dark / black.** Localised but unsolved. Measured: vertex
   colour arrives white; the combiner's own stage output is already black on
   them; their stage-0 texture is a **normal map**, not colour; the world,
   which does not use those stages, lights correctly. Eliminated by
   measurement: fast-path shaders (99.8% of the frame is the generated
   combiner), dot-remap selection, vertex path, final channel swap, texture
   alpha, palette alpha, decoded-texture swizzle. One contradiction remains
   (the dot dump reads zero everywhere while disabling the dot remap collapses
   the characters), most likely a shader that failed to compile under the
   debug channel. Read `reports/07-apple-renderer-notes.md` before continuing.
2. **Shadow-volume wedges.** Black triangular sheets across floors. Culling
   accounts for only ~4 points of near-black floor area; the stencil pass is
   active (`stencil_tested=1119197`, `stencil_written=498622`), so the fault is
   in stencil semantics — separate front/back ops, depth-clamp interaction, or
   the shadow pass's colour mask.
3. **Horizontal streaks** on some ground surfaces.

The recommendation on record: stop probing and replace the generated
combiner with xemu's `psh.c` emission (see `reports/07`). It is the code that
fixed this title upstream and it removes a hand-written generator that has a
subtle disagreement with a proven one.

### Measurement rules learned the hard way

- **`[PB] present` counts PCRTC flips, not content.** It now prints a second
  figure, `content X fps`, taken from a signature of the presented surface. A
  cutscene can flip 60 times over one frame. Every "60 fps" in this file that
  predates this session is a flip rate.
- Counting near-black pixels in the bottom rows cannot distinguish a fault from
  a dark floor or a menu that ends there. That metric cost four diagnostic
  rounds chasing a band that turned out to be the game's own art — the Mac main
  menu matches the Linux reference row for row.
- The CPU rasteriser (`RECOMP_NV2A_GL=0`) is the reference implementation for
  judging the GL path. It lights the characters correctly where GL does not.

### Tooling added

- `tools/mac/capture_frames.py` — deterministic capture: fixed save, fixed pad
  timeline, N consecutive presented frames, bottom-band report, and a 1:1
  pairing of each BMP with the scanout that produced it. Boot to the first
  interactive screen is ~95 s; it waits for that rather than mashing buttons.
  It shares the save by symlink (a copy is 5.4 GB per run and twenty filled the
  volume once).
- `tools/mac/xemu-boot.sh` — launches xemu with this machine's firmware and the
  disc.
- Env-gated renderer diagnostics, all off by default:
  `RECOMP_NV2A_SCANOUT_TRACE`, `RECOMP_NV2A_DEBUG_CHAN=1..6` (1 stage-0
  texture, 2 vertex colour, 3 stage output, 4 final, 5 dot terms, 6 marks the
  generated combiner green), `RECOMP_NV2A_TEX_ALPHA_DIAG`, `TEX_OPAQUE`,
  `NO_DOTMAP`, `WHITE_DIFFUSE`, `TEX_NOBGRA`, `NO_BGRA`,
  `RECOMP_NV2A_FORCE_GENERIC`, `RECOMP_NV2A_NO_STREAM_RING`.

### xemu on this Mac

Installed 0.8.139 in `/Applications`, firmware from Ian's own NAS archive at
`/Volumes/nas/bios/xbox/` (`mcpx_1.0.bin` + a 1 MB retail BIOS as
`Complex_4627.bin`), an 8 GB `xbox_hdd.qcow2`, config at
`~/Library/Application Support/xemu/xemu/xemu.toml`. Vulkan loader 1.4.363 and
MoltenVK 1.4.2 installed via Homebrew; loader symlinked into `/usr/local/lib`
and the ICD written to `~/.local/share/vulkan/icd.d/` so a Finder launch finds
both.

Two faults fixed and one wall left:

- xemu exited on `Failed to load BIOS '(null)'` because no `xemu.toml` existed.
- The disc filename contains a comma and xemu emitted `file=...Riddick,, The...`,
  which QEMU read as an empty option. The image is now copied to
  `~/xbox/riddick.iso`.
- **The wall:** xemu cannot boot games on a retail BIOS (its own docs say DRM
  is unimplemented; a debug or modded BIOS is required). The NAS archive is
  retail only, so the VM runs and shows nothing. Ian reports the game running
  in xemu now; if so, that came from a different BIOS than this archive.

### Reports

`reports/01`–`04` are the original audit, macOS peer research, Steam Deck plan
and roadmap. `05` is the read-only approach review, `06` is the takeover log for
this session, `07` checks the three Apple renderer points (provoking vertex,
border addressing, line expansion) against measurements.

### Standing rules for this tree

- `xboxrecomp/` is vendored v0.17.0 with the v0.18.0 NV2A and macOS path fixes
  merged by hand. `nv2a_pb_exec.c` diverges from upstream by ~2,226 lines, so
  future upstream patches need adapting, not applying.
- `CMakeLists.txt` rewrites three generated files by string substitution with
  `FATAL_ERROR` guards (`recomp_0032.c`, `recomp_0098.c`, `recomp_0095.c`). A
  re-lift or toolkit bump breaks the build there, not in the compiler.
- Generated guest C stays intact. Game-specific overrides go in
  `src/recomp_manual.c`.
- Do not publish, push or deploy anything from this tree unless asked.

## 60 fps work (2026-11-20)

Goal: 60 guest fps in gameplay on the Apple GPU. Status: the title and main
menu now hold about 60 fps (they were 15–19 and 7–9). Gameplay is still slow,
typically 1–4 fps depending on the view (it was about 1). It is not at 60.
Nothing is committed. A pre-work snapshot of `src/` and
`xboxrecomp/src/` is in `pipeline/fps60-baseline-1120-1436/`, including
`xboxrecomp.diff` and the original binary.

**Configuration that was measured.** `RECOMP_NV2A_GL=1 RECOMP_NV2A_DEFER_COLOR=1
RECOMP_NV2A_DEFER_VISIBILITY=1 RECOMP_NV2A_FIXED_DEPTH=1`. The desktop launcher
sets none of these, so an app-grid launch still uses the CPU rasterizer. New
switches: `RECOMP_NV2A_RESIDENT=0` (old GL path), `RECOMP_NV2A_GENERIC=0`
(CPU register combiners), `RECOMP_NV2A_NO_DEPTH_CLAMP`,
`RECOMP_VERTEX_THREADS`, and `RECOMP_SDL_FRAME_CAPTURE_REPEAT=1`.

**Changes, in order of effect.**

- `src/nv2a_gl.c` generates GLSL for any register-combiner program. It is a
  port of `nv2a_rc_eval`, with constants as uniforms, cached per
  depth/stencil variant. The surface clip origin is now a scissor instead of a
  rejection. CPU rasterization in menus and loading dropped to nearly zero.
- A resident render path (`draw_resident`, on when deferred color is on):
  - Color render targets are textures keyed by address and pitch. They keep
    valid and dirty rectangles, so a readback no longer drops residency and a
    target switch reads nothing back.
  - One `DEPTH24_STENCIL8` texture per host zeta buffer, at a fixed
    1280×1024.
  - Hardware depth and stencil tests for every function. `EXT_depth_clamp`
    lets shadow volumes that extend past the far plane use the hardware
    stencil path. That path was about 60% of GPU waits through
    `draw_ordered_triangles`.
  - Clears run on the GPU through a new executor hook
    (`nv2a_backend_register_accel_clear`). The executor skips its CPU clear,
    including the 5 MB `zbuf_clear`.
  - Depth goes back to the host buffers only for a software batch or a
    zeta-slot reuse.
- Texture path:
  - A 2048-slot hashed cache with content hashes. A guest-write epoch is
    bumped per pushbuffer segment, and a range hook invalidates only what a
    clear, blit, CPU batch or readback overwrote.
  - Bulk decoders.
  - DXT1/3/5 are uploaded as S3TC, with red and blue swapped in the texture
    swizzle because the renderer keeps guest BGRA byte order.
  - A render target sampled as a texture is copied on the GPU into a ring of
    snapshot textures.
- Vertex transform has a per-batch vertex-range sync instead of one per
  attribute per vertex. A worker pool handles batches with 1024 or more
  unique vertices. Smaller batches cost more in wakeups than they saved.
- Fixes found along the way:
  - The packed stencil is now published before the fixed-depth texture is
    reallocated. This was a SIGSEGV inside Mesa `glReadPixels`.
  - Textures outside guest RAM are declined.
  - `on_fault` prints a backtrace.
- `sub_00240B00` (swap-chain reset) is wrapped through the CMake rename,
  holding off vblank retirement. It is unverified as a fix: it logs one reset
  per boot.
- The GL backend is now built at `-O2 -g`. The target-wide `-O1` was applying
  to it.

**Freeze and dead input: root cause found, not fixed.** A guest USB
done-queue DPC (XPP section: `sub_004ED180`, `sub_004ECA79`, `sub_004ED14E`,
`sub_004EE1B3`) loops forever retiring TDs from the endpoint head. When the
timer thread drains it, vblank logging stops and MIE stays off, because the
DPC never re-enables it. Pad reports stop, but the title keeps running on
forced retires. When the guest thread drains it through
`recomp_present_spin_yield`, the game shows 0 fps. The earlier "retired-frame
wait" stall is the same loop. `ohci.c` now logs every non-zero TD condition
code, whether next equals tail, and the driver byte at `td+0x1C` (the loop
exits only on bit 1). No log line has caught a hang yet. It hits roughly one
run in three, so the harness retries.

**Where gameplay time goes now** (`pipeline/perf-gp9.*`, wall samples of the
`nv2a` thread):

| Share | What |
|---|---|
| ~45% | CPU vertex-program interpretation (`run_mac`, `vsh_run_decoded`, `dec_read`) |
| ~17% | Driver ioctls |
| ~10% | Texture uploads |
| ~8% | CPU raster for declined batches |

The guest thread spends most of its time in `sub_004B6210`, waiting for the
emulator. Gameplay runs about 200k vertex-program executions per frame
(multipass lighting plus shadow volumes). 60 fps needs vertex programs on the
GPU. The next step is to translate the decoded program (`DecIns` in
`nv2a_vsh_interp.c`) to GLSL, upload raw attributes and indices, and let GL
clip.

**Not verified.**

- No reference frame yet. Gameplay frames show horizontal streaks and a
  magenta cast that predate the resident path. The title shows a small white
  shape at the right edge.
- The Wayland window and the `benchmark_gameplay.py` acceptance were not run.
  All runs used `SDL_VIDEODRIVER=offscreen`, which still renders on the Apple
  GPU.

**Harness** (`pipeline/fps60-tools/`):

- `run.sh` uses an isolated data copy and a copied binary.
- `drive.sh` steps the scripted pad to the title, menu, intro or skip.
- `gameplay.sh` goes into gameplay, profiles for 20 s, and reports.
- `retry.sh` reruns after a USB hang.
- `wallprof.c` is a wall-clock sampler. It uses `SIGPROF`, because queued
  real-time signals overflow. `WALLPROF_THREADS` filters on the new thread
  names `nv2a`, `vertex`, `raster`, `ktimer`, `ohci` and `guest`.
- `lines.py` and `callers.py` attribute GPU waits to source lines.

Save data: `pipeline/low-jump-replay.m4p2/data` has profiles only, for the
New Game path. `pipeline/fps60-saves/data` has an `01.Escape` checkpoint, so
New Game prompts first.

## Deferred-color replay

The GLES backend now seeds a framebuffer texture from guest RAM and overlays the
intersection with the GPU's dirty rectangle. This preserves the guest texels
beyond the render clip, including the 640×480 texture backed by a 638×478 clip.
When seeding a new snapshot, the GLES path uploads only the strips outside the
GPU copy. A fully covered view needs no guest-memory upload.
The GLES depth readback framebuffer keeps its attachment and completeness
check until the depth texture is resized. Draws that do not count visibility
keep the existing counter buffer storage without clearing it.
GLES texture stages update sampler bindings and parameters only when they
change. Ordinary texture uploads remove a snapshot sampler before binding
the texture. Ordered image draws skip the CPU vertex copy when the input
triangles are already grouped in pass order.
Fully resident views can reuse an incremental snapshot. A color flush
invalidates that snapshot before CPU writes or a render-target change.
The build still requires the existing GLES and deferred-color flags to use this
path. xemu's Vulkan backend checks pitch and dimensions before treating a render
target as a directly compatible texture.
[xemu NV2A texture implementation](https://github.com/xemu-project/xemu/blob/master/hw/xbox/nv2a/pgraph/vk/texture.c)

Release and ASan diagnostic builds succeeded. A standalone GLES pixel check
verified the off-clip texels, incremental updates, and a same-sized texture at a
different guest address after a flush. The baseline
`pipeline/boot-research.9yVrKI/run.log` and patched
`pipeline/boot-snapshot-fix.ULOb0n/run.log` used isolated data, SDL dummy drivers,
virtual gamepad input, and llvmpipe. The patched replay rendered Profiles
(`frame00009.bmp`), reopened the saved profile, and loaded New Game's intro data
and movie. A menu-transition snapshot at 134 seconds showed pending pushbuffer
work (PUT `005FFB58`, GET `005F0B8C`) while presentation continued. The game's
Start skip reached the ship shot (`frame00019.bmp`) and arrival interior
(`frame00020.bmp`) at about 1 guest FPS. XID reported deflection on both
virtual sticks. Movement and camera response remained unverified when the
240-second watchdog ended the run. PUT `005CC69C` was still ahead of GET
`005BEEBC` at that deadline. The sandbox denied the Wayland connection and
exposed no DRM render node.

The later profiling replay `pipeline/gameplay-followup.RS7hC5/run.log`
reopened the saved profile. In the slow menu it spent 8.8–9.8 seconds per
roughly ten-second report in the GLES draw path and under a second on
vertex transforms. Scanout copies took under 5 ms per report. A snapshot
showed PUT `006715E8` ahead of GET `006563A8`; frames continued afterward
until the process received SIGTERM. This run used llvmpipe and ended before
the intro. After the strip-upload change, both builds succeeded, the GLES
pixel check passed, and the offscreen smoke test captured a startup frame
and reached all four logo movies in `pipeline/display-offscreen.cxTg7e/run.log`.

## Current playability work

Date: 2026-11-19, on the physical Omarchy desktop (Hyprland 0.56, Wayland). The renderer log says `Apple A18 Pro (G17P B1)`. [Playability.md](Playability.md) still has the build commands. Continue from the bullets below. The older sections are earlier bring-up. Stop `./build/EscapeFromButcherBay` before a relink (`ETXTBSY`).

- **Desktop path that was driven.** The DualShock was unplugged. `RECOMP_KEYBOARD=1` makes the host keyboard port 0. Enter is Start, Z is A. Keys arrive only while the game window is focused. Hyprland 0.56 focus is `hyprctl dispatch 'hl.dsp.focus({ window = "class:EscapeFromButcherBay" })'`. Holds were `wtype -P <key> -s <ms> -p <key>`. A short tap is missed when the window is near 1 fps. Logs: `pipeline/ds4-kbd4.log` (logos through the skip overlay) and `pipeline/ds4-kbd5.log` (the same path again). Leave the `pipeline/ds4-*` logs in place.
- **What the guest did.** Logos played in order: `vug_new.xmv`, `universal_ntsc.xmv`, `tigon.xmv`, `sbz.xmv`, then four `[PB] 2D SRCCOPY` lines and the title ("Press START"). Start opened Profiles. The saved rows are `U:\000000000041` ("A", underlined) and `U:\00490041004E` ("IAN"). Z selected A (`_profile` opened), then New Game, then Easy on SENTENCE. `intro.xmv` opened with `pa1_intro_Server.XDF`, `pa1_intro_Precache.XDF`, and `pa1_intro.swwc`. XID logged Start as `buttons=0010` and Z as `A=255`. `XDG_DATA_HOME` was `pipeline/low-jump-replay.m4p2/data`. Audio for these launches was on sink 99 (`audio_effect.j700-convolver`). Leave the system default sink alone. The headphone sink is the wrong one.
- **Guest fps, from `[FBWIN]`.** On `ds4-kbd5` the logos held about 47–60, with SDL at about 60. The title after the four copies held about 16–19 (samples 15.77–18.96, guest equal to SDL). The profile and main menu sat about 7–9, and the tile transitions dipped to about 1–2. `intro.xmv` held about 46–60 guest, SDL about 59–60, title-bar `draws:` about 5. After an 8–10 second Start hold, the ship-over-planet shot kept changing at about 0.9–1.0 guest fps (`draws:` about 46). The dark arrival interior presented at about 1 guest fps with `draws:` about 606. Title-bar fps is the present rate. `[GPU] fps` stays on one `NV097_FLIP_STALL` and is not the present rate. Controllable gameplay, both sticks, and a 60 fps title remain unverified. The physical pad was unplugged for these runs.
- **The game's own skip.** An 8 second Start hold during `intro.xmv` drew "Skipping.." and opened `pa1_intro.swwc` again. Short Start taps during that movie did not skip. On `ds4-kbd4` the overlay then sat for minutes. The picture barely changed while `[GPU] draw` climbed past 140000, vblank stayed near 60 Hz (gap 14–19.5 ms), and the color-readback counter `present` stayed at 4516. `tex` and `software` kept climbing. No `[FAULT]`, and no OHCI WDH line. USB reports kept incrementing. A second long Start on `ds4-kbd5` reopened `pa1_intro.swwc` and landed on that interior. The guest stack was not sampled (`ptrace_scope` is 1, and these runs had no watchdog). A callback count of 1465 is not the stall marker.
- **Leave XMV reads alone.** Closing `vug_new.xmv` on the first read hung the decoder (`pipeline/ds4-kbd2.log`, black, 0 fps). Serving one `0x13000` prefix and then EOF raised MSVC C++ exception `0xE06D7363` from `0x0041E95D` and the process then died with signal 11 (`pipeline/ds4-kbd3.log`). `xboxrecomp/src/kernel/kernel_file.c` is a normal POSIX read again. Leave `attract.xmv` alone.
- **Framebuffer sample that was reverted.** `copy_deferred_color_view` refuses a linear 32-bit texture larger than the clip. One logged overlap was fmt `0x12`, 640×480, pitch 2560, on the same base as a 638×478 clip. That refusal read the pending color back on the CPU on every sample. Clamping the GPU copy to the clip, while keeping the sampler's size, removed the `tex` readback reason on the ship shot (`deferred color sampled as texture copies` climbed). The arrival interior then measured magenta: full-frame mean about R 0.082 G 0.023 B 0.078, and the upper crop about R 0.219 G 0.051 B 0.217. The ship frame before that was cyan-green (mean about R 0.079 G 0.186 B 0.192). The clamp was reverted. `pipeline/ds4-kbd6.log` is the relaunch of that reverted binary. It was left running on the logos, window class `EscapeFromButcherBay`, at 80,10. Stop it before the next relink.
- **Earlier handoff, still open.** The release replay `pipeline/present-queue-reload.G3dMSF` stalled in the retired-frame wait at guest return `0x00240E73` after a cutscene skip, with PUT equal to GET and the ready, pending, and vblank queues empty. The dequeue shares the callback lock and releases it during the nested wait. That stall was not re-sampled on these desktop runs. Tool session `23512` and `pipeline/dma-restart-replay.yh8in0` are the previous sandbox handoff (llvmpipe, no Wayland). The release and ASan executables from that handoff included the DMA restart handling. Generated guest chunks stay intact.

## Present stall and pushbuffer wrap

`launch-present-trace.log` captured the first backward DMA PUT just before the intro stalled. The old segment scanner treated the lowest and highest previously seen PUT values as ring bounds, so it skipped words where those were inside the ring. The segment scanner now reads the top-level jump on a backward PUT and scans both sides while preserving the existing GET publication timing. If the jump cannot be resolved, the existing bounds are used. The standalone pushbuffer test covers a tail packet, a jump-like payload, the first head packet and an invalid target.

`launch-present-wrap.log` confirmed the jump at `0x006E8AAC` goes to `0x00544000`. The old scan skipped the first 32 bytes because the new PUT and the lowest observed PUT both read `0x00544020`. With the jump followed, the game still stopped at 3,268 draws with all 1,110 callbacks delivered. Both ends of the retirement list and both ends of the vblank queue were zero. The guest write cursor read `0x805DDE60` while USER PUT and GET were both `0x005DDDE4`.

`launch-present-tick.log` tested `RECOMP_VBLANK=1` and hit a different wait in the pushbuffer path, with GET 776 bytes behind PUT. Keep paced vblank as the default. `RECOMP_ICALL_STACK_VA=0x00194620` sampled the unresolved indirect call from `0x0019F9E5` with return address `0x0019F9EB`. The same call site occurred before steady rendering, so these samples alone do not establish that the dispatch miss causes the later stall.

`launch-present-cursor.log` sampled the complete 124-byte region between the last PUT and the guest write cursor. It contains render-state packets and no present packet. The segment scanner now retains partial method packets across consecutive PUT updates, including a partial tail followed by a ring jump, and follows forward jumps whose targets are inside the submitted segment. The pushbuffer regression covers both. The split-packet replay (`launch-present-segment.log`) still reached the empty list. The callback log's last argument was 7 while the guest's last written slot index was 9.

The pushbuffer callback and vblank retirement now share a host mutex around the two existing guest routines. Both wrappers were active in `launch-present-serialized.log`. The stall persisted. Use `RECOMP_WATCHDOG_PB_MATCH=0x00081D8C,0x00241C00` to compare recent decoded headers with raw present packets near PUT. The serialized replay found slot 2 at physical `0x006377C0`, 72 bytes before PUT, after the last delivered callback for slot 0. A repeat in `launch-present-packet.log` found slot 11 at `0x00687690`, 72 bytes before PUT, after the last delivered callback for slot 10.

The decoded tail stopped at a jump to physical `0x010C2048`. That external buffer held an indexed draw followed by a zero at `0x010C2320`, where the runtime needed a return jump. The guest submits a 1×1 NV09F SRCCOPY through NV062 surface state immediately before entering the external buffer. The executor now implements that XDK blit path and follows the external buffer when its commands rejoin the submitted ring interval. `launch-present-blit.log` shows the guest copying `0x006D9255` into `0x010C2320` and later refreshing that return jump for other calls.

With the blit in place, the guest reached 70,753 draws and 1,505 delivered callbacks by the last periodic report in the 140-second run. Drawing continued through the former plateau, and the watchdog sampled a different guest stack. Over the last 30 one-second guest FPS samples, the median was 9.95 FPS and the minimum was 8.39 with the SDL dummy renderer. The pushbuffer regression and a synthetic one-pixel copy check passed.

The launcher now initializes OHCI and enables it by default. Use `RECOMP_USB=0` to skip it. The driver's physical HCCA address `0x00026000` overlaps a low image address and is backed by the live allocation at `0x80026000`. OHCI now prefers the live contiguous page for descriptors, while preserving the image mapping for payloads stored in image statics. The POSIX OHCI test passed.

`launch-title-live.log` records a live Start report and continued rendering. The post-input framebuffer capture shows the profile menu with “New Profile.” The run used SDL dummy audio and video and ended via its 135-second watchdog while rendering continued. One earlier USB trace reached the title screen and then returned to the empty-list wait. Desktop presentation, profile creation, and gameplay remain unverified.

## Experimental NV2A GLES backend

The current backend is opt-in with `RECOMP_NV2A_GL=1`. It supports flat
combiner results, the captured single- and three-texture modulation
programs, the two-texture squared inverse-sum program, and the four-texture
cubemap lighting program with a paletted normal texture,
additive blending, per-channel color masks, alpha tests,
depth tests, and GLES 3.1 visibility counts. GLES 3.1 depth writes use a
floating-point image and order overlapping triangles with image barriers.
Updated color and depth are read back before the next guest operation.
Set `RECOMP_NV2A_FIXED_DEPTH=1` alongside `RECOMP_NV2A_GL=1` to
try fixed-function GLES depth for eligible `LEQUAL` and unconditional depth
writes on
contexts with `GL_EXT_clip_control`. Updated depth is exported after each
batch so CPU fallback sees the same surface. The backend can reuse the
resident depth attachment when the next draw fits inside the previous
rectangle and the corresponding CPU depth bytes still match. The log
reports both fixed-function submissions and attachment reuses.
`RECOMP_NV2A_DIRECT_DEPTH_UPLOAD=1` tests CPU normalization followed by
a direct upload into the fixed-function depth attachment. Without it,
GLES normalizes the seed pixels in an import draw.
`RECOMP_NV2A_PBO=1` queues the color, depth, and visibility results into
one pixel-pack buffer and maps it once per batch when multiple outputs
are present. It is opt-in for performance comparisons.
`RECOMP_NV2A_DEFER_VISIBILITY=1` stores successful GLES counts in a GPU
buffer and maps it when the guest requests a report or the buffer fills.
Guest report clearing discards pending GPU counts along with CPU counts.
`RECOMP_NV2A_DEFER_COLOR=1` keeps color resident across compatible draws
and can also retain depth for eligible fixed-function depth-writing draws.
Compatible read-only `EQUAL` and `LEQUAL` tests can use that same attachment.
For draws that count visibility, enable deferred visibility to keep the
attachments resident. Guest-visible fences and flips publish guest color
memory. Depth and stencil use private host buffers and stay resident until
a CPU raster path, clear, or buffer replacement uses them. Aliased texture
and vertex reads flush color.
`RECOMP_NV2A_GPU_MIN_PIXELS` sets the estimated GPU batch cutoff. The default
is zero. It leaves the CPU worker threshold unchanged.

The transformed CPU rasterizer keeps stencil bytes with each host depth
surface. It honors rectangular stencil clears, masked comparisons, and
stencil operations for stencil failure, depth failure, and depth pass.
The captured shadow passes clear to `0x80`, increment and decrement, and
compare against `0x81`. `RECOMP_NV2A_GPU_STENCIL=1` enables GLES stencil
tests and ordered GLES 3.1 writes, sharing stencil bytes with CPU fallback.
With deferred color and visibility enabled, compatible stencil draws share
a resident image. A CPU stencil access publishes its dirty rectangle.
The first game replay with flat combiner support
routed 386 batches through Mesa llvmpipe before offloading plateaued in the
slow scene. The newer `launch-gles-color-mask.log` shows remaining `LEQUAL`
depth writes and register combiner rejections. The target remains 30 guest FPS
in the slow scene. See `pipeline/monitored-boot.wXf6lJ/` for these replays.

`RECOMP_GPU_COMBINER_LOG=1` logs up to 24 distinct rejected combiner programs
for the GLES route. The CPU executor specializes the observed texture-times-
diffuse and squared inverse-sum programs, preserving the original texture
sampling, alpha, depth, and blend paths. Use `RECOMP_PB_TIMING=1` to log their
triangle counts and compare CPU raster time with GLES submission time.
The GLES texture paths use independent projected UVs per stage and
unquantized interpolated vertex color where the combiner reads it. The
backend caches up to eight eligible base-level texture uploads and
compares the guest bytes before reusing them. Texture transfer and cache
checks are included in GLES timing.

### Initial prototype

On Linux builds with EGL and libepoxy, `RECOMP_NV2A_GL=1 ./build/EscapeFromButcherBay` enables an offscreen GLES renderer for eligible NV2A batches. The executor admits only sufficiently large, opaque, flat-color transformed batches targeting a linear 32-bit surface. Batches with texture sampling, register combiners, blending, or depth or stencil operations stay on the CPU. The backend uploads the guest surface and reads the result back after each accepted batch so CPU fallback, guest reads, and scanout all see the same pixels.

The synthetic EGL check rendered under Mesa llvmpipe and preserved guest row padding. An integrated pushbuffer test checked 56,993 covered pixels with zero mismatches using both GLES and a forced CPU fallback. This environment exposes no `/dev/dri` device, so those checks establish routing and pixel output without measuring physical GPU acceleration.

The opt-in game replay in `pipeline/baked-boot.pSKw1H/launch-nv2a-gl-final.log` rendered 3,250 draws through the CPU path and returned to the empty-list wait. No batch reached the GLES renderer in this replay. The intro exercised blend factors `302/303` and `0/300`. The backend needs support for the intro’s blend and shader state before it can improve this workload.

## Baked binary replay

The existing 12:01 binary reached the same draw plateau in an isolated SDL smoke test. `RECOMP_PB_EXEC` and `RECOMP_VBLANK` were unset at launch, so the replay exercised the defaults baked into `src/main.c`. The log recorded present callback arguments 1 through 8, all three scanout addresses, and successful exchanges at `0x55C450`. The draw count settled at 3,067 while vblank continued. An external 195-second timeout stopped this first working replay (`EXIT:124`).

Logs are under `pipeline/baked-boot.pSKw1H/`. `launch.log` stopped at a PulseAudio operation denied by the execution sandbox. `launch-dummy.log` used SDL dummy drivers and reached guest startup, then exited after a failed `TitleMeta.xbx` write. `launch-writable.log` used both dummy drivers and session-local `RECOMP_SAVE_DIR` and `XDG_DATA_HOME`. These settings allowed the title to boot and preserved the existing saves, level cache, and historical boot logs. Dummy video supplied scanout diagnostics without desktop display verification.

`launch-watchdog.log` repeated the isolated boot with `RECOMP_WATCHDOG_SECS=170` and the same `RECOMP_PEEK` addresses as the previous desktop run. At 2,814 draws the present list still had a head. From 3,077 draws onward both the list head and the vblank queue were zero. The watchdog exited with status 3 after 10,200 vblanks with no declined ticks. It captured `esp=0x00F7F30C` and `[0x00F7F318]=0x00240E73`, the same return address from `sub_00242500` as the desktop run. USER PUT and GET both read `0x0060E3B8`. The device counter and semaphore shadow were `0x1073` and `0x106F`, respectively, four apart as before.

The first-eight callback log could not distinguish absent submissions from failed deliveries. The frame-rate investigation below sampled both counts across the draw plateau.

## Frame-rate investigation

The execution sandbox denies connections to the host Wayland and X11 sockets. The Wayland attempt in `launch-wayland.log` fell back to headless mode. The performance runs use the isolated save and cache directories above and SDL dummy drivers. `RECOMP_PRESENT_FPS_LOG=1` records guest flips and SDL presentations of freshly uploaded frames separately. Use guest FPS to compare the active scene. SDL can present a new scanout when the guest has issued no new draws.

Between draws 200 and 2,000, the baseline had a median of 10.3 guest FPS. Moving software raster statistics into worker-local counters and setting `RECOMP_RASTER_THREADS=4` raised the median to 15.7 FPS (minimum 10.38 in the same interval). The software raster batch regression passed with temporary standalone harness stubs for the runtime symbols introduced by the earlier callback patch. The register combiner regression and a 20,000-case comparison against the upstream combiner also passed.

The four-worker run reached 1,054 armed callbacks and 1,054 deliveries, with zero discards and failures. These counts stopped growing when drawing stalled. The watchdog still sampled the wait at `0x00240E73`. The atomic `lock cmpxchg8b` fix passed a two-thread contention check. The six-worker replay still stalled after 1,055 armed and delivered callbacks with no discards or failures. The executor counters confirm the callbacks returned. They cannot show whether each guest callback enqueued a slot.

Use `RECOMP_PB_TIMING=1` with `RECOMP_PRESENT_FPS_LOG=1` to compare executor wall time with frame rates. In `launch-fps-profile4.log`, across the active ten-second intervals, software raster work took 9.8–9.9 seconds and scanout copies took 14–17 milliseconds. The median across draw 200–2,000 was 19.7 guest FPS. After it stalled at 3,188 draws, the watchdog also found `0x55C458` and `0x55C46C` empty. The CPU rasterizer is the frame-rate bottleneck in this scene, and the empty-list stall persists independently of scanout copy time.

`launch-fps-combiner4.log` reached 24.4 median guest FPS across draws 200–2,000 after skipping discarded combiner calculations. `launch-fps-texture4.log` reached 29.8 median over the same interval after skipping unusable texture stages and building the Release raster executor at `-O3`. Ten of 21 one-second samples reached 30 FPS in that interval, with later samples rising to 35.02 FPS. The watchdog again stopped in the guest wait. The raster, combiner, and 12 texture-filter regression cases passed.

`launch-fps-default.log` exercised the launcher defaults. A six-core host now defaults to four raster workers, and `RECOMP_RASTER_THREADS` can override it. Removing redundant clip checks and color clamps in the transformed raster path raised the median to 30.6 guest FPS across draws 200–2,000. Twelve of 19 samples met 30 FPS and the minimum was 27.97. Later samples reached 39.65 FPS, and the scene continued to 4,051 draws before the same empty-list watchpoint with 1,370 callbacks delivered. The screenshot and gameplay rate still require a boot through the desktop compositor.

An additional sweep on the same build kept four workers as the fastest tested setting. `launch-fps-workers-3.log` measured a 24.49 FPS median and 15.00 FPS minimum across draws 200–2,000. `launch-fps-workers-5.log` measured 21.85 FPS median and 8.98 FPS minimum. Both watchdogs exited with status 3 at the same guest wait.

## Previous desktop run

Date: 2026-11-19. A one-window grim showed guest pixels. The focused window title was `Riddick | FPS: 11.5 | draws: 3`. The shot (`/tmp/riddick-scanout.png`, geometry `141,57 922x500`, above the dock) is a sky: flat gray `0x7F7F7F` on the left, green-yellow clouds and white on the right, black letterbox. It is not the clear and not the wallpaper. FPS was about 11, not 60. The left half is still untextured. `RECOMP_PB_EXEC=1` and `RECOMP_VBLANK=paced` are baked in `src/main.c`. The relink after that edit finished with `BUILD_EXIT:0`. The binary is 45,820,848 bytes, mtime 2026-11-19 12:01:20. An app-grid launch now runs the executor. That baked binary has not had its own boot; the grim was from the previous link, launched with the same two variables in the environment. That boot still hit the watchdog. At 180 seconds the main thread was back inside `sub_00242500` and `[0x55C450]` was 0. Draws had reached 3064 and then frozen. The process is dead (`EXIT:3` in `pipeline/launch-cb.log`). `[STR]`, `[SEM]`, and `[POLL]` stay compiled while that stall is open. The NAS folder `~/projects/EscapeFromButcherBay` is still absent.

What the first post-callback boot proved (`pipeline/launch-cb-precrtc.log`, killed before the watchdog so the scanout present could be linked):

- `[PB] present callback 0x00241C00` ran, arguments 1 through 8, and `[CMPXCHG8B] [0055C450] swapped` ran after it. The `0x55C450` spin ended.
- The GPU kept drawing (draws passed 2600). `[GPU] 0.00 fps (1 flips)` did not move. This title does not present with `NV097_FLIP_STALL`.
- `PCRTC_START` cycled `0x001C0000`, `0x002EC000`, `0x00418000`. Those are the scanout buffers. The window only copied a buffer on `FLIP_STALL`, so it stayed on the clear.
- The following link presents the buffer `PCRTC_START` names, through `dma_resolve` and `xbox_FramebufferWindowPresent`, from the NV2A ack thread. The CRTC log is limited to 12 lines. `[PB] scanout` is limited to 6. That link is the one that showed the sky.

## The same boot returned to the spin

`pipeline/launch-cb.log` line 8120, after the grim, watchdog `EXIT:3`. Guest `esp=0x00F7F30C`. The word at `GS 00F7F318` is `00240E73`, the return from `call 0x242500`. The main thread was inside `sub_00242500` again. `eax=0`, `edx=0x17`, `ebx=0x00FB4C03`, `esi=3`, `edi=0x0154C80C`.

Peek on that line:

```
[0055C450]=00000000  [0055C464]=01594AD0  [00557A58]=00000000
[0053BFE0]=00000001  [0053BFDC]=00000001  [FD600800]=00418000
```

USER PUT=GET=`0x0060C7C0`. Vblank 10800, gap 16.6–16.7 ms, declined 0. The semaphore shadow was `0x1063` and the device counter `0x1067`. This is not the old stuck-at-zero semaphore.

The list was alive before that. Callbacks logged arguments 1 through 8 (the log stops at 8). `[CMPXCHG8B] [0055C450] swapped` rotated `01594A68`, `01594A9C`, `01594AD0`. Peeks through draw 2499 still showed a nonzero head. The peek beside draw 2861 already had `[0x55C450]=0`, `[0x55C464]=01594A68`, and the vblank queue `[0x557A58]=01594A9C`. Draws then climbed from 2861 to 3064 (draw #3000 is line 7338) and the 3064 count repeated through the watchdog. From the peek at line 7844 onward the list and the vblank queue were both 0, and `[0x55C464]` was `01594AD0`. Retirement had run again. The list did not stay occupied.

`[0x53BFE0]` stayed 1, so `sub_00241C00` takes the vblank-queue path and does not link `[0x55C464]` onto `[0x55C450]` itself. Do not hand-write `0x55C450`. Do not turn on `RECOMP_PB_WALK`, `RECOMP_ASYNC_IO`, or `RECOMP_GUEST_LOCK` for this. The callback log cap hides whether method `0x1D8C` kept being submitted; the empty queue and the frozen draw count say new presents stopped landing on the list.

`[ICALL] Failed to resolve VA 0x00194620` also appears in this log, including while the list was still rotating (lines 6367 through 6955) and once more at line 7340. `0x00194620` sits between entries `sub_001945B0` and `sub_00194680`. It is not the start of the empty-list stretch. `0x004E6940` failed once early and is the old XPP miss.

`pipeline/launch-frame.log` is the earlier 180 second stall, from before the callback, and stays the evidence for the list never having been filled.

The new code:

- `xboxrecomp/src/kernel/nv2a_pb_exec.c`: subchannel 0 method `0x1D8C` arms a callback when the parameter is an exact `recomp_lookup` / `recomp_lookup_manual` hit. The next word runs it only when that word is method `0x1D90`, with that word as the cdecl argument, on a worker stack. The z-clear register is still stored. `nv2a_pb_scan.c` `exec_word` runs the same step, including the constant fast path, so a pending callback cannot stick across a word the dispatcher skips.
- `src/recomp_manual.c` `recomp_unimpl`: `lock cmpxchg8b qword ptr [edi]` performs the exchange on the TLS registers and skips the no-op log. Any other untranslated instruction is still a no-op.

This is a static recompile of the original Xbox game *The Chronicles of Riddick: Escape from Butcher Bay* (2004, Starbreeze, XDK 1.0.5849) to native aarch64 on this Omarchy MacBook Neo. Same kind of bring-up as Eternal Darkness. It is not Dolphin, not xemu, not Cxbx, and not XenonRecomp. Eternal Darkness is finished. Leave that tree, its settings, its udev rule, and its Hyprland rule alone.

## Where things live

The table below describes the older MacBook Neo checkout from the November bring-up.
For the December Linux bench (omarchy, RX 6600 XT) use the paths in the top section:
`/home/ian/projects/escape-from-butcher-bay`, `build-overlay`, `build-perf`.

| What | Path |
| --- | --- |
| This tree (clone, extract, generated C, build) | `/home/ian/projects.local/escape-from-butcher-bay` |
| Binary | `build/EscapeFromButcherBay` (aarch64 PIE, 45,820,848 bytes, mtime 2026-11-19 12:01:20). That link bakes `RECOMP_PB_EXEC` and `RECOMP_VBLANK`. See the baked binary replay above. |
| xboxrecomp | `xboxrecomp/`, HEAD `343b6d8` (sp00nznet/xboxrecomp v0.17.0, 2026-11-05). Local edits, not committed. |
| Generated guest code | `src/recomp/gen/`. 24,907 functions. Compiled `-O1 -fno-strict-aliasing`. |
| Disc extract and XBE | `game_files/`. `default.xbe` is 5,533,696 bytes. `riddick_analysis.json` holds certificate material. Keep both local. |
| Venv for the pipeline | `.venv` Python 3.12.16. System Python is 3.14 and cannot import capstone. |
| Desktop entry | `~/.local/share/applications/escape-from-butcher-bay.desktop`. `StartupWMClass=EscapeFromButcherBay`. No `Environment=` keys. The executor is on because `src/main.c` bakes it. |
| Settings | `settings.ini` in this tree: `window_mode = 0`, `window_w = 922`, `window_h = 675`. That size is a leftover from a resize test. |
| Latest boot log | `pipeline/launch-cb.log`. Watchdog at line 8120, `EXIT:3`. This is the boot that showed the sky and then returned to the spin. `pipeline/launch-cb-precrtc.log` is the pre-scanout callback boot. `pipeline/launch-frame.log` is the earlier empty-list stall. Do not truncate those three. |
| NAS write-up the user asked for | `~/projects/EscapeFromButcherBay`. The sshfs mount `/home/ian/projects` is up. That folder is not on it. A guest-pixel grim exists. Leave the folder absent until the write-up can say the boot returned to the empty list. |

The disc stays on the NAS roms share. Do not copy the ISO, `default.xbe`, generated C, or certificate keys into a write-up or a public repo. Do not commit. Do not `git init` a write-up. No blog post and no skill unless asked.

## Machine

Apple MacBook Neo, Omarchy, Hyprland 0.56.2 on Wayland (`WAYLAND_DISPLAY=wayland-1`, `XDG_RUNTIME_DIR=/run/user/1000`, `DISPLAY=:0`). Six cores, about 8 GiB RAM. GPU Apple A18 Pro, Vulkan ICD asahi/Honeykrisp. gcc 16.1.1. cmake 3.31.8 and ninja 1.12.1 are in `~/.local/bin` (put that on `PATH`). SDL2 is the one xboxrecomp links (`pkg-config` 2.32.74). SDL3 is installed and unused. No clang on `PATH`. No system pip. `uv` exists via mise. sudo needs a password. Do not use pacman or pip.

Compile with `ninja -j1`. A link while the binary is running fails with `ETXTBSY`. The process name is truncated to 15 characters (`EscapeFromButch`). `pgrep -x EscapeFromButcherBay` does not see it. `pgrep -f` on the binary path also matches a watcher shell. Match `ps -eo comm`, kill the recorded pid, then confirm the comm is gone before linking.

Panel is eDP-1, 2408×1506 at 59.98 Hz, scale 2. SDL logical desktop is 1204×753. Omarchy bar reserves 12 logical points. The dock layer starts at logical y=559. Usable height between bar and dock is about 535 points, so a 600-tall window overlaps the dock. `grim -g` takes logical geometry and writes 2× pixels. A grim of the window rectangle composites layer-shell toasts and the dock. A transparent unpresented SDL window grabs the wallpaper, so a grim of the rectangle is not proof of a frame.

`hyprctl dispatch` is parsed as Lua. Do not bind dpms directly. Wake the panel with `hl.dsp.dpms({ action = "on" })`. Do not wtype unless the active window class is the game. Do not edit `~/.config/hypr` unless asked. Fetch the current Hyprland wiki and the omarchy skill before any window rule.

## What already works

QoL in the host, same set as Eternal Darkness where the game can support it:

- Window modes in `int window_mode`: 0 windowed, 1 borderless, 2 fullscreen. `window_w` / `window_h` are logical points and are remembered. Coded default is windowed 960×600. SDL2 on Wayland treats `SDL_CreateWindow` sizes as pixels, and Hyprland's logical size is pixels/scale. Scale here is `round(ddpi/96) = 2`. Windowed mode multiplies on the way in and divides on the way out (`xboxrecomp/src/video/host_window.h`, untracked). Borderless and fullscreen pass `SDL_GetDesktopDisplayMode` pixels and must not be multiplied again. Borderless is pinned to 0,0 by that header.
- Vsync on. The guest framebuffer is hardcoded 640×480. The window scales it with SDL logical size, linear filter.
- Desktop launcher installed. Class is the binary name `EscapeFromButcherBay`. The title starts as "Escape from Butcher Bay" and the runtime renames it to the XBE title "Riddick". SDL2 here has no `SDL_HINT_VIDEO_WAYLAND_WMCLASS`.
- `RECOMP_EXT_VMA` and `RECOMP_AC97_READY` are baked in `src/main.c` (`setenv(..., 0)`). The APU model starts in `boot_and_run` when the ready bit is set. DirectSound polls AC'97 and then touches APU registers. Both are required.
- Entry symbol is `xbe_entry_point`, not `sub_0041FB8A`. `recomp_lookup_manual` runs before the generated table.
- The 2,013,283,008-byte `HeapAlloc` is gone. It was a missing dispatch entry. `sub_00355600` (guest `0x00355600`, the CompiledSurfaces element reader) is wired in `src/recomp_manual.c` with `if (xbox_va == 0x00355600u) return sub_00355600;`. The generated function's TLS entry jumps into `sub_00355000`. Leave that dispatch line. Later boots have no `[STR]`, no out-of-memory line, and no `[EXC]`.
- D3D's GET-index spin (`sub_004B5D70` at `0x004B5EA3`, exits when GET >= PUT-2) is released. `src/main.c` calls `nv2a_pb_set_semaphore_target(0x8003F000u)` before the entry printf. Method `0x1D70` on subchannel 0 writes that guest word. Post-draw peek: device `[0x004C5DA8]=0x004C3900`, live pointer `0x8003F000`, shadow `0x43`, USER PUT=GET=`0x00548D20`. Leave the target.
- Host `PulseEvent` used to set `signaled`, broadcast, then clear `signaled` before unlock, so the waiter never saw the pulse and every read waited out a 1 second timeout. `xboxrecomp/src/platform/win32_compat.c` now counts waiters and uses `pulse_release`. Leave that fix. The issuer is `NtPulseEvent` (thunk `0x4EE50C`, ordinal 205), not `NtSetEvent` (thunk `0x4EE508`, ordinal 225). After the fix the boot passed the minifont, cached the level files under `~/.local/share/xboxrecomp/Cache` (hundreds of megabytes; leave the cache), and reached the renderer.
- The GPU rasterised 1,608 triangles into the back buffer at guest `0x002EC000` and wrote 224,263 pixels, brightest `0x005F5A46`. Vertex-program bounds were on screen: x 56..579, y 120..333, z exactly 2^24. Zero depth failures. The batches are untextured (format `0x19`, stage not usable). That texture gap is a later problem.

## What the window actually shows

The scanout boot's focused title was `Riddick | FPS: 11.5 | draws: 3` (also seen at 9.6 and 12.1). `draws:` there is the last delta passed to `xbox_FramebufferWindowFrameStats` from `nv2a_pb_present_pcrtc`, not a lifetime total. `[GPU] 0.00 fps (1 flips)` stayed at one flip for that whole boot. That counter is `NV097_FLIP_STALL` only. The window's FPS is the PCRTC present rate. The one `FLIP_STALL` is the clear. `FLIP_INCREMENT_WRITE` bumps `s_gpu.flips` without presenting.

Before that hook, the title stayed `draws: 0` and a one-window grim was solid black, including the dock. `RECOMP_FB_DUMP_FLIPS` dumps on `FLIP_STALL`, so it dumps the clear. Presenting a back buffer from the SDL thread skips the guest's own scanout. The picture is the buffer `PCRTC_START` names.

Copying 640×480×4 on every CRTC change is a suspect for the ~11 fps. Do not rate-limit until a boot shows the copy dominating, and do not claim 60 fps. The left half of the sky is still flat `0x7F7F7F`. Batches stayed untextured (formats `0x19` and `0x24`, plus a few DXT `0x0C` late in the log, "0 textured"). There is no HD pack and no texture-replace slot.

## The stall before the callback

This section is `pipeline/launch-frame.log`, the boot before `sub_00241C00` was called. The scanout boot ended in the same function; its peek is in "The same boot returned to the spin" above. Watchdog at 180 seconds (line 7206), `EXIT:3`. Guest `esp=0x00F7F30C`. `eax=0`, `edx=6`, `ebx=0x00FB4C03`, `esi=3`, `edi=0x0154D80C`. Same stack shape as the 90 second run, so it sat here for at least the last 90 seconds.

The main thread is inside `sub_00242500` (`src/recomp/gen/recomp_0032.c`, `loc_00242530`):

```
eax = MEM32(0x55C450);
if (eax == 0) goto loc_00242530;   /* pure spin, no RECOMP_BACK_EDGE */
```

Return address `0x00240E73` on the stack is the instruction after `call 0x242500` in `sub_00240E50`. The 12-byte frame under it matches `sub esp, 0xC` plus the performance-counter result (`edx` high dword 6). The spin has not returned. `[0x55C450]` stayed 0.

Call chain, return addresses are the next instruction:

- `sub_000188D0` calls `[eax+0x94]` at `0x000189FC`, return `0x00018A02`.
- `sub_002416C0` calls `sub_00240E50` at its first instruction, return `0x002416D0`. Saved `ebx` `0x00FB4C30` with `mov bl, [esp+0x10]` is the live `ebx` `0x00FB4C03`. This function later kicks D3D (`sub_004B5A90`, `sub_004B5D70`). The stall is before that kick.
- `sub_00240E50` calls `sub_00242500` because both `[0x55C450]` and `[0x55C458]` were 0. After the spin it calls `sub_00242570`.

`0x55C450` is the head of the "frame has been displayed" list. Tail is `0x55C454`. Init in `sub_00240B00` zeroes `0x55C450`, `0x55C454`, `0x55C458`, `0x55C45C`.

The function that links a surface onto that list is `sub_00241C00` (`recomp_0032.c` around line 18071). Nothing in the XBE calls it. The only reference is a pushbuffer immediate written by `sub_00241CD0` (`game_render`):

```
mov [eax], 0x00081D8C     ; count 2, subchannel 0, method 0x1D8C, incrementing
mov [eax+4], 0x00241C00   ; sub_00241C00
mov [eax+8], edi          ; slot index, the autoincremented method 0x1D90
```

Header `0x00081D8C`: count = `(w >> 18) & 0x7FF` = 2, subchannel = `(w >> 13) & 7` = 0, method = `w & 0x1FFC` = `0x1D8C`, bits 1:0 = 0 so the second data word is method `0x1D90`. The walker in `nv2a_pb_scan.c` `pb_walk_segment` feeds those as two `exec_word` calls.

`nv2a_pb_exec_method` case `0x1D8C` (`nv2a_pb_exec.c` around line 4654) stores the parameter as `s_gpu.zstencil_clear` and does not call it. `0x1D90` stores `s_gpu.clear_color`. `PCRTC_START` stayed 0. The register write is `MEM32(0xFD600800) = eax` inside the guest callback. `(-44038144 & 0xFFFFFFFF) == 0xFD600800`. The tick reads `regs+0x600800`. The log line is gated on `s_nv2a_trace`, so a missing log line is not proof. Peek the register.

D3D emits the same method with data that is not code: `0x00400094` (68 bytes into `sub_00400050`) and `0x00400B80` (352 bytes into `sub_00400A20`). `recomp_lookup` is by exact entry, so those must not be called. A parameter is a callback only when `recomp_lookup` or `recomp_lookup_manual` returns a function.

`sub_00241B70` is stored once, at device init, as `[device+0x1DB8] = 0x00241B70` where device is `[0x004C5DA8]`. Nothing in the XBE loads that field. It did appear once in the 16-deep icall window during the stall, so something called it indirectly. It publishes `0x55C450` only from a node already queued at `0x557A58`, and the first pop does not set `0x55C450` when `[0x55C464]` is 0. It records the node into `0x55C464` and writes `PCRTC_START` from `[node+0x14]`. The vblank queue is empty because `sub_00241C00` never ran.

`sub_00241C00` itself, one cdecl argument at `[esp+4]` (the slot), `ret` (callee does `esp += 4` only; the caller pops the argument):

- If `[0x53BFE0] != 0`: take the surface at `[slot*4+0x55D548]`, set `[0x53BFDC]=1`, append it to the vblank queue `0x557A58` / `0x557A5C`. This path does not write `0x55C450`.
- If `[0x53BFE0] == 0` and `[0x53BFDC] != 0`: append that surface straight onto `0x55C450`. This is the path that wakes the spin.
- Otherwise: if `[0x55C464]` is set, link that object onto `0x55C450`. Then `[0x55C464] = surface` and write `PCRTC_START` from `[surface+0x14]`.

`sub_00241CD0` rewrites `[0x53BFE0]` from the byte at `[0x55C220+0xB0]` on every submit. `[0x53BFDC]` becomes 1 only after the first callback. One callback can queue a node and set PCRTC and still leave the spin in place until a second retirement. Peek `0x55C450`, `0x55C464`, `0x557A58`, `0x53BFE0`, `0x53BFDC`, and `0xFD600800` on the next boot. Writing `0x55C450` from the host hides which path ran.

The icall ring is global and oldest-to-newest. The last value on the 180 second dump is `NtWaitForSingleObjectEx`. That is another thread. The main thread's spin makes no icalls. Kernel ordinals keep climbing (DPC thread `esp=0x007BFFCC`). The stack names the stall.

Vblank was healthy through vblank 10800: gaps 16.2–17.2 ms, ack give-ups 0, late acks 0, declined 0. `[PB] 0 pushbuffer calls followed` means the segment contained zero CALL opcodes. The draws were in the segment itself. `RECOMP_PB_WALK=dma` is the only path that latches method `0x0310` into PGRAPH `0x400B10`. This stall does not need that latch. Method `0x0310` on subchannel 5 is the kickoff marker, not `SET_DITHER_ENABLE`.

`RECOMP_GUEST_LOCK` is off unless the env var is exactly `1`. The launch does not set it. The spin has no kernel call and no `RECOMP_BACK_EDGE`. Turning the lock on does not create the missing callback. DPCs run without that lock on purpose.

There is a second infinite wait that is not this stack frame. D3D calls `KeWaitForSingleObject` on `device+0x1DBC` with a NULL timeout at `0x004B5380` and `0x004B9613` (thunk `0x4EE418`, ordinal 159). Leave it until the main thread has left `sub_00242500`.

## cmpxchg8b, after the list is non-empty

`sub_00242570` (`recomp_0032.c` line 19611) is the function `sub_00240E50` calls once `[0x55C450]` is non-zero. When head equals tail it executes:

```
edx = head; eax = tail; ecx = 0; ebx = 0; edi = 0x55C450;
RECOMP_UNIMPL("lock cmpxchg8b qword ptr [edi]", 0x002425E6);
```

`cmpxchg8b` compares `EDX:EAX` with the qword at `[edi]` (`EDX` high, `EAX` low) and, on match, stores `ECX:EBX` (`ECX` high, `EBX` low). Head equals tail on this path, so the compare matches and the store writes 0 to both `0x55C450` and `0x55C454`.

`recomp_unimpl` in `src/recomp_manual.c` is a logged no-op. The generated code does not read ZF. It saves `edx` and `eax` after the instruction and compares them with the original head and tail. A no-op leaves `edx` and `eax` unchanged, so the compare takes the success return at `loc_0024262B`. It does not spin. The success return hands back the node and does not pop the list, because the pop was the store of 0. The list stays occupied, and the next wait returns the same node.

This is the only `cmpxchg8b` in the generated tree. The exchange lives in `src/recomp_manual.c` `recomp_unimpl`, for `qword ptr [edi]` only, on the TLS registers (`eax` in the generated code is `#define eax g_eax`). A plain `extern uint32_t g_eax` is not that symbol. The helper is declared `RECOMP_TLS` / `__thread`. On a match it stores `ebx` at `[edi]` and `ecx` at `[edi+4]` and sets ZF (`g_eflags` bit `0x40`). On a mismatch it loads the qword into `eax:edx` and clears ZF. It skips the no-op log. Leave the generated TU alone. The scanout boot logged `[CMPXCHG8B] [0055C450] swapped`. The 180 second return to `sub_00242500` is an empty list again, not a cmpxchg that failed to exchange.

## The patch that ran

Both edits are in the runtime and were linked before the sky frame. Leave `src/recomp/gen/` alone. Do not regenerate. The scanout present was added in the same files after this list: `nv2a_pb_present_pcrtc` in `nv2a_pb_exec.c`, called from the `PCRTC_START` trace in `xbox_memory_layout.c` when the register changes. `RECOMP_PB_EXEC` turns that trace on, so the baked executor keeps the present. Do not undo the callback, the cmpxchg, or that present.

1. `xboxrecomp/src/kernel/nv2a_pb_exec.c`, in `nv2a_pb_exec_method`.
   - Remember a subchannel-0 method `0x1D8C` parameter when `recomp_lookup` or `recomp_lookup_manual` finds an exact entry.
   - On the next word, if it is method `0x1D90`, call that function with the `0x1D90` parameter as the cdecl argument. Any other next method drops the pending call.
   - Keep storing the word in `s_gpu.zstencil_clear`, so D3D's real clears (`0x00400094`, `0x00400B80`) stay clears.
   - The walker runs on `nv2a_ack_thread` in `xbox_memory_layout.c`. That thread's `g_esp` starts at 0. `xbox_worker_stack_alloc()`, set `g_esp` to `XBOX_WORKER_STACK_TOP(slot)`, push the argument, push a dummy return 0, call, restore every register you saved, `xbox_worker_stack_free`. `kernel_run_dpc` in `kernel_bridge.c` (around line 2681) is the save/call/restore pattern. The callee's `ret` only does `esp += 4`. Restoring the saved `g_esp` drops the argument.
   - Do not take `RECOMP_GUEST_LOCK` around the call. The main thread is in a pure spin. `xbox_GuestCpuEnterCallback` stays a no-op while the lock is off. Do not set the env var.
   - Log the first few calls (`[PB] present callback ...`) and then stop. A flood hides the next stall.

2. `src/recomp_manual.c` `recomp_unimpl`, the `cmpxchg8b [edi]` case above.

Then, with no `EscapeFromButch` process:

```
export PATH="$HOME/.local/bin:$PATH"
cd /home/ian/projects.local/escape-from-butcher-bay/build
ninja -j1
```

Launch from this tree, not from `play.sh`. The frame boot set these in the environment. `RECOMP_PB_EXEC` and `RECOMP_VBLANK` are now baked, so a later boot can omit them:

```
SDL_VIDEODRIVER=wayland
WAYLAND_DISPLAY=wayland-1
XDG_RUNTIME_DIR=/run/user/1000
DISPLAY=:0
RECOMP_PB_EXEC=1
RECOMP_VBLANK=paced
RECOMP_WATCHDOG_SECS=180
RECOMP_PEEK=0x004C5DA8,[0x004C5DA8]+0x2c,[0x004C5DA8]+0x30,0x8003F000,0x55C450,0x55C464,0x557A58,0x53BFE0,0x53BFDC,0xFD600800
```

`stdbuf -oL -eL`. Cwd is this tree. Leave `RECOMP_PB_WALK`, `RECOMP_ASYNC_IO`, and `RECOMP_GUEST_LOCK` unset. The watchdog `_exit(3)` is the tool working. Kill the process when the watch ends. Do not leave it running. Do not press New Game or any menu. Do not grim a black window or a window that still shows the wallpaper.

A real frame is both of these: the title `draws:` count is nonzero, and a one-window grim of the focused client shows guest pixels. The sky grim met that. Title FPS is the window present rate. `draws: 0` with a black client is still the clear. Focus the window before grim. A grim of a covered window is the desktop.

The first retirement only fills `0x55C464` and PCRTC when that word starts at 0. Later peeks on the scanout boot showed the list occupied, then empty again at the watchdog. Read the peeks before changing the call. Do not hand-write `0x55C450`.

The bake and the relink are done. The baked binary has not been booted. Leave `[STR]`, `[SEM]`, and `[POLL]` until the empty-list return is understood. The NAS `RECOMP.md` is still unwritten. When it is written, date it 2026-11-19 and include the missing `0x00355600` entry, the `0x1D70` semaphore at `0x8003F000`, host `PulseEvent` not waking a waiter, this present callback, the cmpxchg exchange, PCRTC scanout, the partial sky at about 11 fps, and the return to the empty list before the 180 second watchdog. Bake `RECOMP_PB_WALK=dma` only if a later hang is the `0x400B10` latch. Bake `RECOMP_ASYNC_IO` only if a later result shows the worker needs it.

## Baked and unbaked

`src/main.c` bakes, with `setenv(..., 0)` so a caller can override:

- `RECOMP_FB_WINDOW=1`
- `RECOMP_PRESENT_VSYNC=1`
- `RECOMP_EXT_VMA=1`
- `RECOMP_AC97_READY=1`
- `RECOMP_PB_EXEC=1`
- `RECOMP_VBLANK=paced`

Still unset, on purpose:

- `RECOMP_PB_WALK` (the `0x400B10` latch was not this stall)
- `RECOMP_ASYNC_IO`
- `RECOMP_GUEST_LOCK`

The semaphore target in `main.c` stays. It is a function call, not an env var. The `0x1D70` handler runs while the executor walks methods, which an app-grid launch now does because `RECOMP_PB_EXEC` is baked.

## Diagnostics still compiled

The grim showed guest pixels, and the same boot then sat in the empty-list spin. Leave these until that stall is closed. They can come out on the cleanup rebuild after that:

- `[STR]` in `src/recomp/gen/recomp_0041.c`. It did not fire after the `0x00355600` dispatch. Removing it is the one allowed edit to a generated file, and only after a frame.
- `[SEM]` in `nv2a_pb_exec.c` on method `0x1D70`.
- `[POLL]` in `kernel_bridge.c`. The 2000-iteration stall dump never fired.

## xboxrecomp edits (uncommitted)

`git -C xboxrecomp status` on 2026-11-19:

- `src/d3d/d3d8_gl.c` window modes
- `src/kernel/kernel_bridge.c` exception log, `[READ]` ctx, `[POLL]`
- `src/kernel/nv2a_pb_exec.c` `[SEM]`, the `0x1D8C` callback, and `nv2a_pb_present_pcrtc`
- `src/kernel/nv2a_pb_scan.c` callback step in `exec_word`
- `src/kernel/xbox_memory_layout.c` PCRTC present on register change
- `src/platform/win32_compat.c` PulseEvent
- `src/video/fb_present_sdl.c` window modes
- `src/video/host_window.h` untracked, the Wayland scale fix

`src/main.c`, `src/recomp_manual.c`, and the generated tree are this game, not the xboxrecomp clone.

## Standing rules

- On omarchy, prefix any remote build with `BUILDFLEET_LOCAL=1` at the very start of the
  command; the build hook denies `cmake --build` over SSH otherwise.
- Run one game instance at a time. Stop it with the pid you recorded, and confirm no
  `EscapeFromButcherBay` process remains before relinking.
- Keep `game_files/`, `src/recomp/gen/` and certificate material local. Never commit them.
- Trust the game's own counters (`[PB] present … content … fps`) over the window title,
  and treat a screenshot as proof only when it shows level content, not a menu or a
  stale frame.
- The naming table and class table are generated data. Regenerate them with
  `coverage.py`; do not hand-edit.
- Leave generated TUs alone. Deleting `[STR]` waits until the empty-list return is closed. Do not regenerate. `--split 250` already worked. Ghidra naming was skipped. `--text-only` drops code this title needs.
- Leave the PulseEvent fix, the `0x00355600` dispatch, the semaphore target, and the APU/AC'97 pair in place.
- The string-reader `+1` skip is correct. `test HI8(eax), 0x40` at VA `0x00357893` is `test ah, 0x40` (`f6 c4 40`). The lifter did not mis-lift it.
- `xbox_HeapAlloc` does not clamp. Do not `ReserveAlloc` 2 GB and do not clamp `0x780042C0`.
- `RtlRaiseException` logs and returns. An MSVC C++ throw (`0xE06D7363`) is ignored by that logger. Do not start with a general SEH unwinder. The old throw was `sub_004252B0` after the missing-reader alloc returned 0. A later one fired from `0x0041E95D` when `vug_new.xmv` was closed after a single `0x13000` prefix (`pipeline/ds4-kbd3.log`, then signal 11). Leave XMV reads intact.
- File cache under `~/.local/share/xboxrecomp/Cache` is the game's level cache. Leave it.
- `D:\ExtraContent\Offline01\Surfaces\` returns `0xC0000034`. That path is optional. Font opens succeeded (`Content/Fonts/`).
- No community HD texture pack and no texture-replace slot. Do not invent a hook and do not download a pack.
- Controller prompts are drawn by the game. SDL maps DualShock Cross to Xbox A. The Eternal Darkness udev light-bar rule is for that game's hidraw. This title does not use it. The user is uid 1000, groups `ian` and `wheel`, not `input`.
- Do not press through menus. Do not leave the process, a watcher, or a monitor running.
- Shell scripts without `set -e` report exit 0 when a tool fails. Trust a `BUILD_EXIT` echoed into the log.
- Pre-existing warnings (`-Wnonnull`, `-Wcomment`, unused-function, sign-compare) are not this bug.

## Launch evidence worth trusting

From `pipeline/launch-frame.log` and the earlier `pipeline/launch-pulse.log`:

- `[GPU] rasterised 1608 triangles; 0 batches skipped`
- `[GPU] 224263 pixels written`, brightest `0x005F5A46`, then frozen
- draw surface `0x002EC000`, clear surface `0x00418000`
- `[GPU] 0.00 fps (1 flips)` repeated. The 1 is cumulative.
- `[PB] 0 pushbuffer calls followed`
- 339 unhandled methods, 152 distinct. Frequent ones include `0x0310`, `0x0110`, `0x0100`, `0x0394`, `0x0398`. `0x0100` is NOP. `0x0110` is unhandled. `0x1D8C` is handled as a z-clear store.
- Vblank line: `vblank 10800: last 600 in 10000 ms, gap 16.2-17.2 ms, ack give-ups 0, late acks 0, declined 0`
- Watchdog peek: `[004C5DA8]=004C3900 [004C392C]=00000045 [004C3930]=8003F000 [8003F000]=00000043`
- USER PUT=GET=`0x00548D20`. PFIFO PUT=GET=0.
- Stack word at `GS 00F7F318` is `00240E73`.

From `pipeline/launch-cb.log`, the boot that showed the sky:

- Title at the grim: `Riddick | FPS: 11.5 | draws: 3`. Shot `/tmp/riddick-scanout.png`.
- `[PB] present callback 0x00241C00` arguments 1 through 8. `[PB] scanout` of `801C0000`, `802EC000`, `80418000`, pitch 2560.
- `[CMPXCHG8B] [0055C450] swapped` for `01594A68`, `01594A9C`, `01594AD0`.
- `[GPU] 0.00 fps (1 flips)` the whole boot. Draws climbed through 3064, brightest `0xFFFFFFFF`, then the count stuck.
- Watchdog peek quoted in "The same boot returned to the spin". Vblank 10800 healthy. PUT=GET=`0x0060C7C0`.

Scripts from those boots are still under `/tmp` (`launch-cb.sh`, `watch-cb.sh`, `launch-frame.sh`, and the poll/pulse variants). They are historical. `launch-cb.sh` truncates `pipeline/launch-cb.log`. Copy that log before a new boot. Write a new script for the next boot.
