# CWorld_PhysState prefix slots from the bodies, 2026-12-05

The four largest remaining families - `CWClient_Mod`, `CWorld_ClientCore`, `CWorld_ServerCore`
and `CWServer_Mod` - all inherit the same 128-slot prefix (`+0x000..+0x1FC`), and the same
function VAs sit at the same offsets in all four tables, so one pass over the bodies names them
everywhere. This pass resolves 21 of the 42 unnamed observed VAs in that block and leaves 21
unresolved with the fact that would settle each.

| | |
|---|---|
| prefix slots per class | 128 |
| work list (observed, unnamed, deduplicated by VA) | 42 |
| resolved | 21 |
| — high confidence | 15 |
| — medium confidence | 6 |
| rows in `known_phys_slots.csv` | 74 |
| — CWClient_Mod / CWorld_ClientCore | 18 / 18 |
| — CWorld_ServerCore / CWServer_Mod | 19 / 19 |
| `known_symbols.csv` rows appended | 21 (507 to 528) |
| observed prefix slots still unlabelled, per class | 34 / 26 / 20 / 20 |

## How the work list was built

`known_vtables.csv` rows for `CWClient_Mod` in the prefix block, kept when the `function_va` is
in `coverage.load_dumps()` and has no row in `known_symbols.csv`, then joined with the rows of the
other three classes and deduplicated by VA. That yields 42 VAs. One of them, `0x00206790` at
`+0x04C`, has no emitted body: the recompiler never wrote a `sub_00206790` and the address does
not appear anywhere in `src/recomp/gen`, so it cannot be named from a body at all.

## Correction to the brief

The brief says the 2006 tree only forward-declares `CWorld_PhysState`. It does not:
`P5/Shared/MOS/Classes/GameWorld/WPhysState.h:271` is a full class with 132 virtual
declarations. What the tree cannot do is fix the *order*. Two overload pairs in the retail table
are in the opposite order to the header, and both were found by body:

| header order | retail order |
|---|---|
| `Phys_GetMinMaxBox(state, prim, pos, box)` then `Phys_GetMinMaxBox(state, pos, box)` (h:372-373) | `+0x048` is the three-argument form (ret 12), `+0x04C` the per-prim form it calls |
| `Object_SetVelocity(CVelocityfp32)` then `Object_SetVelocity(CVec3Dfp32)` (h:448-449) | `+0x0E0` writes the vec3, `+0x0E4` copies the whole 28-byte struct |

There is also a slot-count difference in the message block: the header declares four message
virtuals in the run that ends at `Object_HeapSize` (h:405-408), but the retail table reaches
`Object_HeapSize` at `+0x08C` and `Object_GetCD` at `+0x090` (both pinned), which leaves only
three slots at `+0x080..+0x088` for that run. That is why the zero-returning stub at `+0x084` stays
unresolved below: the ordinal argument that would pick its name does not exist.

Every name in this pass therefore comes from a body fact; the header is used only to supply the
name once the body has fixed the operation, and never to project an offset.

## The strongest ten

1. **`+0x054 Phys_InsertPosition`** (0x00206EF0). Two arguments. It resolves the parent through
   slot `+0x090`, multiplies `m_LocalPos` by the parent matrix (0x00308110) or adds the parent
   position (0x00205230), copies to `m_Pos` at `pObj+0xA8`, copies the same matrix to `pObj+0xE8`
   when client flag 8 is set, fills the absolute box through slot `+0x048`, inserts through the
   space enum at `[this+0x4C]` or removes on flag 0x40, calls slot `+0x09C` (`Object_SetDirty`)
   with `this+0x1F4`, and finishes with slot `+0x050` when `pObj+0x12A` is set. That is
   `WPhysState.cpp:396-447` statement for statement, and it pins three neighbours at once: the
   `+0x048` call passes `(pObj+8, pObj+0xA8, pObj+0x2C)` - exactly the argument order of the
   `Phys_GetMinMaxBox` call at `WPhysState.cpp:437` - and `+0x09C` is already labelled
   `Object_SetDirty` high.

2. **`+0x050 Phys_UpdateTree_r`** (0x00206CB0). Sets bit 0x400 on `pObj+0x134`, clears the same
   bit (`& 0xFFFFFBFF`) before returning, walks the child list that starts at `pObj+0x12A`,
   resolves each child through slot `+0x090`, rebuilds the child's world matrix from the parent
   with 0x00308110 and re-inserts it, then recurses through its own slot `+0x050`. Bit 0x400 is
   `CWO_CLIENTFLAGS_RECURSED` and the body is `WPhysState.cpp:313-393`.

3. **`+0x05C Phys_IntersectStates`** (0x002080C0). Two nested loops over the prim counts at
   `+0x14` of its two phys-state arguments, walking the 12-byte prim array at `+8` and calling
   slot `+0x058` for every prim pair. A double `m_nPrim` loop that calls `Phys_IntersectPrimitives`
   is the whole of `WPhysState.cpp:871`.

4. **`+0x058 Phys_IntersectPrimitives`** (0x00207500). Nine arguments (ret 36). Reads both prim
   arguments at `+2` (`m_PrimType`), rejects when either type is 6, uses the dimensions at
   `+6/+8/+0xA`, calls the pair helper 0x00207070 and takes object positions through
   `+0x0A4/+0x0A8/+0x0AC`. Nine arguments with two `CWO_PhysicsPrim` operands is
   `Phys_IntersectPrimitives` (`WPhysState.cpp:593`), the only 9-argument prim-pair body.

5. **`+0x038 World_CommitDeferredSceneGraphLinkage`** (0x00206610). Returns at once when
   `[this+0x1B8]` is null, walks the deferred-linkage pool (`[this+0x1D4]` first index,
   `[this+0x1E0]` link array, next at `link+8`, terminator -1), calls the scene-graph instance's
   link and unlink slots, clears the pool through 0x00309E50 and ends on instance slot `+0x18`.
   That is `WPhysState.cpp:96` (the null return), `:110` (the link walk) and `:162`
   (`SceneGraph_CommitDeferred`) in order.

6. **`+0x03C World_GetSceneGraphInstance`** (0x00206760). Seven bytes: returns `[this+0x1B8]` and
   nothing else. The `+0x038` body null-tests that same field and then calls the commit on it, so
   this is its getter (`WPhysState.cpp:178`). It is not `m_pSceneGraph`: slot `+0x034`
   (0x00206730) runs the 0x002F3910/0x004252B0 Error path on a null `+0x1B4`, which is `World_GetSceneGraph`
   (`WPhysState.cpp:170`).

7. **`+0x0E4 Object_SetVelocity`** and **`+0x0E0 Object_SetVelocity(CVec3)`** and
   **`+0x0EC Object_SetRotVelocity`** (0x0020D7F0, 0x0020D820, 0x0020D8A0). All three call
   `Object_GetCD` and differ only in what they store at the object: 28 bytes at `pObj+0x44`
   (`m_PhysVelocity` whole: `m_Rot` at +0x44, `m_Move` at +0x54), 12 bytes at `pObj+0x54`
   (`m_Move`), 16 bytes at `pObj+0x44` (`m_Rot`). The three field ranges add up to exactly the
   one struct, so the assignment of names is forced by the sizes, not the header
   (`WPhysState_Obj.cpp:505`, `:532`, `:554`).

8. **`+0x144 Object_GetParent`** (0x0020DFD0). `Object_GetCD`, then 0 when the object is null and
   the sign-extended int16 at `pObj+0x128` otherwise. `pObj+0x128` is the field the `+0x0D8` and
   `+0x054` bodies feed back into `Object_GetCD` as the parent (`WPhysState_Obj.cpp:816`).

9. **`+0x08C Object_HeapSize`** (0x00215910). Returns `[this+0x258]+4` when the array pointer is
   set, else 0. Slot `+0x090` (`Object_GetCD`, already high) bounds-checks the same pointer
   against that length before indexing, and the `+0x180` selection body loops `i <` this value
   and passes every `i` to `+0x090`, which fixes the return as the object count
   (`WPhysState.h:410`).

10. **`+0x180 Selection_AddClass`** (0x0020E450). Returns at once on a zero class, then loops
    `i < Object_HeapSize()` (slot `+0x08C`), `Object_GetCD(i)` and compares the int16 at
    `pObj+0x13C` with the class argument, adding through slot `+0x170` when the selection already
    holds objects and appending directly when it does not. That is `Selection_AddClass`
    (`WPhysState_Selection.cpp:85-112`) line for line, and it pins `+0x08C` and `+0x170` with it.

## The rest of the resolved set

`+0x048 Phys_GetMinMaxBox` (medium) seeds a box from the position matrix row 3 at `arg2+0x30`
(min -8.0, max +8.0 from the constant at 0x5191AC) and unions each prim's box from slot `+0x04C`
into it; the `±8` seed has no 2006 counterpart, which is the only reason it is not high.

`+0x064 Phys_IntersectWorld` (medium, two VAs: client 0x00227760, server 0x00217DE0) rejects a
primless state, builds the swept matrices from the two row-3 vectors at `argument+0x30`, takes
candidates through the selection accessor 0x0020F170 when the index argument is non-negative and
otherwise from the space enumeration, tests each through `+0x048` and writes a three-float normal
to `pObj+0x6C`. The body does not distinguish the `CSelection*` from the `CPotColSet*` overload.

`+0x070 Phys_MovePosition` (medium, two VAs: client 0x00228E00, server 0x00219C10) is the
five-argument move-with-collision body: parent-relative matrix setup, slot `+0x064`, then either a
re-test or a rotation of the velocity at `pObj+0x7C..0x88`, then `m_LocalPos` and `+0x054`. Same
overload caveat.

`+0x0D8 Object_SetPosition_World` (high, 0x0020D6B0) intersects first and then multiplies the
argument by the inverse of the parent's matrix (0x0003DD20, 0x00308110) before storing
`m_LocalPos`. `Object_SetPositionNoIntersection` does the same multiply but never intersects,
which is what separates them.

`+0x0D4 Object_SetRotation` (medium, 0x0020D5D0) copies the caller's matrix, overwrites row 3 with
the object's current world position at `pObj+0xD8`, and only when the object has no parent and
carries flag 1 at `pObj+0x1E` does it call slot `+0x064` on `(Pos,Pos)`; then it stores
`m_LocalPos` and `m_Pos` and calls `+0x054`. The 2006 body stores `m_LocalPos` only.

`+0x098 Object_SetWorldspawnIndex` (medium, 0x0020D160) stores the low 16 bits of its argument to
`[this+0x1B0]`; the neighbouring, unobserved `+0x094` (0x0020D150) is the getter that
zero-extends the same int16 member.

`+0x170 Selection_AddObject` (medium, 0x0020E300) appends the object to the int16 array of the
selection at `this+0x54+index*8` and increments the count at `this+0xD0+index*4`, after asserting
the index against `this+0x110` and the capacity against `this+0x114`.

## Per-class rows

The tables stay per-class because the four classes do not carry the same function everywhere:

| class | rows | offsets |
|---|---|---|
| `CWClient_Mod` | 18 | 0x038, 0x03C, 0x048, 0x050, 0x054, 0x058, 0x05C, 0x064, 0x070, 0x098, 0x0D4, 0x0D8, 0x0E0, 0x0E4, 0x0EC, 0x144, 0x170, 0x180 |
| `CWorld_ClientCore` | 18 | same |
| `CWorld_ServerCore` | 19 | the above, with 0x08C added and 0x070 held by 0x00219C10 |
| `CWServer_Mod` | 19 | same as `CWorld_ServerCore` |

`+0x064` and `+0x070` hold different addresses in the client and server tables, so each class gets
its own row with the VA in the evidence. `+0x08C` is only in the two server tables; `+0x170` and
`+0x180` are the same address in all four.

After the pass, prefix rows labelled per class: `CWClient_Mod` 6 to 24 of 128, `CWorld_ClientCore`
20 to 38, `CWorld_ServerCore` and `CWServer_Mod` 32 to 51. Observed prefix slots with no label:
52 to 34, 44 to 26, 39 to 20, 39 to 20.

## Unresolved

21 VAs, each with two readings that fit or with no readable body.

| VA | slot | why it stays open | what would settle it |
|---|---|---|---|
| `0x00206790` | +0x04C | never emitted by the recompiler; no body exists in `src/recomp/gen` | a recompile that emits the address |
| `0x000F8570` | +0x084 | five bytes, `xor eax,eax; ret 8`, no field access; could be `Phys_Message_SendToSelection` (void) or `Phys_MessageQueue_SendToObject` (bool false) | which of the four 2006 message virtuals retail dropped; a caller that tests the result |
| `0x00209200` | +0x134 | line-versus-object sweep (two vec3s validated for NaN/Inf, Manhattan sum against 0x518FB0, space enumeration, per-candidate call to `+0x120`); one excluded index is compared | whether the argument at `+0x50` is a selection or a vis-box flag, i.e. the caller order in `WPhysState_Move.cpp` |
| `0x002093F0` | +0x130 | same body shape, but two excluded indices are compared | as above; the 2006 third overload is the only one with two excludes |
| `0x00208320` | +0x124 | two arguments, calls 0x0002B9F0/0x001C64E0/0x00313A40/0x00313C00 and slots +0x20/+0x6C/+0x90/+0x9C, reads `this+0x200/+0x210/+0x144` | names for 0x001C64E0/0x00313A40/0x00313C00 |
| `0x002085E0` | +0x12C | four arguments, loops slot `+0x120` after matrix setup, constants 0x518FB0/0x518FE8; `Phys_GetMedium` family or an intersect driver | which argument is the medium descriptor |
| `0x00208AC0` | +0x128 | three arguments, same helper set as `+0x12C` | as above |
| `0x0020A450` | +0x104 | four arguments, returns fp32, moves an object by a delta through slot `+0x070` in a slide loop; arity and argument order (object first) match neither `Object_ShortDeltaMove` (selection first) nor `Object_TraceDeltaMove` (three arguments) | the push order at its call sites |
| `0x0020AFA0` | +0x114 | 7.9 KB, calls 0x00015570/0x000342A0/0x00037570/0x00073ED0 and slots +0x54/+0x58/+0x70/+0x80/+0x88/+0x90/+0xE0/+0xE4/+0x104/+0x10C/+0x110; the `Object_MovePhysical` driver, but its four arguments do not match the three of the 2006 declaration | names for 0x00015570 and the constants at 0x519258/0x5195A4 |
| `0x0020DC20` | +0x120 | seven arguments; per-object swept test used by `+0x124..+0x134`; calls a physics-model object held at `this+0x130` through its slot +0x54 and never touches a declared phys-state member | what class `this+0x130` is |
| `0x0020E0F0` | +0x15C | returns 0 in eax, two arguments, no field access; every two-argument bool in the class fits | a caller that uses the result |
| `0x0020E1E0` | +0x164 | increments `this+0x110` under an assert of 16 and clears `this+0xD4+index*4`; a fixed-size pool allocator, but which pool | the consumer of the `0xD4` array (the `+0x170/+0x180` family uses `0x54/0xD0`, a different pool) |
| `0x0020E230` | +0x168 | decrements `this+0x110` with the same assert; the free half of the pair above | as above |
| `0x0020E4E0` | +0x17C | two arguments; queries a member object at `this+0x210` through its slot +0xAC and forwards to `+0x180` when the answer is positive | what class `this+0x210` is |
| `0x0020E510` | +0x184 | four arguments; int16-array merge into the selection pool with slot `+0x170`; `Selection_AddObjects`, `Selection_RemoveObjects` or `Selection_AddObjectChildren` all fit | which argument is the object list and which is the count |
| `0x0020E6E0` | +0x188 | four arguments; two vec3 arguments, a `+0xFC` call and an int16-array merge, writes `this+0x1B2` | as above |
| `0x0020EB00` | +0x194 | three arguments; seeds an empty box (three int16 -1), fills it through `+0x048`, enumerates and adds matches with flag filtering; `Selection_AddBoundBox` and `Selection_AddIntersection` both fit | whether the int16 at `state+0x1C/+0x1E` is the flags filter |
| `0x0020F170` | +0x1C0 | two arguments; bounds-checked read of two parallel arrays (`this+0x54+i*8` to `+0x18`, `this+0xD0+i*4`), used by `+0x064` as its candidate accessor; could be `Selection_Get` or the pool accessor | the type of the CSelection the 2006 `Selection_Get` takes |
| `0x0021A280` | +0x080 (server) | eight-byte tail jump to `[eax+0x334]`; forwarding thunk | the class at slot +0x334 |
| `0x0021A2A0` | +0x088 (server) | eight-byte tail jump to `[eax+0x348]` | the class at slot +0x348 |
| `0x002291E0` | +0x080 (client) | eight-byte tail jump to `[eax+0x2C8]` | the class at slot +0x2C8 |

## Verification

`python3 tools/function_names/coverage.py`

```
total recompiled functions : 24912
observed (five dumps)      : 2871
named                      : 256   (was 235)
rejected                   : 2615  (was 2636)
named + rejected == observed: True
reconciliation             : OK
```

The dispositions CSV was regenerated from `known_symbols.csv` with the module's own
`build_dispositions` and `reconcile`, without running `coverage.py --write`, because `--write`
also rebuilds `known_classes.csv` from the retail image and that file is out of scope for this
pass.

`python3 tools/function_names/coverage.py --check` exits 0; `--audit-disposition` PASS;
`--audit-csv` PASS; `--audit-parser` prints `pause 548, move 442, interact 449, attack 818` and
PASS; `python3 -m unittest discover -s tools/function_names/tests` runs 14 tests OK.

`known_phys_slots.csv` shape: 74 rows, 7 fields each, no short row, no duplicate
`(class, slot_offset)` key. Every one of the 21 VAs in `known_symbols.csv` is a function start in
`name_from_profile.load_functions()`.

One gap worth recording: `coverage.load_slot_coverage()` reads a fixed list of six slot tables and
`known_phys_slots.csv` is not among them, so the "labelled slots" figure in the coverage report
(1735 of 12035) does not include these 74 rows. Adding the file to `SLOT_TABLES` in `coverage.py`
is a one-line change for whoever owns that module.
