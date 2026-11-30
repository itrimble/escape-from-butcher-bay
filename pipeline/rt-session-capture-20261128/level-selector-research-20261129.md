# Level selection and repeatable rendering research — 2026-11-29

## Findings for this project

The existing selector uses Starbreeze's `campaignmap` through `deferredscript` on the guest simulation thread. F2 opens the selector; F3/F4 request adjacent levels. `--level` waits for 90 simulation ticks and then requests the map. It is a sensible foundation and permits subsequent in-process changes without restarting through the copyright screen. It does not prove all maps, spawns, quest flags, camera positions, or transitions are correct.

The current `[WARP] active map` callback runs before the guest's change-map function, making it a request observation, not completion. The sweep's subsequent successful target `_Server.XDF` open and fresh presentation samples are useful evidence, but are still not proof of the rendered scene or gameplay readiness. A still image with visible pixels is weaker: a splash, loading screen or old scene can also satisfy it. The selector end-to-end test's current brightness check therefore cannot alone prove a correct warp. A one-slot command queue also means rapid requests need explicit completion and supersession handling.

Startup still initializes the guest and reaches the simulation loop before `--level` dispatches. It does not restore a suspended level. Hiding or skipping a splash is a separate boot-path investigation; do not bypass initialization merely to make the startup screen disappear. Existing same-process captures avoid repeated boot where stable, but sequential switches need further multi-level validation, timeout/recovery, and state isolation.

## External approaches

1. **Engine map commands.** Unreal documents loading a map at startup or switching maps while running using `OPEN` and `TRAVEL`. The PC Developer's Cut of this game is documented by a cheat guide as having `map "level name"`; it is a different release and does not establish that the Xbox `campaignmap` command has identical semantics. Sources: [Epic documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/running-unreal-engine), [Game Genie Developer's Cut guide](https://gamegenie.com/cheats/pc/chrriddickdev.html).
2. **Warps plus state constraints.** [DK64Recomp-NX](https://github.com/Trinalord777/DK64Recomp-NX) offers in-game warp tools but requires a loaded file, warns of story effects, and documents a fix for warping too early. The [gz Ocarina of Time tooling](https://github.com/glankk/gz/blob/master/USAGE.md) similarly warns about warping before a save is initialized. These are useful analogies, not evidence that the same specific bugs exist here.
3. **Emulator snapshots.** [xemu](https://xemu.app/docs/snapshots/) snapshots include the emulated machine and disk state, can be bound to keys, and have disc/controller and save-visibility caveats. Its [graphics-debugging guide](https://xemu.app/docs/dev/debug/graphics/) recommends snapshots for revisiting problem areas and graphics tools for investigation. These snapshots are for xemu; they are not drop-in save states for our recompiled runtime or its Metal ray tracer. xboxrecomp's [D3D translation notes](https://github.com/sp00nznet/xboxrecomp/blob/main/docs/technical/d3d-translation.md) describe a narrower xemu device-context capture requiring pointer fixups, not complete state portability.
4. **GPU capture and replay.** Apple documents [programmatic Metal capture](https://developer.apple.com/documentation/xcode/capturing-a-metal-workload-programmatically?changes=_9) and [GPU trace replay](https://developer.apple.com/documentation/xcode/replaying-a-gpu-trace-file?changes=_9). This can make one workload inspectable without repeatedly navigating the game. It is a graphics-command snapshot, not a running gameplay checkpoint, and compatibility/performance vary by device and OS. Capture has overhead and should be disabled for normal performance measurement.
5. **Repeatable image tests.** [Epic's screenshot comparison documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/screenshot-comparison-tool?application_version=4.27) describes fixed camera/resolution, settling, buffer inspection, local and global error tolerances, and disabling noisy effects. [RT64's developer documentation](https://github.com/rt64/rt64/blob/main/TEXTURE-PACKS.md) describes pausing the debugger to freeze draw calls. Same-frame RT-on/off, shadow and depth buffers are preferable to comparing unrelated animated runs, but must carry matching frame provenance.

## Recommended order

0. Done on 2026-11-30: step 1 below. The guest's own level identity and level-load
   counter were found and validated; see `pipeline/level-scene-signal-20261130.md`.
   The picture behind the signal was checked on the same day with
   `tools/mac/verify_scene_ready.py`: 12 of 13 scene-ready transitions landed on the
   requested level's geometry, and the one that did not (`I1_Abbott`) is a level the
   switcher had scored as a pass on the strength of a single lit frame. The remaining
   order is unchanged.

1. Find and validate a real guest load-completion/scene identity signal, plus explicit request IDs, failure/timeout and supersession. Keep package-open and fresh-frame checks as corroboration rather than claiming proof.
2. Run and document a same-process switch matrix: early, middle, late and cutscene maps, repeated and rapid transitions, fresh isolated save state, target scene, spawn/camera and post-switch frames. Check continued responsiveness and preserve raw evidence.
3. Define named capture scenarios with map ID, game/build hash, save provenance, story setup, camera or recorded inputs, warm-up and frame IDs; fail closed when identity or capture provenance is uncertain. Frame-stepped inputs are useful only after replay determinism is measured; do not claim deterministic playback from wall-clock controller presses.
4. Investigate a debug pause/frame-step or reproducible scene camera, then test Metal capture for difficult individual frames. Continue using same-frame A/B and synthetic GPU tests; GPU traces complement rather than replace live multi-frame coverage.
5. Consider native gameplay snapshots only after a feasibility study of guest memory, CPU/thread contexts, kernel objects, I/O, timers, GPU resources and versioning. The engineering cost and restore correctness are currently unknown; simple guest RAM copying is not enough to claim safe restoration.

## RT investigation status

On the current diagnostic build, three Diner frame records showed 32 BLAS builds, total build drops 6/8/8 and view-space deformed build drops 4/6/6. The corresponding camera diagnostic had 11,839/1,652/1,599 approximate misses, but asynchronous texture reuse can weaken the sequence association; no dropped-draw identity is established. These are diagnostic captures, not visual-quality or performance acceptance. Raw frames and logs are retained. See `rt-diner-deform-drop-analysis-20261129.json` in this directory.

A separate subsequent run with diagnostic build budget 64 recorded 38 builds and no build, staging, or instance drops in each of three associated published frames; mask value 128 occurred 609/601/603 times and value 191 occurred 976/997/1020 times. It used moving NPCs and a different run; this is not an exact paired comparison, proof of object identity, or a performance benchmark. The experimental budget is not the default. See `rt-diner-budget64-analysis-20261129.json`.
