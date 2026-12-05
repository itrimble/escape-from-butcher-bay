# The three largest CXR families, 2026-12-05

`CXR_Anim_SequenceTracks`, `CXR_Model_BSP4` and `CXR_Shader` are the three classes with the most
observed-but-unnamed slot entries left. Each row carries eight of them. This pass names 18 of the 24
in `known_families_slots.csv`: 13 high, 5 medium. Six entries are refused because they are not the
class's slots at all - the Shader row runs six slots past the end of the class's table, into three
two-slot tables of the virtual-attribute classes. Twelve of the 18 names are body readings against
the 2006 implementation, five are one shared folded stub placed by its callers (the four NULL
rot/move getters and the const GetFrame are the same `xor eax,eax; ret 4`), and one is an
address-identical copy from an already-labelled table.

| | CXR_Anim_SequenceTracks | CXR_Model_BSP4 | CXR_Shader |
|---|---|---|---|
| rows in `known_vtables.csv` | 59 | 57 | 28 |
| slots in the real table | 59 | 48 | 22 |
| observed-unnamed entries in the row | 8 | 8 | 8 |
| of those, inside the real table | 8 | 8 | 2 |
| labelled this pass | 8 | 8 | 2 |
| high / medium | 4 / 4 | 7 / 1 | 2 / 0 |
| unresolved | 0 | 0 | 6 |
| new `known_symbols.csv` rows | 4 | 7 | 2 |

The Shader gap is not a missing reference implementation. It is the overrun the FogVolume pass
warned about, and the six entries are accounted for below rather than rounded into the class.

## CXR_Anim_SequenceTracks - 8 of 8

The class has one sibling in the image: `CXR_Anim_Sequence`, table `0x00512EC0`, 54 slots. The two
tables share the first thirteen entries byte for byte (`+0x014` through `+0x044`,
`0x00342730` through `0x00348EB0`), which is how the
inherited `CXR_Anim_SequenceData` slots are separated from each class's overrides. The eight entries
this pass took are all inside that shared skeleton.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x040` | 0x00329D40 | `GetDuration` | high | `fld [ecx+8]; ret` - the fp32 at this+0x8 |
| `+0x060` | 0x00050760 | `GetFrame` (const) | high | `xor eax,eax; ret 4` - one argument, NULL |
| `+0x070` | 0x00050760 | `GetRotFrame` | medium | same NULL stub |
| `+0x074` | 0x00050760 | `GetRotFrame` (const) | medium | same NULL stub |
| `+0x078` | 0x00050760 | `GetMoveFrame` | medium | same NULL stub |
| `+0x07C` | 0x00050760 | `GetMoveFrame` (const) | medium | same NULL stub |
| `+0x094` | 0x00348E90 | `GetLoopType` | high | `(m_Flags >> 9) & 3` |
| `+0x09C` | 0x00343C30 | `GetLoopedTime` | high | switch on `GetLoopType`, CMTime return |

**`+0x040`.** Four bytes: `fld dword [ecx+8]; ret`. SetDuration at the next slot stores its argument
to the same field, so this+0x8 is `m_Duration`, the only fp32 `CXR_Anim_SequenceData` declares, and
`GetDuration` (XRAnim.h:661) is `return m_Duration;`. `CXR_Anim_Sequence` holds the same address at
+0x040, which makes it an inherited method rather than a Tracks override.

**`+0x060`, `+0x070`..`+0x07C`.** Five one-argument slots hold the folded `xor eax,eax; ret 4`. The
2006 class body is the reason: the four rot/move accessors are declared with inline bodies that
return `NULL` (XRAnim.h:910-926), and the const `GetFrame` returns `NULL` too. Which slot is which
comes from the callers. `CXR_Anim_SequenceData::Eval(fp32)` at 0x00342CA0 calls +0x060 with a literal
`0` for `GetFrame(0)->m_lMoveKeys.Len()`, calls +0x070 twice for the rot keys and +0x078 three times
for the move keys - the calls the commented-out body in XRAnim.cpp:1236-1310 spells out. The
implementations they replace in the sibling table forward through the GetFrame pair and add a member
offset (0x28 for `m_lRotKeys`, 0x38 for `m_lMoveKeys`), which is what makes the four NULL overrides
meaningless on a track-based sequence and explains why the class writes them at all.

The non-const `GetFrame` at +0x064 (0x00345CA0, 722 bytes) allocates a keyframe and returns it - the
deprecated construct the comment at XRAnim.cpp:3057 says "couldn't have worked". Its presence
confirms the pair: the constructor-allocating overload is the non-const one, the NULL body at +0x060
is the const one, and the 2004 table puts the const overload first, the reverse of the 2006 header.

The four rot/move slots keep medium because their bodies are the same address; the order inside each
const/non-const pair comes from the declarations and from Eval's rot-versus-move call sites, not from
the bytes.

**`+0x094`.** Ten bytes of shift and mask: `(*(uint16*)(this+0xC) >> 9) & 3`.
`ANIM_SEQFLAGS_LOOPTYPE_SHIFT` is 9 and `ANIM_SEQFLAGS_LOOPTYPE_MASK` is `3 << 9`
(XRAnim.h:616-617). `GetLoopType` (XRAnim.h:700) is that expression, and the next slot 0x00348E70 is
its mirror, `SetLoopType` - the `~0x600` clear, the `<<9` and the OR.

**`+0x09C`.** Hidden CMTime return buffer plus one argument. The body calls its own +0x094 for the
loop type and branches three ways: type 1 re-enters 0x0042548E with `m_Duration` (the CMTime modulus),
type 2 doubles `m_Duration` into a two-period modulus and reflects the fraction above one period
(`DurationTimes2 - TimeFrac`), and the default takes `Min(time, FromSeconds(m_Duration))` and then
`Max` against the zero double at 0x518F90.
`CXR_Anim_SequenceData::GetLoopedTime` (XRAnim.cpp:1737-1770) is that switch in that order, and it is
the only CMTime-returning method the class has.

## CXR_Model_BSP4 - 8 of 8

One copy and seven body readings. The copy is `+0x020`: 0x00050760 is the address the labelled
`CXR_Model_FogVolume` row already gives `GetRenderPass` at the same offset, so no reading is needed
and none was done.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x020` | 0x00050760 | `GetRenderPass` | high | copy of FogVolume +0x020 |
| `+0x06C` | 0x0004F8C0 | `Phys_GetInterface` | high | `mov eax,ecx; ret` - return this |
| `+0x08C` | 0x003A9100 | `Phys_GetBound_Box` | high | GetBound_Box then transform by the matrix |
| `+0x090` | 0x0037F980 | `Phys_Init` | medium | copies the context matrix to 0x5684D0, inverts to 0x568510 |
| `+0x094` | 0x00312DA0 | `Phys_GetMedium` (desc array) | high | loop, 0xC in, 0x64 out, calls +0x09C |
| `+0x0A0` | 0x003822A0 | `Phys_GetMedium` (int) | high | leaf walk, medium flags, `XW_MEDIUM_SOLID` |
| `+0x0A4` | 0x003808B0 | `Phys_IntersectLine` | high | two matrix transforms, line context, trace |
| `+0x0AC` | 0x00381F00 | `Phys_IntersectBox` | high | two OBB transforms, bound boxes, OBB walk |

**`+0x06C`.** Three bytes, `mov eax,ecx; ret`. `CXR_PhysicsModel::Phys_GetInterface`
(XRClass.h:1210) is the inline `{ return this; }`, and +0x06C is the offset the FogVolume and
TriangleMesh rows give the same method. The other six interface getters keep the NULL default; this
one is the only override.

**`+0x08C`.** Two arguments. The body calls its own +0x044 (`GetBound_Box`, which copies the six
floats at this+0x68 - the member `m_BoundBox`), then transforms that box by the matrix in argument 0
through 0x00305BD0 (`CVec3Dfp32::MultiplyMatrix`): centre as `Lerp(max, min, 0.5)`, half-extent from
the three `fabs(e * k[r][c])` sums, then centre +/- extent. `Phys_GetBound_Box` at
WBSP4Phys.cpp:472-493 is that sequence, and the "only optimal when the box is symmetrical" note in
the source matches the box-centre arithmetic the body performs.

**`+0x090`.** This is the one medium. The body copies a 64-byte matrix from argument 0 into the
module's cached physics matrix at 0x5684D0, inverts it into 0x568510 through
`CMat4Dfp32::InverseOrthogonal` (0x0003DD20), and stores argument 2 at 0x557ACC. Every other physics
slot in this class multiplies by 0x568510 (`Phys_GetMedium`, `Phys_IntersectLine`, `Phys_IntersectBox`
all do), so this routine is what fills it, and it sits between `GetBound_Box` and the GetMedium
family exactly where `CXR_PhysicsModel` declares `Phys_Init`. Against that, the 2006 `Phys_Init`
(WBSP4Phys.cpp:496) is empty and takes one argument. The 2004 build therefore did something here the
2006 source no longer does, and the name rests on the slot position plus the context-matrix cache
rather than on a matching declaration. It is labelled medium for that reason; a 2004 header would
settle it.

**`+0x094`, `+0x0A0`.** The two GetMedium slots the 2004 order puts before the intersect family:
+0x094 is the `CXR_MediumDesc*` array overload (three arguments: positions, count, outputs; 0xC and 0x64 strides,
one call to +0x09C per entry) and +0x0A0 is the single-position int version. The single version is
the clearest body in the class: transform by 0x568510, `GetLeaf`, return 1 (`XW_MEDIUM_SOLID`) when
the leaf is 0, else `m_pMediums[m_pNodes[leaf].m_iMedium].m_MediumFlags` with the 0x64 stride read
off this+0x34 and this+0x24. `m_iMedium` at node+8 and `m_MediumFlags` at medium+0x18 come out of
the same body.

The 2004 interface differs from the 2006 header in two ways worth recording, because both matter for
any later slot reading:

- The physics context is not an argument. Every slot uses the cached matrix at 0x568510, so the
  2004 signatures are one argument shorter than the 2006 declarations. That is why the argument
  counts read 3/2/3/3/3/2/1/4/5/4/4... where the header lists 3/2/1/2/3/5/6/5/5...
- The four GetMedium overloads sit before the intersect family, in the order desc-array, uint32-array
  (`+0x098`, 0x00312D60, writes `MEM32(dst + i*4)`), desc-single (`+0x09C`), int-single (`+0x0A0`).

**`+0x0A4`.** Four arguments. Two `MultiplyMatrix` calls against 0x568510, a line context built from
`v0`, `v1` and `1.0f * v1.DistanceInv(v0)` (the `fsqrt` at 0x003808E9..), the
`CXR_COLLISIONRETURNVALUE_TIME` bit test on the collision-info argument, then the recursive trace
through 0x0037F9B0. `Phys_IntersectLine` at WBSP4Phys.cpp:724-770 is that sequence; the
time-value branch is what distinguishes it from a plain trace.

**`+0x0AC`.** Four arguments. Two `CPhysOBB::Transform` calls (0x0032F9E0) against 0x568510 into
locals at frame+0x94 and frame+0x58, two `GetBoundBox` calls (0x0032FC10), an `Expand`
(0x00305D00), the `-1/+1` min/max widen, the `m_pWC` debug branch that re-renders the model bound
box at 0xff300000, and then the OBB leaf walk. `Phys_IntersectBox` at WBSP4Phys.cpp:1594-1678 is that
body, debug branch included. The same prologue also refills the cached list pointers, storing `[this+0xC]+4` at this+0x4C
and `[this+0x24]+4` at this+0x60 - the `InitializeListPtrs` work inlined ahead of the walk.

## CXR_Shader - 2 of 8 inside the table

The row has 28 entries; the class table has 22. Slot 0 returns 0x00546C14 (`CXR_Shader`) and the run
continues to +0x054, where the tables of the virtual-attribute classes begin. The proof is the vtable
stores: 0x511DA8 (+0x058), 0x511DB0 (+0x060) and 0x511DB8 (+0x068) are each written into a
stack-allocated attribute object inside the render path (recomp_0038.c:4441, 4243, 5221, all inside
0x00320F90), each followed by a one-dword type id. Three two-slot tables, two virtuals each
(`OnCompare`, `OnSetAttributes`), which is exactly the six entries +0x058..+0x06C. The comparison
bodies fit: 0x00320D40 and 0x00320870 run an `XR_COMPAREATTRIBUTE_INT` chain over uint16 fields at
+8/+0xA and uint8 fields at +0xC/+0xF and return -1/1/0, and 0x00320A70/0x00320DB0 are the second
virtual of each pair, comparing the same fields before writing the destination's bytes.

So only two of the eight are CXR_Shader slots, and both are high:

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x028` | 0x00323140 | `OnPrepareFrame` | high | null-engine error, engine GetVBM, PrepareFrame |
| `+0x044` | 0x00323930 | `RenderShading` | high | light-type test 0/5, CULLCW, mode switch |

**`+0x028`.** No stack slots. When `m_pEngine` (this+0xC) is null it builds a CStr, throws through
0x004252B0 with 0x519CD8, then calls the engine's +0x90 (`GetVBM`) and hands `this` to 0x003230C0,
which stores the VBM at this+0x10 and re-derives `m_ShaderMode` (this+0x4C, with the caps word at
0x559A70) before returning. `OnPrepareFrame` at XRShader.cpp:1385-1394 is the null check with
"Shader not created.", the GetVBM substitution and the `PrepareFrame(m_pRender, _pVBM)` tail call;
0x003230C0 is that PrepareFrame with its two arguments passed in registers.

**`+0x044`.** Four stack slots. Null VB or null params return at once; then the body rejects unless
the light's type - the uint16 at argument+2 - is 0 or 5. `CXR_LIGHTTYPE_POINT` is 0 and
`CXR_LIGHTTYPE_SPOT` is 5 (XRClass.h:238,243), and `RenderShading` (XRShader.cpp:1511-1540) opens
with exactly that pair. It goes on to set `XR_SHADERFLAGS_CULLCW` on the params when
`m_pEngine->m_bCurrentVCMirrored`, tests `m_DebugFlags` bit 11 (0x800), and switches on
`m_ShaderMode & 0x7F` into the FP20 renderers.

Six entries refused, all with the same reason: `+0x058`, `+0x05C`, `+0x060`, `+0x064`, `+0x068`,
`+0x06C` are slots 0 and 1 of three CXR_VirtualAttributes subclass tables, not CXR_Shader slots.
Naming them on this class would be a false row; they need the attribute classes' own table rows, and
those classes have no registry descriptor to anchor a table row to.

## What this pass leaves alone

- **The BSP4 row overruns by nine rows.** The class table ends at +0x0BC; +0x0C0 begins a run whose
  slot 0 returns 0x0053C988 (not a registry descriptor), followed by two complete four-slot CObj
  tables at +0x0C4 and +0x0D4 - GetRuntimeClass 0x002EC2F0, VirtualCheck, a destructor
  (0x0034FB20, 0x0034FAF0) and ClassName. The nine rows +0x0C0..+0x0E0 belong to those objects.
  `coverage.py --families` therefore counts BSP4 higher than the class really is.
- **The Anim row is the right length.** 59 slots, ending at +0x0E8; +0x0EC starts the
  `CXR_Anim_Base` table (descriptor 0x00545FBC). No trimming needed.
- **BSP4 `+0x0B4` and `+0x0B8`** are unobserved and stay unnamed. +0x0B4 (0x003825B0) writes its
  argument to 0x557D7C and tail-jumps with `1`; +0x0B8 (0x003EB340) calls 0x004252B0, 0x002F3910 and its own +0x48.
  They will need the 2004 `CXR_PhysicsModel` declaration, not a body reading.
- **The 2004 physics order is not the 2006 order.** The header lists GetMedium(int), GetMedium(desc)
  and then the two array overloads; the bodies put the array overloads first and the single-position
  ones at +0x09C/+0x0A0, so a header walk mislabels that pair. The missing context argument shifts
  every count too.

## Files

- `tools/function_names/known_families_slots.csv` - 18 rows, one per named slot (175 -> 193).
- `tools/function_names/known_symbols.csv` - 13 rows, 826 -> 839: 4 Anim, 7 BSP4, 2 Shader, no
  duplicate VAs, every VA a function start. The four Anim NULL getters share one folded stub, so
  they take one symbol row between them.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - those 13 VAs moved from rejected
  to named (543 -> 556 named).

`python3 tools/function_names/coverage.py --audit-parser` still prints 548 / 442 / 449 / 818, PASS;
`--check`, `--audit-disposition` and `--audit-csv` pass, and the 19 tool tests pass
(`python3 -m unittest discover -s tools/function_names/tests`).
