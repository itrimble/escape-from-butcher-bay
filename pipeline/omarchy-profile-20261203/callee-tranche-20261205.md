# Callee tranche, ranks 81-120: reference matches, 5 Dec 2026

Fourth read of the observed-but-unnamed set, applied to ranks 81-120 of the callee-ranked
list (bodies with two or three already-named callees, since the one-callee ranks are gone).
Four of the forty now carry a name. Two came from one reference file where the shipped pair
differs only in what it returns, so the difference that looks like noise in a diff is the
whole identification; a third was already the anchor of a texture-class table and now stands
on its constructor body as well; the fourth is the only destructor in the tranche, and its
reference body is one line.

## The list

Built exactly as specified (three committed callpair files, owner = containing generated
function, callee must already be in `known_symbols.csv`, VA must be in the five dumps):

```
python3 - <<'EOF'
import sys, collections
sys.path.insert(0,'tools/function_names')
import coverage, name_from_profile as p
obs=coverage.load_dumps(); named={int(k,16):v for k,v in coverage.load_symbols().items()}
...
EOF
```

The forty, in rank order: `0x000314E0 0x00407710 0x004068D0 0x003FA0D0 0x003EEA70
0x003EE360 0x003E6230 0x003E60F0 0x003D1A40 0x003CC760 0x003CBC00 0x003A5D00 0x0039B230
0x00338680 0x00336D80 0x00320440 0x002FBD90 0x002F0D10 0x002EE5F0 0x002EE490 0x0023E960
0x00237DE0 0x00237880 0x00237520 0x00232DD0 0x002329D0 0x002327F0 0x001D9A20 0x001D64E0
0x001D4250 0x001B2AD0 0x001A09E0 0x00196090 0x00190310 0x00187E20 0x00185780 0x001856B0
0x00184380 0x0015E0E0 0x00158670`.

## Method

1. The three matchers ran first, unchanged. `string_match.py`: 3,844 image strings, 58
   bodies with a distinctive literal, 0 high and 0 medium. `const_match.py`: 4 rows
   (0x00049D80, 0x003FDEB0, 0x00042CB0, 0x001C5B90), none of them in this tranche.
   `combined_match.py`: 5 rows (0x0013DAF0, 0x00315A20, 0x00202960, 0x000BF880, 0x00170B30),
   none in this tranche. So every name here is manual.
2. Shipped bodies were read from `src/recomp/gen` between the generator's `Original:`
   bounds. Every `0x4Exxxxx`-`0x53xxxxx` immediate was resolved against
   `game_files/default.xbe` at `va - 0xF380`; the float pool resolves the same way
   (0x518EF8 = 1.0f, 0x518FE8 = 0.05f, 0x519008 = 0.0001f, 0x519034 = 0.4f, 0x519220 =
   -1.0e7f, 0x519294 = 1/65536).
3. A third evidence source the earlier passes did not use per VA: the callpair files record
   the *observed target* of each virtual call, not just its return site, so an indirect call
   whose destination lands in a named function can be read as that method. Those targets are
   quoted below as `pair 0xret -> name`.
4. The reference body in `/tmp/sbengine` was compared guard by guard: same tests, same order,
   same constants, same field offsets.

## Result

| | |
|---|---|
| in the ranked tranche | 40 |
| named this pass | 4 |
| no unique reference match | 36 |

## The four, with the reference body

### `0x003E60F0` → `localize_find_key_value` (high)

`CStr SYSTEMDLLEXPORT M_CDECL Localize_FindKeyValue(const char* _pKey)`,
`Source/P5/Shared/MOS/MSystem/Misc/MLocalizer.cpp:51`. cdecl, CStr returned through a hidden
pointer — which is the shipped signature.

| shipped | reference |
|---|---|
| object manager 0x557AA4, `vt+0x20("SYSTEM" 0x4F0230, &out)` | `MACRO_GetSystemRegistry(pReg)` (`MSystem.h:232` expands to `MACRO_GetRegisterObject(CSystem, pSys, "SYSTEM")` then `pSys->GetRegistry()`) |
| `[pSys+0x64]()`, and the pair file shows the call landing on `csystem_win32_get_registry` (pair `0x003E61A3`) | `pSys->GetRegistry()` |
| `[pReg+0x90]("STRINGTABLES" 0x4EFF28)`, null → return | `pReg->FindChild("STRINGTABLES")` |
| `[pSt+0x38]()` (GetNumChildren), `dec`, `js` out | `for(int iSL = pSLContainer->GetNumChildren()-1; iSL >= 0; iSL--)` |
| `[pSt+0x44](iSL)` then `[pSL+0x90](_pKey)`, null → next | `pSL = pSLContainer->GetChild(iSL); pString = pSL->FindChild(_pKey); if (pString) …` |
| hit → `[pString+0x160](outCStr)` | `return pString->GetThisValue();` (virtual, `MRegistry.h:326`, returns CStr) |
| miss → `0x002F1030(outCStr, _pKey)` at 0x003E61E2 | `return CStr(_pKey);` |

The two site gap: the backwards `GetChild` loop over `STRINGTABLES` exists twice in the whole
reference tree — `MLocalizer.cpp:59-73` and `:100-114` — and nowhere else; the other four
`STRINGTABLES` consumers (`WFrontEndMod_Menus.cpp:446`, `:2679`, `WGameContextMain.cpp:1312`,
`XRApp.cpp:7341`) go straight to `FindChild("DYNAMIC")`. The literal alone would not decide,
the loop does.

### `0x003E6230` → `localize_key_exists` (high)

`bool SYSTEMDLLEXPORT M_CDECL Localize_KeyExists(const char* _pKey)`,
`Source/P5/Shared/MOS/MSystem/Misc/MLocalizer.cpp:92`. Same body up to the hit:

| shipped | reference |
|---|---|
| SYSTEM → `[+0x64]` → `csystem_win32_get_registry` (pair `0x003E62E0`) → `[+0x90]("STRINGTABLES")` → backwards loop `[+0x38]`/`[+0x44]` → `[+0x90](_pKey)` | identical to the reference's first half |
| hit → `SET_LO8(eax,1)` at 0x003E633C; everything else `SET_LO8(eax,0)` at 0x003E631F | `return true;` / `return false;` |

No CStr is built on any path and 0x002F1030 is never called: that is the only difference
between this body and 0x003E60F0, and the only difference between the two reference bodies
(`CStr` vs `bool`). Source order confirms the pairing — `Localize_FindKeyValue` is at line
51 and `Localize_KeyExists` at 92, and the shipped pair is contiguous, 0x003E60F0-0x003E622E
followed immediately by 0x003E6230.

This corrects the earlier review, which refused both with "the bodies differ only in the
refcount and class-check choreography around them, which is not enough to separate two
accessors" (`review-queue-20261205.md:129-130`). The choreography is identical; the return
construction is not, and it is the thing the two reference functions differ in.

### `0x003FA0D0` → `ctexture_container_ctor` (high)

`CTextureContainer::CTextureContainer()`,
`Source/P5/Shared/MOS/MSystem/Raster/MTexture.cpp:365`.

| shipped | reference |
|---|---|
| `MEM32(this) = 0x00517C08` | base table 0x00517C08, the `CTextureContainer` table (the anchor already recorded in `texture-model-slots-20261205.md`) |
| `MEM32(this+8) = 0xFFFFFFFF` | `m_iTextureClass = -1;` |
| `MEM32(this+0x10) = 0`, `MEM32(this+0x14) = 0` | `m_pRefreshNext = NULL; m_pRefreshPrev = NULL;` |
| object manager 0x557AA4 `vt+0x20("SYSTEM.TEXTURECONTEXT" 0x4F0F88, &out)` | `MACRO_GetRegisterObject(CTextureContext, pTC, "SYSTEM.TEXTURECONTEXT")` |
| null → 0x002F3810 + 0x004252B0 error path | `if (!pTC) Error("-", "No texture-context available.");` |
| `MEM32(this+0xC) = pTC` | `m_pTC = pTC;` |
| `[pTC+0x8C](this)`, and the pair file shows the call landing on `ctexture_context_add_texture_class` (pair `0x003FA1BB`) | `m_iTextureClass = m_pTC->AddTextureClass(this);` |
| result stored to +8, `eax = this`, `ret 4` | returns the constructed object |

Four independent facts: the `-1` sentinel, the two nulled list pointers, the literal, and the
`AddTextureClass` target of the indirect call. The texture-class table alone put this address
at the head of the class; the body says which constructor it is.

### `0x00196090` → `cmwnd_destructor` (high)

`CMWnd::~CMWnd()`, `Source/P5/Shared/MOS/Classes/Win/MWindows.cpp:1287`.

| shipped | reference |
|---|---|
| `MEM32(this) = 0x005047E8` | the CMWnd table (`known_vtables.csv:164`) |
| `test byte [this+0x54], 0x80` → skip | `if (m_Status & WSTATUS_CREATED)` — m_Status at +0x54, `WSTATUS_CREATED` = 128 (`MWindows.h:188`) |
| flag set → call 0x005048CC, pair `0x001960C7 -> cmwnd_on_destroy`, then `[this+0x58]()`, pair `0x001960CE -> cmwnd_do_destroy` | `Destroy();` inlined: OnDestroy then DoDestroy |
| ten member destructors in reverse order at +0xB8, +0xB0, +0xA8, +0x48, +0x3C, +0x34, +0x2C, +0x24, +0x1C, +0x08 | the compiler's teardown of the members, which the source does not show |

The reference body is one statement; the rest of the shipped function is implicit. What makes
it a match rather than a shape is that the statement survives compilation intact: the same
field (+0x54), the same flag value (0x80), and Destroy devirtualised into its two halves.

Caveat: the 2004 member list is not the 2006 one. The shipped teardown destroys a
CStr-shaped member at +0x1C and nothing at +0x20, while `MWindows.h` puts
`m_pWndLockInput` at +0x1C and `m_Script_Create` at +0x20, so the offsets cannot be checked
against the header. The class comes from the installed table; the statement comes from the
reference; the member order comes from the compiler and is not evidence either way.

## No unique match: the search, per VA

Thirty-six bodies have no unique reference match. The headers count bodies by where their
reason lives; four bullets point back at a body already explained above rather than repeating
the argument.

### Script compiler (2) — the reference tree does not contain this parser

- **0x003CC760** — 151 bytes: peek through 0x003C90F0; on `'.'` (0x2E) rewind the token
  pointer, clear the parser's flag byte at +0xBC and tail-call `script_parse_number`;
  otherwise rewind, test for `'-'` (0x2D) to set the sign, loop `'0'`-`'9'` bounded by the
  length at +0xB8, then re-test `'.'`. That is the number scanner the ladder's
  `script_int_literal_emit` / `script_parse_number` pair belongs to. `grep -rn "Too many
  digits|Syntax error in script|Bad expression" /tmp/sbengine/Source` finds nothing, so no
  reference body exists to match; the name would be body-only, and the body is shared with
  the `(`-branch of 0x003CBC00.
- **0x003CBC00** — 252 bytes, the atom parser (already read as such in the div-level row of
  `known_symbols.csv`): `(`, string literal, identifier, number, and `'Expected a ')'."`
  (0x5161F0) on the closing side. The literal is absent from the reference tree, so the same
  ceiling applies; refused again, for the same reason as pass 3.

### Sound (4) — no literal the reference tree contains

- **0x003EEA70** (101 B) — `[this+0x48]` → `[+4]`, two null guards, then 0x003EE840; its two
  named targets are `sound_ctx_voice_is_playing_index` and `sound_ctx_voice_destroy`. A
  forwarding body gives no reference-order evidence.
- **0x004068D0** (400 B) — the same two helpers with x87 work and `MEMF(0x518F38)` (0.0f); no
  literal, no field offset unique to one method.
- **0x003EE360** (1,242 B) — the largest sound body in the tranche. Targets include
  `sound_ctx_multistream_play`, `0x003EC7F0`, `0x003EBA40`, `0x003D9F60`; the only data
  immediates are a function-pointer table at 0x4F2604, a zeroed .data slot at 0x545A7C and a
  three-character string `"P3?"` at 0x517290. `"P3?"` occurs nowhere in the reference source,
  so it cannot anchor a match, and the call graph alone spans four unnamed sound helpers.
- **0x00407710** (415 B) — compares `MEMF(this+0x128)` against the double 0.9999 (0x5197A8)
  and runs an array loop only while it stays below that; the loop walks 0x28-stride records at
  `this+0x124`, compares each `[+8]` against 0 and releases it through `vt+0x5C`, whose pair
  target is `sound_ctx_voice_stop_handle`. Eight reference functions compare against 0.9999f
  (`WObj_CharMsg.cpp:6330`, `WObj_Object.cpp:2067`, `XRAnimCompressed.cpp:222/228`,
  `AI_Behaviour_*.cpp`, `WObj_TeleportController.cpp:88/145`, `CConstraintSystem.cpp:171`),
  and none of them walks a voice array; the array and threshold together match nothing.

### Renderer and engine (7)

- **0x00320440** (456 B) — `SYSTEM.TEXTURECONTEXT` plus a vertex/attribute builder writing
  16-bit pairs at `+0..0xA` and `0xFF808080` at `+0xC`/`+0x10`, with a 4-way `>>0x1C` type
  switch; refused in pass 3 for the same reason, and the context fetch is still the only
  literal.
- **0x00336D80** (240 B) — stores arguments at `+0x24/+0x38/+0x3C` and loops a 0x28-stride
  record array at `+0x20` calling engine `+0xA8` and record `+0x78` (pair:
  `texture_context_make_dirty`) before 0x00244660. Already refused in `slot-tail`: the 2006
  tree has no `CTextureContainer_Blur`, and the 2004 declaration is what would settle it.
- **0x00338680** (128 B) — compares `[this+0x724]` with `[this+0x720]` and either returns or
  calls `cxr_model_triangle_mesh_get_render_pass` / `cxr_anim_sequence_tracks_get_frame`
  through slots. Two counters and two slots; no constant, no literal.
- **0x0039B230** (489 B) — writes the engine globals 0x557778, 0x557DA0 (0x7FFFFFFF at +8,
  -1.0e7f at +0xC), 0x56B248-0x56B25C and 0x557C20, and takes the clip-box leaf through
  `cxr_model_bsp3_view_get_clip_box_r_structure_leaf`. It is a render-state push whose
  identity lives in those globals; no reference function writes that set.
- **0x003A5D00** (249 B) — builds message id 0x200C and walks the 0x38-stride array at
  `_pObj+0x2C` calling `vt+0x28` with a promoted double. Refused in pass 3: 0x200C is not an
  object message in `WObj_GameMessages.h` and no reference function builds it with that walk.
- **0x002F0D10** (257 B) — a `CStr` accessor: `cstr_str`, `cstr_str_w`, 0x002F0A10,
  0x002F4310, 0x002F4160, an SEH frame and no data literal. This source has dozens of
  accessors with identical structure.
- **0x002FBD90** (1,506 B) — 13 CStr/memory helpers plus `object_delete_this`,
  `memory_stat_print` and two `0xFE00xxxx` imports; no data literal at all, so the
  MSCOPE-style statics that carried earlier matches are absent.
- All seven also fail the constant matcher: each shares at most one distinctive constant with
  any reference body.

### Texture and model constructors (1)

- **0x001A09E0** (509 B) — a constructor that installs four embedded tables (0x505C58,
  0x505C8C, 0x505CC0, 0x4F47B4), fetches **both** `SYSTEM.TEXTURECONTEXT` and
  `SYSTEM.SURFACECONTEXT`, stores the surface context at `+0x1C` and calls 0x001A08D0.
  Twenty reference sites touch both literals (`XREngine.cpp:1340`, `XRCustomModel.cpp:93`,
  `MSystem_Core.cpp:243/734`, `WPartcls.cpp`, `WFrontEndMod_Cube.cpp`, `WBSP4Glass.cpp`…), so
  the pair is not distinctive, and the embedded tables are not in `known_vtables.csv`.

### Client and world (8)

- **0x00187E20** — 602 bytes, `FORCECAMERATARGET` at 0x503BC4, `wclient_registry_get` and
  `cxr_engine_impl_set_var` as pair targets, plus a 640x480 rect and 0x001A08D0. Prior
  analysis (`review-queue-pass2`, `client-block-slots`) leaves two readings — the second half
  of `Render_GUI` or a debug-camera frame grab — and nothing new separates them. The
  reference `Render_GetCamera` (`WClientMod.cpp:911`) has the registry guard and the literal,
  but builds the camera through `Interpolate2` and two `Rot*_x_M` calls, neither of which is
  in this body.
- **0x001B2AD0** (292 B) — `GAMECONTEXT` (0x4F0DF0) into an out-struct, then a class-tag walk
  comparing the `CWorld_FrontEndMod` descriptor (pair target `cwfrontend_mod_mrtc_get_runtime_class`).
  `MACRO_GetRegisterObject(…, "GAMECONTEXT")` occurs at roughly sixty reference sites, so the
  literal decides nothing, and the rest of the body is refcount choreography.
- **0x00184380** (60 B) — calls `cworld_servercore_is_client` and `cworld_servercore_is_server`
  and compares the two; a one-line predicate whose two candidates in the reference are
  indistinguishable without the caller.
- **0x001856B0 / 0x00185780** (204/208 B) — a matched pair: both load `[this+0x1D0]`, build a
  0x48-byte stack record, and send through `cworld_servercore_message_send_to_object` after
  `cworld_servercore_game_get_object_index`; the only difference is that 0x00185780 reads one
  more byte from its argument (0x00185780 does `SET_LO8(ebx, MEM8(esp+0x50))`, 0x001856B0 does
  not). The message id that would tell them apart is a register value, not an immediate.
- **0x0015E0E0** (720 B) — `0.05f`, `1.0f`, `1/65536` (0x519294), `wclient_get_client_mode`,
  `wclient_get_game_tick`, 0x001D4030 (the `CWObject_Message` constructor) and eight unnamed
  client helpers. A message builder with quantised floats; the constants are shared by the
  whole prediction path (`client-effects` bodies pass 2 already matched one of them).
- **0x001D64E0** (131 B) — reproduces
  `CMTime::CreateFromTicks(GetGameTick() - base, GetGameTickTime(), GetRenderTickFrac())`
  with `GetGameTickTime()` inlined as 0.05f: `[client+0x20]` (pair: `wclient_get_game_tick`),
  subtract `[obj+0x144]`, `[client+0x258]` (pair: `wclient_get_render_tick_frac`), two
  multiplies and an add. That idiom occurs at a dozen reference sites
  (`WObj_Burnable.cpp:289`, `WObj_DarklingSpawn.cpp:2409`, `WObj_TentacleSystem.cpp:680`,
  `WObj_BlackHole.cpp:766`…), so only the trailing call 0x001C64E0 with
  `(+0x14C, +0x14E, m_Data[i], +0x138)` would discriminate, and 0x001C64E0 is unnamed.
- **0x00158670** (224 B) — `wave_context_sample_duration` plus
  `cmapdata_get_resource_dialogue`, 0x0014AC70 and 0x001FE6C0. A wave-sample wrapper; the
  duration helper is the only anchor and the body is 224 bytes of argument shuffling.

### Physics and animation (12)

- **0x001D4250** (874 B) — a state clear/constructor: ten quat-shaped blocks initialised to
  identity along a 0x14 stride, three pointers released at +0x184/+0x188/+0x18C, 0.4f at
  +0x178 and `cwo_physics_state_get_move_subdivision_size` stored at +0x28. `CWO_PhysicsState`
  ::Clear (`WObjCore.cpp:289`) sets `m_MediumFlags` to a non-zero enum and `m_iExclude` to
  ~0, neither of which appears here; the 0.4f is `CWO_PhysicsAttrib::m_Friction`
  (`WObjCore.cpp:493`) but that Clear also writes `m_Mass = 10.0f`, and no 10.0f is in the
  body. Two candidate classes, one mismatch each.
- **0x001D9A20** (2,242 B) — a 15-target jump-table dispatch on a virtual `+0x74` return,
  bounded by 0x214, with `cdisplay_context_xbox_get_mode`, `cmapdata_get_world` and ten
  unnamed 0x3Bxxxx helpers as pair targets, and a self-recursive call. The dispatch value is
  not an immediate, so the switch cannot be tied to a reference switch.
- **0x002327F0** (467 B) — x87 track sampling with 0.0001f (0x519008) and 0.0 as the only
  constants, `cxr_anim_sequence_tracks_get_duration`/`_get_looped_time`, 0x00235F30,
  0x002300C0 and a `vt+0x9C` interpolation. The whole 0x23xxxx region is the compressed-anim
  evaluator; the 0.0001f epsilon is shared by every track sampler.
- **0x002329D0** (340 B) — the same ladder one rung down; its pair targets are the same
  track getters plus nine CArrayData helpers (0x00329Cxx/0x00329Dxx/0x00329Exx).
- **0x00232DD0** (229 B) — sends through `world_phys_message_send_to_object` and
  `wclient_client_message_send_to_object` after a 0x25 immediate push; a message relay.
- **0x00237880** (298 B) — writes `[edi+8]` from `[ebx+0x10]` (a double) and a halfword to
  `[edi+0x6E]`, then walks the same CArrayData cluster; animation-state copy, no constant.
- **0x00237DE0** (1,182 B) — 0.5, -3.0 and 0.0 with `cxr_anim_sequence_tracks_get_duration`
  and the CArrayData helpers; the largest of the four track bodies and the least distinctive.
- **0x00237520 / 0x00190310** (101 B each) — identical shape: test a signed argument, then
  read `[+0xC]`/`[+4]` and branch; their pair targets are
  `cwres_aganim_list_is_loaded`/`_is_precache`. Two one-line predicates over the same list.
- **0x0023E960** (108 B) — `[0x559AB8] vt+0x2C` flag fetch, bit 8 test, then an index into
  0x55DB28, ending in `ctexture_context_get_texture_flags` /
  `ctexture_context_set_texture_param`. Refused in pass 3; unchanged.
- **0x002EE490 / 0x002EE5F0** (316/78 B) — virtual relay chains (slots +0x70, +0x48, +0x20,
  +0x4C, +0x34) ending in 0x002EE960 or 0x004153C4. Shape only.
- **0x002FBD90 / 0x002F0D10** — CStr helpers, listed above.

### Server and kernel-adjacent (2)

- **0x003D1A40** (749 B) — installs table 0x515C30, then releases two containers: a
  0x20-stride array at +0x1C through `vt+8`, and a pointer array at +0x24 through `vt+8`,
  with `cstr_deleting_destructor`, `array_data_free_scalar` and 0x003D0EC0/0x003D1120 as
  pair targets. A release/clear loop over two containers; both members are destroyed in the
  same order at more than one reference class.
- **0x000314E0** (264 B) — builds a record in a 0xFC stack buffer: the tag byte 0x10, then the
  low byte of each of its three arguments (the sret-relative slots +0x104/+0x108/+0x10C),
  each append behind a 0xF8 bound test, then `vt+0x34C(buf, m_iObject(+0x138), 1000000)`; pair
  targets are `cworld_servercore_get_game_tick` at the +0x20 call and 0x00215610 at +0x34C.
  The only constants are the buffer bound and 0xF4240, so there is nothing to match on.
- The sound bodies (0x003EEA70, 0x004068D0, 0x00407710) and the physics/animation bodies
  (0x001D4250, 0x001D9A20, 0x001D64E0) are explained under their own headers; they are not
  server-side despite their ranks.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    921 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11629 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    396 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS

$ python3 -m unittest discover -s tools/function_names/tests -q
Ran 22 tests in 0.081s
OK
```

`coverage.py --write` after the pass: 632 observed VAs named of 2,871 (22.01%), 921 symbol
rows, reconciliation OK, 230 registry classes unchanged, 2,239 rejected and reviewed.

All four VAs are generated function starts and appear as `named` in the disposition table:

| VA | generated body | disposition |
|---|---|---|
| 0x003E60F0 | `src/recomp/gen/recomp_0048.c:21737` | `named,…localize_find_key_value` |
| 0x003E6230 | `src/recomp/gen/recomp_0048.c:21988` | `named,…localize_key_exists` |
| 0x003FA0D0 | `src/recomp/gen/recomp_0049.c:28964` | `named,…ctexture_container_ctor` |
| 0x00196090 | `src/recomp/gen/recomp_0020.c:23199` | `named,…cmwnd_destructor` |

Files changed:

- `tools/function_names/known_symbols.csv` — four rows appended (921 rows, 7 fields, no
  duplicate VAs or names).
- `pipeline/omarchy-profile-20261203/coverage-20261205.md` — the numbers table, the literal
  denominator and the audit-trail row, so the report-consistency tests still pass.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated by
  `coverage.py --write`.
