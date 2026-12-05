# The six thin families, 2026-12-05

`coverage.py --families` ends at six classes with three observed-but-unnamed slot entries each:
`CMSound_Codec_XACM`, `CSoundContext_Xbox`, `CXR_EngineImpl`, `CXR_Model_TriangleMesh`,
`CXW_Surface` and `CXW_SurfaceSequence`. This pass names 10 of the 18, 8 high and 2 medium.
Eight stay unresolved with the body that would settle them, and two of the six rows are longer
than their table.

| | CMSound_Codec_XACM | CSoundContext_Xbox | CXR_EngineImpl | CXR_Model_TriangleMesh | CXW_Surface | CXW_SurfaceSequence |
|---|---|---|---|---|---|---|
| table in the image | 0x004F271C | 0x00517320 | 0x005124D8 | 0x005148A0 | 0x00513BB8 | 0x00513B68 |
| slots in the row | 15 | 80 | 65 | 52 | 21 | 20 |
| slots in the real table | 15 | 79 | 61 | 52 | 21 | 20 |
| observed-unnamed entries in the row | 3 | 3 | 3 | 3 | 3 | 3 |
| of those, inside the real table | 3 | 2 | 3 | 3 | 3 | 3 |
| labelled this pass | 2 | 0 | 2 | 0 | 3 | 3 |
| high / medium | 2 / 0 | - | 2 / 0 | - | 2 / 1 | 2 / 1 |
| driven by a body / copied at an identical offset | 2 / 0 | - | 2 / 0 | - | 2 / 1 | 2 / 1 |
| unresolved | 1 | 3 | 1 | 3 | 0 | 0 |
| new `known_symbols.csv` rows | 2 | 0 | 2 | 0 | 3 | 2 |

`CXW_SurfaceSequence` contributes three slot rows but two symbols: `+0x01C` and `+0x020` are the
same 51 bytes at 0x00355D60, so they take one name between them.

Coverage after the pass: named 590 -> 599 of 2871 observed, labelled slots 2698 -> 2708 of 11638,
symbol rows 879 -> 888.

## Table ends

Four rows are exactly as long as the class's table. Two are not.

- **CMSound_Codec_XACM, 15 slots.** The constructor `0x0002E9C0` installs `0x004F271C`; the 15th
  entry is at `+0x038` and `+0x03C` is the ASCII text `CPar...` (a `.rdata` string), so the row is
  the whole table.
- **CXR_Model_TriangleMesh, 52 slots.** `+0x0CC` is the last function pointer; `+0x0D0` is the
  string `SPECIAL_...`. No overrun, unlike the sibling decal container that the earlier pass
  trimmed to seven slots.
- **CXW_Surface, 21 slots.** `+0x054` is zero and `+0x058` is the table whose slot 0 returns
  `0x00545E68` (`CXW_SurfaceKeyFrame`).
- **CXW_SurfaceSequence, 20 slots.** `+0x050` is the first entry of `CXW_Surface`'s own table
  (`0x513B68 + 20*4 = 0x513BB8`, slot 0 returns `0x00545D64`), so the two tables are adjacent and
  the row is exact.
- **CXR_EngineImpl, row 65, table 61.** `+0x0F4` starts a four-entry CReferenceCount sub-object
  table at `0x5125CC` - the same constructor (`0x00338810`) stores that address at `this+0x110` -
  and `+0x108` is a descriptor-tagged table (`0x00545DC8`, `CTextureContainer_ShadowDecals`).
  The four rows `+0x0F4..+0x100` are not CXR_EngineImpl slots; all three work-list entries are
  inside the real 61.
- **CSoundContext_Xbox, row 80, table 79.** `+0x13C` holds `0x003EBAE0`, the deleting destructor of
  a class whose one-entry vtable sits at `0x51745C`: its destructor body `0x003EBB10` stores
  `0x51745C` at `[this]` and unlinks a list at `+0x88..+0x90`, whereas CSoundContext_Xbox's own
  destructor `0x003EFDF0` stores `0x517320`. The next bytes are the string `snd_restart`. One row
  of that class's three-entry work list, `+0x13C`, is therefore not a slot at all.

## CXW_Surface - 3 of 3

The retail table keeps both `GetBaseFrame` overloads virtual, which is the `#ifndef
PLATFORM_CONSOLE` branch of the 2006 header (XRSurf.h:765-775). A walk that takes the console
branch and skips them reads the rest of the table two slots early; the bodies below fix the real
order:

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x01C` | 0x00356E90 | `GetSurface` | high | requirements mask, options xor, popcount, next-surface walk |
| `+0x024` | 0x00356F20 | `GetBaseFrame` (const) | medium | 61 bytes, calls sequence `+0x20` with this |
| `+0x028` | 0x00356FA0 | `GetFrame` | high | clamps the sequence index, calls sequence `+0x24` |

**`+0x01C`.** Every branch of the 133-byte body is in `CXW_Surface::GetSurface(int, int)`
(XRSurf.cpp:1952-1987): null `this` returns 0, `BestDiff` starts at 32, each surface is accepted
only when `(m_Requirements & _Caps) == m_Requirements` (the int16s at `this+0x20` and `+0x22`), an
exact `m_Options` xor returns at once, otherwise the popcount over bits 0..7 is compared with the
best and kept when lower, and the walk follows the next-surface pointer at `this+0x2C`. The
fallback returns `this`. Nothing else in the class tests two option words and a bit count.

**`+0x024`.** 61 bytes: it checks the sequence array pointer at `this+0x28` and its length, raises
Error through `0x002F3910`/`0x004252B0` when empty, then calls the sequence's vtable `+0x20` with
the surface as the argument. Its twin at `+0x020` is byte-identical apart from the call target and
calls sequence `+0x1C` instead, so the pair is the two `dllvirtual GetBaseFrame` overloads
(XRSurf.h:774-775). The const one is recorded at `+0x024` because that is the declaration order;
the 61 bytes do not distinguish them, which is why it is medium.

**`+0x028`.** Three arguments, and the body is the clamp of `CXW_Surface::GetFrame`
(XRSurf.cpp:2016-2023): `_iSeq < 0` becomes 0, `_iSeq >= nSeq` becomes `nSeq-1`, then
`GetSequence(_iSeq)->GetFrame(_Time, _pTmpStorage)` through sequence vtable `+0x24`. The sequence
side of that call is confirmed independently below.

Two neighbouring rows back the mapping: `+0x030` is the shared Error raiser `0x003EB340`
(`Write`, never implemented in the read-only resource path) and `+0x020`/`+0x024` are the
GetBaseFrame pair, leaving `+0x01C` as the only slot between `Duplicate` and that pair - exactly
where the header declares `GetSurface`.

## CXW_SurfaceSequence - 3 of 3

The front of this table is not the 2006 order at all. `+0x014` is `Duplicate` (it allocates
`0x20` bytes, stores table `0x513B68` and zeroes the fields), `+0x018` is
`GetFrameAndTimeFraction(const CMTime&, int&, fp32&, CMTime&)`: four arguments, it writes 0 to
the int reference, 0.0f to the float reference and the time to the CMTime reference, which is the
inline helper at XRSurf.h:585 made virtual in 2004. Then:

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x01C` | 0x00355D60 | `GetBaseFrame` | high | key array, length check, Error, element 0 |
| `+0x020` | 0x00355D60 | `GetBaseFrame` (const) | medium | same 51 bytes |
| `+0x024` | 0x00355F40 | `GetFrame(const CMTime&, CXW_SurfaceKeyFrame*)` | high | writes the time into key 0 when under two keys |

**`+0x01C`.** 51 bytes: `eax = [this+8]` (the thin key-frame array), reject null or empty, raise
Error through `0x002F3910`/`0x004252B0`, then return `array+4`, element 0. XRSurf.cpp:1468-1489 is
that check and `return &m_lKeyFrames[0]`, including the Error text. The independent anchor is
`CXW_Surface`'s non-const `GetBaseFrame` (`+0x020`, 0x00356F60), which calls exactly this slot with
the surface as its argument - and its const twin calls `+0x020`.

**`+0x024`.** Two arguments. Under two key-frames it reads the CMTime argument (a double load from
the reference) and writes it to key 0's `+0xB0` and `+0xB8`, returning key 0. That is the
commented "x06 revert" branch at XRSurf.cpp:1530-1548, which sets `m_AnimTime` and
`m_AnimTimeWrapped` on the single key. Otherwise it runs `GetFrameAndTimeFraction`. The caller
`CXW_Surface::GetFrame` (0x00356FA0) reaches it through sequence `+0x24` with `(Time, storage)`,
and no other two-argument method of the class returns a key frame.

## CXR_EngineImpl - 2 of 3

The labelled block already fixes every semantic neighbour (`GetDebugFlags` +0x088, `GetVBM` +0x090,
`VBM_Begin` +0x0DC, `VBM_ClearDependencies` +0x0E4), so both names here are read against a known
sequence rather than from the 2006 offsets alone.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x08C` | 0x00334FB0 | `GetShader` | high | 7 bytes, `eax = this + 0x130` |
| `+0x0D8` | 0x0033B8D0 | `VBM_End` | high | ClearDependencies, depth = -1, shader OnEndFrame |

**`+0x08C`.** Seven bytes: `lea eax,[ecx+0x130]; ret`. `this+0x130` is not a pointer member but
the by-value `CXR_Shader m_Shader` object: the CXR_EngineImpl constructor `0x00338810` passes
`esi+0x130` as the `this` for `0x00322B70`, and `0x00322B70` is the install site
`known_vtables.csv` records for CXR_Shader's table `0x00511D50`. `GetShader` (XREngine.h:406) is
the only declared accessor returning a shader; in 2006 it is `M_FORCEINLINE` and reads the
render-time `m_pShader` pointer, so the 2004 build kept it virtual and returned the engine's own
shader object instead. The slot sits between `GetDebugFlags` and `GetVBM`, where the 2006 header
declares it.

**`+0x0D8`.** The 86-byte body ends with the three statements of `VBM_End` in source order: a call
to its own `+0x0E4` (VBM_ClearDependencies, which tail-jumps `GetFogState()->+0x38`), a store of
`-1` at `this+0x120` (`m_iCurrentVBMDepth`), and a tail jump through `m_Shader`'s vtable `+0x2C`.
That slot holds `0x00048490`, three bytes `mov al,1; ret`, which is CXR_Shader::OnEndFrame
compiled - XRShader.cpp:1396-1403 is `return true;`. XREngine.cpp:2400-2421 is
`VBM_ClearDependencies(); m_iCurrentVBMDepth = -1; m_Shader.OnEndFrame();` and no other method of
the class pairs a dependency clear with the depth reset and the shader end-of-frame. The neighbour
`+0x0DC` confirms the reading: it stores `m_iCurrentVC` (`this+0x118`) into `this+0x120`, which is
`VBM_Begin`'s last statement.

**Unresolved (1).** `+0x0E0` 0x0033B990, 308 bytes, one argument. It tests flag bits `0x800000`
and `0x400000` at `this+0xE4`, builds a CRC_Viewport-shaped record on the stack (single bytes 2
and 4 written at frame `+0x3C`/`+0x4C`), calls the engine slot `+0x90` twice with three arguments,
calls `SetDefaultAttrib` (`+0x0AC`), locks the global at `0x559A48` and decrements the counter at
`0x559B3C`, raising Error when it reaches zero. It sits between `VBM_Begin` and
`VBM_ClearDependencies`, where the 2006 `CXR_EngineImpl` declares nothing. `Engine_PostProcess` is
the only screen-pass method in the class, but in 2006 it is a `CXR_Engine` base virtual with three
arguments (XREngine.h:395) and this build has no PostProcess slot at `+0x070` - the retail derived
block also has no `Create_ColorCorrectionTextureContainer` and no `Engine_RVC_RestorePortals`, so
the 2004 derived block differs from the 2006 declaration and the name would be a guess.

## CMSound_Codec_XACM - 2 of 3

The class has no definition anywhere in `/tmp/sbengine` (the Xbox codec file was stripped;
`known_classes.csv` records "no class definition in the 2006 reference source"), but its base
`CSCC_Codec` is declared in full in `MSound_Codec.h`, and the two throwing slots date the layout:

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x014`, `+0x018` | 0x003EB340 | `CreateEncoder`, `AddData` | - | shared Error raiser (Not implemented) |
| `+0x01C` | 0x0002DE00 | `CreateDecoder` | high | builds the decoder and fills the format |
| `+0x020` | 0x0002E4D0 | `GetData` | high | decodes 4 arguments, rewinds via `+0x02C` |
| `+0x024` | 0x000CF3D0 | 4-argument false stub (not labelled) | - | 5 bytes, `xor al,al; ret 16` |
| `+0x028` | 0x0002DF70 | unresolved | - | state-dependent bool |
| `+0x02C` | 0x0002DF90 | `SeekData` (unlabelled) | - | offset 0 resets, other offsets false |
| `+0x030` | 0x0002DF60 | `GetDataSize` (unlabelled) | - | returns `[decoder+8]` |
| `+0x034` | 0x0002DBD0 | `Close` (unlabelled) | - | drains, destroys and frees the decoder |

**`+0x01C`.** 349 bytes, one int argument. It frees any previous decoder at `this+0x18` through
`0x00307C80`, builds a CStr from `m_Format` (`this+8`) and calls `0x002FC740` with `0x4800`,
dispatches on the decoder object's own `+0x10`, allocates 0x80 bytes and writes the format fields
back (`+0x14/+0x18/+0x1C/+0x20/+0x24/+0x58/+0x5C`) before returning 1. `CreateDecoder(int _Flags)`
is the only decoder-interface method that takes one int and must "fill the codec format structure"
(MSound_Codec.h:103). The two slots before it are the shared Error raiser, i.e. this codec is
decode-only, so the third virtual is the decoder create.

**`+0x020`.** `ret 16`, four stack arguments. The body is the decode pump: when the decoder's
counter at `+0x10` is >= 0 it calls the 946-byte block routine `0x002DFC0` on `decoder+0x60`,
marks the packet used (`decoder+0x10 = -1`) and calls `0x002E3A0` with the out-parameter block; at
end of stream it tests the bool argument at `[esp+0x24]` and calls its own `+0x02C` with 0. That
last call is the seek-to-zero body at `0x002DF90`, which closes the loop: `GetData` is the only
four-argument pure method of the decoder interface (MSound_Codec.h:104) and its contract is
"return false to signify that stream is over".

**Unresolved (1).** `+0x028` 0x0002DF70, 32 bytes, no arguments: it returns true when the
decoder's field at `+0x10` is negative, otherwise the bool the block routine returns for
`decoder+0x60`. The 2006 base's 0-argument virtuals are `GetCodecInfo` (returns `void*`),
`GetDataSize` (this table's is the 7-byte field read at `+0x030`), `Close` (the destroyer at
`+0x034`, 0x0002DBD0) and `WantDelete` (a constant `return true`). A state-dependent bool has no declared
counterpart in the 2006 header, and the 2004 `CSCC_Codec` declaration is not in the tree.

## CSoundContext_Xbox - 0 of 3

The class has no source definition, and the 2004 table does not follow the 2006 base either:
`Chn_SetVolume` is the ninth `CSoundContext` virtual (MSound.h:1168) but is the eighth
`CSoundContext` slot here, and the 2-argument no-op at `+0x038` (`0x002F7550`, three bytes
`ret 8`) fits none of the 2006 declarations that would fill the span. One of those declarations is
therefore absent and at least one slot is an Xbox-only virtual, which shifts every offset
inference before `Chn_SetVolume` and rules out naming a getter from its slot alone.

- **`+0x02C` 0x003EB840**, 4 bytes, `mov eax,[ecx+0x34]; ret`. A 0-argument pointer getter.
  `GetInterfaceLock` returns a `NThread::CMutual&` and would compile to `lea`, so the slot is one
  of `GetWCIDInfo`, `Wave_GetContext` or `GetDebugStrings`; the Xbox member layout that would
  separate them is not in the tree, and the shifted block above means the slot index cannot pick
  one either.
- **`+0x124` 0x003F2030**, 368 bytes, no arguments. Clamps the double at `this+0x2D8` to zero,
  adds the frame delta (through `0x002F3940` and `0x0002C750`), then raises the float at
  `this+0x2E0` to the result. No 0-argument 2006 method has that shape: `MultiStream_Pause` and
  `MultiStream_Resume` forward to `CSC_DualStream` and destroy or restart voices
  (MSound_CoreDualStream.cpp:320), `Wave_PrecacheFlush` and `Refresh` do container work, and the
  fade clock on the `CSC_DualStream` side lives in `+0x104`'s helper.
- **`+0x13C` 0x003EBAE0**, 37 bytes, is not a slot of this class at all: it is the deleting
  destructor of the one-entry table at `0x51745C` (see **Table ends**). The row overrun is the
  finding; the entry needs a row on its own class, which has no registry descriptor.

## CXR_Model_TriangleMesh - 0 of 3

The three entries are the same ones the earlier pass left, and the row is exact (52 slots to
`+0x0CC`, then the `SPECIAL_` string), so they are genuine slots rather than a neighbour problem.
They sit in the derived physics block: the 2006 `CXR_PhysicsModel` declares sixteen virtuals from
`+0x088`, the retail table carries eighteen there, and two of them are 2004-only.

- **`+0x090` 0x00376D20**, `ret 12`. Copies sixteen dwords into `this+0x90`, calls `0x0003DD20` on
  `this+0xD0` (the matrix inverse) and stores its third argument at `this+0x110`. A setter, and no
  declared `Set*` on either base takes three arguments; the 2006 `Phys_Init` at that offset takes
  one.
- **`+0x0A4` 0x00376E00**, `ret 16`. Reads bits 3..7 of the word its fourth argument points to,
  compares the result with 1 and 2 and tail-calls its own `+0xC8` or `+0xCC`, returning 0
  otherwise. No declared method on the class takes four arguments and dispatches that way; the
  five-bit field is a light or material type, not a name.
- **`+0x0CC` 0x00377330**, `ret 16`. 1,932 bytes, the last slot of the table: reads `this+0x110`,
  `+0x90` and `+0x34`, subtracts two argument vectors and calls `0x0004EFB0`, `0x0003DD20`,
  `0x00305BD0` and `0x0040A2E0`. It is a large per-instance render or physics update whose
  declaration is not in the 2006 header.

A 2004 `CXR_PhysicsModel` header would settle all three; the 2006 one cannot, because the two
extra retail slots mean the derived block was re-declared between the builds.

## What this pass changed in the picture

- `CXW_SurfaceSequence`'s `+0x018` is a virtual `GetFrameAndTimeFraction`, inline in 2006. Any
  future walk of that table must count it, or every later slot reads one position early.
- `CXW_Surface` keeps the two `GetBaseFrame` overloads virtual, so the 2006 `#ifdef
  PLATFORM_CONSOLE` inline path did not compile in this build.
- `CXR_EngineImpl`'s table ends at 61 slots, not 65; the four extra rows are a member sub-object's
  CReferenceCount table and the head of `CTextureContainer_ShadowDecals`.
- `CSoundContext_Xbox`'s table ends at 79 slots; the 80th row points into a different class's
  one-entry vtable.

## Files

- `tools/function_names/known_families_slots.csv` - 10 rows, one per named slot (240 -> 250).
- `tools/function_names/known_symbols.csv` - 9 rows, 879 -> 888: 2 codec, 2 engine, 3 surface,
  2 sequence, no duplicate VAs, every VA a function start. The two `GetBaseFrame` slots share one
  symbol because they share one address.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - those 9 VAs moved from rejected
  to named (590 -> 599 named).
- `pipeline/omarchy-profile-20261203/thin-families-20261205.md` - this report.

`python3 tools/function_names/coverage.py --audit-parser` still prints 548 / 442 / 449 / 818,
PASS; `--check`, `--audit-disposition` and `--audit-csv` pass, and the 22 tool tests pass
(`python3 -m unittest discover -s tools/function_names/tests`).
