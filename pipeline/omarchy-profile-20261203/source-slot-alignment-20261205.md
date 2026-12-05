# Source-slot alignment, 2026-12-05

The dispatch map names 12,035 slots and labels 1,014 of them with a role. Roles say what a
slot does, not what the engine called it. This pass pulls the names out of the 2006 Starbreeze
engine source and checks them against the 2004 binary, one slot at a time.

The result is narrower than the brief hoped and stronger than a keyword guess: 2,374 slots
now carry a method name, 1,903 of them at high confidence, and the 1,014 role rows agree with
the declaration order 621 times. The rest of the difference is not noise. It is measurable
drift between a 2004 build and a 2006 source tree: two of the eight role labels sit on the wrong
slot, and a third names the wrong key.

## The prefix solve

`MWindows.h` declares `class CMWnd : public CMWnd_View`, `CMWnd_View : public CReferenceCount`,
`CReferenceCount : public CObj`. A text scan gives the declared order; the first question is how
many slots the base chain takes before CMWnd's own methods begin.

The anchors answer it. Slot index is `offset / 4`.

| anchor | slot | declared position in CMWnd | arithmetic |
|---|---|---|---|
| `+0x38` | 14 | `GetParent`, 9th virtual | 14 = P + (9 - 1) → P = 6 |
| `+0x54` | 21 | `DoCreate`, 16th virtual | 21 = P + (16 - 1) → P = 6 |

Two independent anchors give the same prefix, and the prefix has a name: 4 slots from `CObj`
(`MRTC_GetRuntimeClass` from `MRTC_DECLARE`, `MRTC_VirtualCheck`, `~CObj`, `MRTC_ClassName`),
1 from `CReferenceCount` (`MRTC_Delete`; its destructor reuses `~CObj`'s slot), 1 from
`CMWnd_View` (`OnPaint`). Four plus one plus one is six.

The binary confirms every one of those six slots by its body:

| slot | function | what it does | declared method |
|---|---|---|---|
| 0 | per class | `mov eax, <descriptor>; ret` | `MRTC_GetRuntimeClass` |
| 1 | `0x00015560` | `mov dword ptr [0], 0; ret` — the deliberate null write | `MRTC_VirtualCheck` |
| 2 | per class | destructor | `~CMWnd` |
| 3 | `0x002EC2A0` | calls slot 0, returns descriptor->name | `MRTC_ClassName` |
| 4 | `0x002EC2D0` | calls slot 0, then slot 8 with argument 1 | `MRTC_Delete` |
| 5 | `0x003790D0` | `ret 12`: empty, three arguments | `OnPaint` (base class body is empty; the same VA fills `OnPaintPreWorld` at `+0x0F8`) |

`MRTC_GetRuntimeClass` is invisible to a text scan because it arrives through the `MRTC_DECLARE`
macro. The parser expands that macro in place; without it every class loses its first slot.

**One anchor in the brief is one slot off.** `+0x38` is not the child count. `0x00340360`
returns `[this+0x10]`, and `DoCreate` (`0x00194850`) stores its first argument, the parent, at
`this+0x10`; so `+0x38` is `GetParent`. The count is at `+0x40`: `0x00350180` returns
`[[this+0xC]+4]`, the length of the child container that `GetItem(int32)` indexes. The
`gui_window_child_count` row in `known_symbols.csv` (VA `0x00340360`) is therefore wrong and
should be retired when someone owns that decision; this pass did not rewrite it.

## Agreement

Scored over the 1,014 role-labelled rows. Agreement means the declared method at that slot, or
the method its callee body demonstrably implements, does the operation the role names.

| role | rows | agree | disagree | class not resolvable |
|---|---|---|---|---|
| class_descriptor | 225 | 156 | 0 | 69 |
| class_name | 225 | 156 | 0 | 69 |
| delete_this | 225 | 156 | 0 | 69 |
| child_count | 80 | 0 | 69 | 11 |
| child_at | 80 | 69 | 0 | 11 |
| find_descendant | 80 | 69 | 0 | 11 |
| find_child_by_class | 80 | 0 | 69 | 11 |
| apply_window_properties | 19 | 15 | 0 | 4 |
| **total** | **1,014** | **621** | **138** | **255** |

That is 61.2% of all role rows and 81.8% of the 759 rows whose class has a usable header.
"Class not resolvable" means the class has no definition in the source tree (41 classes) or
inherits from more than one base, which adds a second vtable this alignment cannot model
(28 classes).

Per class, the pattern is flat: 54 classes score 5 agree and 2 disagree, 15 score 6 and 2
(the extra one is `apply_window_properties`), 87 non-window classes score 3 and 0 on the
base-object roles alone. Only `CMWnd_Starview` differs, because it descends from
`CReferenceCount` and has six slots.

The 138 disagreements are two labels, not scattered errors:

- **`child_count` (69 rows).** The label sits at `+0x38`, which is `GetParent`. The real count
  is `GetNumItems` at `+0x40`. A caller reading `+0x38` as a loop bound gets a pointer, which is
  why `0x00195980` looks odd below.
- **`find_child_by_class` (69 rows).** The slot `+0x60` is `0x00195980`; no CMWnd virtual in the
  2006 header walks children by class name. The closest declarations are `GetItem`/`FindItem`,
  and neither fits the body.

`child_at` counts as agreement because `+0x44` does hold a `GetItem`; the body shows it is the
`CStr` overload, so the CSV's "child at index" evidence describes the wrong key, not the wrong
method.

## Drift between the 2006 source and the 2004 binary

Four kinds, all reproducible from `--drift CMWnd`.

**1. The GetItem and FindItem overloads are in the opposite order.** The 2006 header declares
`GetItem(int32)`, `GetItem(CStr)`, `FindItem(CStr)`, `FindItem(CMWnd*)`. The binary holds
`GetItem(CStr)` at `+0x44` (`0x00194690` loops the children comparing each child's `m_ID` at
`+0xA8`), `GetItem(int32)` at `+0x48` (`0x00194680` indexes the array at `[[this+0xC]+0x18]`),
`FindItem(CMWnd*)` at `+0x4C` (`0x00194750` compares pointers), `FindItem(CStr)` at `+0x50`
(`0x001946F0` compares `this->m_ID`). Order alone would swap two pairs; the bodies do not.
`known_source_slots.csv` names them from the bodies and records the header line of the matching
overload, not of the slot's declared neighbour.

**2. Four `Evaluate*` methods became one.** At `+0x5C` the table jumps from declared slot 22 to
slot 26. `0x001949E0` fills a `CMWnd_Param` from the registry: its body references `CLASSNAME`
(0x4FA040), `POS` (0x4FC4D8), `BUTTONDESC0`-`3`, `BLOCKSLOADINGSCREEN`, `INTERACTIVE` and
`CHILDFOCUSWRAP`, and makes 149 calls. That is `EvaluateKeyOrdered` (declared at
MWindows.h:405); `EvaluateKey`, `EvaluateRegisty` and `EvaluateByKey` have no slot in the 2004
build.

**3. Signatures changed under the same names.** `ProcessKey` takes 1 argument in the binary and
2 in the header; `ProcessCursor` takes 1 and 3; `GetFont` takes 2 and 1; `GetAbsOrigo` has no
slot at all, which is where the drift goes from three slots to four. A param-count mismatch is
why those slots are not named even though the order around them is exact.

**4. Table lengths differ.** CMWnd's table holds 71 slots; the header declares 75 (6 base plus
69 after the destructor and `OnPaint` reuse base slots). The tables of the 80 window classes
run from 71 to 87 slots against declarations of 75 to 88; `CMWnd_Starview`, which descends from
`CReferenceCount` rather than `CMWnd`, has six. Nothing in the binary marks the end
of a table except a null dword, so a class whose 2004 shape differs loses or gains slots at the
tail, not at the head.

The tail of CMWnd is a warning about order-only naming: slot 70 (`+0x118`) maps by position to
`DoModal`, but its body detaches the window from its root and clears `m_bQuit` and `m_ExitCode`,
which is a destroy path. The last four slots are therefore emitted as medium at best, and most
of them are dropped.

**One slot is unresolved rather than drifting.** `+0x60` (`0x00195980`) reads its receiver from
the stack rather than `ecx`, calls `+0x38` as a loop bound and `+0x44` with an index, then reads
a name through `+0x158` and compares it with `CMWnd_`. If `+0x38` is `GetParent` and `+0x44` is
the `CStr` overload, that call sequence cannot work, so either the generated C mis-assigns the
argument slot or the function is dead code left from an earlier build. It is rejected either
way, and the `gui_child_window_find_by_class` row stands as an observation, not a name.

## The ten strongest new names

Bodies read in `src/recomp/gen`, declarations in `MWindows.h`. Seven of the ten were appended to
`known_symbols.csv`; three already had a row (`0x00194690`, `0x00194750`, `0x00340360`). The
appended set carries one more, `0x00193D50` / `cmwnd_fetch_input`, which is outside this table.

| VA | name | evidence |
|---|---|---|
| `0x00350180` | `cmwnd_get_num_items` | returns `[[this+0xC]+4]`, the child count, nothing else |
| `0x00194680` | `cmwnd_get_item_at` | returns `[[[this+0xC]+0x18]+i]` |
| `0x00194690` | `cmwnd_get_item_by_id` | loops the children comparing `child->m_ID` at `+0xA8` |
| `0x001946F0` | `cmwnd_find_item_by_id` | compares `this->m_ID`, returns `this`, else recurses |
| `0x00194750` | `cmwnd_find_item` | pointer compare, then recurses through the children |
| `0x00194850` | `cmwnd_do_create` | stores arg 1 at `this+0x10`, arg 3 at `+0xA8`, copies style/status/rect |
| `0x001948E0` | `cmwnd_do_destroy` | clears the `0x80` status bit, walks the children, clears the parent link |
| `0x00340360` | `cmwnd_get_parent` | returns `[this+0x10]`; blocked by the existing `gui_window_child_count` row |
| `0x00194150` | `cmwnd_add_child` | inserts into the container at `this+8` |
| `0x00194310` | `cmwnd_remove_child` | scans the container at `this+0xC` for the argument |

A confirmation from outside the window tree: `CRPG_Object` (`WRPGCore.h:184`) declares
`OnProcess` and `PreProcess` as two virtuals that both `return false`, and the table gives both
`+0x3C` and `+0x40` the same VA `0x000F8570`. `OnDuplicate` and `AddDesc` are both `{}` and
share `0x00050610`. Identical inline bodies fold to one address, which is why repeated VAs in a
table are evidence of a default body, not of a mis-read table.

## What cannot be aligned

- **41 classes have no definition** in the source tree, only a name in the image:
  `CConsole`, `CRenderContextXbox`, `CSoundContext_Xbox`, `CSystemWin32`, `CInputContext_XTL`,
  `CTextureContainer_*`, and 15 `CXR_Model_*` classes. Their slots keep an offset.
- **28 classes use multiple inheritance** (`CRPG_Object_Gun`, `CMWnd_CubeCommonLayout`,
  `CTextureContainer_EnginePortals`, …). A second base means a second vtable; this alignment
  models one.
- **Anything past the first drift point.** For CMWnd that is `+0x5C`; the rows beyond it are
  emitted as `medium` only when no table slot was skipped and the gap is two declared methods or
  less, and dropped otherwise. Medium means "the order fits, the body was not read".
- **Slots with no declared method at all**, such as `+0x60`, and the whole class-local range of
  tables that are longer than their 2006 declaration (`CWClient_Mod` has 373 slots against a
  declaration of 319).
- **Non-window classes are weaker evidence.** The alignment is only as good as the prefix: for
  the window tree the six base slots are pinned by bodies, for a `CXR_*` class they are pinned
  only by the shared `MRTC_*` functions. Rows from those classes are emitted, but `high` there
  means "identity index and matching argument count", nothing more.

## Files

- New: `tools/function_names/source_slots.py`. Parses the class declarations, resolves
  overrides by name and parameter types, expands `MRTC_DECLARE`, and aligns each table to its
  declaration with a monotone DP over argument counts. Needs only the standard library.
  `--source` points at the tree; `--report` prints the score, `--drift <class>` prints the
  slot-by-slot alignment, `--missing` lists unusable classes, `--write` writes the CSV.
- New: `tools/function_names/known_source_slots.csv`, 2,374 rows,
  `class,slot_offset,method,source_file,source_line,confidence,evidence` — 1,903 high, 471
  medium, 150 classes. `source_file` is relative to the source root; no source text is copied.
- Changed: `tools/function_names/known_symbols.csv`, eight rows appended, 75 in all, no duplicate
  VAs or names, still seven fields per row.
- Not touched: `src/`, `src/recomp/gen/`, `known_vtables.csv`, `known_fields.csv`,
  `field_map.py`, the dumps, and the source tree.
- `REPO_MAP.md` still predates `source_slots.py`; the brief keeps it read-only, so it stays
  stale until someone runs `scripts/gen_repo_map.py`.

## Checks

```
python3 tools/function_names/source_slots.py --report
python3 tools/function_names/source_slots.py --write
python3 tools/function_names/name_from_profile.py --control dump.1.txt --action pause=dump.2.txt …
```

The parser still reports 548 pause, 442 move, 449 interact and 818 attack functions; seeded rows
rise to 26, 12, 9 and 24. `known_source_slots.csv` parses as 2,375 lines of exactly seven fields
with no duplicate `(class, slot_offset)` pair. Line numbers were spot-checked against the header
they name: the four overloads land on `MWindows.h:390`, `389`, `392` and `391`, and
`CMWnd_CenterImage` `+0x14` points at its own `OnPaint` override in `MWinCtrlMod.h:537`, not at
the base declaration.

## Correction, 2026-12-05

The prefix solve above assumes `+0x38` is `GetParent` because that is the ninth declared virtual.
The caller says otherwise. `gui_child_window_find_by_class` (`0x00195980`) reads `[ebx] + 0x38`,
compares the result with a loop index held in `esi`, and then calls `+0x44` with that index to
fetch a child (`recomp_0020.c:22131-22145`). A parent pointer cannot be a loop bound. The body at
`0x00340360` returns `[this+0x10]`, and `DoCreate` stores its parent argument there, so the field
is a parent field while the virtual at `+0x38` is used as a count.

That means the 2006 declaration order does not line up with this binary at the ninth virtual, and
therefore `P = 6` is a hypothesis confirmed by one anchor (`+0x54` / `DoCreate`) and contradicted
by another (`+0x38`). Two consequences:

- The eight names added to `known_symbols.csv` rest on bodies that match their source
  implementations (add/remove child, do create/destroy, fetch input, item access, item count), so
  they stand on their own; the slot they were assigned to is a separate question.
- The 2,374-row `known_source_slots.csv` is filtered to the 1,098 rows outside the CMWnd family
  (80 classes, 655 of them high confidence) before it is committed. The window rows stay out
  until that family is re-solved from body anchors, because their order drifted before the ninth
  virtual. Regenerate with
  `python3 tools/function_names/source_slots.py --write --exclude-prefix CMWnd`.

A corrected pass should solve the prefix per class family from two body-verified anchors, then
report how far the declaration order survives after that point. For CMWnd the drift starts before
the ninth virtual, so the window family will need its own ordering.
