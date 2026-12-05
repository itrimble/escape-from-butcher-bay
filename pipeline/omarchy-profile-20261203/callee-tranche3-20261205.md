# Callee tranche, ranks 161-200: reference matches, 5 Dec 2026

Sixth read of the observed-but-unnamed set, applied to ranks 161-200 of the callee-ranked list.
Every body in this tranche has exactly **one** already-named callee, so the callee set carries no
discriminating evidence at all: one name cannot tie a shipped body to a reference function, and the
reference call graph has no candidate that calls two of the tranche's callees because no tranche
body has two named ones. Four of the forty now carry a name. Three of the four rest on a second,
independent fact (a vtable-table slot, or a token/operator ladder that the four already-named
siblings fix); the fourth rests on the compiler's call sites alone and is recorded as medium.

The tranche sits in the MOS shared-code range, `0x0032xxxx`-`0x0040xxxx`: the script compiler
`0x003C9xxx`-`0x003D6xxx`, the texture and XMV containers `0x003E8xxx`-`0x003EFxxx`, the sound
context `0x003ECxxx`-`0x003EFxxx`, the renderer and display singletons `0x0033xxx`/`0x00400xxx`,
and the BSP model physics `0x003Axxxx`/`0x003Bxxxx`. Fourteen of the forty are classified `cdecl`
because they never read `ecx`: the static initialisers, the template instantiations and the
destructor fragments, which is why so many take their arguments from registers or from one stack
slot.

## The list

Built exactly as specified (three committed callpair files, owner = containing generated function,
callee must already be in `known_symbols.csv`, VA must be in the five dumps):

```
python3 - <<'EOF'
import sys, collections
sys.path.insert(0,'tools/function_names')
import coverage, name_from_profile as p
obs=coverage.load_dumps(); named={int(k,16):v for k,v in coverage.load_symbols().items()}
...
EOF
```

The forty, in rank order: `0x004012F0 0x00401250 0x00401220 0x004010D0 0x003FD090 0x003EEAE0
0x003EE840 0x003EE300 0x003ECFD0 0x003E9120 0x003E7B30 0x003E6410 0x003DD5E0 0x003DAF70 0x003D6770
0x003D6370 0x003D17E0 0x003CC800 0x003CB5C0 0x003C6F90 0x003BECC0 0x003B83A0 0x003A2BD0 0x003A1710
0x003A11A0 0x0039EB70 0x0037BDA0 0x00369BB0 0x00369250 0x00366B30 0x00366AC0 0x0035DBB0 0x0035DAC0
0x0033B990 0x003387D0 0x003335D0 0x00333550 0x00326EE0 0x00320CB0 0x003209F0`.

All forty are generated function starts (`src/recomp/gen/recomp_0038.c` to `recomp_0050.c`), and all
forty are in the five dumps.

## Method

1. The three matchers ran first, unchanged. `string_match.py`: 3,844 image strings, 51 bodies with a
   distinctive literal, 0 high and 0 medium. `const_match.py`: 4 rows (0x00049D80, 0x003FDEB0,
   0x00042CB0, 0x001C5B90), none of them in this tranche. `combined_match.py`: 5 rows (0x0013DAF0,
   0x00315A20, 0x00202960, 0x000BF880, 0x00170B30), none in this tranche. So every name here is
   manual.
2. Shipped bodies were read from `src/recomp/gen` between the generator's `Original:` bounds. Every
   `0x4Exxxxx`-`0x53xxxxx` immediate was resolved against `game_files/default.xbe`: `.rdata` at
   `va - 0xF380`, `.data` at `va - 0xECCC0` [corrected 2026-12-05: the verified value is `0xECC0` (`0x536CC0 - 0x528000`); see callee-tranche5-20261205.md] inside the initialised part only. The float pool resolves
   the same way (0x518EF8 = 1.0f, 0x518F00 = 1.0 as a double, 0x519008 = 0.0001f,
   0x5190D4 = 0.7f, 0x519728 = 3.3333 as a double, 0x519228 = 500.0f, 0x5198A4 = 2000.0f).
3. The callpair files record the observed *target* of every virtual call, so a slot call whose
   destination is a named function can be read as that method. Those are quoted as `pair 0xsite ->
   name`. **This is weaker evidence than it looks in this tranche**: the image uses identical-code
   folding, so a 4-byte getter such as `0x003BA090` (`return *(int*)(this+0x20)`) appears in several
   classes' tables and carries the `CDisplayContextXbox::GetMode` name only because that is where it
   was first read. Two of the observations below (0x003BA090, 0x00243F00) are folded bodies and are
   *not* used as class evidence.
4. The reference body in `/tmp/sbengine` was compared statement for statement, and where the class's
   table is recorded in `known_vtables.csv` the slot offset was used as a second fact.
5. For the two script-compiler bodies the chain of five siblings already named in
   `known_symbols.csv` (mul 0x003CB920, div 0x003CBA10, xor 0x003CBB00) fixes the operator enum, so a
   new rung is placed by its operator byte rather than by its name.

## Result

| | |
|---|---|
| in the ranked tranche | 40 |
| named this pass | 4 |
| no unique reference match | 36 |

## The four, with the reference body

### `0x003E6410` → `localize_substitute_keys` (high)

`void SYSTEMDLLEXPORT M_CDECL Localize_SubstituteKeys(const wchar* _pSrc, wchar* _pDst, int _MaxLen)`,
`Source/P5/Shared/MOS/MSystem/Misc/MLocalizer.cpp:168`.

| shipped | reference |
|---|---|
| the loop ends when the halved difference of the two pointers (`sar 1` at 0x003E6459) reaches the decremented limit (`dec` at 0x003E6447) | `if (pD - _pDst >= _MaxLen-1) break;` |
| every wide char other than 0xA7 is copied through | `*pD++ = *pS++;` |
| 0xA7 → next char through a 4-entry switch (byte table 0x3E696C, 4 targets 0x3E64A2 / 0x3E6721 / 0x3E68F7 / 0x3E6913) | `switch(Cmd)` with cases `'L'`, `'p'`/`'P'`, `'R'`, default |
| `'L'`: 0x003E6040 with the CFStr stub 0x4EFB08, then 0x003E60F0 `localize_find_key_value` (pair), then 0x003E6350 with the two 16-entry arrays at esp+0x74 and esp+0x34 | `Localize_GetKey(pS, Key); CStr KeyVal = Localize_FindKeyValue(Key); int nParams = Localize_GetParams(pS, &lpParams[0], &lParamLen[0]);` |
| then `MEM16` compared with 0x70, 0x30..0x39, the clamp `eax = 0` if `<= 0` and `eax = 9` if `>= 9`, indexing the two arrays | the `'§p0'`-`'§p9'` test and `int iParam = Min(Max(pKeyVal[2] - '0', 0), 9);` |
| `'R'`: the registry through the object manager 0x557AA4 and the global 0x53A210 | `MACRO_GetSystemRegistry(pReg)` |

The switch shape is the anchor: four cases, one of them the two-way 'p'/'P' fallthrough that only
increments `pS`, and a default that writes the marker back. The triad of calls (GetKey, FindKeyValue,
GetParams) occurs in this order in exactly one reference function; `Localize_Str` and
`Localize_HasKey` (`MLocalizer.cpp:399-460`) read the same string tables but never call GetKey and
GetParams together with a substitution copy. The shipped 0x003E6040 and 0x003E6350 are the GetKey
and GetParams bodies, and they sit on either side of the already-named FindKeyValue and KeyExists in
source order, which is the same order `MLocalizer.cpp` declares them in.

### `0x003E9120` → `ctexturecontainer_videoxmv_on_refresh` (high)

`void CTextureContainer_Video_XMV::OnRefresh()`,
`Source/P5/Shared/MOS/MSystem/Raster/MTextureContainerXMV.cpp:521`. Two independent facts: the slot,
and the body.

| shipped | reference |
|---|---|
| table 0x00516F00 slot `+0x018` in `known_vtables.csv` (class `CTextureContainer_Video_XMV`) | `virtual void OnRefresh();` is the second virtual after `Create` in `MTextureContainerXMV.h:86-108`, and the 2004 table puts it at `+0x018` |
| 0x002F3940 then the 64-bit 0x002C750, `[eax+0x14]` scaled by the double | `CMTime Time = CMTime::GetCPU();` then `.GetTime()` |
| loop over this+0x1C (CArrayData: count at +4, data at +0x18) | `for(int32 i = 0; i < m_lspVideos.Len(); i++)` |
| `[video+0x10]` non-zero → live | `if(pVideo->IsOpen())` |
| `now - [video+0x78]` in double, compared with the float at this+0x20 | `if ((Time - pVideo->m_TimeLastVisible).GetTime() > m_CloseTimeOut)` |
| `[video+0x80]` incremented, `>= 2` → 0x003E7DC0(video) else `[video+0x80] = 0` | `if ((m_CloseTimeoutDelay++) >= 2) pVideo->Close(); else m_CloseTimeoutDelay = 0;` |
| `[this+0xC]->vt+0x78([video+0x74])` on both arms (pair target `texture_context_make_dirty`) | `m_pTC->MakeDirty(pVideo->m_TextureID);` |

The counter distinguishes it from the two siblings that share the shape: the Bink body
(`MTextureContainerBink.cpp:1075`) compares a frame counter and has no `m_CloseTimeoutDelay`, and the
BinkDummy body (`MTextureContainerBinkDummy.cpp:700`) has the CMTime subtraction but no counter
either. Only the XMV one has both the double timestamp and the `>= 2` delay.

### `0x003CB5C0` → `script_parse_add` (high)

The additive rung of the script compiler's expression ladder. The 2004 script compiler has no
counterpart in the 2006 tree, so this is a role name — the same standard the four siblings already
carry (`script_parse_mul` 0x003CB920, `script_parse_div` 0x003CBA10, `script_parse_xor` 0x003CBB00).

| shipped | the ladder |
|---|---|
| left operand from `0x003CB920` `script_parse_mul` | each rung takes its left operand from the rung below: mul from div, div from xor, xor from the atom parser |
| lookahead at this+0xC9 compared with `+`/NUL at 0x4F69B4 and `-`/NUL at 0x4FF288 (`repe cmpsb`, 2 bytes) | `'*'`/NUL at 0x4F2274 for mul, `'/'` at 0x511474 for div, `'^'` at 0x516200 for xor |
| operator byte passed to the node builder 0x003D2C70: **0x28** for `+`, **0x29** for `-` | mul passes 0x2A, div 0x2B, xor 0x2C — one enum, so 0x28/0x29 are ADD and SUB |
| void-operand guard: node+0x14 -> +0x18 -> +4, masked 0x7F, equal to 5 -> 0x003C9850(0x516408) | the same guard in all four siblings, message `'Can't use void-returning commands in expressions.'` |
| `+` builds the node then recurses into itself; `-` builds the node then continues in 0x003CB760 | the same split the compiler makes at the mul rung |
| entered from the assignment level (call site 0x003CB3D2) and from 0x003CB760 (0x003CB8CE) | 0x003CB760 is the continuation the `-` arm calls; it compares the same two tokens and calls back into 0x003CB5C0 for `+` |

The operator byte is the deciding fact. Reading only the body, `0x003CB5C0` and `0x003CB760` look
interchangeable — both compare `+` then `-`, both build through 0x003D2C70, both guard the void
operand — but only 0x003CB5C0 takes its left operand from the mul rung, and only it is entered from
the assignment level. That is the entry point of the additive rung, and 0x003CB760 is its tail.

### `0x003CC800` → `script_compile_source` (medium)

The text-compile entry of the same compiler: both wrapper builders call it
(`script_compile_bindmain_wrapper` 0x003D46D0 and `script_compile_main_wrapper` 0x003D60F0 pass it
their formatted source and the object at `this+0x8C`), and it is the only caller of
`script_compile_function_declaration` (0x003CC970).

| shipped | reading |
|---|---|
| 0x00307B10(0x88) then 0x003D1960(block, state, compiler) | allocate and construct the 0x88-byte parser state |
| state+0xA4 = node, +0xA8 = compiler, +0xAC = node+0x20, +0xB0 = node+0x28, +0xB4 = begin, +0xB8 = begin+len, +0xBC = 0, +0xBE = 0, +0xC8 = 0x20 | the state the parsers read: the lookahead byte the expression rungs compare is `+0xC9`, one past the space the initialiser puts at +0xC8 |
| loop 0x003CC8E0: skip every byte `<= 0x20`, stop at the end and call 0x003C8900 on the compiler, else 0x003CC970 then repeat | compile declarations until the buffer is exhausted |
| error path 0x002F3810 / 0x004252B0 | `Error(...)` when the state could not be constructed |

Medium, not high: the role is fixed by its two callers and its single callee, but there is no 2006
body to compare against, so the name describes the entry rather than reproducing a reference
function.

## No unique match: the search, per VA

Thirty-six bodies have no unique reference match. The groups below say where the reason lives.

### The display/interface thunks (4)

`0x004010D0 0x00401220 0x00401250 0x004012F0`

All four are `thiscall` bodies of 37-68 bytes with the same skeleton: one virtual call on `this`
returning an object, a null test, and either the caller's second argument or a virtual call on the
returned object.

- **0x00401220**: `r = vt+0x98(arg1); if (r) return r->vt+0x164(); return arg2;`
- **0x00401250**: the same with `vt+0x168()` and a float `arg2`
- **0x004012F0**: `r = vt+0x9C(arg1); if (r) return r->vt+0x164(); if (arg3 & 1) vt+0x100(arg1, arg2); return arg2;`
- **0x004010D0**: `r = vt+0x40(arg2); r->vt+0x158(arg1); return arg1;` - the only one with no null test, and the only one whose second call discards its result, so it writes through `arg1` rather than reading

The observed targets are `0x003B8350` for the lookup slot (it splits its path argument at `'\'` with
`strrchr` and then walks `vt+0x18` / `vt+0x80`+`vt+0x40`) and, for the second hop, `0x003BA090` and
`0x00243F00` on three of the four bodies. Those two are 4-byte getters — `return *(int*)(this+0x20)`
and `return *(float*)(this+0x24)` — carrying the `CDisplayContextXbox::GetMode` and
`GetScreenAspect` names. Identical-code folding means the same bytes are installed in several
tables, so the names are evidence about the *code*, not about the slot: a 2004 class with a
`GetMode`-shaped field at `+0x20` would share the body.

What the bodies therefore say is only "resolve a name, then ask the result for an int/float, else
return the default". The competing readings are a `CXR_Model`/`CXR_ViewContext` name lookup with a
per-model field fallback, and a display-context-by-name wrapper; the table that holds them starts
before `0x5152B4`, after a long run of `0x4149B8` stub entries, and no constructor in the image stores
that table address as an immediate, so the owning class cannot be read from the code. Refused rather
than guessed.

### CRC_Attributes initialisers and pool allocators (6)

`0x003209F0 0x00320CB0 0x0035DAC0 0x0035DBB0 0x00333550 0x003335D0`

Four are static initialisers that call `crc_attributes_set_default_real` (0x003BE480) on a global and
then write the same block of fields:

| VA | global | distinctive stores |
|---|---|---|
| 0x003209F0 | 0x5683F8 | `[arg1+0x14]` into +0x10; +0x1B |= 0xF; +0x38 |= 0x8800; +0x50 = 4, +0x51 = 0x80, +0x52 = 0xFF |
| 0x00320CB0 | 0x568460 | +0x38 |= 0x8808, &= ~0x400; +0x1A = 0xFFFF; +0x15 = 7, +0x16 = 2 |
| 0x0035DAC0 | 0x56A410 | +0x34 = 4, +0x37 = 7; flags |= 0x4820; +0x50 = 8, +0x51 = 1, +0x52/+0x53 = 0xFF, +0x56 = 3 |
| 0x0035DBB0 | 0x56A478 | the twin of 0x0035DAC0: flags |= 0x5820, +0x54 = 4, +0x55 = 3 |

The other two are bump allocators that take a record from a pool and immediately
`SetDefaultReal` it: `0x003335D0` carves 0x8C-byte records out of the `CArrayData`-shaped member at
this+0xC (used at +4, data at +0x18), writing the sentinel -1 at +0x18 and `record+0x24` as the
extended-attribute pointer; `0x00333550` carves 0x68-byte records the same way, gated on the low bit
of its flag argument and on `0x13E` (the union of the nine raster-mode bits) before calling 0x00333490.

All six are refused for one reason: `SetDefaultReal` has exactly one call site in the 2006 tree
(`MRender.cpp:799`, `ms_AttribDefault.SetDefaultReal()`), so no reference body pairs it with this set
of stores, and the role the name would state is "initialise the CRC_Attributes at 0x56xxxx" — which
needs the global's name, and the image carries no symbol for it.

### The sound and XMV containers (4)

`0x003ECFD0 0x003EE300 0x003EE840 0x003EEAE0`

These four work on the same 0x58-byte record (`ecx * 0x58`, base `[ctx+0x48]` data at +0x18) and
reach the DirectSound exports through the `.rdata` thunks in the DSOUND section (0x00497FF8,
0x00498034, 0x004988F4), i.e. they are the 2004 voice path, not the texture path:

- **0x003ECFD0** (338 B) sets a buffer's volume/frequency from the record's +0x28/+0x2C/+0x30 floats,
  toggles flags at +0xEC/+0xF4 bit 1 and calls 0x003EE840 with the record.
- **0x003EE840** (559 B) is the distance attenuator: `sqrt` of the squared offset, divided by the
  record's +0x44, then the 0.7f knee at 0x5190D4 and the 1.0 double at 0x518F00 with the
  `1 - (d - 0.7) * 3.3333` taper (0x519728) between them, ending in 0x003ECBF0 with the resulting
  float.
- **0x003EE300** (89 B) is the "get the voice handle, precaching the wave first" accessor: the record
  array at +0x344 indexed by `arg*4+4`, a bit-1 test at +2 of the id table, and a call to slot +0xAC
  (pair target `sound_ctx_wave_precache`).
- **0x003EEAE0** (204 B) is the odd one: two Xapi kernel services through the import thunks
  0x4EE380/0x4EE384 (observed targets 0xFE000000/0xFE000004), a 0x58-stride index, and 0x003F34D0 /
  0x003EBC80 / 0x003F3430 around it.

They are refused because `CSoundContext_Xbox` has no 2006 declaration in the tree (only the table
0x00517320 with 79 recorded slots), and none of these four is one of that table's slots: they are
non-virtual helpers of the same class, so there is no declaration order to align them with and no
reference body to compare. The bit at +2 of the id table and the 0x58 record layout are 2004-only
facts.

### The engine and model helpers (8)

- **0x0033B990** is slot `+0x0E0` of `CXR_EngineImpl`, between `cxr_engine_impl_vbm_begin`
  (0x33B930) and `cxr_engine_impl_vbm_clear_dependencies` (0x33BAD0) in both the table and the code.
  It tests `this+0xE4` against 0x800000 and 0x400000, wraps a render-add in the lock at 0x559A48
  (0x3BF1F0 / 0x3BF2A0 bracket it and 0x559B3C/0x559B40 count the nesting), and re-issues `vt+0x90`
  with the flag word OR'd with 2. The 2006 `VBM_Begin` (XREngine.cpp:2423) is a much smaller body with
  no flag tests and no attribute cache, and `+0x0E0` is not in the 2006 enumeration, so the slot is
  real and its name is not recoverable.
- **0x00366AC0** indexes the array at `this+0x234` (data at +0x18) with a 0x5A4-byte stride and grows
  it through 0x002F4CA0; its named callee is `cxr_engine_impl_get_vcdepth` at the entry (pair
  `0x00366AD0`). The 2006 `GetVC` (0x0033B810) indexes a pointer list at +0x114, so the 2004 layout
  stores view contexts by value. A name would only restate the callee.
- **0x00366B30** (216 B) builds an identity transform (1.0f at +0/+0x14/+0x28/+0x3C of a 0x40-byte
  block), copies three floats from engine+0x6A4/0x6A8/0x6AC into +0x30..+0x38, then calls 0x0003DD20
  twice, 0x00308110 and `vt+4` on its own receiver.
- **0x00369BB0** is a constructor: it installs the runtime table 0x55DD60 at `this+8` (a BSS address,
  so the table has no contents in the file and no class can be read from it), polls engine
  `GetVar(8)`, `(9)`, `(10)` into three booleans at +0x10/+0x11/+0x12, copies 16 bytes from its
  second argument to +0x68, initialises two arrays at +0x50 and +0x5C, sets 500.0f (0x519228), 2000.0f
  (0x5198A4), 0.17067f (0x5198A0), 1.0f and the colour 0xFF000000 at +0x10C..+0x118, and tail-calls `vt+0x48(this+0x674)`.
- **0x003387D0** stores its first argument at +0x24, rebuilds the CStr at +0x958 (0x00172C80), and
  then, if the stored object's `vt+0x7C` returns non-null (pair target
  `cxr_model_sky_get_interface`), dispatches slot 0 with `[this+0x10]`.
- **0x003B83A0** (582 B) walks slots +0x14/+0x1C/+0x30/+0x48/+0x9C/+0xB8/+0xEC/+0x10, calls the VB
  array helpers 0x0041F4FD and 0x0041F546 from the previous tranche, 0x003B7C70, and reaches the
  `Error` pair 0x002F3810/0x004252B0. No literal and no constant; the 0x3B7xxx/0x3B8xxx cluster is
  entirely unnamed (one symbol in 0x3B7-0x3BA).
- **0x003FD090** is an inlined `TPtr` release followed by field clearing: the refcount decrement that
  preserves the top bit, `vt+0x10` on zero (pair target `object_delete_this`), then zero stores at
  +0/+4/+8/+0xC, a word at +0x14 and three bytes at +0x10..+0x12.
- **0x00369250** (52 B) is the same release without the clearing: the identical top-bit-preserving
  decrement on `*this`, `vt+0x10` on zero, and `*this = 0`. Both are member destructors or `Reset()`
  of any class whose first member is a `TPtr`; the release sequence is inlined in dozens of bodies
  and there is no reference function to attach it to.

The rest of the engine group carries the same verdict for the same reason: a body whose every
statement is a virtual hop on unnamed slots, with no constant that a reference body states.

### The BSP model and physics bodies (6)

`0x003A11A0 0x003A1710 0x003A2BD0 0x0039EB70 0x003C6F90`

- **0x003A11A0** (370 B), **0x003A1710** (572 B) and **0x003A2BD0** (2,231 B) are one family: they
  share the globals 0x557DC4/0x53C9F4/0x557DE0-0x557DF4 and the 0x56B2A4-0x56B2AC counters, and they
  sit between `cxr_model_bsp2_view_get_clip` (0x0039B420) and `cxr_model_bsp4_phys_get_bound_box`
  (0x003A9100), i.e. in the BSP4 render/physics code. 0x003A2BD0 calls 32 distinct helpers of the same
  unnamed 0x39/0x3A cluster. No name without that cluster.
- **0x0039EB70** (129 B) is `vt+0x30` -> `vt+0x24` on the surface returned by pair target
  `cxw_surface_get_base_frame_const`; a two-hop getter.
- **0x003C6F90** (144 B) is a re-entrancy-guarded loop: `if (!this[+0x44]) { this[+0x44] = 1;
  for (i < list(+0x78).Len()) if (elem) elem->vt+8(0); this[+0x44]--; }`. The shape (release every
  element, guarded) occurs in several container destructors and managers.
- **0x003BECC0** (254 B) takes a `CRenderContext*` - the object whose viewport record at +0x1480 is
  what 0x00243A50's rationale identifies - and starts it: it sets +0x2C = 1, clears
  +0x2618..+0x2630 and +0x1544/+0x1548/+0x154C/+0x15A8, calls 0x003C4570, clears the byte at
  `[0x55AFEC] + index*0x104 + 0x100`, sets 0x55AFF4 = 1, runs `SetDefaultReal` on the attributes at
  context+0x100, copies 0x13C bytes from its second argument into `[0x559AB0] + index*0x13C + 0x18`,
  then calls 0x0023F220 / 0x0023D5D0 on 0x559A48 and 0x00246F90 on 0x55C00C. Two readings fit equally:
  the context's `Create`, and a per-context reset before the frame. `CRenderContext` has no 2006
  definition in the tree (only forward declarations), so there is no body to separate them.

### The script-layer wrappers and templates (5)

`0x003D6370 0x003D6770 0x003D17E0 0x003DAF70 0x003DD5E0`

- **0x003D6770** (130 B) and **0x003D6370** (714 B) operate on three 0x58-byte script slots at
  `this+8`, `+0x60` and `+0xB8` with an enable mask at +0x114 (bits 1, 2, 4) and the parameter at
  `ctx+0x8C`. 0x003D6770 clears the three slots through `script_compile_bindmain_wrapper` (0x003D46D0)
  and then compiles each enabled one through 0x003D6640; 0x003D6370 is the constructor-side twin that
  also builds CStrs and zeroes a double from 0x518F90. The 2004 script wrapper layer has no 2006
  counterpart (the format string `void bindmain(int arg0, int arg1){%s; }\n` is not in the tree), so
  there is nothing to compare against; "compile the enabled script slots" is a role, and the names of
  the three slots are the unknowns.
- **0x003D17E0** (248 B) is a template instantiation: an inlined `TArray<TPtr<T>>` destructor, the
  `CArrayData` release dance (the +0x14 counter, the `+4` callback on zero, 0x00307C80 with the
  object manager 0x557AA8), then 0x002F4700 on the member. It is a destructor of any class with that
  member type.
- **0x003DAF70** (508 B) is CStr-heavy: 0x002ED710/0x002EDE30/0x002EDC10/0x002EDC80 with three
  CStr destructor calls and slots +0x38/+0x40/+0x158/+0x48/+0x1C/+0x30/+0x160. Two of those slots
  (0x38, 0x48) are the fields of the same 16-byte record this tranche's display bodies read.
- **0x003DD5E0** waits for a key: `while (!vt+0x34()) vt+0x24();` — i.e. `while (!KeyPressed())
  Update();` — then copies the pending key record from 0x003DDEB0(this+0xA24) into the caller's
  buffer and stamps the `CScanKey` table 0x4F1D18 on it. `CInputContext_XTL::KeyPressed` (0x003DD5C0,
  slot +0x34) and `Update` (0x003E7820, slot +0x24) are both already named, so the two calls are
  certain; the 2006 `CInputContext` declares no blocking wait, and the slot +0x38 is not one of its
  declared methods, so the name would be invented.

### The remaining three (3)

- **0x0037BDA0** (497 B) is sequence sampling: `cxr_anim_sequence_tracks_get_duration` (pair
  0x0037BDCA), the float constants 1.0f (0x518EF8) and 0.0001f (0x519008), the -1.0 double at
  0x519158, a table at this+0x40 indexed through 0x00015090, and a tail-jump through slot +0x40.
- **0x00326EE0** (544 B) is a nav-grid link insert: it scans an array of 0x101C-byte cells for the
  smallest 16-bit value at +4, rewrites the three 16-bit link fields (+4/+6/+8) and the reverse table
  at this+0x7C, calls 0x00325A10 per 0x200-byte entry and finishes through slot +0x18 with the record.
  Its neighbour is `block_nav_grid_get_at` (0x00327180), so the class is the block nav grid — which
  `CWorld_BlockNav` has no 2006 definition for, the reason the earlier pass gave for that family.
- **0x003E7B30** (12 B) is a thunk: `mov eax,[ecx-12]; ecx-=12; jmp [eax+0x24]`, i.e. adjust the base
  by 12 and forward to `Update()`. Which class installs it is the missing fact.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    932 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11629 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    396 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS

$ python3 -m unittest discover -s tools/function_names/tests -q
Ran 22 tests
OK
```

`coverage.py --write` after the pass: 643 observed VAs named of 2,871 (22.40%), 932 symbol rows,
reconciliation OK, 230 registry classes unchanged, 2,228 rejected and reviewed.

All four VAs are generated function starts and appear as `named` in the disposition table:

| VA | generated body | disposition |
|---|---|---|
| 0x003E6410 | `src/recomp/gen/recomp_0048.c:22405` | `named,,,localize_substitute_keys` |
| 0x003E9120 | `src/recomp/gen/recomp_0048.c:31293` | `named,,,ctexturecontainer_videoxmv_on_refresh` |
| 0x003CB5C0 | `src/recomp/gen/recomp_0046.c:11710` | `named,,,script_parse_add` |
| 0x003CC800 | `src/recomp/gen/recomp_0046.c:14979` | `named,,,script_compile_source` |

Files changed:

- `tools/function_names/known_symbols.csv` — four rows appended (932 rows, 7 fields, no duplicate VAs
  or names).
- `pipeline/omarchy-profile-20261203/coverage-20261205.md` — the numbers table, the literal
  denominator rows, the audit-trail row and the prose counts, so the report-consistency tests pass.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated by `coverage.py --write`.
- `tools/function_names/{string,const,combined}_matches.csv` — rewritten by re-running the three
  matchers before any symbol was added, so their queue is the pre-pass state.
