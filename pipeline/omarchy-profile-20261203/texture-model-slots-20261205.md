# Texture containers and the two CXR custom models, 2026-12-05

`CTextureContainer_Blur`, `CTextureContainer_RenderCallback`, `CTextureContainer_Screen`,
`CXR_Model_Impact` and `CXR_Model_Particles` were the last five families with observed slot entries
and no name. Between them the five rows in `known_vtables.csv` carry 32 entries whose VA appears in
the profile dumps and has no `known_symbols.csv` row. This pass labels 26 of them and refuses six:
four are not the class's slots at all - two rows run into the table of the next object in `.rdata` -
and two are `CTextureContainer_Blur` virtuals the 2006 source no longer declares.

21 of the 30 `known_families_slots.csv` rows are body readings against the 2006 implementation (four of
them the `MRTC_GetRuntimeClass` slot the rows did not yet carry), and nine are address-identical copies
- the same VA at the same offset in a sibling table. 22 new `known_symbols.csv` rows.

| | Blur | RenderCallback | Screen | Impact | Particles |
|---|---|---|---|---|---|
| rows in `known_vtables.csv` | 29 | 39 | 25 | 51 | 40 |
| slots in the real table | 29 | 24 | 25 | 40 | 40 |
| observed-unnamed entries in the row | 7 | 7 | 7 | 5 | 6 |
| of those, inside the real table | 7 | 5 | 7 | 3 | 6 |
| labelled entries among those | 5 | 5 | 7 | 3 | 6 |
| rows written (with the descriptor slot) | 6 | 6 | 7 | 4 | 7 |
| of those, copy / body | 0 / 6 | 4 / 2 | 3 / 4 | 0 / 4 | 2 / 5 |
| unresolved | 2 | 0 | 0 | 0 | 0 |
| refused as overrun | 0 | 2 | 0 | 2 | 0 |
| new `known_symbols.csv` rows | 6 | 3 | 4 | 4 | 5 |

## Table ends

Every row was checked against the constructor's installed address and the next table's slot 0 before
anything was labelled.

| class | table | slots | end | what follows |
|---|---|---|---|---|
| `CTextureContainer_Blur` | 0x00512658 | 29 | `+0x070` | a zero word at `+0x074`, then `CTextureContainer_EnginePortals` at 0x005126D0 |
| `CTextureContainer_RenderCallback` | 0x00512730 | 24 | `+0x05C` | a 16-slot unregistered texture-container table at 0x00512790 |
| `CTextureContainer_Screen` | 0x005127D0 | 25 | `+0x060` | the string `xr_modeoverride<i_expr>` at 0x00512834 |
| `CXR_Model_Impact` | 0x004FF4D0 | 40 | `+0x09C` | the `CModelHistory2` table at 0x004FF570 |
| `CXR_Model_Particles` | 0x004FFDE0 | 40 | `+0x09C` | the string `CXR_Model_Particles` at 0x004FFE80 |

Two rows overrun. The `CTextureContainer_RenderCallback` row has 39 entries for a 24-slot table:
`+0x060` holds 0x0002C370, the `CReferenceCount` descriptor getter, followed by the `CObj`-shaped
prefix (`VirtualCheck`, a destructor at `+0x068`, `ClassName`, `Delete`), so a fresh table starts
there. That table is 16 slots long (0x00512790 to the Screen table at 0x005127D0) and belongs to an
unregistered class: its constructor 0x003380F0 installs it and the code at 0x00338E07 that calls the
constructor overwrites slot 0 with 0x00512488 for the derived object. The 15 entries `+0x060`..`+0x098`
are that class's slots 0 to 14, and `+0x090`/`+0x098` are two of the target entries.

The `CXR_Model_Impact` row has 51 entries for a 40-slot table: `+0x0A0` is 0x0010C020, six bytes
returning 0x0053A968, and `[0x0053A968]` resolves to `CModelHistory2`. The next entries are that
class's `CObj` prefix (0x002EBFA0 deleting destructor at `+0x0A8`, `ClassName` at `+0x0AC`,
`Delete` at `+0x0B0`), and `+0x0B4`..`+0x0C8` are the `CXR_VBOperator` cluster around 0x0010F7xx -
`+0x0BC` is 0x0010F820, already the named `cxr_vboperator_on_test_hw_accelerated`. The 11 entries
`+0x0A0`..`+0x0C8` belong to `CModelHistory2` and its tail. The `CModelHistory2` descriptor is not a
guess: the particles `GetBound_Box` at `+0x044` dynamic-casts the anim state's model instance against
exactly that descriptor, so the object is in this hierarchy.

`CTextureContainer_Blur` and `CTextureContainer_Screen` are the right length, and so is
`CXR_Model_Particles`.

## The 2004 texture hierarchy is one class, not two

The 2006 source splits `CTextureContainer` (26 virtuals, 31 slots with the `CObj` prefix) from
`CTextureContainer_Render`. The 2004 build does not: every texture-container table shares one
24-slot base (five `CObj` slots and 19 virtuals) and the render-texture work is in it.

The anchor is the base class's own table, 0x00517C08, installed by `CTextureContainer::CTextureContainer`
at 0x003FA0D0. That constructor stores `m_iTextureClass` at this+0x08, the context at this+0x0C, the
refresh-list pointers at this+0x10/+0x14 and then calls `AddTextureClass` through the context's `+0x8C`,
which is the 2006 field order. The table gives the method order directly:

| slot | body | method |
|---|---|---|
| `+0x014` | empty, ret 4 | `Create(void*)` |
| `+0x018` | empty | `OnRefresh` |
| `+0x01C` | 0x004149B8, the pure-call stub | `GetNumLocal` |
| `+0x020` | `CStrF("TxtClass %d, Local %d", m_iTextureClass, _iLocal)` (format string 0x004F36CC) | `GetName` |
| `+0x024` | `mov eax,-1; ret 4` | `GetLocal` |
| `+0x028` | 0x004149B8 | `GetTextureID` |
| `+0x02C` | empty, ret 12 | `SetTextureParam` |
| `+0x030` | `xor eax,eax; ret 8` | `GetTextureParam` |
| `+0x034` | empty, ret 12 | `SetTextureParamfv` |
| `+0x038` | empty, ret 12 | `GetTextureParamfv` |
| `+0x03C` | 0x004149B8 | `GetTextureDesc` |
| `+0x040` | zeroed `CTC_TextureProperties` | `GetTextureProperties` |
| `+0x044` | `xor eax,eax; ret 8` | (no 2006 counterpart) |
| `+0x048` | empty, ret 8 | (none in 2006) |
| `+0x04C` | empty, ret 4 | (none in 2006) |
| `+0x050` | empty, ret 8 | `BuildInto(int, CRenderContext*)` |
| `+0x054` | 0x004149B8 | `BuildInto(int, CImage**, int, int, int, int, uint32)` |
| `+0x058` | 0x00379950 | `Create(int, CXR_Engine*)` |
| `+0x05C` | 0x001CAB60 | `PrepareFrame(CPnt)` |

That is 24 slots. `GetContainerName`, `GetContainerSortName`, `GetFirstMipmapLevel`,
`GetVirtualTexture`, `OpenPrecache` and `ClosePrecache` have no slot in the 2004 table at all, which
is why a header walk mislabels this class; `GetName` in particular sits where the 2006 header puts
`GetContainerName`, and only the format string settles it.

`CTextureContainer_Render` adds no virtual: it overrides `+0x01C` (0x00336350, `m_lTxtInfo.Len()`),
`+0x028` (0x00336360), `+0x03C` (0x00336380), `+0x040` (0x003375C0), `+0x050`, `+0x054` and
`+0x058` (0x00336130), and keeps the base `+0x05C`. The evidence for that grouping is the tables
themselves: those addresses fill the same offsets in Blur, RenderCallback, Screen, ScreenCopy,
EnginePortals and ShadowDecals, and nothing else does.

The record array is reached through this+0x20, which holds the `CArrayData*` of a `TArray`-shaped
member embedded behind the `CObj` subobject at this+0x1C. Its heap list sits at `CArrayData+0x18`
(the virtual `Delete` at +0 pushes `m_Len` to +4) and each element is 12 bytes, `{TextureID, iVC,
uint16 w, uint16 h}` - a `CRenderTextureInfo` without the 2006 `m_Format`.

## CTextureContainer_Blur - 5 of 7

29 slots, no overrun. Five entries named, two refused.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x000` | 0x0002F030 | `MRTC_GetRuntimeClass` | high | `mov eax,0x00545CC4; ret` - the Blur descriptor |
| `+0x028` | 0x00336360 | `GetTextureID` | high | `m_lTxtInfo[_iLocal].m_TextureID` |
| `+0x03C` | 0x00336380 | `GetTextureDesc` | high | `*_Ret_nMipmaps = 1`, then `CreateVirtual(w, h, format, 0x20)` |
| `+0x040` | 0x003375C0 | `GetTextureProperties` | high | `m_Flags = 0x7F`, zero filters |
| `+0x050` | 0x00337610 | `BuildInto` | high | 2020 bytes, the blur passes over the mip chain |
| `+0x05C` | 0x00336D30 | `PrepareFrame` | high | `w >> i`, `h >> i` per mip level |

**`+0x028`, `+0x03C`.** Nineteen and 75 bytes. `+0x028` loads this+0x20 (the array's `CArrayData`),
its list at +0x18, indexes 12-byte records and returns the first dword. `+0x03C` writes 1 to
`*_Ret_nMipmaps`, then, when the image argument is non-null, calls its `+0x28` with the record's
uint16 width (+8) and height (+0xA) and the constants 0x20/0x24, and returns 0.
`CTextureContainer_Render::GetTextureID` (XREngine.cpp:356-360) and `GetTextureDesc`
(XREngine.cpp:362-371) are those two bodies; both addresses fill the same offsets in all six
render-texture tables, so the symbols carry the base class name rather than Blur's.

**`+0x040`.** 71 bytes: `m_Flags = 0x7F`, filters zeroed. The two classes that override this slot
differ only in the flags word - Screen's 0x00336C30 writes 0x187F - and 0x800/0x1000 are exactly
`CTC_TEXTUREFLAGS_BACKBUFFER` and `BACKBUFFERDISCARDOLD`, the two bits
`CTextureContainer_Screen::GetTextureProperties` adds over the Render version (XREngine.cpp:772-779).
That pair fixes the slot for both classes.

**`+0x050`.** 2020 bytes with a 0x1FC frame. It indexes `m_lTxtInfo` by its first argument (width at
+8, height at +0xA), opens the render context at 0x559A48 and runs the downsample and combine passes,
reading the blur parameters at this+0x24, +0x28..+0x34, +0x38 and +0x3C. The slot is
`CTextureContainer_Render::BuildInto(int, CRenderContext*)`: RenderCallback fills this offset with
`if (m_pfnCallback) m_pfnCallback(_iLocal, _pRC, m_pData)` (XREngine.cpp:838), EnginePortals with the
`m_iLocalEnabled` guard, ShadowDecals with its `1.0f/0/7` call, and Screen with the empty
`// Nada...`.

**`+0x05C`.** 79 bytes: writes `arg0 >> i` to record[i].m_Width and `arg1 >> i` to record[i].m_Height
over the whole array. `CTextureContainer_Render::PrepareFrame` (0x00336300) writes the same two
fields without the shift, which is what the other containers keep; Blur halving per mip level is the
same method with the pyramid applied.

**Refused, `+0x060` (0x00336D80).** 240 bytes, five arguments. It stores its first at this+0x24, its
third at +0x38 and its fourth at +0x3C; on the first iteration it copies two floats from argument 1
into +0x28/+0x2C and two from argument 4 into +0x30/+0x34, on later ones it writes 0/0/1/1; it then
dirties and precaches every texture and returns the last record's `m_TextureID` after clearing +0x24.
The fields are the ones BuildInto reads, so this is the setter that configures a blur pass - but
`CTextureContainer_Blur` has no declaration in the 2006 source, and the argument list (int, CVec2,
int, int, CVec2) does not match any 2006 method in the family. Naming it would be a guess.

**Refused, `+0x068` (0x000896F0).** 46 bytes: if the pointer argument is non-null, it reads the dword
at -4, and either calls `[ptr]->+0x08(3)` or frees the block at `ptr-4` through 0x00307C80. That is a
reference-counted release helper, and the same address is `CLogFile`'s `+0x028`, so it says nothing
about Blur's declaration - it is a folded template instantiation.

## CTextureContainer_RenderCallback - 5 of 7, two overrun

24 slots. The row's `+0x060`..`+0x098` are the 16-slot table at 0x00512790, not this class.

| slot | VA | name | conf | copy or body |
|---|---|---|---|---|
| `+0x000` | 0x0002F020 | `MRTC_GetRuntimeClass` | high | body - 0x00545ECC |
| `+0x028` | 0x00336360 | `GetTextureID` | high | copy of Blur `+0x028` |
| `+0x03C` | 0x00336380 | `GetTextureDesc` | high | copy of Blur `+0x03C` |
| `+0x040` | 0x003375C0 | `GetTextureProperties` | high | copy of Blur `+0x040` |
| `+0x058` | 0x00336130 | `Create` | high | body - the AllocID loop |
| `+0x05C` | 0x00336300 | `PrepareFrame` | high | copy of Blur `+0x05C` |

**`+0x058`.** 137 bytes, two arguments. It stores the engine argument at this+0x18, then walks the
record array calling `m_pTC->AllocID(m_iTextureClass, i, NULL)` for each entry and setting width and
height to 0x100. `CTextureContainer_Render::Create` (XREngine.cpp:308-320) is that loop statement for
statement, and this+0x18 is the `m_pEngine` the Screen `GetSnapshot` and the EnginePortals `BuildInto`
read at the same offset.

One part of that body has no 2006 counterpart: before the loop it calls 0x002F4CA0 with its first
argument as the new length and `&this+0x1C` as the array. That is a `SetLen` on the member behind the
`CObj` subobject at this+0x1C, which the 2006 header does not have at all. It does not weaken the
name - the AllocID loop is unique to `Create` in the family - but it is recorded here rather than
explained away.

**Refused, `+0x090` (0x00340350) and `+0x098` (0x00338010).** Both sit in the 0x00512790 table. The
first is four bytes returning `[this+0x24]`, the second is 169 bytes that reads `[this+0x1C]` and
builds a string; neither has any relation to a render callback, and the class that owns them has no
registry descriptor, so it has no table row to label them against.

## CTextureContainer_Screen - 7 of 7

25 slots, the base 24 plus `GetSnapshot` at `+0x060`. Nothing overruns.

| slot | VA | name | conf | copy or body |
|---|---|---|---|---|
| `+0x000` | 0x0002F000 | `MRTC_GetRuntimeClass` | high | body - 0x00545DF0 |
| `+0x028` | 0x00336360 | `GetTextureID` | high | copy of Blur `+0x028` |
| `+0x03C` | 0x00336380 | `GetTextureDesc` | high | copy of Blur `+0x03C` |
| `+0x040` | 0x00336C30 | `GetTextureProperties` | high | body - `m_Flags = 0x187F` |
| `+0x058` | 0x00336130 | `Create` | high | copy of RenderCallback `+0x058` |
| `+0x05C` | 0x00336BB0 | `PrepareFrame` | high | body - an 18-byte thunk into 0x00336300 |
| `+0x060` | 0x00336BD0 | `GetSnapshot` | high | body - precache and dirty one screen |

`+0x000` is the entry the `--families` count includes for this class: the descriptor getter is
observed once (the pause dump) and carried no symbol. It is the same `mov eax, imm32; ret` every
class emits, and the descriptor resolves to `CTextureContainer_Screen`.

**`+0x05C`.** `CTextureContainer_Screen::PrepareFrame` (XREngine.cpp:732-738) contains nothing but
`CTextureContainer_Render::PrepareFrame(_TextureSize)`, which the compiler emits as a thunk that
re-pushes both arguments into 0x00336300. ScreenCopy shares the address, and no other container does.

**`+0x060`.** 84 bytes. It takes `m_lTxtInfo[_iScreen].m_TextureID`, then, when a render context is
passed, precaches and dirties that id through the context at 0x559AB8, and otherwise goes through
`m_pEngine` (this+0x18): `+0xA8` (GetTC), `+0x78` (MakeDirty) and 0x00244660, which touches the id's
byte in the per-frame use table at 0x559ABC.
`CTextureContainer_Screen::GetSnapshot` (XREngine.cpp:740-757) is that if/else over the same id, and
the slot is the class's only addition over the base table, which matches the 2006 declaration
(GetSnapshot is Screen's only new virtual).

## CXR_Model_Impact - 3 of 5, two overrun

40 slots (the same count as Debris, Particles and the other `CXR_Model_Custom` classes). `CXR_Model_Impact`
declares no virtual of its own: every slot is the base's or `CXR_Model_Custom`'s, or an override of one.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x000` | 0x00110A10 | `MRTC_GetRuntimeClass` | high | `mov eax,0x0054614C; ret` |
| `+0x044` | 0x00185A50 | `GetBound_Box` | high | `m_BoundRadius` into max, negated into min |
| `+0x048` | 0x00186150 | `PreRender` | high | engine to this+0x34, then forward to own `+0x98` |
| `+0x04C` | 0x00186170 | `OnRender` | high | nine arguments, then `+0x90` (Render) |

**`+0x044`.** 107 bytes: the fp32 at this+0x24 goes into box+0xC..+0x14 and its negation into
box+0x00..+0x08. `CXR_Model_Custom::GetBound_Box` (XRCustomModel.cpp:32-36) is
`_Box.m_Max = m_BoundRadius; _Box.m_Min = -m_BoundRadius;`, and this+0x24 is the `m_BoundRadius` the
Custom constructor sets. The 34-slot models that do not derive from Custom keep the all-zero
`CXR_Model::GetBound_Box` (0x00312C90, 24 zero bytes) at this offset, which is what fixes the pair.

**`+0x048`.** 28 bytes, six arguments: stores argument 0 at this+0x34 and tail-calls its own `+0x098`
with the anim-state and world-matrix arguments. `PreRender` is the 6-argument virtual the labelled
FogVolume and TriangleMesh rows place at `+0x048`, and the base body there is the empty 6-argument
stub 0x00364EA0. The body is thin - the name rests on the slot and the arity - and the forward target
`+0x098` is an empty two-argument slot in `CXR_Model_Custom`'s own block that this pass does not name.

**`+0x04C`.** 419 bytes, nine arguments - the only nine-argument virtual on `CXR_Model`, which is how
the TriangleMesh row identifies it. It fills the Custom render params (engine at +0x34, render info,
VBM), tests `_pViewClip` against `CXR_MODEL_ONRENDERFLAGS_NOCULL`, and calls `[this]->+0x90` with
(anim state, world matrix, view matrix) - the call site that also names the particles `Render`.
`CXR_Model_Custom::OnRender` (XRCustomModel.cpp:165-224) is that sequence.

## CXR_Model_Particles - 6 of 6

40 slots, nothing past `+0x09C`.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x000` | 0x00120F20 | `MRTC_GetRuntimeClass` | high | `mov eax,0x0054623C; ret` |
| `+0x030` | 0x00115CF0 | `GetParam` | high | TIMEMODE from `PARTICLE_FLAGS_CONTINUOUSTIME` |
| `+0x044` | 0x00117600 | `GetBound_Box` | high | history box, else the radius arithmetic |
| `+0x048` | 0x00186150 | `PreRender` | high | copy of Impact `+0x048` |
| `+0x04C` | 0x00186170 | `OnRender` | high | copy of Impact `+0x04C` |
| `+0x08C` | 0x0011F440 | `ModifyEntry` | high | unit matrix, time offset/scale, three rotations |
| `+0x090` | 0x0011F540 | `Render` | high | 2205 bytes, the body OnRender calls |

**`+0x030`.** 49 bytes. Parameter 10 (`CXR_MODEL_PARAM_TIMEMODE`) returns `~(m_Flags >> 9) & 1`, i.e.
1 (CONTROLLED) unless bit 9 - `PARTICLE_FLAGS_CONTINUOUSTIME` - is set, and parameter 11 returns bit 7
of the byte at this+0x1F2. `CXR_Model_Particles::GetParam` (WModel_Particles.cpp:176-190) is that
branch, with `CXR_MODEL_TIMEMODE_CONTINUOUS` = 0 and `CONTROLLED` = 1. The second case is a 2004-only
parameter; the comment in the 2006 enum marks 11 as removed.

**`+0x044`.** 1021 bytes. It takes the anim state's model instance (+0x50), dynamic-casts it against
descriptor 0x0053A968 (`CModelHistory2`), copies the 24-byte box at history+0x6A4 when the byte at
+0x6BC is clear, and otherwise builds the radius from the distribution size, acceleration, velocity,
offset, size and move fields and writes its negation into the min. `CXR_Model_Particles::GetBound_Box`
(WModel_Particles.cpp:263-281) is that branch with `CModelHistory` in place of `CModelHistory2` -
the 2004 build's history class is the `2` variant, the same one whose table the Impact row runs into.

**`+0x08C`.** 241 bytes. When `m_Flags` (this+0x8C) has 0x20 set it writes the identity into the
`CMat43fp32` argument, then `_Time += m_TimeOffset` (this+0x9C), `_Time *= m_TimeScale` (this+0x98),
and when `m_DistributionRotation` is non-zero calls the RotZ/RotY/RotX setters 0x0006E780, 0x0006E6C0
and 0x0006E600 with its components times the time. `CXR_Model_Particles::ModifyEntry`
(WModel_Particles.cpp:950-966) is that body line for line; 0x20 is `PARTICLE_FLAGS_WORLDROT`.

**`+0x090`.** 2205 bytes, three stack arguments. The slot is proved by its caller rather than by its
own header: `CXR_Model_Custom::OnRender` calls `[this]->+0x90` with (anim state, WMat, VMat) after
building the params, and Impact puts its own three-argument body at the same offset.
`CXR_Model_Particles::Render(const CXR_AnimState*, const CMat43fp32&, const CMat43fp32&)`
(WModel_Particles.cpp:968) has exactly that shape.

## What this pass leaves alone

- **The RenderCallback row overruns by 15 and the Impact row by 11.** Neither can be trimmed without
  editing `known_vtables.csv`, which this pass does not touch, so `coverage.py --families` and the
  class table still count them. The RenderCallback class is the worst case in the image: 39 rows for
  24 slots.
- **An earlier label disagrees about `CXR_Model` `+0x050`.** The TriangleMesh row says the three
  empty one-argument stubs at `+0x054`, `+0x058` and `+0x05C` are `OnPrecache`, `OnPostPrecache` and
  `OnRefreshSurfaces`. `OnPrecache` is at `+0x050`: 0x00186030 loops `m_lRequestedSurfaces` through
  `m_pSurfaceContext->GetSurface(engine->m_SurfOptions, engine->m_SurfCaps)` and then
  `m_lRequestedTextures` through `m_pTextureContext->SetTextureParam(..., PRECACHE)`, which is
  XRCustomModel.cpp:101-121 in full, and the base `+0x050` in FogVolume is the empty ret-4 stub the
  base keeps. The 2004 build has four slots there, not five, so `OnRefreshSurfaces` has no slot. The
  TriangleMesh row is left as written; the correction is recorded here rather than edited into
  another pass's medium-confidence reasoning.
- **Blur's five own virtuals (`+0x060`..`+0x070`) have no 2004 declaration.** Two of them are targets
  and are refused above. The other three (0x00340100, 0x00340110, 0x003695C0) are not observed and
  were not named; 0x003695C0 returns the static string pointer 0x004EFD00 ("Unknown type"), which
  makes it a type-name getter of some kind.
- **The class with the 0x00512790 table has no registry record.** It is a 0x970-byte object
  constructed at 0x00338E07, whose derived table is 0x00512488. Its slots are field getters
  (`+0x050` returns this+0x10, `+0x058` returns this+0x24) rather than container work, and the
  retail registry has no descriptor for it, so there is no table row to label its slots against.

## Files

- `tools/function_names/known_families_slots.csv` - 30 rows: 25 for the observed-unnamed entries that
  are inside the tables, plus the `MRTC_GetRuntimeClass` row for all five classes (193 -> 223).
- `tools/function_names/known_symbols.csv` - 22 rows, 839 -> 861: 10 texture-container, 7 model, 5
  descriptor getters. No duplicate VAs, every VA a function start.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - the 18 observed VAs among those 22
  moved from rejected to named (556 -> 574 named).

`python3 tools/function_names/coverage.py --audit-parser` still prints 548 / 442 / 449 / 818, PASS;
`--check`, `--audit-disposition`, `--audit-classes` and `--audit-csv` pass, and the 19 tool tests pass
(`python3 -m unittest discover -s tools/function_names/tests`).
