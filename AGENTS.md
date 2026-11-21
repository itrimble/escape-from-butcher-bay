# Repository Guidelines

## Project Structure

- `src/main.c` boots the recompiled Xbox executable on the POSIX host. `src/recomp_manual.c` contains game-specific function overrides and indirect-call diagnostics.
- `src/recomp/gen/` contains generated guest C and dispatch tables. Keep generated files intact. Put game-specific overrides in `src/recomp_manual.c` and shared runtime or translation fixes in the relevant `xboxrecomp/` module.
- `xboxrecomp/` is the toolkit checkout. Its C regression tests live in `xboxrecomp/tests/`, and Python tests sit alongside modules under `xboxrecomp/tools/`.
- `tools/extract_xiso.py` is the local extraction helper. Keep disc files and certificate material in `game_files/` local. See `Handover.md` for current boot status and prior evidence in `pipeline/`.

## Build and Run

- `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release` configures the C11 build. On Linux, the toolkit uses SDL2, libepoxy, and pkg-config.
- `cmake --build build --parallel 1` builds the game. Use one compile job to limit memory use. Stop any running instance before relinking.
- Run `./build/EscapeFromButcherBay` from the project root so it can find `game_files/default.xbe` and `settings.ini`.

## Coding Style

Use four-space indentation, braces on their own lines for C function definitions, and `snake_case` for new local helpers. Follow the surrounding module’s style and preserve existing guest symbol names. Describe guest-visible behavior when adding an address-specific override.

## Testing

Build and smoke-test game changes from the project root. Record how far the guest boots and whether it presents a frame. Save new logs under distinct filenames to preserve prior runs. For toolkit Python changes, run `../.venv/bin/python -m pytest tools/` from `xboxrecomp/` with pytest installed, and follow the existing `test_*.py` naming. See `xboxrecomp/CONTRIBUTING.md` for C regressions and conformance tests.

## Change Review

Follow the handover’s local-only workflow. When sharing a patch for review, identify the affected subsystem, describe the guest-visible change, and include the build and smoke-test results. Link a relevant issue when available. Keep disc images, extracted game files, generated guest C, and certificate material out of shared patches.
