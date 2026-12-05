# FogVolume slots, 2026-12-05: one base name, ten rows that are not FogVolume's

| | |
|---|---|
| targets in the brief | 23 |
| rows the worklist returns today | 13 (12 distinct VAs) |
| resolved | 1 |
| unresolved | 11 (2 folds, 10 rows outside the table) |
| symbols appended | 1 (`cxr_model_prerender`) |
| slot rows written | 1 (`known_model_slots.csv`) |

The count in the brief comes from `coverage-20261205.md`, which measured 23 unnamed
observed FogVolume slot rows. Ten of those 23 now carry names, added after that report was
written, so the worklist command prints 13 rows. Of the 74 filed rows, 30 are labelled and
27 of the 40 observed rows carry names, three of them FogVolume-specific; the rest are
shared stubs.

Of the 13 rows, one is nameable by the brief's own rule (a base implementation whose
cross-family fold is disclosed), one is a genuine two-method fold, and ten are not slots of
this class at all. That last group is the finding the brief did not
anticipate: `known_vtables.csv` over-extends the FogVolume table by 40 rows.

## The table ends at +0x084

`known_vtables.csv` files 74 FogVolume slots, `+0x000` through `+0x124`. The table holds
34. The four facts below fix the boundary at `0x005146E8 + 34*4 = 0x00514770`:

1. `0x00514770` begins a new table. Its slot 0 is `0x0002C370`, six bytes of
   `mov eax, 0x0053A210; ret`, the **CReferenceCount** descriptor getter, and the next four
   entries repeat the MRTC prefix the FogVolume table opens with: `0x00015560` (null-write
   check), `0x003697B0` (a 37-byte destructor), `0x002EC2A0` (class name), `0x002EC2D0`
   (delete-this). A class table's slot 0 always returns its own descriptor; this table's
   returns CReferenceCount's, so its owner is a CReferenceCount subclass without a registry
   record.
2. The FogVolume factory `0x0002FA10` calls `0x000305C0`, which allocates `0xC` bytes and
   stores one vptr, `0x005146E8`. A 12-byte object cannot be the class whose methods read
   `+0x108`, `+0x120`, `+0x14C` and `+0x150` (see the ten rows below).
3. Two 4-slot tables sit immediately before FogVolume's: `0x005146C4` and `0x005146D4`
   (16 bytes each, slot 0 `0x002EC2F0` returning the CObj descriptor `0x0053A1FC`). The
   neighbouring class installs them as the vptrs of embedded members at `+0x50` and
   `+0x5C`, which is why the region reads as tables back to back with no terminator.
4. The run after `0x0051480C` is the string block `SPECIAL_FOGTABLELINEAR`,
   `SPECIAL_DEPTHFOGTABLE`, `SPECIAL_FOGTABLE`, so the two adjacent tables are fog-side
   data, which is how the merge went unnoticed.

Why the map merged them: `vtable_map.py` finds table starts by scanning `.rdata` for
`mov eax, <descriptor>; ret` and accepting descriptors from the contiguous registry run at
`0x00545A80`-`0x00546C78`. `0x0053A210` is one of the two oldest records and sits outside
that run, so `0x00514770` was not recognised as a start and the FogVolume table ran past it.
The neighbour's own initialiser, `0x00369750`, stores `0x00514770` into an object it fills
through `+0x60`; nothing in the generated C calls it (only the dispatch table entry exists),
so there is no factory-to-descriptor chain to name the class by.

## Resolved: `0x00364EA0` is `cxr_model_prerender`

Named `cxr_model_prerender`, medium confidence, in `tools/function_names/known_model_slots.csv`.

- The body is one instruction, `ret 24`: an empty cdecl function with six arguments.
- `XRClass.h:880` declares `PreRender(CXR_Engine*, CXR_ViewClipInterface*, const CXR_AnimState*,
  const CMat4Dfp32&, const CMat4Dfp32&, int)` with an empty inline body. Six arguments, empty.
- Eight tables hold this exact stub at `+0x048` (FogVolume, Sprite, BSP4, Line, Flare,
  SpotLightVolume, TriangleMesh, CXR_ParticleContainer) and the other 19 `CXR_Model_*`
  tables override the slot. It is the only offset in the family where the tables agree,
  which is what makes this a base implementation rather than a per-subclass name.
- The fold is disclosed, not hidden: `CXR_EngineImpl` `+0x04C` `Render_Light_AddStatic` is
  the same bytes (`XREngine.cpp:2319` returns immediately under `// IGNORE!`), and
  `CXR_Model_RocketTrail` `+0x0D8` holds it at an unlabelled offset. The existing family
  table already says exactly this (`known_families_slots.csv`, `CXR_EngineImpl,+0x04C`:
  "the compiler folded it into the same empty six-argument body 0x00364EA0 that
  CXR_Model::PreRender uses"), so the bytes alone do not pick the method; position and
  arity do, hence medium.

What would raise it to high: a caller that reaches `+0x048` with a `CXR_AnimState`, or a
2004 header where `PreRender` is out of line.

## Unresolved: `0x00050760`, a two-method fold

`0x00050760` is `mov eax, 0; ret 4`: a one-argument, returns-zero body. It sits at
`+0x020` in 22 tables and `+0x030` in 19, and it appears at ten more offsets outside the
model family (`CXR_Anim_SequenceTracks` `+0x060`/`+0x070`/`+0x074`/`+0x078`/`+0x07C`,
`CXR_TriangleMeshDecalContainer` `+0x08C`-`+0x098`, `CRenderContextCapture` `+0x034`).
Inside the family the labels are unambiguous per offset and contradictory across offsets:
`+0x020` is `GetRenderPass` (`XRClass.h:849`) and `+0x030` is `GetParam` (`XRClass.h:868`).
Both are one-argument getters whose base bodies are `return 0`, so the compiler emitted one
body for both. Naming it after either method would mislabel the other, and naming it after
the slot would be a per-subclass name for a shared stub - the failure this pass exists to
avoid. Left unresolved; colliding methods: `GetRenderPass`, `GetParam`.

## Unresolved: ten rows that belong to the next table

These ten VAs are observed, unnamed, and filed at FogVolume offsets `+0x0A8`-`+0x0F4`.
Each is at offset `FogVolume - 0x088` in the table that starts at `0x00514770`:

| FogVolume | neighbour | VA | body |
|---|---|---|---|
| `+0x0A8` | `+0x020` | `0x00369B60` | 26 B, returns whether byte `+0x108` equals byte `+0x10` |
| `+0x0AC` | `+0x024` | `0x00369B80` | 26 B, same shape against `+0x120` and `+0x11` |
| `+0x0B0` | `+0x028` | `0x00369BA0` | 4 B, returns byte `+0x12` |
| `+0x0BC` | `+0x034` | `0x00369BB0` | 304 B, two arguments, dispatches through the object at `+0xC` |
| `+0x0C0` | `+0x038` | `0x00369D80` | 15 B, clears the dwords at `+0x14C` and `+0x150` |
| `+0x0C8` | `+0x040` | `0x00369D90` | 42 B, two arguments, reads the pointers at `+0x54`/`+0x58` |
| `+0x0CC` | `+0x044` | `0x00369DC0` | 421 B, one argument |
| `+0x0D0` | `+0x048` | `0x00369F70` | 24 B, copies 16 dwords into `+0xC4` |
| `+0x0F0` | `+0x068` | `0x0036A6E0` | 142 B, four arguments, float math with `fabs` |
| `+0x0F4` | `+0x06C` | `0x0036A9A0` | 116 B, three arguments, reads `+0x118` |

None of them can take a `cxr_model_*` name: they sit at no offset in any other
`CXR_Model_*` table (each VA appears exactly once in `known_vtables.csv`), their slot
carries no label in any slot table, and they touch fields a 12-byte FogVolume object does
not have. Naming them under CXR_Model would be a guess with a contradiction behind it.

The other 30 over-extended rows of the 40 are either already named from other contexts
(`0x0002C370`, `0x00015560`, `0x002EC2A0`, `0x002EC2D0`, `0x000F8570`, `0x0003F040`,
`0x003EB340`) or unobserved, so they do not enter the worklist.

## The strongest evidence, ranked

1. **The table boundary.** `0x00514770` slot 0 returns `0x0053A210` (CReferenceCount), then
   repeats the MRTC prefix. A descriptor getter one slot after `+0x084` cannot be a
   FogVolume method, which settles ten of the thirteen rows without a body read.
2. **`0x00364EA0` = `PreRender`.** `ret 24` against a six-argument empty inline body, at the
   one offset eight model tables agree on, with the engine fold already documented.
3. **The FogVolume factory builds 12 bytes.** `0x0002FA10` -> `0x000305C0` allocates `0xC`,
   stores `0x005146E8` once, and writes `+4` and `+8` only. It cannot own a class whose
   methods reach `+0x150`.
4. **`0x00050760` is one body for two methods.** `+0x020` `GetRenderPass` and `+0x030`
   `GetParam`, 22 tables against 19, both `return 0`, one 5-byte function.
5. **The neighbour's initialiser has no caller.** `0x00369750` appears only in
   `recomp_dispatch.c`; a scan of all 15 image sections for the dword `0x00369750` finds no
   data reference. The class therefore has no registry/factory path to name it by.
6. **The 2006 FogVolume class is not the 2004 one.** `XRFog.h:204` declares
   `CXR_Model_FogVolume : public CXR_Model` with three overrides, while the retail table is
   34 slots (5 MRTC + 29) with the same three overrides at `+0x040`, `+0x044`, `+0x04C` -
   consistent with the earlier family pass, and no variation or precache slots, which is
   why no `OnPrecache` or variation accessor can be named here.
7. **The eight `+0x048` holders are the whole agreement.** Seven `CXR_Model_*` tables plus
   ParticleContainer; the 19 other model tables replace the slot, so the agreement is
   genuine rather than an artefact of one table.
8. **The ten bodies fit a state/instance class.** Three boolean getters over the flag bytes
   at `+0x10`-`+0x12`, two embedded object pointers at `+0x54`/`+0x58`, a 16-dword block at
   `+0xC4`, float math at `+0x068`/`+0x06C`. None of them takes a `CXR_AnimState` or a
   `CXR_Model` parameter, which is the second reason not to file them under CXR_Model.
9. **The dispositions table now agrees with the symbol table.** `0x00364ea0` was rewritten
   from `rejected/deferred` to `named`/`cxr_model_prerender`, so `coverage.py` reports
   362 named and 2509 rejected with reconciliation OK.
10. **The undecidable two.** `GetRenderPass` and `GetParam` remain the only two labels the
    model slot tables offer for `0x00050760`, and no body distinguishes them.

## What would settle the rest

- The ten neighbour rows: a table-start rule in `vtable_map.py` that also accepts
  `0x0053A210`/`0x0053A1FC` (the two records outside the contiguous run), which would cut
  the FogVolume table at `+0x084` and file the ten under their real class; or a 2004
  header for that class. Until then the rows should be treated as an over-extension of
  `known_vtables.csv`, not as unnamed FogVolume slots. `known_vtables.csv` was not edited
  in this pass.
- `0x00050760`: a caller that passes a model parameter to `+0x020` and something other
  than 0 to `+0x030`, or the 2004 `XRClass.h` if the two getters were out of line there.

## Checks

```
coverage.py                 : 2871 observed, 362 named, 2509 rejected, reconciliation OK
coverage.py --check         : exit 0
coverage.py --audit-disposition : PASS (0 duplicate rows, 0 unassigned, 0 missing reason)
coverage.py --audit-parser  : pause 548, move 442, interact 449, attack 818 - PASS
coverage.py --audit-csv     : PASS (known_symbols.csv 634 rows, 7 fields, 0 dupe key)
unittest discover           : 17 tests OK
known_model_slots.csv       : 1 row, 7 fields, 0 short
```

## Files changed

- `tools/function_names/known_model_slots.csv` (new, 1 row)
- `tools/function_names/known_symbols.csv` (+1 row, 633 -> 634)
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` (1 row: `0x00364ea0` named)
- `pipeline/omarchy-profile-20261203/fogvolume-slots-20261205.md` (this report)

Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`,
`known_classes.csv`, `coverage.py`, the other slot tables, the dumps and `/tmp/sbengine`.
