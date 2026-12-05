# Differential Naming and the 2026 Butcher Bay Remake Roadmap

Captured **2026-12-03** for future work after the differential naming exercise completes.

Status at capture: the profiler, seed symbol table, dump parser, and gated Linux build are
working. The first real five-window capture ran on **omarchy** (16 GB, Navi 23) on
2026-12-03, producing `dump.1`-`dump.5` and a 2,257-row control-subtracted diff under
`pipeline/omarchy-profile-20261203/`. Because `13.Abbott` still stalls on the Linux loading
screen, the gameplay actions were captured on the tutorial `01.Escape` save instead; the
pause/menu window is from that same run. The first reviewed names are in
`first_batch_symbols.csv`.

Once the differential naming pipeline maps the core gameplay, camera, AI, and rendering
functions in *Escape from Butcher Bay*, we stop treating the binary like a black box and can
build real 2026-standard remake features on top of the MetalFX/RT and Steam Deck ports.

## 1. 2026-Standard Remake & QoL Upgrades

- **True 16:10 & Ultrawide Support:** Hook the camera projection and 2D HUD layout functions
  directly to fix aspect ratio, FOV, and reticle/menu scaling cleanly on Steam Deck
  (`1280x800`) and ultrawide monitors without stretching.
- **Native Raw Mouse & Gyro Aim:** Instead of translating mouse or Deck gyro input into fake
  Xbox thumbstick values, inject pitch/yaw deltas straight into the player look function for
  crisp, zero-acceleration aiming.
- **Clean Chapter / Level Picker:** Call the game's own checkpoint-load routine directly from
  a Recomp menu so players can jump to any level without triggering the `campaignmap` teardown
  race.
- **Modern Controls:** Add toggle-eyeshine, toggle-crouch, quick weapon switching, and
  aim-assist tuning directly in the input handler.

## 2. Next-Level Graphics & Metal RT Mods

- **Game-Aware Ray-Traced Lighting:** Right now the Metal RT pass has to infer geometry and
  lighting from NV2A draw calls. With named entity/light functions, you can pass exact light
  positions, colors, muzzle flashes, and flashlight cones straight to Metal for cleaner
  shadows and dynamic bounce/contact lighting.
- **LOD & Draw-Distance Unlock:** Override the original Xbox's aggressive mesh LOD and
  portal-culling thresholds so characters, props, and prison corridors stay at maximum detail.
- **True Photo Mode / Free Cam:** Freeze the simulation tick while keeping the camera update
  and Metal renderer active so you can fly around Butcher Bay at 4K/60.

## 3. Fun Gameplay & Sandbox Mods

- **Stealth & AI Overhaul:** Tweak guard vision cones, hearing radii, light-gem/shadow-detection
  thresholds, or add a hardcore stealth mode where alarms are deadlier.
- **Eyeshine Upgrade:** Hook the Eyeshine toggle to drive a custom Metal shader (e.g., cleaner
  low-light contrast, subtle edge highlight on enemies, or removing the harsh washout in
  bright areas).
- **Combat & Weapon Sandbox:** Adjust melee counter-kill timing windows, weapon recoil/damage,
  or spawn late-game gear (like the Riot Guard mech or tranquilizer/assault weapons) into early
  prison hubs.
- **Arena / Horde Mode:** Use the named AI-spawner and health/death functions to turn areas
  like the Pit or Courtyard into a replayable wave-survival mode.

## 4. Faster Bug Fixes on Mac & Steam Deck

- **Direct Root-Cause Fixes:** Instead of guessing what `sub_0049B476` (the `DSOUND` wild call)
  or `sub_004BD460` (the top Deck perf hotspot) is doing, named callers and struct layouts let
  us fix audio bugs, eliminate the 46-second `Z:\FileCache` copy stall, and optimize the Deck's
  GL path in minutes rather than days.

---

# Differential Naming Runbook

Build into a separate `build-profile/` directory so the default `build/` stays uninstrumented,
run the five-action `SIGUSR1`/`SIGUSR2` capture against `13.Abbott`, and feed the dumps into
`name_from_profile.py`.

## 1. Build the Profiled Binary (Separate Build Tree)

Keep `build/` untouched so normal runs do not pay the `-DRECOMP_CALL_PROFILE=1` recompile cost.

```bash
cmake -S . -B build-profile -G "Unix Makefiles" \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
  -DRECOMP_CALL_PROFILE=ON
cmake --build build-profile --target EscapeFromButcherBay --parallel 1
```

Verification: `build-profile/EscapeFromButcherBay` links cleanly with
`src/recomp_profile.c`, and:

```bash
nm build-profile/EscapeFromButcherBay | grep recomp_call_profile_hit
```

returns a symbol.

## 2. Run the Five-Action A/B Capture on `13.Abbott`

Boot `build-profile/EscapeFromButcherBay` with `RECOMP_CALL_PROFILE=1` and
`RECOMP_TRACE_DUMP_PATH=/tmp/efbb-prof/dump`, load `13.Abbott` through the retail Checkpoints
menu using the working `RECOMP_PAD_LIVE` sequence, and send `SIGUSR1` (clear/arm) and
`SIGUSR2` (dump) around each three-second window.

Suggested environment:

```bash
export RECOMP_CALL_PROFILE=1
export RECOMP_TRACE_DUMP_PATH=/tmp/efbb-prof/dump
export RECOMP_PAD_LIVE=/tmp/efbb-prof/pad
export RECOMP_SAVE_DIR=/tmp/efbb-saves-i1full/xboxrecomp
mkdir -p /tmp/efbb-prof
: > "$RECOMP_PAD_LIVE"
```

1. **Control (`dump.0.txt`):** `SIGUSR1` -> 3 s idle (no input) -> `SIGUSR2`.
2. **Action 1 - Pause/Menu (`dump.1.txt`):** `SIGUSR1` -> `start:500`, wait 2.5 s ->
   `SIGUSR2` -> `start:500` to unpause.
3. **Action 2 - Move Forward (`dump.2.txt`):** `SIGUSR1` -> `lup:2000`, wait 1 s ->
   `SIGUSR2`.
4. **Action 3 - Interact/Jump (`dump.3.txt`):** `SIGUSR1` -> `a:500`, wait 2.5 s ->
   `SIGUSR2`.
5. **Action 4 - Attack (`dump.4.txt`):** `SIGUSR1` -> `rt:500` (or `x:500`), wait 2.5 s ->
   `SIGUSR2`.

Verification: five non-empty dump files exist, and the game stays near 60 FPS during the
capture.

## 3. Diff, Map, and Spot-Check the Isolated Functions

```bash
python3 tools/function_names/name_from_profile.py \
  --control /tmp/efbb-prof/dump.0.txt \
  --action pause=/tmp/efbb-prof/dump.1.txt \
  --action move=/tmp/efbb-prof/dump.2.txt \
  --action interact=/tmp/efbb-prof/dump.3.txt \
  --action attack=/tmp/efbb-prof/dump.4.txt \
  --json /tmp/efbb-prof/symbols_diff.json \
  --csv /tmp/efbb-prof/symbols_diff.csv
```

Verification:

- The control dump contains the steady-state loop functions, including seeded symbols such as
  `present_enqueue_callback` and `present_wait_spin`, confirming the bitmap is capturing real
  traffic.
- Each action diff isolates a small, focused set of `status=review` functions. If an action
  returns zero unique hits, confirm the game was unpaused and `RECOMP_PAD_LIVE` registered the
  button.

## 4. Review and Commit the First Batch

1. Open the generated JSON/CSV and inspect 5-10 high-signal `status=review` functions in
   `src/recomp/gen/` to confirm their behavior matches the action.
2. Promote the verified ones into `tools/function_names/known_symbols.csv`.
3. Confirm no stray `EscapeFromButcherBay` process is running
   (`pgrep -af EscapeFromButcherBay`) and commit the profiler plus the seed table cleanly.

---

## Implementation Notes (current tree, 2026-12-03)

These differ from the original sketch, so use these names when the build is available:

- The build option is `RECOMP_CALL_PROFILE=ON` (CMake), and the runtime env is also
  `RECOMP_CALL_PROFILE=1`.
- `src/recomp_profile.c` writes one VA per line at **exact byte granularity**.
- The dump writer currently numbers files from **`.1`**: the five windows produce
  `.1` through `.5`, not `.0` through `.4`. Rename them to `dump.0.txt` through
  `dump.4.txt` before running the parser, or adjust `g_dump_sequence` if the `.0` naming is
  preferred.
- The parser does **not** have `--out`; it writes two files with `--json` and `--csv`.
- The pad token for the right trigger is `rt`, not `rtrigger`; `x` is also valid.
- Seeded hot spots live in `tools/function_names/known_symbols.csv` and cover 11 functions,
  including `present_enqueue_callback`, `present_pushbuffer_callback`, `present_wait_spin`,
  `surface_element_reader`, `dsound_callback_loop`, `dsound_sigsegv_site`,
  `renderer_hot_sample`, and `guest_thread_worker`.
- The direct-call profiler covers the `RECOMP_ABI_CALL` sites only; plain direct calls and
  indirect calls remain outside the bitmap.
- The omarchy run required a Linux x86-64 MMIO decoder addition for `TEST r/m, imm` (`F6`/`F7
  /0`), because GCC emitted `test dword ptr [reg+index+disp], imm32` while polling the APU.
  Without it the guest took a SIGSEGV during `XInitDevices`.
- omarchy's `/home` was read-only, so the source/build/saves were staged under `/tmp`; the
  `game_files` directory was symlinked read-only. The game cache lives under
  `/tmp/efbb-home/.local/share/xboxrecomp/Cache`.
- Results and images are preserved in `pipeline/omarchy-profile-20261203/`: five dumps,
  `symbols_diff.{json,csv}`, `first_batch_symbols.{json,csv}`, `pause-menu.png`,
  `tutorial-gameplay.png`, and the run/build logs.
- `RECOMP_NV2A_FIXED_DEPTH=1` initially crashed inside radeonsi at
  `export_fixed_depth()`'s `glReadPixels(GL_RED, GL_FLOAT)` because the export FBO had no
  color attachment. The Linux-only direct packed-depth readback is in commit `4f189a3`.
  On `01.Escape` the ordered `wdepth=1` path disappeared and FPS rose from ~2 to ~50; 24
  stencil-only `wdepth=0` ordered draws remained. The captured frame still looked like a
  loading/menu composition, so clean in-level rendering is not yet confirmed.

## Declared naming scope (2026-12-05)

"100% named" would be a false claim against the whole binary, so the scope is fixed here and
the coverage command measures exactly this:

| term | meaning |
|---|---|
| total | functions the recompiler emitted, counted from `src/recomp/gen/recomp_funcs.h` |
| observed | distinct guest VAs in the five committed profile dumps |
| named | observed VAs with a row in `tools/function_names/known_symbols.csv` |
| rejected | observed VAs without a name, each carrying a reason; the reason records whether the function was reviewed and refused, or deferred |
| solved class | a registry class with at least one labelled slot, or one that inherits a solved table without an override |

The denominator is the observed set. A function reached only through an indirect call never
enters the presence bitmap, so it is outside this scope by construction; the report says so
instead of implying whole-binary coverage.

`python3 tools/function_names/coverage.py` prints the counts, the class and slot coverage and the
reconciliation assertion; `--check` exits non-zero when the artifacts disagree; `--write`
regenerates the disposition and class tables; the four `--audit-*` flags run the individual
checks. Everything reads committed files.
