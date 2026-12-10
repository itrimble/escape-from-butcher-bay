# Modder's Hook Atlas (`escape-from-butcher-bay`)

This atlas curates **54 high-value `Class::Method` hooks** from `src/recomp_hook_symbols.inc` across six gameplay and engine subsystems.

---

## How Hooking Works in `EfbbModApi v1`

### 1. Target Name Resolution
`api->register_hook(mod_name, symbol_or_va, kind, fn, force)` (via `recomp_hook_resolve()` in `src/recomp_hook.c`) normalizes CamelCase / `Class::Method` strings to lowercase `snake_case` and looks them up in `src/recomp_hook_symbols.inc` (`10,996` entries). Both `"CWClient_Mod::Render_ModifyViewport"` and `"cwclient_mod_render_modify_viewport"` resolve to `0x0022A6D0`; this atlas lists the **exact verbatim `src/recomp_hook_symbols.inc` identifier** so there is zero ambiguity.

### 2. Dispatch: `ICALL` vs. `DIRECT`
- **`ICALL` (48 hooks below):** Dispatched through a vtable or function-pointer call (`RECOMP_ICALL`), which checks `recomp_hook_lookup()` before `src/recomp/gen/`. **These hooks fire out of the box** in `EfbbModApi v1` plugins (`EFBB_HOOK_BEFORE`, `EFBB_HOOK_AFTER`, `EFBB_HOOK_REPLACE`).
- **`DIRECT` (6 hooks below):** Called via direct `RECOMP_ABI_CALL` in `src/recomp/gen/`. They resolve cleanly via `api->resolve_symbol()`, and are included here because of their high gameplay value, **but they will not intercept direct C calls at runtime** unless routed through `recomp_manual.c` or a recompiler dispatch wrapper.

### 3. `EfbbModApi v1` Register & Stack Visibility
Guest functions are invoked as `void (*)(void)` with arguments and returns in x86 runtime globals:
- **Stack arguments (`[esp+4]`, `[esp+8]`, ...):** **Directly readable and writable today** via `api->guest_esp()` + `api->read_guest()` / `api->write_guest()`. For an `EFBB_HOOK_REPLACE` hook, `[esp+4]` on entry is parameter 1 (before `call_original` executes the callee's `ret N`).
- **`this` (`ecx`), register args (`eax`), and return values (`eax` / x87 `st0`):** Currently `EfbbModApi v1` (`src/efbb_mod_api.h`) exposes `guest_esp()`, `current_va()`, `read_guest()`, `write_guest()`, `call_original()`, and `log()`, but **does not yet expose `ecx`, `eax`, or `st0` getters**. Where a hook's primary data is passed in `ecx` or returned in `eax`, the **Safe Read / Override (`EfbbModApi v1`)** column notes whether a v1 plugin can act on stack pointers directly or needs `ecx`/`eax` API expansion (or `recomp_manual.c`).

---

## 1. Camera & Render (10 Hooks — All `ICALL`)

| Target (`src/recomp_hook_symbols.inc`) | Xbox VA | Dispatch | Demangled C++ Signature | Calling Convention / Stack | Safe Read / Override (`EfbbModApi v1`) |
|---|---|---|---|---|---|
| `cwclient_mod_render_get_camera` | `0x00188870` | `ICALL` | `void CWClient_Mod::Render_GetCamera(CMat4Dfp32 &Camera)` | `__thiscall`, `ret 4`; `[esp+4] = CMat4Dfp32*` (`float[16]`) | **Read/Write (proven in `shoulder-cam`, `dutch-angle`):** Call `call_original(va)` then read/modify the 16-float matrix at `[esp+4]` (rows 0–2 = right/forward/up, col 3 or row 3 = translation). HUD untouched. |
| `cwclient_mod_render_modify_viewport` | `0x0022A6D0` | `ICALL` | `void CWClient_Mod::Render_ModifyViewport(CRC_Viewport *pVP)` | `__thiscall`, `ret 4`; `[esp+4] = CRC_Viewport*` (`0x13C` B) | **Read/Write (proven in `zoom-lens`):** Call `call_original(va)` then edit `m_FOV` (`+0x04`), `m_FOVAspect` (`+0x08`), `m_FrontPlane` (`+0x24`), `m_BackPlane` (`+0x28`), and set `m_bDirty` (`+0x54 = 1`). |
| `cwclient_mod_render_set_viewport` | `0x00188850` | `ICALL` | `void CWClient_Mod::Render_SetViewport(CRC_Viewport *pVP)` | `__thiscall`, tail-jmp to `sub_0022AB50` / `+0x52C` (`ret 4`); `[esp+4] = CRC_Viewport*` | **Read/Write:** Intercepts viewport just before `Render_ModifyViewport` and copy into `CWClient_Mod+0x5A4` & `CRenderContextXbox`. |
| `cwclient_mod_render` | `0x001879B0` | `ICALL` | `void CWClient_Mod::Render(CRenderContext *pRC, CImage *pImg, CClipRect &Clip, int Flags)` | `__thiscall`, `ret 16`; `[esp+4]=pRC`, `[esp+8]=pImg`, `[esp+12]=&Clip`, `[esp+16]=Flags` | **Read/Suppress:** Top-level per-client render gate (`CanRenderWorld` -> `Render_World` -> `Render_GUI`). Skipping `call_original` suppresses all 3D + client HUD rendering. |
| `cwclient_mod_render_world` | `0x0022ABD0` | `ICALL` | `void CWClient_Mod::Render_World(CRenderContext *pRC, CMat4Dfp32 *pCam, int Flags)` | `__thiscall`, `ret 12`; `[esp+4]=pRC`, `[esp+8]=pCam`, `[esp+12]=Flags` | **Read/Write:** Modify `[esp+8]` camera matrix right before `CXR_EngineImpl::Engine_Render`, or skip `call_original` to hide 3D world while keeping 2D HUD. |
| `cwclient_mod_render_get_last_render_camera` | `0x0022A6B0` | `ICALL` | `void CWClient_Mod::Render_GetLastRenderCamera(CMat4Dfp32 &Camera)` | `__thiscall`, `ret 4`; `[esp+4] = CMat4Dfp32*` | **Read/Write:** Copies cached `CWClient_Mod+0x564` camera matrix into `[esp+4]`. Safe to inspect or post-process after `call_original`. |
| `cwclient_mod_render_get_last_render_viewport` | `0x0022A7D0` | `ICALL` | `void CWClient_Mod::Render_GetLastRenderViewport(CRC_Viewport &VP)` | `__thiscall`, `ret 4`; `[esp+4] = CRC_Viewport*` | **Read/Write:** Copies cached `CWClient_Mod+0x5A4` (`0x13C` B) into `[esp+4]`. |
| `cxr_engine_impl_engine_render` | `0x0033E6E0` | `ICALL` | `void CXR_EngineImpl::Engine_Render(CRenderContext *pRC, CXR_VBManager *pVBM, ...)` | `__thiscall`, `ret 16`; 4 stack args | **Read/Hook:** Executes the built VBM scene into `CRenderContextXbox`. Safe `BEFORE`/`AFTER` bracket for render timing or scene pass inspection. |
| `cxr_engine_impl_render_light_add_dynamic_light` | `0x0033B5C0` | `ICALL` | `void CXR_EngineImpl::Render_Light_AddDynamicLight(const CXR_Light &Light, int Flags)` | `__thiscall`, `ret 8`; `[esp+4]=CXR_Light*`, `[esp+8]=Flags` | **Read/Write:** Fires for every dynamic scene light (muzzle flashes, eyeshine, torches). Safe to inspect/filter `[esp+4]` before `call_original`. |
| `cdisplay_context_xbox_present` | `0x00243540` | `ICALL` | `void CDisplayContextXbox::Present()` *(PC `CDisplayContext::PageFlip`)* | `__thiscall`, `ret` (0 stack args) | **Frame-end barrier:** Fires once per frame right before `PageFlip` (`0x00400A20`) and NV2A `PCRTC_START` scanout. Safe `BEFORE`/`AFTER` frame boundary hook. |

---

## 2. Player & Movement (10 Hooks — 8 `ICALL`, 2 `DIRECT`)

| Target (`src/recomp_hook_symbols.inc`) | Xbox VA | Dispatch | Demangled C++ Signature | Calling Convention / Stack | Safe Read / Override (`EfbbModApi v1`) |
|---|---|---|---|---|---|
| `cinput_context_xtl_update` | `0x003E7820` | `ICALL` | `void CInputContext_XTL::Update()` *(PC `CInputContextCore::Update()`)* | `__thiscall`, `ret` (0 stack args) | **Frame-start barrier:** Fires once per frame during `CSystemCore::Refresh`. Ideal `AFTER` hook for polling host input or pacing per-frame mod state. |
| `cwclient_mod_net_update_look` | `0x0018BF90` | `ICALL` | `fp32 CWClient_Mod::Net_UpdateLook(fp32 MinDelta)` | `__thiscall`, `ret 4`; `[esp+4]=float`, returns `float` in `st0` | **Read/Write:** Feeds look velocity (`+0x1CD4/+0x1CD8`) into `Con_Look`. Overwrite `[esp+4]` or skip `call_original` to freeze look. |
| `cwclient_mod_con_look` | `0x0018C510` | `ICALL` | `void CWClient_Mod::Con_Look(fp32 dx, fp32 dy)` | `__thiscall`, `ret 8`; `[esp+4]=float dx`, `[esp+8]=float dy` | **Read/Write:** Direct yaw/pitch look delta injection! Modify `[esp+4]`/`[esp+8]` before `call_original` for sensitivity curves, inversion, or recoil. |
| `cwclient_mod_con_look_velocity` | `0x0018C5B0` | `ICALL` | `void CWClient_Mod::Con_LookVelocity(fp32 vx, fp32 vy)` | `__thiscall`, `ret 8`; `[esp+4]=float vx`, `[esp+8]=float vy` | **Read/Write:** Analog stick look rate. Zero `[esp+4]`/`[esp+8]` to suppress stick drift or scale turn speed. |
| `cwclient_mod_con_toggle_crouch` | `0x0018C760` | `ICALL` | `void CWClient_Mod::Con_ToggleCrouch()` | `__thiscall`, `ret` (0 stack args) | **Event hook:** Fires whenever the crouch button toggles `CWClient_Mod+0x1778` bit `0x08`. Skip `call_original` to lock posture. |
| `cwclient_mod_add_move_cmd` | `0x0018C250` | `ICALL` | `void CWClient_Mod::AddMoveCmd()` | `__thiscall`, `ret` (0 stack args) | **Tick hook:** Packages pending client movement commands before `Net_SendControls`. |
| `cwclient_mod_object_get_position` | `0x0020D170` | `ICALL` | `const CVec3Dfp32 &CWClient_Mod::Object_GetPosition(int iObj)` | `__thiscall`, `ret 4`; `[esp+4]=int iObj`, returns `CVec3Dfp32*` in `eax` | **Read:** `[esp+4]` gives the queried `iObj` index; return pointer is in `eax` (needs `eax` getter in future `EfbbModApi` v2). |
| `cwclient_mod_object_force_position_world` | `0x00226C80` | `ICALL` | `void CWClient_Mod::Object_ForcePosition_World(int iObj, const CMat4Dfp32 &Pos)` | `__thiscall`, `ret 8`; `[esp+4]=int iObj`, `[esp+8]=CMat4Dfp32*` | **Read/Write:** Reads `[esp+4]` object index and `[esp+8]` 4x4 transform. Safe to modify `[esp+8]` to clamp/redirect teleportation. |
| `cwobject_character_char_process_control` | `0x001410C0` | `ICALL` | `void CWObject_Character::Char_ProcessControl(const CControlFrame *pCtrl, ...)` | `__thiscall`, `ret 8`; `ecx=CWObject_Character*`, `[esp+4]/[esp+8]=control frame/dt` | **Character control tick:** Processes `ecx` (`ebx = ecx` in `recomp_0017.c:35068`); because `EfbbModApi v1` does not expose `ecx`, plugins needing `CWO_Character_ClientData*` via `guest_esp()` should hook `cwobject_character_on_refresh_server_only` (`0x0013EDF0`, `ICALL`, `[esp+4]=CWO_Character_ClientData*`, `ret 4`, which calls `OnRefresh_Mechanics` `0x00169590` directly). |
| `cwobject_character_phys_toggle_no_clip` | `0x001733D0` | `DIRECT` | `int CWObject_Character::Phys_ToggleNoClip(CWObject_CoreData *pObj)` | `__stdcall`-style, `ret 4`; `[esp+4]=CWObject_CoreData*` | **`[DIRECT]`** Not reached by `RECOMP_ICALL`; requires manual override or dispatch wrapper. Toggles `PhysType` (`0`/`2`) in `pObj+0x164`. |

---

## 3. Combat & Weapons (9 Hooks — 8 `ICALL`, 1 `DIRECT`)

| Target (`src/recomp_hook_symbols.inc`) | Xbox VA | Dispatch | Demangled C++ Signature | Calling Convention / Stack | Safe Read / Override (`EfbbModApi v1`) |
|---|---|---|---|---|---|
| `crpg_object_char_on_process` | `0x000F3720` | `ICALL` | `bool CRPG_Object_Char::OnProcess(CRPG_Object *pParent, int iObject)` | `__thiscall`, `ret 8`; `[esp+4]=CRPG_Object*`, `[esp+8]=int iObj` | **Tick hook:** Runs each RPG tick for character health recovery/children (`CRPG_Object_Char`). |
| `crpg_object_gun_on_activate` | `0x000FFA00` | `ICALL` | `int CRPG_Object_Gun::OnActivate(const CMat4Dfp32 &Mat, CRPG_Object *pRoot, int iObj, int Input)` | `__thiscall`, `ret 16`; `[esp+4]=Mat*`, `[esp+8]=pRoot`, `[esp+12]=iObj`, `[esp+16]=Input` | **Read/Block:** Fires when firing a gun. Skip `call_original` to jam/disable firing, or inspect `[esp+8]` (`CRPG_Object_Char*`) / `[esp+12]` (`iObj`). |
| `crpg_object_gun_reload` | `0x00101300` | `ICALL` | `int CRPG_Object_Gun::Reload(CRPG_Object *pRoot)` | `__thiscall`, `ret 4`; `[esp+4]=CRPG_Object*` | **Read/Block:** Fires on weapon reload; skip `call_original` to cancel reload or inspect `[esp+4]`. |
| `crpg_object_gun_get_ammo` | `0x00101540` | `ICALL` | `int CRPG_Object_Gun::GetAmmo(CRPG_Object *pRoot, int Mode)` | `__thiscall`, `ret 8`; `[esp+4]=CRPG_Object*`, `[esp+8]=int Mode` | **Query hook:** `Mode == 0` returns `m_MagazineAmmo` (`+0x230`), `Mode != 0` returns `m_NumLoadedAmmo` (`+0x1F8`) in `eax`. |
| `crpg_object_gun_set_ammo` | `0x00101560` | `ICALL` | `void CRPG_Object_Gun::SetAmmo(int16 NumAmmo)` | `__thiscall`, `ret 4`; `[esp+4]=int16_t NumAmmo` | **Read/Write:** Overwrite `[esp+4]` before `call_original` (or skip `call_original`) for bottomless-clip / custom ammo consumption. |
| `crpg_object_gun_draw_ammo` | `0x000FE190` | `ICALL` | `int CRPG_Object_Gun::DrawAmmo(int Num, const CMat4Dfp32 &Mat, CRPG_Object *pRoot, int iObj, ...)` | `__thiscall`, `ret 20`; `[esp+4]=int Num`, 5 stack args total | **Read/Write:** Set `[esp+4] = 0` before `call_original` for infinite ammo without touching `SetAmmo`. |
| `crpg_object_gun_perform_melee_attack` | `0x000FFBB0` | `ICALL` | `void CRPG_Object_Gun::PerformMeleeAttack(CRPG_Object *pRoot, int iObj)` | `__thiscall`, `ret 8`; `[esp+4]=CRPG_Object*`, `[esp+8]=int iObj` | **Event/Block:** Fires on gun-butt / melee swing from firearm class. |
| `crpg_object_item_on_pickup` | `0x000F8980` | `ICALL` | `bool CRPG_Object_Item::OnPickup(int iObj, CRPG_Object *pRoot, ...)` | `__thiscall`, `ret 16`; 4 stack args | **Event/Filter:** Fires when an item or weapon is picked up; skip `call_original` to block pickup. |
| `cwobject_character_physics_damage` | `0x0015FBA0` | `DIRECT` | `int CWObject_Character::Physics_Damage(CWObject *pObj, const CWO_DamageMsg &Msg, int ...)` | `__stdcall` static, `ret 12`; `[esp+4]=CWObject*`, `[esp+8]=CWO_DamageMsg*` | **`[DIRECT]`** Not reached by `RECOMP_ICALL`; requires manual override or dispatch wrapper. Central damage handler (`Msg+0x00` damage/flags). |

---

## 4. Stealth / AI / Eyeshine (8 Hooks — 5 `ICALL`, 3 `DIRECT`)

| Target (`src/recomp_hook_symbols.inc`) | Xbox VA | Dispatch | Demangled C++ Signature | Calling Convention / Stack | Safe Read / Override (`EfbbModApi v1`) |
|---|---|---|---|---|---|
| `cai_core_perception_awareness` | `0x000B0490` | `ICALL` | `void CAI_Core::Perception_Awareness(CAI_AgentInfo *pAgent)` | `__thiscall`, `ret 4`; `[esp+4]=CAI_AgentInfo*` | **AI Stealth core:** Evaluates enemy visual/audio awareness of an agent. Safe to inspect `[esp+4]` or skip `call_original` for invisibility/ghost mode. |
| `cai_core_on_look` | `0x000BDB40` | `ICALL` | `void CAI_Core::OnLook(fp32 LookDelta, ...)` | `__thiscall`, `ret 20`; 5 stack args | **AI Aim/Look:** Controls NPC head/body look updates. |
| `cai_core_on_impulse` | `0x000C1070` | `ICALL` | `void CAI_Core::OnImpulse(int Impulse, int iSender, ...)` | `__thiscall`, `ret 20`; `[esp+4]=int Impulse`, `[esp+8]=int iSender` | **AI Events:** Receives script/combat/sound impulses on AI agents. Safe to log or filter by `[esp+4]`. |
| `cai_action_melee_fight_get_estimate` | `0x000EA700` | `ICALL` | `int CAI_Action_MeleeFight::GetEstimate(CAI_AgentInfo *pAgent)` | `__thiscall`, `ret 4`; `[esp+4]=CAI_AgentInfo*` | **AI Combat score:** Utility estimate for NPC melee engagement. |
| `cai_action_watch_on_take_action` | `0x000E5E20` | `ICALL` | `void CAI_Action_Watch::OnTakeAction()` | `__thiscall`, `ret` (0 stack args) | **AI Behavior:** Fires when an AI guard enters/ticks its watch state. |
| `cai_core_set_stealth_tension` | `0x000C9650` | `DIRECT` | `void CAI_Core::SetStealthTension(int Tension, ...)` *(custom regcall)* | Custom regcall: `ecx=CAI_Core*`, `eax=int Tension`, `ret` | **`[DIRECT]`** Not reached by `RECOMP_ICALL`. Sets `CAI_Core+0x364` (`0`=calm..`3`=hostile) and plays `TENSION_*` sound. |
| `cwobject_character_char_evolve_client_effects` | `0x00146560` | `DIRECT` | `void CWObject_Character::Char_EvolveClientEffects(CWObject_CoreData *pObj)` | `__stdcall` static, `ret 4`; `[esp+4]=CWObject_CoreData*` | **`[DIRECT]`** Not reached by `RECOMP_ICALL`. Updates client-side character visual effects (including eyeshine/darkness client FX). |
| `cwobject_character_on_get_anim_state2` | `0x00170B30` | `DIRECT` | `void CWObject_Character::OnGetAnimState2(CXR_AnimState *pAnimState)` | `__thiscall`, `ret 4`; `[esp+4]=CXR_AnimState*` | **`[DIRECT]`** Not reached by `RECOMP_ICALL`. Reads `CWO_Character_ClientData+0x117C` (eyeshine flag) and `+0x678` timer to modulate animation/shader state. |

---

## 5. UI & HUD (9 Hooks — All `ICALL`)

| Target (`src/recomp_hook_symbols.inc`) | Xbox VA | Dispatch | Demangled C++ Signature | Calling Convention / Stack | Safe Read / Override (`EfbbModApi v1`) |
|---|---|---|---|---|---|
| `cwclient_mod_render_gui` | `0x00187D90` | `ICALL` | `void CWClient_Mod::Render_GUI(CRC_Viewport *pViewport)` | `__thiscall`, `ret 4` (`esp += 8`); `[esp+4]=CRC_Viewport*` (`0x13C` B) | **Master 2D HUD gate:** Dispatches borders, envbox, status bar, and health HUD. Note: `EfbbModApi v1` `REPLACE` hooks on `ret N` functions must still call `call_original(va)` to clean up `esp`; suppress HUD drawing by setting `CWClient_Mod+0x1CD0 |= EFBB_WCLIENT_HUD_HIDE` (`0x02`) before `call_original` and restoring afterward. |
| `cwclient_mod_render_status_bar` | `0x0018B6B0` | `ICALL` | `void CWClient_Mod::RenderStatusBar(CRC_Util2D *pUtil2D)` | `__thiscall`, `ret 4`; `[esp+4]=CRC_Util2D*` | **HUD Status/Ammo:** Renders main status bar (`+0x514`) and inventory (`+0x50C`). Skip `call_original` for minimal HUD. |
| `cwclient_mod_render_borders` | `0x00188080` | `ICALL` | `void CWClient_Mod::Render_Borders(CRC_Util2D *pUtil2D, int ...)` | `__thiscall`, `ret 8`; `[esp+4]=CRC_Util2D*`, `[esp+8]=int` | **Letterbox hook:** Renders cinematic black bars; skip `call_original` in `REPLACE` hook to remove cutscene letterbox bars! |
| `cwclient_mod_hide_hud` | `0x00187E10` | `ICALL` | `int CWClient_Mod::HideHud()` | `__thiscall`, `ret` (0 stack args), returns `(m_HudFlags >> 1) & 1` | **Query hook:** Called by HUD pass to check `CWClient_Mod+0x1CD0` bit `0x02`. |
| `cwclient_mod_is_full_screen_gui` | `0x00187900` | `ICALL` | `bool CWClient_Mod::IsFullScreenGUI()` | `__thiscall`, `ret` (0 stack args), returns `al` (`m_spWnd != 0`) | **Query hook:** Checks `CWClient_Mod+0x1784 != 0` (inventory/nano-med/terminal screen open). |
| `cwclient_mod_sb_render_inventory` | `0x00188A40` | `ICALL` | `void CWClient_Mod::SB_RenderInventory()` | `__thiscall`, `ret` (0 stack args) | **Inventory UI:** Fires while fullscreen inventory/objectives screen is active. |
| `cwfront_end_mod_on_render` | `0x001AAA50` | `ICALL` | `void CWFrontEnd_Mod::OnRender(CRC_Util2D *pUtil2D)` | `__thiscall`, `ret 4`; `[esp+4]=CRC_Util2D*` | **Menu UI:** Renders main menu, pause menu, 3D cube, and subtitles. Safe `BEFORE`/`AFTER` hook for menu state detection. |
| `cwfront_end_mod_process_key` | `0x001A8220` | `ICALL` | `bool CWFrontEnd_Mod::ProcessKey(const CScanKey &Key)` | `__thiscall`, `ret 4`; `[esp+4]=CScanKey*` | **Menu input:** Intercepts menu navigation keys before `CMWnd::ProcessKey` (`0x00193E90`). |
| `cwfront_end_mod_set_window` | `0x001A8FB0` | `ICALL` | `void CWFrontEnd_Mod::SetWindow(const CStr &Name, int ...)` | `__thiscall`, `ret 8`; `[esp+4]=CStr*`, `[esp+8]=int` | **Menu transitions:** Fires whenever the frontend switches screens (e.g., pause menu, checkpoints, main menu). |

---

## 6. World & Triggers (8 Hooks — All `ICALL`)

| Target (`src/recomp_hook_symbols.inc`) | Xbox VA | Dispatch | Demangled C++ Signature | Calling Convention / Stack | Safe Read / Override (`EfbbModApi v1`) |
|---|---|---|---|---|---|
| `cgame_context_mod_refresh` | `0x00014120` | `ICALL` | `void CGameContextMod::Refresh()` | `__thiscall`, `ret` (0 stack args) | **Per-frame tick:** Runs once per host frame before render. Ideal heartbeat hook; skips or runs even while paused. |
| `cgame_context_command_change_map` | `0x000258B0` | `ICALL` | `void CGameContext::Command_ChangeMap(const CStr &MapName, ...)` | `__thiscall`, `ret 16`; `[esp+4]=CStr* MapName`, 4 stack args | **Level load trigger:** Fires on map changes (`m_RequestedMapName` at `CGameContext+0x00F8`). |
| `cgame_context_render_all_clients` | `0x000244F0` | `ICALL` | `void CGameContext::RenderAllClients(CRenderContext *pRC, CImage *pImg, CClipRect &Clip, int Flags)` | `__thiscall`, `ret 16`; 4 stack args | **World render gate:** Runs inside `CGameContext::RenderGUI` (`0x00024B90`). Skip `call_original` to freeze/hide 3D world while keeping menus alive. |
| `cwserver_mod_simulate` | `0x0021A300` | `ICALL` | `void CWServer_Mod::Simulate(int *pTickCount)` | `__thiscall`, `ret 4`; `[esp+4]=int*` | **20 Hz simulation tick:** Skip `call_original` (while keeping `CWClient_Mod::Render` running) to implement a **true Photo Mode / world freeze**! |
| `cwserver_mod_world_pause` | `0x0021C910` | `ICALL` | `void CWServer_Mod::World_Pause(bool bPause)` | `__thiscall`, `ret 4`; `[esp+4]=uint8_t bPause` | **Pause event:** Fires when server enters/exits `SERVER_MODE_PAUSE` (`+0x248` bit `0x80`). |
| `cwclient_mod_world_pause` | `0x00221FF0` | `ICALL` | `void CWClient_Mod::World_Pause(bool bPause)` | `__thiscall`, `ret 4`; `[esp+4]=uint8_t bPause` | **Client pause event:** Fires when client enters/exits `WCLIENT_MODE_PAUSE` (`+0x234` bit `0x20`). |
| `cwserver_mod_message_send_to_object` | `0x002128E0` | `ICALL` | `int CWServer_Mod::Message_SendToObject(const CWObject_Message &Msg, int iObj)` | `__thiscall`, `ret 8`; `[esp+4]=CWObject_Message*`, `[esp+8]=int iObj` | **Server message bus:** Intercepts all trigger/script/damage/use messages sent to server objects (`Msg+0x00` = `m_Msg` ID, `[esp+8]` = target `iObj`). |
| `cwclient_mod_client_message_send_to_object` | `0x00220FF0` | `ICALL` | `int CWClient_Mod::ClientMessage_SendToObject(const CWObject_Message &Msg, int iObj)` | `__thiscall`, `ret 8`; `[esp+4]=CWObject_Message*`, `[esp+8]=int iObj` | **Client message bus:** Intercepts HUD/FX/sound client messages (`Msg+0x00` = `m_Msg`, e.g. `0x81` in `RenderStatusBar`). |
