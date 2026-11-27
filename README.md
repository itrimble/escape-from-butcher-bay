# Escape from Butcher Bay — Native macOS (Metal) & POSIX Recompilation Runtime

Static recompilation runtime, native Apple Silicon **Metal / MetalFX / Hybrid RT** NV2A renderer, OpenGL/GLES fallback, input layer, and tooling for *The Chronicles of Riddick: Escape from Butcher Bay* (Original Xbox), built on [`xboxrecomp`](xboxrecomp/).

> **No copyrighted game assets or lifted guest code are included in this repository.**
> You must provide your own legally obtained retail Xbox copy of *The Chronicles of Riddick: Escape from Butcher Bay* to extract `game_files/` and generate `src/recomp/gen/` and `src/recomp_missing_entries.c` locally.

## Highlights (Apple Silicon macOS)

- **Locked 4K 60.00 FPS on Apple M4 Max** with native **macOS Game Mode** (`Game Mode: On` in Fullscreen Space) via a direct arm64 Mach-O `.app` bundle.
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
| `F5` / `Shift+F5` | Toggle Hybrid RT Shadows / Toggle macOS XDR EDR HDR Output |
| `F6` | Toggle MetalFX 4K Spatial Upscaling |
| `F7` | Cycle CAS Sharpness (`Off` → `0.35` → `0.55` → `0.80`) |
| `F8` | Toggle Procedural Micro-Detail |
| `Shift+F7` / `Shift+F8` | Decrease / Increase Active Aim Sensitivity (Mouse or Stick, ±0.10×) |
| `F9` / Left-Click | Lock / Release Mouse + Keyboard FPS Capture |
| `F10` | Toggle Native-4K Live Settings & Controls Overlay |
| `F11` / `Cmd+F` / `Alt+Enter` | Toggle macOS Fullscreen Space (`Game Mode: On`) |
| `F12` / `Shift+F12` | Cycle Button Glyphs (`Auto` / `PS` / `PC` / `Xbox`) / Toggle Aspect (`16:9` ↔ `4:3`) |

## Documentation

- [`Handover.md`](Handover.md) — Current architecture, configuration table, build/test commands, and engineering history
- [`Playability.md`](Playability.md) — Playability notes and verification status
- [`AGENTS.md`](AGENTS.md) — Repository layout and coding guidelines
- [`reports/`](reports/README.md) & [`blog/`](blog/2026-11-20-butcher-bay-on-a-mac/README.md) — Porting diary and deep-dive graphics reports

## License

The embedded `xboxrecomp` toolkit is licensed under the MIT License (see [`xboxrecomp/LICENSE`](xboxrecomp/LICENSE) and [`xboxrecomp/NOTICE`](xboxrecomp/NOTICE)). All game trademarks and assets belong to their respective owners and are excluded from this repository.
