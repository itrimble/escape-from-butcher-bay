# Playability plan

## Acceptance

Build release and symbolized diagnostic executables. Reproduce with isolated data and real guest saves. Verify profile creation and reload, then exercise movement and camera control in a loaded level. Log cold and warm boot milestones independently. Verify the selected renderer in the Linux game process and sustain at least 60 guest gameplay FPS on the physical Apple GPU.

## Build and replay

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 1
RECOMP_NV2A_GL=1 ./build/EscapeFromButcherBay

cmake -S . -B build-diagnostic -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_C_FLAGS_RELWITHDEBINFO='-O2 -g1 -DNDEBUG' -DRECOMP_RUNTIME_ASAN=ON
cmake --build build-diagnostic --parallel 1
```

ASan covers native runtime code. The lifted code remains uninstrumented. For a bounded local replay, create a directory under `pipeline/`, symlink `game_files/` from the checkout, and launch from that directory. Use its own `XDG_DATA_HOME`, `SDL_VIDEODRIVER=dummy` and `SDL_AUDIODRIVER=dummy`. Copy only an earlier isolated `data/` directory when testing persistence. Set `RECOMP_PAD_LIVE` to an empty file and append actions such as `start:900` or `a:1100`. `RECOMP_INPUT_TRANSITIONS=1` logs XID output. `RECOMP_FB_DUMP` and `RECOMP_PB_REPORT_MS=3500` capture the visible state.

Use Start at the title, A on New Profile, A to enter a letter, down to Done, and A to save. After a fresh launch, select the saved row, New Game, and the sentence. The opening movie is 199 seconds. Start also invokes the game's own skip behavior in the opening sequence. For a live guest register and stack snapshot, set `RECOMP_WATCHDOG_TRIGGER` to an initially absent path and create it after the symptom appears. Remove and recreate the marker to take another snapshot. `RECOMP_WATCHDOG_SECS` still sets the final deadline.

## Display smoke test

Run `bash tools/test_display.sh wayland 120` from a terminal in the actual
Wayland desktop session. The test uses the session's `WAYLAND_DISPLAY` and
`XDG_RUNTIME_DIR`, forces SDL's Wayland driver, and checks the game log for
an open SDL window, guest frame presentations, and a nonuniform SDL render
target capture in `frame.bmp`. It uses an isolated data
directory, dummy audio, and a time limit. For an Apple GPU check, prefix the
command with `RECOMP_REQUIRE_APPLE_GPU=1`. It enables the GLES backend and
requires an Apple renderer in both the GPU probe and the game log. The probe
can also run on its own with `./build/EscapeFromButcherBay --probe-gpu`. For a visual check, watch for the logos or
title in the window while the test runs. The captured bitmap shows what SDL
rendered before presentation. A native Wayland run also lets you observe the
output composed by the desktop.

Add an attempt count to retry a run that timed out without verification.
For example, `bash tools/test_display.sh wayland 60 3` gives successive runs
60, 120, and 180 seconds. Each attempt has its own log and data directory.
The loop ends on the first verified capture, a game error, or the attempt
limit. An inaccessible Wayland socket ends the test before launch.

Run `bash tools/test_display.sh offscreen 120` for the same SDL presentation
check in the workspace sandbox. This exercises texture upload and presentation
without a compositor. The sandbox returned `EPERM` for the desktop socket, a
new socket bound in `/tmp`, and `socketpair()`. A headless compositor such as
Weston is suitable for a runner that allows local Unix sockets.
[Weston headless backend](https://wayland.pages.freedesktop.org/weston/toc/running-weston.html)

## Apple GPU gameplay benchmark

Run `bash tools/test_apple_gpu.sh` before the gameplay benchmark. It opens
`/dev/dri/renderD128`, checks that this process can create a Unix socket, and
requires `--probe-gpu` to report an Apple renderer. It does not open a window.
The Codex bubblewrap sandbox replaces `/dev` and does not bind that render
node, so the same probe reports llvmpipe there. That sandbox also returns
`EPERM` from `socketpair()`, which blocks Wayland, including a headless
compositor.

From a Hyprland terminal outside that sandbox, run `python3 tools/benchmark_gameplay.py`. The
benchmark checks the Apple GPU before launching the Wayland window and uses
the session's normal game data and saves. Reach controllable gameplay, press
Enter in the terminal, and return focus to the game. The benchmark skips the
first partial reporting interval and measures the following 30 samples.
Every guest and SDL sample must reach 59.5 FPS to pass the nominal 60 FPS
target. The command prints both means and minima, keeps the game log under
`pipeline/gameplay-fps.*`, and stops its game process when it finishes.

## Verified results

- Cold replay `pipeline/profile-replay.1UNnBk` opened at 16:43:15.58 and first dumped a frame at 16:43:21.86. Start opened Profiles, but A left it open and created no save. The warm replay `pipeline/profile-replay-warm.hHeqbW` opened at 16:49:30.20, first dumped at 16:49:36.41, and displayed Profiles by 16:51:47.08. These are software replay timings with scripted interaction.
- The guest skipped the independent callback at `0x00194620` in the cold run. The manual entry restored its calls and tail dispatch without changing the lifted source. The warm replay entered the Name screen, moved between rows with D-pad Down, and saved profile A at 16:52:50.58. A second fresh-profile run reproduced creation. The game wrote `_profile`, `SaveMeta.xbx`, the thumbnail, and its filler file to isolated UDATA. `tools/lift_missing_entries.py` reproduces four other recovered entries used later in loading.
- Guest reserve-only calls consumed RAM and exhausted the guest heap in the first ASan reload. Base-free pure reservations now use the extended VMA tracker. Commit aligns to Linux's 16 KiB host pages while tracking Xbox 4 KiB pages. The bridge admits a high buffer only when its guest pages are committed. `pipeline/vma-page-replay.lp2JDq/run.log` shows the original failed commit and file-write sites succeeding. ASan reported no native heap error in the replays. The original desktop allocator abort remains unexplained.
- `pipeline/present-queue-reload.G3dMSF` confirmed persistence. Start displayed profile A, A reopened `_profile`, and the main menu appeared. New Game loaded the intro server and precache data. Normal skip input reached the rendered arrival sequence. A later skip stalled in the retired-frame wait at guest return address `0x00240E73`. Bounded sampling recorded an empty ready queue and no new submissions while vblank continued. Other reloads have stalled earlier, including one in the guest C++ exception path.
- The lifted dequeue now shares the enqueue and retirement lock. Its nested wait releases the lock so a callback can publish progress. CMake generates the bound copy in the build directory and keeps the source chunk intact. The concurrent queue test passed. The first replay with the wrapper still reached the empty-queue wait during the logos. The ASan replay `pipeline/live-queue-replay.usvdiz` passed that point, selected the profile and entered New Game. A live snapshot during menu transition found pending D3D commands, and the guest continued after it.
- A replay with only `RECOMP_NV2A_GPU_STENCIL=1` added to the rendering baseline moved stencil batches through GLES. In `pipeline/stencil-replay` the image darkened during arrival and the guest again stopped in the retired-frame wait with PUT and GET equal. The flag remains optional. The segment walker now discards partial packet state when D3D replaces DMA_GET with a new valid command range. The regression covers a new header at an address previously expected to hold a parameter. Present callback decoding now also requires the title's registered entry and a valid slot.
- Forced window close terminates a live guest without racing SDL teardown or exit handlers. Normal guest return joins the guest thread. The NV2A worker stops before mappings are released. The SDL dummy close regression passed. The faulting instruction from the original desktop close crash is unknown.

## Tests and next action

Passed SDL window shutdown, virtual-controller hotplug, POSIX OHCI, all five memory regression modes, the concurrent present queue and NV2A register combiners. The NV2A backend fixture uncovered a game-specific semaphore diagnostic reading past the fixture's guest buffer. Guarding that read by the loaded image bounds makes all three backend cases pass in Release and ASan. Six jump-table checks ran directly because pytest was unavailable. The repeated watchdog smoke produced snapshots at two and five seconds and exited at its nine-second deadline.

Continue the DMA restart replay into a visible gameplay scene and test both sticks. If it stalls, capture guest state and compare queue ownership, interrupt progress and raw callback packets against DMA PUT and GET. Use `RECOMP_VMA_TRACE=1`, `RECOMP_PRESENT_QUEUES=1` or `RECOMP_FILE_READ_TRACE=1` for targeted logging. Current runs selected llvmpipe. The sandbox exposes neither DRM device nodes nor a usable Wayland connection, so Apple GPU gameplay performance remains unverified.
