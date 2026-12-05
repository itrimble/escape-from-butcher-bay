# Four families from the bodies, 2026-12-05

The last four classes with more than eleven unlabelled observed slot entries are
`CMapData` (14), `CWorld_BlockNav_Impl` (12), `CXR_Model_TriangleMesh` (12) and
`CXR_TriangleMeshDecalContainer` (12). `CMapData` labels end to end. The other three do not, and the
reasons are structural rather than myopic: one has no class definition anywhere in the 2006 tree,
one's row is longer than its table so its unnamed entries belong to somebody else, and one stops
nine short because the 2004 base under it does not match the 2006 declaration.

23 slots labelled - 22 high, 1 medium - and 23 rows added to `known_symbols.csv`. 27 entries stay
unresolved, each with the body that would settle it.

| | CMapData | CXR_Model_TriangleMesh | CXR_TriangleMeshDecalContainer | CWorld_BlockNav_Impl |
|---|---|---|---|---|
| table in the image | 0x0050D818 | 0x005148A0 | 0x00514A74 | 0x0050CC40 |
| slots in the row | 62 | 52 | 55 | 47 |
| slots in the real table | 62 | 52 | 7 | 33 |
| observed-unnamed entries in the row | 14 | 12 | 12 | 12 |
| of those, inside the real table | 14 | 12 | 0 | 12 |
| labelled this pass | 14 | 9 | 0 | 0 |
| high / medium | 14 / 0 | 8 / 1 | - | - |
| driven by a body / copied at an identical offset | 14 / 0 | 5 / 4 | - | - |

Coverage after the pass: named 467 -> 490 of 2871 observed, labelled slots 2557 -> 2580 of 11893.
The parser still prints 548 / 442 / 449 / 818 and the 19 tool tests pass.

## CMapData - 14 of 14

The table the constructor `0x001F5890` installs is 62 slots, which is exactly what the row says, so
nothing here is a neighbour problem. The first five slots are the MRTC prefix; the declared virtuals
run from `+0x014` to the end.

The chain at the front is readable off the bodies without the 2006 header, bar one slot:

| slot | body | method |
|---|---|---|
| `+0x014` | allocates the resource array and the index map | `Create` |
| `+0x018` | `mov [ecx+0x18], eax; ret 4` | `SetState` |
| `+0x01C` | `mov eax, [ecx+0x18]; ret` | `GetState` |
| `+0x020` | builds a temporary CStr, then string compares (identified by position only) | `SetWorld` |
| `+0x024` | CStr copy from `this+0x10` into the return buffer | `GetWorld` |

The dword at `this+0x18` is `m_State`: `SetState` stores there, `GetState` returns it and the
two-argument `GetResourceIndex` tests its bit 0 for `WMAPDATA_STATE_NOCREATE`. The eight bytes under
it are the CStr `m_WorldName`, which fixes `GetWorld`'s body as `return m_WorldName;`. The single slot
between `GetState` and `GetWorld` is the only one in this block taken on position; the other four
are read off their bodies.

**The resource classes.** Every `GetResourceIndex_*` and `GetResource_*` body is decided by one
immediate: the resource class it asks for. `0x001EA5A0` - the CWorldDataCore routine that registers
the native resource classes - pushes the prefix and class-name strings in registration order, and
each pair is one class:

```
0 DLL      3 XMD      6 ANM      9 WAV     12 XRG    15 TPL    18 DLG    21 XAL
1 CLS      4 CTM      7 XTC     10 XWI     13 XFC    16 XWG    19 XNG    22 XW3
2 BSP      5 CMF      8 SND     11 SUR     14 XWD    17 XW2    20 XAG    23 XW4
```

Two of those numbers are confirmed independently by the `TDynamicCast` bodies: `GetResource_Class`
compares against 1 (`WOBJECTCLASS`) and `GetResource_Dialogue` against 0x12 (18). Against that list
the immediate in each slot body reads:

| slot | VA | immediate | method |
|---|---|---|---|
| `+0x064` | 0x001F2FC0 | - | `GetResourceIndex(const char*, int)` |
| `+0x080` | 0x001F3A20 | 8, or its own `+0x07C` for `$` names | `GetResourceIndex_Sound` |
| `+0x094` | 0x001F3CC0 | 0xC | `GetResourceIndex_Registry` |
| `+0x098` | 0x001F3D40 | 0xB | `GetResourceIndex_Surface` |
| `+0x09C` | 0x001F3DC0 | 0xD | `GetResourceIndex_Font` (XFC, the compiled font) |
| `+0x0AC` | 0x001F3140 | 1, then its own `+0x0B0` | `GetResourceIndex_Class` |
| `+0x0C4` | 0x001F4E80 | 1, returns `pRc->+0x4C` | `GetResource_Class` |
| `+0x0CC` | 0x001F4F80 | 0x12 | `GetResource_Dialogue` |
| `+0x0D0` | 0x001F5000 | 0xC | `GetResource_Registry` |
| `+0x0D4` | 0x001F5080 | 0xB, returns `pRc->+0x4C` | `GetResource_Surface` |
| `+0x0D8` | 0x001F5100 | 0xB, returns `pRc->+0x50` | `GetResource_SurfaceID` |
| `+0x0DC` | 0x001F5180 | 0xD | `GetResource_Font` |
| `+0x0E0` | 0x001F5200 | 0xE, ret 8 | `GetResource_XWData` |

`+0x064` is the only one of the fourteen identified by flow rather than by a constant: two
arguments, a hash lookup through `m_spHash` at `this+0x1C`, the `NOCREATE` early return, then
`m_spWData->+0x64(name, class, this)`, `m_spWData->+0x70` for the reference, the `CIndexMap` helper
`0x00351E80`, `this->+0x48` (`PostCreateResource`, declared at WMapData.h:100) and `return iRc` -
the 2006 body line for line.

`+0x0C4` is `GetResource_Class` and `+0x0C8` - outside this work-list because the dumps never reach
it - is `GetResource_ClassStatistics`. `CWRes_Class` adds four virtuals after `CWResource`'s table -
`GetRuntimeClass`, `ClearStats`, `GetStats`, `Create` (WDataRes_Core.h:139) - and the two bodies call
`+0x4C` and `+0x54` respectively.

**Why the offsets are not the 2006 offsets.** The index block sits at `+0x080..+0x0B0` where the 2006
declaration order predicts `+0x074..+0x0A4`. The four slots at `+0x028..+0x034` explain it: three
build a CStr from the argument and tail-call `m_spWData->+0x030/+0x034/+0x038`, the fourth
tail-calls `m_spWData->+0x048`. Those are the four members the 2006 header declares `M_INLINE`
(`ResolveFileName`, `ResolvePath`, `ResolveDirectory`, `GetGameReg`); the 2004 class had them
virtual, and the two inline `GetResource`/`GetResourceAsync` bodies at `+0x058`/`+0x05C` add two more
slots. The index block's own order then matches 2006, with one 2004-era difference: the retail image
holds `AnimGraph` (XAG, class 20) before `AGAnimList` (XAL, class 21) where 2006 declares
`AnimList`/`AnimGraph2`, and it has no `ObjectAttribs`/`FacialSetup` class at all, so
`GetResourceIndex_Class` and `_Template` follow `XWNavGraph` directly. That is why each of these was
identified from its constant and never from its offset.

## CXR_Model_TriangleMesh - 9 of 12

The 52-slot row is the class's primary table (`0x0036C700` installs it). `CXR_Model_FogVolume`'s
labelled table fixes what each inherited offset means, and every one of these slots is an override of
the virtual at that offset - so the offset gives the method and the body has to agree before a row
was written:

| slot | VA | body | method |
|---|---|---|---|
| `+0x01C` | 0x00244770 | `mov eax, 1; ret` | `GetModelClass` (CXR_MODEL_CLASS_TRIMESH is 1) |
| `+0x020` | 0x0036CD90 | returns `this+0x74` | `GetRenderPass` (`return m_RenderPass;`) |
| `+0x024` | 0x0036CDA0 | distance, engine LOD offset/scale, then `m_lspLOD` | `GetLOD` |
| `+0x028` | 0x0036CE70 | returns `this+0x38` | `GetSkeleton` |
| `+0x02C` | 0x0036CE80 | last LOD's `+0x38`, else `this+0x38` | `GetPhysSkeleton` |
| `+0x030` | 0x0036C4E0 | five-entry jump table on the parameter id | `GetParam` |
| `+0x044` | 0x0036CEB0 | copies six floats, then the two-matrix transform | `GetBound_Box` |
| `+0x04C` | 0x00374A70 | nine arguments, 668 blocks of render calls | `OnRender` |
| `+0x06C` | 0x00379100 | returns `this` when `this+0x34` and its target are set | `Phys_GetInterface` |

Four of these are copies in the sense the method asks for - the offset comes from a labelled table
and the addresses are the same virtual - while five needed the body: `GetModelClass` (constant 1),
`GetPhysSkeleton` (the two-return shape), `GetParam` (the jump table), `GetBound_Box` (the 0x18-byte
copy plus the palette transform) and `OnRender` (arity nine, which no other CXR_Model virtual has;
the three empty one-argument stubs that follow at `+0x054/+0x058/+0x05C` are `OnPrecache`,
`OnPostPrecache` and `OnRefreshSurfaces`, in the order the FogVolume table gives them).

`+0x06C` is the one medium row. Its body is `(this+0x34 && *(this+0x34)) ? this : 0`, which is
`Phys_GetInterface`'s `(m_lSolids.Len() || HasBoxTree()) ? this : NULL`; the alternative,
`Wallmark_GetInterface`, returns `this` unconditionally. The exact field off `this+0x34` is not
proven, so the row says medium.

**Unresolved (3).** `+0x088..+0x0C4` are `CXR_PhysicsModel`'s own additions (the 2006 base declares
sixteen, from `Phys_GetBound_Sphere` to `Phys_GetInterface`), and the work-list entries all fall
after the labelled `CXR_Model` block:

- `+0x090` 0x00376D20, ret 12 - copies sixteen dwords into `this+0x90`, calls `0x0003DD20` on
  `this+0xD0`, stores its third argument at `this+0x110`. A setter, and no declared `Set*` on either
  base takes three arguments. The 2006 `Phys_Init` is the slot at that offset but takes one, so the
  2004 base had something else here.
- `+0x0A4` 0x00376E00, ret 16 - reads a five-bit field at bit 3 of the word its fourth argument
  points to, compares it against 1 and 2 and tail-calls its own `+0xC8` or `+0xCC`, returning 0
  otherwise. No declared method on the class takes four arguments and dispatches that way.
- `+0x0CC` 0x00377330, ret 16 - the last slot of the row, 110 blocks, reads `this+0x110`, `+0x90`,
  `+0x34`, and calls `0x0004EFB0`, `0x0003DD20`, `0x00305BD0` and `0x0040A2E0`. It may also be the
  first slot of the next table: the 2006 base accounts for sixteen slots after `+0x084` and this row
  carries eighteen.

## CXR_TriangleMeshDecalContainer - 0 of 12, and that is the finding

The class has exactly two declared virtuals, `Create` and `Freeze`, and the table the constructor
`0x00379E00` installs at `0x00514A74` is exactly seven slots:

```
+0x000 0x0002EF60  MRTC_GetRuntimeClass
+0x004 0x00015560  MRTC_VirtualCheck
+0x008 0x00379E60  ~CXR_TriangleMeshDecalContainer
+0x00C 0x002EC2A0  MRTC_ClassName
+0x010 0x002EC2D0  MRTC_Delete
+0x014 0x00379F50  Create(uint16, int)          ret 8
+0x018 0x002EC8A0  Freeze(bool)                 ret 4, writes the byte at this+0x28
```

The row continues for 48 more entries because `.rdata` holds the rest of that object's vtables back
to back:

- `+0x01C..+0x02C` is a five-slot **CReferenceCount** table at `0x00514A90` (slot 0 is `0x0002C370`,
  which returns the descriptor `0x0053A210`).
- `+0x030` onward is a table at `0x00514AA4` whose slot 0 returns no registry descriptor. Its
  functions (`0x0037A860`, `0x0037A730`, `0x0037A790`, `0x0037A7F0`, `0x0037A820`, ...) sit in the
  same translation unit as the decal container; `0x0037A790` and `0x0037A7F0` are in the class's own
  neighbourhood and the four `0x00050760` entries at `+0x08C..+0x098` are the shared no-op stub other
  model and container tables use. The same constructor stores `0x00514A3C` at `this+0x48` and
  `0x00514A60` at `this+0x2C` - the member containers' vtables - which is what puts these tables in
  one run.

Every one of the twelve observed-unnamed entries sits at `+0x040` or above, so none of them is a slot
of this class. Naming them here would have put a decal-container method on a `TThinArray` or
`CMap16` vtable entry. They stay unresolved with that reason; the fix is in the row, not in a name.

## CWorld_BlockNav_Impl - 0 of 12

The row overruns here too, but less: the table is `0x0050CC40` and it ends at `+0x080` (33 slots).
`+0x084` is a five-slot CReferenceCount table (`0x0002C370` again) and the nine entries after it are
whatever table follows in `.rdata`. All twelve work-list entries are inside the real table, so these
are genuine slots - they are just not nameable from this tree.

The class has no definition anywhere in `/tmp/sbengine`: `CWorld_BlockNav` appears only as a forward
declaration in `WNavGraph.h` and `WNavGraph.cpp`, and `known_classes.csv` already records the class
as unsolvable for that reason. The one labelled slot, `+0x048` `block_nav_segment_cell_trace`
(`0x001DCFD0`, from an earlier pass), was named from what its body does, not from a declaration.
Its evidence also fixes three facts about this class that carry over:

- `this+0xC` is the nav grid, and the class forwards to the grid's own table: `+0x1C`, `+0x38`,
  `+0x3C`, `+0x44`, `+0x5C`, `+0x60`.
- `+0x060` (0x001DD5E0) turns a world position into a cell, `+0x04C` (0x001DCAB0) walks a cell range.

The twelve, with the body each carries:

| slot | VA | body |
|---|---|---|
| `+0x024` | 0x001DBB90 | no calls; reads `this+0x14`, `+0x18` and the grid pointer |
| `+0x038` | 0x001DBCB0 | tail-calls the grid's `+0x3C` with two arguments |
| `+0x03C` | 0x001DBC40 | compares against `this+0x14/+0x18/+0x1C`, `0x7FFFFFFF`, ret 12 |
| `+0x040` | 0x001DBD70 | calls the grid's `+0x38`, `+0x3C` and `+0x44` with up to seven arguments |
| `+0x044` | 0x001DC930 | calls five internal helpers (`0x001DBF10`, `0x001DC8C0`, `0x001DC730`, `0x001DC360`, `0x001DBFE0`) |
| `+0x04C` | 0x001DCAB0 | large; walks cells through the grid's `+0x3C`, `+0x44` and `+0x5C` |
| `+0x054` | 0x001DD2A0 | calls the grid's `+0x38`, then `+0x5C` |
| `+0x05C` | 0x001DD1D0 | calls the grid's `+0x1C` twice, compares against `0x7FFFFFFF`/`0x80000000` |
| `+0x060` | 0x001DD5E0 | grid `+0x38`, then a three-axis conversion through `esp+0x0E`/`+0x16` |
| `+0x064` | 0x001DD6F0 | grid `+0x38`, one argument |
| `+0x068` | 0x001DD7B0 | returns the float at grid `+0x2C`, or the constant at `0x00518F18` when there is no grid |
| `+0x070` | 0x001DD840 | float arithmetic on the grid's `+0x38` with the constants at `0x00518EF8`/`0x0051901C`, then `cvttss2si` |

What would settle them: a `CWorld_BlockNav`/`CWorld_BlockNav_Impl` declaration. Every helper this
cluster calls - the five above plus `0x001DD540`, `0x001DD8A0`, `0x001DD8D0`, `0x001DD910` - is
unnamed as well, so there is no named callee to anchor a role either. `+0x068` looks like
`UnitsPerCell` (it returns one grid float with a zero fallback) but the offset of `m_UnitsPerCell`
inside the retail grid is not settled: the `+0x048` evidence reads the origin at grid `+0x2C` and
`nav_grid_cell_world_bounds` reads origin `+0x20` and cell size `+0x30` on the game-world grid, and
two different layouts cannot both be right. One name guessed from that would have been a coin flip.

## Files

- `tools/function_names/known_families_slots.csv` - 23 rows (14 `CMapData`, 9 `CXR_Model_TriangleMesh`).
- `tools/function_names/known_symbols.csv` - 23 rows, 750 -> 773, no duplicate VAs, all function starts.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - those 23 VAs moved from rejected to named.
