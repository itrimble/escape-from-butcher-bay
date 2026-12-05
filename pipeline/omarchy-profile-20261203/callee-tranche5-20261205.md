# Callee tranche, ranks 241-280: CMWnd, CubeMenu and physics-state constructors, 5 Dec 2026

Eighth read of the observed-but-unnamed set, applied to ranks 241-280 of the callee-ranked list.
This is the tail of the ranking, where every body has exactly **one** already-named callee, so the
callee set carries no discriminating evidence at all. Forty bodies were read against the 2006 tree;
four now carry a name. Three of the four are constructors or new-expression helpers identified by
the class record their installed table or their registry factory points at, and the fourth is
`CWO_PhysicsState::Clear` read field by field. The other thirty-six are refused with the body fact that stopped each one.

One of the four overturns an earlier refusal. `0x001D3820` was refused by tranche 4 with "the table
answers CReferenceCount, so the derived class cannot be read". That is true of the table and false
of the body: the body writes the three constants of `CWO_PhysicsState::Clear` in the reference's
order and ends on the same `GetMoveSubdivisionSize()` call. The earlier reason stays on the record
in this report; the table entry now names the function.

## The list

Built exactly as specified (three committed callpair files, owner = containing generated function,
callee must already be in `known_symbols.csv`, VA must be in the five dumps), and written to
`/tmp/ranks-pinned.txt` **before any body was opened**:

```
python3 - <<'EOF' > /tmp/ranks-pinned.txt
import sys, collections
sys.path.insert(0,'tools/function_names')
import coverage, name_from_profile as p
obs=coverage.load_dumps(); named={int(k,16):v for k,v in coverage.load_symbols().items()}
fns=p.load_functions(); starts=[f['start'] for f in fns]
def owner(va):
    f=p.containing(fns,starts,va); return f['start'] if f else va
callees=collections.defaultdict(set)
for fn in ('callpairs-20261205.txt','callpairs-prisonyard-20261205.txt','callpairs-arrival-20261205.txt'):
    for line in open('pipeline/omarchy-profile-20261203/'+fn):
        q=line.split()
        if len(q)!=3: continue
        try: a,b=int(q[0],16),int(q[1],16)
        except ValueError: continue
        if b in named: callees[owner(a)].add(named[b])
obs_i={int(v,16) for v in obs}
for n,a in sorted(((len(s),a) for a,s in callees.items() if a in obs_i and a not in named), reverse=True):
    print(f'{n} 0x{a:08X}', ' '.join(sorted(callees[a])[:4]))
EOF
sed -n '241,280p' /tmp/ranks-pinned.txt
```

The snapshot has 360 rows, all with one named callee. The forty, in rank order:
`0x001DBF10 0x001D9720 0x001D5AE0 0x001D3820 0x001B9130 0x001B90D0 0x001B2570 0x001B1760
0x001AFC80 0x001AD470 0x001AD2F0 0x001AC0C0 0x001A9260 0x001A3090 0x001A2880 0x001A16F0
0x001A1210 0x001A0FA0 0x00195F40 0x00192F90 0x00192D00 0x00188C30 0x0017B0E0 0x00178B60
0x001763A0 0x00172D20 0x0016AAC0 0x00169C80 0x0015EBA0 0x00151670 0x00150370 0x0014DAD0
0x0014CA10 0x0013C030 0x0010F830 0x0010CE80 0x000EA5A0 0x000E91D0 0x000E8C80 0x000E6010`.

All forty are generated function starts (`src/recomp/gen/recomp_0013.c` to `recomp_0025.c`) and all
forty are in the five dumps.

The window moves as it is filled: the four names below remove four rows and raise the named-callee
count of their callers, so a rebuild of the same list now puts a different forty into ranks 241-280 —
thirty-five of the pinned forty plus `0x001FEFB0 0x001D45C0 0x001B8CE0 0x001B8CC0 0x0019CFD0`. Two
of the five new entrants are the registry factories that named `0x001B90D0` and `0x001B9130` this
pass (`0x001B8CC0` and `0x001B8CE0`), which is the self-consumption the earlier reports describe.
This report is written against the pre-pass snapshot, the only stable reading of "ranks 241-280".

## Method

1. The three matchers ran first. `string_match.py`: 3,844 image strings, 48 bodies with a
   distinctive literal, 0 high and 0 medium. `const_match.py`: the same 4 rows as the last three
   passes (`0x00049D80 0x003FDEB0 0x00042CB0 0x001C5B90`), none in this tranche.
   `combined_match.py`: the same 5 rows (`0x0013DAF0 0x00315A20 0x00202960 0x000BF880 0x00170B30`),
   none in this tranche. Every name here is manual.
2. Bodies were decoded from `game_files/default.xbe` with capstone 5.0.7, installed for this pass
   into a throwaway venv: the repository's Python has no capstone on this machine, and the earlier
   reports' 5.0.9 refers to the Omarchy host. Section shifts come from the XBE section table, not
   from a remembered constant: `.text` at `va - 0x10000`, `.rdata` at `va - 0xF380`, and **`.data` at
   `va - 0xECC0`**. The `- 0xECCC0` in the tranche 4 report was a typo (one extra C); the verified
   shift is `0xECC0` (VA 0x536CC0 minus file 0x528000): the record at `0x0054650C` then reads `0x00508850` ("CMWnd_CubeMenu"),
   `0x001B8CC0` and `0x00546714` at +0, +4 and +8. The text shift was checked the same way before
   use: `0x001DBF10` decodes to the `sub esp,0x14 / push ebp / mov ebp,[esp+0x1c]` sequence that the
   generated C for that VA opens with.
3. Class identity comes from two structures, both read out of the image rather than assumed:
   the runtime-class record (`+0x00` name string, `+0x04` create-object function, `+0x08` base
   record, `MRTC_CRuntimeClass` at `Mrtc.h:1562`) and the vtable whose slot 0 returns that record.
   For every one of the forty VAs the raw image was scanned for a dword equal to the VA inside
   `.rdata`, then walked back to the nearest table start whose slot 0 is a `mov eax,imm32; ret`
   stub, and the descriptor it returns was resolved to its name string. Eleven of the forty are
   table members:

   | VA | table | slot | slot-0 descriptor |
   |---|---|---|---|
   | `0x001D5AE0` | `0x0050C810` | `+0x014` | `CWObject_Client` |
   | `0x00192F90` | `0x005041A8` | `+0x060` | `CReferenceCount` |
   | `0x00192D00` | `0x005041A8` | `+0x064` | `CReferenceCount` |
   | `0x0014CA10` | `0x00501FB0` | `+0x014` | `CWO_Character_ClientData` |
   | `0x00178B60` | `0x00501FB0` | `+0x024` | `CWO_Character_ClientData` |
   | `0x0014DAD0` | `0x00501FB0` | `+0x028` | `CWO_Character_ClientData` |
   | `0x0010F830` | `0x004FF570` | `+0x018` | `CModelHistory2` |
   | `0x000EA5A0` | `0x004FBB10` | `+0x03C` | `CReferenceCount` |
   | `0x000E8C80` | seven tables | `+0x03C` | `CReferenceCount` |
   | `0x000E91D0` | two tables | `+0x03C` | `CReferenceCount` |
   | `0x000E6010` | `0x004FBE58` | `+0x058` | `CReferenceCount` |

   Two traps in that table are worth recording. `0x00501FB0` is eleven slots and the next table
   starts at `+0x02C`, so `0x00501F88` (which the first walk-back landed on) is the *previous*
   pack, not this class. And a mid-table entry that returns a class number — `0x000E8AB0` and
   `0x000E8C70` are `GetModelClass`-style stubs — looks exactly like a table start to a
   descriptor-stub test, which is why three of the `+0x008` hits in the first pass were spurious.
4. That slot evidence is deliberately **not** used to name anything in this tranche. Where the
   owning class is known, the 2004 table order is not the 2006 declaration's: `CXR_Model` declares
   `Create` first and the shipped model tables put an anim-sequence method in that slot, and
   `CWO_Character_ClientData`'s 2006 virtual run is dozens of methods long against eleven shipped
   slots. Where slot 0 answers `CReferenceCount` the class has no `MRTC_DECLARE` at all and no
   header to compare against. A slot number is therefore not a name here; the class attribution in
   the table above is the useful part and is reported per row below.

## The four names

### `0x00195F40` → `cmwnd_ctor` (high)

`CMWnd::CMWnd()` (`MWindows.cpp:1274`) is one statement, `Clear()`, and the shipped body is the
member construction the compiler adds around it.

| shipped | reference |
|---|---|
| `mov [esi],0x5047E8` as the first store | the CMWnd table; its slot 0 is `cmwnd_class_descriptor` (0x00193AE0), the CMWnd registry record 0x005462DC |
| container members at +8/+0x2C/+0x34 set to tables 0x5042E8/0x5042F8/0x5042D8 | the `TArray` members `CMWnd` declares at its head, `m_lspWndChildren`, `m_lspAccellerators`, `m_lspFonts` (`MWindows.h:281-292`); `cmwnd_get_num_items` reads the child count at `[[this+0xC]+4]`, the same container |
| CStr members at +0x1C/+0x24/+0x48/+0xA8/+0xB0 get 0x511238 and a null payload | the five `CStr` members of that run (`m_Script_Create`, `m_Script_Destroy`, `m_Script_Update`, `m_ID`, `m_Group`), each 8 bytes: table plus `m_spD` |
| `push 8 / push 4 / push 0x2F1020 / push 0x2F1530` then `0x00414617` on a buffer at +0xB8 | constructs the four `CStr` entries of `m_aButtonDescriptions[4]`; 0x002F1020 is the CStr constructor (installs 0x511238, nulls +4), 0x002F1530 its destructor |
| last call is `cmwnd_clear` (0x001947B0) | `Clear();` |

Two independent facts: the installed table's descriptor, and the member array built with the CStr
constructor followed by the reference's only call. The same body is cited as the CMWnd base
constructor by `cmwnd_cube_layout_ctor` (0x001BCDB0), which calls it before installing its own table.

### `0x001B90D0` → `cmwnd_cube_menu_new_instance` (high)

Allocates 0x1128 bytes through 0x00307B10 under an SEH frame, calls `cmwnd_cube_menu_ctor`
(0x001B4580) on the block and returns it with the CMWnd_CubeMenu table 0x005070E8 still installed —
so it is the class's allocation-plus-construction helper, not the constructor.

Two independent facts. The class record for CMWnd_CubeMenu (0x0054650C) holds 0x001B8CC0 in its
create-object field at +4, and 0x001B8CC0 is a five-instruction body that calls this VA and then
sets the reference-count bit `0x80000000` at +4 — the `MRTC_DECLARE` factory and its new-expression
helper. Second, the size: 0x1128 is the same block the fork variant below allocates, which is what a
subclass that adds no members should share.

### `0x001B9130` → `cmwnd_cube_menu_fork_new_instance` (high)

The same helper for the fork: allocates 0x1128, runs `cmwnd_cube_menu_ctor`, then overwrites [this]
with table 0x00506E88, whose slot 0 (0x001B54F0) returns descriptor 0x00546520, the record whose
name string is `CMWnd_CubeMenu_Fork`.

Two independent facts: the installed table's descriptor, and the fork's own record 0x00546520, whose
create-object field at +4 is 0x001B8CE0 — the factory that calls this body and sets the refcount bit.
The fork's table is already recorded as installed by this VA in `fork-system-slots-20261205.md`.

### `0x001D3820` → `cwo_physics_state_ctor` (high)

`CWO_PhysicsState::CWO_PhysicsState()` (`WObjCore.cpp:300`) is `Clear()`, and `Clear()`
(`WObjCore.cpp:279-298`) is a list of assignments the shipped body reproduces in the same order.

| shipped | reference |
|---|---|
| word +0x18 = 0x0B | `m_MediumFlags = XW_MEDIUM_SOLID \| XW_MEDIUM_PHYSSOLID \| XW_MEDIUM_GLASS`; the three bits are 1, 2 and 8 (`XRMediumDesc.h:11-14`), so 0x0B |
| word +0x1A = 0xFFFF | `m_iExclude = ~0` |
| word +0x1C = 0x80 | `m_ObjectFlags = OBJECT_FLAGS_STATIC`, `M_Bit(7)` (`WObjCore.h:38`) |
| word +0x1E = 0 | `m_ObjectIntersectFlags = 0` |
| `mov eax,esi; call 0x001D38F0; movss [esi+0x20],xmm0` | `m_MoveSubdivisionSize = GetMoveSubdivisionSize();` — the last assignment in `Clear()`, and 0x001D38F0 already carries the name `cwo_physics_state_get_move_subdivision_size` in this registry |
| `mov [esi],0x50C7DC`; that table's slot 0 is 0x0002C370 | the inherited `CReferenceCount::MRTC_GetRuntimeClass` — what a class with no `MRTC_DECLARE` gets, and `CWO_PhysicsState` is declared without one (`WObjCore.h:173`) |

Three facts, not two: the constant triad in the reference's order, the call the reference's `Clear()`
ends on with `this` in the same register, and the headerless-base table.

Caveat, stated because it is the reason an earlier pass refused: the 2004 record is 0x24 bytes with
a compact primitive array, not the 2006 `m_Prim[3]` of 3×16 bytes, so the offsets are not the
header's. The identification rests on the three constants and the subdivision call, not on a field
map, and 0x001D38F0's own walk over a 6-byte primitive record agrees with the compact layout rather
than the header's.

## The thirty-six refusals

Each row gives what the body is doing (read from the image this pass) and the fact that blocks a
name. Three of them (`0x001DBF10`, `0x001D5AE0`, `0x0017B0E0`) repeat a refusal from an earlier
report; where this pass adds a class attribution the row gives that instead of repeating the old
wording.

### Nav grid and physics, `0x001Dxxxx`

| VA | bytes | body | why refused |
|---|---|---|---|
| `0x001DBF10` | 199 | calls the grid's `GetAt` (slot +0x1C) on a 12-byte position, tests bit 2 of the result, then walks a three-deep index window testing bits 1 and 8 | the nav-grid link probe again: `CWorld_BlockNav` has no 2006 declaration at all (the reason the block-nav slot pass gave), so its leaves cannot be anchored |
| `0x001D9720` | 442 | allocates 0x1020 under SEH, reads three length bytes off a cursor, builds a name through CRegistry +0x158/+0x160 (`GetThisName`/`GetThisValue`), copies it into a 0x1000-byte stack buffer and calls +0xE8 or +0xC4 with it | a registry-driven creation path with a stream-shaped name; the reference has many methods with this shape and the two slot targets are shared accessors, so the body supplies no second fact |
| `0x001D5AE0` | 120 | destructor: base teardown 0x001D4250, then three `TPtr` releases at +0x1B0/+0x1B4/+0x1B8 with the top-bit-preserving decrement and `vt+0x10` at zero, clears +0x1A8, masks +0x1AC with 0x80, tail-calls 0x0014AC00 | `0x0050C810 +0x014`, a six-slot table whose slot 0 returns the `CWObject_Client` record; that class has two bases (`CWObject_CoreData` and `TLinkSP<CWObject_Client>`, `WObjCore.h:680`), so this is the secondary base's table and a destructor-shaped body there is the compiler's complete-object copy, not a declared member; the three released members are unlabelled |

### Front end and CMWnd neighbours, `0x001B1xxx`-`0x001B9xxx`

| VA | bytes | body | why refused |
|---|---|---|---|
| `0x001B2570` | 206 | lazily initialises a timer (bit 0 of 0x56C720, double at 0x56C718), derives a delta from 0x002F3940/0x0002C750 minus the double at +0x8068, gates it against 0x519760, stores a float at +0x17B0, accumulates +0x17B8, then calls 0x001B2820 and `cwobject_crow_walk` | a per-frame transition/clamp step; the frame gate and the two tail calls fit a screen-transition timer and a creature walk equally, and the object's +0x17B0 family is unlabelled |
| `0x001B1760` | 161 | takes a 0x68-byte record from the allocator at [esi+0x12A8] (0x00333330), zeroes it, fills +0xC from the argument and +0x1C from [esi+0x15DC], checks 0x00314AC0 and hands three sub-objects to slot +0x44 | a subsystem record builder whose parent's +0x15E4/+0x16F8 members have no reference definition |

### The 2D drawing helpers, `0x001A0xxx`-`0x001A3xxx`

| VA | bytes | body | why refused |
|---|---|---|---|
| `0x001AFC80` | 348 | clamps the float at +0x17B4 to 1.0, composes the matrix at +0x17C0, builds a rotation from a `cos`/`sin` pair (0x004165FC) through `quat_to_matrix4`, copies 16 dwords to the output argument | the front-end matrix helper tranche 4 rejected; the receiver arrives in `ebx`, not `ecx`, and no reference body takes a matrix out of a scroll phase |
| `0x001AD470` | 137 | reads the 6-byte cell at [edi+…] through the 5×(x+20y) index, calls 0x001AF690, clears the id to 0xFFFF, and plays a sound with a pitch derived from [esi+0x12A4] | a cube-menu cell sound step whose class (the 0x10EC screen record) has no 2006 method with this signature |
| `0x001AD2F0` | 379 | fetches a neighbour cell with 0x14 bounds checks, rejects ids whose attribute byte has bit 0, allocates a 0x1C-byte voice record, copies the cell's 6 bytes in and plays it | same family, same missing declaration |
| `0x001AC0C0` | 87 | static initialiser: builds a temporary attributes block (0x003BE3C0, `crc_attributes_set_default_real`), registers 0x559A48 and 0x55C00C, sets 0x55C044 = -1 | a static constructor for two globals; no reference counterpart and no class |
| `0x001A9260` | 202 | takes slot +0x98 (a registry child), reads its +0x160 value as a CStr, splits it on "," twice and converts both halves through slot +0x58, which is `cstr_val_int` in this registry | a two-integer property reader; the reference has no member whose body is this, and the value slot is a shared CStr accessor |
| `0x001A3090` | 1409 | parses a wide string into 0x400-byte rows (0x20 of them), splits on the vertical-bar literal 0x004F6178 with `cstr_find`, formats through 0x003E6AC0 and 0x001A2F10 with a 0x1F limit | a table-string loader; the 0x400 row stride and the pipe separator belong to an unnamed UI table and the reference declares no parser with this shape |
| `0x001A2880` | 686 | builds a transformed quad, allocates a 0x68-byte block (0x00333330), applies the attribute defaults, calls slot +0x60 and then 0x00333A70/0x00333B60 | one of the inlined 2D quad paths; the only named thing it touches is the attribute helper, which every draw path uses |
| `0x001A16F0` | 189 | combines the argument rect with +0x60/+0x64, scales through +0x70/+0x74 and the float argument, then calls 0x001A1210 | a wrapper around three unlabelled neighbours |
| `0x001A1210` | 1248 | clips a rect against the surface, builds four vertices with UVs from the 12/8/4-byte allocators, transforms and calls `cxr_util_render_surface` | a textured-quad renderer; `CXR_Util::Render_Surface` is the callee, and the caller is one of several inlined draw paths with no declared member |
| `0x001A0FA0` | 162 | sets +0x5C to the surface argument, queries its size through slot +0x40, clamps both to 1 and stores them at +0x70/+0x74 | a surface/division setter with no reference method and no class |

### Subclass tables and the render surface helpers, `0x00192xxx`-`0x0019xxxx`

| VA | bytes | body | why refused |
|---|---|---|---|
| `0x00192F90` | 347 | takes a wide name and a rect, allocates 4/8/6-byte-per-element arrays through 0x00333960/0x003339B0/0x00333A30/0x003339F0, calls slot +0x6C on the context and fills a record (word 2n, three pointers, flag 2) | `0x005041A8 +0x060`; the table's slot 0 is `CReferenceCount`, the class is headerless, and the three typed allocators are only reachable from it |
| `0x00192D00` | 652 | same build path with 0x400/0x600 caps on the two element counts and an SEH frame around the allocations | `0x005041A8 +0x064`; same class, same missing declaration |
| `0x00188C30` | 220 | reads [this+0x198C]'s slot +0x48, converts to a CStr and compares it against "" through 0x002EDC10/0x002EDC80, then writes +0x68/+0x6C and zeroes four locals | an emptiness test on a member CStr; the reference has no method whose body is this, and the compare pair is shared |
| `0x0017B0E0` | 1323 | the health-HUD body: `cwobject_character_on_client_message` plus the 0x001A1xxx draw helpers and a `CStr` format | already refused by `backlog-20261205.md` with the reason that 0x00188D40 holds this name; nothing read this pass changes that |

### Client objects and the 0x0017xxxx/0x0014xxxx block

| VA | bytes | body | why refused |
|---|---|---|---|
| `0x00178B60` | 177 | stores slot +0x20 of one argument at +0x19C, the three position deltas of two objects at +0x1A0..+0x1A8, tests their squared length against 0x5196A8 and calls 0x0017C960 when it is over | `0x00501FB0 +0x024` of `CWO_Character_ClientData`; the class declares dozens of virtuals against eleven shipped slots, so the position is not the declaration's, and the body fits both an LOD pick and a proximity test |
| `0x001763A0` | 94 | null-checks `this`, gets the interface through slot +0x6C, then calls +0x1CC on one argument and +0x90/+0xA4 on the interface | a three-call forwarder; every call is through an unnamed table |
| `0x00172D20` | 1712 | reads the 4-bit field at +0x164, walks the runtime-class chain of [ebx+0x184] against 0x53AB44, then dispatches on the resulting kind | the move/physics stage; 0x53AB44's class has no header and the body's kind switch is address-ordered |
| `0x0016AAC0` | 1856 | a 1,856-byte body with four internal branch targets and three engine calls (0x00043E50, 0x0013CD40, 0x00311B10) | no reference candidate; the callees are unnamed plumbing and no field or constant is distinctive |
| `0x00169C80` | 91 | `GetClientData` (0x00151630), then reads the word at +0xC6E, resolves [data+0x1D0] slot +0x37C and indexes [.. +0x18][id*4] to test +0x120 < 0 | three dereferences through tables with no labels; no reference body has this shape |
| `0x0015EBA0` | 63 | runs `timeleap 0` through `cworld_client_core_execute` and clears bit 4 at +0x1FC | the ambiguity `review-queue-pass2-20261205.md` recorded stands: a command callback and a state clear produce the same 63 bytes |
| `0x00151670` | 53 | walks a runtime-class chain from [this+0x18C], comparing each record's name pointer with the `CReferenceCount` name pointer and following +8 | a template instantiation (`MRTC_IsKindOf`-shaped); the reference has no named function with this body, and the walk is generic over every operator |
| `0x00150370` | 307 | serialises a container: writes a count byte, loops the entries calling slot +0x60 on each and appends their bytes through a cursor in `edx` | a stream writer with implicit register arguments; no class and no reference counterpart |
| `0x0014DAD0` | 1189 | updates the member at +0x30 from the argument (0x0022EB90), reads the signed count at +0x21E, takes an argument-side vector through slot +0xAC and clears bits 0x0D of the flag byte at +0x71 | `0x00501FB0 +0x028` of `CWO_Character_ClientData`; same order problem, and the body updates fields the 2006 class declares in a different run |
| `0x0014CA10` | 3004 | copies +0x20 and the double at +0x28, checks the class chain against 0x53AB44, raises on mismatch, then copies +0x30 upward member by member | `0x00501FB0 +0x014` of `CWO_Character_ClientData`; the largest body in the tranche and the least anchorable — every member it copies is unlabelled, and the class-chain check names only the base |
| `0x0013C030` | 563 | validates a skeleton and a frame index, fetches slot +0x30, copies a 0x30-byte keyframe, builds a transform and looks the result up through 0x0034F130 | a keyframe-to-transform step; the lookup callee is unnamed and the class has no header |

### Renderer helpers in the `0x000Exxxx`/`0x0010xxxx` block

| VA | bytes | body | why refused |
|---|---|---|---|
| `0x0010F830` | 119 | copies a 4×4 matrix from the argument, converts an int argument to float, takes two values from slot +0x8C on [this+8] and forwards matrix plus values to 0x0010C140 with a trailing 1 | `0x004FF570 +0x018`, the `CModelHistory2` table (slot 0 returns descriptor 0x0053A968); the declared `AddEntry` is a long body with the entry ring and `Clear()` calls, so this 119-byte wrapper is not it, and its two callees are unnamed |
| `0x0010CE80` | 62 | picks flag 0x100 or 0x180 from [this+0x1C] and calls `cxr_util_render_surface` with two matrix arguments and a 0.0001f priority | a `Render_Surface` wrapper; the flag choice needs the caller's class and there is no declaration |
| `0x000EA5A0` | 352 | `+0x03C` of table 0x004FBB10: the same +0x24/+0x10/+0x14 flag and frame test as 0x000E8C80, then compares the floats at +0x38 and +0x2C against 0x518F18 and 0x519098 before falling through | shared across model tables; with the 2004 slot order unknown and the class headerless the slot number cannot be read as a name |
| `0x000E91D0` | 85 | `+0x03C` of two tables: same frame test as 0x000E8C80, then 0x000D5C80 with two zero arguments | same family, one call further |
| `0x000E8C80` | 63 | `+0x03C` of seven tables: tests the byte at +0x24, calls 0x000D26F0, reads the current frame through the anim state and compares it against [this+0x20] + 4×[this+0xB] | the clearest body of the family and still refused: it is a shared base implementation whose 2006 name would come from a slot number the 2004 table does not share |
| `0x000E6010` | 60 | `+0x058` of table 0x004FBE58: takes the anim state's frame, and if [this+0x20] is not above it stores it and sets the flag at +0x24, clearing +0x34 | a frame high-water update; no reference body with this field set |

## Result

| | |
|---|---|
| in the ranked tranche | 40 |
| named this pass | 4 |
| no unique reference match, refused | 36 |

All four are high confidence. None is medium: each has at least two independent facts, and the
weakest (`0x001D3820`) has three.

`0x001D3820` is named against a refusal recorded in tranche 4; the reason for that refusal — that the
table answers `CReferenceCount` — is correct and is not hidden here. What changed is that the body
itself carries the evidence the table does not.

## Files and verification

- `tools/function_names/known_symbols.csv` — 4 new rows, 943 -> 947, no duplicate VAs, every VA a
  generated function start.
- `pipeline/omarchy-profile-20261203/coverage-20261205.md` — headline figures moved to 658 of 2,871
  (22.92%) and 947 symbol rows, with the audit-trail row for this pass.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` and
  `class-status-20261205.csv` — regenerated by `coverage.py --write`; the four named VAs leave the
  rejected table and every other row keeps its recorded reason.

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    947 fields 7 short 0 dupe-key 0  ok
csv audit                      : PASS

$ python3 tools/function_names/coverage.py --audit-disposition
disposition audit              : PASS

$ python3 tools/function_names/coverage.py --audit-classes
class-status audit             : PASS

$ python3 -m unittest discover -s tools/function_names/tests -q
Ran 22 tests
OK
```

`coverage.py --write` after the pass: 658 observed VAs named of 2,871 (22.92%), 947 symbol rows,
2,213 reviewed refusals, none deferred.

## What the next tranche looks like

The rebuilt window holds thirty-five of the pinned forty plus `0x001FEFB0`, `0x001D45C0`,
`0x001B8CE0`, `0x001B8CC0` and `0x0019CFD0`. The one pinned row that falls out is `0x000E6010`, the
last entry at one named callee, because rows above it gained a callee from this pass.

Two of the entrants are readable in one line each: the factories 0x001B8CC0 and 0x001B8CE0 are
`call <new_instance>; or dword [eax+4],0x80000000; ret`, so they are the registry create-object
functions for CMWnd_CubeMenu and CMWnd_CubeMenu_Fork, with the class record's create-object field
plus the five-instruction body as their evidence. The rest of the tranche is the same diet: bodies
whose only named neighbour is a shared helper, which is where the callee ranking has now arrived.
