# CWorldDataCore slots from the bodies, 2026-12-05

The largest unlabelled class turned out to be two problems, not one. The first is the 99-slot
row in `known_vtables.csv`: 26 of those entries are not this class's slots at all, they are the
vtables of a member array, of `MRTC_Thread` and of `CReferenceCount`, packed next to it in
`.rdata`. The second is the real table, 73 slots, which labels end to end once the prefix and
the member layout are read off the bodies. All 73 now carry a row: 62 high confidence, 11 medium,
nothing left unresolved. Eight of the twelve observed unnamed addresses are class slots and are
now in `known_symbols.csv`; the other four are neighbours, and forcing names onto them would have
been wrong.

| | |
|---|---|
| rows in `known_vtables.csv` for CWorldDataCore | 99 |
| slots in the table the constructor installs at `0x0050D2F8` | 73 (`+0x000..+0x120`) |
| rows after the table's end (neighbours) | 26 (`+0x124..+0x188`) |
| rows in the new `known_datacore_slots.csv` | 73 of 73 |
| — high confidence | 62 |
| — medium confidence | 11 |
| observed slot entries in the real table | 11 (3 already named, 8 new) |
| observed entries among the 26 neighbour rows | 9 (5 already named, 4 unnameable here) |
| `known_symbols.csv` rows | 725 (717 to 725) |

## The table ends at +0x120

`vtable_map.vtable_slots` reads entries until a dword stops looking like code. Class tables sit
back to back in `.rdata` without a terminator, so that rule walks past the end whenever the next
table starts with code pointers, which is exactly what happens here. Three independent facts put
the end at `0x0050D41C` (`0x0050D2F8 + 0x124`):

- **Slot 0 of the candidate next table returns a foreign descriptor.** `0x0050D41C`'s first
  entry is `0x002EC2F0`, six bytes of `mov eax,0x0053A1FC; ret`, and `0x0053A1FC` is the *CObj*
  descriptor. A class table cannot contain a second `MRTC_GetRuntimeClass` that names another
  class; this class's own slot 0 returns `0x005469BC`.
- **The constructor installs it as a member vptr.** `0x001E9F90` stores `0x50D41C` at
  `this + 0x5C`, which is `m_lClasses`, and `0x50D08C` at `this + 0x64`, which is
  `m_lspResources`. Both are `TArray` template tables; every `TArray` table in this image starts
  with the same four CObj slots (`0x2EC2F0`, `0x00015560`, a destructor, `0x2EC2A0`), which is
  what made the misread convincing.
- **The 32-bit arithmetic agrees.** The 2006 chain declares 80 slots (see below); the 2004 image
  has 73; the seven absent declarations are named in the drift section and account for the
  difference exactly.

`datacore_slots.py --boundary` prints those checks. The 26 neighbour rows, with the object each
belongs to, are in `NEIGHBOURS` in the same script: `+0x124..+0x130` is the four-entry
`TArray<CWD_ResourceClassDesc>` table the constructor installs at `this+0x5C`;
`+0x134..+0x164` is the `MRTC_Thread` table, whose first four bodies return `m_Thread_State`,
`m_Thread_pContext`, `state & 1` and `(state >> 1) & 1` — `Thread_GetState`,
`Thread_GetContext`, `Thread_IsCreated` and `Thread_IsTerminating`, in the order
`MRTC_Thread.h` declares them; `+0x168..+0x178` is the `CReferenceCount` table (descriptor
`0x0053A210`); `+0x17C..+0x188` is the local `CWD_ResourceClassDesc` table (destructor
`0x001F1BF0`, next to this class's own destructor in the same translation unit).

## The prefix, and why the chain does not project

The first eight slots are the chain's fixed prologue, in the order `Mrtc.h` and `MConsole.h`
declare it:

| slot | body | role |
|---|---|---|
| `+0x000` | `mov eax,0x005469BC; ret` | `MRTC_GetRuntimeClass` |
| `+0x004` | `0x00015560`, writes 0 to address 0 | `MRTC_VirtualCheck` |
| `+0x008` | calls `0x001EA1D0`, frees via `0x00307C80` when arg&1 | deleting destructor |
| `+0x00C` | slot 0, then descriptor[0] | `MRTC_ClassName` |
| `+0x010` | slot 0, then slot 8 with 1 | `MRTC_Delete` |
| `+0x014` | eight `RegFunction` triples through `0x003C8E30`, each with a member thunk | `Register` |
| `+0x018` | `SYSTEM.CONSOLE`, `CConsole` descriptor `0x00545B48`, append to console+0x44 | `AddToConsole` |
| `+0x01C` | the same against `0x003D7560` | `RemoveFromConsole` |

`Create` follows at `+0x020`, and its body settles the argument by itself: it builds
`m_lClasses` from the literals `CWRes_DLL`/`DLL` through `CWRes_Model_Glass`/`XGL`, reads
`WORLDPATH`, `CACHEPATH` and the three `SYSTEM.*CONTEXT` keys, and calls slot `+0x018`
(`AddToConsole`, exactly as the 2006 source does).

Past `+0x05C` the declaration order stops being usable, and the two reasons are visible:

- **Overload order differs.** 2006 declares `GetResourceIndex(name, class, map)` before
  `GetResourceIndex(name, map)`, and `GetResource(name, class, map)` before `GetResource(int)`.
  The 2004 table stores them the other way round: `+0x060` is the two-argument index (it loops
  `m_lClasses` comparing three-character prefixes and tail-calls `+0x064`), `+0x068` is
  `GetResource(int)` (lock, bounds check, array element), `+0x06C` is the name-based
  `GetResource` (it calls `+0x064` then `+0x068`).
- **Seven declarations have no slot.** With `CScriptClient` aliased to `NScript::CClient` the
  parser builds the 2006 chain as 80 slots. The 2004 table has 73, and the seven absent are
  `CClient::RegisterToParser`, `CClient::UnRegister()`, `CClient::UnRegister(CContext*)`
  (three slots between `Register` and `AddToConsole`), `ResourceExistsPartial`, `GetResourceList`,
  one of the two world-open methods, and `Con_RS_UpdateRegistry`. That is why the table's
  `Register` is at `+0x014` rather than `+0x020`, and why the offset shift is not constant: it
  is `-0x0C` from `Create` to `AddResource`, then it changes again at the overload block.

## The member check

Offsets cited in the table were read off these bodies, not copied from 2006:

- **`+0x20` is `m_Loader`.** `Resource_Load` (`0x001EF600`) ends in a thiscall on `this+0x20`
  with the resource and `0`, which is `AddToQueue(pRc, 0)`; `Resource_Delete` (`0x001EF460`)
  calls `[this+0x20]+0x1C` with the resource, `RemoveFromQueue`. The constructor stores the
  loader's vtable at `+0x20` and its queue `TArray` at `+0x28`.
- **`TArray` is vptr at X, `m_pData` at X+4, length at `[m_pData+4]`, list at `[m_pData+0x18]`.**
  `AddWorldPath` (`0x001EA470`) passes `this+0xA0` to the insert helper and reads `[+0xA4]` for
  the header; `GetBasePath` (`0x001EE750`) loads `[+0xA4]`, then `[header+0x18]`, and copies
  element 0 with the CStr assign `0x002F1380`. `CWD_ResourceClassDesc` is 0x20 bytes, so
  `GetResourceClassName` (`0x001EE780`) indexes the class array's list at `+0x18` with `<<5`
  and returns `+4` (`m_ClassName`); `GetResourceClassPrefix` returns `+0xC` (`m_Prefix`).
- **`m_AsyncDisable` is `+0x94`, and `m_spAsyncCopyContext` is `+0x90`.**
  `Resource_AsyncCacheGetEnabled` (`0x001ED8A0`) is `mov eax,[ecx+0x94]; ret` and nothing else.
  `Resource_AsyncCacheRefresh` (`0x001ED950`) reads `+0x94 & 1`, calls `FindChild("AsyncCache")`
  on `[+0xA8]` (`m_spGameReg`, the field `GetGameReg` returns) and pokes the context at `+0x90`.
- **The create-flag stack is `+0xAC` bytes with the depth at `+0xBC`.**
  `Resource_GetCreateFlags` (`0x001EF1D0`) is three instructions: load `[+0xBC]`, load
  `byte[this+0xAC+idx]`. `Push`/`Pop` around it raise `"Stack overflow."` and
  `"Stack underflow."`.
- **The three `CFStr` names are 0x100 bytes apart.** The constructor writes `0x4EFB08` (the
  `CFStr` table) at `+0xCC`, `+0x1CC` and `+0x2CC`. `Resource_WorldClose` (`0x001F0040`) tests
  `+0x1CC` and `+0x2CC` (`if (!m_WorldNameClient.Len() && !m_WorldNameServer.Len())`), which is
  what identifies the two close slots' branches.
- **The XDF sizes are `+0x3CC`, `+0x3D0`, `+0x3D4`.** `XDF_GetSize` returns their sum on the
  first two; `XDF_GetPosition` keeps the max in `+0x3D4` after comparing the current XDF name
  with `"PRECACHE.XDF"`.

## The strongest ten

| slot | method | why it is not a guess |
|---|---|---|
| `+0x04C` | `GetTextureContainers` | `lea eax,[ecx+0x48]; ret` and nothing else; the 2006 inline body is `return m_lspTC`, and the wave-container array `AddWC`/`GetWCList` use sits at `+0x50` |
| `+0x074` | `XDF_GetSize` | returns `[+0x3CC]+[+0x3D0]`, the two fields `Resource_WorldOpenServer` zeroes; the 2006 body is that sum, verbatim |
| `+0x0A8` | `Resource_AsyncCacheGetEnabled` | `mov eax,[ecx+0x94]; ret`; the same `+0x94` the refresh and block bodies test for bit 0 |
| `+0x08C` | `Resource_GetCreateFlags` | `byte[this+0xAC+depth]`, and `GetResourceIndex` reads the identical pair when it stamps `m_Flags` on a new resource |
| `+0x024` | `OnRefresh` | snapshot into `+0x70`/`+0x10`, call `+0xEC`, then call `+0x9C` with an empty CStr only when `+0x94` is zero: both 2006 halves in order |
| `+0x014` | `Register` | eight `RegFunction` triples; each member thunk is a two-instruction tail jump into the slot it names (`0x001F2120` → `[eax+0x108]`, …), so the `Con_RS_*` block is proven by the registration itself |
| `+0x108..+0x120` | the seven `Con_RS_*` | the seven thunks plus their bodies: `SYSTEM.SURFACECONTEXT` and `"Surfaces\\"` for surfaces, `"ANM"`/`"AMP"`, `"XMD"`/`"CTM"`/`"CMF"`, then classes/resources/sorted |
| `+0x0AC` | `Resource_AsyncCacheBlockOnCategory` | the console thunk for `rs_asynccacheblock` (`0x00346CE0`) tail-jumps to `[eax+0xAC]` |
| `+0x0D0` | `Resource_Delete` | lock, slot `+0xC0` (`IsValid`), loader `RemoveFromQueue` from `[this+0x20]+0x1C`, null the element, remove from the hash: four 2006 lines in one body |
| `+0x104` | `UpdateResourceClass` | loops resources with `+0xCC`/`+0xD4`/`+0xD8` (prefix, unload, load) and then broadcasts `CSS_MSG_PRECACHEHINT` through `SYSTEM` |

## Medium-confidence rows, and the two caveats

Eleven rows are medium and each says why in its evidence column. Two of them carry a caveat
worth repeating here:

- **`+0x07C` (`Resource_WorldNeedXDF`, medium).** The body takes a world name as an argument,
  builds `"XDF\\" + name + "_Precache.XDF"`, resolves it through slot `+0x030`, reads
  `XDF_PATH`/`XDF_CREATE` through `SYSTEM` and calls the shared opener `0x001EFA10`. That is the
  client precache-XDF job, and the slot sits where 2006 declares `Resource_WorldNeedXDF`. But it
  never writes `m_WorldNameClient` (`+0x1CC`), which the 2006 body does, so the 2004 signature
  took the name as a parameter and the label rests on position plus the `_Precache.XDF` literal.
- **`+0x084` (`Resource_WorldOpenServer`, medium).** Zeroes `+0x3CC`/`+0x3D0`/`+0x3D4` — the 2006
  `Resource_WorldOpenServer` is the only declaration that zeroes those three — and builds
  `"XDF\\…_Server.XDF"`/`"_Server.XDL"` before calling `0x001EFA10`. Same caveat: no write to
  `m_WorldNameServer`.

Since exactly one of the two world-open declarations is missing from the 2004 table, one of
these two rows could in principle be the other method. Neither body matches the 2006
`Resource_WorldOpenClient` at all (that one assigns `m_WorldNameClient` and calls the opener;
no slot in this table writes `+0x1CC`), so the pair above is the consistent reading, and the
caveat is recorded rather than hidden.

The other nine medium rows are the resource lifecycle block: `Resource_Unload` (`+0x0D4`),
`Resource_Load` (`+0x0D8`), `Resource_LoadSync` (`+0x0DC`), `Resource_Precache` (`+0x0E0`),
`Resource_PostPrecache` (`+0x0E4`), `Resource_Touch` (`+0x0E8`), `Resource_DeleteUnreferenced`
(`+0x0F0`), and `Resource_AsyncCacheCategoryDone`/`FileDone` (`+0x0B4`/`+0x0B8`). Their bodies
have the right shape — the loader queue, the `OS_Sleep` loop, the resource virtuals — but the
2004 and 2006 bodies differ in detail, so they are medium rather than high.

## The twelve observed addresses

`coverage.load_dumps()` minus `known_symbols.csv` gave the twelve; eight are class slots and are
named now:

| slot | VA | name |
|---|---|---|
| `+0x024` | `0x001EBE80` | `cworld_datacore_on_refresh` |
| `+0x054` | `0x001EE7D0` | `cworld_datacore_get_resource_class_prefix` |
| `+0x058` | `0x001EE820` | `cworld_datacore_resource_exists` |
| `+0x060` | `0x001EEFE0` | `cworld_datacore_get_resource_index_by_name` |
| `+0x064` | `0x001EEDA0` | `cworld_datacore_get_resource_index` |
| `+0x068` | `0x001EF0D0` | `cworld_datacore_get_resource` |
| `+0x070` | `0x001EF140` | `cworld_datacore_get_resource_ref` |
| `+0x0A8` | `0x001ED8A0` | `cworld_datacore_resource_async_cache_get_enabled` |

The other four are not this class's functions, and that is the correction to the brief:

| row | VA | what it actually is |
|---|---|---|
| `+0x140` | `0x0002D910` | `MRTC_Thread` table slot 3, `Thread_IsTerminating` (`(state >> 1) & 1`) |
| `+0x154` | `0x003DAE40` | `MRTC_Thread` table slot 8; an empty stub |
| `+0x158` | `0x003DAE40` | the same VA at the thread table's next slot (one stub serves two virtuals) |
| `+0x15C` | `0x002F3D40` | `MRTC_Thread` table slot 10 |

They are still unnamed after this pass. Naming them `cworld_datacore_*` would have put four
wrong symbols in the table, so the rows stay unlabelled with the neighbour map as the reason.

## What changed

- **New:** `tools/function_names/known_datacore_slots.csv` — 73 rows, 7 fields, unique
  `(class, slot_offset)`, no duplicate VAs, no repeated function.
- **New:** `tools/function_names/datacore_slots.py` — the curated table, the boundary check, the
  neighbour map and the symbol list; `--summary`, `--boundary`, `--write`, `--write-symbols`.
- **Appended:** `tools/function_names/known_symbols.csv` — 8 rows, 717 to 725, all seven fields,
  no duplicate VA, `source` column pointing at the new slot table.

Nothing else was touched: `src/`, `src/recomp/gen/`, `known_vtables.csv`, `known_classes.csv`,
the other slot tables, the dumps and `/tmp/sbengine` are unchanged.

`REPO_MAP.md` now reports itself stale because `datacore_slots.py` is a new file:
`python3 scripts/gen_repo_map.py --check` exits 1. It was left alone for the same reason as the
coverage list below — the map is generated and this pass was told not to edit it.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    725 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11927 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    275 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS

$ python3 tools/function_names/coverage.py --check   # exit 0
$ python3 tools/function_names/datacore_slots.py --boundary
table end          : 0x0050D41C (73 slots)
next table slot 0  : 0x0053A1FC descriptor, i.e. CObj, not this class
constructor stores 0x0050D41C as a member vptr: True
```

Two files are stale and were not edited in this pass, because both are generated by
`coverage.py --write` and one of them is off limits:

- `coverage.py`'s `SLOT_TABLES` does not list `known_datacore_slots.csv`, so the coverage
  summary and `known_classes.csv` still count this class as 0 labelled. Adding the path is a
  one-line change to a file this pass was told not to edit.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` still carries the eight VAs as
  deferred-rejected; a rerun of `coverage.py --write` moves them to named and refreshes
  `class-status-20261205.csv` and `known_classes.csv` together.
- `REPO_MAP.md` needs `python3 scripts/gen_repo_map.py` for the new script (see above).
