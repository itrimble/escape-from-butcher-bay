# Approach Review — Is the Mac Recomp on the Right Track?

**Date:** 2026-11-21
**Scope:** Strictly read-only audit. No source file, build directory, save, or running process was
touched. Grok's live session was not interrupted. Everything below is either measured from
artefacts already on disk (`/tmp/efbb-bench-*`, `pipeline/*.log`) or cited from a primary source.

---

## 1. Verdict

**The architecture is right. The priority order is wrong.**

The decision to keep NV2A pushbuffer emulation (LLE) and write a GPU backend for it is defensible
for this title, and the GPU vertex-shader work is the strongest engineering in the project. But the
project has now passed the performance milestone it was organised around, and is still spending its
time on the performance axis — while the thing that actually blocks a shippable Mac build is
**visual truth**: nobody can currently say whether a given frame is correct.

Concretely: performance is at target in the only area tested; correctness is unmeasured,
unversioned, and being diagnosed with metrics that do not survive scrutiny.

---

## 2. What Is Being Done Correctly

### 2.1 The LLE choice is justified, not stubbornness
The toolkit's own documentation describes the split explicitly:

> "A title that statically links the XDK's Direct3D never calls the toolkit's D3D8 layer. It writes
> NV2A methods into a pushbuffer and kicks the GPU, and the only way to see its frames is to execute
> that pushbuffer."
> — `xboxrecomp/docs/technical/pushbuffer-executor.md`

And the vendored toolkit's macOS D3D8 backend is self-described as unfinished:

> "This is the FIRST cut of the real OpenGL backend … Next iterations: real texture-format mapping,
> FVF-driven input layouts beyond pos/diffuse/UV, Xbox VSH bytecode → GLSL, register-combiner pixel
> programs → GLSL fragment."
> — `xboxrecomp/src/d3d/d3d8_gl.c:1-20`

So on macOS in this toolkit generation, LLE was the only path with a working renderer. That was a
correct read of the available options.

### 2.2 The GPU vertex path was built the right way
`nv2a_vsh_glsl.c` + the Transform Feedback oracle is exactly the pattern xemu uses (one Kelvin
decoder, two shader targets) plus a verification gate xemu does not have. The measured result is
unambiguous:

```
[NV2A] GPU batches drawn=3236365  gpu_vsh=3236365  declined=0  ...
[PB] interval raster=0.00 ms  scanout copy=0.02 ms
[PB] interval vertex transform=0.00 ms  runs=0  reused=0
```
— `pipeline/m4max-phase52-pfb-kevent-20261121-110052.log`

3.24 M batches, every one transformed on the GPU, zero declined, zero CPU vertex runs, zero CPU
rasterisation during gameplay. The CPU vertex/clip slice that was 43% of the thread at Phase 1 is
gone.

### 2.3 Measurement discipline is better than most ports
Counters rather than guesses (batch declines by reason, combiner rejects by reason, stage-mode
histogram, per-caller readback counts), stack samples, and A/B runs with a deliberately
de-optimised reference (`vis-ref-nocull-nocubeblend-hashall`) to check that an optimisation did not
change the picture. That instinct is correct and rare.

### 2.4 Phase 1 fixed real bugs with real root causes
The `sdl2-compat` double-free (thread-13 joystick enumeration racing `SDL_WaitEventTimeout`), the
never-generated `ds_read_framebuffer`, the dead YUV/16-bit `texture_source_bytes` path, and the
HiDPI `3840×2300` window were all genuine defects with identified mechanisms, not superstition.

### 2.5 The backend seam is right
`nv2a_backend.h` registration (`draw_flat`, `vsh_draw`, `visibility_read`, `write_hook`) keeps the
renderer pluggable. That is the seam a future Vulkan/Metal backend plugs into without re-doing the
executor. Keep it.

---

## 3. Where the Approach Is Weaker Than It Looks

### 3.1 "60 FPS" is real but far narrower than it reads
From `m4max-phase52-pfb-kevent` (43 measured intervals):

| Metric | Value |
|---|---|
| Intervals reaching ≥59.5 fps (consecutive, end of run) | 9 |
| Median interval | 59.39 fps |
| 25th percentile | 53.59 fps |
| **Mean over the whole run** | **47.89 fps** |
| Areas reached | `pa1_intro`, `pa1_thedream` only |

`pa1_thedream` is the opening dream sequence: a corridor, three guards, one lit room. No cell block,
no hub, no combat crowd, no outdoor area has been measured. The claim "the game runs at 60 fps" is
not yet supported; "the opening area runs at 60 fps" is.

Also note the 60 fps figure is a **vsync ceiling**, not a measurement of headroom. The headroom
proxy available is `GPU interval`, which is CPU time inside the draw call:
**1,353 ms per 5,000 ms ≈ 27% of one core ≈ 4.5 ms/frame** — again, in the simplest area in the game.

### 3.2 The visual-truth problem is now the top blocker, and the metrics used on it are unsound
The team's working metric has been "count near-black pixels in the bottom rows". I re-measured the
saved frames from the runs on disk and the metric does not support the conclusions drawn from it:

* `ab-nocrt` (both CRT overrides off): 0/9 frames with a black bottom band — **but** that build
  renders the whole frame full-bleed with a heavy red bloom wash (`shot_scan_00004`), so "no black"
  is a brightness artefact, not a fix.
* `phase52-pfb-kevent` (the 60 fps run): 9/9 frames flagged by the dark-pixel metric, yet most of
  them have a **1-row** bottom margin. The flag is picking up the scene's genuinely dark floor.

Measured properly (mean luminance per row, threshold 4), the actual defect is much more specific:

> In a run of consecutive gameplay scanouts, **8 of 9 frames have a 1-pixel bottom margin and 1 of 9
> has exactly a 32-row pure-black band** at the bottom (frames `shot_scan_00000..00008` of the
> kevent run; identically in `diag2-no-stencil`).

32 rows is exactly one NV2A tile row. That is a much better lead than "flickering black tiles": it
points at tile-row granularity in either the render-target valid rect, the deferred-colour copy, or
the scanout blit — not at a random Metal hazard.

Equally important: the two configurations that differ on this artefact (`kevent` vs `ab-nocrt`)
differ by **a guest-CRT override** (`RECOMP_NO_MANUAL_CRT`). Disabling it also changes how many
distinct vertex programs the game compiles — 52 verified shaders in `kevent` vs 54 in `ab-nocrt`
(`ab-keep-415104`, which disables only one of the two overrides, lands at 53). That is a change in
**guest behaviour**, not merely in presentation, so the guest-side math layer is still in the
suspect set. (A 2-shader difference is small enough that run timing cannot be fully excluded; but it
is not zero, and it moves in the same direction as the visual change.) Blaming Apple's GL driver
before excluding guest FPU/CRT divergence is premature.

### 3.3 The last four diagnostic rounds did not discriminate
`diag-match-zsize`, `diag-no-vis`, `diag-finish-*`, `diag2-*` all ran, all reached `pa1_thedream` at
~60 fps, and none isolated the artefact. `diag2-no-unsync` did not remove it either, and collapsed
the frame rate to **7.68 fps** — a throughput change, not a diagnosis. This is the signature of an experiment
design problem: too many flags varying at once, and a pass/fail criterion (dark-pixel count on
screenshots) that is confounded by scene content.

### 3.4 The project has no version control
`git status` → *not a git repository*. There is no `.git` anywhere in the tree. What is at risk:

* 102 generated C files, **125 MB**, that took a full lift pipeline to produce
* 6,245 lines of hand-written renderer (`src/nv2a_gl.c`) that is not part of the vendored toolkit —
  the toolkit's only NV2A GPU backend is `nv2a_pgraph_d3d11.c` (D3D11, Windows)
* 50 `RECOMP_*` switches in the title sources alone
* and it has already been lost once (the NAS wipe on 2026-11-20)

This is the single cheapest risk to eliminate and the highest-consequence one to leave.

### 3.5 The vendored toolkit is a release behind, and the release contains our bugs
The vendored copy's README says **v0.17.0** (its `CMakeLists.txt` still says `VERSION 0.14.0`).
Upstream's latest is **v0.18.0 "Wrong Grain"**, published 2026-11-20. Its NV2A changelog reads like
a description of this project's open symptoms:

* *"2D quads sent with RHW 0 are drawn. The reciprocal makes `w` infinite, and the clip test dropped
  them: **menus and movie frames went missing**"* (#343)
* *"A colour clear marks its surface as drawn. A frame that only cleared and then CPU-blitted
  presented the previous buffer"* (#332)
* opt-in widescreen and 480p EEPROM flags (#320) — directly relevant to the Mac/Deck UI work
* a macOS path-case fix (#317) and POSIX `FILE_NON_DIRECTORY_FILE` fix (#316)

Every one of those is plausibly in scope for the black-band/incomplete-frame class of bug. Merging
is not free (the title does textual surgery on three generated files — see 3.6), but it is likely
cheaper than re-deriving those fixes.

### 3.6 Three structural fragilities in how the title integrates
1. **CMake does string surgery on generated C.** `CMakeLists.txt` rewrites `recomp_0032.c`,
   `recomp_0098.c` and `recomp_0095.c` by literal string replacement, with `FATAL_ERROR` if the
   pattern moves. Any re-lift or toolkit bump breaks the build in a way that is not a compile error.
2. **Defaults live in `setenv` calls in `main.c`.** 7 `setenv`s plus 50 flags read across the title.
   A/B results are therefore conditioned on a platform-specific default matrix (`#ifdef __APPLE__`
   turns on five different subsystems at once), which is why some A/Bs moved several variables.
3. **The shipped app bundle is stale.** `build/EscapeFromButcherBay.macos` is timestamped 11:00;
   `src/nv2a_gl.c` is 12:22. Benchmarks ran from `/tmp/efbb-mac-build`. Anyone launching the bundle
   is testing yesterday's renderer.

### 3.7 Test coverage is one test
`tests/` contains a single target (`present_queue`). There is no renderer test, no shader-emitter
test, and no regression corpus of frames. Notably, upstream v0.18.0 just added *"a reusable
fake-backend fixture and contract test"* (#319) — the same idea, already written.

---

## 4. What the Rest of the World Does (verified)

| Project | Approach | macOS result |
|---|---|---|
| **DirectXbox Recomp** (`phobos665`, GPL-3.0; fork of this project's toolkit) | HLE **at the D3D8 boundary**; shader generators emit HLSL → DXBC (D3D11) or SPIR-V via DXC; one renderer, two backends | macOS arm64 = **Vulkan on MoltenVK**; "TimeSplitters 2 and BLiNX run at 60 fps with sound" |
| **gladius-recomp** (same toolkit) | Same HLE path, XDK 5659 | "Played on macOS (Apple Silicon) … at 60 fps with sound"; Steam Deck supported |
| **DefJamFFNY-recomp** | Same family | Owner reports good Steam Deck behaviour (v0.11.0) |
| **xemu** | LLE (same NV2A model this project uses) | Vulkan backend now exists (`nv2a/pgraph/vk`, xemu ≥ 0.8.136); still hitting asserts |
| **ReXGlue** | Xbox 360, Vulkan/MoltenVK | macOS ports exist |

Three facts that matter for the backend decision:

1. **Apple's OpenGL is deprecated but alive.** Deprecated in macOS 10.14 (2018) and frozen at 4.1.
   macOS 26 release notes: AGL is *removed from the SDK*; **"OpenGL is still in the SDK"**. This
   project uses CGL, not AGL, so it is not broken today — but the direction of travel is one-way.
2. **Vulkan-on-Metal is now a conformant production path.** KosmicKrisp (LunarG, Mesa) reached
   **Vulkan 1.4 conformance in Sept 2026**, requires macOS 26 + Apple Silicon, ships in the Vulkan
   SDK. MoltenVK is at 1.4.2 in SDK 1.4.357.1.
3. **The winning peer pattern is HLE, and it is faster to ship.** DirectXbox's own README is blunt
   about where the win is: *"CPU translation is not where the speed comes from … The performance win
   is high-level emulation at the Direct3D 8 boundary."*

**But** this does not automatically transfer to Riddick. None of those titles is Riddick; the
DirectXbox HLE path is proven on RenderWare-era and simpler titles. Whether Riddick's statically
linked XDK 5849 D3D can be replaced at the boundary is **untested** (see §6.4).

---

## 5. So: Is the Approach Correct?

**Yes, with a priority correction.**

* Keeping LLE for this title: **correct**. It is the documented path for statically linked XDK D3D,
  and the only one with a working macOS renderer in v0.17.
* Staying on CGL OpenGL 4.1 for bring-up: **acceptable, time-boxed**. It is now empirically fast
  enough for this area (27% of one core in draws). It is not a destination.
* Investing further in performance before correctness: **wrong**. There is no measured performance
  problem left in the tested area; there is a large unmeasured correctness problem.
* Continuing to build macOS-only renderer infrastructure inside the title, while upstream moves to
  Vulkan: **a growing divergence risk**, not yet a mistake.

The strongest argument against pivoting backends *right now* is the one the roadmap already made:
you would be debugging a new backend and a new shader compiler simultaneously, with no working
baseline. But that argument expires the moment a golden-reference baseline exists.

---

## 6. Opportunities, Ranked by Leverage per Day

### 6.1 Build a golden-reference harness (highest leverage)
Not a new idea, but it is the gate on everything else. Concretely:

1. Fix one deterministic input script + one save + one camera path (this exists: `bench_mac.py`,
   `RECOMP_PAD_LIVE`).
2. Capture a **reference set** from a source that is not this renderer: xemu on the same save
   (preferred — same NV2A model, different host path), or the Linux/software-raster build, or real
   hardware capture.
3. Store frames + a per-frame hash, and diff on every build. Report *where* pixels differ, not just
   how many.

Cost: 1–2 days. Payoff: every subsequent rendering decision — culling, cube-blend, barrier policy,
stencil — gets a pass/fail instead of an eyeball. It also immediately answers whether the 32-row
strip is our bug or the driver's.

### 6.2 Put the tree in version control, today
`git init`, one commit, generated C included (125 MB is fine locally; it is the only copy of a lift
that takes a full pipeline run to reproduce). Then commit every A/B build. Cost: 1 hour.

### 6.3 Merge upstream v0.18.0's NV2A fixes
At minimum cherry-pick #343 (RHW-0 2D quads), #332 (colour clear marks surface drawn), #320
(widescreen/480p flags). These target the exact symptom class under investigation. Budget for the
CMake surgery (§3.6) breaking, and fix it while you are there — replace the literal `string(REPLACE)`
hooks with a post-lift patch script kept in `tools/`, so a re-lift is a one-liner.

Cost: 1 day. Payoff: possibly the black band and the missing menu/movie frames, for free.

### 6.4 Run the D3D8-HLE feasibility spike — with a kill criterion
This is the only item that could change the project's cost structure. One day, answerable:

1. Run `tools.xdk_symbols` (XbSymbolDatabase) over `game_files/default.xbe` and count identified
   D3D8 entry points for XDK 5849.
2. Grep the lifted C for direct writes to `0xFD100000`/PFB and for `NV09F`-style pushbuffer
   construction from *guest* code paths (not the D3D runtime's own).
3. If the D3D8 surface identifies cleanly **and** the game does not hand-roll its own pushbuffers:
   prototype one frame through the toolkit's D3D8 layer in *shadow mode* next to the current
   renderer and compare.

**Kill criterion:** if <70% of the D3D8 dispatch surface identifies, or if guest code writes
pushbuffers directly, stop — the current LLE path is the right one and the spike paid for itself by
settling the question. Do not let this become a second renderer.

### 6.5 Collapse the flag matrix
50 switches, 7 defaults set in code, five subsystems toggled together under `#ifdef __APPLE__`. Move
to one `settings.ini`-style config with named **profiles** (`mac-known-good`, `mac-reference`,
`diag-*`), print the effective profile in the log header, and delete flags whose feature is now
unconditional. This is what makes A/B results trustworthy — right now a "culling" A/B may also be
changing texture hashing.

### 6.6 Design the backend seam now, port later
`nv2a_backend.h` already exists — good. Make sure nothing new in `nv2a_gl.c` depends on GL-only
semantics that Vulkan cannot express (clip control, `glTextureBarrierNV`, query coalescing). Every
such dependency is a line that has to be rewritten later; annotate them now while the reason is
fresh.

### 6.7 Plan macOS distribution before it is urgent
An arm64 `.app` linking OpenGL, unsigned, will be quarantined and Gatekeeper-blocked. The peer
projects solve this with `xattr -dr com.apple.quarantine` instructions (Gladius) or notarisation.
Decide which, and whether the app is self-contained or requires the player's own disc extraction
(peer projects all require the player's own disc — plan for that UX).

---

## 7. Recommended Next Three Moves

1. **Freeze the artefact hunt; build the reference harness first** (§6.1). The last four diagnostic
   rounds cost hours and produced no discrimination because there was no ground truth to compare
   against.
2. **`git init` + first commit** (§6.2), before any merge attempt touches the tree.
3. **Merge v0.18.0's NV2A fixes** (§6.3), re-run `phase52-pfb-kevent` unchanged, and check the
   32-row strip against the harness. Only then go back to driver-level hypotheses.

Then, in parallel and time-boxed: the D3D8-HLE spike (§6.4), because it is the only path that could
make the next six months cheaper rather than more expensive.

---

## 8. Claims I Could Not Verify (stated as open, not settled)

| Claim | Status |
|---|---|
| Riddick's D3D8 can be replaced at the API boundary | **Untested.** No public Butcher Bay recomp exists; the HLE path is proven on other titles only. |
| The 32-row strip is a Metal/GL driver hazard | **Not established.** Equally consistent with a tile-row/valid-rect bug in our copy path, or with guest-side divergence (§3.2). |
| There is GPU headroom for heavier scenes | **Unknown.** `GPU interval` measures CPU time in the draw call; actual GPU utilisation was never measured (no timer queries collected). |
| xemu's Vulkan backend is mature enough to port | **No.** It exists and is under active development, with known asserts. Not a shortcut today. |
| The 60 fps generalises past the opening levels | **No evidence either way.** Only `pa1_intro` and `pa1_thedream` have been run. |
| v0.18.0 builds against this patched tree unmodified | **Untested.** The CMake string hooks (§3.6) will likely need work. |

---

### Appendix — Evidence Index

| Claim | Source |
|---|---|
| FPS distribution, 27% draw time, zero declines | `pipeline/m4max-phase52-pfb-kevent-20261121-110052.log` |
| 32-row strip on 1 of 9 consecutive scanouts | `/tmp/efbb-bench-phase52-pfb-kevent-20261121-110052/shot_scan_0000*.bmp`, measured by per-row luminance |
| `ab-nocrt` full-bleed + bloom, no black band | `/tmp/efbb-bench-ab-nocrt-20261121-112034/shot_scan_00004.bmp` |
| `diag2-no-unsync` collapses to 7.68 fps | `pipeline/m4max-diag2-no-unsync-20261121-122321.log` |
| No version control | `git status` in project root → not a repository |
| 6,245-line renderer, 125 MB generated C | `wc -l src/nv2a_gl.c`; `du -sh src/recomp/gen` |
| Toolkit macOS = "OpenGL 3.3, least exercised" | `xboxrecomp/docs/GETTING_STARTED.md:17` |
| LLE is the documented path for statically linked D3D | `xboxrecomp/docs/technical/pushbuffer-executor.md` |
| macOS D3D8 GL backend is a "FIRST cut" | `xboxrecomp/src/d3d/d3d8_gl.c:1-20` |
| v0.18.0 NV2A fixes | https://github.com/sp00nznet/xboxrecomp/releases/tag/v0.18.0 |
| DirectXbox: HLE at D3D8, macOS = Vulkan/MoltenVK | https://github.com/phobos665/DirectXbox-Recomp |
| Gladius 60 fps on Apple Silicon | https://github.com/phobos665/gladius-recomp |
| macOS 26: AGL removed, OpenGL still in SDK | https://developer.apple.com/documentation/macos-release-notes/macos-26-release-notes |
| KosmicKrisp Vulkan 1.4 conformant, macOS 26+ | https://www.lunarg.com/products/kosmickrisp/ |
| MoltenVK 1.4.2 / SDK 1.4.357.1 | https://vulkan.lunarg.com/doc/view/1.4.357.1/mac/release_notes.html |
| xemu Vulkan backend exists (0.8.136+) | https://newreleases.io/project/github/xemu-project/xemu/release/v0.8.138 |
