# Six X posts — Escape from Butcher Bay

Six stories, one idea each. Every story has a 16:9 lead video (`S<N>Wide.mp4`) and a 1:1
cutdown (`S<N>Square.mp4`), captions burned in so muted autoplay still reads. Put the MP4
up natively; do not convert to GIF.

Nothing here is posted automatically. Posting is an outward action — review the copy and
the account, then publish one story at a time.

Numbers come from this repo: `pipeline/rt-levels.md`, the benchmark matrix in `README.md`,
and the 39-package coverage sweep. The level-switcher timing is the measured in-engine
transition (0.40–0.41 s across test runs).

---

## S1 — No emulator

**Hook**
> This is a 2004 Xbox game running native on Apple Silicon — no emulator.
> The retail XBE was statically recompiled to C and rendered through Metal.
> 4K, 60 fps, ray-traced shadows. It took a while.

**Reply**
> Built on the xboxrecomp toolkit: XBE → C → a native Metal NV2A backend.
> Repo and build notes: github.com/itrimble/escape-from-butcher-bay

**Alt text**
> Two 4K captures of Butcher Bay: the courtyard with its gate and gantry, then the
> facility entrance with Johns. The kicker reads "escape from butcher bay // 2004".

**Media:** `S1Wide.mp4` (16:9) · `S1Square.mp4` (1:1)

---

## S2 — 39 levels, one key

**Hook**
> One key opens every level in Butcher Bay.
> F2 lists all 39 packages by chapter; pick one and the engine loads it in place —
> 0.4 s, no restart, no config edit. Same build, mid-session.

**Reply**
> F2 is the menu, F3/F4 step levels, Shift steps chapters. It queues the engine's own
> `campaignmap` command and follows `Command_ChangeMap` back, so it also works paused.

**Alt text**
> The in-game level select: four chapter tabs, rows of level titles and package ids,
> Recreation Courtyard marked ACTIVE, then the same menu on the Facility tab and Cryo
> Pyramids running after the switch.

**Media:** `S2Wide.mp4` · `S2Square.mp4`

---

## S3 — Ray tracing for 0.52 ms

**Hook**
> Butcher Bay now casts ray-traced shadows.
> One half-res pass against the frame's TLAS, composited on direct-lit pixels only:
> +0.52 ms at 4K, 60 fps unchanged.
> 21 of the 33 levels I captured show a visible contribution.

**Reply**
> The A/B is the same frame — pre-scale with the RT term bypassed versus composited.
> The 8× delta shows exactly what the pass adds.

**Alt text**
> The guard-quarters gate: ray-traced shadows composited around the door frame, then an
> 8× amplified difference of the same frame showing the shadow term.

**Media:** `S3Wide.mp4` · `S3Square.mp4`

---

## S4 — 60 fps was the floor

**Hook**
> 60 fps wasn't the target; it was the floor.
> 4.89 ms of a 16.6 ms frame at 4K, with MetalFX, CAS, 4× MSAA and RT on.
> The port is display-limited, not GPU-limited.

**Reply**
> Full benchmark matrix, method and per-feature cost in the repo.

**Alt text**
> Two benchmark charts: before/after frame rate and the GPU frame-time matrix, followed
> by the 4K courtyard capture.

**Media:** `S4Wide.mp4` · `S4Square.mp4`

---

## S5 — The details survive

**Hook**
> The details survived: alpha-tested razor wire, 4× MSAA, subtitles, HUD, the original
> art. No texture packs, no remaster. Just the 2004 assets, rendered at 4K.

**Reply**
> 4K stills, the Metal status and the render path: github.com/itrimble/escape-from-butcher-bay

**Alt text**
> A close 4K capture of the facility gate's razor wire and lighting, then the gate with
> Johns and the subtitle intact.

**Media:** `S5Wide.mp4` · `S5Square.mp4`

---

## S6 — 33 of 39

**Hook**
> 33 of 39 shipped levels run at ~60 fps in my coverage sweep.
> The other 6 are documented, not hidden: 2 stall, 4 stay black.
> The repo has the per-level table and the failure logs.

**Reply**
> Every package was booted through the same debug warp and captured. Green = rendered at
> ~60 fps, red = black or stalled.

**Alt text**
> A contact sheet of 39 level thumbnails labelled with package names, most marked OK at
> 60 fps in green, six marked stalled or black in red.

**Media:** `S6Wide.mp4` · `S6Square.mp4`

---

## Publishing notes

- Suggested order: S2 (level switcher) → S3 (RT) → S1 (native) → S4 (performance) →
  S5 (fidelity) → S6 (coverage). S2 and S3 are the strongest hooks.
- One story per post; the replies carry the link so the lead stays clean.
- Attach the 16:9 on desktop-first accounts and the 1:1 when the account posts mostly
  from mobile; do not attach both to one post.
- Add alt text before posting. X allows per-image alt text on upload.
