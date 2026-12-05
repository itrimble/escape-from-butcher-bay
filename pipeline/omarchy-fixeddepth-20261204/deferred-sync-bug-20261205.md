# Deferred renderer: the window was showing stale guest memory

Found 2026-12-05 while checking whether the in-level frame rate was measured on
a real picture. It was not: with deferred colour on by default, the surface-sync
hook was never registered, so the renderer kept the frame in its own texture and
the window read guest RAM that nothing had written.

## Cause

`src/nv2a_gl.c` turned deferral on by default for desktop GL, but `src/main.c`
registered `nv2a_gl_sync_surfaces`, the clear hook and the visibility read only
when `RECOMP_NV2A_DEFER_COLOR` was set in the environment. With no variable, the
renderer deferred and the scanout had no way to publish.

The trace shows it directly: 2,112 `[PB] scanout` requests and zero `[SCANOUT]
flush` lines, because the sync callback was never installed.

## Fix

`main.c` now seeds `RECOMP_NV2A_DEFER_COLOR=1` and
`RECOMP_NV2A_DEFER_VISIBILITY=1` for non-Apple builds before it registers the
renderer hooks (`setenv(..., "1", 0)`, so an explicit value still wins). The
registration and the renderer's internal default now come from the same
variable.

## Evidence

| Frame | Picture |
|---|---|
| `deferred-stale-window.png` | before the fix: the game window shows a blank brown field and scrambled wireframe lines |
| `deferred-synced-window.png` | after the fix: the Pa1_TheDream corridor with Riddick and the two guards, textured and depth-correct |

Both captured with `grim` on omarchy, 120 s and 145 s after launch, warp to
`Pa1_TheDream` at 30 s, desktop GL 4.6 on the RX 6600 XT.

## Limits

The scene is the level's opening sequence, camera and characters scripted by the
level. Player control has not been demonstrated yet, so the frame rate is a
render rate for level content, not a verified gameplay measurement.
