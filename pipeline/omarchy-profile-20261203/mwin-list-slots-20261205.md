# The two CMWnd list subclasses, labelled from CMWnd's table, 2026-12-05

`CMWnd_CharacterList` and `CMWnd_L2ClientContainer` were the two largest unlabelled tables
in the CMWnd family after `CMWnd` itself, both listed in `class-status-20261205.csv` as "none
labelled". This pass projected the solved CMWnd table onto both, resolved every slot the
table really has, and named what runs in the dumps. It also turned up a table-length error
that changes the denominator for `CMWnd_L2ClientContainer`.

| | CMWnd_CharacterList | CMWnd_L2ClientContainer |
|---|---|---|
| rows in `known_vtables.csv` | 83 | 87 |
| slots the class really has | 83 | 79 |
| labelled now | 83 | 79 (79 of the 87 rows) |
| inherited unchanged from CMWnd | 64 | 59 |
| inherited unchanged from the intermediate class | 8 (List2) | 5 (Client) |
| the intermediate class's overrides, carried here | 5 | 9 |
| the class's own overrides | 5 (incl. descriptor and destructor) | 4 |
| new virtuals past the intermediate table | 1 | 2 |

The table is `tools/function_names/known_mwin_list_slots.csv` (162 rows, 7 columns). One
observed body is named in `known_symbols.csv`: `cmwnd_noop_stub` at 0x003DAE40.

## The L2ClientContainer table is 79 slots, not 87

`vtable_map.vtable_slots` reads entries until a dword is not code. Table 0x0050A2D0 is
followed immediately by two 4-slot tables, so the walk runs eight entries past the end and
stops at the null dword at 0x0050A42C. Three independent facts put the real boundary at
0x0050A40C, which is 79 slots from the start:

- The constructor at 0x001C59A0 allocates 0x138 bytes, stores 0x0050A2D0 at `[this]`, an
  empty `CStr` at +0x130 and zero at +0x134. The 2006 class adds one 8-byte `CStr
  m_ClassName` to `CMWnd_Client`, and 0x001C4780 (`Create`, four arguments) writes exactly
  +0x130, so the object is CMWnd_Client's 0x130 bytes plus 8.
- 0x001C5AA0 stores 0x0050A40C, 0x001C5640 (a destructor) stores 0x0050A41C and 0x001C5F40
  stores 0x0050A430 at `[this]`. Those are three table starts of other classes, not slots of
  this one; the four rows `known_vtables.csv` records at +0x13C, +0x140, +0x144 and +0x148
  are the first four entries of 0x0050A40C, and +0x14C..+0x158 are 0x0050A41C's
  `[CObj::MRTC_GetRuntimeClass, MRTC_VirtualCheck, destructor, MRTC_ClassName]`.
- The header declares 4 virtuals for the class (MWinCtrlMod.h:706-710) and `CMWnd_Client`
  declares 15 (MWindows.h:597-621): 71 + 6 new in Client + 2 new here = 79.

The same method applied to the neighbours agrees with the committed lengths, so only this
class is affected: `CMWnd_Client` ends at 0x00504EC8 with a null at 0x00504ECC (77 slots),
`CMWnd_List2` ends where 0x0050A8E8 starts (82), `CMWnd_CharacterList` ends at 0x0050B800
with a null at 0x0050B804 (83). The 79 labels cover every slot the class has; the eight
extra rows keep no label because no CMWnd_L2ClientContainer method sits there.

## What fixed the order

Neither subclass table can be projected from the 2006 declaration order alone, because the
intermediate classes (`CMWnd_Client` at 0x00504D98, `CMWnd_List2` at 0x0050A7A0) have no
committed slot table. The order was fixed by matching each tail slot's body to the
intermediate header, and every tail slot landed where its declaration says it should:

| List2 tail | VA | body |
|---|---|---|
| +0x11C `GetClientClass` | 0x001C4EA0 | returns the CStr "CMWnd_L2Client" |
| +0x120 `SetItemCount` | 0x001C4F40 | writes the count at +0x128 and resizes the array at +0x13C |
| +0x124 `SelectItem` | 0x001C5020 | bounds-checks against +0x128 and notifies through +0x13C |
| +0x128 `GetItemFocus` | 0x001C5150 | 44 lines, no arguments, returns the focus index |
| +0x12C `OnIncrementItemFocus` | 0x001C5180 | steps the focus and calls OnMakeVisible (+0x144) |
| +0x130 `OnDecrementItemFocus` | 0x001C51C0 | the twin of +0x12C, same +0x144 call |
| +0x134 `OnPaintList` | 0x001C5200 | frames the client rect, loops items calling +0x138 |
| +0x138 `OnPaintItem` | 0x001C5390 | TEXT font through +0x70, prints "Item %d" |
| +0x13C `OnTouchItem` | 0x001C54D0 | posts a message to the parent through +0x108 |
| +0x140 `OnAction` | 0x001C5540 | the same message path with the action argument |
| +0x144 `OnMakeVisible` | 0x001C55B0 | GetWidth (+0xA4) and GetItemFocus (+0x128) |

`CMWnd_Client`'s six tail slots resolve the same way and confirm the member layout: +0x120
and +0x124 are the two inline getters, `mov eax,[ecx+0x124]` and `mov eax,[ecx+0x128]`,
which puts m_pWndClient at +0x124 and m_pWndClipClient at +0x128. That is exactly the pair
`CMWnd_L2ClientContainer::SetContext` (0x001C47C0) reads before tail-jumping the client's
+0x11C, and the pair `Create` (0x001C4780) leaves untouched while it writes m_ClassName at
+0x130.

The strongest single check on the L2ClientContainer tail is `CMWnd_List2::DoCreate`
(0x001C48E0). Its body takes the class name from `this` +0x11C (List2's own
`GetClientClass`), allocates 0x138 bytes, runs the `CMWnd_Client` constructor 0x001996A0 and
then stores 0x0050A2D0 at `[object]`, pulls the constant "LISTCLIENT" (0x50B218) into the
container's +0x134, then calls the container's +0x138 with `this`, then `this` +0x2C. That is
the 2006 source's creation sequence (`CreateClient`,
`Create(NULL, param, "LISTCLIENT", GetClientClass())`, `SetContext(this)`, `AddChild`), so
+0x134 and +0x138 are pinned by a caller as well as by their own bodies; +0x11C is pinned by
position on `CMWnd_Client` and by that base body.

## Strongest overrides

1. `CMWnd_CharacterList::OnPaintItem` (+0x138, 0x001C6730). 208 lines; takes the entry from
   `m_lChars` (+0x144), gets the TEXT font through +0x70 and the focus through +0x128.
   List2's painter at the same slot (0x001C5390) prints "Item %d" and never reads +0x144,
   so the two bodies cannot be the same method.
2. `CMWnd_CharacterList::SetItemCount` (+0x120, 0x001C6670). Resizes `m_lChars` (+0x144)
   through 0x001C70B0/0x002F4CA0 and then calls List2's own SetItemCount (0x001C4F40) - the
   code says "resize my array, then do what the base does", which is the whole 2006 body.
3. `CMWnd_L2ClientContainer::PreCreate` (+0x0CC, 0x001C4770). Three instructions:
   `[param+0x10] |= 0x200`, i.e. `WSTYLE_CLIENT_SCROLLY` on the style word. The CMWnd slot at
   the same offset points at the shared empty 0x00050610, so the differing VA is the override
   and the constant is the declaration's.
4. `CMWnd_L2ClientContainer::CreateClient` (+0x11C, 0x001C47E0). Reads `m_ClassName` (+0x130),
   asks the SYSTEM singleton (0x557AA4) for an object of that class and returns it as an
   `spCMWnd`; the base it replaces (0x00199130) allocates a plain 0x10C-byte CMWnd instead.
5. `CMWnd_CharacterList::OnTouchItem` (+0x13C, 0x001C6860). Builds a type-7 message for the
   item and sends it to the parent through +0x108. The 2006 header re-declares it without
   `virtual`, which still overrides List2's slot, so this row rests on the body and on
   `SelectItem` (0x001C5020) calling +0x13C to notify.

## The observed worklist

Ten slot rows of `CMWnd_L2ClientContainer` and six of `CMWnd_CharacterList` point at VAs the
five dumps saw and `known_symbols.csv` did not name. They collapse to five and two distinct
addresses, and only one of them is a body either class owns:

| VA | slots | what it is | outcome |
|---|---|---|---|
| 0x003DAE40 | L2C +0xB8/+0xD4/+0xE0/+0xE8/+0x10C/+0x110, CL +0xB8/+0xD4/+0xE0/+0xE8/+0x110 | bare `ret`, six CMWnd notification slots | named `cmwnd_noop_stub` |
| 0x00194620 | L2C +0x03C, CL +0x03C | `CMWnd::SetFocus` | left unnamed |
| 0x001C6470 | L2C +0x13C | first entry of table 0x0050A40C | left unnamed |
| 0x001CAB60 | L2C +0x140 | null-checked free through 0x00307C80, second entry of 0x0050A40C | left unnamed |
| 0x0038DF50 | L2C +0x144 | copies six bytes from one argument to the other, third entry of 0x0050A40C | left unnamed |

0x00194620 is a real second entry point inside 0x001945B0's decode. `cmwnd_slots.py` records
why it stays out of `known_symbols.csv`: the profile parser treats a seeded mid-function VA
as a new function and would move the five-dump baseline from 548/442/449/818 to
549/442/449/819. The other three are the over-read rows - they are virtuals of the class at
0x0050A40C, not of `CMWnd_L2ClientContainer`, and naming them with this class's prefix would
assert a method the class does not have. Their bodies are a six-byte copy, a checked free and
an array resize, which is the shape of an array class over a six-byte element; nothing in the
2006 tree declares that class, so they keep no name rather than a guessed one.

## Still open

- The eight rows `known_vtables.csv` records at +0x13C..+0x158 of
  `CMWnd_L2ClientContainer` have no label and cannot get one from this class. Fixing the
  reader (`vtable_map.vtable_slots`, stop at a known table start) and regenerating the CSV
  would drop them; both are outside this pass, which was not allowed to touch
  `known_vtables.csv`.
- `coverage.py` counts labelled slots through a fixed `SLOT_TABLES` tuple that does not list
  `known_mwin_list_slots.csv`, so the class-status audit still reports
  `CMWnd_L2ClientContainer` as "28 override(s) against CMWnd, none labelled" and
  `CMWnd_CharacterList` as "19 override(s)". Adding the path to that tuple is a one-line
  change this pass was not allowed to make either.
- `CMWnd_List2` (82 slots) and `CMWnd_Client` (77 slots) now have every slot identified in
  this table's evidence, but neither has a committed table of its own; their labels exist
  only as the "inherited" rows of the two subclasses.

## Verification

- `python3 tools/function_names/coverage.py --audit-parser` prints
  `548 / 442 / 449 / 818` and PASS.
- `python3 tools/function_names/coverage.py --audit-csv` passes; `known_symbols.csv` is 726
  rows, 7 fields, no duplicate VA.
- `known_mwin_list_slots.csv`: 162 rows, 7 fields, no duplicate (class, slot_offset), 162
  `high` confidence, every row's VA checked against `known_vtables.csv`.
