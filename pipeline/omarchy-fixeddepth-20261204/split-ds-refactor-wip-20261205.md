# Split depth/stencil refactor: stopped, 2026-12-05

Work in progress, not in `main`. The diff is `split-ds-refactor-wip-20261205.patch` in this
folder, against `d07e6c9`.

## What it does

Adds a separate `STENCIL_INDEX8` attachment (or a staging texture plus stencil blit when the
paired attachment is rejected), so stamping guest stencil bytes no longer reads the packed
depth-stencil attachment back on every stencil-writing draw. `RECOMP_NV2A_SPLIT_DS=0` forces
the packed path. It also carries per-phase draw timers.

## Measured on omarchy (RX 6600 XT, Mesa 26.2.2)

| Build | Stencil path | In-level content rate |
|---|---|---|
| `d07e6c9` (committed) | packed | 1.5-1.8 fps |
| patch | staging texture + blit | 7.5-7.7 fps |
| patch, `RECOMP_NV2A_SPLIT_DS=0` | packed | 7.5-7.7 fps |

150 s in level with the patch: 0 SIGSEGV, 0 GL errors, 0 ordered-path draws. The speed-up is
real and does not come from the stencil split alone, because the packed fallback in the same
build is just as fast.

## Why it is not merged

The picture is wrong. A screenshot 75 s into the level (`grim`, full desktop, not saved here)
shows black background with scrambled wireframe-like geometry and tearing where the committed
build draws a dark corridor with a lattice gantry. The guest still submits frames and the
counters look healthy, so nothing in the logs flags it.

Next attempt should start by finding which hunk changes the depth or colour contents before
chasing the remaining frame cost.
