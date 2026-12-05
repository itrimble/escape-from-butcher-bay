# CMWnd_CubeMenu_Fork and CSystemWin32 slots, 2026-12-05

Sixteen slots, eight per class, every one of them observed in the profile dumps and none of them
labelled. Fifteen now have a name in both registries; the sixteenth, `CMWnd::SetFocus` at
`CMWnd_CubeMenu_Fork +0x03C`, has a slot label but no symbol, for a parser reason explained at the
end. Nothing in either class was named from position alone: each name is either a copy of an
identical VA in a labelled base table, or the 2006 method whose body the shipped code reproduces.

Both classes were solvable because the fork inherits the fully labelled CMWnd table, and because
the system class has a declaration in the tree after all - `CSystemWin32` at
`P5/Shared/MOS/MSystem/MSystem_Win32.cpp:143`, on top of `CSystemCore` (`MSystem_Core.h:17`) and
`CSystem` (`MSystem.h:121`). `known_classes.csv` records CSystemWin32 as "no class definition in
the 2006 reference source", which is wrong for the tree and right for the tool: `source_slots.py`
indexes only `.h`, `.hpp` and `.inl` files (source_slots.py:152-153), so a class declared in a
`.cpp` never reaches the class table. The row is left alone here; it is a follow-up for the class
audit, not a row this pass may rewrite.

## CMWnd_CubeMenu_Fork - 8 of 8

Table `0x00506E88`, 78 slots, installed by `0x001B9130`. Slot 0 returns descriptor `0x00546520`
(CMWnd_CubeMenu_Fork). Seven of the eight are the base method with the fork's own body or the base's
own body; one is a straight copy.

| slot | VA | name | conf | how | body in one line |
|---|---|---|---|---|---|
| `+0x000` | 0x001B54F0 | `MRTC_GetRuntimeClass` | high | body | `mov eax,0x546520; ret`, the fork's descriptor |
| `+0x008` | 0x001B97A0 | `~CMWnd_CubeMenu_Fork` | high | body | deleting destructor through the `0x001BBC20` thunk, free via `0x00307C80` |
| `+0x03C` | 0x00194620 | `SetFocus` | high | copy | identical VA to CMWnd `+0x03C`; KillFocus, parent walk, OnSetFocus |
| `+0x074` | 0x001B36B0 | `GetFrontEndInfo` | high | body | `lea eax,[ecx+0x10EC]; ret` |
| `+0x0DC` | 0x001BE680 | `OnCreate` | high | body | GetItem("Button") loop into `m_lButtons`, then CMWnd::OnCreate |
| `+0x108` | 0x001B4730 | `OnMessage` | high | body | map-data answer, key filter, +0x130/+0x134, else CMWnd::OnMessage |
| `+0x11C` | 0x001B35C0 | `GetNumListItems` | high | body | `or eax,-1; ret 4` |
| `+0x128` | 0x001BE3F0 | `Layout_Clear` | high | body | cell-rect clamp and a rewrite of the 20x20 map |

### Inherited versus overridden

The fork's table differs from `CMWnd_CubeMenu`'s table `0x005070E8` (installed by `0x001B4580`)
at exactly three offsets: `+0x000` (its own descriptor), `+0x008` (its own deleting destructor) and
`+0x05C` (its own `EvaluateKeyOrdered` copy, `0x001B5500`, where CubeMenu has `0x001B4870`).
Everything else in the fork's table is the CubeMenu table byte for byte, which is what makes the
per-slot question answerable:

- **Copy.** `+0x03C` is `0x00194620`, the same VA that fills `+0x03C` of the CMWnd table
  `0x005047E8` and of every other `CMWnd_Cube*` table. The fork inherits CMWnd::SetFocus and
  declares no override, so the CMWnd row's label (`known_cmwnd_slots.csv +0x03C`, `MWindows.h:387`)
  is the label. The body agrees: KillFocus (`0x001945B0`), then the parent walk through slot `+0x38`
  setting `m_Status` (`+0x54`) `|= 1` and calling BringToTop (`0x00194430`), then a tail call to
  `+0xD4` OnSetFocus.
- **Overrides reached from CMWnd.** `+0x074`, `+0x0DC` and `+0x108` are not CMWnd's own bodies
  (`0x000435D0`, `0x00197290`, `0x00197860`) but the CubeLayout/CubeMenu implementations the fork
  inherits: GetFrontEndInfo returns the CubeMenu member, OnCreate is CubeLayout's button harvest,
  and OnMessage is CubeMenu's key handler that falls back to CMWnd::OnMessage.
- **Overrides of the fork itself.** `+0x000` returns `0x00546520`, a descriptor no other table in
  the binary returns, and `+0x008` is a different address from CMWnd_CubeMenu's own `+0x008`
  (`0x001B4670`) because the fork's implicit destructor calls the base teardown through a thunk.
  Those two are the only slots in this eight that exist because the fork exists.

### The appended-virtual ladder

The fork's 78 slots are CMWnd's 71 plus seven, and the seven sit at `+0x11C..+0x134`. Their arity
ladder matches the 2006 declarations of the two intermediate classes without a gap, which is what
fixes `+0x11C` and `+0x128`:

| slot | VA | arity (`ret`) | declaration |
|---|---|---|---|
| `+0x11C` | 0x001B35C0 | 4 | `GetNumListItems(bool) { return -1; }`, `MWinCtrlMod.h:199` |
| `+0x120` | 0x000FA2B0 | 12 | `GetListItem(int32, CStr&, bool) { return false; }`, `MWinCtrlMod.h:200` |
| `+0x124` | 0x00050610 | 4 | `AfterItemRender(int32) {}`, `MWinCtrlMod.h:201` |
| `+0x128` | 0x001BE3F0 | 20 | `Layout_Clear(CRct, int32)`, `MWinCtrlMod.h:221` |
| `+0x12C` | 0x001B4FA0 | 16 | `SetDynamicLocalKey(CStr, CStr)`, `WFrontEndMod_Menus.h:121` |
| `+0x130` | 0x000CA180 | 4 | `OnButtonPress(CMWnd*) { return false; }`, `WFrontEndMod_Menus.h:128` |
| `+0x134` | 0x000F8570 | 8 | `OnOtherButtonPress(CMWnd*, int32) { return false; }`, `WFrontEndMod_Menus.h:129` |

`CMWnd_CubeLayout`'s table `0x0050A670` carries the first four past the CMWnd slots and
`CMWnd_CubeMenu`'s carries all seven, so the split between the two classes is read off the tables
as well as off the headers. Two independent checks: `0x001BE790` (CubeLayout::ProcessKey) calls
slot `+0x11C` with the `false` argument the source passes to `GetNumListItems`, and the CubeMenu
`OnMessage` body calls `+0x130` and `+0x134` exactly where the source calls OnButtonPress and
OnOtherButtonPress.

`+0x11C` is a folded stub: the same six bytes `or eax,-1; ret 4` also fill `+0x024` of the seven
`CTextureContainer_*` tables. The name describes the declared CubeLayout virtual, which is where
the body comes from; the fold is recorded rather than hidden.

`+0x008` is folded the same way, across eleven sibling `CMWnd_CubeMenu_*` classes that also add no
members, so the symbol reads `cmwnd_cube_menu_family_deleting_destructor` and the slot row keeps
the class the table belongs to, `~CMWnd_CubeMenu_Fork`.

`+0x128` is the clearest body of the eight: five stack dwords (`CRct` by value plus the flags int),
`ret 20`; the corners are divided by the constants at `0x519040` and `0x51903C` (1/(640/20) and
1/(480/20)), each index is clamped to 0..20, and the loop rewrites consecutive 6-byte `CCellInfo`
entries of `m_aMap` from `this+0x114` with the mode byte, `CCellInfo::Empty()` (`0x004145F5`) and
the flags. `MWinCtrlMod.cpp:1308-1330` is the same function with the same divisors and clamps.
The same bodies also fix the class layout: `m_lButtons` at `+0x10CC` (OnCreate appends there),
`m_FrontEndInfo` at `+0x10EC` (GetFrontEndInfo returns it), and `m_aMap` at `+0x114` between
`m_lLookup` and the 20x20 depth array.

## CSystemWin32 - 8 of 8

Table `0x00516FE0`, 59 slots, installed by `0x0002EB20`. Slot 0 returns descriptor `0x00545AF8`.
All eight are bodies: there is no labelled system table in the tree or in the slot registries to
copy from.

| slot | VA | name | conf | body in one line |
|---|---|---|---|---|
| `+0x000` | 0x0002E760 | `MRTC_GetRuntimeClass` | high | `mov eax,0x545AF8; ret` |
| `+0x04C` | 0x003C4930 | `IsRendering` | high | `mov al,[ecx+0x48]; ret` |
| `+0x050` | 0x003E9700 | `Render` | high | render guards, m_bIsRendering = 1, m_spApp->OnRender |
| `+0x054` | 0x003E9820 | `Refresh` | high | CSystemCore::Refresh then the recursion counter |
| `+0x064` | 0x003C7080 | `GetRegistry` | high | `[this+0x2C]` or the Error path |
| `+0x068` | 0x003C70B0 | `GetEnvironment` | high | Find("ENV") through registry +0x9C |
| `+0x06C` | 0x003C7170 | `GetOptions` | high | Find("OPT"), CreateDir("OPT"), MakeThreadSafe |
| `+0x088` | 0x003C7E70 | `GetCaption` | high | writes the empty CStr and returns |

### Render, Refresh and IsRendering

`+0x04C` reads the byte at `+0x48`; `+0x050` sets that byte to 1 before drawing and back to 0
after, and `+0x084` clears it, so the field is `m_bIsRendering` and the getter is
`CSystemCore::IsRendering` (`MSystem_Core.h:91`). `+0x050` is `CSystemWin32::Render`
(`MSystem_Win32.cpp:677-744`) guard for guard: the IsRendering test arrives as a call through its
own `+0x4C`, then `m_spApp` (`+0x54`), the `m_spDisplay` substitution (`+0x34`) when the argument
is null or the current display, the `SpawnWindow` call through `+0x7C` when `m_iMainWindow`
(`+0x30`) is negative, the `GetMode` (`+0x2C`) and `IsValid` (`+0x90`) rejections, and the
`m_spApp->OnRender` tail.

`+0x054` calls `0x003C6F90`, which is `CSystemCore::Refresh` (`MSystem_Core.cpp:1015-1042`): return
when `m_RefreshRecursion` (`+0x44`) is set, increment it, call `OnRefresh(0)` on every entry of
`m_lpSubSystems` (`+0x78`, count at +4, array at +0x18), decrement. The tail then repeats the guard
and stores a constant 0 - the source's `++` and `--` around an empty try block, which the compiler
folded. That is `CSystemWin32::Refresh` (`MSystem_Win32.cpp:747-773`) with nothing removed.

### The registry getters

`+0x064`, `+0x068` and `+0x06C` are consecutive in the table and consecutive in both declarations
(`MSystem.h:169-171`, `MSystem_Core.h:99-101`), and the bodies carry the string constants that
settle them: `0x515AF8` is `ENV`, `0x51590C` is `OPT`. `+0x06C` is gated on a bool argument
(`ret 4`), calls `CreateDir` through registry `+0xA0` only when that argument is set, and finishes
with `MakeThreadSafe` (`0x0002B010`) - `CSystemCore::GetOptions(bool _create)`
(`MSystem_Core.cpp:1092-1108`). `+0x068` is `GetEnvironment` (`MSystem_Core.cpp:1083-1090`), whose
`Find("ENV")` is the only child lookup in the class that has no creation branch.

### +0x088: GetCaption, not GetUserFolder

`0x003C7E70` writes the empty string at `0x004EFBAB` into the caller's CStr buffer and reads
neither `this` nor its arguments. Two tree methods return exactly that: `CSystemCore::GetCaption`
(`MSystem_Core.cpp:1438-1442`) and `GetUserFolder` (inline at `MSystem_Core.h:69`, and the Win32
override falls through to `return ""` on Xbox). The next slot decides it: `+0x08C` is
`0x001B3540`, which destroys its by-value CStr argument and does nothing else - an empty
`void f(CStr)` body, which is `CSystemCore::SetCaption` (`MSystem_Core.cpp:1444-1447`) and nothing
else in the class. GetCaption and SetCaption are declared as a pair (`MSystem_Core.h:118-119`);
GetUserFolder is declared beside `TranslateSavePath`, which does work in this build, and the table
holds only one empty-CStr slot. If the pair reading is wrong the name is GetUserFolder's; that is
the one assumption in the sixteen, and it is stated here rather than buried.

The neighbourhood also brackets the display-context surface without naming it: `+0x070` and
`+0x074` both work on the options file (`T:\Options.key`), `+0x078..+0x080` are the three
one-argument display-context slots, and `+0x084` is `DC_InitFromEnvironment`, whose Xbox branch
builds the string `Xbox`, finds it with `DC_Find`, writes `VID_RENDER` and clears `m_bIsRendering`
(`MSystem_Core.cpp:1418-1436`). No slot in this table reads `VID_MODE`, so this build's
`CSystemCore` has no `DC_InitVidModeFromEnvironment` virtual: the 2006 file is a later revision
than the shipped class, and the table order follows that older revision, not the header.

## The one label without a symbol

`0x00194620` is a real vtable target - it appears in the pause and attack dumps and is reached
through `CMWnd +0x03C` - but the translator folded it into `0x001945B0`'s decode, which is why its
body lives in `src/recomp_ui.c:8` and not in `src/recomp/gen/`. `name_from_profile.py` treats a
known symbol inside a generated function's range as a separate entry
(`name_from_profile.py:113-117`), so naming it moves the five-dump baseline from
548 / 442 / 449 / 818 to 549 / 442 / 449 / 819. The slot row in `known_families_slots.csv` carries
the name (`SetFocus`, copied from the CMWnd row, high); the symbol table keeps the VA unseeded, and
`dispositions-20261205.csv` records why.

## What this pass leaves alone

- **The fork's other 70 slots.** Most are CMWnd methods inherited with the same VA as the base row,
  which the ranking counts per class even though the label is the base's. They need a rule for
  inherited rows (the `CMWnd_CharacterList`/`CMWnd_L2ClientContainer` passes already wrote
  "inherits the base method" rows for `+0x03C`), not another body reading.
- **The fork's EvaluateKey and EvaluateRegisty.** `WFrontEndMod_Menus.h:406-407` declares both as
  overrides of `CMWnd_CubeLayout`, but this 78-slot table has no slot for either: the append list
  stops at `SetDynamicLocalKey`, `OnButtonPress` and `OnOtherButtonPress`. The shipped class
  predates that header, so those two methods are not virtuals in this build and no slot may claim
  them. `CMWnd_CubeMenu_Fork::EvaluateKey` is an empty body in the 2006 tree and nothing in the
  table is an empty 16-byte-argument function, which agrees.
- **CSystemWin32's other 51 slots.** They are the rest of the `CSystem` surface - Create, Destroy,
  CreateSystems, OnMessage, ReadOptions, WriteOptions, the DC_* group, the Parser_* group,
  GetContentContext - and the bodies are recognisable (the `SYSTEM.TEXTURECONTEXT` string marks
  `CreateTextureContext`, `MXR.dll` marks `CreateXR`, the `OpenGL DisplayContext` literals mark
  `DC_InitList`). They are outside this pass's eight and the table order does not follow either
  header, so a full pass has to read every body rather than project the declaration.

## Files and verification

- `tools/function_names/known_families_slots.csv` - 16 new rows, 159 -> 175.
- `tools/function_names/known_symbols.csv` - 15 new rows, 811 -> 826, no duplicate VAs, every VA a
  function start (or, for 0x00194620, deliberately absent).
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - 15 VAs moved from rejected to
  named; 0x00194620 stays rejected with the reason above.
- `pipeline/omarchy-profile-20261203/fork-system-slots-20261205.md` - this report.

`python3 tools/function_names/coverage.py --audit-parser` still prints 548 / 442 / 449 / 818, PASS.
`python3 -m unittest discover -s tools/function_names/tests` runs 19 tests, OK. The
`--audit-disposition`, `--audit-csv` and `--audit-classes` checks pass, and the summary moves from
528 named / 2618 labelled slots to 543 named / 2634 labelled slots.
