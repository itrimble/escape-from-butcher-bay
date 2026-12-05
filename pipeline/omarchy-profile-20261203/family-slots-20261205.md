# Three families from the bodies, 2026-12-05

The last three classes with a header in the 2006 tree and unnamed slots left are
`CCExceptionLog`, `CXR_Model_FogVolume` and `CXR_EngineImpl`. This pass reads each table
from the image, fixes where the table actually ends, and names slots only where one
declared method fits the body. It labels 101 slots - 84 high, 17 medium - and leaves seven
unresolved with the body that would settle each. 62 of the labelled slots became rows in
`known_symbols.csv`; the rest are shared default bodies that already carry a name or belong
to a class that would have to own the name instead.

| | CCExceptionLog | CXR_Model_FogVolume | CXR_EngineImpl |
|---|---|---|---|
| table in the image | 0x0051111C | 0x005146E8 | 0x005124D8 |
| slots in the row | 107 | 74 | 65 |
| slots in the real table | 13 | 34 | 61 |
| labelled | 13 | 30 | 58 |
| high / medium | 13 / 0 | 20 / 10 | 51 / 7 |
| observed-unnamed entries in the row | 41 | 34 | 30 |
| of those, inside the real table | 3 | 21 | 30 |
| observed-unnamed entries labelled | 3 | 17 | 27 |
| new `known_symbols.csv` rows | 9 | 3 | 50 |

## The rows overrun their tables

All three `known_vtables.csv` rows are longer than the class's own vtable, because the
extractor walks slots until it runs out of constructor evidence rather than until the next
table starts. A table always starts with a function that returns a class descriptor
(`mov eax, imm32; ret`), so the real end is the next such slot:

- `CCExceptionLog` ends at +0x030. +0x034 is the **CObj** table (descriptor 0x53A1FC).
- `CXR_Model_FogVolume` ends at +0x084. +0x088 is the **CReferenceCount** table (0x53A210).
- `CXR_EngineImpl` ends at +0x0F0. +0x0F4 is the **CObj** table.

This matters for the numbers this task was set from. "41 observed unnamed entries" on
`CCExceptionLog` is 41 slots of a 107-slot run, and only 3 of them are in the class's own
13. The other 38 are spread over the tables that follow it in `.rdata`: a 30-slot table with
no MRTC prefix (+0x044..+0x0B8), three five-slot `CReferenceCount` tables (+0x0BC, +0x0D0,
+0x0E4), a nine-slot table (+0x0F8..+0x118) and a `CObj` table at +0x11C. Counting a class's
unnamed entries from `--families` therefore overstates it whenever the neighbouring tables
are also unlabelled.

## CCExceptionLog

**Prefix.** Five MRTC slots, then the eight declared virtuals:

| +0x000 | +0x004 | +0x008 | +0x00C | +0x010 |
|---|---|---|---|---|
| `MRTC_GetRuntimeClass`, returns 0x00545AA8 | `MRTC_VirtualCheck`, the null write | `~CCExceptionLog`, deleting | `MRTC_ClassName` | `MRTC_Delete` |

That is `CObj`'s four plus `CReferenceCount`'s `MRTC_Delete`, which is 5 + 8 = 13. The
constructor at 0x002F33A0 agrees: it stores 0x0051111C to +0x00, zeroes +0x04/+0x08,
stores 0x00511238 - a *vtable pointer* - to +0x0C and zeroes +0x10, then calls slot +0x018
with 0x14. Every one of the 13 slots is labelled high, and all three observed-unnamed
entries in the real table are among them.

**The 8 declared virtuals, in table order.** `SetExceptionFile` (+0x014), `SetMaxHistory`
(+0x018), `LogException` (+0x01C), `ExceptionAvail` (+0x020), `PeekExceptionInfo` (+0x024),
`GetExceptionInfo` (+0x028), `GetFirst` (+0x02C), `DisplayFatal` (+0x030). Three of these
are worth recording because the 2006 source explains bodies that look broken otherwise:

- `LogException` at +0x01C is an empty `ret 4`. MRTC_Exception.h:16 defines
  `M_NOEXCEPTIONINFO` for `M_RTM` console builds, and the whole 2006 body sits inside
  `#ifndef M_NOEXCEPTIONINFO`. The Xbox build compiles it out.
- `PeekExceptionInfo` at +0x024 returns the address of a function-local static
  (`static CCExceptionInfo hoho; return hoho;`), behind the guard byte at 0x0056C600.
- `GetExceptionInfo` at +0x028 is `eax = [esp+4]; ret 4` - it hands back the hidden
  return-buffer pointer untouched. With `M_NOEXCEPTIONINFO` the return type is an empty
  class, which is exactly what MSVC emits for that.

`DisplayFatal` builds the three static CStr blobs the 2006 body uses for its report header
(the "MOS Exception report" text at 0x511380, its underline bar at 0x5113A0 and the newline
padding at 0x5112D8), resolves the string at 0x4F26D0 - `"CLogFile"` - through the object
manager and calls slots +0x014 and +0x01C on the object it finds. That is
`pObjMgr->CreateObject("CLogFile")` in the 2006 body.

**Layout note.** `m_OutputFile` occupies +0x0C..+0x13, not four bytes: the constructor
writes a vtable pointer to +0x0C and the CStr's inner data at +0x10, and the three field
reads (m_pFirst +0x08, m_MaxExceptions +0x18, m_iExceptionViewed +0x1C) only line up with
the declaration order if CStr is 8 bytes. The "CStr is a pointer-sized handle" rule used by
the earlier passes does not hold for this class; a CStr member is an embedded object with
its own vptr, not a handle.

## CXR_Model_FogVolume

**Prefix.** Five MRTC slots, then 29 slots of `CXR_Model`. The 2006 header declares 38
CXR_Model virtuals and the table has 29, and the 9 that are missing are exactly the ones a
2004 build would not have: `GetVariationIndex`, `GetNumVariations`, `GetVariationName`,
`OnResolveVariationProxy`, `GetIndexedSolidContainer`, `SetIndxedSolidContainer`, the
three-argument `GetBound_Box`, `OnRender2` and `OnPrecache`. 38 - 9 = 29, and the 29 slots
match the remaining declarations one for one, which is why this table reads cleanly:

| slots | method |
|---|---|
| +0x014 / +0x018 | `Create(3 args)` / `Create(1 arg)` |
| +0x01C / +0x020 | `GetModelClass` / `GetRenderPass` |
| +0x024 | `GetLOD` |
| +0x028 / +0x02C | `GetSkeleton` / `GetPhysSkeleton` (medium) |
| +0x030..+0x03C | `GetParam`, `SetParam`, `GetParamfv`, `SetParamfv` |
| +0x040 / +0x044 | `GetBound_Sphere` / `GetBound_Box` |
| +0x048 / +0x04C | `PreRender` / `OnRender` |
| +0x050..+0x05C | four empty one-argument hooks - unresolved |
| +0x060 | `GetInterface` |
| +0x064..+0x07C | the seven interface getters (medium) |
| +0x080 / +0x084 | `CreateModelInstance` / `NeedRefresh` |

The three FogVolume overrides are `GetBound_Sphere` (+0x040, one float constant),
`GetBound_Box` (+0x044, 24 zero bytes into the caller's box) and `OnRender` (+0x04C, the
892-byte body with nine arguments and a 0x230 stack frame). Five sibling model classes hold
the same 34-slot shape - Sprite, Sky, Line, Flare and SpotLightVolume - and a diff of each
against this one leaves exactly those three slots plus `Create`, `GetRenderPass` and the
hooks differing, which is what confirms the shared prefix without trusting anybody's
declaration order.

Diffs against the sibling tables do most of the work here: `PreRender` at +0x048 is only
overridden by Sky, `+0x050` by Sky, Flare and SpotLight, and `+0x04C` by all six. The
seven interface getters are pinned by a different route: `GetInterface` at +0x060 is a
jump table over `(argument - 1)` into slots +0x064..+0x07C, and
`CXR_MODEL_INTERFACE_SCENEGRAPH..SKY` is 1..7 in the same order as the declarations
(XRClass.h:757).

## CXR_EngineImpl

**Prefix.** Five MRTC slots, then `Register` (+0x014) from `CScriptClient`, then
`AddToConsole` / `RemoveFromConsole` (+0x018 / +0x01C) from `CConsoleClient`
(MConsole.h:37-38). Both console slots hold 0x003D4340 and 0x003D4420, the functions the
CWServer pass already labelled from `CWorld_ServerCore` +0x018/+0x01C, which is what makes
them the console-client virtuals rather than the engine's own. `Register` at +0x014
registers 33 console commands, `xr_debugflags` (0x512B7C) through `xr_modeoverride`
(0x512834), each with a small setter wrapper at 0x33F170..0x33F620.

After that the arithmetic closes exactly: 61 = 5 + 1 (Register) + 2 (console) + 43
(`CXR_Engine`) + 10 (`CXR_EngineImpl`). `CXR_Engine` declares 42 new virtuals; this build
has 41 of them - `Engine_PostProcess` has no slot - plus two it does not declare,
`SetDefaultAttrib` (commented out in the 2006 header but present as a definition at
XREngine.cpp:5207) and a field getter at +0x08C. The 10 EngineImpl slots are three of the
four `Create_*TextureContainer` calls, the VBM scope pair, `VBM_ClearDependencies` and three
of the four `Engine_SetCurrentVC`/`Engine_RVC_*` calls, so two of the eleven 2006
declarations have no slot and one slot (+0x0D8) sits inside the `Create_*` run without
allocating anything.

Two body pairs come out *swapped* against 2006, which is why the order in the header is not
used as evidence anywhere in the CSV: `Render_Light_AddDynamic` is (6-arg, 2-arg) here and
(2-arg, 6-arg) in the header, and `Render_Light_AddStatic` is (6-arg, 1-arg) here. The 6-arg
`Render_Light_AddStatic` is the empty stub because XREngine.cpp:2319 begins with
`// IGNORE!` and returns.

The field offsets fall out of the console wrappers. `xr_debugflags` (0x0033F170) is
`m_DebugFlags = argument` and stores to +0x30, so +0x30 is `m_DebugFlags`, +0x2C is
`m_EngineMode`, and `GetMode` at +0x07C is the one-instruction `mov eax,[ecx+0x2C]; ret`
that the header defines. `GetSceneType` (+0x080) calls slot +0x094, so +0x094 is `GetVC`
before any field argument; `GetVC` reads the TArray at +0x114 and indexes it with +0x118,
which fixes `m_lspVC` and `m_iCurrentVC`, and `GetVCDepth` (+0x084) is then the bare read of
+0x118. `GetEngineTime` / `SetEngineTime` (+0x0C4 / +0x0C8) move the 8-byte double at
+0x108, which is `m_RenderTime`.

## The strongest ten

1. `CXR_EngineImpl` +0x04C `Render_Light_AddStatic` - an empty `ret 24` with six arguments,
   and the 2006 body it belongs to starts `// IGNORE!` and returns. Two independent facts
   agree, and +0x050 next door is the same virtual with a 218-byte body.
2. `CXR_EngineImpl` +0x0C4/+0x0C8 `GetEngineTime`/`SetEngineTime` - `fld double [ecx+0x108]`
   and its exact mirror, with CMTime = 8-byte double and nothing else in the class storing
   a double.
3. `CXR_EngineImpl` +0x044/+0x048 `Render_Light_AddDynamic` (both overloads) - each tests
   `m_bDynLight` (byte +0xE4 bit 1), takes `GetVC`, rejects a light outside every clip plane
   and then calls `GetLightState()->AddDynamic`. The 6-argument form reads its arguments off
   the stack, the 2-argument form reads `CXR_Light` fields at +0x34/+0x50.
4. `CXR_EngineImpl` +0x088 `GetDebugFlags` and +0x07C `GetMode` - the console wrapper
   registered as `xr_debugflags` stores its argument to +0x30, so the neighbouring
   `mov eax,[ecx+0x2C]` cannot be `m_DebugFlags` and is `m_EngineMode`.
5. `CXR_EngineImpl` +0x094 `GetVC` - `m_lspVC[m_iCurrentVC]` out of +0x114/+0x118; it is
   also called *by* `GetSceneType` at +0x080, so the label is checked from both sides.
6. `CXR_EngineImpl` +0x0E4 `VBM_ClearDependencies` - fifteen bytes: slot +0x09C
   (`GetFogState`), then tail-call +0x9C on the result. That is the entire 2006 body.
7. `CXR_EngineImpl` +0x0B0 `GetInterface` - case 0x17 returns the shadow-decal container
   unless `m_bNoRenderToTexture` (bit 0x100000 of +0xE4) or `!m_bShadowDecals`, case 0x18
   returns +0x198, anything else returns 0: the `XR_ENGINE_TCSHADOWDECALS` /
   `XR_ENGINE_TCSCREEN` cases of the 2006 body, and the only pointer-returning switch in the
   class.
8. `CCExceptionLog` +0x018 `SetMaxHistory` - the constructor calls this slot with 0x14 and
   the body stores its argument to +0x18, which is the field `Clear()` resets and the 2006
   constructor passes 20 to.
9. `CCExceptionLog` +0x028 `GetExceptionInfo` - `eax = [esp+4]; ret 4` is only explicable as
   a by-value return of an empty class, which is what `M_NOEXCEPTIONINFO` turns
   `CCExceptionInfo` into. A wrong guess here would have to explain why a virtual returns
   its own first argument.
10. `CXR_Model_FogVolume` +0x014/+0x018 `Create` - the three-argument body forwards its
    first argument to slot +0x018 and drops the rest, so the pair is identified by the call,
    not by the declaration order that the 2004 build reverses.

## What stays unresolved

`CXR_Model_FogVolume` +0x050..+0x05C, four consecutive empty one-argument hooks between
`OnRender` and `GetInterface`. The 2006 block there is `OnPostPrecache(CXR_Engine*)`,
`OnRefreshSurfaces()`, `OnResourceRefresh(int)` and `OnHibernate(int)` once `OnRender2` and
`OnPrecache` (which this build does not have) are removed, but all four slots hold the same
compiler-folded `ret 4` stub 0x00050610, so three would fit and the fourth
(`OnRefreshSurfaces`, zero arguments) cannot be the one that carries an argument. The
subclasses do not separate them either: Sky, Flare and SpotLight each override +0x050 with a
one-argument body, which rules `OnRefreshSurfaces` out of +0x050 and no more. What would
settle it: the 2004 XRFog/XRClass headers, or a body that reads `_pEngine` (OnPostPrecache),
`_Flags` (OnResourceRefresh) or neither (OnHibernate).

`CXR_EngineImpl` +0x08C returns `&this[0x130]`, the object the constructor builds at +0x130
through 0x00322B70. The only 2006 getter in that position is `GetShader`, but 2006 makes it
`M_FORCEINLINE` over a `m_pShader` pointer that this build does not have, so the 2004 class
embedded the shader and returned its address. What would settle it: the 2004 XREngine.h, or
a caller that treats the result as a `CXR_Shader` (this pass did not find one; the slot is
not observed by the profiler, so there may be no caller in the dumps at all).

`CXR_EngineImpl` +0x0D8 calls `GetVBM`, walks `[vbm+0x20]+4` and calls 0x00414C20 with the
list entries plus 0x003341C0, a 13-byte thunk into 0x00332F70 - a VBM list walk with a
callback. It is the only slot left in the `Create_*TextureContainer` run, but it allocates
nothing, so it is not a `Create_*`; what would settle it is the identity of 0x00332F70.

`CXR_EngineImpl` +0x0E0 takes one argument and draws debug geometry keyed on the two
`m_DrawMode` bits (0x400000/0x800000 of +0xE4) with `SPECIAL_WIREGREEN`; no 2006
`CXR_EngineImpl` virtual takes one argument and draws. It sits between the VBM scope pair
and `VBM_ClearDependencies`, and what would settle it is the 2004 header.

Three labels are high on body but medium on signature, because the 2004 build's arity
differs: `Engine_Render` (+0x074, four arguments here against seven in 2006),
`VBM_Begin` (+0x0DC, no argument here against a defaulted one), and
`Engine_RVC_RenderPortals` (+0x0F0, two arguments against one). In each case the body, not
the count, carries the identification.

## Symbols

62 rows were appended to `tools/function_names/known_symbols.csv` (445 -> 507). Every added
VA is a real function entry (`name_from_profile.load_functions()`), was unnamed, and is
installed by exactly one class, so no name is an alias: 39 labelled slots were skipped for
exactly that reason - 25 whose VA is installed by more than one class (0x00050610,
0x000435D0, 0x00050760, 0x00364EA0, 0x0002EF30, 0x0002EF40, 0x000A8190 and the like) and 14
whose VA already carries a name from another class (eight distinct: 0x00015560,
0x002EC2A0, 0x002EC2D0, 0x00050600, 0x003D4340, 0x003D4420, 0x00334F70, 0x00340360).

The two `Render_Light_AddDynamic` overloads would otherwise both want
`cxr_engine_impl_render_light_add_dynamic`, so they carry the argument form as a suffix:
`..._add_dynamic_pos` for the six-argument one at +0x044 and `..._add_dynamic_light` for the
`const CXR_Light&` one at +0x048. Nothing else in the three classes needed a suffix. Class
prefixes follow `slot_names.snake()`: `ccexception_log_*` (9), `cxr_model_fog_volume_*` (3)
and `cxr_engine_impl_*` (50).

Re-running `coverage.py`: 235 observed VAs are now named (was 207), 2636 rejected, 507
symbol rows. `dispositions-20261205.csv` was rebuilt from the current symbol table because
28 of the new names land on observed VAs and its rows would otherwise still call them
rejected; `known_classes.csv` and `class-status-20261205.csv` were not touched
(`coverage.py --write` would rewrite the class table too, and that file is out of scope
here). For the same reason `known_families_slots.csv` is not yet in `coverage.py`'s
`SLOT_TABLES`, so the "vtable slots labelled: 1640" line does not count these 101 rows
until that tuple grows.

Checks at the end of the pass:

```
parser audit  : pause 548, move 442, interact 449, attack 818 - PASS
csv audit     : known_symbols.csv 507 rows, 7 fields, 0 dupe key - PASS
class-status  : 230 classes, 4 solved, 226 unsolvable with evidence - PASS
dispositions  : 2871 rows, 235 named, 0 rejected without a reason - PASS
```

Files: `tools/function_names/known_families_slots.csv` (new, 101 rows),
`tools/function_names/known_symbols.csv` (+62 rows),
`pipeline/omarchy-profile-20261203/dispositions-20261205.csv` (regenerated).
