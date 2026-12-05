# Context-family slots, 2026-12-05

Second pass over the four context families that follow the window work: `CSoundContext_Xbox`,
`CTextureContext`, `CDisplayContextXbox` and `CInputContext_XTL`. Scope is the observed-unnamed
set only, i.e. entries that are both in the five profile dumps and still without a row in
`known_symbols.csv`:

```
python3 - <<'EOF'
import csv,sys; sys.path.insert(0,'tools/function_names'); import coverage
obs=coverage.load_dumps(); named=coverage.load_symbols()
for cls in ('CSoundContext_Xbox','CTextureContext','CDisplayContextXbox','CInputContext_XTL'):
    for r in csv.DictReader(open('tools/function_names/known_vtables.csv')):
        if r['class']==cls and r['function_va'].lower() in obs and r['function_va'].lower() not in named:
            print(cls, r['slot_offset'], r['function_va'])
EOF
```

That produced 39 entries: 11 sound, 10 texture, 9 display, 9 input. **26 are labelled and 13 are
unresolved with a reason.** No slot was filled by copying: a few target addresses are shared with
other tables (`0x001B35C0`, `0x001CAB60`, `0x0002B4B0`), but none of those siblings carries a
label, so there was no address-identical row to inherit. All 26 names come from reading the
generated body against the class declaration.

| Class | Observed-unnamed | Labelled | Unresolved |
|---|---|---|---|
| `CSoundContext_Xbox` | 11 | 8 | 3 |
| `CTextureContext` | 10 | 5 | 5 |
| `CDisplayContextXbox` | 9 | 5 | 4 |
| `CInputContext_XTL` | 9 | 8 | 1 |

## What the bodies established

- `CSoundContext_Xbox` has **80 slots** against 52 declared virtuals in
  `MSound.h`. The 2006 order does not hold: the table reaches `Chn_*` later than the header and
  the shipped build also carries Xbox-only helpers (`sound_ctx_voice_is_playing_index` at +0xF8,
  the deleting destructor at +0x13C). Labels therefore rest on the body, not on an index.
- `CTextureContext` acts like a 40-slot table, not the 66 the registry records. At table
  `+0x0A0` the dwords start a fresh MRTC header (descriptor `0x0002C370`, `MRTC_VirtualCheck`
  `0x00015560`, destructor `0x003FA1E0`, `MRTC_ClassName` `0x002EC2A0`, `MRTC_Delete` `0x002EC2D0`),
  which is a different class's table at `0x517C08`. Slots `0x000..0x09C` are
  `CTextureContext`; `+0x0A0` upward are not.
- The same class's texture accessors are **one argument shorter** than the 2006 header:
  `GetTexture`, `ReleaseTexture`, `ReleaseTextureAllMipmaps` and `EnumTextureVersions` all lack
  the `_TextureVersion` parameter (`BuildInto` lacks two). Their slot order still matches the
  declaration, which is what pins +0x064 and +0x068.
- `CDisplayContextXbox` is 42 slots; the four `#ifdef PLATFORM_WIN_PC` virtuals are absent, and
  the member layout is `m_DisplayModeNr` +0x20, `m_fScreenAspect` +0x24, `m_fPixelAspect` +0x28,
  `m_iRefreshRate` +0x2C, `m_bProgressiveScan` +0x31, `m_bIsWideSreen` +0x32.
- `CInputContext_XTL` is 49 slots whose scancode state lives at this+0x10 (one dword per key,
  bit 15 = released), the event queue at this+0xA24, the pad mapping at this+0xAA8, the pad
  validity table at +0xAD0 and per-key timestamps at this+0xA88. `DownKey` (+0x028) and `UpKey`
  (+0x030) both build the `CScanKey` event and dispatch it through this vtable +0x0BC, which is
  what makes +0x0BC `AddScanKey`.

## CSoundContext_Xbox — 8 of 11

| Slot | VA | Label | Conf. |
|---|---|---|---|
| +0x048 | 0x00406700 | `sound_ctx_chn_play` (Chn_Play) | high |
| +0x050 | 0x00406DF0 | `sound_ctx_lsd_get` (LSD_Get) | medium |
| +0x068 | 0x003F0F90 | `sound_ctx_voice_time_remaining` | medium |
| +0x06C | 0x003F1110 | `sound_ctx_voice_time_length` | medium |
| +0x084 | 0x003F1560 | `sound_ctx_voice_stop_handle` | medium |
| +0x088 | 0x003F15E0 | `sound_ctx_voice_start_handle` | medium |
| +0x0F0 | 0x003F1EB0 | `sound_ctx_refresh` (Refresh) | high |
| +0x104 | 0x004078B0 | `sound_ctx_multistream_fade_update` | medium |

The sound table keeps its own `sound_ctx_` naming, so the slot label and the symbol name are the
same string; the declared method is in parentheses where one exists.

`Chn_Play`: one argument (channel index), bounds-checked against the channel array at this+0x50;
the body walks that channel's voice list and calls this vtable +0x088 with each voice handle from
this+0x268. +0x088 is the start routine (0x003ED200 sets bit 0 of voice+0xF4), and +0x084 is its
stop twin (0x003ED250 clears the bit and stops the DirectSound buffer through 0x00498034).

`LSD_Get`: one int16 wave id, returning `this+0x28` plus a block offset from the table at
this+0x24, and null for id <= 0, out of range or a -1 block. `LSD_Get` and `Timecode_Get` are the
only int16 accessors and `Timecode_Get` returns fp32.

`+0x068` and `+0x06C` are a pair: both resolve the handle through 0x00406880, read the stream
behind voice+0x88 (float at +0x104, packed nibbles at +0x90 bits 6..9, or 10..13 when voice+0xEC
has bit 27) and build the same seconds scale; +0x068 returns (length − play cursor from
0x003EBBD0) / scale and +0x06C returns length / scale. No declared virtual returns a remaining
time in fp32 — `Voice_GetPlayPos` returns `CMTime` — so those two names describe the bodies.

`Refresh`: sets the re-entrancy flag at this+0x40, takes the global mixer lock at 0x557AA4,
destroys finished voices through this vtable +0x128, refreshes the dual-stream object at this+0x150
(0x00405900) and the music mix (0x00407710), feeds the frame delta to the sub-object at this+0x284
and clears the flag.

`+0x104`: no arguments; walks the dual-stream array at this+0x124, ramps each stream's volume using
this+0x11C and the fade clock at this+0x128, and applies it through this vtable +0x078
(`Voice_SetVolume`). It is the per-frame half of the group whose setter is +0x0E0
(`MultiStream_Volumes`).

**Unresolved**

- `+0x02C 0x003EB840` — two instructions, `return [this+0x34]`. The declared no-argument
  accessors return the interface lock (this+0x288), the wave context (this+0x3C) or NULL; nothing
  in `MSound.h` declares a member at +0x34, so the slot gets no name.
- `+0x124 0x003F2030` — maintains the floating clock at this+0x2D8 (adds and subtracts the tick
  delta built from 0x002F3940/[+0x14] × 0x0002C750, clamps it against +0x2CC and +0x2E0, then
  calls 0x004980C2 and 0x003EEBB0). No declared virtual has that shape; it sits past the declared
  list.
- `+0x13C 0x003EBAE0` — the MSVC scalar-deleting-destructor form: tears down through 0x003EBB10
  and conditionally frees through 0x00307C80 on bit 0 of the argument. Slot +0x008 already holds
  the class's deleting destructor (0x003EF9A0), and the table does not say which subobject this
  second one destroys.

## CTextureContext — 5 of 10

| Slot | VA | Label | Conf. |
|---|---|---|---|
| +0x054 | 0x003FAA20 | `GetLocal` | high |
| +0x058 | 0x003FAA40 | `GetTextureContainer` | high |
| +0x064 | 0x003FAB20 | `ReleaseTextureAllMipmaps` | medium |
| +0x068 | 0x003FABF0 | `EnumTextureVersions` | medium |
| +0x080 | 0x003FADC0 | `Refresh` | high |

The class keeps two parallel arrays: the container list at this+0xC and the ID table at this+0x14
(four-byte entries: container index in the low 12 bits of the first halfword, local id at +2).
+0x054 returns that local id (18 bytes) and +0x058 returns the container pointer (32 bytes), which
is exactly `GetLocal(int)` and `GetTextureContainer(int)` at their declared slots.

+0x064 and +0x068 resolve the same pair and delegate to the container: +0x064 tail-calls container
slot +0x4C with the local id (release all mipmaps), +0x068 calls container slot +0x50 with
(local id, destination) (enumerate versions). Both are one argument short of the 2006
declarations, as are their neighbours +0x05C and +0x060.

+0x080 walks the list at this+0x50 (next at +0x10) and calls container vtable +0x18, declared as
`CTextureContainer::OnRefresh`: that is `Refresh()`.

**Unresolved**

- `+0x078 0x003FAC50` — one texture ID; clears bit 0 of that texture's byte in the global table at
  `[0x00559ABC]+8`, once per render context counted at `[this+0x4C]+4`. `MakeDirty(int)` sets
  flags and the other `MakeDirty` overloads take ID arrays, so no declared signature matches, and
  the index is uncertain anyway because the 2006 declaration is two slots longer than the table.
- `+0x0C4 0x001B35C0`, `+0x0FC 0x001CAB60`, `+0x100 0x0002B4B0` — **not CTextureContext slots.**
  The three bodies are cdecl helpers with no `this` (return -1; free a pointer through 0x00307C80;
  copy one dword), and they sit past +0x0A0, where the registry record runs into the next class's
  MRTC header at `0x517C08` (descriptor `0x0002C370`). Labelling them here would attribute another
  class's functions to `CTextureContext`.

## CDisplayContextXbox — 5 of 9

| Slot | VA | Label | Conf. |
|---|---|---|---|
| +0x02C | 0x003BA090 | `GetMode` | high |
| +0x030 | 0x00400A00 | `IsFullScreen` | high |
| +0x040 | 0x00243F00 | `GetScreenAspect` | high |
| +0x048 | 0x00243EE0 | `GetPixelAspect` | high |
| +0x094 | 0x00243A40 | `ClearFrameBuffer` | medium |

`GetMode` returns this+0x20, where the constructor stores 0xFFFFFFFF and `SetMode` (+0x028)
writes its argument. `IsFullScreen` reads the same field, indexes the mode list at this+0x14 and
returns NOT bit 7 of the mode record's +0x30 flags. The two aspect getters are four-byte float
loads at +0x24 and +0x28, the members `SetScreenAspect` (+0x03C) and `SetPixelAspect` (+0x044)
write, in the declared `m_fScreenAspect`/`m_fPixelAspect` order. `ClearFrameBuffer` tail-jumps to
the 1133-byte D3D clear path 0x002416C0 with both arguments when the device at this+0x3C is set.

**Unresolved**

- `+0x024 0x00243F40` — a `CPnt` getter: writes this+0x4C and this+0x50 through the hidden return
  pointer. `GetScreenSize` and `GetMaxWindowSize` have the same signature and only one of them is
  in the table, so the body cannot say which.
- `+0x060 0x00243540` — 16 bytes calling 0x00400A20 and 0x00241CD0 and returning 0. The declared
  `Update`/`PageFlip` cannot be told apart here, and the neighbouring +0x064 (991 bytes, calling
  the 0x004B8760/0x004B86A0 device routines) looks more like the flip.
- `+0x090 0x00243A30` — returns the address of the zero-initialised global `0x0055C474`; no
  declared zero-argument method returns a static, and the global is used elsewhere as a scratch
  D3D structure, so `GetFrameBuffer` cannot be asserted.
- `+0x098 0x00243A50` — returns `0x00559A48`, another zero-initialised global. `GetRenderContext`
  takes a `CRCLock*` in 2006 and this body takes nothing, so the match is not safe.

## CInputContext_XTL — 8 of 9

| Slot | VA | Label | Conf. |
|---|---|---|---|
| +0x024 | 0x003E7820 | `Update` | high |
| +0x030 | 0x003DD4C0 | `UpKey` | high |
| +0x034 | 0x003DD5C0 | `KeyPressed` | high |
| +0x054 | 0x003E7B10 | `IsGamepadValid` | medium |
| +0x05C | 0x003DD8C0 | `SetGamepadMapping` | high |
| +0x068 | 0x003DD9C0 | `GetMousePosition` | medium |
| +0x08C | 0x003DDC00 | `FlushEnvelopes` | medium |
| +0x0BC | 0x003DD190 | `AddScanKey` | high |

`Update` reads every pad through the XInput query 0x004E7759, stamps per-pad timestamps at a
0xA88 stride from 0x0002C750 and calls 0x003E74A0 per pad. `UpKey` builds the same event as
`DownKey`, clears bit 14 and sets bit 15 of the key word at this+0x10+scancode*4, then dispatches
through this vtable +0x0BC. `KeyPressed` calls +0x024 and compares the event cursors at
+0x10/+0x14 of this+0xA24. `SetGamepadMapping` stores a byte at this+0xAA8+index after the range
assert, and `IsGamepadValid` returns the per-pad byte at this+0xAD0. `GetMousePosition` writes
the hidden `CPnt` return buffer from the cursor fields at this+0xA4C..+0xA60 (it clamps and caches,
hence medium). `FlushEnvelopes` forwards this+0xAB4 to 0x00402A20 (the one-argument +0x088 before
it is the `FlushEnvelopes(int)` overload). `AddScanKey` takes a `CScanKey` by value (eight stack
dwords), masks the key with 0x1FF, stores the event's fp64 time at this+0xA88 and pushes the event
through 0x003DDE40 — the routine both `DownKey` and `UpKey` call.

**Unresolved**

- `+0x038 0x003DD5E0` — drains one pending event (loops on this vtable +0x034 `KeyPressed`, takes
  the event from 0x003DDEB0 on this+0xA24, copies its fields into the caller's buffer) and returns
  nothing with one argument. `GetScanKeys(CScanKey*, uint)` takes a count and returns the number
  read, so the declaration does not match and the slot keeps no name.

## Verification

- Parser audit: `pause 548 / move 442 / interact 449 / attack 818` (`coverage.py --audit-parser`
  PASS).
- `python3 tools/function_names/coverage.py --audit-csv` PASS: `known_symbols.csv` 799 rows,
  7 fields, no duplicate VA; both slot tables 7 fields with no duplicate `(class, slot)`.
- `coverage.py --check` PASS (reconciliation OK).
- `/opt/homebrew/bin/python3.14 -m pytest tools/function_names/tests -q`: 19 passed.
- `known_symbols.csv` grew 773 → 799 rows; `known_sound_slots.csv` 22 → 30 and
  `known_families_slots.csv` 129 → 147 labelled slots. Coverage now reports 2,606 labelled vtable
  slots (22.20%).
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` and `known_classes.csv` were
  **not** regenerated: `coverage.py --write` rewrites both, and `known_classes.csv` is out of
  scope for this pass. The coverage summary therefore still prints `named 490`; the 26 new symbols
  are all observed functions, so the next `--write` should print 516.

## Files changed

- `tools/function_names/known_sound_slots.csv` — 8 rows.
- `tools/function_names/known_families_slots.csv` — 18 rows (5 texture, 5 display, 8 input).
- `tools/function_names/known_symbols.csv` — 26 rows.
- `pipeline/omarchy-profile-20261203/context-slots-20261205.md` — this report.

Not touched: `src/`, `src/recomp/gen/`, `known_vtables.csv`, `known_classes.csv`, the other slot
tables, the dumps and `/tmp/sbengine`.

The working tree was already dirty when this pass started (`known_vtables.csv`,
`known_classes.csv`, `class-status-20261205.csv` and `review-queue-20261205.csv` carry earlier
changes, all timed 06:15, before the first write here). Those are not from this pass.
