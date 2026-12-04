# Class and slot map, 2026-12-05

The second naming pass left 29 review rows rejected as "generic vtable dispatch with
nothing distinguishing". The missing reference was the game's own class table: which
class owns a slot, and what each slot is for. This pass recovers that from the retail
image and writes it to `tools/function_names/known_vtables.csv`.

| | |
|---|---|
| registry records | 230 |
| classes mapped to a table | 225 |
| slot rows written | 12,035 |
| classes in the CMWnd subtree (including CMWnd) | 80 |
| rows for the CMWnd subtree | 5,992 |
| role-labelled rows | 1,014 |
| classes without a table | 5 |

## Method

`tools/function_names/vtable_map.py` reads `game_files/default.xbe` directly and needs
only the standard library. It is deterministic: the same image produces the same CSV.

**Address translation.** The section table sits at VA `0x0010370`, which is file offset
`0x370`; 15 entries of `0x38` bytes give each section's VA, virtual size, file offset and
file size. The delta is not constant: `.text` maps at `VA - 0x10000`, but `.rdata` at
`VA - 0xF380` and `.data` at `VA - 0xECC0`. Assuming one global `0x10000` delta moves
every `.rdata` string by `0xC80`, which is how the first attempt "found" `CMWnd_Starview`
at a file offset that actually holds a different string. With per-section mapping, VA
`0x5161DC` resolves to `Bad expression '`, the sanity check this task asked for.

**Class registry.** `.data` holds a contiguous run of 230 descriptors, each 20 bytes:

| offset | field |
|---|---|
| +0x00 | pointer to the class name string in `.rdata` |
| +0x04 | factory function in `.text` (0 for a few base records) |
| +0x08 | pointer to the base-class descriptor |
| +0x0C | 1 |
| +0x10 | 1 |

The run is at `0x00545A80`-`0x00546C78`. The two oldest records sit elsewhere and have
zero flags: `CObj` at `0x0053A1FC` and `CReferenceCount` at `0x0053A210`; `CMWnd`'s base
is `CReferenceCount`. The script finds the run by scanning for the pattern rather than
hard-coding the range, then keeps the longest run.

**Dispatch tables.** An object's first dword is a pointer to its class table. Slot 0 of
every table is a six-byte function, `mov eax, <descriptor>; ret`, that returns the
class's own registry record. That single property ties a table to a class name without
guessing, and it is also how a dispatch site can identify its receiver at run time.
Scanning `.rdata` for that pattern finds 233 table starts: 230 classes, plus a second
table each for `CMWnd`, `CMWnd_Client` and `CXR_Anim_Base`.

The tables are packed back to back and often have no terminator, so an unbounded "run of
code pointers" merges neighbouring classes: `CMWnd_Window` looked like 143 slots on the
first attempt because the next table starts at `+0x120`. The script bounds each table at
the next descriptor-tagged start, or at the first non-code dword, whichever comes first.
That shrinks `CMWnd_CubeMenu` from 309 to 78 slots and removes every phantom
"inherited" slot.

**Associating table and class.** For each registry record the script walks the factory
function: it finds the allocator call (`0x00307B10`, with the size in `eax`), then the
constructor that stores the table into the new object, and accepts the store only when
the table's slot 0 returns that class's descriptor. 213 classes resolve this way. Twelve
more are resolved by the second signal, a table that is both descriptor-tagged and
installed by a `MEM32(...) = <table>` store in the generated C. The five leftovers are
listed under ambiguities.

## What the tables look like

Every descendant of CMWnd starts with 71 slots (0 - `0x118`) of engine methods
(`CMWnd_Starview` carries the name but descends from `CReferenceCount`, so it has only
six slots). The slots below keep the same meaning in all 80 descendants; the function at
the slot changes only where the table overrides it:

| slot | function | role | evidence |
|---|---|---|---|
| +0x00 | per class | class descriptor | six-byte `mov eax, <descriptor>; ret` |
| +0x04 | `0x00015560` | stub | `mov dword ptr [0], 0; ret` |
| +0x0C | `0x002EC2A0` | class name pointer | calls slot 0, returns descriptor->name |
| +0x10 | `0x002EC2D0` | delete-this | calls slot 0, then slot 8 with argument 1 |
| +0x38 | `0x00340360` | child count | returns `[this+0x10]`, nothing else |
| +0x44 | `0x00194690` | child at index | walks the container at `this+0xC` (count at +4, array at +0x18); the 8 overrides are `0x00199870`/`0x0019C410`, which forward to the container at `this+0x124`/`+0x128` or fall back to `0x00194690` |
| +0x4C | `0x00194750` | find descendant | returns `this` on a pointer match, else recurses through children via their +0x4C |
| +0x5C | per class | apply window properties | `0x001949E0` parses `CLASSNAME`, `ALIGNX0_LEFT`, `RGN`, `RGNABS`, `COLOR_*`, `SCRIPT_CREATE` and about 50 more through slot +0x48 |
| +0x60 | `0x00195980` | find child by class | `gui_child_window_find_by_class` |
| +0x08 | per class | destroy | 43 distinct implementations across the 80 descendants; the base's `0x00196060` is used only by CMWnd |

Slots from `0x11C` on are class-specific. Some classes append a small block that their
children inherit unchanged (`CMWnd_Button`, `CMWnd_ModButton` and `CMWnd_CubeButton` all
carry `0x0019CF50` at +0x11C), some override it (`CMWnd_GfxButton` at +0x124), and some
tables are shorter than their base (`CMWnd_XMDView` has 72 slots against
`CMWnd_Viewport`'s 76). A slot above `0x118` therefore only means something together
with its class, so the CSV repeats a class's own rows instead of relying on inheritance.
The largest CMWnd-family table is `CMWnd_L2ClientContainer` at 344 bytes (87 slots);
world and entity classes go much further, up to `CWClient_Mod` at 1,488 bytes (373
slots), which is where the +0x534 refresh and +0x480 extent calls live.

## The five validated anchors

The anchors in the brief were checked against the table contents and the caller bodies.

1. `+0x38` is `0x00340360`, which is `mov eax, [ecx+0x10]; ret`. `0x00195980` calls it
   at `recomp_0020.c:22131` and uses the result as the loop bound, so child count
   holds.
2. `+0x44` is `0x00194690`, which reads the container at `this+0xC` and returns the
   element selected by its argument. `0x00195980` calls it per index at
   `recomp_0020.c:22148` and reads `CLASSNAME` from the result, so child at holds. The
   eight overrides (`0x00199870`, `0x0019C410`) forward to a child container and
   tail-call its `+0x44`, falling back to `0x00194690`, so the slot keeps its meaning.
3. `+0x08` is the destroy method and `+0x10` is `0x002EC2D0`, which calls slot 0 and
   then slot 8 with argument 1. `0x0002BF60 object_release` calls exactly +8 then +0x10.
4. `+0x60` is `0x00195980` itself in all 80 descendants, consistent with
   `gui_child_window_find_by_class` being a method of the window class.
5. `+0x5C` is `0x001949E0` on the CMWnd base. Its body references `CLASSNAME`, `RGN`,
   `RGNABS`, `ALIGNX0_LEFT`, `COLOR_BG` and `SCRIPT_CREATE`, matching the property table
   the second pass described; 19 tables install it (CMWnd and 18 subclasses) and the
   other descendants replace it.

Two anchors from the entity side also line up, on classes the UI map does not cover:

- `CWClient_Mod` slot `+0x53C` is `0x0018C390`, which stores its float at `+0x1748` and
  calls `+0x534`; that slot is `0x0018C250 object_box_extent_compute`.
- `CWorld_ClientCore` slot `+0xE8` is `0x0020D850 vec3_add_offset_54`; its own `+0x90`
  is `0x00226540`, the container lookup at `this+0xB18` that returns the object whose
  `+0x54` the function then offsets.

## Using the map

To name a dispatch site, establish the receiver's class first: read the object's first
dword, call its slot 0, and match the returned address against the class column, or take
the class from the allocation site in the same function. Then read that class's rows in
the CSV. A call through `+0x38` on a `CMWnd` resolves to `gui_window_child_count`; the
same offset on `CWClient_Mod` resolves to `0x00206610`, a different method entirely.

## Two anchors that do not belong to CMWnd

`0x0005EA70 gui_triangle_draw` resolves `GUI_TRIANGLE` through `+0x4C` of the object at
`[this+0x1C]`, not through a CMWnd. CMWnd's `+0x4C` is `0x00194750`, the recursive
descendant search, so using the old anchor to name CMWnd +0x4C would be wrong.

The same holds for `0x001A82E0 gui_headings_text_config`: it sets properties through
`+0x9C` on the object at `[context+0x1C]`. CMWnd's `+0x9C` is `0x00196B60`, which copies
four dwords from `this+0x60` to the caller's buffer; it is not a property setter. Both
anchors dispatch on a manager/context object that this map does not resolve, so the map
cannot name them.

## Ambiguities and limits

- **Five classes have no table**: `CTexture`, `CParser`, `CXR_SkeletonInstance`,
  `CXR_VBManager`, `CXR_Model_BSP2`. Their factories do not reach a store of a
  descriptor-tagged table within four calls. They are left out rather than guessed.
- **Three classes have two tables**: `CMWnd` (`0x005047E8` from the registry factory,
  `0x005045A8` from the alternate window constructor whose store is at `0x0019A0B0`),
  `CMWnd_Client` (`0x00504D98` and `0x00504470`) and `CXR_Anim_Base` (`0x00512F98`,
  `0x00512E84`). The CSV records the table the registry factory installs; the alternates
  differ only in a slot or two.
- **Class-local slots need a receiver class.** A dispatch at `+0x2D4` is only meaningful
  once the object's class is known; the CSV resolves it per class. The 29 rejected
  handlers call offsets in the class-local range on receivers whose class is not evident
  from the body, which is why the map alone does not name them.
- **Slot 0 is the class identity**, so a run-time trace of `slot 0` at a dispatch site
  would immediately name the receiver. That is the cheapest next step if a third pass
  needs it.
- Roles are only assigned where a caller or a body establishes them. Unknown slots keep
  an empty role rather than a guess.

## Files

- `tools/function_names/vtable_map.py` writes the CSV. Regenerate with:

  ```bash
  python3 tools/function_names/vtable_map.py
  ```

  `--report` prints the coverage counts above without writing.

- `tools/function_names/known_vtables.csv` has columns `class,slot_offset,function_va,role,evidence`.
  `evidence` cites the function that installs the table, its generated-C file and line;
  the slot-0 row also carries the descriptor address, and role rows carry the reason for
  the role. Rows are sorted by class, then slot.

- `tools/function_names/known_symbols.csv` gains eight rows read while validating the
  map: `gui_window_child_count`, `gui_window_child_at`, `gui_window_find_descendant`,
  `gui_window_destroy`, `cmwnd_class_descriptor`, `gui_window_property_table_apply`,
  `object_class_name` and `object_delete_this`. Re-running the parser after the additions
  reports 548 pause, 442 move, 449 interact and 818 attack rows, seeded 20, 12, 9 and 16;
  the CSV parses as 57 rows of exactly 7 fields with no duplicate VAs.

`REPO_MAP.md` predates the new script and will be stale until `scripts/gen_repo_map.py`
is run; that regeneration was left out of this change.
