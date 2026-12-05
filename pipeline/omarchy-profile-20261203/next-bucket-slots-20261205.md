# Next five families' slots, 2026-12-05

Scope is the observed-unnamed set of the next five families: the entries that are both in the five
profile dumps and still without a row in `known_symbols.csv`.

```
python3 - <<'EOF'
import csv,sys; sys.path.insert(0,'tools/function_names'); import coverage
obs=coverage.load_dumps(); named=coverage.load_symbols()
for cls in ('CXR_SurfaceContext','CXTL_Device_Joystick','CDisplayContextXbox',
            'CWRes_AGAnimList','CXR_BlockNav_GridBuilder'):
    for r in csv.DictReader(open('tools/function_names/known_vtables.csv')):
        if r['class']==cls and r['function_va'].lower() in obs and r['function_va'].lower() not in named:
            print(cls, r['slot_offset'], r['function_va'])
EOF
```

That produced 23 entries: 6 surface, 5 joystick, 4 display, 4 anim-list, 4 grid-builder.
**16 are labelled, 6 are reported as rows past the table, and 1 is unresolved with a reason.**
Nothing was filled by copying: none of the 20 distinct target addresses sits at the same offset in
a labelled sibling, so every label below comes from reading the generated body against the
declaration (or, where the 2006 tree has no declaration, against the platform sibling).

| Class | Table end | Slots | Observed-unnamed | Labelled | Past the table | Unresolved |
|---|---|---|---|---|---|---|
| `CXR_SurfaceContext` | `+0x06C` | 28 | 6 | 6 | 0 | 0 |
| `CXTL_Device_Joystick` | `+0x040` | 17 | 5 | 5 | 0 | 0 |
| `CDisplayContextXbox` | `+0x0A4` | 42 | 4 | 3 | 0 | 1 |
| `CWRes_AGAnimList` | `+0x04C` | 20 | 4 | 2 | 2 | 0 |
| `CXR_BlockNav_GridBuilder` | `+0x060` | 25 | 4 | 0 | 4 | 0 |

## Table ends

Every end below was checked twice: the dword after the last slot is not a code pointer (surface and
display: ASCII in `.rdata`), or it is the slot 0 of an MRTC header / template table (joystick,
anim-list, grid-builder).

- `CXR_SurfaceContext` - table `0x00513A70` installed by `0x00030700` (`recomp_0002.c:10127`).
  Slots `+0x000..+0x06C` are code; `0x00513AE0` is ASCII. The next registry table is
  `0x00513B68` (`CXW_SurfaceSequence`). All 28 CSV rows are in table.
- `CXTL_Device_Joystick` - table `0x00516E58` installed by `0x0002EAD0`
  (`recomp_0002.c:3282`). It is **17 slots, `+0x000..+0x040`**, not 28: at `+0x044` (`0x00516E9C`)
  a second MRTC header begins, slot 0 `0x0002C370` returning the base descriptor `0x0053A210`,
  `MRTC_VirtualCheck` `0x00015560`, the same class destructor `0x003E6CC0`, `MRTC_ClassName`
  `0x002EC2A0`, `MRTC_Delete` `0x002EC2D0`, then a second `Destroy`/`Create` pair. The 11 CSV rows
  from `+0x044` to `+0x06C` belong to that second base, not to this class.
- `CDisplayContextXbox` - table `0x00510908` installed by `0x00242900`
  (`recomp_0032.c:20356`). 42 slots, `+0x000..+0x0A4`; `0x005109B0` is ASCII, the next registry
  table is `0x0051111C` (`CCExceptionLog`). All 42 CSV rows are in table.
- `CWRes_AGAnimList` - table `0x0050D9E8` installed by `0x001F73F0`
  (`recomp_0027.c:16754`). It is **20 slots, `+0x000..+0x04C`**. The four CSV rows `+0x050..+0x05C`
  are a `CArrayData` vtable at `0x0050DA38`: slot 0 `0x001F7380` allocates through `0x001F7450`,
  `+0x004` `0x001CAB60` frees through `0x00307C80`, `+0x008` `0x0038DF70` copies one 8-byte
  element, `+0x00C` `0x003695C0` returns `"Unknown type"` (`Mda.h:466`, `CArrayData::ClassName`).
  The next registry table is `0x0050DA48` (`CWRes_AnimGraph`).
- `CXR_BlockNav_GridBuilder` - table `0x00512048` installed by `0x00329810`
  (`recomp_0038.c:26391`). It is **25 slots, `+0x000..+0x060`**. At `+0x064` (`0x005120AC`) a
  second MRTC header begins (base descriptor `0x0053A210`), followed by three `CArrayData` vtables
  at `0x005120C0`, `0x005120D0` and `0x005120E0` (each `alloc, free 0x001CAB60, copy, "Unknown
  type"`); the next registry table is `0x005120F0` (`CXR_BlockNav_Grid`). This is the multiple
  inheritance `known_classes.csv` records, and the 17 rows `+0x064..+0x0A4` are not GridBuilder
  methods.

## CXR_SurfaceContext - 6 of 6

| Slot | VA | Label | Conf. |
|---|---|---|---|
| `+0x000` | 0x0002F0A0 | `MRTC_GetRuntimeClass` | high |
| `+0x054` | 0x00351700 | `GetSurface` | high |
| `+0x058` | 0x003517A0 | `GetSurfaceVersion` | high |
| `+0x05C` | 0x00351770 | `GetSurfaceVersion` | high |
| `+0x060` | 0x00351800 | `GetSurfaceKey` | high |
| `+0x064` | 0x003517C0 | `GetSurfaceKey` | high |

The class has no copied labels, but its accessor run is pinned end to end by the bodies and by the
argument sizes the compiler's `ret` encodes:

- `+0x054` is the checked id lookup: it bounds-checks against the `CArrayData` at this+0xC (`m_Len`
  logic via +4) and returns `m_pList[id]` (+0x18). It takes 4 bytes of arguments.
- `+0x058` takes 12 bytes, calls `+0x054`, then the surface's vtable `+0x1C`; `CXW_Surface::GetSurface(int, int)`
  is declared at `XRSurf.h:748`, so this is the `(int, int, int)` version overload.
- `+0x05C` takes 8 bytes and reads the engine's `+0xA4/+0xA8` before tail-calling `+0x058`; that is
  `GetSurfaceVersion(int, CXR_Engine*)` (`XRSurfaceContext.h:127`).
- `+0x060` takes 20 bytes (four dwords plus a double) and forwards to `+0x064`;
  `GetSurfaceKey(int, CXR_Engine*, CMTime, int)` is exactly that size.
- `+0x064` takes 24 bytes (five dwords plus a double), resolves the version through `+0x058` and
  then calls the surface's `+0x28` with the sequence, time and `this+0x18` (`m_TempKeyFrame`);
  that is `GetSurfaceKey(int, int, int, CMTime, int)` (`XRSurfaceContext.h:129`).

`+0x000` is the six-byte descriptor getter returning `0x00545E2C`, matching the table the
constructor installs.

## CXTL_Device_Joystick - 5 of 5

| Slot | VA | Label | Conf. |
|---|---|---|---|
| `+0x01C` | 0x003E7150 | `OnRefresh` | high |
| `+0x024` | 0x003E72E0 | `OnFeedback` | high |
| `+0x034` | 0x003E6FC0 | `OnButtonData` | high |
| `+0x038` | 0x003E7020 | `OnAxisData` | high |
| `+0x03C` | 0x003E7040 | `apply_axis_data` (descriptive) | medium |

The 2006 tree has no XTL device header - `WGameContextMain.cpp:9` contains only the commented
include of `Input/XBox_XTL/MInput_XTL.h` - so each name is the method the body re-implements from
the PS3 sibling, which is the only declaration of the same device interface (`MInput_PS3.h`).

- `OnRefresh` copies the polled pad block through `0x004E7C98`, dispatches four signed 16-bit axes
  to `+0x038` and button masks to `+0x034`, stores the raw state at this+0x64..+0x78, then calls
  `+0x03C`. `CPS3_Device_Joystick::OnRefresh` (`MInput_PS3.cpp:326`) is the same sequence.
- `OnFeedback` is the two-float motor setter: it scales through `0x518F88`, converts to the two
  16-bit values at this+0xBC/+0xBE and calls `0x004E7D0B` with the handle at this+0xC
  (`XInputSetState` shape). `CPS3_Device::OnFeedback(float, float)` is the only two-float device
  method.
- `OnButtonData` splits on `_Data >= 0x80`, builds the scancode as `((m_iDevice)+8)<<4 + button`
  and calls the input context's down path (`+0x2C`) or release path (`+0x30`), the same threshold
  split as `CPS3_Device_Joystick::OnButtonData` (`MInput_PS3.cpp:315`).
- `OnAxisData` stores the value at this+0x14+axis*4 and sets the byte at this+0xC4+axis. The
  no-argument `+0x040` loops axes 0..7 calling it with `0x8000`, which is `OnClearAxes`
  (`MInput_PS3.cpp:274`); that pins `+0x038` as the axis setter.
- `+0x03C` has no argument and is the deferred half: it walks four axis pairs, computes the vector
  length with `sqrt`, applies the deadzone constant `0x5190AC` and the power scale, and issues
  down/up key events through the context, clearing the this+0xC4/0xC5 flags. `OnRefresh` calls it
  last and `OnButtonData` calls it first. With no declaration to match, the slot keeps a descriptive
  name rather than a PS3 method name whose signature (three or four arguments) does not fit.

## CDisplayContextXbox - 3 of 4

| Slot | VA | Label | Conf. |
|---|---|---|---|
| `+0x024` | 0x00243F40 | `GetScreenSize` | medium |
| `+0x090` | 0x00243A30 | `GetFrameBuffer` | medium |
| `+0x098` | 0x00243A50 | `GetRenderContext` | medium |

The earlier pass left all four unresolved; three are now settled by evidence outside the bodies.

- `+0x024` is the only `CPnt` getter in the table: it writes this+0x4C and this+0x50 through the
  hidden return pointer. `0x00243A80` (`recomp_0032.c`, around the device setup) stores the created
  surface's width and height into exactly those two fields, so the pair is the current screen size.
  Because the table holds no second `CPnt` getter, the declared `GetMaxWindowSize` is not in this
  42-slot build, and `CDisplayContextPS3::GetScreenSize` likewise returns the current backbuffer
  width/height.
- `+0x090` returns `0x0055C474`. `0x0024B580` fills that object as a `CImage`: `m_AllocSize` +0xC,
  `m_Width` +0x10, `m_Height` +0x14, `m_Pixelsize` +0x1C, `m_Format` +0x20, `m_Memmodel` +0x28
  (`MImage.h:1163-1174`). The slot sits immediately before `ClearFrameBuffer` (+0x094), the
  `GetFrameBuffer` then `ClearFrameBuffer` order `MDisplayPS3.h:107-108` declares.
- `+0x098` returns `0x00559A48`. `0x003BF1F0` stores a 640x480 viewport record in that object's
  array at +0x1480, and boot code passes the object as the render target, so it is the display's
  `CRenderContext`. The shipped override takes no argument although the 2006 declaration takes
  `CRCLock*`.

**Unresolved**

- `+0x060 0x00243540` - 16 bytes: calls `0x00400A20` and `0x00241CD0`, then returns 0. The 2006
  declaration puts `PageFlip` before `Update` at this point, but the present path is the next slot:
  `+0x064 0x002435C0` calls the device routines `0x004B86A0`/`0x004B8760` with the D3D device at
  `0x4C5DAC` and the import at `0x4EE4B4`, which is what a flip does. That makes `+0x060` the other
  one, `Update`, but this is a negative identification and the earlier pass already refused it, so
  the slot keeps a reason rather than a name. A caller trace (the wait loop calls `Update`, the
  frame end calls `PageFlip`) would settle it.

## CWRes_AGAnimList - 2 of 4

| Slot | VA | Label | Conf. |
|---|---|---|---|
| `+0x01C` | 0x001E8700 | `GetName` | high |
| `+0x04C` | 0x001F84B0 | `GetAnimList` | high |

The two other observed entries are past the table (see `CArrayData` above), so they are reported,
not labelled:

- `+0x054 0x001CAB60` - the cdecl free helper used by many tables (frees its first argument through
  `0x00307C80`), the array's `Delete`.
- `+0x058 0x0038DF70` - copies one 8-byte element from argument 2 to argument 3, the array's `Copy`.

`+0x01C` is a CStr return: it copies this+8 through `0x002F1380` and returns the hidden destination
pointer. `CWResource::m_Name` is the CStr at +8, and the next slot `+0x020` returns the byte at
this+0x11 (`m_iRcClass`), fixing the pair as `GetName` then `GetClass`. `+0x04C` returns this+0x28,
the `TPtr<CXRAG_AnimList> m_spAnimList`; `IsLoaded` at `+0x024` tests the same member for null.

The earlier source-slot label at `+0x040` (`OnPrecache`) was used as an anchor and is untouched.

## CXR_BlockNav_GridBuilder - 0 of 4

All four observed entries are in the secondary base table or the `CArrayData` vtables that follow
the class's own 25 slots:

- `+0x07C 0x001CAB60` - free helper (`CArrayData::Delete`) in the first template vtable.
- `+0x080 0x0002B4B0` - copies one dword (`CArrayData::Copy` for a 4-byte element).
- `+0x08C 0x001CAB60` - the same free helper in the second template vtable.
- `+0x09C 0x001CAB60` - the same free helper in the third template vtable.

Labelling them would attribute template-array plumbing to `CXR_BlockNav_GridBuilder`, so the rows
keep no name and this is reported as an overrun of 17 rows (`+0x064..+0x0A4`), matching the
"multiple inheritance; declaration order not projectable" reason already in `known_classes.csv`.

## Verification

- Parser audit: `pause 548 / move 442 / interact 449 / attack 818` (`coverage.py --audit-parser`
  PASS).
- `python3 tools/function_names/coverage.py --audit-csv` PASS: `known_symbols.csv` 877 rows,
  7 fields, no duplicate VA. `known_families_slots.csv` 240 rows, 7 fields, no duplicate
  `(class, slot)`.
- `coverage.py --check` PASS (reconciliation OK).
- `/opt/homebrew/bin/python3.14 -m pytest tools/function_names/tests -q`: 19 passed.
- `known_symbols.csv` grew 861 -> 877 rows; `known_families_slots.csv` 224 -> 240 rows.
- No file under `src/`, `src/recomp/gen/`, `tools/function_names/known_vtables.csv`,
  `known_classes.csv`, the other slot tables or `/tmp/sbengine` was edited.
