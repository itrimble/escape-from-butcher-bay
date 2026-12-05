# CWorld_PhysState prefix slots, second pass, 2026-12-05

The first pass left 21 observed VAs unnamed in the 128-slot `CWorld_PhysState` prefix that
`CWClient_Mod`, `CWorld_ClientCore`, `CWorld_ServerCore` and `CWServer_Mod` inherit. This pass
took the 20 slot rows that are still unnamed in `CWClient_Mod` (19 distinct VAs, because
`0x0020E0F0` sits at both `+0x09C` and `+0x15C`) and named 19 of them from the bodies. One is
left open.

| | |
|---|---|
| work list, `CWClient_Mod` prefix rows | 20 |
| distinct VAs | 19 |
| resolved | 19 slots |
| — high confidence | 14 |
| — medium confidence | 5 |
| unresolved | 1 (`+0x084`) |
| rows appended to `known_phys_slots.csv` | 76 (19 slots × 4 classes) |
| `known_phys_slots.csv` rows | 74 → 150 |
| `known_symbols.csv` rows appended | 20 (528 → 548) |
| observed VAs named | 256 → 276 |
| prefix slots still unlabelled + unnamed, per class | 1 / 1 / 0 / 0 |

The last row counts observed prefix entries with no name at all. Two slots of the four-class
block are *not* shared: `+0x080` and `+0x088` hold different VAs in the server tables, and
`+0x09C` does too. Those server VAs are now named as well (see "Beyond the twenty").

## The brief is right about the header and wrong about one body

`WPhysState.h:271` is a full class with 132 virtuals, as the brief says, and the declarations
are the candidate list for every name below. What the brief does not say is that
`+0x04C` (`0x00206790`) *does* have a body. The first pass reported "never emitted by the
recompiler" because it only looked at `src/recomp/gen`. The address is one of the four guest
entries the toolkit lifted by hand, and the body is in `src/recomp_missing_entries.c`
(`Original: 0x00206790 - 0x00206B60 (976 bytes, 260 insns)`), wired into the dispatch fallback
at `src/recomp_manual.c:855`. That is the whole of the first pass's "no body" claim, and it was
the only target in the block that had one.

One thing the brief's warning about order is worth restating: the bodies, not the header, fixed
the order in five places, and in four of them retail is the reverse of the 2006 header.

## Per target

| slot | VA | method | confidence | basis |
|---|---|---|---|---|
| `+0x04C` | `0x00206790` | `world_phys_get_min_max_box_prim` | high | four arguments and an out box; unit matrix with row 3 from the position matrix when `OBJECT_PHYSFLAGS_ROTATION` is clear, prim offset at +6/+8/+0xA rotated by the 3x3 part under `OBJECT_PHYSFLAGS_OFFSET`, then a type switch that writes the box from the model interface, the sphere radius (+0.0001 + 16), the OBB helper pair or ±16. `WPhysState.cpp:195-287`. `+0x048` calls it per prim |
| `+0x080` | `0x002291E0` | `world_phys_message_send_to_object` | high | eight-byte thunk `jmp [eax+0x2C8]`; the server copy `0x0021A280` jumps to `[eax+0x334]`, and `+0x334` is the already-named `cworld_servercore_message_send_to_object` (object index in, dispatch to `[obj+0x60]`, 0 on a null object). `WPhysState.h:404` |
| `+0x084` | `0x000F8570` | **unresolved** | — | see below |
| `+0x09C` | `0x0020E0F0` | `world_phys_object_set_dirty` | medium | five bytes, `xor eax,eax; ret 8`: two arguments, int result always 0. The server tables hold the already-named `cworld_servercore_object_set_dirty` at this slot; `int Object_SetDirty(int, int)` (`WPhysState.h:415`) is the only two-argument int-returning declaration left in that run, and the client keeps no dirty mask. The body alone cannot separate this slot from `+0x15C`: the linker folded the two to one address |
| `+0x104` | `0x0020A450` | `world_phys_object_short_delta_move` | medium | four arguments, fp32: `Object_GetCD` on argument 2, 0.0 on null, slide loop capped at 1.0 with the 0.001f break, local matrix from `pObj+0x68`, delta added to row 3, CInfo flags 0x300, `+0x070` (Phys_MovePosition) up to three times, `+0x10C` (Object_TraceDeltaMove) on failure. `WPhysState_Move.cpp:260-405`. The CSelection and CPotColSet forms differ only in the pointer that reaches `Phys_MovePosition`, which no body shows |
| `+0x114` | `0x0020AFA0` | `world_phys_object_move_physical` | high | four arguments, 7868 bytes: `CalcDestPos` (`0x0020AD70`) twice, `+0x070` three times, `+0x10C`, `+0x054`, `+0x0E0`/`+0x0E4`, `+0x080`/`+0x088`. That call set is `WPhysState_Move.cpp:613-1485`, and `Object_MovePhysical(const CSelection*, int, fp32, CMovePhysInfo*)` (`WPhysState.h:463`) is its only four-argument form |
| `+0x120` | `0x0020DC20` | `world_phys_object_intersect_line` | high | seven arguments: `Object_GetCD(arg1)`, flag filter on `pObj+0x24/+0x26`, stack context, call through `pObj+0x130` slot `+0x54` with `(&context,&CInfo)` or `(…,NULL)`, `0x00312C20` (Improve) and the object index stored at info+2. `WPhysState_Obj.cpp:656` statement for statement |
| `+0x124` | `0x00208320` | `world_phys_get_medium` | high | two arguments: point-sized `CWO_EnumParams_Box` with ObjectFlags 2, EnumerateBox through `this+0x200` into `this+0x4C`, then per prim with type 1 the model interface (`this+0x210` → `[pModel+0x6C]` → Phys_Init → `[physModel+0x9C]`), lowest medium wins. `WPhysState.cpp:982` |
| `+0x128` | `0x00208AC0` | `world_phys_get_mediums_verts` | high | three arguments: enum box from `CVec3Dfp32::GetMinBoundBox` (`0x00133870`), SetAir over every 0x64-byte record (`0x00313C00`), per-prim medium query with the object's move velocity added. `WPhysState.cpp:1100` |
| `+0x12C` | `0x002085E0` | `world_phys_get_mediums_selection` | high | four arguments read as (selection, vertices, count, results): argument 3 is the count, argument 1 goes to `+0x1C0` (Selection_Get) for the int16 list, the per-prim medium query fills the results. `WPhysState.cpp:1045` |
| `+0x130` | `0x002093F0` | `world_phys_intersect_line_two_excludes` | high | seven arguments: finite/1e6 guard, EnumerateLine (`0x00209E00`), loop skipping a candidate equal to *either* of the last two arguments, `+0x120` with a NULL collision info. `WPhysState.cpp:1266` with the trailing default bool dropped |
| `+0x134` | `0x00209200` | `world_phys_intersect_line_exclude` | high | same sweep with a single excluded index, argument 6 passed through as the collision-info pointer. `WPhysState.cpp:1214`, trailing bool dropped |
| `+0x15C` | `0x0020E0F0` | `world_phys_object_is_ancector_of` | medium | five bytes, `xor eax,eax; ret 8`: two arguments, int result always 0. The slot is fixed by five neighbours read here: `+0x148` returns the int16 at `pObj+0x12A`, `+0x14C` at `+0x12C`, `+0x150` at `+0x12E`, `+0x154` walks `+0x12A` counting, `+0x158` compares `pObj+0x128` with its first argument (IsParentOf). Next declaration is `Object_IsAncectorOf` (`WPhysState_Obj.cpp:879`) |
| `+0x164` | `0x0020E1E0` | `world_phys_selection_alloc` | medium | no arguments: assert index+1 < 16, clear the int32 at `this+0xD4+index*4` (the count of the new selection, counts start at `0xD0`), store and return index+1. No 2006 declaration matches; retail indexes a fixed 16-deep selection pool. `0x0020F1D0` uses it to open a scratch selection |
| `+0x168` | `0x0020E230` | `world_phys_selection_free` | medium | no arguments: assert index+1 > 0, decrement `this+0x110`, return the new top. The arrays are left alone, so it releases the top of the pool `+0x164` allocates |
| `+0x17C` | `0x0020E4E0` | `world_phys_selection_add_class_name` | high | two arguments: class name → id through `this+0x210` slot `+0xAC`, then forward (selection, id) to `+0x180`, the already-named int form. `WPhysState_Selection.cpp:115` |
| `+0x184` | `0x0020E510` | `world_phys_selection_add_bound_sphere` | high | four arguments (selection, flags, centre, radius): min = centre − radius, max = centre + radius, disabled-linkage member at `this+0x1B2` saved and the object re-enabled (`+0xFC`) then disabled (`+0xF8`), hits through `+0x170` or bulk copy. `WPhysState_Selection.cpp:151` |
| `+0x188` | `0x0020E6E0` | `world_phys_selection_add_bound_box` | high | four arguments (selection, corner, flags, corner): both corners into the enum box, same linkage dance, then the element-count branch that copies in bulk or adds through `+0x170`. `WPhysState_Selection.cpp:210` |
| `+0x194` | `0x0020EB00` | `world_phys_selection_add_intersection` | high | three arguments: zero prim count returns, box seeded with 0xFFFF and filled through `+0x048`, linkage dance, skip the state's exclude index (`state+0x1A`), skip objects whose flag masks miss both state flag words, add each `+0x05C` (Phys_IntersectStates) hit. `WPhysState_Selection.cpp:333` |
| `+0x1C0` | `0x0020F170` | `world_phys_selection_get` | high | two arguments: assert 0 ≤ index ≤ `this+0x110`, write the selection's int16 list (pointer at `this+0x54+index*8`, field `+0x18`, or NULL) and return the count at `this+0xD0+index*4`. `WPhysState_Selection.cpp:604` does exactly that |

## The six slots the brief named

The brief singled out `+0x04C`, `+0x080`, `+0x084`, `+0x09C`, `+0x104` and `+0x1C0`. Five are
resolved above. `+0x084` is the one left open, and it is left open for a new reason, not the
old one.

### `+0x084` stays unresolved

There are only three message slots between `Selection_GetArray` at `+0x07C` and
`Object_HeapSize` at `+0x08C`, and the server thunks fix two of them: `+0x080` jumps to
`[eax+0x334]` (the named `cworld_servercore_message_send_to_object`) and `+0x088` jumps to
`[eax+0x348]` (the named `cworld_servercore_message_queue_flush`, whose entry takes no arguments
and drains the queue through `+0x334`). So `+0x084` holds either `Phys_Message_SendToSelection`
or `Phys_MessageQueue_SendToObject`, and the 2006 header declares four message virtuals where
retail has three.

The two readings still both fit:

- **SendToSelection (void, message + selection).** The server copy at `+0x084` is `0x00212A10`:
  it copies the whole `CWObject_Message` into a local, then calls `0x00213110(&copy, argument2)`
  with `this` bound to `[this+0x28C]`, and passes the callee's result through. A message
  broadcast to a selection reads that way.
- **Queue_SendToObject (bool, message + object index).** The client copy is `0x000F8570`,
  `xor al,al; ret 8`. `xor al,al` rather than a bare `ret` is how this compiler returns `false`
  from a bool function; the client's `+0x088` Flush is a bare one-byte `ret` because it returns
  void. A client with no message queue returns `false` ("not full") and flushes nothing, which
  explains both stubs at once. Under this reading the dropped declaration is SendToSelection.

Both arguments have a hole: the server implementation returns void (so SendToSelection), but
the client stub is bool-shaped (so Queue_SendToObject), and the name
`cworld_servercore_message_send_to_selection` already in `known_symbols.csv` for `0x00212A10`
was written by an earlier pass from an argument I cannot re-check. What would settle it: the
class of the member at `[this+0x28C]` — a queue object takes (message, object index), a
broadcast helper takes (message, selection) — or a caller that tests the bool result of
`+0x084` or passes it a `CSelection`.

## Beyond the twenty

Four slots in the block are not shared by all four classes, and two of them were unnamed
observed VAs outside the work list:

| slot | client | server | note |
|---|---|---|---|
| `+0x080` | `0x002291E0` | `0x0021A280` | both forwards to the class's own send-to-object |
| `+0x084` | `0x000F8570` | `0x0021A290` | open |
| `+0x088` | `0x003DAE40` | `0x0021A2A0` | Flush; the client's is a bare `ret` |
| `+0x09C` | `0x0020E0F0` | `0x00215AB0` | SetDirty; the client's is a return-0 stub |

`0x0021A280` and `0x0021A2A0` were observed and unnamed, so they were added as
`world_phys_message_send_to_object_thunk` and `world_phys_message_queue_flush_thunk` (the
`_thunk` suffix because the method name is already carried by the client VA). That closes the
server prefix: `CWorld_ServerCore` and `CWServer_Mod` now have no observed unnamed prefix slot.

Two existing rows disagree with what the bodies show, and both are outside this pass's write
scope:

- `0x003DAE40` is in `known_symbols.csv` as `cworld_servercore_world_init_players`, but it sits
  at `+0x088` in both client tables and is a bare `ret`: it is `Phys_MessageQueue_Flush`. The
  name looks like a mis-assignment from an earlier pass.
- The new symbol for the four-argument box builder is `world_phys_get_min_max_box_prim` because
  the three-argument form at `+0x048` already holds `world_phys_get_min_max_box`; the source
  declaration for both is `Phys_GetMinMaxBox`.

## What the bodies say about the retail API

The header's parameter types do not survive into this build, and three separate findings show
it:

1. **Selections are pool indices.** Every `Selection_*` body takes an int index, asserts it
   against `this+0x110`, and reaches the list through `this+0x54+index*8` and the count through
   `this+0xD0+index*4`. That is why `+0x164`/`+0x168` exist at all: they push and pop scratch
   selections on a fixed 16-deep pool. `0x0020F1D0` (`+0x1C4`, `Selection_GetSingleClass`) is the
   proof: it allocates a scratch selection, adds a class by name (`+0x17C`), reads the array
   (`+0x1C0`), picks `pRet[min(int(Random*n), n-1)]` — the 2006 body at
   `WPhysState_Selection.cpp:622` verbatim — and frees the scratch slot.
2. **Overload pairs are in retail order, not header order.** `GetMinMaxBox` (three-argument
   first), `GetMediums` (vertices at `+0x128`, selection at `+0x12C`), `IntersectLine` (two
   excludes at `+0x130`, one at `+0x134`), `AddClass` (name at `+0x17C`, int at `+0x180`). All
   four are the reverse of `WPhysState.h`, which repeats the earlier pass's finding for
   `Object_SetVelocity`.
3. **Two IntersectLine overloads lost their trailing `bool _bUseVisBox`.** Both exclude forms
   are seven arguments here (`ret 28`), and the body stops at the collision-info or the second
   exclude. Likewise `Object_IsAncectorOf` and the client's `Object_SetDirty` return constants
   because the client has no hierarchy and no dirty mask to report.

## The strongest five

1. **`+0x04C world_phys_get_min_max_box_prim`** (`0x00206790`). The first pass called this
   impossible, and it is the hinge of the `+0x048` chain: the three-argument form at `+0x048`
   calls this slot once per prim with `(state, prim, pos, box)`, and the body is
   `WPhysState.cpp:195-287` statement for statement — the rotation-flag matrix seed, the offset
   rotation, the model interface walk, the sphere radius plus 16, the OBB pair, the ±16 point
   box. Nineteen bytes of it are the only reason `+0x048` was nameable at all.
2. **`+0x120 world_phys_object_intersect_line`** (`0x0020DC20`). Seven arguments, the two flag
   words filtered against `pObj+0x24/+0x26`, the stack context, the runtime-class table at
   `pObj+0x130` slot `+0x54`, `Improve` and the object index write. `WPhysState_Obj.cpp:656-702`
   in the same order, including the `_pCollisionInfo` NULL branch that returns the raw result.
   It also fixes `+0x130` and `+0x134`, which call it per candidate.
3. **`+0x1C0 world_phys_selection_get`** (`0x0020F170`). Two arguments, the two bounds asserts,
   the NULL list write, the count return — and then dead bytes that are the head of the next
   entry, `Selection_GetSingleClass`, with its `Random*n` clamp. A pair of functions that agree
   with `WPhysState_Selection.cpp:604` and `:622` line for line is as close to a two-sided proof
   as this pass got, and it is what makes the scratch-selection reading of `+0x164`/`+0x168`
   safe.
4. **`+0x080` and `+0x088`, the message block** (`0x002291E0`, `0x003DAE40`, `0x0021A280`,
   `0x0021A2A0`). The server thunks land on functions an earlier pass had already named, so the
   block reads SendToObject, `<contested>`, Flush without a body of its own being needed. It
   also shows the first pass's table of "21 unresolved" was one slot too generous: the block is
   three slots, not four, and that is why `+0x084` has two declarations to choose from and no
   ordinal to break the tie.
5. **`+0x194 world_phys_selection_add_intersection`** (`0x0020EB00`). The first pass could not
   separate `Selection_AddBoundBox` from `Selection_AddIntersection` here. Arity does it: three
   arguments, a matrix and a physics state, and the body's exclude index, flag-pair filter and
   `Phys_IntersectStates` call are `WPhysState_Selection.cpp:333-410` in order. `AddBoundBox` is
   the four-argument `+0x188` with two corner vectors.

## Verification

`python3 tools/function_names/coverage.py`

```
  total recompiled functions : 24912
  observed (five dumps)      : 2871  (11.52% of total)
  named                      : 276  (9.61% of observed)
    symbol rows in the table  : 548  (272 name functions the dumps never saw)
  rejected                   : 2595  (90.39% of observed)
  named + rejected == observed: True
  vtable slots               : 12035
    labelled                 : 1883  (15.65%)
  reconciliation             : OK
```

`--check` exits 0; `--audit-disposition` PASS (2871 rows, 276 named, 2595 rejected, no
duplicate, no unassigned); `--audit-classes` PASS; `--audit-csv` PASS;
`--audit-parser` prints `pause 548, move 442, interact 449, attack 818` and PASS;
`python3 -m unittest discover -s tools/function_names/tests` runs 14 tests OK.

The disposition table was regenerated from `known_symbols.csv` with the module's own
`build_dispositions` and `reconcile` (reconcile `(True, 'ok')`), without `--write`, because
`--write` also rebuilds `known_classes.csv` from the retail image.

Shapes: `known_phys_slots.csv` 150 rows, 7 fields, no short row, no duplicate
`(class, slot_offset)`; `known_symbols.csv` 548 rows, 7 fields, no short row, no duplicate VA.
Every VA in the new rows is a function start in `name_from_profile.load_functions()` with one
exception: `0x00206790` is a guest entry point that lives in `src/recomp_missing_entries.c`
(and in the dispatch fallback at `src/recomp_manual.c:855`), and `load_functions()` indexes only
`src/recomp/gen`, so it cannot see the start. The body, the entry list in
`tools/lift_missing_entries.py` and the dispatch table all agree it is a start.

Per class after this pass (`known_phys_slots.csv` rows / 128 prefix slots, and observed prefix
entries with no name):

| class | rows | observed prefix slots | unlabelled and unnamed |
|---|---|---|---|
| `CWClient_Mod` | 37 | 55 | 1 (`+0x084`) |
| `CWorld_ClientCore` | 37 | 54 | 1 (`+0x084`) |
| `CWorld_ServerCore` | 38 | 54 | 0 |
| `CWServer_Mod` | 38 | 54 | 0 |

`coverage.load_slot_coverage()` now lists `known_phys_slots.csv` in `SLOT_TABLES`, so these rows
are part of the 1883-of-12035 labelled figure, unlike at the time of the first pass's note.
