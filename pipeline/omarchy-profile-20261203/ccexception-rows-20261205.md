# The CCExceptionLog row's 39 unnamed entries, 2026-12-05

The `CCExceptionLog` row of `known_vtables.csv` is 107 slots long, but the class owns
13 of them. This pass rebuilt the 39 observed-and-unnamed entries the row contributes,
found the table each one actually sits in, and named five of the functions where the
body and a declaration agree.

| | count |
|---|---|
| entries rebuilt from the worklist | 39 |
| inside CCExceptionLog's own 13-slot table | 1 |
| inside a different table | 38 |
| functions named | 5 (covering 7 entries) |
| entries left unnamed | 32 |

No entry was relabelled as `CCExceptionLog` that belongs elsewhere, and no name was taken
from a slot position alone.

## Where the row ends and what follows it

The extractor walks a run of code pointers in `.rdata` until it hits a non-code dword, so
the row is one run of 107 slots from 0x0051111C to 0x005112C7, and every class vtable in
that run was filed under whichever class the run started with. The constructors settle the
boundaries: each vtable is installed by a constructor that stores its address, and the
seven generated-store hits inside the run are 0x00511150, 0x005111C4, 0x005111D8,
0x005111EC, 0x00511200, 0x00511214 and 0x00511238 (plus 0x00511108, the object manager's
table, just before the row starts).

| table | start | slots | identity | evidence |
|---|---|---|---|---|
| T0 | 0x0051111C (+0x000) | 13 | `CCExceptionLog` | slot 0 returns 0x00545AA8; constructor 0x002F33A0 stores the table at this pointer |
| T1 | 0x00511150 (+0x034) | 29 | `CStrBase`, the string base `CStr` derives from | CObj prefix (0x002EC2F0 returns CObj's runtime class 0x0053A1FC, 0x00015560 is `MRTC_VirtualCheck`, 0x002EC2A0 is `MRTC_ClassName`), then four bodies CStr's table repeats at the same relative slots (+0x044, +0x058, +0x05C), and the true/false/true constants at +0x048..+0x050 that the header's string bases show for `IsAnsi`/`IsUnicode`/`IsPureAnsi` (MRTC_String.h:974-976). 25 virtuals against the 26 CStrBase declares in 2006 |
| T2 | 0x005111C4 (+0x0A8) | 5 | unregistered class, no MRTC prefix | slot 0 is a deleting destructor (0x002ED4A0), installed by the object-manager constructor 0x002ED3F0; not a CObj layout and not in the 230-record registry |
| T3 | 0x005111D8 (+0x0BC) | 5 | `CReferenceCount` subclass with only a destructor | slot 0 returns 0x0053A210 (CReferenceCount), slot 2 is 0x002EC4C0 |
| T4 | 0x005111EC (+0x0D0) | 5 | same shape | slot 2 is 0x002EC350; the +0x18 sub-object of the class whose outer table is T6 |
| T5 | 0x00511200 (+0x0E4) | 5 | same shape | slot 2 is 0x002F3DA0 |
| T6 | 0x00511214 (+0x0F8) | 9 | outer table of the helper built by 0x002EC8B0 | slot 0 returns this+0x18, slot 2 is an adjustor thunk onto the same sub-object; 0x002EC8B0 stores T6 at +0x00 and T4 at +0x18, and 0x002EC950 is its destructor |
| T7 | 0x00511238 (+0x11C) | 36 | `CStr` | the CCExceptionLog constructor stores it as `m_OutputFile` at +0x0C; 0x002F1530 (slot 2) is the CStr destructor, which rewrites the same vptr and drops the 13-bit CStrData refcount; slot 4 onwards are the string accessors |

13 + 29 + 5 + 5 + 5 + 5 + 9 + 36 = 107, the whole run.

T1 is the one identity here that rests on shape rather than a descriptor: the header has two
string bases (`CStrBase` at MRTC_String.h:696 and `CFStrBase` at 919), neither declares
`MRTC_DECLARE`, and both would show the inherited CObj slot 0. The 25-virtual length fits
`CStrBase`'s 26 declarations better than `CFStrBase`'s 27, and CStr derives from `CStrBase`
directly, so the base table is `CStrBase`. Medium confidence; nothing in this pass is named
from it.

Two corrections to the earlier read (`family-slots-20261205.md`):

- +0x034 is not a four-slot CObj table followed by a 30-slot unprefixed table at +0x044.
  If a table began at +0x044, its slot 0 would be the pure-call handler 0x004149B8, and the
  copies of 0x002ED9A0 / 0x002EDAF0 / 0x002EDB90 that CStr's table holds would land at
  different relative offsets in the two tables. Treated as one 29-slot table starting at
  0x00511150, they line up exactly at +0x044, +0x058 and +0x05C, which is what inheritance
  looks like in this image.
- The three five-slot tables are CReferenceCount subclasses that carry no `MRTC_DECLARE`, so
  their slot 0 is inherited from CReferenceCount rather than being a descriptor of their own.

## The 39 entries

| slot | VA | owning table (relative slot) | action | reason if unresolved |
|---|---|---|---|---|
| `+0x01C` | `0x00050610` | CCExceptionLog 0x0051111C (+0x01C, slot 8) | kept as a slot label (LogException); no known_symbols row | empty `ret 4` body; 0x00050610 fills 472 slots in 170 tables, so a symbol would misname the other 471 |
| `+0x078` | `0x002ED9A0` | CStrBase 0x00511150 (+0x044) | none | body calls the receiver's +0x04C slot and turns the result into -1 or 0; no string-base declaration has that shape at the index the 2006 header puts there (StrAny takes a position, returns a pointer) |
| `+0x07C` | `0x00244770` | CStrBase 0x00511150 (+0x048) | none | `mov eax,1; ret`, the folded true return; 8 slots in 7 tables point at it |
| `+0x080` | `0x000435D0` | CStrBase 0x00511150 (+0x04C) | none | `xor eax,eax; ret`, the folded false/NULL return; 424 slots in 131 tables point at it |
| `+0x084` | `0x00244770` | CStrBase 0x00511150 (+0x050) | none | same folded true return as +0x048 |
| `+0x08C` | `0x002EDAF0` | CStrBase 0x00511150 (+0x058) | none | calls the receiver's +0x048 slot, then +0x01C, and compares the two; CStr holds the same body at the same relative slot, but the 2004 virtual list runs past the 2006 one after the accessor block, so the declaration is not fixed |
| `+0x090` | `0x002EDB90` | CStrBase 0x00511150 (+0x05C) | none | walks the CStrData header behind two vtable calls; same inheritance and same order problem as +0x058 |
| `+0x0BC` | `0x0002C370` | CReferenceCount subclass 0x005111D8 (+0x000) | named at the class that defines the body (CReferenceCount::MRTC_GetRuntimeClass) | the slot holds the inherited body, so the five-slot class that owns this table adds no name of its own |
| `+0x0D0` | `0x0002C370` | CReferenceCount subclass 0x005111EC (+0x000) | named at the class that defines the body | same inherited slot |
| `+0x0E4` | `0x0002C370` | CReferenceCount subclass 0x00511200 (+0x000) | named at the class that defines the body | same inherited slot |
| `+0x100` | `0x002ECA10` | unregistered helper 0x00511214 (+0x008) | none | adjustor thunk: builds this+0x18 and tail-calls 0x002EC450 with that sub-object; the owning class has no registry descriptor and no header, so there is no declaration to name it with |
| `+0x118` | `0x002ED070` | unregistered helper 0x00511214 (+0x020) | none | 8-byte temporary under an SEH frame, last of nine entries for the same unregistered class |
| `+0x124` | `0x00015370` | CStr 0x00511238 (+0x008) | named cstr_deleting_destructor | slot +0x008 is the destructor slot (MRTC_Delete calls it with argument 1); the array path uses element size 8 and the CStr destructor 0x002F1530 |
| `+0x12C` | `0x002F0460` | CStr 0x00511238 (+0x010) | named cstr_char_at | bounds-checks against the receiver's +0x060 slot, then returns the byte at data+2+index; first virtual after the four CObj slots |
| `+0x130` | `0x002F04E0` | CStr 0x00511238 (+0x014) | none | one folded body in four slots: data+2 only for a non-empty ANSI string, the four "NULL on empty" char* accessors; four declarations share the address, so no single name is right |
| `+0x134` | `0x002F04E0` | CStr 0x00511238 (+0x018) | none | same folded body |
| `+0x138` | `0x002F04E0` | CStr 0x00511238 (+0x01C) | none | same folded body |
| `+0x13C` | `0x002F04E0` | CStr 0x00511238 (+0x020) | none | same folded body |
| `+0x140` | `0x002F0500` | CStr 0x00511238 (+0x024) | named cstr_str | returns data+2, else the empty literal 0x0053C4F0 (a NUL byte): the "always return a valid string" contract |
| `+0x144` | `0x002F0530` | CStr 0x00511238 (+0x028) | none | one folded body in four slots: data+2 only for a non-empty unicode string, the four "NULL on empty" wide accessors |
| `+0x148` | `0x002F0530` | CStr 0x00511238 (+0x02C) | none | same folded body |
| `+0x14C` | `0x002F0530` | CStr 0x00511238 (+0x030) | none | same folded body |
| `+0x150` | `0x002F0530` | CStr 0x00511238 (+0x034) | none | same folded body |
| `+0x154` | `0x002F0550` | CStr 0x00511238 (+0x038) | named cstr_str_w | returns data+2 only for a non-empty unicode string, else the empty wide literal 0x0053C50C |
| `+0x158` | `0x002F0590` | CStr 0x00511238 (+0x03C) | none | returns data+2+position*2: the StrAny(int) pair folded into one body, so the slot's own declaration cannot be told from its twin at +0x040 |
| `+0x15C` | `0x002F0590` | CStr 0x00511238 (+0x040) | none | same folded body as +0x03C |
| `+0x160` | `0x002ED9A0` | CStr 0x00511238 (+0x044) | none | the base class's body at the same relative slot (0x002ED9A0 also fills CStrBase +0x044), so the slot is inherited; the body still dispatches on +0x04C and returns -1/0 |
| `+0x164` | `0x002F0630` | CStr 0x00511238 (+0x048) | none | returns 1 when the string has no data, else the inverse of the CStrData unicode bit: IsAnsi-shaped. The 2006 header puts IsAnsi one slot earlier (+0x040), so the 2004 order is shifted |
| `+0x168` | `0x002F0650` | CStr 0x00511238 (+0x04C) | none | returns the CStrData unicode bit: IsUnicode-shaped, same one-slot shift |
| `+0x170` | `0x002F0A80` | CStr 0x00511238 (+0x054) | none | walks the CStrData bytes; no declaration in the string headers matches the walk |
| `+0x174` | `0x002EDAF0` | CStr 0x00511238 (+0x058) | none | inherited from CStrBase +0x058 (see +0x08C) |
| `+0x178` | `0x002EDB90` | CStr 0x00511238 (+0x05C) | none | inherited from CStrBase +0x05C (see +0x090) |
| `+0x17C` | `0x002F0AD0` | CStr 0x00511238 (+0x060) | none | returns data+2 or 0 and tail-jumps 0x002F0420, and the operator[] at +0x010 uses it for the bound: a length accessor, but past the point where the 2004 order is known |
| `+0x180` | `0x002F0AE0` | CStr 0x00511238 (+0x064) | none | 178-line body under an SEH frame; operation not tied to a declaration |
| `+0x184` | `0x002EFAF0` | CStr 0x00511238 (+0x068) | none | reads the argument, then the receiver's vtable, then calls a slot; not tied |
| `+0x18C` | `0x002F0EC0` | CStr 0x00511238 (+0x070) | none | 233-line body that reads the CStrData pointer at +4; not tied |
| `+0x194` | `0x002F06B0` | CStr 0x00511238 (+0x078) | none | 249-line body with a 0x10 frame; not tied |
| `+0x1A0` | `0x002F0D10` | CStr 0x00511238 (+0x084) | none | 205-line body with a 0xC frame; not tied |
| `+0x1A4` | `0x002F0CE0` | CStr 0x00511238 (+0x088) | none | counts characters of the argument string; Capture/Len-shaped, but no slot match survives the order shift |

## The five names

| VA | name | slot | why it holds |
|---|---|---|---|
| 0x0002C370 | `creference_count_mrtc_get_runtime_class` | +0x000 of 0x005111D8, 0x005111EC, 0x00511200 | six bytes, `mov eax,0x0053A210; ret`, and 0x0053A210 is this class's own `MRTC_CRuntimeClass` record, one record after CObj's 0x0053A1FC. `MRTC_DECLARE` at Mrtc.h:1905 emits exactly this body |
| 0x00015370 | `cstr_deleting_destructor` | CStr +0x008 | bit 1 of the argument runs the array-delete helper with element size 8 and per-element destructor 0x002F1530 (the CStr destructor), bit 0 frees through 0x00307C80. Element size 8 is the CStr member the CCExceptionLog constructor lays out at +0x0C |
| 0x002F0460 | `cstr_char_at` | CStr +0x010 | one argument, ret 4: bounds-checks it against the receiver's +0x060 slot, then returns the byte at data+2+index. The first virtual after the four CObj slots is CStrBase's first declaration, `operator[](int) const` (MRTC_String.h:746, overridden at 1476) |
| 0x002F0500 | `cstr_str` | CStr +0x024 | no arguments: returns data+2 for a non-empty ANSI string and otherwise the empty literal 0x0053C4F0, a NUL byte. That is the "always return a valid string" contract of `Str()` (MRTC_String.h:751), and the slot sits between the two four-body accessor groups the declaration order fixes |
| 0x002F0550 | `cstr_str_w` | CStr +0x038 | no arguments: returns data+2 only when the header says non-empty and unicode, otherwise the empty wide literal 0x0053C50C. `StrW()` at MRTC_String.h:757, immediately after the four wide accessors |

`known_families_slots.csv` gained five rows: `CReferenceCount +0x000`,
`CStr +0x008`, `CStr +0x010`, `CStr +0x024` and `CStr +0x038`. The CCExceptionLog
+0x01C label (`LogException`) was already there and is unchanged.

## What is left, and why

The 32 remaining entries fall into four groups.

- **One in CCExceptionLog's own table.** +0x01C is `LogException`, and the slot label says
  so. It gets no `known_symbols.csv` row because 0x00050610 is an empty `ret 4` body that
  fills 472 slots in 170 tables; naming the VA would mislabel the other 471 uses. The 2006
  body is compiled out by `M_NOEXCEPTIONINFO` (MRTC_Exception.h:16), which is why the slot
  is empty in this build.
- **Six in CStrBase.** +0x044 and +0x058/+0x05C are inherited bodies that also fill CStr's
  table; +0x048 and +0x04C are the folded true and false returns (0x00244770, 0x000435D0)
  that 7 and 131 tables share. A folded constant cannot be tied to one declaration, and the
  2004 virtual list does not match the 2006 order at those indices.
- **Two in the nine-slot helper table.** +0x008 is an adjustor thunk onto this+0x18 and
  +0x020 a method with an 8-byte temporary. The class has no registry descriptor, no
  header, and no name anywhere in the 230-record registry or the 2006 tree.
- **Twenty-three in CStr.** Four of the CStr slots that are left are folded quads: four
  identical "NULL on empty" char* accessors at +0x014..+0x020, four identical wide ones at
  +0x028..+0x034, and the `StrAny(int)` pair at +0x03C/+0x040, which returns
  data+2+position*2 from one body. Four declarations share one address in each case, so no
  single name is correct. From +0x048 the problem is order, not sharing: the table carries
  32 virtuals after the CObj prefix where the 2006 declarations imply 33 (26 in CStrBase
  plus the 7 CStr introduces), so at least one virtual arrived after 2004 and slot numbers
  stop matching declaration order. +0x048 and +0x04C are `IsAnsi`/`IsUnicode`-shaped but sit
  one slot later than the header puts them, which is the drift itself.

## Checks

`name_from_profile.py` over the five dumps still reports **548 pause, 442 move, 449
interact and 818 attack** functions (53, 24, 25 and 75 seeded after this pass).

- `known_symbols.csv`: 596 rows after the header, seven fields each, no duplicate VAs,
  591 to 596 by this pass. The only duplicate names are the pre-existing client/server
  mirrors `world_phys_intersect_world` and `world_phys_move_position`, which are distinct
  VAs and were not touched.
- `known_families_slots.csv`: 106 rows after the header, seven fields each, no duplicate
  `(class, slot_offset)`, classes `CCExceptionLog` 13, `CXR_EngineImpl` 58,
  `CXR_Model_FogVolume` 30, `CStr` 4, `CReferenceCount` 1.
- The worklist re-run now returns 32 entries instead of 39.

Files touched: `tools/function_names/known_symbols.csv`,
`tools/function_names/known_families_slots.csv`, and this report. No source file, generated
table, registry table, dump or `/tmp/sbengine` header was modified.

## What would settle the rest

The 23 CStr slots need one more anchor than the headers give: a 2004-era string declaration
list, or a call site that pins which slot a known operation uses (for example the
`operator=` at 0x002F1640 writing through one of them). The six-slot tail (+0x064..+0x088)
looks like the capture/format family, but size alone is not a declaration.

The nine-slot helper and the three five-slot tables can only be named from a 2004 header
that declares the classes: the tables give their shapes, allocation sizes (0x24 bytes for
the helper's inner object) and destructors, but nothing that says what they are for.
