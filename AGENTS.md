# Repository Guidelines

## Project Structure

- `src/main.c` boots the recompiled Xbox executable on the POSIX host. `src/recomp_manual.c` contains game-specific function overrides and indirect-call diagnostics.
- `src/recomp/gen/` contains generated guest C and dispatch tables. Keep generated files intact. Put game-specific overrides in `src/recomp_manual.c` and shared runtime or translation fixes in the relevant `xboxrecomp/` module.
- `xboxrecomp/` is the toolkit checkout. Its C regression tests live in `xboxrecomp/tests/`, and Python tests sit alongside modules under `xboxrecomp/tools/`.
- `tools/extract_xiso.py` is the local extraction helper. Keep disc files and certificate material in `game_files/` local. See `Handover.md` for current boot status and prior evidence in `pipeline/`.
- `scripts/gen_repo_map.py` and `scripts/audit_drift.py` generate `REPO_MAP.md` and `AUDIT_DRIFT.md`. Both outputs are generated; never hand-edit them.

## Build and Run

- `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release` configures the C11 build. On Linux, the toolkit uses SDL2, libepoxy, and pkg-config.
- `cmake --build build --parallel 1` builds the game. Use one compile job to limit memory use. Stop any running instance before relinking.
- Run `./build/EscapeFromButcherBay` from the project root so it can find `game_files/default.xbe` and `settings.ini`.

## Coding Style

Use four-space indentation, braces on their own lines for C function definitions, and `snake_case` for new local helpers. Follow the surrounding module’s style and preserve existing guest symbol names. Describe guest-visible behavior when adding an address-specific override.

## Testing

Build and smoke-test game changes from the project root. Record how far the guest boots and whether it presents a frame. Save new logs under distinct filenames to preserve prior runs. For toolkit Python changes, run `../.venv/bin/python -m pytest tools/` from `xboxrecomp/` with pytest installed, and follow the existing `test_*.py` naming. See `xboxrecomp/CONTRIBUTING.md` for C regressions and conformance tests.

## Change Review

Follow the handover's local-only workflow. When sharing a patch for review, identify the affected subsystem, describe the guest-visible change, and include the build and smoke-test results. Link a relevant issue when available. Keep disc images, extracted game files, generated guest C, and certificate material out of shared patches.

## Bug-fix workflow

Bug fixes go through a pull request, never a direct push to `main`. Branch as
`fix/<slug>`, use `.github/pull_request_template.md`, and include the
reproduction, root cause, narrow fix and verification. Merge only when the
`checks` workflow is green; `CONTRIBUTING.md` has the exact commands and the
branch-protection settings the repository owner applies.

CI (`.github/workflows/ci.yml`) checks the repo map, every external mod with
`tools/ci/check_mods.sh` (compiles against `EfbbModApi`, rejects game symbols
and `[hooks]`), and the toolkit Python suite. The full game build needs the
proprietary XBE and generated guest C, so it is the manual/tag
`.github/workflows/game-build.yml` on a self-hosted macOS runner with the
`EFBB_GAME_FILES` and `EFBB_GEN_DIR` repository variables. Do not weaken a
check to make a PR pass; fix the code or the check in a separate PR.

## Release content

The release workflow has a content stage, not just a build.  On a manual run it
captures fresh gameplay evidence (`tools/content/capture_evidence.sh`), renders
the promotion clips from the post's `promo-facts.json`, checks the post with the
product-diary `blog-check.sh`, and produces the X draft
(`tools/content/build_content.sh`).  Artifacts are the post folder, the X media
and `content/x/posts.md`; nothing publishes, deploys, signs or posts.

The post and X draft are reviewed before the product-diary PR.  A post's
stated numbers must match the captured metrics; the capture script fails when
they drift.  Keep the visual evidence under `pipeline/` and the publishable
assets under `content/`, and never invent a frame or a number.

## Module Ownership

One owner per subsystem. When a change needs another subsystem, call it through that
owner's header instead of reaching into its directory. `AUDIT_DRIFT.md` section 3 lists
the violations that exist today; fix those rather than adding new ones.

| Subsystem | Owner | Notes |
|---|---|---|
| Rendering: GPU backend | `src/nv2a_metal.mm` (macOS), `src/nv2a_gl.c` (GL fallback) | 7 helpers are byte-identical in both files; share them instead of copying |
| Rendering: pushbuffer executor, VSH interp, combiner, flip-hold | `xboxrecomp/src/kernel/nv2a_*.c` today | ownership is disputed - these belong in `xboxrecomp/src/nv2a/` (AUDIT_DRIFT 3.3) |
| Renderer configuration | `src/nv2a_render_config.c` | |
| Presentation and host window | `src/metal_present.mm` (macOS), `xboxrecomp/src/video/` (toolkit window, FMV) | |
| Gameplay and physics | guest code in the XBE; host hooks in `src/recomp_manual.c` | there is no host-side physics module |
| Guest probes and scene stamp | `src/warp_probe.c`, `src/nv2a_metal_frame_marker.h` | the stamp format is mirrored in `tools/mac/scene_provenance.py` |
| UI / HUD and level switcher | `src/warp_hotkeys.c` (state and input), `src/nv2a_glyphs.mm` (drawing) | renderer and UI call each other today (AUDIT_DRIFT 3.1) |
| Input | `xboxrecomp/src/input/` (`input_map.c` rules, `keyboard.c` table, `mkb_input*.c` adapters) | |
| USB / OHCI pad | `xboxrecomp/src/usb/` | |
| Audio | `xboxrecomp/src/apu/` (live MCPX path), `xboxrecomp/src/audio/` (DirectSound mixer) | the mixer has no production caller today |
| Kernel HLE | `xboxrecomp/src/kernel/` | |
| Platform primitives | `xboxrecomp/src/platform/` | nothing may depend upward on this |
| D3D8 compatibility | `xboxrecomp/src/d3d/` | not this game's render path |
| State / save | no owner yet | host snapshots are scattered across `src/nv2a_metal_*_copy.h` and `src/nv2a_metal_seed.h`; a mod engine needs one save path |
| Python tooling | `tools/` (game), `xboxrecomp/tools/` (toolkit) | |
| Generated guest C | `src/recomp/gen/` | never hand-edit; regenerated from `default.xbe` |

## Repo Map and Drift Audit

`REPO_MAP.md` lists every hand-written source file with its exported symbols and a
one-line purpose. It is generated - do not edit it.

Search it, do not load it: `python3 scripts/gen_repo_map.py --search <term>` (or grep the
file) - `REPO_MAP.md` is about 70 KB, so read only the lines you need.

**Before creating a new utility or helper, check `REPO_MAP.md`. After adding, removing or
renaming files or exports, rerun the map generator:**
`python3 scripts/gen_repo_map.py` (`--check` exits 1 when the map is stale).

`python3 scripts/audit_drift.py` regenerates `AUDIT_DRIFT.md` (dead code, duplicate
logic, boundary leaks). It is report-only: it never edits a source file, and a row is
evidence to check, not a licence to delete. Use
`python3 scripts/audit_drift.py --probe <symbol>` to see where a symbol is defined and
referenced before believing a dead-code row.

Both scripts need only Python 3: C, C++ and Objective-C are parsed with regex and brace
matching, Python with `ast`.
