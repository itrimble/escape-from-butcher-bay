## What broke

<!-- The observable symptom, and whether it is a regression or a long-standing bug. -->

## Reproduction

<!-- Deterministic steps, the scene/warp, the commit, and the expected vs actual result. -->

## Root cause

<!-- The smallest true explanation. Link the function, draw call, or pipeline stage. -->

## Fix

<!-- What changed and why this is the narrowest fix. Call out follow-ups separately. -->

## Verification

- [ ] `python3 scripts/gen_repo_map.py --check`
- [ ] `tools/ci/check_mods.sh`
- [ ] `cd xboxrecomp && python -m pytest tools/ -q` (needs `pytest capstone pefile numpy`)
- [ ] Full build and `ctest` (if the change touches the runtime or renderer)
- [ ] Before/after frame, log or profile under `pipeline/` (renderer, input, gameplay)
- [ ] No new game symbols in an external mod (`nm -u` check above)
