# CSoundContext_Xbox slots from the bodies, 2026-12-05

The worklist is 35 observed unnamed slots out of the class's 80. This pass labels 22 of them:
18 carry an operation name taken from the body, and 4 are two shared no-op bodies that fill two
slots each. 13 stay unresolved, each with the reason below. Nothing here was named from a
declaration list, because the declaration list does not project onto the retail table.

| | |
|---|---|
| CSoundContext_Xbox table slots | 80 |
| observed slots with no symbol (worklist) | 35 |
| slots labelled | 22 |
| — named from body evidence | 18 (11 high, 7 medium) |
| — no-op stub bodies, two slots each | 4 (medium) |
| slots left unresolved | 13 |
| `known_symbols.csv` rows appended | 20 (596 to 616) |
| observed VAs carrying a name | 324 to 344 |

## Correction to the brief: the class is declared, and the declaration still does not help

The brief says the 2006 tree does not define this class. It does: `CSoundContext` is declared at
`P5/Shared/MOS/MSystem/Sound/MSound.h:1151`, 52 virtuals, with `Create`, `Init`, the `Chn_*`
block, the `Voice_*` and `Voice3D_*` blocks, the `Wave_*` block, the `Listen3D_*` trio, the
`Music_*` setters and the `MultiStream_*` block. `MSound.cpp:12` even names the Xbox subclass:
`MRTC_GetObjectManager()->CreateObject("CSoundContext_Xbox")`.

What misled the class table is the parser, not the source. `source_slots.CLASS_RE` matches
`class\s+Name`, and the declaration is `class SYSTEMDLLEXPORT CSoundContext`, so the class is
invisible to `parse_source`; that is why `known_classes.csv` records
`CSoundContext_Xbox ... has_header 0 ... no class definition in the 2006 reference source`.
`--drift CSoundContext` reports zero declared slots for the same reason.

The declaration cannot supply offsets anyway. The table is 80 slots, the base prefix is 8
(`+0x000` descriptor, `+0x004` virtual check, `+0x008` deleting destructor, `+0x00C` class name,
`+0x010` delete, `+0x014` Register, `+0x018` AddToConsole, `+0x01C` RemoveFromConsole - the same
prefix `CXR_EngineImpl` and `CWorld_ClientCore` show in their tables), which leaves 72 slots for a
class that declares 52 virtuals. The Xbox build carried at least twenty virtuals the 2006 header
dropped, and one offset proves the orders differ: the guest dispatches `+0x8C` with a voice handle
and a static block built from an object's position (`recomp_0003.c:2504`), which on the header's
order would be `Voice3D_SetOrigin`, yet the body at `0x003F1370` reads that block's
`(position, volume)` byte pairs and writes DirectSound 3D buffer parameters. The names below
therefore come from bodies and callers; the header supplies vocabulary only.

## What the bodies pin down

Field map the slot bodies and their helpers agree on:

- `+0x00C` next voice id; `+0x048` voice pool (records of `0x58` bytes at `[+0x48]->0x18`);
  `+0x050` channel table (`+4` count, `+0x18` array of channel objects); `+0x250` the DirectSound
  device, null-checked by every slot that touches hardware; `+0x268` handle table indexed by pool
  index with a `+4` bias; `+0x288` the interface mutex (locked through the function pointers at
  `0x4EE380`/`0x4EE384`); `+0x344` the per-wave load entries.
- voice record: `+4` handle, `+8` channel, `+0xC` wave id, `+0x10`/`+0x14`/`+0x18` the create
  path's three floats (`+0x14` is the volume that `+0x78` rewrites), `+0x20` start time (double),
  `+0x28` origin vector, `+0x34` velocity vector, `+0x40`/`+0x44` min/max distance, `+0x60`
  destroy flag, `+0x88` stream object, `+0x98` DirectSound 3D buffer.
- handle to index is `0x406880`; a null result is `-1`. `+0x5C` and `+0x60` are the handle-taking
  front ends that call the index-taking `+0x128` and `+0xF8`.

Two addresses fill two slots each: `0x002F7550` at `+0x038` and `+0x080` (`ret 8`, three bytes),
and `0x00050610` at `+0x0CC` and `+0x11C` (`ret 4`, three bytes). Both are empty bodies, either a
shared do-nothing default or identical-code folding. They are labelled as stubs, which is what
the body shows; the labels make no claim about which declared virtual either slot stands for.

## The ten strongest

1. `+0x0BC` `0x003F1940` `sound_ctx_listener_set_origin` (high). Copies the 16-dword matrix
   argument into `this+0x54`, orthonormalises it through `0x3DD20`, takes `+0x30/+0x34/+0x38` as
   the listener position and the rows at `+0x10`/`+0x20` as its orientation, applies both to the
   DirectSound listener, then differentiates the new position against the stored `this+0x2B8` and
   tail-calls `+0xC0` with the result.
2. `+0x0C0` `0x003F1AD0` `sound_ctx_listener_set_velocity` (high). Stores the argument vector at
   `this+0xD4` and passes its three floats to `0x49992D` with a literal 1; `+0xBC` is its only
   caller and hands it the listener position delta over time.
3. `+0x090` `0x003F1660` `sound_ctx_voice3d_set_origin` (high). Copies the argument vector into
   `voice+0x28` under the mutex. The tracking-sound update (`recomp_0031.c:3129`) calls it with
   the tracked object's position and then calls `+0x94`, the order `WClient_Sound.cpp:645-646`
   uses for `Voice3D_SetOrigin` then `Voice3D_SetVelocity`.
4. `+0x094` `0x003F16D0` `sound_ctx_voice3d_set_velocity` (high). Same shape, writing
   `voice+0x34`, the vector field beside the origin vector.
5. `+0x078` `0x003F12D0` `sound_ctx_voice_set_volume` (high). Takes the mutex, resolves the handle,
   writes the float to `voice+0x14`, and for a channelled voice recomputes channel volume times
   voice volume through `0x3ECBF0`; `wclient_sound_set_volume_voice` (`recomp_0031.c:1289`)
   tail-jumps here with `(hVoice, volume)`.
6. `+0x03C` `0x004065D0` `sound_ctx_channel_set_volume` (high). Stores the float at the channel
   object's `+0x10`, then walks the channel's voice indices and re-applies each voice's stored
   volume through `+0x78`. `wclient_sound_set_sound_channel_volume` (`recomp_0031.c:3622`) calls
   it twice with `(channel handle, volume)`.
7. `+0x05C` `0x003F0E10` `sound_ctx_voice_destroy` (high). Maps the handle through `0x406880` and
   tail-calls `+0x128` with the index. `wclient_sound_kill_voices` (`recomp_0031.c:1020`) and the
   positional update (`recomp_0003.c:2308`) both use it to drop a recorded voice handle.
8. `+0x060` `0x00406E60` `sound_ctx_voice_is_playing` (high). Maps the handle through `0x406880`,
   returns false on `-1`, and tail-calls `+0xF8` with the index. `+0xF8` (`0x003EEC50`) is the
   index-taking test: it rejects a voice whose mixer handle at `+4` is `-1` or whose handle-table
   entry is null, then returns `0x3ED390`'s result, which ANDs the voice's `+0xF4` flag with bit
   29 of its `+0xEC` status word.
9. `+0x118` `0x003EB850` `sound_ctx_multistream_play` (high). Forwards five stack arguments
   unchanged to `0x00405690` on the sub-object at `this+0x150`; that callee takes six parameters
   (`ret 24`), is the only five-argument routine the slot reaches, and `CSC_DualStream::MultiStream_Play`
   is the only five-argument method on the dual-stream object.
10. `+0x098` `0x003F1740` `sound_ctx_voice3d_set_min_max_dist` (high). The only three-argument
    method of the 3D group; stores its two floats into `voice+0x40` and `voice+0x44` under the
    mutex.

Next in line, all medium: `+0x09C` `sound_ctx_voice3d_set_occlusion` (two floats to dB through
`0x3ECE10`, pushed to the voice's 3D buffer by `0x4989FE`), `+0x0E0`
`sound_ctx_multistream_set_volumes` (rewrites each stream's volume and target fields in the array
at `this+0x124`; `wclient_sound_multistream_volumes` calls it with `(array, count, true)`),
`+0x0AC` `sound_ctx_wave_precache` (wave id looked up in the container at `this+0x3C` through
`0x3D9F60`, then a decoder built by `sound_codec_create_by_name` and attached at `this+0x344`),
`+0x0B8` `sound_ctx_listener_set_coordinate_scale` (one float and a literal 1 to the DirectSound
listener setter `0x49988A`, driven with 1/32 at `WClient_Sound.cpp:124`, the DS3D distance
factor), `+0x128` `sound_ctx_destroy_voice_record` (flags `voice+0x60`, clears the handle table,
unlinks from the channel, frees through `0x3F3280`, releases the stream behind `voice+0x88`).

The two ten-argument creates, `+0x054` `sound_ctx_voice_create_3d` and `+0x058`
`sound_ctx_voice_create`, are the weakest of the eighteen and are labelled medium for one reason
each. Both are unmistakably voice creates: both allocate from `[this+0x268]` through `0x4068D0`,
seed the same `0x58`-byte record and return the handle that the caller stores at `+0x1A8`. What
differs is the block they consume. `+0x054` passes argument 10 to `+0x8C`, which the body there
reads as a `(position, volume)` attenuation curve; `+0x058` takes a 3D-properties pointer as
argument 6 and copies its first vector into `voice+0x28` at `recomp_0049.c:5246`. Which Xbox
overload each one is, and therefore which label belongs to which, is not settled by the bodies;
the operation is, the variant is not.

## Unresolved, and what would settle each

- `+0x02C` `0x003EB840`. Body is `mov eax,[ecx+0x34]; ret` and nothing in the class writes
  `+0x34`; the mutex every other slot locks is `+0x288`, so `GetInterfaceLock` does not fit, and
  `Wave_GetContext`, `GetDebugStrings` and a base-chain virtual all remain open. A caller that
  dereferences the returned pointer, or the constructor that stores a known object at `+0x34`,
  would settle it. The second candidate owner, `CScriptClient`, has no definition in the tree.
- `+0x048` `0x00406700`. Loops the channel's voices calling `+0x88` with each handle; the operation
  is whatever `+0x88` is, and `Chn_Play`/`Chn_Pause` remain indistinguishable while `+0x088` is
  unnamed.
- `+0x050` `0x00406DF0`. Indexes `[this+0x20]` by a 16-bit id (halfword at `+6`), then two more
  pointer tables at `+0x24`/`+0x28`; the one caller (`recomp_0003.c:2674`) only tests the result
  for non-zero before storing a wave id and a voice handle. `LSD_Get(int16)` and
  `Timecode_Get(int16)` both fit; a caller that uses the value rather than its truth would tell
  them apart.
- `+0x068` `0x003F0F90` and `+0x06C` `0x003F1110`. Both resolve a handle and return a normalised
  time ratio built from the voice's start time and its stream length. One divides the remaining
  time by the length, the other the elapsed time by it; with no caller the pair cannot be
  assigned to `Voice_GetPlayPos` and its complement.
- `+0x084` `0x003F1560` and `+0x088` `0x003F15E0`. Both resolve a handle and call a voice helper
  (`0x3ED250` and `0x3ED200`) that sets the voice's `+0xF4` byte and drives the DirectSound
  buffer (`0x498034`/`0x49801C`, `0x497FF8`). Play against pause, or pause against stop, are both
  readings; a caller that pairs one of them with a known start or stop path would decide it.
- `+0x08C` `0x003F1370`. Resolves a handle, then walks the pointer argument from `+0x18` as
  `(position, volume)` byte pairs, converts each pair to a dB-scaled float and hands the array to
  the voice's DirectSound 3D buffer through `0x497FDC`/`0x498910`; the small selectors 0-3 instead
  install one of the preset blocks at `this+0x388`/`this+0x3D0`, with `this+0x2C8` supplying the
  scale. It is an attenuation-curve applier of some kind, but which curve it is (falloff,
  occlusion, or the 3D parameter block itself) needs the owner of the static block at `0x56C684`.
- `+0x0C4` `0x003F1B10`. Compares a 44-byte block against `this+0x314`, copies it when it
  differs, then calls `0x499962` with a 3x3 matrix of floats. A listener orientation setter and a
  music/DSP matrix both fit.
- `+0x0F0` `0x003F1EB0`. A guarded (`this+0x40`) sweep: destroys every voice through `+0x128`,
  flushes the dual stream at `+0x150` (`0x405900`), stops the device (`0x499450`) and applies a
  volume ramp through `[this+0x284]`'s vtable `+0x1C`. Neither 2006 candidate matches: `Refresh`
  (`MSound_SCMixer.cpp:1973`) destroys only the voices that stopped playing and never touches the
  device, and `Wave_PrecacheFlush` (`MSound_SCMixer.cpp:2224`) only flushes lip-sync data. So this
  is a third, Xbox-side operation - a full stop or a flush-all - and a caller would name it.
- `+0x104` `0x004078B0`. No arguments; walks the stream array at `this+0x124`, sets volumes
  through `+0x78` and writes `this+0x128`/`+0x12C`. A multistream fade update, but which upload
  step it is cannot be read off the body alone.
- `+0x124` `0x003F2030`. No arguments; recomputes `this+0x2CC`, `+0x2D0` and `+0x2E0` from time
  deltas and calls `0x4980C2` and `0x3EEBB0`. A per-pass volume/parameter update, unnamed for the
  same reason.
- `+0x13C` `0x003EBAE0`. Calls `0x003EBB10(this)` and, when that returns non-zero, calls the
  object manager (`0x307C80`) with `this`. A teardown or release helper; its single argument and
  the absence of a caller leave `Release` against a shutdown callback open.

## Verification

- `python3 tools/function_names/coverage.py --audit-parser`: `pause 548`, `move 442`,
  `interact 449`, `attack 818`, PASS.
- `python3 tools/function_names/coverage.py --audit-csv`: PASS; `known_symbols.csv` 616 rows, 7
  fields, no short rows, no duplicate VA.
- `python3 tools/function_names/coverage.py --check`: exit 0.
- `python3 -m unittest discover -s tools/function_names/tests`: 17 tests, OK.
- `known_sound_slots.csv` is 22 rows, 7 fields on every row, no duplicate `(class, slot_offset)`,
  and every slot's VA in `known_vtables.csv` is a function start in
  `name_from_profile.load_functions()`.
- Not regenerated: `dispositions-20261205.csv` and `class-status-20261205.csv`. `--write` would
  rebuild both and also re-derive every class row from the retail image, which is outside this
  task; until it runs, `coverage.py`'s summary still reports the old `named` count (324) from the
  committed dispositions while the symbol table holds 344 observed names.
- `known_symbols.csv` had mixed line endings (5 CRLF terminators among its 597 lines). The appended rows
  are LF and the whole file is now LF; the 5 pre-existing CRLF rows therefore show a
  line-ending-only change.

Files written: `tools/function_names/known_sound_slots.csv` (new),
`tools/function_names/known_symbols.csv` (20 rows appended).
