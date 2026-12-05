# Internal function names from the callee set, 5 Dec 2026

The slot tables have run out of reach for the observed set, so this pass ranks the
observed-but-unnamed functions by how many *already named* functions they call and reads
each one against its callee set.

Ranking reproduced exactly as specified (`coverage.load_dumps`, `name_from_profile.load_functions`,
the three committed call-pair tables, `owner()` collapsing a call site into its generated
function, names taken from `known_symbols.csv` as it stood before this pass):

```
13 0x0014A5F0   12 0x003C8220   12 0x001791E0   11 0x00176790   10 0x00173570
 9 0x00161DA0    8 0x001B50E0    8 0x00188D40    8 0x00055EF0    8 0x00051080
 7 0x0020F2F0    7 0x00170B30    7 0x0016C200    7 0x0005CBD0    7 0x00043700
 7 0x00022750    6 0x00181A90    6 0x00062790    6 0x0005D9B0    6 0x0002B9F0
 6 0x000242F0    6 0x00012970    5 0x00315A20    5 0x00149760    5 0x0013F230
 5 0x000188D0    5 0x00013AC0    4 0x00396DD0    4 0x001F0E50    4 0x00184A10
 4 0x001783E0    4 0x001410C0    4 0x00140130    4 0x000398F0    4 0x00031BF0
 3 0x0036F4B0    3 0x00368C20    3 0x0035EA10    3 0x002F47E0    3 0x0022C740
```

Re-running the same script after this pass drops the five rows it named and leaves the
rest in the same order: the head becomes `0x0014A5F0` 13, `0x003C8220` 12, `0x00176790` 11,
`0x00173570` 10, `0x00161DA0` 9.

## Result

| | |
|---|---|
| candidates | 40 |
| named | 5 |
| unresolved, two readings fit | 19 |
| unresolved, mixed subsystems / no owner | 12 |
| already documented unresolved in an earlier report | 4 |

Five names came out with the callee set and the body agreeing on one operation, and four of
those five are confirmed against the 2006 reference body rather than inferred from the callee
names alone. The other thirty-five stay unnamed: a callee set is evidence of a shape, and for
those thirty-five either two operations fit the same shape or the receiver class cannot be
pinned.

## All forty, in rank order

Callees are the named targets only, trimmed to four with an ellipsis.

| # | VA | callees | named callees (first four) | outcome |
|---|---|---|---|---|
| 1 | `0x0014A5F0` | 13 | blend_vec3_pair, cworld_client_core_get_last_snapshot_time, cworld_client_core_registry_get_user, wclient_client_message_send_to_object … | unresolved: reads client mode/time scale/render tick frac and makes 19 virtual calls up to slot `+0x48C` on the local player; an interaction-camera step and a dialogue-camera step both fit |
| 2 | `0x003C8220` | 12 | cwclient_mod_con_look_velocity, cwclient_mod_con_move_forward, cwclient_mod_con_open_game_menu, cwclient_mod_con_press … | unresolved: argument marshaller — pushes 8-byte typed entries and calls the handler pointer in `[ebp+0xC]`; all twelve `con_*` names sit under the one indirect site `0x003C8267`, so they are the handlers its caller passes in, not a choice the body makes |
| 3 | `0x001791E0` | 12 | cworld_client_core_registry_get_user, cxr_engine_impl_get_vc, cxr_engine_impl_get_vcdepth, cxr_engine_impl_render_add_model … | **`cwobject_character_on_client_render`** (high) |
| 4 | `0x00176790` | 11 | cworld_servercore_is_client, cworld_servercore_is_server, cworld_servercore_message_send_to_object, object_flag20_query … | unresolved: called straight from `world_phys_object_move_physical`; it reaches both `is_server` and `is_client` and both the client and the server message dispatchers, so a server-side move step and a client-side predict step both fit |
| 5 | `0x00173570` | 10 | cworld_servercore_message_send_to_object, cworld_servercore_object_get_cd, vec3_add_offset_54, wclient_client_message_send_to_object … | unresolved: the stage below `0x00176790`; collision deflection and anim/step selection both fit the same phys-selection and velocity callee set |
| 6 | `0x00161DA0` | 9 | cworld_servercore_message_send_to_object, cworld_servercore_object_get_cd, world_phys_intersect_line_exclude, world_phys_message_send_to_object_thunk … | unresolved: the seven `world_phys_selection_*` names are the runtime targets of indirect slots, while the body's 30 direct calls are all unnamed helpers; a one-shot shape cast and a persistent selection owner both fit |
| 7 | `0x001B50E0` | 8 | cmwnd_get_font, cube_layout_child_grid_refresh, cwfrontend_mod_cube_render, cwfrontend_mod_cube_set_secondary … | unresolved: already documented (naming-pass-2, rejected for mixed front-end subsystems) |
| 8 | `0x00188D40` | 8 | creference_count_mrtc_get_runtime_class, cwfrontend_mod_mrtc_get_runtime_class, cxr_engine_impl_get_interface, cxr_engine_impl_set_var … | unresolved: already documented (client-block-slots: `CWClient_Mod+0x510`, the 3,655-line inventory renderer) |
| 9 | `0x00055EF0` | 8 | cxr_engine_impl_get_fog_state, cxr_engine_impl_render_add_model, cxr_engine_impl_set_var, wclient_client_message_send_to_object … | unresolved: a model render step (fog state, SetVar, Render_AddModel, camera and viewport) whose object index at `this+0x13E` is resolved through the container helper `0x0002B9F0`; fog-volume render and debug-wire model render both fit |
| 10 | `0x00051080` | 8 | cstr_str, cworld_servercore_game_get_object, cworld_servercore_game_get_object_index, cworld_servercore_message_send_to_object … | unresolved: a message handler switching on the byte at `this+0x20` over six targets, with `game_get_object`/`object_get_cd` on both sides; one switch case per reading |
| 11 | `0x0020F2F0` | 7 | cworld_servercore_game_get_object, cworld_servercore_object_get_cd, cworld_servercore_object_set_dirty, sound_ctx_noop_stub_1arg … | unresolved: `CWServer_Mod`/`CWorld_ServerCore` slot `+0x3B4`, an object pair taken from the containers at `+0x2F0`/`+0x2F8` and message `0xB` sent to one of them; the class declaration does not project, so the slot cannot be read back to a method |
| 12 | `0x00170B30` | 7 | blend_vec3_pair, wclient_client_message_send_to_object, wclient_get_render_tick_frac, wclient_object_get … | unresolved: the dialogue-choice driver (the `cl_selectdialoguechoice %i` string is its own); it sequences several UI and camera updates in one body, so the step it performs is not one operation |
| 13 | `0x0016C200` | 7 | blend_vec3_pair, cworld_servercore_game_get_object_index, cworld_servercore_get_game_tick, cworld_servercore_message_send_to_object … | unresolved: 17.7 KB reached chiefly from `cworld_servercore_message_send_to_object` (30,377 calls) plus 46 recursive ones, so it is a message-handling body; naming it needs the message id, which the body dispatches on |
| 14 | `0x0005CBD0` | 7 | cstr_str, wclient_client_message_send_to_object, wclient_get_game_tick, wclient_get_render_tick_frac … | unresolved: a wire/debug page render — the `TEXT` material, `gui_triangle_draw` and the game tick — reached from the driver `0x00062790`; a page body reads state and draws in one pass, so no verb dominates |
| 15 | `0x00043700` | 7 | cxr_engine_impl_render_light_add_dynamic_light, wclient_client_message_send_to_object, wclient_get_game_tick, wclient_get_interpolate_time … | **`cwobject_dynamiclight_on_client_render_vis`** (high) |
| 16 | `0x00022750` | 7 | cwclient_mod_refresh, cworld_servercore_get_game_tick_real_time, cworld_servercore_net_refresh, cworld_servercore_simulate … | unresolved: a frame tick — a timestamp through `0x0001BB70`, a delta clamped to 0.5 s, then Simulate, Simulate_Ahead, Net_Refresh and the client refresh; the owner (app frame vs. client mod tick) is not settled |
| 17 | `0x00181A90` | 6 | cworld_servercore_is_client, cworld_servercore_is_server, cworld_servercore_message_send_to_object, wclient_client_message_send_to_object … | unresolved: already documented (naming-pass, rejected for mixing server and client subsystems) |
| 18 | `0x00062790` | 6 | cstr_char_at, gui_triangle_draw, wclient_get_game_tick, wclient_get_render_tick_frac … | unresolved: GUI draw driver over `0x0005CBD0` — the 0x280×0x1E0 screen constants, triangle draw and per-character text; text page and menu page both fit |
| 19 | `0x0005D9B0` | 6 | wclient_client_message_send_to_object, wclient_get_game_tick, wclient_player_get_local_object, wclient_sound_multistream_volumes … | unresolved: resolves `SYSTEM`, `SND_VOLUMEMUSIC` and `SND_VOLUMESFX` and applies them through the multistream and channel volume setters, but also sends messages `0x1052`/`0x1087` to objects; a settings apply and a debug volume page both fit, and the shipped message ids are not the reference's |
| 20 | `0x0002B9F0` | 6 | cwres_class_is_precache, cwres_model_custom_file_mrtc_get_runtime_class, cwres_model_custom_mrtc_get_runtime_class, cwres_model_xmd_mrtc_get_runtime_class … | unresolved: a pool accessor (bounds check against `[+0xC]+4`, element from `[+0xC]+0x18`, virtual test at `+0x24`, tail call to the element's `+0x4C`); the resource-class names are the runtime targets of those indirect calls, and the pool's owner is not pinned |
| 21 | `0x000242F0` | 6 | cwclient_mod_render, cworld_servercore_render, wclient_get_game_tick_real_time, wclient_get_time_scale … | unresolved: sits in the render call chain around `cwclient_mod_render`/`cworld_servercore_render`; a frame stage and a per-view stage both fit |
| 22 | `0x00012970` | 6 | cwfrontend_mod_cube_render, cworld_client_core_execute, cworld_servercore_get_game_tick, cworld_servercore_is_loading … | unresolved: the loading/menu screen driver (`GUI_Splash02`, `SYSTEM`, `XFC:HEADINGS`, `cg_clearmenus`); it builds windows, renders the cube and runs the client in one pass |
| 23 | `0x00315A20` | 5 | cxr_engine_impl_get_fog_state, cxr_engine_impl_get_sc, cxr_engine_impl_set_default_attrib, cxr_vboperator_on_operate_finish … | unresolved: a render-context / operator pass (`OnOperateFinish`, `OnTestHWAccelerated`, set default attribute); six callers spread over four render paths, so no single stage name holds |
| 24 | `0x00149760` | 5 | blend_vec3_pair, cworld_servercore_is_client, cworld_servercore_is_server, wclient_object_get … | unresolved: walks the list at `obj+0x184` looking for the `CWO_Character_ClientData` tag at `0x53AB44`, then runs a long server/client path; that first step is a client-data lookup, the rest is not |
| 25 | `0x0013F230` | 5 | cworld_servercore_message_send_to_object, wclient_client_message_send_to_object, world_phys_message_send_to_object, world_phys_message_send_to_object_thunk … | unresolved: three message dispatchers and nothing else named; a send wrapper needs a message id, which the named set does not carry |
| 26 | `0x000188D0` | 5 | cstr_str, cworld_servercore_is_server, cwres_xwresource_get_data_size, cxr_engine_impl_get_fog_state … | unresolved: a resource-size plus fog-plus-render step; the resource class it measures is not pinned |
| 27 | `0x00013AC0` | 5 | cwclient_mod_get_interactive_state, cwclient_mod_is_cutscene, cwclient_mod_mrtc_get_runtime_class, cworld_servercore_is_loading … | unresolved: the network reconnect path — opens `error_reconnect` or `error_reconnect_insta` through `deferredscript`/`deferredscriptgrabscreen` and sets the timer at `+0x1220`; the owner class is not proven (the callers, `0x0001A100` and `0x00014120`, are unnamed) |
| 28 | `0x00396DD0` | 4 | cxr_engine_impl_get_fog_state, cxr_engine_impl_get_varf, cxr_engine_impl_get_vcdepth, sound_ctx_noop_stub_1arg | unresolved: called from `Engine_BuildViewContext`; 35 call sites across the render context, the clip volume and the view context, with no single stage |
| 29 | `0x001F0E50` | 4 | cwres_aganim_list_is_async_loading, cwres_aganim_list_is_loaded, cwres_aganim_list_is_precache, cwres_class_is_precache | **`cworld_datacore_resource_auto_hibernate`** (high) |
| 30 | `0x00184A10` | 4 | world_phys_intersect_world, world_phys_object_get_velocity, world_phys_object_set_rot_velocity, world_phys_object_set_velocity_vec3 | unresolved: already documented (naming-pass-2, rejected for mixing subsystems) |
| 31 | `0x001783E0` | 4 | world_phys_object_set_rotation, world_phys_selection_add_bound_box, world_phys_selection_alloc, world_phys_selection_free | unresolved: walks a packed record (count byte at `+1`, entries rounded up to dwords) into the phys selection and ends in `object_set_rotation`; a collision-shape build and a bound-box query both fit |
| 32 | `0x001410C0` | 4 | cworld_servercore_game_get_object_index, cworld_servercore_message_send_to_object, cworld_servercore_object_get_guid, cworld_servercore_object_get_with_guid | unresolved: a control-message switch on `obj+0x134` bits holding SUMMON (`Failed to summon %s`, `Summon is cheat protected.`), the `__GAMECONTROL__` variable and `gui_night_on`/`gui_night_off`; several commands in one body |
| 33 | `0x00140130` | 4 | cworld_client_core_registry_get_user, wclient_get_game_tick, wclient_object_get_cd, wclient_player_get_local_object | unresolved: a registry flag at `+0x14`, a counter at `+0x20`, the double at `+0x28` and an OR into the byte at `+0x164`; an anim/blend step and a per-frame per-object counter both fit |
| 34 | `0x000398F0` | 4 | cworld_servercore_message_send_to_object, wclient_client_message_send_to_object, world_phys_message_send_to_object, world_phys_message_send_to_object_thunk | unresolved: returns the cached 16-dword block at `hit+0xA8` when the double at `hit+0x10` equals the argument, otherwise sends object message `0x21B`; what 0x21B answers is not established |
| 35 | `0x00031BF0` | 4 | sound_ctx_voice3d_set_occlusion, sound_ctx_voice3d_set_origin, sound_ctx_voice3d_set_velocity, sound_ctx_voice_is_playing | unresolved: the 3D trio plus `Voice_IsPlaying`, a velocity from the position deltas at `+0xD8`/`+0x118` and an occlusion pair at `+0x9C`; two owners fit — the per-object voice update and the tracking-voice update — and both already have names at other addresses (`0x0022CB80`, `0x0022CFF0`) |
| 36 | `0x0036F4B0` | 3 | cxr_engine_impl_get_fog_state, cxr_engine_impl_get_var, cxr_engine_impl_set_default_attrib | unresolved: an engine-global state test (`0x557C54`, `0x557C74`, `0x557C8C`, `0x557C98`) and a model flag byte at `model+0x8A`; the caller `0x00374A70` is unnamed, so the stage is unknown |
| 37 | `0x00368C20` | 3 | cxr_engine_impl_get_fog_state, cxr_engine_impl_get_vbm, cxr_engine_impl_get_vc | **`cxr_model_sky_on_render`** (medium) |
| 38 | `0x0035EA10` | 3 | cxr_engine_impl_get_fog_state, cxr_engine_impl_get_vbm, cxr_engine_impl_get_vc | unresolved: called from `Engine_RenderViewContext`; 21 calls into the render context, the matrices and the clip volume, none of them defining the function |
| 39 | `0x002F47E0` | 3 | copy_block_30, copy_vec3, copy_vec4 | unresolved: a generic array helper — shifts elements through the array's `+8` copy slot in both directions and grows through `+4`; insert and erase are both in the body, and the element copies are only known because the profile caught each instantiation |
| 40 | `0x0022C740` | 3 | cworld_client_core_precache_status, sound_ctx_voice3d_set_min_max_dist, world_phys_object_get_position | **`wclient_sound_play`** (high) |

## The five additions

| VA | name | confidence | what settles it |
|---|---|---|---|
| `0x0022C740` | `wclient_sound_play` | high | `CWorld_ClientCore::Sound_Play` (WClient_Sound.cpp:323). The guards in the body are the reference guards in order: `m_spSound` at `+0x32C`, `m_spMapData` at `+0x210`, `_AttnType != WCLIENT_ATTENUATION_2D` against `m_bSound_PosSet` at `+0x344`, `m_ClientState == WCLIENT_STATE_INGAME`, `Precache_Status()` at `+0x214`; then the wave id, the 2D branch through `0x0022C640`, the 3D branch that sets min/max distance and plays through `CSoundContext_Xbox +0x98`, and `-1` on every rejection. Its only callers are `Sound_At` (`0x0022C470`) and `Net_OnMessage_Sound`. |
| `0x001F0E50` | `cworld_datacore_resource_auto_hibernate` | high | `CWorldDataCore::Resource_AutoHibernate` (WDataCore.cpp:2645). `0x557AA4`+8 is `CDiskUtil::GetCorrupt()` and the body tests it against 3 (`DISKUTIL_STATUS_CORRUPTANY`); the `Clamp01(refresh-hibernate)` scale, the `RoundToInt(0.5 + nRc*dTime)` with the clamp to `nRc` and the floor of 10 are all present, as is `m_iLastHibernate` at `+0x80`, `m_lClasses` at `+0x60` and the `OnHibernate` (+0x34) / `OnRefresh` (+0x30) choice against `m_TouchTime` at `+0x10`. The four `cwres_aganim_list_is_*` callees are the subclass implementations of `IsLoaded`/`IsPrecache`. |
| `0x001791E0` | `cwobject_character_on_client_render` | high | `CWObject_Character::OnClientRender` (WObj_CharRender.cpp:442). The entry tests `(pObj+0x164>>12)&0xF == 4` (`PLAYER_PHYS_NOCLIP`) and `pObj+0x134 & 0x2000000` (`PLAYER_CLIENTFLAGS_BRIEFING`), then reads `NOCHARRENDER` from `Registry_GetUser` and `NOPREDICT` for the local player; `SYSTEM.SURFACECONTEXT` and `ELECTROSHOCK` are the electroshock surface and `Sprite:lasersight` is `RenderLaserDot`. `Render_GetEngine`, `GetVCDepth`, `Render_AddModel` and `Player_GetLocalObject` are all in the callee set. |
| `0x00043700` | `cwobject_dynamiclight_on_client_render_vis` | high | `CWObject_DynamicLight::OnClientRenderVis` (WObj_Lights.cpp:1330). Read order in the body: interpolate the last and current position matrix, ask the parent for `HOOK_GETCURRENTMATRIX` when `GetParent()>0`, gate on point/spot and `CXR_LIGHT_FLAREONLY`, `Render_Light_AddDynamic`, `SceneGraph_Light_LinkDynamic`, `RenderModels`. `wclient_get_interpolate_time`, `world_phys_object_get_parent` and `world_phys_get_scene_graph_instance` are three of its seven named callees. |
| `0x00368C20` | `cxr_model_sky_on_render` | medium | `CXR_Model_Sky +0x04C`. `+0x048` is `CXR_Model::PreRender` (XRClass.h:880) and OnRender is the next virtual in the class, the one `CXR_Model_Sky` overrides next in WSky.cpp:1521; PreRender is the immediately preceding function `0x00368B60`. The body rejects a null anim state then a null engine, builds `CSky_RenderInstanceParamters`, takes `m_pCurrentFogState` and the view-context clip volume, then walks the box faces through OpenFrustrum/ExpandFrustrum and per-face `RenderSky`. The slot position, not the callee set, is what makes it OnRender rather than PreRender. |

## Strongest ten

1. `wclient_sound_play` (`0x0022C740`) — reference body matched guard for guard.
2. `cworld_datacore_resource_auto_hibernate` (`0x001F0E50`) — every arithmetic step of the reference body is in it, including the floor of 10.
3. `cwobject_character_on_client_render` (`0x001791E0`) — three property strings and both early-outs land on one reference function.
4. `cwobject_dynamiclight_on_client_render_vis` (`0x00043700`) — parent-matrix message plus AddDynamic plus scene-graph link, in reference order.
5. `cxr_model_sky_on_render` (`0x00368C20`) — slot arithmetic and body, but the slot is what decides it.
6. `0x00031BF0` (nearest miss) — the callee set is one operation (the 3D voice trio), but two owners fit and both have named siblings.
7. `0x00013AC0` (nearest miss) — the reconnect submenu reads clearly, but its owner class is only inferable from two unnamed callers.
8. `0x002F47E0` (nearest miss) — a real generic array helper, but insert and erase are both in the body.
9. `0x0020F2F0` (nearest miss) — a table slot with a clean object-pair shape, blocked by the unprojectable `CWServer_Mod` declaration order.
10. `0x003C8220` (nearest miss) — a marshaller with a clean shape, blocked because its twelve named callees are its callers' arguments.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 tools/function_names/coverage.py --audit-csv
known_symbols.csv            rows    648 fields 7 short 0 dupe-key 0  ok
known_vtables.csv            rows  11927 fields 5 short 0 dupe-key 0  ok
known_source_slots.csv       rows   1127 fields 7 short 0 dupe-key 0  ok
known_cmwnd_slots.csv        rows     71 fields 7 short 0 dupe-key 0  ok
known_world_slots.csv        rows    275 fields 7 short 0 dupe-key 0  ok
known_classes.csv            rows    230 fields 10 short 0 dupe-key 0  ok
csv audit                      : PASS
```

Coverage after the pass: 367 observed VAs named of 2,871 (12.78%), 648 symbol rows,
reconciliation OK. All five VAs are generated function starts, so no alias inside another
body skews the parser.

Files changed:

- `tools/function_names/known_symbols.csv` — five rows appended.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` — regenerated by
  `coverage.py --write`; only the five rows flip from `rejected/deferred` to `named`.
- `pipeline/omarchy-profile-20261203/class-status-20261205.csv` — regenerated, byte-identical.
- `pipeline/omarchy-profile-20261203/internal-fn-names-20261205.md` — this report.

## What this pass does not settle

- The forty-first candidate and below were not read. The ranking is a queue, not a
  boundary, and the tail of it is mostly the same message and render stages seen at
  lower counts.
- Nothing here labels a vtable slot. `0x0020F2F0` and `0x00188D40` need the class
  declaration order, which `class-status-20261205.csv` still records as not projectable.
- The `0x0005xxxx` block (0x0005CBD0, 0x00062790, 0x0005D9B0) is one debug-wire page
  family; the names would come as a set, together with the page table, not one at a time.
- 0x00184A10, 0x00181A90, 0x001B50E0 and 0x00188D40 were left at their earlier
  rejections rather than re-litigated.
