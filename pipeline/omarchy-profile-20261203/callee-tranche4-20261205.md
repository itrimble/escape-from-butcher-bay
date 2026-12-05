# Callee tranche, ranks 201-240: the CStrBase family, 5 Dec 2026

Seventh read of the observed-but-unnamed set, applied to ranks 201-240 of the callee-ranked list.
Every body in this tranche has exactly **one** already-named callee, so the callee set carries no
discriminating evidence. What made this window different from the last four is that sixteen of the
forty sit inside one class: the string base class `CStrBase`, whose five-dump calls land on the three
CStr methods named earlier (`cstr_char_at`, `cstr_str`, `cstr_str_w`) and on nothing else. Those
sixteen bodies are the reference class's remaining virtuals and its comparison/search leaves, and a
line-for-line match against `Source/P5/Shared/MCC/MRTC_Str*.cpp` resolves eleven of the forty.

The tranche spans four regions: the string and reference-counted object module `0x002EDx`-`0x002FEx`,
the renderer/presenter `0x00240xxx`-`0x00245xxx`, the animation graph instance `0x00230xxx`-
`0x00239xxx`, and the game-side window and physics code `0x001Bxxxx`-`0x001Dxxxx`.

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

The forty, in rank order: `0x002FC740 0x002F4B00 0x002F4790 0x002F13F0 0x002F0FE0 0x002EF080
0x002EE1C0 0x002EDFA0 0x002EDD90 0x002EDB90 0x002EDAF0 0x002ED9A0 0x002ED1C0 0x002ED150
0x00245210 0x00240E50 0x002392A0 0x00239180 0x00237A00 0x002377C0 0x00237690 0x00236000
0x00235F90 0x00235E70 0x00235D80 0x00233650 0x002330A0 0x00232290 0x002307D0 0x002300C0
0x0022C520 0x00212CD0 0x001FEFB0 0x001DBF10 0x001D9720 0x001D5AE0 0x001D3820 0x001BE500
0x001BCDB0 0x001B4580`.

All forty are generated function starts (`src/recomp/gen/recomp_0022.c` to `recomp_0036.c`) and all
forty are in the five dumps.

The window moves as it is filled: the eleven names below remove eleven rows and raise the named-callee
count of their callers, so a rebuild of the same list now puts sixteen different VAs into ranks
201-240 (`0x003387D0 0x003335D0 0x00333550 0x00326EE0 0x00320CB0 0x003209F0 0x00320800 0x00312410
0x00300620 0x002F2730 0x002F1D60 0x002F1C20 0x002F1A50 0x002F18D0 0x002F1030 0x002EFB80`). The
report is written against the pre-pass snapshot, which is the only stable reading of "ranks
201-240"; five of the new entrants are CStr callers that rose because of this pass.

## Method

1. The three matchers ran first, on the pre-pass table. `string_match.py`: 3,844 image strings, 49
   bodies with a distinctive literal, 0 high and 0 medium. `const_match.py`: the same 4 rows as the
   last two passes (0x00049D80, 0x003FDEB0, 0x00042CB0, 0x001C5B90), none in this tranche.
   `combined_match.py`: the same 5 rows (0x0013DAF0, 0x00315A20, 0x00202960, 0x000BF880, 0x00170B30),
   none in this tranche. Every name here is manual.
2. Bodies were read from `game_files/default.xbe` with capstone (5.0.9) at the per-section file
   offsets this repository uses: `.text` at `va - 0x10000`, `.rdata` at `va - 0xF380`, `.data` at
   `va - 0xECCC0` [corrected 2026-12-05: the verified value is `0xECC0` (`0x536CC0 - 0x528000`); see callee-tranche5-20261205.md]. The shift was checked before use: decoding sampled generated bodies at
   `va - 0x10000` lands on the declared end for 616 of 663 samples, against 198 of 656 at
   `va - 0x20000`, and the first bytes at each start match the generated C (`push 0x429B71` at
   0x002FC742, not 0x002FC740's neighbours).
3. Slot evidence uses the CStr table at `0x00511238`, already tied to the class by `cstr_str` and
   `cstr_str_w` (slot +0x024 and +0x038, the two points where the 2004 table and the 2006
   declaration order agree). With `cstr_char_at` at +0x010 and the four folded `char*` accessors at
   +0x014..+0x020, the declaration run `StrData / StrAny / GetFmt / IsAnsi / IsUnicode / IsPureAnsi /
   Clear / Val_int / Val_fp64` lands on +0x03C..+0x05C, and the three bodies in this tranche that the
   run predicts are the three whose bodies match. Clear (+0x054, 0x002F0A80) was read as a check: it
   sets the empty bit at the head of the CStrData and releases the object.
4. **The folding caveat still applies.** `cstr_val_int` (0x002EDAF0) and `cstr_val_fp64` (0x002EDB90)
   are also installed at +0x030/+0x034 in four other class tables and `cstr_get_fmt` at +0x01C in
   five; those table positions are *not* used as class evidence here. The names come from the CStr
   table entry and from the bodies.
5. Class identity for the two window constructors comes from the class registry: table 0x0050A670
   has slot 0 = 0x001BBEA0 (`mov eax,0x00546714; ret`), and the descriptor at 0x00546714 holds the
   name string `CMWnd_CubeLayout`; table 0x005070E8 has slot 0 = 0x001B4570 (`mov eax,0x0054650C`),
   and 0x0054650C holds `CMWnd_CubeMenu` with base-descriptor field 0x00546714.

## Result

| | |
|---|---|
| in the ranked tranche | 40 |
| named this pass | 11 |
| no unique reference match, refused | 29 |

Ten are high confidence and one (0x002F13F0) is medium, for an ABI reason stated with it.

## The eleven, with the reference body

Reference bodies are described, not quoted: each row gives the shipped truth and the reference
statement it reproduces.

### `0x002ED9A0` → `cstr_get_fmt` (high)

`CStrBase::GetFmt` (`MRTC_StrBase.cpp:596`).

| shipped | reference |
|---|---|
| no arguments, no field access; `call [ecx->vt+0x04C]`, then the `neg / sbb / neg` boolean normalisation, `ret` | `if (IsUnicode()) return CSTR_FMT_UNICODE; else return CSTR_FMT_ANSI;` |
| returns 1 when IsUnicode is non-zero, 0 otherwise | `CSTR_FMT_ANSI = 0`, `CSTR_FMT_UNICODE = 1` (`MRTC_String.h:688-689`) |

Two independent facts: the body is a call to the IsUnicode slot wrapped in a bool normalisation, and
slot +0x044 sits between StrAny (+0x040) and IsAnsi (+0x048), the only gap the declaration order
leaves for GetFmt. IsAnsi/IsUnicode/IsPureAnsi were confirmed at +0x048/+0x04C/+0x050 by their
bodies (empty-or-no-wide-data, high bit of the first wide char, and the 0xFF scan).

### `0x002EDAF0` → `cstr_val_int` (high)

`CStrBase::Val_int` (`MRTC_StrBase.cpp:686`).

| shipped | reference |
|---|---|
| `if (vt+0x048())` | `if (IsAnsi())` |
| `p = vt+0x01C(); if (!p) return 0;` | `const char* p = GetStr(); if (!p) return 0;` |
| clears the parse-errno slot through 0x004153E7 and parses with the strtoul wrapper 0x004158A1 (`base 0`) | `errno = 0; int res = strtoul(p, NULL, 0);` |
| else `p = vt+0x030()`, test, clear errno, the digit loop `n = 10*n + (c - '0')` over 16-bit chars | `const wchar* p = GetStrW(); ... wcstoul(p, NULL, 0);` |
| returns 0 when the errno slot is set, otherwise the value | `if (errno != 0) return 0; return res;` |

Two independent facts: the statement order (dispatch, null test, errno clear, parse, errno test) and
the vtable position +0x058, which follows Clear (+0x054) in CStrBase's declaration.

### `0x002EDB90` → `cstr_val_fp64` (high)

`CStrBase::Val_fp64` (`MRTC_StrBase.cpp:709`). Same four-arm shape as Val_int with `strtod`
(0x004152BD) and `wcstod` (0x0041554D), the result stashed at `esp+8`, and every failure returning the
double at 0x00518F90, which is 0.0. Slot +0x05C is the declared successor of Val_int.

### `0x002EDD90` → `cstr_compare` (high)

`CStrBase::Compare(const CStrBase&, const CStrBase&)` (`MRTC_StrBase.cpp:837`).

| shipped | reference |
|---|---|
| `if (a.vt+0x048())` then `if (b.vt+0x048())` | `if (_s0.IsAnsi()) { if (_s1.IsAnsi()) ... else ... }` |
| four arms, each fetching GetStr (+0x01C) or GetStrW (+0x030) from both receivers and tail-jumping | `return Compare(_s0.GetStr(), _s1.GetStr());` and the three mixed pairs |
| leaves 0x002EDC10 (char,char), 0x002EDCF0 (char,wchar), 0x002EDC80 (wchar,char), 0x002EDD50 (wchar,wchar) | the four pointer-heavy `Compare` overloads |
| 0x002EDC10 compares bytes directly and carries the null/zero-length macro prologue (null first → -1, null second → 1) | `CSTR_COMPARE_NULL_AND_ZERO_LEN` then `strcmp` normalised to -1/0/1 |

The leaf semantics are the second fact: 0x002EDC10 folds nothing, so this is Compare and not
CompareNoCase (see the next row).

### `0x002EDFA0` → `cstr_compare_no_case` (high)

`CStrBase::CompareNoCase(const CStrBase&, const CStrBase&)` (`MRTC_StrBase.cpp:848`): the identical
four-way IsAnsi dispatch, but every leaf lowercases both operands before comparing — `cmp al,0x61 /
jb / cmp al,0x7A / jbe` then the 0xE0-0xFE band, then `sub al,0x20`, on each side (0x002ED720-
0x002ED74D names the pair's method). That folding is what separates it from the previous row.

### `0x002EE1C0` → `cstr_find` (high)

`CStrBase::Find(const char*)` (`MRTC_StrBase.cpp:1118`), `M_NOINLINE`.

| shipped | reference |
|---|---|
| `if (!_pSubStr) return -1;` | the same first line |
| IsAnsi (+0x048) → GetStr (+0x01C) → `strstr` (0x00414AC0) → `sub eax, esi` | `strstr(p, _pSubStr)` and `return pPos - p;` |
| else: `sub esp,0x808` (a 1024-wide-character buffer), strlen loop, **`if (len > 0x3FF) Error`** through 0x002F3910/0x004252B0 | `wchar SubStr[1024]; ... if (l > 1023) Error(...);` |
| widens the argument one byte to one word, then GetStrW (+0x030), `wcsstr` (0x002ED830), `sar eax,1` | `mfscpy(SubStr, CSTR_FMT_UNICODE, _pSubStr, CSTR_FMT_ANSI)` then `wcsstr`, pointer difference in elements |

The 1023-element limit and the element-halving are the two details no other string routine in the
tranche has. A caller at 0x001BE500 uses the same routine with the `","` literal 0x004F38F8 to split
a list, which is what a Find is for.

### `0x002EF080` → `cstr_dopr_format` (high)

The printf engine `dopr(char* _pBuffer, mint _MaxLen, const char* _pFormat, va_list _Args)`
(`MRTC_StrBase.cpp:1975`).

| shipped | reference |
|---|---|
| three stack arguments (`ret 0xC`) plus the va_list in eax, advanced 4 bytes per `*` | the four-argument signature |
| state variable walks DP_S_DEFAULT=0 .. DP_S_CONV=6 through jump table 0x002EF490 and ends the loop at 7 | the `DP_S_*` state enum |
| `'%'` enters the flags state; `'-'`, `'+'`, `' '`, `'#'`, `'0'` set bits 1, 2, 4, 8, 0x10; anything else falls to width | `DP_F_MINUS/P_PLUS/F_SPACE/F_NUM/F_ZERO` |
| `'*'` pops the next int off the va_list for width and again for precision; `isdigit` (0x0041549A) accumulates `10*n + (c-'0')`; `'.'` enters DP_S_DOT; max starts at **-1** | `min = va_arg(args,int)` / `max = va_arg(args,int)`, `char_to_int`, `max = -1` |
| both number conversions call `number_format_ascii` (0x002EF364, 0x002EF41F) | the integer and float `case` arms |

Two independent facts: the state machine with its exact flag-bit ladder, and the two calls into the
already-named number formatter that only the conversion state makes.

### `0x002F0FE0` → `cstr_equals_char_ptr` (high)

`operator==(const CStrBase&, const char*)` (`MRTC_StrBase.cpp:998`), one line in the reference, with
`Compare(const CStrBase&, const char*)` inlined by the 2004 compiler:

| shipped | reference |
|---|---|
| IsAnsi (+0x048) → `Compare(GetStr(), s)` through 0x002EDC10 | `CStrBase::Compare(x, s) == 0` with `if (_s0.IsAnsi()) return Compare(_s0.GetStr(), _s1);` |
| else `Compare(GetStrW(), s)` through 0x002EDC80, whose first operand it passes in **ecx** | `return Compare(_s0.GetStrW(), _s1);` |
| `sete` on the result | `== 0` |

The register check matters: 0x002EDC80's null macro tests ecx first as `_s0`, so passing the wide
pointer in ecx fixes the operand order to (wide, char) and not (char, wide).

### `0x002F13F0` → `cstr_construct_from_strbase` (medium)

`CStr::CStr(const CStrBase&)` (`MRTC_Str.cpp:712`).

| shipped | reference |
|---|---|
| installs the CStr table 0x00511238 at the destination and NULLs the destination's `m_spD` at +0x04 | the constructor prologue and `MRTC_DECLARE` |
| `if (src.vt+0x048()) { p = src.vt+0x024(); len = strlen(p); dst.vt+0x064(p, len); }` | `if (x.IsAnsi()) Capture(x.Str());` |
| `else if (src.vt+0x04C()) { p = src.vt+0x038(); len = wcslen(p); dst.vt+0x084(p, len); }` | `else if (x.IsUnicode()) Capture(x.StrW());` |
| returns the destination pointer | the `mov eax,edi` a constructor keeps for its caller |

Medium, not high, for one reason: the source arrives in **ecx** and the destination as the single
stack argument, which is how this build emits a CStr-returning helper rather than a `thiscall`
constructor. The statements are the constructor's, the destination provably gets the CStr table and a
zeroed `m_spD`, and there are 37 direct call sites that all reserve a destination before the call, so
the reading is "construct a CStr from a CStrBase"; the name states what it does rather than claiming
which of the two emissions it is.

### `0x001BCDB0` → `cmwnd_cube_layout_ctor` (high)

`CMWnd_CubeLayout::CMWnd_CubeLayout` (`MWinCtrlMod.h:228`).

| shipped | fact |
|---|---|
| calls 0x00195F40 (the CMWnd base constructor) | base-first construction |
| installs table 0x0050A670 at `[this]`; that table's slot 0 is 0x001BBEA0, `mov eax,0x00546714` | descriptor 0x00546714 holds the string `CMWnd_CubeLayout` |
| fills 0x190 (400) six-byte cells at +0x114 and a 20x20 float block at +0xA74, then 0x10B4..0x10E0 | the 2006 class declares `CCellInfo m_aMap[20][20]`, `fp32 m_aDepth[20][20]`, `TArray<CCellInfo> m_lLookup` (`MWinCtrlMod.h:182-185`) |
| sets words +0x18 = 0x0B, +0x1A = 0xFFFF, +0x1C = 0x0080 | the fixed defaults of the cell records |
| executes console command `"pause 1"` (0x0050B588) at the end | the matching destructor 0x001BCF60 executes `"pause 0"` (0x0050B580) |

Two independent facts: the class descriptor read out of the installed table, and the destructor
(0x001BCF60) that reinstalls the same table and undoes the same work, which is what fixes this body
as the constructor rather than any other table-installing member. The table's other slots are the
class's already-named methods (`cube_layout_child_grid_refresh` at +0x014, `cmwnd_add_child` at
+0x02C, `cmwnd_lock_input`/`cmwnd_unlock_input` at +0x024/+0x028).

### `0x001B4580` → `cmwnd_cube_menu_ctor` (high)

`CMWnd_CubeMenu::CMWnd_CubeMenu`.

| shipped | fact |
|---|---|
| calls **0x001BCDB0**, the CMWnd_CubeLayout constructor, on the same object | the base constructor, identified in the previous row |
| installs table 0x005070E8 at `[this]`; slot 0 is 0x001B4570, `mov eax,0x0054650C` | descriptor 0x0054650C holds `CMWnd_CubeMenu` and its base field is 0x00546714 |
| installs the second table at +0x10EC and sets the 640x480 rect through slot +0x098 | `m_FrontEndInfo` at +0x10EC (`cmwnd_cube_menu_get_front_end_info`, slot +0x074) |
| constructs two CStr members at +0x10F4 and +0x1100 (table 0x00511238), zeroes the double at +0x1108 and the float at +0x10FC | the CStr members the destructor destroys |
| the destructor 0x001B46A0 destroys those two CStrs (0x002F1530) and calls the base destructor 0x001BCF60 | exact inverse |

Two independent facts: it calls the base constructor identified above and installs the descriptor
table whose base field points back at that base class, and its destructor is the exact inverse of the
same four operations.

## Refusals, per VA and in groups

### The reference-counted object helpers (2)

- **0x002ED150** (106 B, `ret 4`) — `p = [0x557AA4]->vt+8(arg)`; if non-null it fetches
  `p->vt+0xC()` and compares the result byte by byte with the argument's first field; on a mismatch it
  calls `p->vt+8(1)` and returns null, otherwise it returns `p`. **0x002ED1C0** (162 B) is the same
  body with the throw path added: the null case and the mismatch case both build the exception
  source at 0x002F3910 and raise through 0x004252B0 (the MSVC throw, exception code 0xE06D7363 at
  0x00519BA8). The competing readings are `GetRegisteredObject`-then-verify and a typed registry
  find: both are consistent with the body, the manager's own table at 0x557AA4 is a run-time global
  with no file contents, and no 2006 body pairs a registry lookup with a name re-compare and a
  delete. Refused rather than guessed.

### The CArrayData helpers (2)

- **0x002F4790** (76 B) releases the array object at `this+4`: callback through its slot +4 with
  (data, count), then zero the data/count and free the object through the object manager 0x557AA8
  when its reference count at +0x14 is 1 or less.
- **0x002F4B00** (404 B) is the grow/insert path over the same object: count at +4, capacity at +0xC,
  stride at +0x10, data at +0x18, slot 0 grows, slot +8 copies an element and slot +4 destroys one;
  a failed grow raises through 0x002F3910/0x004252B0 with the literal at 0x00519CA0, and the tail
  shifts the count and frees the vacated elements.

The 2006 `CArrayData` is template-based, so there is no reference body with this virtual-callback
layout, and the names would restate the callee (`array_data_free_scalar`). Refused as roles, with the
field map recorded above so a later pass can place them by their owner instead.

### The window title accessor (1)

- **0x002FC740** (138 B) builds a CStr, asks `([this+0x10])->vt+0x28(&temp)` for it, and copies the
  result to the caller when it is non-empty, otherwise falls back to the CStr member at `this+8`.
  The observed target of that slot is `csystem_win32_get_caption` (0x003C7E70), whose body returns
  the empty literal 0x004EFBAB and nothing else, so at run time the fallback arm is the only one
  taken and the body degenerates to "return the member". Which window class owns it cannot be read
  from the code. Refused.

### The renderer and presenter bodies (2)

- **0x00245210** (335 B) gates on `[ctx+0x14] != 0 && [0x55AFF0] == 0`, then rewrites the cached
  render-state words at 0x55C318 / 0x55C32C / 0x55C330 and the dirty word at 0x55D604 (bit 0x20000),
  calls 0x00247300 with the five dwords at ctx+0x30..0x40, `ctm_vertex_frame_read`, and stores
  0x55C218 into ctx+0x10. On the other arm it flushes through 0x00246F90, copies the 0xE-dword
  state block at 0x55C00C and calls 0x002403D0.
- **0x00240E50** (433 B) is presenter bookkeeping over the globals 0x55C46C / 0x55C450 / 0x55C458 /
  0x55C474, 0x55D58C/0x55D5B8 and the 0x55DB3C..0x55DB48 counters, with `present_wait_spin`
  (0x00242500) and 0x00242570 on both arms.

Both are inside the renderer span that the last three tranches refused for the same reason: every
statement is a virtual hop on an unnamed `CXR_*` slot or a write to an anonymous cache word, and the
2006 `CXR_RenderContext` is not defined in the tree (forward declarations only). Refused.

### The animation graph instance (7)

- **0x00235F90** and **0x00236000** are twins: a counter at +0x1C (resp. +0x20) and a pointer at
  +0x14 (resp. +0x18); if the counter is positive and the pointer set they just bump the counter,
  otherwise they resolve the owner (0x237520 for the anim graph, 0x190310 for the anim list), take
  slot +0x4C, store the result through 0x00015920 and set the counter to 1. The two observed
  targets (`cwres_anim_graph_get_anim_graph`, `cwres_ag_anim_list_get_anim_list`) name the resource
  pairs, not this class's method.
- **0x00235D80** (228 B) walks an animation track array: 0x80-byte records, a double at +8, a word
  at +0x6E, flag bit 2 at +0x72, an index table at +0x12C and a second at +0x134, invoking a
  registered callback from `([this+0x54]+0x14)[event]`.
- **0x00235E70** (95 B) is a three-line forwarder: `callback = ([edi+8])[edx]; if (callback)
  callback(...); else zero the out float and tail-call 0x233DF0`.
- **0x00237690** (291 B), **0x002377C0** (78 B) and **0x00237A00** (85 B) all go through
  0x0023A110 / 0x0023A210 to resolve a sequence entry, then test 0x0023A100-family slots or
  `cxr_anim_sequence_tracks_get_duration` and read/write the word at +0x6C/+0x70 on the instance.

None of the six has a reference body: the 2006 animation classes (`CXR_Anim_Graph*`, `CWAG2I_*`)
are a different design from this instance object, whose fields at +0x14/+0x18/+0x1C/+0x20 and the
0x80-byte track records appear nowhere in the tree. Refused for lack of any second fact.

### The pose and constraint bodies (6)

- **0x00239180** (280 B) scans the 0x80-byte record array at `[[ebp+0xC]+0x18]`, comparing a double
  at +8 against the caller's value (two comparisons), a word at +0x6E and flag bit 2 at +0x72,
  calling 0x00237AB0 on hits; then a second pass over the same array on one comparison, then
  `ebp->vt+0` → 0x00237590, the slot-8 copy of the hit record through 0x002F4920 and the returning
  pointer `data + (count<<7) - 0x80`.
- **0x002392A0** (477 B) clears flag bit 2 at `[edi+0x2A]`, calls `edi->vt+0`, tests the result
  through 0x0023A210 with the caller's key (0x8000 rejected), then 0x00239180 and 0x00238A40.
- **0x002330A0** (612 B) increments the counter at `[ebx+8]` and builds a solver input from
  `[eax]`, `[eax+4]`, the double at `[eax+0x10]` and the float at `[eax+0x18]`, ending in
  `cmin_distance_to_point_constraint_solver_solve` (0x00239CF0).
- **0x00232290**, **0x002307D0**, **0x002300C0** are the large evaluators (1.4 KB, 3.8 KB, 1.6 KB)
  that call 0x00235F30 / the tracks getter and drive the instance above; 0x002307D0 alone carries
  nine float constants (1.0f, 2.0f, 0.0, -0.0) and 0x002300C0 three CStr table stores.

All five are the pose/constraint solver of the animation instance, and the 2006 tree has no
`CMin_*Constraint` declaration for the family that 0x00239CF0 belongs to (that name is itself a
description adopted earlier). Refused; a name would have to invent the class.

### Sound, net, wave, navigation, map data, physics (7)

- **0x0022C520** (275 B) is a randomised sound emission: 0x003D3260 resolves the sound by name,
  bytes at +0x18..+0x1B scale a pitch/volume by the doubles at 0x519178/0x519180, `rand`
  (0x004145F5) adds the jitter, and the call goes through `[ebp+0x58]` with the voice handle from
  `[ebx+0x330]` (`sound_ctx_voice_create`). The owner is a world-object class whose name is not in
  the code; refused.
- **0x00212CD0** (283 B) is `CWorld_ServerCore`'s message marshal: it packs bytes from the four
  arguments at 0x212CEF-0x212D05 behind the `[esi+0x240]` gate, scales with 1.0f (0x518EF8) and
  255.0f (0x004EE5DC), and hands the 0x100-byte buffer to `cworld_servercore_net_put_msg`
  (0x00213AE0). The registered name would be the specific `Net_Put*` overload, and the 2006
  `CWorld_ServerCore::Net_PutMsg` family has seven of them; the body alone does not choose. Refused.
- **0x001FEFB0** (275 B) indexes the 8-byte records at `[this+0x2C]`, rejects an index below 0 or
  past the count at record[0], rejects a zero word at +8, adds the base at `[this+0x30]+4`, reads a
  16-bit value, and calls `wave_context_sample_duration` (0x001FED60); the failure value is the empty
  string 0x004EFBAB. A "sample name at index" accessor whose class has no 2006 definition. Refused.
- **0x001DBF10** (199 B) is the nav-grid link probe: two `block_nav_grid_get_at` calls (0x00327180),
  a 0x101C-byte cell layout and the link table at +0x7C. The `CWorld_BlockNav` family has no 2006
  definition at all (the reason the block-nav slots pass gave), so this stays refused.
- **0x001D9720** (442 B) allocates 0x1020 bytes (0x00415E10) under an SEH frame, takes
  `cmapdata_get_world` (0x003B9F80) and fills the block from the world's map data. The reference
  `CMapData` methods are all named already (14 of 14), and this body is not one of them; it is the
  consumer side. Refused.
- **0x001D5AE0** (120 B) is a destructor body: 0x001D4250 first, then three `TPtr` releases at
  +0x1B0/+0x1B4/+0x1B8 with the top-bit-preserving decrement and `vt+0x10` on zero, clearing the
  flag byte at +0x1AC, and 0x0014AC00 last. Any class with those three members has this destructor;
  refused.
- **0x001D3820** (105 B) installs table 0x0050C7DC (slot 0 = `creference_count_mrtc_get_runtime_class`,
  i.e. the base's descriptor 0x53A210 `CReferenceCount`, not a derived one), zeroes the record, sets
  words +0x18 = 0x0B, +0x1A = 0xFFFF, +0x1C = 0x80 and stores
  `cwo_physics_state_get_move_subdivision_size` into the float at +0x20. The table answers
  "CReferenceCount", so the derived class cannot be read. Refused.

### The layout string parser and the reference-count twin (2)

- **0x001BE500** (376 B) parses a comma-separated layout string: a CStr built from the `","` literal
  at 0x004F38F8, `CStrBase::Find` (0x002EE1C0, named above) for the split, the `'c'` literal
  0x0050B420 for a flag, a 0x3FF cap on the formatted text, 0x003E6AC0 for the conversion, then
  0x001BD810 and slot +0x10. It sits between `cmwnd_cube_layout_layout_clear` (0x001BE3F0) and
  `cmwnd_cube_layout_on_create` (0x001BE680) and is almost certainly a `CMWnd_CubeLayout` member,
  but the 2006 class declares no string parser among its members and the four arguments
  (`ret 0x10`) do not map onto `Layout_SetMapping` or `Layout_Clear`. Refused; the class is likely
  and the method is not.
- **0x00233650** (83 B) decrements a reference count at +0x14 of the object at `this+4` and, at zero,
  releases the payload at +0x18 and frees through the object manager 0x557AA8 — the same release
  dance as 0x002F4790 over a different member. Refused for the same reason as the container helpers.

## One note on the ranking

`name_from_profile` counts *named* callees, so every name added here raises the score of the bodies
that call it. That is why the window refills with CStr callers: `0x002F2730` (rank 213 in the rebuilt
list) calls `cstr_find`, and `0x002F1D60 / 0x002F1C20 / 0x002F1A50 / 0x002F18D0` call `cstr_get_fmt`.
They are the natural next tranche, and the evidence for them is the same table plus the bodies.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    943 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11629 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    396 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS

$ python3 tools/function_names/coverage.py --audit-disposition
disposition audit              : PASS
$ python3 tools/function_names/coverage.py --audit-classes
class-status audit             : PASS

$ python3 -m unittest discover -s tools/function_names/tests -q
Ran 22 tests
OK
```

`coverage.py --write` after the pass: 654 observed VAs named of 2,871 (22.78%), 943 symbol rows,
2,217 reviewed refusals, reconciliation OK, 230 registry classes unchanged, 2,826 of 11,629 slots
labelled.

The eleven VAs are generated function starts and appear as `named` in the disposition table:

| VA | generated body | disposition |
|---|---|---|
| 0x002ED9A0 | `src/recomp/gen/recomp_0034.c:204741` | `named,,,cstr_get_fmt` |
| 0x002EDAF0 | `src/recomp/gen/recomp_0034.c:205120` | `named,,,cstr_val_int` |
| 0x002EDB90 | `src/recomp/gen/recomp_0034.c:205290` | `named,,,cstr_val_fp64` |
| 0x002EDD90 | `src/recomp/gen/recomp_0034.c:205918` | `named,,,cstr_compare` |
| 0x002EDFA0 | `src/recomp/gen/recomp_0034.c:206487` | `named,,,cstr_compare_no_case` |
| 0x002EE1C0 | `src/recomp/gen/recomp_0034.c:207127` | `named,,,cstr_find` |
| 0x002EF080 | `src/recomp/gen/recomp_0034.c:210598` | `named,,,cstr_dopr_format` |
| 0x002F0FE0 | `src/recomp/gen/recomp_0035.c:856` | `named,,,cstr_equals_char_ptr` |
| 0x002F13F0 | `src/recomp/gen/recomp_0035.c:1579` | `named,,,cstr_construct_from_strbase` |
| 0x001BCDB0 | `src/recomp/gen/recomp_0023.c:12884` | `named,,,cmwnd_cube_layout_ctor` |
| 0x001B4580 | `src/recomp/gen/recomp_0022.c:34887` | `named,,,cmwnd_cube_menu_ctor` |

Files changed:

- `tools/function_names/known_symbols.csv` — eleven rows appended (943 rows, 7 fields, no duplicate
  VAs or names).
- `pipeline/omarchy-profile-20261203/coverage-20261205.md` — the numbers table, the literal
  denominator rows, the opening counts, the audit-trail row and the prose counts, so the
  report-consistency tests pass.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated by `coverage.py --write`.
- `tools/function_names/{string,const,combined}_matches.csv` — rewritten by re-running the three
  matchers before any symbol was added, so their queue is the pre-pass state.
