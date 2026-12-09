# Frame Lifecycle (`escape-from-butcher-bay`)

This document traces the verified per-frame guest execution order of *The Chronicles of Riddick: Escape from Butcher Bay* (Xbox retail `default.xbe`), from host/system input polling through simulation, camera/viewport setup, 3D rendering, 2D HUD/frontend UI, and final NV2A scanout present.

All Xbox guest VAs, vtable slot offsets, and control-flow edges below are verified directly against lifted C in `src/recomp/gen/` and `tools/function_names/known_vtables.csv`. PC Developer's Cut (`System/Win32_x86_SSE2/MSystem.dll`) signatures are noted where they clarify parameter semantics.

---

## High-Level Per-Frame Call Flow

```
CXRealityApp::DoModal (0x0001A320)
 │
 ├─► [1] System & Input Polling
 │    ├─ m_pSystem->Refresh() ──► CSystemWin32::Refresh (0x003E9820)
 │    │                           └─► CSystemCore::Refresh (0x003C6F90)
 │    │                                └─► CInputContext_XTL::Update (0x003E7820, vtable +0x024)
 │    │                                └─► CXTLDevice_Joystick::OnRefresh (0x003E7150)
 │    ├─ CXRealityApp::ProcessInput (0x0001A100)
 │    │   └─► CInputContext_XTL::KeyPressed (0x003DD5C0, +0x034) / GetScanKey (+0x038)
 │    │       └─► CGameContext::ProcessKey (0x00024100)
 │    │            ├─ [menu open] CWFrontEnd_Mod::ProcessKey (0x001A8220) ──► CMWnd::ProcessKey (0x00193E90)
 │    │            └─ [in-game]   CWClient_Mod::ProcessKey (0x0018BF60)   ──► Con_Look / Con_ToggleCrouch / AddMoveCmd
 │    └─ Console refresh (0x003D6800)
 │
 ├─► [2] Game / Server / Client Tick
 │    └─ m_spGameContext->Refresh() ──► CGameContextMod::Refresh (0x00014120, vtable +0x068)
 │        ├─► CGameContext::Refresh (0x00022F10)
 │        │    └─► CGameContext::Simulate (0x00022750)
 │        │         ├─► CWServer_Mod::Net_Refresh (0x00214AA0, +0x294)
 │        │         ├─► CWClient_Mod::Refresh (0x0018C040, +0x3A0)
 │        │         │    ├─► CWClient_Mod::UpdateInGameGui (0x00186C00, +0x504)
 │        │         │    ├─► CWClient_Mod::Net_UpdateLook (0x0018BF90, +0x4FC)
 │        │         │    └─► CWorld_ClientCore::Refresh (0x002224D0)
 │        │         │         └─► Net_GetMsg (+0x420) / Net_OnMessage (+0x388)
 │        │         │             Net_SendClientVars (+0x45C) / Net_SendControls (+0x460)
 │        │         │             Net_UnpackGameFrames (+0x41C)
 │        │         └─► CWServer_Mod::Simulate (0x0021A300, +0x384) [20 Hz, dt = 0.05s]
 │        │              ├─► SimulateOnTickUp (0x0021A2D0, +0x3F4)
 │        │              ├─► Character ticks: Char_ProcessControl (0x001410C0)
 │        │              │                    OnRefresh_ServerOnly (0x0013EDF0)
 │        │              │                    OnRefresh_Mechanics (0x00169590)
 │        │              │                    CRPG_Object_Char::OnProcess (0x000F3720)
 │        │              │                    CAI_Core::Perception_Awareness (0x000B0490)
 │        │              └─► Object_CommitDeferredDestruction (0x00217110, +0x3F0)
 │        └─► CGameContextMod::UpdateControllerStatus (0x00013AC0, +0x048)
 │
 └─► [3] Render & Present
      └─ m_pSystem->Render(0, 0) ──► CSystemWin32::Render (0x003E9700, vtable +0x050)
          ├─► CDisplayContextXbox::GetFrameBuffer (0x00243A30, +0x090)
          └─► CXRealityApp::OnRender (0x000188D0, vtable +0x024)
               ├─► CDisplayContextXbox::GetRenderContext (0x00243A50, +0x098)
               ├─► CDisplayContextXbox::ClearFrameBuffer (0x00243A40, +0x094)
               ├─► CGameContextMod::RenderGUI (0x000137C0, +0x064) ──► CGameContext::RenderGUI (0x00024B90)
               │    │  NOTE: Despite its name, this orchestrates BOTH 3D world and 2D UI!
               │    ├─► [3a] 3D Clients: CGameContext::RenderAllClients (0x000244F0, +0x054)
               │    │    └─► CGameContext::RenderClient (0x000242F0, +0x050)
               │    │         └─► CWClient_Mod::Render (0x001879B0, +0x32C)
               │    │              ├─► CWClient_Mod::Net_UpdateLook (0x0018BF90, +0x4FC)
               │    │              └─► CWorld_ClientCore::Render (0x0022AD70)
               │    │                   ├─► CWClient_Mod::Render_GetCamera (0x00188870, +0x318)
               │    │                   ├─► CWClient_Mod::Render_SetViewport (0x00188850, +0x3F0)
               │    │                   │    └─► CWClient_Mod::Render_ModifyViewport (0x0022A6D0, +0x320)
               │    │                   ├─► CWClient_Mod::Render_World (0x0022ABD0, +0x328)
               │    │                   │    └─► CXR_EngineImpl::VBM_Begin (0x0033B930)
               │    │                   │        Scene models & lights
               │    │                   │        CXR_EngineImpl::Engine_Render (0x0033E6E0)
               │    │                   └─► [3b] 2D In-Game HUD: CWClient_Mod::Render_GUI (0x00187D90, +0x3F4)
               │    │                        ├─► Render_Borders (0x00188080, +0x520)
               │    │                        ├─► EnvBox_CaptureFrame (0x0018BC60, +0x530)
               │    │                        ├─► RenderStatusBar (0x0018B6B0, +0x518)
               │    │                        │    ├─► SB_RenderMainStatus (0x0018B590, +0x514)
               │    │                        │    └─► SB_RenderInventory (0x00188A40, +0x50C)
               │    │                        └─► OnClientRenderHealthHud (0x00188D40, +0x510)
               │    └─► [3c] FrontEnd / Menus: CWFrontEnd_Mod::OnRender (0x001AAA50, +0x04C)
               │         └─► CWFrontEnd::OnRender (0x00202960) / CMWnd::OnPaint (0x003790D0)
               └─► [4] Present: CDisplayContextXbox::Present (0x00243540, vtable +0x060)
                    ├─► CDisplayContext::PageFlip (0x00400A20)
                    └─► present_pushbuffer_callback (0x00241CD0) -> PCRTC_START (0xFD600800)
```

---

## Stage-by-Stage Reference

### Stage 0 — Master Loop: `CXRealityApp::DoModal` (`0x0001A320`)
- **Location:** `src/recomp/gen/recomp_0000.c:23344` (`CXRealityApp` vtable `0x004F02A8` slot `+0x02C`).
- **Role:** Runs the continuous application frame loop. On each iteration:
  1. Polls system subsystems and input (`loc_0001A44C`–`loc_0001A467`).
  2. Advances simulation and client/server state (`loc_0001A4A4`).
  3. Checks `m_spFrontEnd->GetDesktop()` (`loc_0001A4BF`, `recomp_0000.c:23564-23601`); if no desktop menu is active, calls client `+0x234` housekeeping.
  4. Renders and presents the frame (`loc_0001A4F4`, `recomp_0000.c:23604-23611`).

---

### Stage 1 — Input Polling & Key Dispatch
1. **`CSystemWin32::Refresh`** (`0x003E9820`, `CSystemWin32` vtable `+0x054`, `src/recomp/gen/recomp_0048.c:32964`):
   - Called from `CXRealityApp::DoModal` via `m_pSystem->Refresh()` (`recomp_0000.c:23495`).
   - Calls `CSystemCore::Refresh` (`0x003C6F90`, `src/recomp/gen/recomp_0045.c:39296`), which loops over `m_lpSubSystems` (`MEM32(esi + 0x78)`) and invokes `CSubSystem::OnRefresh(0)` (`vtable +0x08` at `recomp_0045.c:39375`).
2. **`CInputContext_XTL::Update`** (`0x003E7820`, `CInputContext_XTL` vtable `+0x024`, `src/recomp/gen/recomp_0048.c:26182`):
   - Polls XTL gamepad/keyboard envelopes and triggers `CXTLDevice_Joystick::OnRefresh` (`0x003E7150`) via registered input devices.
3. **`CXRealityApp::ProcessInput`** (`0x0001A100`, `src/recomp/gen/recomp_0000.c:22951`):
   - Invoked from `DoModal` at `loc_0001A45E` (`recomp_0000.c:23511`) whenever `m_pSystem->m_pInput` (`MEM32(eax + 0x28)`) is non-null.
   - Polls `CInputContext_XTL::KeyPressed` (`+0x034`, `0x003DD5C0`) and `GetScanKey` (`+0x038`) at `recomp_0000.c:23044-23060`.
   - Forwards each key event into **`CGameContext::ProcessKey`** (`0x00024100`, `src/recomp/gen/recomp_0001.c:12463`):
     - If `m_spFrontEnd` (`MEM32(ebp + 0x134)`) handles it, dispatches **`CWFrontEnd_Mod::ProcessKey`** (`0x001A8220`, vtable `+0x038`) -> `CMWnd::ProcessKey` (`0x00193E90`).
     - Otherwise dispatches **`CWClient_Mod::ProcessKey`** (`0x0018BF60`, vtable `+0x39C`, `src/recomp/gen/recomp_0019.c:34550`), which executes bound console commands (`Con_Look` `0x0018C510`, `Con_LookVelocity` `0x0018C5B0`, `Con_ToggleCrouch` `0x0018C760`, `Con_MoveForward` `0x0018C390`, `AddMoveCmd` `0x0018C250`).

---

### Stage 2 — Game, Server & Client Tick (`Refresh` & `Simulate`)
1. **`CGameContextMod::Refresh`** (`0x00014120`, `CGameContextMod` vtable `0x004EFC18` slot `+0x068`, `src/recomp/gen/recomp_0000.c:7863`):
   - Called from `CXRealityApp::DoModal` via `m_spGameContext` (`MEM32(esi + 0x800)`) at `recomp_0000.c:23556`.
   - Calls **`CGameContext::Refresh`** (`0x00022F10`, `src/recomp/gen/recomp_0001.c:9399`), then checks `defer_flags` (`MEM32(esi + 0x1214) & 3`) and calls **`CGameContextMod::UpdateControllerStatus`** (`0x00013AC0`, vtable `+0x048`).
2. **`CGameContext::Simulate`** (`0x00022750`, `src/recomp/gen/recomp_0001.c:8253`):
   - Called from `CGameContext::Refresh` at `recomp_0001.c:9855`.
   - **Server Net Refresh:** calls `CWServer_Mod::Net_Refresh` (`0x00214AA0`, vtable `+0x294`).
   - **Client Refresh (`CWClient_Mod::Refresh`, `0x0018C040`, vtable `+0x3A0`, `src/recomp/gen/recomp_0019.c:34718`):**
     - Calls `CWClient_Mod::UpdateInGameGui` (`0x00186C00`, `+0x504`, `recomp_0019.c:34873`).
     - Calls `CWClient_Mod::Net_UpdateLook` (`0x0018BF90`, `+0x4FC`, `recomp_0019.c:34936`), integrating stick/look velocity (`+0x1CD4/+0x1CD8`) over elapsed time into `Con_Look` (`+0x564`).
     - Calls **`CWorld_ClientCore::Refresh`** (`0x002224D0`, `src/recomp/gen/recomp_0030.c:11581`), which drains incoming messages (`Net_GetMsg` `+0x420` -> `Net_OnMessage` `+0x388`), sends client vars and controls (`Net_SendClientVars` `+0x45C`, `Net_SendControls` `+0x460`), unpacks server snapshots (`Net_UnpackGameFrames` `+0x41C`), and tail-jumps into client simulation (`vtable +0x384` at `recomp_0030.c:11661`).
   - **Server Fixed-Timestep Simulation (`CWServer_Mod::Simulate`, `0x0021A300`, vtable `+0x384`, `src/recomp/gen/recomp_0029.c:33084`):**
     - Runs at **20 Hz** (`GetGameTickTime` `0x00211D50` returns `0.05f` from `0x00518FE8`).
     - Sets frame fraction via `Simulate_SetCurrentLocalFrameFraction` (`0x0021A2B0`, `+0x380`), advances tick via `SimulateOnTickUp` (`0x0021A2D0`, `+0x3F4`, `recomp_0029.c:33647`), and ticks all world objects (`OnRefresh`):
       - Player control & physics: `CWObject_Character::Char_ProcessControl` (`0x001410C0`), `CWObject_Character::OnRefresh_ServerOnly` (`0x0013EDF0`), `CWObject_Character::OnRefresh_Mechanics` (`0x00169590`).
       - RPG/inventory/health regen: `CRPG_Object_Char::OnProcess` (`0x000F3720`).
       - AI perception & tension: `CAI_Core::Perception_Awareness` (`0x000B0490`), `CAI_Core::SetStealthTension` (`0x000C9650`).
     - Flushes deferred destructions (`Object_CommitDeferredDestruction` `0x00217110`, `+0x3F0`, `recomp_0029.c:34389`) and scene-graph linkage (`0x00206610`, `+0x038`, `recomp_0029.c:34396`).

---

### Stage 3 — Render Orchestration (`CSystemWin32::Render` -> `CGameContext::RenderGUI`)
1. **`CSystemWin32::Render`** (`0x003E9700`, `CSystemWin32` vtable `+0x050`, `src/recomp/gen/recomp_0048.c:32604`):
   - Invoked from `DoModal` (`loc_0001A4F4`, `recomp_0000.c:23610`).
   - Checks `IsRendering()` (`+0x04C`, `0x003C4930`), marks render-in-progress (`MEM8(edi + 0x48) = 1`), queries `CDisplayContextXbox::GetFrameBuffer` (`+0x090`, `0x00243A30`), and calls `m_spApp->OnRender(pDC, pImg, Clip)` (`+0x024` at `recomp_0048.c:32753`).
2. **`CXRealityApp::OnRender`** (`0x000188D0`, `CXRealityApp` vtable `+0x024`, `src/recomp/gen/recomp_0000.c:20016`):
   - Acquires `CRenderContextXbox` via `GetRenderContext` (`+0x098`, `0x00243A50`) and clears the framebuffer via `ClearFrameBuffer` (`+0x094`, `0x00243A40`, `recomp_0000.c:20218`).
   - Dispatches `m_spGameContext->RenderGUI(...)` (`CGameContextMod` vtable `+0x064` at `loc_00018F3E`, `recomp_0000.c:20888`) -> **`CGameContextMod::RenderGUI`** (`0x000137C0`, `recomp_0000.c:6160`) -> **`CGameContext::RenderGUI`** (`0x00024B90`, `src/recomp/gen/recomp_0001.c:14121`).
   - **Important Pitfall:** Despite its name, `CGameContext::RenderGUI` (`0x00024B90`) is the **master game-context render entry point**: it draws **both** the 3D world (`RenderAllClients`) and the 2D menu/overlay UI (`CWFrontEnd_Mod::OnRender`).

---

### Stage 4 — Camera, Viewport & 3D World Render
1. **`CGameContext::RenderAllClients`** (`0x000244F0`, `CGameContext` vtable `+0x054`, `src/recomp/gen/recomp_0001.c:13078`):
   - Called from `CGameContext::RenderGUI` at `loc_00024C48` (`recomp_0001.c:14246`).
   - Iterates active clients and calls `CGameContext::RenderClient` (`0x000242F0`, `+0x050`, `recomp_0001.c:12756`) -> **`CWClient_Mod::Render`** (`0x001879B0`, `CWClient_Mod` vtable `+0x32C`, `recomp_0001.c:12878`).
2. **`CWClient_Mod::Render`** (`0x001879B0`, `src/recomp/gen/recomp_0019.c:26680`):
   - Runs `Net_UpdateLook` (`+0x4FC`, `0x0018BF90`, `recomp_0019.c:26967`) for sub-tick camera smoothing, then calls **`CWorld_ClientCore::Render`** (`0x0022AD70`, `recomp_0019.c:27026`).
3. **`CWorld_ClientCore::Render`** (`0x0022AD70`, `src/recomp/gen/recomp_0030.c:36986`):
   - **Gate:** calls `CWClient_Mod::CanRenderWorld` (`+0x3C0`, `0x00186F10`, `recomp_0030.c:37084`).
   - **Camera update:** calls **`CWClient_Mod::Render_GetCamera`** (`0x00188870`, `+0x318`, `recomp_0030.c:37292`) to fill a 16-float `CMat4Dfp32` camera matrix (cached at `CWClient_Mod+0x0564`).
   - **Viewport & projection update:** calls **`CWClient_Mod::Render_SetViewport`** (`0x00188850`, `+0x3F0`, `recomp_0030.c:37469`) -> tail-jumps to `sub_0022AB50` (`recomp_0030.c:36585`) -> calls **`CWClient_Mod::Render_ModifyViewport`** (`0x0022A6D0`, `+0x320`, `recomp_0030.c:36642`), allowing the local player/cutscene to adjust the `0x13C`-byte `CRC_Viewport` before copying it to `CWClient_Mod+0x05A4` and `CRenderContextXbox`.
   - **3D Scene Submission:** calls **`CWClient_Mod::Render_World`** (`0x0022ABD0`, `+0x328`, `recomp_0030.c:37482`; body at `recomp_0030.c:36689`):
     - Acquires `CXR_EngineImpl*` via `Render_GetEngine` (`+0x330`, `0x0022A3E0`).
     - Calls `CXR_EngineImpl::SetEngineTime` (`+0x0C8`, `0x0033F160`), `VBM_Begin` (`+0x0DC`, `0x0033B930`), queues world/character/sky/fog models and dynamic lights (`CWObject_Character::OnClientRender` `0x001791E0`, `CXR_Model_Sky::OnRender` `0x00368C20`, `CXR_Model_BSP2::OnRender2` `0x00363960`, `CXR_Model_TriangleMesh::OnRender` `0x00374A70`, `CXR_EngineImpl::Render_Light_AddDynamicLight` `0x0033B5C0`), and executes **`CXR_EngineImpl::Engine_Render`** (`0x0033E6E0`, `+0x074`) to emit NV2A geometry/shader commands.

---

### Stage 5 — 2D In-Game HUD & FrontEnd Menus
1. **In-Game HUD (`CWClient_Mod::Render_GUI`, `0x00187D90`, `CWClient_Mod` vtable `+0x3F4`):**
   - Called from `CWorld_ClientCore::Render` (`recomp_0030.c:37714`) after `Render_World` finishes.
   - Body (`src/recomp/gen/recomp_0019.c:27062`) dispatches four slots in sequence:
     1. `CWClient_Mod::Render_Borders` (`0x00188080`, `+0x520`) — letterbox / widescreen framing.
     2. `CWClient_Mod::EnvBox_CaptureFrame` (`0x0018BC60`, `+0x530`) — environment map capture when active.
     3. `CWClient_Mod::RenderStatusBar` (`0x0018B6B0`, `+0x518`) — sends client message `0x81` (`recomp_0019.c:33438`), calls `SB_RenderMainStatus` (`0x0018B590`, `+0x514`), and if a fullscreen GUI window (`MEM32(this + 0x1784) != 0`) is open, calls `SB_RenderInventory` (`0x00188A40`, `+0x50C`).
     4. `CWClient_Mod::OnClientRenderHealthHud` (`0x00188D40`, `+0x510`, symbol `cwobject_character_on_client_render_health_hud`) — screen blur/hit-flash and health/status HUD overlay.
2. **FrontEnd Menus (`CWFrontEnd_Mod::OnRender`, `0x001AAA50`, `CWFrontEnd_Mod` vtable `+0x04C`):**
   - Called from `CGameContext::RenderGUI` at `loc_00024C92` (`recomp_0001.c:14308`) when `m_spFrontEnd` (`MEM32(ebx + 0x134)`) has an active desktop window (`MEM32(fe + 0xC) != 0`).
   - Calls `CWFrontEnd::OnRender` (`0x00202960`) -> `CMWnd::OnPaint` (`0x003790D0`), plus `CWFrontEnd_Mod::Cube_Render` (`0x001A9330`, `+0x08C`) for the 3D menu cube.
3. **Loading Screen (`CGameContextMod::RenderLoading`, `0x00012970`):**
   - Called at the end of `CGameContextMod::RenderGUI` (`sub_000137C0`, `recomp_0000.c:6285`) when a map transition/load is active.

---

### Stage 6 — Present & NV2A Scanout
- At the end of `CXRealityApp::OnRender` (`loc_00019D9B`, `src/recomp/gen/recomp_0000.c:22436-22440`), `pDC->Present()` (`CDisplayContextXbox` vtable `+0x060`) invokes **`CDisplayContextXbox::Present`** (`0x00243540`, `src/recomp/gen/recomp_0032.c:22515`):
  1. Calls **`CDisplayContext::PageFlip`** (`0x00400A20`, `src/recomp/gen/recomp_0050.c:12119`).
  2. Calls **`present_pushbuffer_callback`** (`0x00241CD0`), which schedules buffer retirement (`present_enqueue_callback` `0x00241C00`, `present_d3d_kick` `0x002416C0`, `present_retire_callback` `0x00241B70`) writing `PCRTC_START` (`0xFD600800`) to trigger host Metal/GL presentation (`nv2a_pb_present_pcrtc`) while `present_wait_spin` (`0x00242500`) paces vblank.

---

## Modder Quick-Pick: Where to Hook

| Goal | Best Hook Target | Xbox VA | Why Here |
|---|---|---|---|
| Override FOV / aspect / clip planes | `CWClient_Mod::Render_ModifyViewport` | `0x0022A6D0` | Runs right after viewport setup, receives `CRC_Viewport*` at `[esp+4]` before copy to `CRenderContextXbox` |
| Move / roll / offset camera | `CWClient_Mod::Render_GetCamera` | `0x00188870` | Receives `CMat4Dfp32*` at `[esp+4]`; runs before `Render_World` and leaves 2D HUD untouched |
| Inject raw mouse/gyro look or input | `CWClient_Mod::Net_UpdateLook` / `Con_Look` | `0x0018BF90` / `0x0018C510` | Feeds directly into player control look deltas |
| Draw or suppress 2D HUD | `CWClient_Mod::Render_GUI` / `RenderStatusBar` | `0x00187D90` / `0x0018B6B0` | Isolated 2D pass after 3D world and before FrontEnd menus |
| Run per-frame mod logic (20 Hz sim) | `CWServer_Mod::Simulate` | `0x0021A300` | Fixed 20 Hz server tick |
| Run per-frame mod logic (render rate) | `CGameContextMod::Refresh` | `0x00014120` | Runs once per host frame before render |
