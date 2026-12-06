# Contributing

## Bug fixes go through a pull request

A bug fix is never pushed straight to `main`.  Branch from current `main` as
`fix/<short-slug>` (for example `fix/fullscreen-raster-decline`), open a PR with
the template, and wait for the `checks` workflow to pass.  The PR should say
what broke, how to reproduce it, the root cause, the narrow fix, and the exact
commands or evidence used to verify it.  Merge only with green checks; delete
the branch after the merge.

The rules apply to agents as well as people.  "It was a one-line fix" is not an
exception.

`main` should have GitHub branch protection enabled with *Require a pull
request before merging* and the `repo + toolkit + mods` and
`mods on Apple clang` status checks required.  This file cannot set
that protection; the repository owner does it once in Settings -> Branches.

## What CI covers

Every PR and every push to `main` runs `.github/workflows/ci.yml`:

- `python3 scripts/gen_repo_map.py --check` - the generated map must match the
  tree.
- `tools/ci/check_mods.sh` - every `mods/*/mod.ini` names a source that
  compiles against `src/efbb_mod_api.h` and links **no game symbols**.  It also
  rejects a `[hooks]` section in an external plugin manifest.
- `python -m pytest tools/ -q` from `xboxrecomp/` - the toolkit Python suite
  (needs `pytest capstone pefile numpy`).

The hosted `linux-checks` job skips the repo-map check when
`src/recomp/gen` is absent (it is gitignored); the self-hosted game build runs
it with the generated tree present, so drift is still caught before an
artifact is produced.

The recompiled game itself cannot be built on a hosted runner: it needs the
proprietary `default.xbe` for `game_files/` and the generated guest C in
`src/recomp/gen/`, and both are gitignored.  The full build is
`.github/workflows/game-build.yml`, a manual/tag workflow on a self-hosted
macOS runner labelled `self-hosted`, `macOS`, `efbb`.  The runner needs CMake,
Ninja and the Xcode command-line tools, and the repository variables
`EFBB_GAME_FILES` (a directory containing `default.xbe`) and `EFBB_GEN_DIR` (the
generated `src/recomp/gen`).  It builds, runs `ctest`, and uploads the binary
and `.dylib`s as artifacts; it does not publish a release.

## Local checks

Run these from the repository root before opening a PR:

```sh
python3 scripts/gen_repo_map.py --check
tools/ci/check_mods.sh

# toolkit suite (once per environment)
python3 -m venv /tmp/efbb-tests
/tmp/efbb-tests/bin/pip install pytest capstone pefile numpy
cd xboxrecomp && /tmp/efbb-tests/bin/python -m pytest tools/ -q
```

A runtime change also needs the real build and the test binary:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 1
ctest --test-dir build --output-on-failure
```

Note the repository's build guidance: `game_files/`, `src/recomp/gen/` and the
save trees stay local, and `settings.ini` is not committed.

## Evidence and style

- Renderer, input, gameplay and profiling changes attach before/after frames,
  logs or a profile under `pipeline/<topic>/` - not in the PR body alone.  The
  existing `pipeline/mod-widescreen-horplus/`, `pipeline/mod-shoulder-cam/` and
  `pipeline/omarchy-gameplay/` are the shape to copy.
- Keep a bug PR to the fix.  Separate refactors, naming passes and coverage
  work into their own PRs.
- Follow the surrounding C style (four-space indent, braces on their own line,
  `snake_case` helpers, guest symbols preserved).  Never hand-edit generated
  guest C.
- No secrets, tokens, `.env` files or game files in a commit.
