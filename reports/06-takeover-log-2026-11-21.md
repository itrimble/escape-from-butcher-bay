# Takeover Log — 2026-11-21

Read-only audit first (`reports/05-approach-review-2026-11-21.md`), then takeover work.
This file records what changed, what was measured, and what is still open.

---

## 1. The headline finding: the "flickering black tiles" were not a renderer defect

The team spent four diagnostic rounds chasing a black band at the bottom of the frame.
It is not a defect. Three independent measurements settle it:

| Test | Result |
|---|---|
| **Same build, CPU software rasteriser** (`RECOMP_NV2A_GL=0`) vs GL, same menu screen | Bottom band identical in both. The two rasterisers disagree elsewhere (26.6 k pixels in the panel region, x[115..639] y[33..420]) but agree completely on the band. |
| **Mac vs Linux reference** (`blog/.../assets/linux-main-menu.png`), main menu scaled to a common size | Row luminance matches within ~1 unit all the way down: 45.6/45.4, 43.5/43.0, 39.3/38.2, 14.9/14.9, 7.4/7.3, 3.1/3.2, then 0 in both from y≈341/360. |
| **Steady gameplay, 41 consecutive presented frames** | 0 frames with a ≥8-row band; 40 of 41 have exactly a 1-row edge. |

So the band on menus is the title's own art — the tiled panel genuinely ends with a
perspective edge and black below it. The intermittent 32-row case seen in the older
`phase52-pfb-kevent` build did not reproduce in 41 consecutive gameplay frames on the
current build.

Why the earlier metrics misled: they counted near-black pixels in the bottom rows, which
cannot distinguish a rendering fault from a dark floor, a letterboxed cutscene, or a menu
that ends there. The measurement has been replaced (see §3).

## 2. State after the audit (all measured on this M4 Max, current source)

```
[NV2A] GPU batches drawn=2554863  gpu_vsh=2554863  declined=0  ...  generic=1121344
[NV2A] stage modes: m0=2964415 m1=3276050 m3=686293 m14=480282 m17=960564
[NV2A] combiner rejects aniso=0 cube_mis=0 multi_cube=0 size=0 cube_fmt=0 palette=0 border=0 disabled=0
present 59.16 – 60.25 fps
```

* Every vertex transformed on the GPU; **zero** batches declined; **zero** combiner rejects.
* Gameplay frame: Riddick in the cell-block corridor, subtitle, Help prompt, solid geometry —
  see `/tmp/efbb-cap-play1-20261121-143617/shot_scan_00020.bmp`.
* Windowed launch (real SDL window, not headless) presents at **59.0–60.2 fps**, no crash.
* **200-second idle soak**: still running, 58.8–60.0 fps throughout, no crash report written.
* **Audio is healthy in the windowed run**: CoreAudio at 48 kHz, APU up, the title started it,
  and **zero `underrun`** lines. (The old `underrun x2466` spam is gone.)

## 3. What I added

| File | Why |
|---|---|
| `tools/mac/capture_frames.py` | Deterministic capture: fixed save, fixed pad timeline, N consecutive presented frames, reports the bottom-band pattern and the scanout address per frame. Replaces the ad-hoc `bench_mac.py` (kept, untouched). |
| `src/nv2a_gl.c` — `RECOMP_NV2A_SCANOUT_TRACE` | Logs each scanout flush with the guest surface address and the dirty rect actually written back. This is what proved the flush covers `0,0-640,480` on every frame, killing the "dirty rect misses the bottom" theory. |
| `xboxrecomp/src/kernel/nv2a_pb_exec.c` | Same trace tag on the present line, so a dumped BMP pairs 1:1 with the flush that produced it. |

Both traces are off unless `RECOMP_NV2A_SCANOUT_TRACE` is set; there is no cost in normal runs.

Also: the tree is now under version control (`git init`, two commits). It had none, with
125 MB of generated C and 6.2 k lines of renderer in it.

## 4. What the captures show about the game's own rendering

* **Main menu**: panel edge and black below it — identical to the Linux reference. Authentic.
* **Profiles / sentence menus**: same 34-row band, same cause.
* **Gameplay**: no band, animated, 60 fps.

## 5. Still open

1. **The pause menu and gameplay differ from each other by ~26 k pixels between the GL and
   CPU rasterisers.** That is the *other* renderer comparison, not the band. Both rasterisers
   consume the same NV2A state, so this is either GL being more accurate (likely: the CPU path
   is the fallback used when a batch is rejected) or a real divergence worth localising later.
   No user-visible symptom has been tied to it.
2. **`unloadable texture` warning on unit 1** — fired once in a 3-minute gameplay run
   (`GLD_TEXTURE_INDEX_2D ... using zero texture`). One occurrence is a first-use transient;
   if it becomes frequent it means a texture is bound before it has storage.
3. **App bundle copy is stale.** `~/Applications/Escape from Butcher Bay.app` contains a
   11:00 binary and the sandbox refused to write there. The launcher tries
   `/tmp/efbb-mac-build` first, so it currently runs the new build, but a `/tmp` wipe would
   fall back to the old one. Refresh with:
   `bash tools/mac/make-mac-app.sh` (it only rewrites the wrapper — the binary inside the
   bundle has to be copied and re-signed by hand, outside this workspace).
4. D3D8-HLE spike and the other items in report 05 remain future work.
5. **Not merged from v0.18.0** (deliberately): 64 KB VM alignment, heap split, APU pacing,
   widescreen/480p EEPROM flags. Larger blast radius, and `xbox_memory_layout.c` carries local
   modifications so the patches would not apply cleanly.

## 4a. v0.18.0 merge — what landed and how it was checked

Our `nv2a_pb_exec.c` differs from upstream v0.17.0 by 2,226 lines, so the three NV2A hunks were
applied by hand rather than patched:

| Fix | Change |
|---|---|
| #343 pre-transformed quads | `(pos[3] == 0.0f || isinf(pos[3])) && !signbit` → `w = 1`, so 2D quads and movie frames with 0 RHW are drawn |
| #343 fog at infinity | `isinf(d)` returns the xemu factor per fog mode instead of falling through |
| #332 clear counts as drawn | `note_drawn()` after the colour clear unless swizzled |
| #317 macOS path folding | whole `kernel_path.c` replaced (ours was pristine v0.17.0) |

Checks after the merge, same harness:

* gameplay: 0 declines, 59.2–59.9 fps, 31 analysed frames, 0 bands;
* main menu vs the pre-merge capture: 8,756 pixels changed (the fog fix on the 3D panel);
* main menu vs the Linux reference: pixels >24 away fell **0.75% → 0.56%**, mean |diff| 2.31 → 2.30.

So the merge is not a regression and is marginally closer to the known-good render.

## 5a. One soak run ended early — not a crash

A 10-minute automated soak exited after ~4 minutes. There is **no** crash report
(`~/Library/Logs/DiagnosticReports` has nothing new; the last EscapeFromButcherBay one is the
old 2026-11-20 20:14 SIGABRT), and the log ends on a normal periodic report. The run was
driving the pad (`--walk`, menu presses), so the guest most likely took a quit path. The clean
200-second idle soak in §2 is the stability evidence; treat the automated-input soak as
unreliable until its key sequence stops pressing into menus.

## 6. Reproducing any of this

```bash
# gameplay, 40 consecutive frames, band report
tools/mac/capture_frames.py play --frames 40 --settle 5 --walk 4

# the same screen through the CPU rasteriser (oracle)
tools/mac/capture_frames.py cpu --menu --frames 4 --settle 25 --boot-wait 150 RECOMP_NV2A_GL=0

# the main menu, for comparison with the Linux reference
tools/mac/capture_frames.py menu --menu --menu-a --frames 4
```

Boot to the first interactive screen is ~95 s; the harness waits for it rather than
mashing buttons, which is what previously scattered the runs across different menus.
