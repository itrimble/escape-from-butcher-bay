# Numeric constant matches, 5 Dec 2026

The string pass (`tools/function_names/string_match.py`) names a body from the literals it
shares with a 2006 reference function, and it reaches 84 of the 2,474 observed-but-unnamed
bodies in this checkout. The rest have no distinctive text: a 2006 function that works on
coordinates, timings and tint values carries numbers instead. This pass compares those
numbers. Of the 2,473 bodies the generated C can resolve, 1,296 carry at least one constant
that survives the reference filter, and 37 come out with a reference name worth reviewing.

Nothing here names a symbol in `known_symbols.csv`. The output is a queue.

## Method

1. `game_files/default.xbe` is read through its own section table, not through one fixed
   shift. `.rdata` resolves at `va - 0xF380` and `.data` at `va - 0xECC0`; both are checked
   against the table at start-up, and the first 64 bytes of `.data` must hold dwords that
   point back into the image, which they do (`0x4169AA`, `0x41B219`, ... into `.text`). A
   `MEMF`/`MEMD` address that lands in a section's zero-filled tail is a run-time global, not
   a constant: `.data` has 0x412D0 bytes of VA but only 0x1084C of file bytes, and 356 of the
   1,101 distinct pool addresses the generated code loads sit above that limit and are
   skipped rather than read as `0.0`.
2. Generated bodies are parsed exactly as the string pass parses them (`FUNC_RE`,
   `ORIG_RE`, the `Original:` range). A `MEMF(0x...)` load becomes the IEEE-754 float at that
   address, a `MEMD(0x...)` load the double, each rounded to six significant digits — the
   width at which a written literal and its stored value agree. `0x519AC4` is 0.0015625,
   `0x4EE5DC` is 255.0, `0x53C9F4` is 1.0 through the `.data` shift.
3. Integer immediates are taken only where the whole right-hand side is the literal: a
   general-register assignment, a full `MEM8/16/32` store, a `PUSH32(esp, ...)`, a
   `(uint32_t)(...)` compare operand, or a direct comparison. Anything at or below 0x100,
   anything inside the image's VA range (0x11000-0x583230) and every stack or structure
   offset is discarded, so `esp + 0x48` and a pushed return address never become constants.
   The recompiler's own `inc`/`dec` overflow test (`_fb = (_fa == 0x80000000u)`) is blanked:
   it writes a constant the 2006 source never had, and before the fix 22 rows rested on
   `0x80000000` and 10 on `0x7FFFFFFF`.
4. The reference tree is indexed the same way per function body: float literals (six
   significant digits, indexed at the float and the double width when the literal has no
   suffix) and integer literals. A literal's sign is read from a unary minus — `-1.0f`,
   `return -1.0f`, `a * -1.0f` — and not from a subtraction, `a - 1.0f`.
5. A shipped body is scored against a reference body by the constants it shares *in the same
   relative order* (longest increasing subsequence over reference positions), as in the
   string pass. A constant that appears in more than 300 reference bodies is dropped first:
   20 of 1,995, namely the integers 0-8, 10, 16, 24, 32, 128, 255 and 256 and the floats
   0.0, 1.0, 0.5 and 2.0. Note that 100.0 (df 108) and 255.0 (df 192) do not reach that bar
   in this tree, so they survive.

Confidence follows the brief: high at three or more distinctive constants, or two when one
is rare in the reference tree (df at most 20 — 3.14159 sits at df 18, its double form at
df 1); medium at two plain matches; no candidate otherwise, including every tie. Two gates
then keep the queue honest, because a raw count rewards any body that touches a hub:

- **coverage**: the match must explain a fifth of the reference body's distinctive
  constants.
- **one claim each**: a reference function names at most one shipped body. Where bodies tie,
  only one the string pass resolved at high confidence survives.

```
python3 tools/function_names/const_match.py
```

Runtime 19.5 s on the M4 Max, whole tree, one Python process.

## Counts

| | |
|---|---|
| observed, unnamed | 2,474 |
| searched (a generated body exists) | 2,473 |
| with at least one distinctive constant | 1,296 |
| reference functions with constants | 19,489 |
| distinct constants indexed | 1,995 |
| raw candidates | 93 (81 high, 12 medium) |
| ... explaining 20% of the reference body | 55 |
| ... one body per reference function | **37 (36 high, 1 medium)** |

The 37 spread as 1×12, 1×10, 2×9, 2×8, 3×6, 2×5, 9×4, 10×3 and 7×2 shared constants.
Seven rows rest on two constants and are the first to doubt.

## The ten strongest

| VA | score | confidence | reference function | source |
|---|---|---|---|---|
| `0x00173570` | 12 | high | `CWObject_Character::Phys_GetUserAccelleration` | `WObj_CharPhys.cpp:654` |
| `0x00188D40` | 10 | high | `CWObject_Character::OnClientRenderHealthHud` | `WObj_CharRender.cpp:2546` |
| `0x0017B840` | 9 | high | `CWObject_Character::OnClientMessage` | `WObj_CharMsg.cpp:3989` |
| `0x001B01D0` | 9 | high | `CXRealityApp::RenderStats` | `XRApp.cpp:4021` |
| `0x00161DA0` | 8 | high | `CWObject_Character::Char_FindStuff` | `WObj_CharMechanics.cpp:4514` |
| `0x003F1B10` | 8 | high | `CSoundContext::CFilter::CMinMax::CMinMax` | `MSound.cpp:31` |
| `0x000171A0` | 6 | high | `Feed` (`CStatistics::Feed`) | `XRApp.cpp:1325` |
| `0x0036F4B0` | 6 | high | `CXR_Model_TriangleMesh::VB_RenderUnified` | `WTriMesh.cpp:1941` |
| `0x00399560` | 6 | high | `CXR_Model_BSP3::View_GetClip_Box_r_StructureLeaf` | `WBSP3Portal.cpp:1865` |
| `0x001947B0` | 5 | high | `CMWnd::Clear` | `MWindows.cpp:812` |

With their constants, in reference order:

- `0x00173570` — 0.001, 0.02, 0.65, 0.35, 8, 2.6, 0.0 (double), 4, 0.2, 2.5, 0.9, 0.25. The
  reference body uses 2.5 and 0.9 at `WObj_CharPhys.cpp:784`, 0.02 at `:856`, and
  0.35/0.65/2.6 at `:925-968`.
- `0x00188D40` — -1, 640, 480, 0.2, 255.0, 0xFFFFFF00, 480.0, 640.0, 0xFF404040, 0xFF808080
  — the screen rectangle and the tint ramp of the health HUD.
- `0x0017B840` — 10, 0.4, 0.2, 0.1, 4, 255, 1.4, 0.3, 1.25.
- `0x001B01D0` — 480.0, 640.0, 30, 0.1, 640, 480, 1.3, 0xFF000000, -1.
- `0x00161DA0` — 40, 0.75, 0.6 (double), 80, 20, 0.6f, -10, -0.5.
- `0x003F1B10` — 10, 20, 0.1, 1000, 0.3, 2000, 100, 20000: the min/max sample-rate box of the
  sound filter.
- `0x000171A0` — 0.991, 0.92, 0.028, 1.0 (double), 0.032, 0.96. The reference declares five
  of them by name: `Threshold = 0.96f`, `Threshold2 = 0.92f`, `ChangeStat = 0.9910f`,
  `PowUp = 0.028f`, `PowDown = 0.032f` at `XRApp.cpp:1368-1372`.
- `0x0036F4B0` — 65535, 0xFF100010, 8.0, 0xFFFF0000, 0xFF00FF00, 0xFF0000FF: the tint masks
  the unified triangle-mesh renderer hands to the vertex buffer.
- `0x00399560` — -0.25, 1.25, 0.0001, 65536, 0xFF3F7F00, 0xFF6F0000.
- `0x001947B0` — 0xFFFFFF, 0xC0C0C0, 0x808080, 0xA0A0B0, 0xA0E0F0: the default window
  palette, store for store with `CMWnd::Clear`.

## Checked by hand

Five reference bodies were opened and compared, not just scored. As a cheaper check, every
`reference_file:reference_line` in the CSV was read back: all 37 land on the signature line
of the function named in the same row.

- `0x001947B0` / `CMWnd::Clear`: the reference assigns `m_Col_Highlight = 0xffffff`,
  `m_Col_Background = 0xc0c0c0`, `m_Col_Shadow = 0x808080`, `m_Col_DarkShadow = 0x404040`,
  `m_Col_Alpha = 0xff`, `m_Col_Custom0 = 0xa0a0b0`, `m_Col_Custom0_Focus = 0xa0e0f0`. The
  shipped body puts five of them at `+0xEC`, `+0xF0`, `+0xF4`, `+0xFC` and `+0x100`, in that
  order: highlight, background, shadow and the two customs. The dark shadow and the 0xff
  alpha are not in the matched set (0xff is below the integer floor).
- `0x000171A0` / `Feed`: five of the six constants are the named statics above; the sixth is
  a double 1.0. The shipped body loads all six, in order.
- `0x00157750` / `IsValidDialogueCamera`: the reference calls
  `Debug_RenderWire(Start, Stop, 0xffff0000, 10.0f)` and other wire colours; the shipped body
  stores `0xFFFF0000`, `0xFF00FF00`, `0xFFFF00F0`, `0xFF00FFF0` and pushes `0x41200000`
  (10.0f) and `0x41A00000` (20.0f).
- `0x00173570` / `Phys_GetUserAccelleration`: the constants exist in the reference body at the
  lines above. I did not compare the instructions one for one.
- `0x00157E40` / `gueCamera::GetCameraAt`: 35.0f at `:702`, 90.0f at `:847`, and the shipped
  body loads 0.05, 0.05, 35, 90 in that order. Two constants, so read it as a lead.

One cross-check worth recording: `0x00169590`, which the string pass already names
`CWObject_Character::OnRefresh_Mechanics` at high confidence from three `control_*` literals,
does *not* appear here. Its constants (`512`, `292`, `293`) tie three ways with
`CRC_VertexFormat::ConvertRegisterFormat` and `CTM_ShadowData::CreateBoxTree`, so the
constant pass withholds it. The string evidence stands on its own.

## False-positive risks

**Hub bodies.** A reference function holding a large constant table matches anything that
touches a few of its entries. `CWO_SimpleMessage::GetMessageDebugName` is a 137-case switch
of message ids; nine shipped bodies matched it before the gates, including `0x0016C200`,
which scored 18 constants but is a 10,043-line dispatcher with 335 calls and the strings
`WeaponSwitch.Action_GotoMe` and `DroppableItem` — not a name table. The coverage gate
removes it (18 of its 122 constants, 15%). Nine of the raw 93 rows were in this family.

**Inlined header templates.** `BuildInto` (6 raw claims) and `SSE_PhysOBB_MinDistance`
(4 claims) are small inline bodies in headers, so a body that shares two of their constants
is usually a different function that happens to inline the same pattern. Four claims for a
function defined once is the tell.

**Shared math helpers.** A rotation or unit conversion written in two places shares `3.14159`
and `0.5` with any trigonometric reference body. Before the sign fix, five unrelated bodies
matched `CHingeConstraintSolver::Solve` on exactly that pair; the sign-aware keys separate
`-0.5` from `0.5` and that family is gone, but `d:3.14159` (df 1) is still one constant away
from the same mistake.

**Two-constant rows.** Seven of the 37 rest on two constants: `0x00042CB0` (65536, 0.05),
`0x000AF2E0` (0.05 double and float), `0x00253DA0` (516, 512), `0x003BE480` (2048.0, 65535 —
though the reference body only has those two, so it is a full match), `0x003EBC80` (-1, -8),
`0x003ECBF0` (2000, -10000), `0x00422825` (384, 65280). Treat them as leads.

**Constants the guest cannot show.** A float passed as an integer immediate
(`PUSH32(esp, 0x41200000)` for 10.0f) stays an integer key, so it only matches a reference
literal written as `0x41200000`, not as `10.0f`. Integers between 0x11000 and 0x583230 are
dropped as address-shaped, which loses flags such as `0x200000`. Constants in global
initialisers, and cases where the Xbox build was compiled differently from the PC tree, are
outside both sides of the comparison.

**Reference tree coverage.** The index includes platform variants that ship beside the
Windows sources (`MMain_PS3.cpp`, `MRTC_System_PS2.cpp`, ...). A match against a function
that exists only on another platform would be wrong; none of the 37 is in that class, but the
filter does not check.

## Files

- `tools/function_names/const_match.py` — the matcher, stdlib only.
- `tools/function_names/const_matches.csv` — 37 rows, the review queue.
- This report.

`python3 tools/function_names/coverage.py --audit-parser` still reports 548 / 442 / 449 / 818
and PASS: no observed VA, dump or symbol table was touched.
