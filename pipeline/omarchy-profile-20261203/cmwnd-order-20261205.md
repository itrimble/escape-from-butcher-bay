# CMWnd slot order from the bodies, 2026-12-05

The 2006 headers carry 164 virtual declarations for CMWnd; its own table would be 75 slots, six of
them from the base chain and two of those reused by `~CMWnd` and `OnPaint`. The 2004 image has 71.
The source-slot alignment assumed the declaration order could be walked onto the table from a
fixed prefix; this pass drops that assumption and matches the slots one at a time from what each
body reads, writes and calls.

The member layout does hold. With `M_RTM` defined, `CObj` carries no data members, so
`CReferenceCount`'s counter lands at +0x04 and every declared field after it lands where the 2004
bodies touch it: parent +0x10, style +0x50, `m_ID` +0xA8, the child TArray at +0x08. That is the
lever this pass uses. Declaration order is not.

| | |
|---|---|
| CMWnd table slots | 71 |
| labelled | 71 |
| high confidence | 62 |
| medium confidence | 9 |
| unresolved | 0 |
| of the medium rows, settled by order or elimination rather than a distinguishing body | 6 |

## The member-offset check

`MWindows.h` puts `CMWnd : CMWnd_View : CReferenceCount : CObj`. `CObj` declares `MRTC_DECLARE`,
`MRTC_VirtualCheck`, `~CObj` and `MRTC_ClassName`; `CReferenceCount` adds `MRTC_Delete`;
`CMWnd_View` adds `OnPaint`. That is the six-slot prefix, and it matches slots 0 to 5 by body.

The fields are laid out from the same chain. Under `M_RTM`, `CArrayData` loses `m_nAllocCount`, so
a `TArray` is a vtable pointer plus `m_pData`, and `m_pData` holds `m_Len` at +0x04 and `m_pList`
at +0x18. `CStr` is a `TPtr2`, two pointers, 8 bytes. Those two facts are what make the 2006 field
list fit the 2004 offsets exactly:

| offset | member | where the 2004 body proves it |
|---|---|---|
| +0x04 | `CReferenceCount::m_InterlockedValue` | the addref/delref word every `spCMWnd` temp touches |
| +0x08 | `m_lspWndChildren` | `AddChild` 0x00194150 inserts at +0x08 |
| +0x0C | `m_lspWndChildren.m_pData` | `GetNumItems` 0x00350180 returns `[[this+0xC]+4]`; `GetItem(int)` 0x00194680 indexes `[[this+0xC]+0x18]` |
| +0x10 | `m_pWndParent` | `GetParent` 0x00340360 returns it; `DoCreate` 0x00194850 stores arg 1 there |
| +0x14 | `m_pWndRoot` | `LockInput` 0x001940D0 recurses through it; `DoModal` 0x00197CB0 calls `[+0x14]->BringToTop(this)` |
| +0x18 | `m_pWndLockInput` | `LockInput` tests and stores it; `ProcessKey` 0x00193E90 loads it |
| +0x1C / +0x24 | `m_Script_Create` / `m_Script_Destroy` | `OnCreate` 0x00197290 and `OnDestroy` 0x00197380 test `.Len()` on them |
| +0x2C (+0x30 data) | `m_lspAccellerators` | `OnProcessScanKey` 0x00197730 walks it, scancode at element +0x08 |
| +0x34 / +0x3C (data +0x38 / +0x40) | `m_lspFonts` / `m_lFontNames` | `AddFont` 0x00196520 appends to both; `GetFont` 0x001965F0 reads names at stride 8 |
| +0x44 | `m_bAllowChildFocusWrap` | the evaluator writes `MEM8(this+0x44)` for `CHILDFOCUSWRAP` |
| +0x50 / +0x54 | `m_Style` / `m_Status` | `DoCreate` copies Param +0x10 and +0x14\|0x80 there; `SetStatus` 0x00196CB0 ORs into +0x54 |
| +0x58 / +0x5C | `m_bQuit` / `m_ExitCode` | `FetchInput` writes `MEM8(+0x58)=1` and `MEM32(+0x5C)=-2` in its no-input branch; `DoModal` clears both |
| +0x60 | `m_Pos` | `GetWidth` = [0x68]-[0x60], `GetHeight` = [0x6C]-[0x64], `GetPosition` copies 16 bytes |
| +0x70 / +0x78 | `m_Align0` / `m_Align1` | `DoCreate` copies Param +0x18 and +0x20 there |
| +0x80 | `m_AbsPos` | `GetCursorPos` 0x001966D0 subtracts +0x80/+0x84; `GetAbsOrigo` 0x00196830 reads the parent's |
| +0x90 | `m_RestorePos` | `Maximize` 0x00196C50 swaps it with `m_Pos` |
| +0xA0 | `m_GrabPos` | `OnPress` 0x00197610 subtracts it from the cursor for the drag delta |
| +0xA8 | `m_ID` | `DoCreate` assigns arg 3; `GetItem(CStr)` and `FindItem(CStr)` compare it |
| +0xB0 | `m_Group` | evaluator `GROUP` |
| +0xB8 | `m_aButtonDescriptions[4]` | evaluator `BUTTONDESC0` assigns through `this+0xB8`, and `BUTTONDESC1..3` follow at 8-byte stride |
| +0xD8 / +0xD9 / +0xDA | `m_Interactive` / `m_BlocksLoadingScreen` / `m_AllowsAttractMode` | evaluator writes one byte each for `INTERACTIVE`, `BLOCKSLOADINGSCREEN`, `ATTRACT` |
| +0xDC | `m_spView` | `SetView` 0x00196CE0 does a `TPtr` refcount swap into +0xDC |
| +0xE0 | `m_pfnBusyCallback` | `SetBusyCallBack` 0x00196D60 stores its argument there |
| +0xE4 | `m_SuperFocusWindow` | `ProcessKey` tests it and forwards the key to its slot +0x1C |
| +0xE8..+0x108 | the nine `m_Col_*` | `OnPaintFocus` 0x00197540 reads +0xE8 (alpha) and +0xEC (highlight); the evaluator writes all nine |

Object size is 0x10C. `CMWnd_Param` is unchanged too: `m_Pos` at +0, style +0x10, status +0x14,
align +0x18 and +0x20, which is exactly what `DoCreate` reads from its argument.

Two places where 2004 is *not* 2006:

- **The boolean block is shorter.** 2006 has six bytes of flags at +0xD8..+0xDD and then
  `m_lOutsideButtons`, putting `m_spView` at +0xE8. The 2004 build has three flags at
  +0xD8..+0xDA, one byte nothing writes, then `m_spView` at +0xDC. `SHOWMOUSE` and
  `OUTSIDEBUTTON` do not appear in the evaluator's 56-string table, and neither does any other
  key that would set the other three flags, so `m_bShowMouse`, `m_UGLYDEMOHACK`,
  `m_bMouseOverWindow` and `m_lOutsideButtons` are absent from this build.
- **The evaluator is one method, not four.** See below.

## The 71 slots

`known_cmwnd_slots.csv` is the machine-readable form; the evidence column there is the full
sentence. This is the same table with the first clause of each.

| slot | method | conf | evidence |
|---|---|---|---|
| `+0x000` | MRTC_GetRuntimeClass | high | returns the CMWnd registry descriptor 0x005462DC and nothing else; MRTC_DECLARE at CObj (Mrtc.h:1828) is the... |
| `+0x004` | MRTC_VirtualCheck | high | writes dword 0 to address 0 and returns, the body CObj::MRTC_VirtualCheck declares inline |
| `+0x008` | ~CMWnd | high | deleting destructor: calls 0x00196090 on this, then frees the block through 0x00307C80 when bit 0 of the caller's... |
| `+0x00C` | MRTC_ClassName | high | calls slot 0 for the descriptor and returns its name field |
| `+0x010` | MRTC_Delete | high | calls slot 0, then slot 8 with argument 1, null guarded; the one virtual CReferenceCount adds to CObj's four |
| `+0x014` | OnPaint | high | empty 3-argument body (ret 12); CMWnd::OnPaint `{}` overrides CMWnd_View::OnPaint (MWindows.h:162), so this slot... |
| `+0x018` | FetchInput | high | resolves SYSTEM (0x4F0230) through 0x557AA4, loops the scan-key buffer at input+0x28 self-dispatching slot +0x1C,... |
| `+0x01C` | ProcessKey | high | reads m_SuperFocusWindow (+0xE4) and forwards the key to its slot +0x1C, then reads m_pWndLockInput (+0x18) and... |
| `+0x020` | ProcessCursor | medium | entry raises through the Error helper (0x002F3910 + 0x004252B0) before touching any field, which is... |
| `+0x024` | LockInput | high | inlines DoLockInput(this): recurses through m_pWndRoot (+0x14) when it is not this, else tests and stores... |
| `+0x028` | UnlockInput | high | calls DoUnlockInput (0x00194080) with this, which clears m_pWndLockInput when it equals the argument |
| `+0x02C` | AddChild | high | scans and inserts into the child TArray at this+0x08, then writes child->m_pWndParent (+0x10) and refreshes the... |
| `+0x030` | RemoveChild | high | scans the container at this+0x0C for the argument, calls slot +0x4C (FindItem) on m_pWndLockInput before dropping... |
| `+0x034` | RemoveAllChilds | high | loops while the child count is non-zero calling slot +0x30 on child 0 |
| `+0x038` | GetParent | high | returns [this+0x10], the field DoCreate stores its parent argument in; SetFocus (0x00194620) walks the tree with it |
| `+0x03C` | SetFocus | high | entry at 0x00194620, after the int3 padding inside 0x001945B0's decode: calls KillFocus (0x001945B0) on this, then... |
| `+0x040` | GetNumItems | high | returns [[this+0x0C]+4], the length of the child container, and nothing else |
| `+0x044` | GetItem(const CStr&) | high | walks the children comparing each child's m_ID (+0xA8) through 0x002EDD90 and returns the match; this is the by-ID... |
| `+0x048` | GetItem(const int32) | high | returns [[this+0x0C]+0x18][argument], an unchecked array index |
| `+0x04C` | FindItem(CMWnd*) | high | returns this when it equals the argument, otherwise recurses through the children calling their slot +0x4C |
| `+0x050` | FindItem(const CStr&) | high | compares this->m_ID (+0xA8) with the argument and returns this, otherwise recurses through the children |
| `+0x054` | DoCreate | high | copies CMWnd_Param +0x10, +0x14 with 0x80 set, +0x18 and +0x20 into +0x50 style, +0x54 status, +0x70 and +0x78... |
| `+0x058` | DoDestroy | high | clears status bit 0x80, walks the children clearing their +0x10 parent and +0x14 root, copying m_Pos to m_AbsPos... |
| `+0x05C` | EvaluateKeyOrdered | medium | one merged 2004 evaluator: the 56 string constants are both EvaluateKeyOrdered's ordering keys (POS, SIZE, RGN,... |
| `+0x060` | CreateChildren(CRegistry*) | high | its argument is a CRegistry, not a CMWnd: GetNumChildren (+0x38), GetChild (+0x44), GetThisName (+0x158) compared... |
| `+0x064` | CreateChildren(CKeyContainerNode*) | high | no WINDOW test; GetKeys 0x002F5ED0, GetKeyIndex("CLASSNAME"), GetKeyValue, "CMWnd_" concat, then... |
| `+0x068` | Create | high | raises Error when m_Status (+0x54) has the 0x80 CREATED bit, then calls slots +0xC8, +0xCC, +0x54 and +0xDC in... |
| `+0x06C` | AddFont | high | returns early on a null font, else appends to m_lspFonts (+0x34, data +0x38) and m_lFontNames (+0x3C, data +0x40) |
| `+0x070` | GetFont | high | scans m_lFontNames (+0x40, stride 8) comparing each name with 0x002EDC80, returns m_lspFonts[i] (+0x38), and when... |
| `+0x074` | GetFrontEndInfo | medium | returns 0 (xor eax,eax; ret), matching the inline `return NULL`; the body is shared with +0x78, so only the... |
| `+0x078` | GetClientInfo | medium | same shared 0x000435D0 body as +0x74; identified by position alone. The 2004 subclasses override the pair... |
| `+0x07C` | GetCursorPos | high | returns CPnt(msg+8, msg+0x0C) - (m_AbsPos.p0 at +0x80/+0x84); 2 arguments because the CPnt result is returned... |
| `+0x080` | CursorInRect | high | calls slot +0x7C for the cursor point and compares it with the rect argument's four edges |
| `+0x084` | CursorInWnd | high | builds a CRct from m_Pos (+0x60..+0x6C) and passes the message to slot +0x80 CursorInRect |
| `+0x088` | PntInWnd | high | builds a CRct from m_Pos (+0x60..+0x6C) and tests the point argument against its edges |
| `+0x08C` | GetAbsOrigo | high | returns the parent's +0x80/+0x84 (m_AbsPos.p0) or (0,0) when m_pWndParent (+0x10) is null |
| `+0x090` | SetPosition(int,int,int,int) | high | normalises the four edge arguments with two cmov pairs and calls slot +0x98 with the rect it built |
| `+0x094` | SetPosition(const CPnt&) | high | calls slot +0xA8 (GetHeight) and +0xA4 (GetWidth) and passes point+size to SetPosition |
| `+0x098` | SetPosition(const CRct&) | high | 536-byte body: reads m_Status (+0x54) and the align pair (+0x70/+0x78), writes m_AbsPos and m_RestorePos... |
| `+0x09C` | GetPosition | high | copies the 16 bytes at this+0x60 (m_Pos) into the caller's CRct |
| `+0x0A0` | GetCenterPosition | high | returns ((x0+x1)/2, (y0+y1)/2) of m_Pos at +0x60..+0x6C |
| `+0x0A4` | GetWidth | high | returns [this+0x68] - [this+0x60] |
| `+0x0A8` | GetHeight | high | returns [this+0x6C] - [this+0x64] |
| `+0x0AC` | SetWidth | high | keeps x0/y0/y1 and sets x1 = x0 + argument through m_Pos, then calls +0x98 |
| `+0x0B0` | SetHeight | high | keeps x0/y0/x1 and sets y1 = y0 + argument, then calls +0x98 |
| `+0x0B4` | Maximize | high | returns when m_pWndParent (+0x10) is null; otherwise toggles status bit 2 and swaps m_RestorePos (+0x90) with... |
| `+0x0B8` | Minimize | medium | empty body (0x003DAE40). The 2006 Minimize is only `if (!m_pWndParent) return;`, which would read +0x10, so the... |
| `+0x0BC` | SetStatus | high | ORs the flag into m_Status (+0x54) when the bool argument is set, otherwise clears it with AND-NOT |
| `+0x0C0` | SetView | high | TPtr refcount swap that stores the argument at m_spView +0xDC and releases the old view |
| `+0x0C4` | SetBusyCallBack | high | stores its only argument at +0xE0 (m_pfnBusyCallback) and returns |
| `+0x0C8` | PreEvalKeys | medium | empty body 0x00050610, shared with +0xCC; no CMWnd descendant overrides this slot in the image, which matches... |
| `+0x0CC` | PreCreate | high | same empty body in CMWnd, but 16 CMWnd descendants replace it in exactly the groups the 2006 header declares... |
| `+0x0D0` | OnSetAutoFocus | high | loops m_lspWndChildren (+0x08/+0x0C) and tail-calls a child's +0xD0 when its style has TABSTOP, else child 0, else... |
| `+0x0D4` | OnSetFocus | high | empty body 0x003DAE40; reached by SetFocus's tail jump |
| `+0x0D8` | OnChangeChildFocus | high | two int arguments: gets the child focus window (0x00193BC0), reads each child's m_Style/m_Status (+0x50/+0x54),... |
| `+0x0DC` | OnCreate | high | resolves SYSTEM.CONSOLE through 0x557AA4, checks the CConsole descriptor 0x545B48, and executes m_Script_Create... |
| `+0x0E0` | OnActivate | high | empty body 0x003DAE40 |
| `+0x0E4` | OnDestroy | high | OnCreate's twin with m_Script_Destroy (+0x24) |
| `+0x0E8` | OnParentDestroyed | high | empty body 0x003DAE40; DoDestroy (+0x58) calls exactly this slot on every child after clearing its parent and root... |
| `+0x0EC` | OnMove | medium | empty body 0x003DAE40 shared with its neighbours; identified by elimination: +0xD0, +0xD4, +0xD8, +0xDC, +0xE0,... |
| `+0x0F0` | OnParentMove | high | re-applies SetPosition(m_Pos) when m_Status has the MAXIMIZED or ALIGNMASK bits, then tail-calls UpdateAbsPos... |
| `+0x0F4` | OnPaintFocus | high | shifts m_Col_Alpha (+0xE8) into the top byte, adds m_Col_Highlight (+0xEC), then frames GetWidth()-1 x... |
| `+0x0F8` | OnPaintPreWorld | high | empty 3-argument body, the same VA as slot +0x14; after CMWnd's OnPaint override took the base slot, this is the... |
| `+0x0FC` | OnPressed | high | builds a WMSG_COMMAND message carrying m_ID (+0xA8) and the message's cursor buttons, and forwards it to the... |
| `+0x100` | OnPress | high | tests m_Style (+0x50) for WSTYLE_MOVABLE, subtracts m_GrabPos (+0xA0) from GetCursorPos (+0x7C) for the drag... |
| `+0x104` | OnProcessScanKey | high | walks m_lspAccellerators (+0x2C/+0x30) comparing pA->m_ScanCode (+0x08) with the message parameter, calls FindItem... |
| `+0x108` | OnMessage | high | the default handler: dispatches +0xD8, recurses into children through +0x108, toggles the input lock... |
| `+0x10C` | OnRefresh | medium | empty body 0x003DAE40; the first of the two empty notifications before OnExecuteString, matching the declared... |
| `+0x110` | OnBusy | medium | empty body 0x003DAE40; the second of that pair. Both bodies are identical, so this pair rests on declaration order... |
| `+0x114` | OnExecuteString | high | resolves SYSTEM.CONSOLE, verifies CConsole, executes the CStr argument (cdecl, 1 argument) inside an SEH try/catch... |
| `+0x118` | DoModal | high | calls m_pWndRoot (+0x14) BringToTop(this) at 0x00194430, clears m_ExitCode (+0x5C) and m_bQuit (+0x58), calls... |

`~CMWnd` and `OnPaint` between them account for two of the header's declarations that add no slot
(they replace the base entries at +0x008 and +0x014), and `SoundEvent` is the declaration that has
no slot at all in this build.

## Which declared positions can no longer be trusted

Counting from the six-slot prefix, slot = 5 + declared index for as long as nothing is lost or
reordered. That holds to declared 11 (`GetNumItems` at +0x040). After that the two tables relate
like this, which is arithmetic on the mapping above, not on the declaration:

| declared index | table slot | why |
|---|---|---|
| 0 | 0 | `MRTC_GetRuntimeClass` replaces `CObj`'s slot |
| 1-11 | d + 5 | prefix 6, nothing lost |
| 12-15 | 17-20 | `GetItem` and `FindItem` stored in the opposite order to the header |
| 18-20 | none | `EvaluateKey`, `EvaluateRegisty`, `EvaluateByKey` have no slot |
| 21 | 23 | the merged evaluator, three to the left |
| 22-23 | 25, 24 | the `CreateChildren` pair stored the opposite way round |
| 24 | 26 | `Create` |
| 25 | none | `~CMWnd` replaces base slot 2 |
| 26-59 | d + 1 | one to the left: three evaluates gone, `~CMWnd` added nothing |
| 60 | 5 | `OnPaint` replaces the `CMWnd_View` slot |
| 61-69 | d | back on the declared number |
| 70 | none | `SoundEvent` has no slot |
| 71 | 70 | `DoModal` |

The five places where a single offset is not what the header says:

1. **`GetItem` overloads swapped.** Declared 12 is `GetItem(int32)`, 13 is `GetItem(CStr)`; the
   table has the CStr body at +0x044 and the index body at +0x048. Positions 17 and 18 are
   reversed, and the bodies say which is which.
2. **`FindItem` overloads swapped.** Declared 14/15 are CStr then pointer; +0x04C compares
   pointers and +0x050 compares `m_ID`. Same kind of break, adjacent.
3. **Three `Evaluate*` declarations vanish.** Declared 18, 19 and 20 (`EvaluateKey`,
   `EvaluateRegisty`, `EvaluateByKey`) have no slot. The single evaluator at +0x05C is where
   declared 21 would sit, three to the left of its declared index; that is the shift that makes a
   straight walk land `CreateChildren` on `Create`.
4. **`CreateChildren` overloads swapped.** Declared 22 is the `CKeyContainerNode` overload and 23
   the `CRegistry` one; the table stores the registry body at +0x060 and the key-container body at
   +0x064. Each body names its own argument type, so the pair is not a guess.
5. **`SetPosition` overloads permuted.** Declared 35/36/37 are CRct, CPnt, int×4; the table has
   int×4 at +0x090, CPnt at +0x094 and CRct at +0x098 - a three-cycle, not a swap.

And one subtraction at the tail: `SoundEvent` (declared 70) has no slot, so `DoModal` (declared
71) sits at +0x118, the last of the 71.

Positions that survive untouched: the six-slot prefix, `FetchInput` through `GetNumItems`
(declared 1-11), and - after the two overrides and the three lost evaluators have cancelled out -
`OnPaintFocus` through `OnExecuteString`, where the offset is the declared number again.

## One more correction, to the previous correction

The earlier note says the caller `0x00195980` reads `+0x38` as a loop bound and passes the index
to `+0x44`, which cannot be a `GetParent`/`GetItem` pair, and concludes the order drifts "before
the ninth virtual". Half of that is right and half is a mis-read.

`0x00195980` is `CMWnd::CreateChildren(CRegistry*)`, and the receiver of those two calls is the
**registry**, not a window. It calls `GetThisName()` and compares it against `"WINDOW"`
(0x4F5E50), takes `Find("CLASSNAME")` (0x4FA040), builds `"CMWnd_"` (0x505A48) plus
`GetThisValue()`, creates the object through 0x002F18D0 and calls `Create(CRegistry*, CMWnd*)` at
0x00195DF0. On a `CRegistry`, `+0x38` is `GetNumChildren` and `+0x44` is `GetChild`, which is why
the count/index reading works there. It says nothing about CMWnd's `+0x38`.

`+0x38` is `GetParent`, and there is direct CMWnd-side evidence: `SetFocus` at 0x00194620 calls
`this->slot +0x38` in a `while (pFocus->GetParent())` loop, sets the focus bit on each result and
passes it to `BringToTop`. So the original anchor was sound, the correction was reading a
registry dispatch as a window dispatch, and the window family still needs its own ordering - for
the reasons in the section above, not for that one.

The practical fallout: the `find_child_by_class` role at `+0x60` and the
`gui_child_window_find_by_class` symbol were both wrong. `0x00195980` is
`cmwnd_create_children_registry`, and the row at that VA now says so. The same correction settles
`+0x38`: `gui_window_child_count` at `0x00340360` was named from the registry reading, and is now
`cmwnd_get_parent`.

## What is not settled

Nine slots are medium. Seven of them fall into three kinds; the other two, the merged evaluator
and `ProcessCursor`, are the paragraphs after that.

- **Order only, identical bodies.** `+0x074`/`+0x078` (`GetFrontEndInfo`/`GetClientInfo`) share
  one `return 0` body; `+0x10C`/`+0x110` (`OnRefresh`/`OnBusy`) share one empty body. Nothing in
  the image separates either pair, so a swap would be invisible. The descendant overrides hint at
  the order for the first pair - the CubeMenu family replaces `+0x74`, the Mission screens
  `+0x78` - but a hint is not proof. A caller that treats one of the results as a
  `CMWnd_FrontEndInfo` would settle it.
- **Elimination.** `+0x0EC` (`OnMove`) is the only declared notification left between the pinned
  `+0x0E8` and `+0x0F0`; `+0x0C8` (`PreEvalKeys`) is the one empty half of the Pre pair that no
  subclass overrides. Both would be settled by a subclass that overrides the slot with a body.
- **Body contradicts the declaration.** `+0x0B8` is empty in all 80 CMWnd-family tables and no
  window subclass replaces it, while the 2006 `Minimize` reads `m_pWndParent`. Either the 2004
  source was `{}` or the 2004 body was folded away; a 2004-era header, or a caller that expects
  `Minimize` to do something, would settle it. Position is the only reason it is labelled.

`+0x05C` is the merged evaluator: its 56 string constants cover `POS`/`SIZE`/`RGN`/`RGNABS`/
`STYLE`/`STATUS`/`ALIGN`/`VIEW`/`WINDOW` *and* `SCRIPT_*`/`ACCELLERATOR`/`ID`/`GROUP`/`COLOR_*`/
`INTERACTIVE`/`ATTRACT`/`BLOCKSLOADINGSCREEN`/`BUTTONDESC0-3`/`CHILDFOCUSWRAP`, so no single 2006
method implements it. It is filed under `EvaluateKeyOrdered` because that name is the closest and
its body is the larger half.

`+0x020` (`ProcessCursor`) is the one slot whose body proves only that the function raises: the
entry calls the Error helper and the disassembly then runs into dead bytes that write `this+0xC`,
which would destroy the child array. If the slot is ever called, a breakpoint on 0x003EB340 will
show it; the profile dumps do not contain it.

## Files

- New: `tools/function_names/cmwnd_slots.py`. Parses the CMWnd rows of `known_vtables.csv`, reads
  each body out of `src/recomp/gen`, and prints the fields, virtual calls, direct calls and string
  constants it finds (`--summary`); `--write` emits the CSV; `--write-symbols` appends the
  new names. Standard library only, reads the XBE for string constants, edits nothing.
- New: `tools/function_names/known_cmwnd_slots.csv`, 71 rows,
  `class,slot_offset,method,source_file,source_line,confidence,evidence`. `source_file` is
  relative to the source root, as in `known_source_slots.csv`; the base-class rows point at
  `P5/Shared/MCC/Mrtc.h`.
- Changed: `tools/function_names/known_symbols.csv`, 45 rows appended (75 to 120), seven fields
  each, no duplicate VAs or names. All 45 live at their own function start. Two existing rows were
  renamed in place because their bodies contradict the old names: `0x00340360`
  `gui_window_child_count` to `cmwnd_get_parent`, and `0x00195980`
  `gui_child_window_find_by_class` to `cmwnd_create_children_registry`.
- Not touched: `src/`, `src/recomp/gen/`, `known_vtables.csv`, `known_source_slots.csv`,
  `known_fields.csv`, `field_map.py` and the 2006 tree.
- `REPO_MAP.md` was already stale before this pass (it predates `source_slots.py`) and stays stale:
  the brief keeps it read-only. `python3 scripts/gen_repo_map.py --check` exits 1.

## Checks

```
python3 tools/function_names/cmwnd_slots.py --write
python3 tools/function_names/cmwnd_slots.py --write-symbols
python3 tools/function_names/name_from_profile.py \
  --control pipeline/omarchy-profile-20261203/dump.1.txt \
  --action pause=pipeline/omarchy-profile-20261203/dump.2.txt \
  --action move=pipeline/omarchy-profile-20261203/dump.3.txt \
  --action interact=pipeline/omarchy-profile-20261203/dump.4.txt \
  --action attack=pipeline/omarchy-profile-20261203/dump.5.txt \
  --json /tmp/efbb-cmwnd/symbols_diff.json --csv /tmp/efbb-cmwnd/symbols_diff.csv
```

`name_from_profile.py` over the five dumps still reports 548 pause, 442 move, 449 interact and
818 attack functions; the seeded counts rise to 41, 12, 9 and 36. One name was deliberately kept
out of `known_symbols.csv`: `0x00194620` (`SetFocus`) is a genuine second entry point inside
0x001945B0's linear decode, and seeding a mid-function VA makes the parser count a new function,
which would have moved the baseline to 549/442/449/819. It is recorded in the slot table instead.

`known_cmwnd_slots.csv` parses as 71 rows of exactly seven fields, offsets `+0x000` to `+0x118`
in steps of four, no duplicate `(class, slot_offset)`, confidence 62 high and 9 medium.
`known_symbols.csv` parses as 120 rows of seven fields with no duplicate VA or name.
