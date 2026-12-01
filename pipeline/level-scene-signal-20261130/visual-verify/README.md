# Scene-ready visual verification — 2026-11-30

Evidence for the visual check described in `pipeline/level-scene-signal-20261130.md`.

## What this is

`tools/mac/verify_scene_ready.py` runs one boot per level. For each level it frames the
scene it is leaving, issues the switch, waits for the guest's own

```
[WARP] scene ready -> <level> (req <n>)
```

line for that request, lets the new scene settle, and frames the scene it arrived at. A
frame only counts once two consecutive lit snapshots have been presented, so a frame caught
mid-fade is not mistaken for a settled scene.

The point of the check is the gap the scene-ready signal leaves open: the signal reports the
engine's state, and this shows what was actually on the screen.

## How to read it

- `summary.md` — the generated report: the table of results, the contact sheets and one
  side-by-side comparison per level.
- `compare/<level>.jpg` — three panels: the scene before the switch, the scene after the
  scene-ready line, and the level's reference frame from `pipeline/level-smoke-frames/`.
  Where the reference panel is missing, the earlier coverage sweep had no frame for that
  level.
- `frames/<level>-before.jpg` and `frames/<level>-after.jpg` — the two frames on their own,
  960x540.
- `sheet-01.jpg`, `sheet-02.jpg` — every captured scene on one contact sheet.
- `logs/<level>.txt` — that level's game log, with the `[WARP]`, `[FILE]`, `[ICALL]`,
  `[FBWIN]` and `[GPU]` lines that the result depends on.
- `manifest.json` — the machine-readable result: status, request id, the scene-ready line,
  the frame statistics and the before/after difference for every level.

## Result

Twelve of thirteen scene-ready transitions landed on the requested level's geometry. Nine of
them have a reference frame from the earlier coverage sweep; eight of those nine match it
essentially frame for frame. `Pa1_Arrival` matches the reference level but not the reference
camera.

`I1_Abbott` is the one failure: the guest reports the scene ready and then the
presentation collapses to zero frames per second and never recovers, so no settled frame
exists. The switcher had scored that level as a pass on the strength of a single lit
snapshot, which was a close-up of a door captured while the level was still loading.

`Pa1_Infirmary`, `Pa2_PrisonExit` and `Pa2_Rail` have no reference frame because the earlier
coverage sweep could not present them. They do render here. The coverage sweep reached them
through a config bind (`changemap "<level>", 0`). This run uses `warp:<level>`, which queues
`campaignmap` rather than `changemap`. That split, and why Abbott's presentation dies after
scene ready, is written up in `pipeline/level-scene-signal-20261130.md`. This directory is
the 2026-11-30 picture set. It predates the host scene stamp, so `manifest.json` here has
no provenance fields. A later run fails closed when the stamp does not match.

## Provenance

Produced on 2026-11-30 with `build/EscapeFromButcherBay` at commit `1641ad6` on macOS
26.6.2, headless (`SDL_AUDIODRIVER=dummy`), 2560x1440 snapshots downscaled to 960x540.
Twenty-six of the thirty-nine shipped packages were not run through this check.
