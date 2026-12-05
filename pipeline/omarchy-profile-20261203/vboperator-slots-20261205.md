# CXR_VBOperator_NV20_Fresnel slots — 5 Dec 2026

Scope: the unnamed slot functions of `CXR_VBOperator_NV20_Fresnel` in
`tools/function_names/known_vtables.csv`, table `0x00512378` installed by `0x00030AF0`, against
`/tmp/sbengine/Source` and the generated bodies in `src/recomp/gen/`.

## Result

- The worklist command returns **16 rows / 15 distinct VAs, not 19**.
- **0 of the 16 resolve.** Every one of them sits past the end of the class's table; their bodies
  belong to other classes. No row was written for them.
- The class itself has **19 slots** (`+0x000`..`+0x048`) — that is where the 19 in the brief comes
  from. **14 slots are now labelled** in the new table; **5 are left unresolved** (two folded pairs
  plus one double-homed body).
- **10 symbol rows** were appended, one per newly labelled function.

## Why the worklist is 16, not 19

The class has 87 rows in `known_vtables.csv`, 43 of them observed in the five dumps, 26 distinct
observed addresses, and 15 distinct observed addresses with no symbol (16 rows, because
`0x001CAB60` fills both `+0x070` and `+0x0A4`).

Three more VAs in the same region are named today and would have made 19 when the brief was
written: `0x0038DF10` (`copy_vec3`, `+0x074`), `0x0002C370`
(`creference_count_mrtc_get_runtime_class`, `+0x07C` and `+0x110`) and `0x00050610`
(`sound_ctx_noop_stub_1arg`, `+0x0C4`, `+0x0FC`, `+0x124`). 16 + 3 = 19. That is an inference from
the current table, not from a record of the earlier worklist.

## Where the class's table actually ends

The declared chain from `/tmp/sbengine` (`XRVBOperators_NVidia.h:103`, base `CXR_VBOperator_Util`,
`XRSurfaceContext.h:43`, `Mrtc.h:1903`) projects 19 slots once the two-argument pure `OnOperate`
at `XRSurfaceContext.h:53` is given no table slot — the retail build's `OnOperate` carries the
vertex-buffer argument and sits at `+0x020`.

The boundary is fixed by a differential against the sibling operators, not by assumption:

| class | declared slots | last real slot | next table starts |
|---|---|---|---|
| `CXR_VBOperator_MultiTxt` | 17 | `+0x040` (`0x003EB340`) | n/a, CSV ends there |
| `CXR_VBOperator_NV20_GenEnv` | 17 | `+0x040` (`0x003EB340`) | n/a, CSV ends there |
| `CXR_VBOperator_NV20_RMBM2D` | 17 | `+0x040` (`0x003EB340`) | `+0x044`: `0x002EC2F0`, `0x00015560`, `0x002FDA0`, `0x002EC2A0` |
| `CXR_VBOperator_Rotate` | 17 | `+0x040` (`0x003EB340`) | `+0x044`: `0x002EC2F0`, `0x00015560`, `0x002FE00`, `0x002EC2A0` |
| `CXR_VBOperator_NV20_Fresnel` | **19** | `+0x048` (`0x00334ED0`) | `+0x04C`: `0x002EC2F0`, `0x00015560`, `0x00340370`, `0x002EC2A0` |

`0x002EC2F0` is `mov eax,0x53A1FC; ret`, and `0x53A1FC` is the `.data` record whose name field
reads `CObj` — a function that returns a class descriptor can only be slot 0 of a table.
`0x00015560` is `CObj::MRTC_VirtualCheck`, which every table holds at `+0x004`. So a new CObj-level
table begins where those two appear. Fresnel adds exactly two overrides (`OnGetTextureCount`,
`OnEnumTextureID`, lines 123-124) over the 17-slot operator chain, which is why the same CObj table
starts two slots later than in RMBM2D and Rotate, at `+0x04C` instead of `+0x044`.

Everything the CSV lists for this class from `+0x04C` to `+0x158` is therefore the vtable pack that
follows, not Fresnel: `0x00340360` at `+0x13C` is `CMWnd::GetNumItems` (`CMWnd +0x038`),
`0x00340350` at `+0x140` is `CTextureContainer_RenderCallback +0x090`, `0x00336360` at `+0x0D8`
is `CTextureContainer_* +0x028`, and so on. `vtable_slots()` in `tools/function_names/vtable_map.py`
stops at the first non-code dword, so it reads 87 entries where the table has 19.

## Accepted rows (14)

Full text with evidence is in `tools/function_names/known_vbop_slots.csv`. The strongest ten:

| slot | method | VA | declaration | body |
|---|---|---|---|---|
| `+0x000` | `MRTC_GetRuntimeClass` | `0x002F590` | `MRTC_DECLARE`, `XRVBOperators_NVidia.h:103` | `mov eax,0x545EF4; ret`; `0x00545EF4` is the record named `CXR_VBOperator_NV20_Fresnel` |
| `+0x014` | `GetDesc` | `0x003342E0` | `XRVBOperators_NVidia.h:113` | returns a CStr built from `"NV20-only perturbed reflection vector cube mapping."`, the declared inline body |
| `+0x020` | `OnOperate` | `0x00334B60` | `XRVBOperators_NVidia.h:117` | copies `pChain->m_pTV[1]` from `m_pTV[2]`, tests `m_pAttrib`, sets attribute bytes `+0x1A`/`+0x1D`, writes 4 to `_Context.m_iTexChannelNext` (`ctx+0x24`) — the tail of `OnOperate` at `XRVBOperators_NVidia.cpp:1004` |
| `+0x028` | `OnTestHWAccelerated` | `0x0010F820` | `XRVBOperators_NVidia.h:119` | `mov al,1; ret 12`: three arguments, true result, matching `return true` at `XRVBOperators_NVidia.cpp:1269` |
| `+0x02C` | `OnInitSurface` | `0x00334DF0` | `XRVBOperators_NVidia.h:121` | sets surface flags at `surf+0x22`/`surf+8`, resolves `SYSTEM.TEXTURECONTEXT`, stores `SPECIAL_NORMALIZE0` — `m_TextureID_Normalize` in the source |
| `+0x034` | `OnEnumTextureID` (base) | `0x0034FC00` | `XRSurfaceContext.h:61` | discards four arguments, returns the zero-extended word at `[surface+0x0E]` |
| `+0x038` | `OnDebugDump` | `0x0034FC10` | `XRSurfaceContext.h:63` | returns the CStr `"CXR_VBOperator"`, the string at `XRSurfaceContext.cpp:43-46` |
| `+0x03C` | `UVW_AddTransform` | `0x003496A0` | `XRVBOperators.h:20` | reserves `0x40` bytes for `CMat4Dfp32`, three arguments, walks the vertex buffer's `+0x20` field |
| `+0x048` | `OnEnumTextureID` | `0x00334ED0` | `XRVBOperators_NVidia.h:124` | `mov eax,[ecx+8]; ret 16`: returns `this+8`, where the constructor `0x00030AF0` stores 0 into the 0xC-byte object as `m_TextureID_Normalize` |
| `+0x004` | `MRTC_VirtualCheck` | `0x00015560` | `Mrtc.h:1853` | writes dword 0 to address 0 and returns; `+0x004` of all ten operator tables |

The remaining four accepted rows are the base runtime slots `+0x008` (`~CReferenceCount`,
`0x002EBFA0`, shared deleting destructor), `+0x00C` (`MRTC_ClassName`, `0x002EC2A0`), `+0x010`
(`MRTC_Delete`, `0x002EC2D0`) and `+0x024` (`OnOperateFinish`, `0x000FA2C0`, medium: a
`mov al,1` true stub at `+0x024` of all ten operator tables, but its frame discards 16 bytes where
the 2006 declaration has two arguments).

## Unresolved, with reasons

Slots of the real table:

| slot | reason |
|---|---|
| `+0x018` `GetNumParams` | folded onto `0x000435D0` (`xor eax,eax; ret`) together with `GetParamDesc`, so one body stands for two methods; the address also fills 422 other slots across the binary |
| `+0x01C` `GetParamDesc` | same folded body as `+0x018` |
| `+0x030` `OnGetTextureCount` (base) | folded onto `0x0034FBF0` (`mov eax,1; ret 12`) with the class's own override at `+0x044`; the base body returns 1 in this build although the 2006 base returns 0, so the shared address cannot separate the two methods |
| `+0x044` `OnGetTextureCount` (Fresnel) | same folded body as `+0x030`; named as the collision above |
| `+0x040` `UVW_FlattenTransform` | `0x003EB340` is a shared `Error`-raising stub: the operator tables all hold it at `+0x040` and `CMWnd +0x020` holds it as `ProcessCursor` (the existing `cmwnd_process_cursor` symbol). One body, two declared methods, so it is left unlabelled here |

Worklist targets, all sixteen outside the table (declared chain ends at `+0x048`):

| slot | VA | reason it cannot be a Fresnel slot |
|---|---|---|
| `+0x06C` | `0x00340180` | 14-byte helper: `push ebx; ebx=[esp+8]; call 0x00340270; ret 4`; no VBOperator state read or written |
| `+0x070` | `0x001CAB60` | `if (arg) free(arg)` through `0x00307C80`; the same address fills 12 tables, e.g. `CMWnd_L2ClientContainer +0x140`, `CRPG_Object +0x058`, `CTextureContext +0x0FC` |
| `+0x0A4` | `0x001CAB60` | same address as `+0x070`; a table cannot hold the same function twice 0x34 bytes apart |
| `+0x0C8` | `0x003DAE40` | one-byte `ret`, the shared no-op that fills 661 slots (`CMWnd +0x0B8`, `CInputContext_XTL +0x0AC`, ...) |
| `+0x0D4` | `0x001B35C0` | 6-byte stub at `CMWnd_Cube* +0x11C` in 22 tables |
| `+0x0D8` | `0x00336360` | `CTextureContainer_* +0x028` in 6 tables |
| `+0x0EC` | `0x00336380` | `CTextureContainer_* +0x03C` in 6 tables |
| `+0x0F0` | `0x003375C0` | writes a 0x7F dword and two zero dwords into a 0x10-byte record; `CTextureContainer_* +0x040` in 4 tables |
| `+0x108` | `0x00336130` | `CTextureContainer_* +0x058` in 5 tables |
| `+0x10C` | `0x00336300` | `CTextureContainer_EnginePortals`/`_RenderCallback +0x05C` |
| `+0x140` | `0x00340350` | 4 bytes, returns `this+0x24`; `CTextureContainer_RenderCallback +0x090` |
| `+0x148` | `0x00338010` | `CTextureContainer_RenderCallback +0x098` |
| `+0x14C` | `0x003384F0` | no other table holds it, but the body is a 400-byte `thiscall` with three arguments that never touches a vertex buffer |
| `+0x150` | `0x00338680` | 128-byte `thiscall` with four arguments; no UVW or attribute access |
| `+0x154` | `0x00338700` | 128 bytes, same shape as `+0x150` |
| `+0x158` | `0x003387D0` | writes `this+0x24`, then dispatches through `[object+0x7C]`; a window/scene object, not a VBOperator |

## Symbols

Ten rows appended to `tools/function_names/known_symbols.csv` (644 rows now, no duplicate VAs):
`creference_count_deleting_destructor` (`0x002EBFA0`), `cxr_vboperator_on_operate_finish`
(`0x000FA2C0`), `cxr_vboperator_on_test_hw_accelerated` (`0x0010F820`),
`cxr_vboperator_nv20_fresnel_get_desc` (`0x003342E0`),
`cxr_vboperator_nv20_fresnel_on_operate` (`0x00334B60`),
`cxr_vboperator_nv20_fresnel_on_init_surface` (`0x00334DF0`),
`cxr_vboperator_nv20_fresnel_on_enum_texture_id` (`0x00334ED0`),
`cxr_vboperator_on_enum_texture_id` (`0x0034FC00`), `cxr_vboperator_on_debug_dump`
(`0x0034FC10`), `cxr_vboperator_util_uvw_add_transform` (`0x003496A0`).

Four of the fourteen labelled slots already had symbols (`0x002EC2A0` `class_name`,
`0x002EC2D0` `delete_this`, `0x00015560` `cobj_mrtc_virtual_check`) or hold an unobserved class
descriptor (`0x002F590`), so they added nothing.

## Conflicts and stale generated records

- `0x003EB340` is already `cmwnd_process_cursor` (medium) with the rationale "the body raises
  through the Error helper before touching a field". The 166-byte recompiled block is an `Error`
  stub followed by six `int3` slide bytes and a second function's body, so the bytes alone cannot
  separate `CMWnd::ProcessCursor` (`MWindows.h:369`) from `UVW_FlattenTransform`
  (`XRVBOperators.cpp:82`, which also calls `Error("UVW_FlattenTransform", "Not implemented.")`).
  The existing row was left untouched; the slot is left unlabelled here.
- `tools/function_names/known_classes.csv` still records 87 slots for this class and
  `pipeline/omarchy-profile-20261203/class-status-20261205.csv` still records 87 / 0 labelled,
  unsolvable. Both are generated; they need a bounded table read and a `--write-classes` rerun,
  which this pass did not do.
- `tools/function_names/known_vbop_slots.csv` is not in `coverage.SLOT_TABLES`, so the coverage
  summary's labelled-slot count does not move (2037 before and after).

## Checks

```
python3 -m unittest discover -s tools/function_names/tests     Ran 17 tests ... OK
coverage.audit_parser()   pause 548 / move 442 / interact 449 / attack 818   PASS
coverage.audit_csv()      PASS (known_symbols 644 rows, 7 fields, 0 dupes)
new table                 14 rows, 7 fields, 0 duplicate (class, slot) keys
coverage.summary()        reconciliation OK; observed 2871, named 362, symbol rows 644
```
