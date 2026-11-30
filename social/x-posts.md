# Six X posts — Escape from Butcher Bay

Six stories, one idea each. Every story has a 16:9 lead video (`S<N>Wide.mp4`) and a 1:1
cutdown (`S<N>Square.mp4`), captions burned in so muted autoplay still reads. Put the MP4
up natively; do not convert to GIF.

Nothing here is posted automatically. Posting is an outward action — review the copy and
the account, then publish one story at a time.

**Drafts only.** The November 27 performance measurements are historical, and the later audit
found that the level sweep did not prove which map was active. Recheck all claims and the
actual media against current evidence before publishing. Previously rendered MP4s may still
contain superseded claims; regenerate and review them before use.

---

## S1 — No emulator

**Hook**
> This is a 2004 Xbox game running native on Apple Silicon — no emulator.
> The retail XBE was statically recompiled to C and rendered through Metal.
> 4K output and ray-traced shadows. It took a while.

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
> F2 lists 39 level packages by chapter and requests a map change.
> The earlier coverage sweep did not establish which map was active in each capture;
> I need to verify those transitions before claiming level coverage.

**Reply**
> F2 is the menu, F3/F4 step levels, Shift steps chapters. It queues the engine's own
> `campaignmap` command and follows `Command_ChangeMap` back, with a paused-game path. Actual map transitions still need verification.

**Alt text**
> The in-game level select: four chapter tabs, rows of level titles and package ids,
> Recreation Courtyard marked ACTIVE, then the same menu on the Facility tab and Cryo
> Pyramids shown after the switch; the active map still needs verification.

**Media:** `S2Wide.mp4` · `S2Square.mp4`

---

## S3 — A historical ray-tracing comparison

**Hook**
> Butcher Bay now casts ray-traced shadows.
> One half-res pass against the frame's TLAS, composited on direct-lit pixels only:
> I withdrew the November 27 GPU cost claim: the script summed command-buffer averages.
> The current build needs a controlled frame-time benchmark.

**Reply**
> The A/B is the same frame — pre-scale with the RT term bypassed versus composited.
> The 8× delta shows the difference at an exaggerated RT strength of 1.0.

**Alt text**
> The guard-quarters gate: ray-traced shadows composited around the door frame, then an
> 8× amplified difference of the same frame showing the shadow term.

**Media:** Existing S3 renders contain the withdrawn cost claim. Regenerate and verify them before use.

---

## S4 — The November 27 benchmark

**Hook**
> I withdrew the November 27 GPU frame-time figures: the script added
> command-buffer averages and called the sum a frame time.
> I need a controlled benchmark before making that claim.

**Reply**
> The historical matrix remains in the repo with its limitations; its GPU total is not a frame time.

**Alt text**
> Historical frame-rate chart and a 4K courtyard capture, with the frame-time claim withdrawn.

**Media:** Existing S4 renders contain the withdrawn GPU figures. Regenerate and verify them before use.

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

## S6 — Coverage needs a retest

**Hook**
> I built a selector that lists 39 level packages. My earlier screenshot sweep
> did not prove which map was active in each frame, so its coverage count is not verified.
> The next step is to check map identity as each level loads.

**Reply**
> The repo documents the selector and the limits of the earlier sweep:
> github.com/itrimble/escape-from-butcher-bay

**Alt text**
> The in-game level selector, followed by a note that map coverage needs a retest.

**Media:** Re-render S6 from the corrected composition before review.

---

## Publishing notes

- Suggested order: S2 (level switcher) → S3 (RT) → S1 (native) → S4 (performance) →
  S5 (fidelity) → S6 (coverage). Review the evidence and rendered media first.
- One story per post; the replies carry the link so the lead stays clean.
- Attach the 16:9 on desktop-first accounts and the 1:1 when the account posts mostly
  from mobile; do not attach both to one post.
- Add alt text before posting. X allows per-image alt text on upload.
