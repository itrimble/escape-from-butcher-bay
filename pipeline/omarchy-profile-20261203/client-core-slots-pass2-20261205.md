# CWorld_ClientCore slots, pass 2: the copy test and the class's own tail, 2026-12-05

The brief expected the server-core method to finish the client: copy a label wherever the same function
address sits at the same offset in both tables. The client's table does carry 104 of the base's 128 prefix
addresses byte for byte, but only **20** of its 119 unlabelled slots have a labelled server twin at that same
address. What finished the pass was the server work's other half: 43 bodies read against `WClient_Core.h`,
`WPhysState.h` and the 2006 implementations, most of them pinned by which sibling slot they call.

| | |
|---|---|
| `CWorld_ClientCore` slots | 319 |
| labelled | 265 (was 200) |
| — high | 150 |
| — medium | 75 |
| new rows this pass | 65 (35 high, 30 medium) |
| copied from `CWorld_ServerCore` (identical address) | 20 |
| copied from a `known_symbols.csv` row that names the slot | 2 |
| read from the body | 43 |
| slots labelled per block | prefix 59 → 96 of 128, client block 74 → 85 of 95, core block 67 → 83 of 96 |
| observed slot entries | 139 |
| — labelled | 135 (was 129) |
| — still unlabelled | 4 |
| `known_symbols.csv` rows appended | 0 |

## The copy test paid 20, and the reason is in the tables

Of the 119 unlabelled slots at the start of this pass:

- **20 have the same address in `CWorld_ServerCore` at the same offset, and that row is labelled.** Twelve of
  them are the `+0x1D0..+0x1FC` debug-render run (`+0x1D0` `Debug_GetWireContainer` and the eleven
  `Debug_Render*` wrappers at `0x00209720..0x00209970`); the other eight are `+0x034` `World_GetSceneGraph`,
  `+0x040`/`+0x044` `Phys_SetDirtyMask`/`Phys_GetDirtyMask`, `+0x074` `GetMovementBounds`, `+0x094`
  `Object_GetWorldspawnIndex`, `+0x0E8`/`+0x0F0` `Object_AddVelocity`/`Object_AddRotVelocity` and `+0x0F4`
  `Object_AccelerateTo`. The prefix is 128 slots long in both tables and 104 addresses agree exactly, so an
  identical address is an identical body at an identical offset and the label transfers with it.
- **39 more prefix addresses are shared but the server row is unlabelled too.** A copy of an unlabelled row is
  nothing, so these are the server pass's own unresolved `CWorld_PhysState` groups. Nine of the 39 were still
  worth reading and are now labelled from their bodies (`+0x0F8`, `+0x0FC`, `+0x100`, `+0x108`, `+0x10C`,
  `+0x110`, `+0x118`, `+0x11C`, `+0x138`); the other 30 keep the server's reasons, re-read and restated below.
- **10 prefix addresses differ** (`+0x060`, `+0x068`, `+0x06C`, `+0x078`, `+0x07C`, `+0x08C`, `+0x090`,
  `+0x0A0`, `+0x13C`, `+0x1CC`). These are the client's `CWorld_PhysState` overrides. They cannot be copied —
  different body, different address — but nine of them were read, and the client's own header names the exact
  override set, which is what made the reads short.

So the copy test is not the lever here. It is 20 rows, and 12 of those are one debug-render run.

## The prefix: the override run closes by slot identity plus body

`WClient_Core.h:460-468` lists the client's `CWorld_PhysState` overrides in order: two `Phys_IntersectWorld`,
`Phys_SetPosition`, two `Phys_MovePosition`, `GetMovementBounds`, `Selection_GetArray`. That is **seven**
declarations and the table has exactly seven consecutive slots at `+0x060..+0x07C` whose addresses differ from
the server's. The correspondence is one to one, and each body matches the arity of its declaration.

What settles the overload question is a call inside the block rather than the declarations:

- `+0x068` `Phys_SetPosition` calls the table's `+0x064` slot, and `Phys_SetPosition` takes a `CSelection`. So
  `+0x064` is the CSelection `Phys_IntersectWorld` and `+0x060` — nine arguments, the only other candidate — is
  the `CPotColSet` one. This is the same discriminator the server pass applied at the same offsets, arrived at
  from the client's own body.
- `+0x06C` `Phys_MovePosition` calls `+0x060` and `+0x054`; its twin `+0x070`, already labelled, calls `+0x064`
  and `+0x054`. The pair differs only in which intersect body it uses, so `+0x06C` is the `CPotColSet` overload.
- `+0x078` `GetMovementBounds` fetches the object through `Object_GetCD` and runs the `+0x048` box walk, which is
  the int-index overload; `+0x074`, copied from the server, is the `CWObject_CoreData*` one. The client header
  declares exactly one `GetMovementBounds` and it takes an int.

## The strongest find: the linkage pair the server pass misread

`+0x0F8` and `+0x0FC` are shared addresses — the same bodies in both tables — and the server pass left both
unlabelled, judging that "`+0x0F8` sets bit `0x40` of `obj+0x134` and `+0x0FC` tests `0x40` and clears `0x80`
there, which is not the `DisableLinkage`/`EnableLinkage` pair the 2006 source shows (that pair sets and clears
one bit and stores `m_iObject_DisabledLinkage`)".

The 2006 source does store the index. `WPhysState_Obj.cpp:622`:

```c
CWObject_CoreData* pObj = Object_GetCD(_iObj);
if (pObj) { pObj->m_ClientFlags |= CWO_CLIENTFLAGS_NOHASH; }
m_iObject_DisabledLinkage = _iObj;
```

`0x0020DB90` is that, statement for statement: `Object_GetCD` through `+0x090`, `pObj+0x134 |= 0x40`, then a
16-bit store of the argument at `this+0x1B2`. And `0x0020DBC0` is `Object_EnableLinkage`: test `0x40` and bail,
clear `0x40` and `0x80`, re-insert through the space enum on the hashed path, then `this+0x1B2 = 0`. The pair is
`Object_DisableLinkage` / `Object_EnableLinkage` at high confidence, and the two rows are new for the client
table. The server table still has both slots unlabelled; whoever runs the server tail should copy these.

## The twin-body trick, `+0x100..+0x11C`

Six slots in the middle of the prefix carry bodies that are byte-for-byte the same length as a labelled sibling
and differ only in which slot they call. That makes the pair self-describing:

- `0x00209E90` (`+0x100`) and the labelled `0x0020A450` (`+0x104`, `Object_ShortDeltaMove`, indexed at
  `WPhysState_Move.cpp:260`, the CSelection overload) are both 1,465 bytes and 295 instructions. The first calls
  `+0x06C` and `+0x108`; the second calls `+0x070` and `+0x10C`. So `+0x100` is the `CPotColSet`
  `Object_ShortDeltaMove`, `+0x108` is the `CPotColSet` `Object_TraceDeltaMove` and `+0x10C` the CSelection one.
- `+0x108` and `+0x10C` both hold `0x0020AA10`, nine bytes: `fld [0x518F18]; ret 12`. Both `TraceDeltaMove`
  overloads compile to a constant-float returner in this build, so the slot, not the body, decides which
  overload each is — the same reason the server pass marked its shared-body `Culled` pair medium.
- `+0x110` reads the object and tail-calls `+0x114`, which is the labelled `Object_MovePhysical` at
  `WPhysState_Move.cpp:613`, the CSelection overload. A forwarder that fetches the object and calls the
  CSelection overload is `Object_MovePhysical(int)`, `WPhysState_Move.cpp:1487`.
- `+0x118` then calls `+0x110` and `+0x11C` calls `+0x118`, which is `Object_MoveTo` and `Object_MoveTo_World`
  in order, both with the 2006 arity of three arguments.

## The tail: the demo block resolves from its callers, not its own bodies

Eight slots read as `Demo_*` once the call graph inside the table was used, and a ninth as `Execute`:

| slot | method | what pins it |
|---|---|---|
| `+0x3A8` | `Demo_Start` | `m_ClientState` test, `m_RecMode (+0x16FC) = 1`, `m_RecNumMsg (+0x1700) = 0`, then calls `+0x468` and `+0x470` |
| `+0x3AC` | `Demo_Stop` | `m_RecMode` test, `EndEntry(m_RecNumMsg)`, `EndSubDir`, `Close`, `ConOut("Recording ended.")` |
| `+0x3B0` | `Demo_Get` | calls `+0x7C` `World_Close`, `+0x464` and `+0x46C` |
| `+0x3B4` | `Demo_PlayTick` | clears `m_iFrameInHead (+0x820)`/`m_iFrameInTail (+0x824)`, loops on `+0x388 Net_OnMessage` |
| `+0x464` | `Demo_ReadInitialState` | the body `Demo_Get` calls before `+0x46C` |
| `+0x468` | `Demo_WriteInitialState` | the body `Demo_Start` calls, with the `EndEntry`/`EndSubDir` path |
| `+0x46C` | `Demo_ReadMsgStream` | 20 bytes, forwards to `0x0022E740` with `this+0x1704`, which is `m_RecStream` |
| `+0x470` | `Demo_StoreMessage` | writes through `m_RecFile (+0xC48)` and increments `m_RecNumMsg (+0x1700)` |
| `+0x3BC` | `Execute` | `known_symbols.csv` already names `0x003C7F60 cworld_client_core_execute` and records the slot |

`Demo_Start` calling `+0x468` and `+0x470` is the anchor: the 2006 `Demo_Start` ends with
`Demo_WriteInitialState(&m_RecFile)` and `Demo_StoreMessage(Msg, 0)`, and those two slots are the only two the
body calls on `this`. `Demo_Get` calling both `+0x464` and `+0x46C` then separates the reader from the writer,
which the two bodies cannot do on their own — both are one-argument 1,000-plus-byte walks of the object arrays.

The object-management block at `+0x2A8..+0x2C4` fell out the same way. `WClient_Obj.cpp:193-201`
`ClientObject_Create(const char*, const CVec3Dfp32&)` is `if (m_ClientMode == WCLIENT_MODE_MIRROR) return 0;
CMat4Dfp32 Pos; Pos.Unit(); CVec3Dfp32::GetMatrixRow(Pos, 3) = _Pos; return ClientObject_Create(_pClassName,
Pos);` and `0x002269A0` is that body with the identity matrix built on the stack (`0x518EF8` is the diagonal
1.0). That pins `+0x2A8` as the CVec3 overload and `+0x2AC` as the Mat4 one it calls, and `+0x2B0` as
`Object_Destroy` (`WClient_Obj.cpp:203-224`: `Object_GetCD`, `IsClientObject`, heap `FreeID`, `Sound_Kill`,
`Object_Unlink`, `Clear`, `Sound_UpdateObject`, then the array slot cleared to NULL). `+0x2B4`/`+0x2B8` are the
`Object_ForcePosition` CVec3/Mat4 pair — three floats into `pObj+0x98` against `rep movsd` of 16 dwords — and
`+0x2C4` is `Object_Move`, the only 2006 method left between `Object_SetBox (+0x2C0)` and
`ClientMessage_SendToObject (+0x2C8)`, with a body that adds `pObj+0x54..0x5C` to `pObj+0x98..0xA0` and writes
through `+0x2B8`.

## The net, sound and local blocks

- **`+0x390`/`+0x394`/`+0x398` `Net_SetConnection`/`GetConnection`/`GetConnectionStatus`.** `+0x394` is seven
  bytes, `return this+0xB24` — `m_hConnection`, the member the world-slots pass already read at `+0xB24`.
  `+0x390` assigns the `spCNetwork` argument to `+0xB20` through the smart-pointer assignment `0x00015990`,
  stores the int at `+0xB24` and releases the previous pointer through its virtual `+0x10`. `+0x398` tests
  `m_spNetwork` and queries it with `m_hConnection`.
- **`+0x458` `Net_AddIdleCommand`.** Fourteen bytes: tail call to `+0x48C` `Con_Cmd` with the literal 255.
  `WClient_Net.cpp:1080` is exactly `Con_Cmd(255)` with the comment "Adds a dummy cmd 255".
- **`+0x38C` `Net_SetClientVar`.** The slot the world-slots pass already relied on when reading `Con_NetRate`
  (`Net_SetClientVar("RATE", "%d")`); the body assigns into the client registry, sends through `+0x380`
  `Net_PutMsg` and calls `+0x270` `OnRegistryChange`.
- **`+0x310` `Sound_Clean`.** `WClient_Sound.cpp:1085` is three statements — `Sound_KillVoices()`, then destroy
  `m_lTrackingSounds` and `m_lDirectionalSounds` — and the body is `+0x2E4`, then `0x00233650` on `this+0xAD0`
  and `this+0xAC8`. Two member offsets for the two destroyed lists.
- **`+0x364`/`+0x368`/`+0x36C` `Local_PutInMsg`/`GetCmdQueue`/`ClearCmdQueue`.** `+0x368` is seven bytes,
  `return this+0x6F4`; `+0x36C` resets the ring indices at `+0xC/+0x10/+0x14` and zeroes two floats at
  `this+0x6F4+0x20/+0x24`; `+0x364` appends through `0x00225FF0` on the queue at `this+0xA98`. They sit where
  `WClient_Core.h:617-620` declares them, between the labelled `Local_GetOutMsg (+0x360)` and
  `Net_UnpackClientUpdate (+0x370)`.
- **`+0x3C0` `CanRenderWorld`.** `Object_GetCD(Player_GetLocalObject())`, then `m_ClientState == 3`,
  `m_RecMode == 2`, `m_spMapData`, the client-object heap and its count, then true. `WClient_Core.cpp:442` is
  that body and it stops before the trailing `&& !m_Precache` that `CanRenderGame` (`WClient_Core.cpp:427`)
  carries — which is the only difference between the two.

## Two rows that came from the symbol table, and one correction

`known_symbols.csv` already resolved two of the unlabelled slot addresses and recorded the slot in the
rationale. Both are now slot rows:

- **`+0x2A0` `Object_GetFirstCopy`.** `0x00226690` is `wclient_object_get_first_copy` in `known_symbols.csv`,
  high, "heap index plus the copy list at `+0xB18` … Installed at `+0x2A0`". The world-slots pass had read
  this body as `Object_GetFirstClientType` on the grounds that it has no client-object branch. The slot is
  the one `WClient.h:191-192` gives `Object_GetFirstCopy` (immediately after the labelled `+0x29C`
  `Object_Get`), the body subtracts `m_ClientObjectBase` at `+0xB1C`, and the symbol row agrees; the earlier
  reading is superseded.
- **`+0x3BC` `Execute`.** `0x003C7F60` is `cworld_client_core_execute`, high, "SYSTEM.CONSOLE driven through
  slots 0, +0x10 and +0x20 inside an SEH frame. Installed at `+0x3BC`." It is the CSubSystem override at
  `WClient_Core.h:377`.

`+0x090` and `+0x0A0` — the other two observed addresses among the new rows — were already named
(`wclient_object_get_cd` and `world_game_get_object_index`), and those two independent names agree with the
labels this pass put on them.

One row this pass could not reconcile and did not rewrite: **`+0x2A4` already carries `ClientObject_Get`**
(from `WClient.h:194`), but its address `0x0018E970` is a 35-byte body that installs vtable `0x502FD0`,
increments a reference count at `[edi+4]+0x14` and returns a smart pointer — an object constructor, not the
base-relative fetch of `WClient_Obj.cpp:104`. `+0x3C4` (`0x00226640`) is the other single-array fetch, over the
`+0xB0C` heap, and it is the only unlabelled body in the block that could be `ClientObject_Get`; the 2006 order
does hold here (`Object_GetFirstCopy` at `+0x2A0`, `ClientObject_Get` next), which is a second reason to check
that row first next time.

## What is still unresolved: 54 slots in seven groups

1. **`+0x0B8`, `+0x0C8`, `+0x0CC`, `+0x0D0`, `+0x0DC` (5).** The `Object_SetPhysics`/`Object_SetPosition`
   overloads, at the same addresses the server table carries unlabelled. Every body repeats the same three
   calls (`+0x90` fetch, `+0x64` intersect, `+0x54` insert) and the 2004 build has more of them than the 2006
   header names, with arities 6, 2, 2, 3 and 2 that do not line up one for one with three `SetPhysics`, three
   `SetPosition`, two `SetPositionNoIntersection` and `SetVisBox`.
2. **`+0x030` (1).** A two-argument body walking sixteen eight-byte entries at `this+0x50` and writing
   `+0x110`/`+0x114`. No 2006 `CWorld_PhysState` method has that body; `SetMultiThreadState`, the only
   candidate for the slot before `World_GetSceneGraph`, is a one-store setter. A 2004-only virtual.
3. **The object-hierarchy run `+0x13C..+0x198` (13).** `+0x13C` (555 bytes, two arguments, calls the `+0x15C`
   `IsAncectorOf` slot) and its neighbours are two-argument walks of the child/sibling links. The header
   declares nine `Object_*Child`/`GetParent`/`IsParentOf` methods and the bodies repeat; the first-child field
   (`+0x12A`) and the sibling field (`+0x150`) are known but the parent field is not, so `GetParent` cannot be
   told from `IsParentOf` by body, and the 2004 build has more slots here than 2006 declares nine.
4. **`+0x174`, `+0x19C`, `+0x1A0` (3).** All three hold `0x003EB340`, the 140-line `Error` raiser that
   `CTextureContext +0x048`, `CWorld_ClientCore +0x2C0` and `CMWnd +0x020` also install. This is almost
   certainly the "not fully implemented" `Selection_RemoveOnXxxx` family the header warns about, but three
   identical bodies cannot say which three.
5. **The selection run `+0x1A4..+0x1C8` (9).** Bodies of 46 to 250 bytes that walk the selection arrays at
   `+0x210`; the arity pattern (2, 2, 2, 2, 2, 2, 1, 3) does not pin which nine of the 25 `Selection_*`
   methods they are, and the labelled `+0x1C0` `Selection_Get` only fixes the end of the run.
6. **The render, comparator and stub tail (12).** `+0x334`/`+0x338` are two `cdecl` four-argument bodies that
   subtract two vectors at `+0x30..0x38`, compare the squared length against `0x519308` and copy a matrix — a
   sort predicate or comparison helper with no 2006 declaration in the render block; `+0x33C..+0x348` read
   `+0xC34`/`+0xC38`/`+0xC3C` and call slots `+0x1C`, `+0x78`, `+0x10`; `+0x3F8`/`+0x3FC` hold the shared
   `0x00050610` (`ret`) and `0x00050600` (`return 0`) stubs, also installed at 469 and 59 other slots; `+0x400`
   holds the 167-table forwarder `0x002F7550`; and `+0x474`/`+0x478`/`+0x47C` are three byte-identical 56-byte
   bodies that differ only in their SEH frame address, so the `Dump*` family cannot be ordered.
7. **Bodies too thin or too generic to name (11).** `+0x2FC` guards on `m_spSound`, tests `Sound_IsActive` and
   walks `m_lspObjects`, against 2006 sound declarations that take 0 or 1 arguments; `+0x34C` is a 1,990-byte
   no-argument body calling ten slots (`+0x10`, `+0x330`, `+0x78`, `+0x20`, `+0x2E4`, `+0xDC`, `+0xA0`, `+0x2C8`,
   `+0x14`, `+0x310`); `+0x358` reads `+0x324` and calls the `ConOut` pair; `+0x378` is the five-byte `return 1`
   shared with 17 tables; `+0x37C` reads a message header at `+0x14` and calls `0x001DA320`; `+0x39C` is
   `return 0`; `+0x3B8` counts the client-object heap and calls `+0x1C0`/`+0xF4`; `+0x3C4` is the second
   single-array object fetch, over the `+0xB0C` heap where `+0x2A0` uses `+0xB18`; and `+0x3E8`/`+0x3EC`/`+0x3F0`
   are three zero-argument bodies around `Render_GUI` that read the camera block at `+0x58..0x74` and call into
   `0x001A1210`/`0x001A25D0`, which is either the camera-velocity pair or `Render_GetViewScaleMultiplier` and
   nothing in the bodies separates them.

Four of the 139 observed slot entries remain unlabelled — `+0x338`, `+0x3F8`, `+0x3FC` and `+0x400` — and all
four are the comparator or a shared stub. The other 50 unlabelled slots never ran behind their vtable in these
five captures.

## Files and checks

- Changed: `tools/function_names/known_world_slots.csv` — 65 rows appended for `CWorld_ClientCore` (394 rows
  in the file, 225 of them client rows), the existing 329 byte-identical. Seven columns,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`; no duplicate `(class, slot_offset)`;
  35 high and 30 medium; the appended block in offset order.
- Not changed: `tools/function_names/known_symbols.csv` — 0 rows. Every observed address among the new rows
  (`0x00226540`, `0x00220ED0`, `0x0020D850`, `0x00212F00`, `0x00209720`) already carries a name, and
  `0x00226690`/`0x003C7F60` already carry the two names used above. The only observed unnamed client address
  left, `0x0022B810` at `+0x338`, is the comparator this pass could not name.
- New: this report.
- Not touched: `src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `known_vtables.csv`, `known_classes.csv`,
  `coverage.py`, the other slot tables, the five dumps and `/tmp/sbengine`.

```
python3 tools/function_names/coverage.py --audit-csv
python3 tools/function_names/coverage.py --audit-parser
python3 tools/function_names/coverage.py
```

The parser still reports **548 pause, 442 move, 449 interact and 818 attack** functions over the five dumps
(`parser audit PASS`); the CSV audit reports `known_symbols.csv` 729 rows and `known_world_slots.csv` 394 rows,
seven fields each, no short row and no duplicate key (`csv audit PASS`). `coverage.py` counts **2,512 of 11,893**
vtable slots labelled (21.12%, up from 2,447), 448 of 2,871 observed functions named, and its reconciliation is
`OK`. The 448 is the committed disposition ledger's own count; this pass did not regenerate it.
`class-status-20261205.csv` still says 200 of 319 for this class, so that snapshot moves with
`coverage.py --write`, which this pass did not run.
`scripts/gen_repo_map.py --check` reports `REPO_MAP.md` up to date — no source file changed.
