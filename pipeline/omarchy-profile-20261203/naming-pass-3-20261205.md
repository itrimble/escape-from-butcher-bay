# Differential naming pass 3, 2026-12-05

Pass 2 left 29 review rows rejected as "generic vtable dispatch with nothing
distinguishing". This pass uses the class/slot table from
`vtable-map-20261205.md` and `tools/function_names/known_vtables.csv` to try to
resolve them. Five of the 29 clear the bar; twenty-four do not, and the reasons
are recorded below rather than papered over.

## Counts

| | |
|---|---|
| pass-2 queue | 29 |
| resolved and appended | 5 |
| rejected | 24 |
| queue rows that are themselves vtable entries | 8 |
| queue rows that are dispatch callers | 21 |

The queue splits cleanly against the table: eight of the 29 are installed in a
class table, so their owning class is fixed by the CSV row. The other 21 are
callers; for those the table only helps if the receiver expression in the body
can be tied to a class.

## What carried the proof

Three signals did the work, in this order of strength:

1. **The slot-0 descriptor.** `known_vtables.csv` slot-0 rows give each class's
   descriptor address. Reading a descriptor out of a body and comparing it with
   that column pins the class without guessing. Two concrete wins:
   `0x546714` is `CMWnd_CubeLayout` (used by `0x001AA020`) and `0x545B48` is
   `CConsole` (used by `0x001C7410`). `0x53AB44` and `0x5411E8`, which recur in
   the entity handlers, are **not** class descriptors in the map.
2. **The entry row itself.** For `0x001DEAF0`, `0x001DCFD0`, `0x001BE860`,
   `0x001AA020` and `0x001C7410` the CSV proves the receiver class and slot
   directly; the body then says what the method does. These five are the
   accepted rows.
3. **A distinctive slot that only one class family defines.** `+0x2D4`,
   `+0x334` and `+0x3D8` exist only on the four world-core classes
   (`CWClient_Mod`, `CWServer_Mod`, `CWorld_ClientCore`,
   `CWorld_ServerCore`), so a receiver that calls them is a world core. That is
   enough to translate the slot, but it does not name the *acting* object in
   `0x00161300`, `0x00161630`, `0x0015A550` or `0x0008DF30`, so those stay
   rejected.

Slot translation examples used below: `CWorld_BlockNav_Impl +0x60` is
`0x001DD5E0` (world position -> cell) and `+0x4C` is `0x001DCAB0` (cell walk);
`CXR_BlockNav_Grid_GameWorld +0x18` is `0x001DEAF0` itself;
`CMWnd +0x108` is `0x00197860`, the base notification switch.

## The five resolved names

Only five met the brief's bar ("a name must say what the function does for its
caller"), so this is the full list, not a top ten.

1. `0x001DEAF0 nav_grid_cell_world_bounds` — on table `0x0050CD34`
   (`CXR_BlockNav_Grid_GameWorld +0x18`): multiplies the cell triple at
   `arg+8/+0xC/+0x10` by `this+0x30` and adds `this+0x20/+0x24/+0x28`,
   repeats for index+1, stores the low corner at `this+0x94..+0x9C` and passes
   the high corner to slot `+0x164` of the grid at `this+0x88`
   (`recomp_0025.c:33132-33175`).
2. `0x001DCFD0 block_nav_segment_cell_trace` — on table `0x0050CC40`
   (`CWorld_BlockNav_Impl +0x48`): converts the caller's point through the grid
   at `this+0xC` (origin `+0x2C`, inverse cell size `+0x38`), resolves the cell
   through slot `+0x60` (`0x001DD5E0`) and walks the range through slot `+0x4C`
   (`0x001DCAB0`), returning the input point unchanged when it is off-grid
   (`recomp_0025.c:28332-28483`).
3. `0x001C7410 p4_dialogue_console_notify` — on table `0x0050BAB8`
   (`CMWnd_P4Dialogue +0x108`): resolves `SYSTEM.CONSOLE` (`0x4F1D78`) through
   the registry at `0x557AA4`, verifies `CConsole` (`0x545B48`), forwards
   events `0x1046`/`0x1047` to world slots `+0x26C`/`+0x2C8`, else tail-calls
   the base `CMWnd +0x108` (`0x00197860`) (`recomp_0024.c:6185-6418`).
4. `0x001BE860 cube_layout_child_grid_refresh` — on table `0x0050A670`
   (`CMWnd_CubeLayout +0x14`): walks the child array behind `this+0x10D0`, reads
   each child rect through slot `+0x9C`, clamps the visible range at
   `this+0x10E4/+0x10E8`, and writes the per-cell flags at `+0x115/+0x116`
   after the callback at slot `+0x128` (`recomp_0023.c:17505-17935`).
5. `0x001AA020 frontend_screen_cube_layout_build` — on table `0x00506BD8`
   (`CWFrontEnd_Mod +0x94`): checks the argument against the
   `CMWnd_CubeLayout` descriptor `0x546714`, rebuilds each screen record in the
   `this+0x1B40` array (stride `0x10EC`) through `0x001ACA00`/`0x001ACDC0`, then
   walks the screen window's children via slot `+0x38` and calls this object's
   `+0x9C` (`0x001A9ED0`) on each (`recomp_0022.c:10906-11004`).

Rows appended to `tools/function_names/known_symbols.csv`, seven columns each,
no existing row changed.

## Rejected: the other 24

### Vtable entries whose class is pinned but whose operation is not

- `0x0020A450` (`CWClient_Mod`/`CWServer_Mod`/`CWorld_ClientCore`/
  `CWorld_ServerCore` `+0x104`): a 295-instruction matrix/segment sweep that
  calls slot `+0x70` (`0x00228E00`, entity lookup plus matrix copy) and `+0x10C`
  (`0x0020AA10`, a constant getter). Whether it is a visibility trace or a
  collision sweep is not established by the body, so naming it would guess.
- `0x001874D0` (`CWClient_Mod +0x508`): the strings resolve to `SYSTEM`,
  `GAMECONTEXT`, `TEXT`, `MINIFONT2` and `XWC_NOGUI`, so it is on the debug/HUD
  text path, but the 0xFC-byte buffer and the object at `+0x178C` are not
  identified. "HUD text update" would be a guess about the caller.
- `0x00188A40` (`CWClient_Mod +0x50C`): builds a `0x280 x 0x1E0` (640x480)
  system object and touches scene `+0x1784` and the struct at `+0x360`. Video
  mode, offscreen target and split-screen view remain equally consistent.

### Dispatch callers with no statically pinned receiver class

- `0x00031770`: slot `+0x3D8` exists only on the world cores (`0x0022C1F0`), so
  the receiver is a world core, but the body writes an unidentified 24-byte
  palette to `0x56C684` and drives sub-objects at `+0x32C/+0x33C`.
- `0x000B6800`: slots `+0x14/+0x20/+0x24/+0x78/+0xE0` on two unidentified
  receivers; direct calls `0x000B1070`/`0x000B2800`.
- `0x000B6DD0`: slots `+0x7C/+0x84/+0xE8/+0x104`; same unidentified family as
  `0x000B6800`.
- `0x000B78E0`: slots `+0x58/+0x7C/+0x118`; direct calls `0x000A4040` through
  `0x000B0F80`.
- `0x001AF820`: no virtual calls; calls `0x001B2160` seven times. An animation
  driver whose subject is unnamed.
- `0x001B2160`: no virtual calls; pure float work over eight constants. A
  curve/easing helper with no receiver to name.
- `0x001FED60`: audio path that resolves `SYSTEM.WAVECONTEXT`, but the wave
  object arrives in `edx` (caller-supplied) and is not pinned. The body is a
  sample-length scan, not a single named operation.
- `0x00161300`: the world receiver is pinned by `+0x2D4/+0x334`
  (`0x0022C130`/`0x0022B560`), but the acting character object's class is not in
  the map; the body normalises a direction and sends event `0x101D`.
- `0x001AFC80`: front-end matrix helper calling `quat_to_matrix4` and
  `0x00308110`; receiver class not evident.
- `0x003B7FB0`: container insert/allocator helper (`this+0x34` array, allocator
  `0x557AA8`) whose `this` is a runtime container not in the mapped set.
- `0x00157970`: slots `+0x28/+0x90` on an unidentified receiver; direct calls
  `0x0002B9F0`/`0x00043E50`/`0x001435E0`.
- `0x001B1450`: front-end animation table; calls `0x001B13F0` seven times and
  reads the `0x506CE0..0x506D90` constants. No class pin.
- `0x0008DF30`: character attack handler using world `+0x2D4` and the
  `character` string `0x4F5D48`; the character class is not in the mapped set.
- `0x00158370`: slots `+0x24/+0x134/+0x29C/+0x2F0`; reads `0x53AB44`, which the
  map shows is not a class descriptor.
- `0x0016A090`: slots `+0xA0/+0x334`; receiver in `ebp`, class unknown.
- `0x001B2920`: only slot `+0x54` on `ebp`; reads the `+0x8070` halfword table
  pass 2 noted. No class pin, so it stays a cursor-math guess.
- `0x00161630`: world pinned via `esi+0x1D0` (`+0x2D4/+0x334`), but the acting
  character class is not in the map.
- `0x00405270`: calls `sound_codec_create_by_name`, then indirect calls through
  `0x4EE380`/`0x4EE384` whose owners are caller objects. No class pin.
- `0x001808B0`: applies an impulse to `+0x548/+0x554/+0x590` on an object whose
  class is not mapped.
- `0x0015A550`: same mod/character shape as `0x00161630`; world pinned via
  `+0x2D4/+0x334`, acting object class not mapped.
- `0x0017D030`: renderer helper (`0x00230040` nine times, `0x00235F30`,
  `0x002360B0`, `0x0023A110`); receiver class not in the map.

## Table change

`tools/function_names/known_symbols.csv` gains five rows in the existing
seven-column layout, 62 symbol rows in all. No existing row was edited. The
parser still reports 548 pause, 442 move, 449 interact and 818 attack functions;
the five additions move the seeded counts to 22, 12, 9 and 19. The CSV parses as
63 lines of exactly 7 fields with no duplicate VAs.

## What a fourth pass needs

The 21 caller rows all fail for the same reason: their receiver is a field of an
unmapped object, not `this` and not a descriptor-checked argument. Two additions
would name most of them:

1. **Field-class annotations.** The map covers 225 classes but not the field
   offsets those classes carry. Recording "field `+0x1D0` of `CRPG_Object` is a
   `CWorld_ClientCore`" would pin `0x00161300`, `0x00161630`, `0x0015A550`,
   `0x0016A090` and `0x0008DF30` at once.
2. **Slot-0 run-time traces.** The brief's own note is still the cheapest fix: a
   trace of slot 0 at each dispatch site names the receiver even when the body
   gives no static clue. That would settle `0x00031770` and the three rejected
   entries.
