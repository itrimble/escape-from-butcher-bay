# CWorld_BlockNav_Impl slots, 2026-12-05

Twelve of twelve. The class has no declaration in the 2006 tree - only `class CWorld_BlockNav`
forward-declared at `WNavGraph.h:143` - but its bodies are not free-standing: they are the world-side
copy of `CXR_BlockNav`, whose complete implementation is in the tree at
`P5/Shared/MOS/XR/XRBlockNav.inl`. Every geometry slot below matches one function in that file in
formula, constants, argument order and call order, so the name of each slot is the 2006 method it
re-implements, not a guess from one field read. Only slot +0x24, which belongs to the class's
search-instance pool and has no counterpart in `CXR_BlockNav`, is descriptive, at medium confidence.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x024` | 0x001DBB90 | `world_blocknav_release_search_instance` | medium | clears the instance's in-use byte and stores the caller's tick |
| `+0x038` | 0x001DBCB0 | `world_blocknav_is_outside_grid_boundaries` | high | converts base size and height to cells, tail-calls +0x3C |
| `+0x03C` | 0x001DBC40 | `world_blocknav_is_outside_grid_boundaries_impl` | high | six comparisons against the cell dimensions |
| `+0x040` | 0x001DBD70 | `world_blocknav_is_traversable` | high | folds \|dx\|,\|dy\|,\|dz\| into both margin checks, calls +0x44 |
| `+0x044` | 0x001DC930 | `world_blocknav_is_traversable_impl` | high | character fast path (1x1x4) then the box walk |
| `+0x04C` | 0x001DCAB0 | `world_blocknav_is_ground_traversable_impl` | high | two stepped paths between start and end |
| `+0x054` | 0x001DD2A0 | `world_blocknav_is_on_ground` | high | boundary test, base-size conversion, calls +0x5C |
| `+0x05C` | 0x001DD1D0 | `world_blocknav_is_on_ground_impl` | high | cell below, its air/slip flags, the square walk |
| `+0x060` | 0x001DD5E0 | `world_blocknav_get_grid_position` | high | world to cell triple with the 0.01f epsilon |
| `+0x064` | 0x001DD6F0 | `world_blocknav_get_world_position` | high | cell centre to world, FLT_MAX outside |
| `+0x068` | 0x001DD7B0 | `world_blocknav_units_per_cell` | high | grid+0x2C or 0.0f |
| `+0x070` | 0x001DD840 | `world_blocknav_grid_height_ceil` | high | ceil(height * cells-per-unit - eps), clamped at 0 |

11 high, 1 medium, 0 unresolved. The rows are in `tools/function_names/known_families_slots.csv`
(12) and `tools/function_names/known_symbols.csv` (799 -> 811); the twelve VAs moved from
`rejected` to `named` in `dispositions-20261205.csv`. The parser still prints 548 / 442 / 449 / 818
and the 19 tool tests pass.

## The layout the bodies agree on

Eight of the twelve bodies read the grid at `this+0xC` with the same offsets, and they line up with
`CXR_BlockNav_GridLayout` (`XRBlockNavGrid_Shared.h:90-100`) at a +0x08 base:

```
grid+0x14..+0x1C   m_CellGridDim[0..2]     (the limits +0x3C tests against)
grid+0x20..+0x28   m_Origin[0..2]          (subtracted in +0x60 and added in +0x64)
grid+0x2C          m_UnitsPerCell          (+0x68 returns it, +0x38 subtracts it)
grid+0x30          m_UnitsPerTile
grid+0x34          m_UnitsPerTileTile
grid+0x38          m_CellsPerUnit          (the multiplier in +0x38, +0x60, +0x6C, +0x70)
```

The pass-2 report left this open: `+0x48` read an origin at grid+0x2C while the game-world grid
function read one at +0x20, "and two different layouts cannot both be right". They are one layout.
`+0x2C` is `m_UnitsPerCell`, not an origin - `+0x38` and `+0x60` subtract `m_Origin` at
+0x20/+0x24/+0x28 first, and the `- grid+0x2C` in `+0x38` is the `Max(0, _iBaseSize - m_UnitsPerCell)`
clamp, not an origin at all. That clamp plus `0.5f * sz * m_CellsPerUnit - _FP32_EPSILON` is what
pins `+0x38` to `IsOutsideGridBoundaries` rather than to anything else in the class.

A consequence worth recording, though it changes no row: the game-world grid's `+0x18`
(`0x001DEAF0`, `nav_grid_cell_world_bounds`) multiplies its index by `esi+0x30`, which in this layout
is `m_UnitsPerTile`. On a `CXR_BlockNav_Grid_GameWorld` that converts a tile index to world space, so
the row's word "cell" is loose. That row belongs to table `0x0050CD34`, not to this class.

## The twelve, one by one

**`+0x024` - `world_blocknav_release_search_instance` (medium).** `this+0x14` holds the class's
search-instance table: a pointer to a container with the count at +4 and the pointer array at +0x18.
The body returns at once for a null table, a negative or too-large index, or index 0; otherwise it
writes `0` to the entry's byte +8 and the caller's dword to the entry's +0xC. That is precisely
`CVPUSearchInstance::Release(int _GameTick)` (`WBlockNavGrid.h:96-100`: `m_bInUse = false;
m_LastReleasedTick = _GameTick`), and the neighbouring slots classify the same byte: `+0x18`
(`0x001DBA80`, unobserved) skips entries whose byte +8 is set and sets it before claiming one, and
`+0x1C` (`0x001DBB00`, unobserved) returns 9 - `SEARCH_INSTANCE_DESTROYED`
(`XRBlockNav.h:130`) - whenever the byte is 0, and 8 - `SEARCH_INSTANCE_INVALID` - for a bad index.
The entry constructor `0x001DE3B0` initialises byte +8 to 0 and dword +0xC to -1, the "never
released" value. This slot is the only one of the twelve with no `CXR_BlockNav` counterpart, so the
name describes the operation instead of copying a declaration.

**`+0x038` - `world_blocknav_is_outside_grid_boundaries` (high).** Null grid returns 1. Otherwise
`sz = Max(0, arg1 - m_UnitsPerCell)`, `base = ceil(0.5 * sz * m_CellsPerUnit - eps)` with eps
`1.1920929e-7f` at `0x51901C`, `height = ceil(arg2 * m_CellsPerUnit - eps)`, then a tail call to its
own `+0x3C` with `(Pos, base, height)` and `ret 12`. `XRBlockNav.inl:1104-1120` is the same function,
constant for constant, defaults `(1, 1)` supplied by the caller exactly as here.

**`+0x03C` - `world_blocknav_is_outside_grid_boundaries_impl` (high).** True on a null grid;
otherwise true unless all six hold: `Pos[0] >= base`, `Pos[1] >= base`, `Pos[2] >= 0`,
`Pos[0] <= grid+0x14 - base - 1`, `Pos[1] <= grid+0x18 - base - 1`, `Pos[2] <= grid+0x1C - height`.
`XRBlockNav.inl:1086-1098` lists the same six tests in the same order; the only in-class caller is
`+0x38`.

**`+0x040` - `world_blocknav_is_traversable` (high).** Seven arguments. The last three are taken as
absolute deltas; the body calls its own `+0x38` with `(Pos, base + Max(|dx|,|dy|) * m_UnitsPerCell,
height + |dz| * m_UnitsPerCell)`, then repeats the `+0x38` base/height conversion, calls `+0x3C` with
the margins widened by `Max(|dx|,|dy|)` and `|dz|`, and hands the reduced pair to `+0x44`.
`XRBlockNav.inl:1130-1150` does exactly this, in this order.

**`+0x044` - `world_blocknav_is_traversable_impl` (high).** The body compares its base size with 1 and
its height with 4 - `CHARSIZE`/`CHARHEIGHT` are `XR_TRAVERSABILITY_X = 1` and `_Z = 4`
(`XRBlockNavGrid_Shared.h:37,39`) - then ORs the three deltas: a zero delta tail-calls `0x001DBF10`
with the grid position, otherwise the box helpers `0x001DC8C0` and `0x001DC730` run first.
`XRBlockNav.inl:1668-1730` is the same function including the 1x1x4 fast path.

**`+0x04C` - `world_blocknav_is_ground_traversable_impl` (high).** 1310 bytes, seven arguments. It
copies `*_pRes = _Start` before anything else, returns false on a null grid, rejects on `+0x3C`,
`+0x5C` and `+0x44` of both ends, then steps two paths between them reading cells through the grid's
`GetAt` (slot `+0x1C`) and converting back with its own `+0x64`. `XRBlockNav.inl:1886-2090` is the
same walk, down to the `_pRes == NULL` shortcut.

**`+0x054` - `world_blocknav_is_on_ground` (high).** False on a null grid; calls its own `+0x38` with
`(Pos, baseSize, 1)`, converts the base size with the same `0.5`/eps ceiling, and tail-calls `+0x5C`.
That is `IsOnGround` (`XRBlockNav.inl:2203-2218`), the `1` being the default `_iHeight`.

**`+0x05C` - `world_blocknav_is_on_ground_impl` (high).** False on a null grid. With base size 1 it
reads the cell at `Pos[2]-1` through the grid's `GetAt` and returns false when that cell is
`XR_CELL_TRAVERSABLE` (2) - the normal-size fast path; otherwise it walks the +/-base square and
returns true when a column's cell below is neither `XR_CELL_AIR` (1) nor `XR_CELL_SLIP` (4).
`XRBlockNav.inl:2157-2200`. The body has no wall-climb loop, so this overload carries no `_bClimb`,
which is the one place the W-side signature is visibly shorter than the XR one.

**`+0x060` - `world_blocknav_get_grid_position` (high).** `(world - origin) * m_CellsPerUnit`, plus
`0.01f` (`0x5190F8`), truncated to the int16 triple, validated through its own `+0x38` with `(1, 1)`,
and `(-1,-1,-1)` when outside. `XRBlockNav.inl:2315-2337` has the same 0.01f epsilon, the same
`(1,1)` check and the same -1 return. This is also the body that fixes the units of every other
slot.

**`+0x064` - `world_blocknav_get_world_position` (high).** Writes `FLT_MAX` (`0x519098`) to all three
outputs when the grid is null or its own `+0x38` reports `(Pos, 0, 1)` as outside; otherwise
`cell * m_UnitsPerCell + (origin + m_UnitsPerCell / 2)`. `XRBlockNav.inl:2340-2354`, half-cell offset
and `(0,1)` margin included.

**`+0x068` - `world_blocknav_units_per_cell` (high).** Eighteen bytes: `grid+0x2C` or `0.0f`
(`0x518F18`) with no grid. `XRBlockNav.inl:2357-2366`; `WNavGraph.cpp:1035` is the 2006 caller that
uses it on a `CWorld_BlockNav *` for its base-size arithmetic.

**`+0x070` - `world_blocknav_grid_height_ceil` (high).** Zero with no grid, else
`Max(0, ceil(arg * m_CellsPerUnit - eps))` - the eps is `0x51901C`, the ceiling is the
truncate-then-add-`1.0f` pair, and the clamp is the compare against zero before the final
`cvttss2si`. `XRBlockNav.inl:2382-2388`. Its neighbour `+0x074` (`0x001DD8A0`) repeats it without the
eps subtraction, which is `GridHeightFloor` (`XRBlockNav.inl:2391-2397`).

## What this pass leaves alone

- **`+0x048` `block_nav_segment_cell_trace`.** The row's name and evidence are an input to this pass,
  so they stand, but the body at `0x001DCFD0` is the *wrapper*: it converts base size, height, max
  step and max fall to cell units with the `0.5`/eps clamp, then calls `+0x60` for both ends and
  `+0x4C` for the walk.
  That is `IsGroundTraversable` (`XRBlockNav.inl:2104-2150`); the segment walk the row describes is
  `+0x04C` (`IsGroundTraversableImpl`). The name reads one slot early. Flagged for the next pass
  rather than rewritten here.
- **`+0x018`.** The task brief listed `+0x018 nav_grid_cell_world_bounds` as a row for this class.
  It is not: `0x001DEAF0` is on `CXR_BlockNav_Grid_GameWorld` slot `+0x018` in table `0x0050CD34`.
  This class's `+0x018` is `0x001DBA80`, the instance-claim loop, which no dump observed, so it is
  outside both the twelve and the observed set.
- **The pool cluster `+0x014..+0x030`.** Only `+0x024` is in this pass's twelve. The rest -
  `Create` at `+0x14` (sets `this+8`, installs the grid at `this+0xC`, allocates the entry table),
  the claim loop, the execute/get/get-user slots and the count-1 getter - are unobserved and unnamed;
  they need the missing `WBlockNavInst.h`, not a body reading.

## Files

- `tools/function_names/known_families_slots.csv` - 12 rows, one per named slot.
- `tools/function_names/known_symbols.csv` - 12 rows, 799 -> 811, no duplicate VAs, all function
  starts.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - those 12 VAs moved from rejected
  to named.
