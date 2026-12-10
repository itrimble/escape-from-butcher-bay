# Core Struct Offsets (`escape-from-butcher-bay`)

All byte offsets in the verified tables below are **directly proven from Xbox retail lifted C** (`src/recomp/gen/`) and host runtime verification (`src/warp_probe.c`, `mods/*`). PC Developer's Cut (March 2005) binaries (`System/Win32_x86_SSE2/MSystem.dll`, `Content/GameClasses_Win32_x86_SSE2.dll`) were used to accelerate symbol semantics and measure **PC-vs-Xbox struct drift**. Never assume PC offsets match Xbox without checking the drift column.

---

## 1. Player / Entity Base: `CWObject_CoreData` & `CWObject_Character`

`CWObject_CoreData` is the shared base for server `CWObject` and client `CWObject_Client`. `CWObject_Character` adds server-side RPG/AI/flag fields.

| Offset | Type | Size | Field / Semantics | Xbox Proof (`src/recomp/gen/`) | PC-vs-Xbox Drift |
|---|---|---|---|---|---|
| `+0x0044` | `float[4]` (`CAxisRotfp32`) | 16 B | `m_Velocity.m_Rot` (angular velocity axis + angle) | `Object_GetRotVelocity` `0x0020D210` (`recomp_0028.c:34119`), `OnRefresh_ServerOnly` `0x0013EDF0` (`recomp_0017.c:31520-31527`) | — |
| `+0x0054` | `float[3]` (`CVec3Dfp32`) | 12 B | `m_Velocity.m_Move` (linear velocity `vx, vy, vz`) | `Object_GetVelocity` `0x0020D1D0` (`recomp_0028.c:34033`) | — |
| `+0x0068` | `float[16]` (`CMat4Dfp32`) | 64 B | `m_LastPos` (previous-tick 4x4 transform matrix) | `Object_ForcePosition` `0x00226C00` (`recomp_0030.c:25757-25758`) | — |
| `+0x00A8` | `float[16]` (`CMat4Dfp32`) | 64 B | `m_Pos` (current 4x4 world transform matrix) | `Object_GetPositionMatrix` `0x0020D1A0` (`recomp_0028.c:33984`) | — |
| `+0x00D8` | `float[3]` (`CVec3Dfp32`) | 12 B | `m_Pos.k[3][0..2]` = world position `(x, y, z)` (`0xA8 + 0x30`) | `Object_GetPosition` `0x0020D170` (`recomp_0028.c:33934`), `Char_SetPhysics` `0x00172D20` (`recomp_0018.c:76610-76612`) | — |
| `+0x0134` | `uint32_t` | 4 B | `m_ClientFlags` (`0x04000000` = cutscene active; `0x10000000` checked on server refresh) | `CWClient_Mod::IsCutscene` `0x00187910` (`recomp_0019.c:26543`), `OnRefresh_ServerOnly` (`recomp_0017.c:31271`) | — |
| `+0x0138` | `uint32_t` | 4 B | `m_iClass` (runtime class index; non-zero on active objects) | `Object_GetCD` `0x00226540` (`recomp_0030.c:24478`) | — |
| `+0x013C` | `uint16_t` | 2 B | `m_iObject` (object pool index; non-zero check in `Object_GetCD`) | `Object_GetCD` `0x00226540` (`recomp_0030.c:24472`), `sub_0021B130` (`recomp_0029.c:36898`) | — |
| `+0x0164` | `uint32_t` | 4 B | `m_Data[1]` packed character state: **`(val >> 12) & 0xF` = `PhysType`** (`0`=Stand, `1`=Crouch, `2`=NoClip, `3`=Dead, `4`=Ladder/special, `5`=Dead/Spectator); `val & 0xF00` = alive/active mask | `Phys_ToggleNoClip` `0x001733D0` (`recomp_0018.c:77046-77051`), `Char_SetPhysics` `0x00172D20` (`recomp_0018.c:76163-76168`, jump table `0x00173398`), `Char_ProcessControl` `0x001410C0` (`recomp_0017.c:37173`) | — |
| `+0x0184` | `uint32_t` (ptr) | 4 B | `m_lspClientObj[0]` -> **`CWO_Character_ClientData*`** | RTTI check vs `0x53AB44` in `GetClientData` `0x00151630` (`recomp_0018.c:1328`), `Phys_ToggleNoClip` (`recomp_0018.c:77001`), `Char_ProcessControl` (`recomp_0017.c:35083`) | — |
| `+0x01D0` | `uint32_t` (ptr) | 4 B | `m_pWServer` (`CWorld_Server*`, server-side `CWObject_Character`) | `Phys_ToggleNoClip` (`recomp_0018.c:77060`), `OnRefresh_ServerOnly` (`recomp_0017.c:31351`), `Char_ProcessControl` (`recomp_0017.c:37205`) | — |
| `+0x01E4` | `uint32_t` (ptr) | 4 B | `m_spRPGObject` -> **`CRPG_Object_Char*`** (server-side) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:53829,53856,54002`), `sub_00167790` (`recomp_0018.c:50025`) | — |
| `+0x01FC` | `uint32_t` | 4 B | `m_CharFlags` (`0x00100000` = `NONIGHTVISION` disables eyeshine; `0x00800000` toggled in `Char_ProcessControl`) | `CWObject_Character::OnEvalKey` `0x00153700` (`recomp_0018.c:7340-7354`), `Char_ProcessControl` (`recomp_0017.c:37167,37244`) | **0 B drift** (`GameClasses_Win32_x86_SSE2.dll` `0x1014DD32` also writes `[ebx+0x1FC] \|= 0x100000`) |
| `+0x03B4` | `int32_t` | 4 B | `m_StealthAbilityTicks` (`ABILITY_STEALTH` current) | `CWObject_Character::OnEvalKey` `0x00153700` (`recomp_0018.c:10096-10112`) | **+4 B on Xbox** (PC `GameClasses_Win32_x86_SSE2.dll` `0x1014F458` writes `+0x3B0`) |
| `+0x03B8` | `int32_t` | 4 B | `m_StealthAbilityMaxTicks` (`ABILITY_STEALTH` max) | `CWObject_Character::OnEvalKey` `0x00153700` (`recomp_0018.c:10113`) | **+4 B on Xbox** (PC writes `+0x3B4`) |
| `+0x0410` | `uint32_t` (ptr) | 4 B | `m_spAI` -> **`CAI_Core*`** (server-side AI controller) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:53913`), `sub_0015B690` (`recomp_0018.c:25998`) | — |

---

## 2. Character Replicated Client Data: `CWO_Character_ClientData` (`*(CWObject+0x184)`)

Accessible on both client and server via `CWObject+0x184` (guarded by `CWObject_Character::GetClientData` `0x00151630` RTTI check against `0x53AB44`). When writing replicated fields from a mod, OR the matching bit into `m_DirtyMask` (`+0x000C`) so AutoVar state stays coherent.

| Offset | Type | Size | Field / Semantics | Xbox Proof (`src/recomp/gen/`) | PC-vs-Xbox Drift |
|---|---|---|---|---|---|
| `+0x000C` | `uint32_t` | 4 B | `m_DirtyMask` (`0x0001`=health, `0x0010`=item ammo, `0x0080`=item flags, `0x0800`=stealth visibility, `0x4000`=extra flags, `0x8000`=max health / eyeshine / backplane) | `OnRefresh_Mechanics` (`recomp_0018.c:53852,53879,53936,54630,54672`), `Char_ProcessControl` (`recomp_0017.c:37197,37277`) | — |
| `+0x0024` | `float` | 4 B | `m_Control_DeltaTime` | `Char_ProcessControl` `0x001410C0` (`recomp_0017.c:35415,35755`) | — |
| `+0x01E8` | `float` | 4 B | `m_Control_Look[0]` (roll, turns `[0..1)`) | `Char_ProcessControl` (`0x01EC`/`0x01F0` neighbor) | — |
| `+0x01EC` | `float` | 4 B | `m_Control_Look[1]` (**pitch** in turns, `1.0f = 360°`, clamped to `[-0.249f, +0.249f]`) | `Char_ProcessControl` `0x001410C0` (`recomp_0017.c:35564-35579`, `0x519290=-0.249f`, `0x51928C=+0.249f`) | — |
| `+0x01F0` | `float` | 4 B | `m_Control_Look[2]` (**yaw** in turns, `1.0f = 360°`, wrapped `[0.0f, 1.0f)`) | `Char_ProcessControl` `0x001410C0` (`recomp_0017.c:35691-35700`) | — |
| `+0x01F4` | `uint32_t` | 4 B | `m_Control_Press` (live control bits: `0x01`=Jump, `0x08`=Crouch) | `OnRefresh_ServerOnly` `0x0013EDF0` (`recomp_0017.c:31380,31472`) | — |
| `+0x090C` | `uint8_t` | 1 B | **`m_Health`** (replicated `0..255` health, synced from `CRPG_Object_Char` `m_lAttrib[0]`) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:53829-53852`) | — |
| `+0x0910` | `uint8_t` | 1 B | **`m_Phys_Flags`** (posture/movement flags; bits `0x02, 0x08, 0x40, 0x80` tested in physics/crouch) | `Phys_GetUserAccelleration` `0x00173570` (`recomp_0018.c:77375,77441,77731`), `Char_SetPhysics` (`recomp_0018.c:76243,76280,76820`) | — |
| `+0x099C` | `int16_t` | 2 B | **`m_Item0_Num`** (replicated primary active weapon ammo) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:54615-54630`) | — |
| `+0x099E` | `int16_t` | 2 B | **`m_Item1_Num`** (replicated secondary item/ammo count) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:54683-54692`) | — |
| `+0x0A40` | `uint8_t` | 1 B | **`m_Item0_Flags`** (primary active weapon flags; `0` = unarmed) | `sub_00167790` (`recomp_0018.c:50099,50282`), `OnRefresh_Mechanics` (`recomp_0018.c:54670`) | — |
| `+0x0A42`..`+0x0A48` | `int16_t[4]` | 8 B | **`m_Item0_Model[0..3]`** (active primary weapon model resource indices) | `sub_00167790` (`recomp_0018.c:50105-50154`) | — |
| `+0x0AC8` | `uint8_t` | 1 B | **`m_Item1_Flags`** (secondary item flags) | `sub_00167790` (`recomp_0018.c:50191,50321`), `OnRefresh_Mechanics` (`recomp_0018.c:54732`) | — |
| `+0x0ACA`..`+0x0AD0` | `int16_t[4]` | 8 B | **`m_Item1_Model[0..3]`** (secondary item model resource indices) | `sub_00167790` (`recomp_0018.c:50197-50243`) | — |
| `+0x0B50` | `int16_t` | 2 B | **`m_Money`** (inventory item type `0x124` count) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:54025-54077`) | — |
| `+0x0B78` | `uint8_t` | 1 B | **`m_StealthVisibility` / `m_LightIntensity`** (`0..255` stealth light exposure, scaled `255.0f` from `CAI_Core` vtable `+0x150`) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:53902-53936`, `0x4EE5DC=255.0f`) | — |
| `+0x0C04` | `uint32_t` | 4 B | **`m_ExtraFlags`** (`0x00010000`, `0x00400000`, `0x00800000` look-clamp flag) | `Char_ProcessControl` (`recomp_0017.c:35822,36506,37249-37273`), `Phys_GetUserAccelleration` (`recomp_0018.c:77466`) | — |
| `+0x0C50` | `uint8_t` | 1 B | **`m_MaxHealth`** (replicated `0..255` max health, synced from `CRPG_Object_Char` `m_lAttrib[1]`) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c:53856-53879`) | — |
| `+0x0C52` | `uint8_t` | 1 B | **`m_Phys_Width`** (collision half-width) | `Char_SetPhysics` `0x00172D20` (`recomp_0018.c:76417,76462`) | — |
| `+0x0C53` | `uint8_t` | 1 B | **`m_Phys_Height`** (standing collision height) | `Char_SetPhysics` `0x00172D20` (`recomp_0018.c:76416`) | — |
| `+0x0C54` | `uint8_t` | 1 B | **`m_Phys_HeightCrouch`** (crouching collision height) | `Char_SetPhysics` `0x00172D20` (`recomp_0018.c:76461`) | — |
| `+0x0C6E` | `int16_t` | 2 B | **`m_iPlayer`** (`-1` / `0xFFFF` = NPC, `>= 0` = player index) | `OnRefresh_Mechanics` `0x00169590` (`recomp_0018.c`) | — |
| `+0x0D74` | `float` | 4 B | **`m_BackPlane`** (per-character far clip plane) | `CWObject_Character::OnEvalKey` `0x00153700` (`recomp_0018.c:7385-7395`) | — |
| `+0x117C` | `uint8_t` | 1 B | **`m_NightvisionEnabled`** (**Eyeshine toggle**: `0`=off, `1`=on; triggers `"gui_night_on"` / `"gui_night_off"`) | `Char_ProcessControl` `0x001410C0` (`recomp_0017.c:37183-37239`), `sub_0014E5C0` (`recomp_0017.c:57395`), `OnGetAnimState2` `0x00170B30` (`recomp_0018.c:71728`) | **-0x40 B (-64 B) on Xbox** (PC `GameClasses_Win32_x86_SSE2.dll` `0x10139A14` uses `+0x11BC`) |

---

## 3. RPG, Weapons & AI Sub-Objects

### `CRPG_Object_Char` (`*(CWObject_Character+0x1E4)`)
| Offset | Type | Size | Field / Semantics | Xbox Proof (`src/recomp/gen/`) | PC-vs-Xbox Drift |
|---|---|---|---|---|---|
| `+0x0018` | `uint32_t` (ptr) | 4 B | `m_lspChildren` (`TArray<CRPG_Object*>`; length at `[+0x18]+0x04`, elements at `[+0x18]+0x18`) | `CRPG_Object_Char::OnProcess` `0x000F3720` (`recomp_0013.c:43860-43884`) | — |
| `+0x0020` | `uint32_t` (ptr) | 4 B | `m_lAttrib` (`TThinArray<int16_t>`; data ptr at `[+0x20]+0x18`) | `OnRefresh_Mechanics` (`recomp_0018.c:53830`), `sub_000F3C10` (`recomp_0013.c:44781`) | **0 B drift** (`GameClasses_Win32_x86_SSE2.dll` `0x100E9D8A` reads `[esi+0x20]`) |
| `([+0x20]+0x18) + 0x00` | `int16_t` | 2 B | **`ATTRIB_HEALTH`** (server authoritative health) | `CRPG_Object_Char::OnProcess` (`recomp_0013.c:43939-43951`), `OnRefresh_Mechanics` (`recomp_0018.c:53832`) | — |
| `([+0x20]+0x18) + 0x02` | `int16_t` | 2 B | **`ATTRIB_MAXHEALTH`** (server authoritative max health) | `sub_000F3C10` (`recomp_0013.c:44786-44791`), `OnRefresh_Mechanics` (`recomp_0018.c:53859`) | — |
| `([+0x20]+0x18) + 0x08` | `int16_t` | 2 B | Stamina / regen counter | `CRPG_Object_Char::OnProcess` (`recomp_0013.c:43912-43936`) | — |
| `([+0x20]+0x18) + 0x0A` | `int16_t` | 2 B | Health recovery delay counter | `CRPG_Object_Char::OnProcess` (`recomp_0013.c:43964`) | — |
| `+0x0054` | `int32_t` | 4 B | `MANAREG_DELAY` | `CRPG_Object_Char::OnEvalKey` `0x000F3800` (`recomp_0013.c:44378`) | — |
| `+0x005C` | `int32_t` | 4 B | `MANAREG_AMOUNT` | `CRPG_Object_Char::OnEvalKey` `0x000F3800` (`recomp_0013.c:44418`) | — |
| `+0x0060` | `int32_t` | 4 B | `MANAREG_RATE` | `CRPG_Object_Char::OnEvalKey` `0x000F3800` (`recomp_0013.c:44398`) | — |
| `+0x006C` | `int32_t` | 4 B | `HEALTHRECOVERYDELAY_TICKS` | `CRPG_Object_Char::OnEvalKey` `0x000F3800` (`recomp_0013.c:44436`) | — |

### `CRPG_Object_Item` & `CRPG_Object_Gun`
| Offset | Type | Size | Field / Semantics | Xbox Proof (`src/recomp/gen/`) |
|---|---|---|---|---|
| `+0x006C..+0x0078` | `int16_t` (stride 4) | 16 B | `m_Model[0..3]` at `+0x6C, +0x70, +0x74, +0x78` | `sub_00167790` (`recomp_0018.c:50105-50144`) |
| `+0x012C` | `int32_t` | 4 B | `m_NumItems` (item / fallback ammo count) | `CRPG_Object_Item::GetAmmo` `0x000F8D90` (`recomp_0014.c:11225`), `OnRefresh_Mechanics` (`recomp_0018.c:54068`) |
| `+0x014C` | `uint8_t` | 1 B | `m_Flags` (synced to `CWO_Character_ClientData+0xA40/+0xAC8`) | `OnRefresh_Mechanics` (`recomp_0018.c:54650,54713`) |
| `+0x01F8` | `int16_t` | 2 B | `m_NumLoadedAmmo` (`CRPG_Object_Gun` loaded magazine count) | `CRPG_Object_Gun::GetAmmo` `0x00101540` (`recomp_0014.c:31801`), `SetAmmo` `0x00101560` (`recomp_0014.c:31820`) |
| `+0x0230` | `int32_t` | 4 B | `m_MagazineAmmo` / `m_ExtraAmmo` (`CRPG_Object_Gun` reserve/clip capacity) | `CRPG_Object_Gun::GetAmmo` `0x00101540` (`recomp_0014.c:31796`), `NeedReload` `0x001012D0` (`recomp_0014.c:31325`) |

### `CAI_Core` (`*(CWObject_Character+0x410)`)
| Offset | Type | Size | Field / Semantics | Xbox Proof (`src/recomp/gen/`) |
|---|---|---|---|---|
| `+0x0364` | `int32_t` | 4 B | `m_StealthTension` (`0`=calm, `1`=scanning, `2`=wary, `3`=hostile) | `CAI_Core::SetStealthTension` `0x000C9650` (`recomp_0011.c:53347,53377`) |
| `+0x0368` | `int32_t` | 4 B | `m_StealthTensionTick` (game tick of last tension update) | `CAI_Core::SetStealthTension` `0x000C9650` (`recomp_0011.c:53356,53378`) |

---

## 4. Camera & Viewport (`CRC_Viewport` & `CMat4Dfp32`)

### `CRC_Viewport` (`sizeof == 0x13C` bytes)
Verified **byte-for-byte identical (0 B drift)** between PC `System/Win32_x86_SSE2/MSystem.dll` exports and Xbox `sub_003BD970` (ctor), `sub_003BDA20` (`Update`), `sub_003BE0F0` (`SetView`), `sub_003BE260` (`SphereInView`), `CWClient_Mod::Render_ModifyViewport` (`0x0022A6D0`), and `CWClient_Mod::Render_GetLastRenderViewport` (`0x0022A7D0`).

| Offset | Type | Size | Field / Semantics | Xbox Proof | PC-vs-Xbox Drift |
|---|---|---|---|---|---|
| `+0x000` | `int32_t` | 4 B | `m_bOrtho` (`0`=perspective, `1`=ortho) | `sub_003BD970` (`recomp_0045.c`) | 0 B |
| `+0x004` | `float` | 4 B | `m_FOV` (horizontal FOV in degrees, default `90.0f`, clamped `[0.1f, 179.0f]`) | `sub_003BD970`, `sub_003BDA20` | 0 B (`?GetFOV@CRC_Viewport` `[ecx+4]`) |
| `+0x008` | `float` | 4 B | `m_FOVAspect` (default `1.3333334f` = 4:3) | `sub_003BD970` (`0x5193F0`) | 0 B (`?GetFOVAspect@CRC_Viewport` `[ecx+8]`) |
| `+0x00C` | `float` | 4 B | `m_Scale` (ortho scale, default `1.0f`) | `sub_003BD970` (`0x518EF8`) | 0 B (`?GetScale@CRC_Viewport` `[esi+0xC]`) |
| `+0x010` | `float` | 4 B | `m_AspectRatio` (pixel aspect ratio, default `1.0f`) | `sub_003BD970` | 0 B (`?GetAspectRatio@CRC_Viewport` `[ecx+0x10]`) |
| `+0x014` | `float` | 4 B | `m_PixelAspectX` (default `1.0f`) | `sub_003BD970` | 0 B |
| `+0x018` | `float` | 4 B | `m_PixelAspectY` (default `1.0f`) | `sub_003BD970` | 0 B |
| `+0x01C` | `float` | 4 B | `m_xScale` (computed by `Update`) | `sub_003BDA20` | 0 B (`?GetXScale@CRC_Viewport` `[esi+0x1C]`) |
| `+0x020` | `float` | 4 B | `m_yScale` (computed by `Update`) | `sub_003BDA20` | 0 B (`?GetYScale@CRC_Viewport` `[esi+0x20]`) |
| `+0x024` | `float` | 4 B | `m_FrontPlane` (near plane, default `4.0f`) | `sub_003BD970` (`0x5191DC`), `sub_003BE260` | 0 B (`?GetFrontPlane@CRC_Viewport` `[ecx+0x24]`) |
| `+0x028` | `float` | 4 B | `m_BackPlane` (far plane, default `2048.0f`) | `sub_003BD970` (`0x519090`), `sub_003BE260` | 0 B (`?GetBackPlane@CRC_Viewport` `[ecx+0x28]`) |
| `+0x02C` | `int32_t[6]` | 24 B | `m_Clip` (`CClipRect`) | `sub_003BE0F0` | 0 B (`?GetViewClip@CRC_Viewport` `ecx+0x2C`) |
| `+0x044` | `int32_t[4]` | 16 B | `m_Rect` (`CRct`: `x0, y0, x1, y1`) | `sub_003BE0F0` | 0 B (`?GetViewRect@CRC_Viewport` `ecx+0x44`) |
| `+0x054` | `uint8_t` | 1 B | `m_bDirty` (`1` forces projection/frustum rebuild in `Update` `0x003BDA20`) | `sub_003BDA20`, `sub_003BE0F0` | 0 B (`?SetFOV` writes `byte ptr [ecx+0x54], 1`) |
| `+0x058` | `float[16]` | 64 B | `m_ProjectionMatrix` (`CMat4Dfp32`) | `sub_003BDA20` | 0 B (`?GetProjectionMatrix` `esi+0x58`) |
| `+0x098` | `int32_t` | 4 B | `m_nViewVertices` | `sub_003BDA20` | 0 B (`?GetNumViewVertices` `[esi+0x98]`) |
| `+0x09C` | `float[24]` | 96 B | `m_ViewVertices[8]` (`CVec3Dfp32[8]`) | `sub_003BDA20` | 0 B (`?GetViewVertices` `esi+0x9C`) |
| `+0x0FC` | `float[16]` | 64 B | `m_ViewPlanes[4]` (`CPlane3Dfp32[4]` at `+0xFC, +0x10C, +0x11C, +0x12C`) | `sub_003BE260` | 0 B (`?GetViewPlanes` `esi+0xFC`) |

### Camera Matrix (`CMat4Dfp32`, 64 bytes = `float[16]`)
Produced by `CWClient_Mod::Render_GetCamera` (`0x00188870`) into `[esp+4]` and cached at `CWClient_Mod+0x0564` (`Render_GetLastRenderCamera` `0x0022A6B0`). Verified by `mods/dutch-angle/dutch_angle.c` and `mods/shoulder-cam/shoulder_cam.c`:
- **View-matrix form (default gameplay):** rows 0/1/2 (`m[0..2]`, `m[4..6]`, `m[8..10]`) are right, forward, and up basis vectors; eye translation sits in column 3 (`m[3], m[7], m[11]`), and row 3 (`m[12..15]`) is `(0, 0, 0, 1)`.
- **Camera-to-world form:** translation sits in row 3 (`m[12], m[13], m[14]`) with column 3 `(0, 0, 0, 1)`.

---

## 5. World / Session State

### `CGameContext` & `CGameContextMod`
| Offset | Type | Size | Field / Semantics | Xbox Proof |
|---|---|---|---|---|
| `+0x0084` | `uint32_t` | 4 B | `m_Flags` (session/world flags) | `Command_ChangeMap` `0x000258B0`, `src/warp_probe.c:129` |
| `+0x00F8` | `CStr` (data ptr at `+0x00FC`) | 8 B | `m_RequestedMapName` (next map to load; `CStr` data has 2-byte header: `(flags & 0xA000)==0` -> ASCII at `+2`, `(flags & 0x8000)` -> UTF-16 at `+2`) | `Command_ChangeMap` `0x000258B0`, `src/warp_probe.c:131,227-244` |
| `+0x0100` | `CStr` (data ptr at `+0x0104`) | 8 B | `m_CurrentMapName` (active level name) | `src/warp_probe.c:132` |
| `+0x0128` | `uint32_t` (ptr) | 4 B | `m_spWServer` -> **`CWServer_Mod*`** | `CGameContext::Simulate` `0x00022750` (`recomp_0001.c:8321,8361,8450`) |
| `+0x0130` | `uint32_t` (ptr) | 4 B | `m_lspWClients` (`TArray<CWClient_Mod*>`: count at `[+0x130]+0x04`, ptrs at `[+0x130]+0x18`) | `CGameContext::GetCurrentClient` `0x000225F0` (`recomp_0001.c:7931-7954`) |
| `+0x0134` | `uint32_t` (ptr) | 4 B | `m_spFrontEnd` -> **`CWFrontEnd_Mod*`** | `CGameContext::RenderGUI` (`recomp_0001.c:14250`), `CXRealityApp::DoModal` (`recomp_0000.c:23565`) |
| `+0x1214` | `uint32_t` | 4 B | `m_DeferFlags` (`CGameContextMod` bits `0..1` deferred actions) | `CGameContextMod::Refresh` `0x00014120` (`recomp_0000.c:7903,7987`) |

### `CWClient_Mod` / `CWorld_ClientCore`
| Offset | Type | Size | Field / Semantics | Xbox Proof (`src/recomp/gen/`) |
|---|---|---|---|---|
| `+0x0234` | `uint32_t` | 4 B | `m_ClientMode` (bit `0x20` = **`WCLIENT_MODE_PAUSE`**) | `GetClientMode` `0x0018EAA0` (`recomp_0020.c:1117`), `World_Pause` `0x00221FF0` (`recomp_0030.c:10698,10735`) |
| `+0x0238` | `uint32_t` | 4 B | `m_ClientState` (`3` = `WCLIENT_STATE_INGAME`) | `GetClientState` `0x0018EA90` (`recomp_0020.c:1100`), `Render_GetCamera` (`recomp_0019.c:28536`) |
| `+0x0248` | `int32_t` | 4 B | `m_iLocalPlayerObj` (local player object index) | `Player_GetLocalObject` `0x00220EC0` (`recomp_0030.c:7742`) |
| `+0x024C` | `int32_t` | 4 B | `m_iGameObj` (game-mode object index) | `Game_GetObjectIndex` `0x00220ED0` (`recomp_0030.c:7759`) |
| `+0x0564` | `float[16]` | 64 B | `m_LastRenderCamera` (`CMat4Dfp32`) | `Render_GetLastRenderCamera` `0x0022A6B0` (`recomp_0030.c:35959`) |
| `+0x05A4` | `CRC_Viewport` | 316 B (`0x13C`) | `m_LastRenderViewport` | `Render_GetLastRenderViewport` `0x0022A7D0` (`recomp_0030.c:36135`) |
| `+0x0870` | `float` | 4 B | `m_TimeScale` (client time scale) | `GetTimeScale` `0x00220DA0` (`recomp_0030.c:7325`), `GetGameTickRealTime` `0x00220DB0` (`recomp_0030.c:7366`) |
| `+0x0874` | `int32_t` | 4 B | `m_GameTick` (current client simulation tick) | `GetGameTick` `0x00220DD0` (`recomp_0030.c:7389`), `GetGameTime` `0x00220DE0` (`recomp_0030.c:7425`) |
| `+0x0880` | `float` | 4 B | `m_RenderTickFrac` (render interpolation fraction `0..1`) | `GetRenderTickFrac` `0x00220E10` (`recomp_0030.c:7524`) |
| `+0x0884` | `float` | 4 B | `m_RenderTickFracAlt` (mirror/secondary frac) | `GetRenderTickFrac` `0x00220E10` (`recomp_0030.c:7518`) |
| `+0x0B0C` | `uint32_t` (ptr) | 4 B | `m_lspObjects` (`TArray<CWObject_Client*>`: count `[+0xB0C]+0x04`, array `[+0xB0C]+0x18`) | `Object_GetCD` `0x00226540` (`recomp_0030.c:24430-24454`) |
| `+0x0B18` | `uint32_t` (ptr) | 4 B | `m_lspClientObjects` (`TArray<CWObject_Client*>` for indices `>= m_ClientObjectIndexBase`) | `Object_GetCD` `0x00226540` (`recomp_0030.c:24396-24420`) |
| `+0x0B1C` | `int32_t` | 4 B | `m_ClientObjectIndexBase` | `Object_GetCD` `0x00226540` (`recomp_0030.c:24381`) |
| `+0x1720` | `double` | 8 B | `m_LastLookTime` | `Net_UpdateLook` `0x0018BF90` (`recomp_0019.c:34652,34693`) |
| `+0x1778` | `uint32_t` | 4 B | `m_ControlPress` (bit `0x08` = Crouch toggle) | `Con_ToggleCrouch` `0x0018C760` (`recomp_0019.c:35845-35863`) |
| `+0x1784` | `uint32_t` (ptr) | 4 B | `m_spWnd` (active fullscreen in-game GUI window; non-NULL = open) | `IsFullScreenGUI` `0x00187900` (`recomp_0019.c:26487`) |
| `+0x1CD0` | `uint32_t` | 4 B | `m_HudFlags` (bit `0x02` = HideHud) | `HideHud` `0x00187E10` (`recomp_0019.c:27177`) |
| `+0x1CD4` | `float` | 4 B | `m_LookVelocityX` | `Net_UpdateLook` `0x0018BF90` (`recomp_0019.c:34675`) |
| `+0x1CD8` | `float` | 4 B | `m_LookVelocityY` | `Net_UpdateLook` `0x0018BF90` (`recomp_0019.c:34679`) |
| `+0x1D0C` | `int32_t` | 4 B | `m_EnvBoxPhase` (`< 0` during normal gameplay) | `Render_SetViewport` (`recomp_0019.c:28486`), `Render_GetCamera` (`recomp_0019.c:28549`) |

### `CWServer_Mod` / `CWorld_ServerCore` & `CWFrontEnd_Mod`
| Class / Offset | Type | Size | Field / Semantics | Xbox Proof |
|---|---|---|---|---|
| `CWServer_Mod+0x021C` | `CStr` (data at `+0x0220`) | 8 B | `m_WorldName` (active level name; `+0x224` client mod, `+0x22C` zone) | `src/warp_probe.c:145-149` |
| `CWServer_Mod+0x0248` | `uint32_t` | 4 B | `m_ServerMode` (bit `0x80` = **`SERVER_MODE_PAUSE`**) | `World_Pause` `0x0021C910` (`recomp_0029.c:39174,39267`) |
| `CWServer_Mod+0x0270` | `float` | 4 B | `m_TimeScale` | `GetGameTickRealTime` `0x00211D30` (`recomp_0029.c:11636`) |
| `CWServer_Mod+0x0278` | `double` | 8 B | `m_GameTime` (`CMTime`) | `GetGameTime` `0x00211D70` (`recomp_0029.c:11712`) |
| `CWServer_Mod+0x02E0` | `int32_t` | 4 B | `m_GameTick` | `GetGameTick` `0x00211D60` (`recomp_0029.c:11688`) |
| Global `0x00518FE8` | `const float` | 4 B | Fixed simulation tick duration = `0.05f` (20 Hz) | `GetGameTickTime` `0x00211D50` (`recomp_0029.c:11666`) |
| `CWFrontEnd_Mod+0x000C` | `uint32_t` (ptr) | 4 B | `m_spDesktop` (non-NULL when main/pause menu is open) | `GetDesktop` `0x00340340` (`recomp_0039.c:37400`) |
| `CWFrontEnd_Mod+0x0014` | `uint32_t` (ptr) | 4 B | `m_pGameContext` (`CGameContext*`) | `Cube_ShouldWorldRender` `0x001A9DF0` (`recomp_0022.c:10564`) |
| `CWFrontEnd_Mod+0x83C4` | `uint8_t` | 1 B | `m_bCubeShouldRender` | `Cube_ShouldRender` `0x001AAA40` (`recomp_0022.c:12285`) |

---

## Still Unverified / Open Offsets (Excluded from `efbb_game_offsets.h`)

The following items have **not** been directly proven from Xbox lifted C instructions yet and are omitted from `mods/include/efbb_game_offsets.h`:
- **Eyeshine fade / ramp float:** The boolean toggle is verified at `CWO_Character_ClientData+0x117C`, while the continuous eyeshine blend/timer value (used in `OnGetAnimState2` around `CWO_Character_ClientData+0x678` `CMTime`) needs further tracing before exposing a fade float.
- **Continuous crouch-blend float:** `PhysType == 1` in `CWObject_CoreData+0x0164`, `m_Phys_Flags` at `+0x0910`, and `m_Phys_HeightCrouch` at `+0x0C54` are verified; any separate camera-height interpolation float on `CWO_Character_ClientData` is unverified.
- **Server `CRPG_Object_Char` equipped-item pointer chain inside `CRPG_Object_Inventory`:** Client-side equipped item flags, model IDs, and ammo are verified at `CWO_Character_ClientData+0x099C / +0x0A40 / +0x0A42`, and `CRPG_Object_Gun` ammo fields at `+0x01F8 / +0x0230` are verified, while the inventory slot selection offset inside `CRPG_Object_Inventory` is unverified.
- **Static global `CGameContext*` / `CXRealityApp*` pointer:** Host code (`src/warp_probe.c`) currently captures `CGameContext*` dynamically on hook entry rather than reading a fixed `.bss` global VA.
