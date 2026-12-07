# Duplicate string-match claims, 5 Dec 2026

`string_match.py` scores one shipped body against one reference function, so when two
shipped addresses land on the same reference name the queue cannot say which one is the
function. This pass builds that duplicate queue, reads both sides of each group, and names
the body that does the work. Twenty-two groups resolve to a single address, three turn out
to be name collisions between distinct inline definitions and are resolved per definition,
and three stay unresolved because no body in the group carries the reference function's
distinguishing work.

## Queue

```
python3 tools/function_names/string_match.py --all --out /tmp/str-queue.csv
```

76 high-confidence rows, keyed by `(reference_function, reference_file)`:

| | |
|---|---|
| high-confidence rows | 76 |
| distinct reference keys | 36 |
| keys with two or more addresses (the duplicates) | 28 |
| groups resolved to one address | 22 |
| groups that are same-name collisions between different reference lines | 3 |
| groups left unresolved | 3 |
| names appended to `known_symbols.csv` | 36 |

A group is a duplicate only when its rows share the reference key. The 36 keys cover 76
rows because `GetDesc` contributes twelve rows — ten in `XRVBOperators.h`, two in
`XRVBOperators_NVidia.h` — and those twelve name ten and two different classes rather than
one function.

## Reading rule

For each address the generated body was read with its `.rdata` immediates resolved to
strings, its direct `RECOMP_ABI_CALL` targets listed, and its indirect-call count taken.
The chosen body is the one that contains the work: every shared literal in reference order,
the base-class call first, the branches the reference has. A body was rejected as a fold
when its `Original:` range lies inside another body's range and it starts at a label
(a suffix entry), or when it begins mid-instruction on a misaligned address. A body was
rejected as a sibling when it shares the literals but is a different `On*` handler of the
same class, identified by the base call it makes.

## The 22 groups resolved to one address

Sizes are bytes of the shipped body.

| # | reference | chosen | other addresses | why the others are not it |
|---|---|---|---|---|
| 1 | `CGameContextMod::Con_unlockall` (WGameContextMain.cpp:1363) | **0x000141C0** (211) | 0x00014221 (114) | 0x00014221's range 0x14221-0x14293 sits inside 0x141C0-0x14293 and it starts at the `SetValue` tail; it is an interior dispatch entry, a fold of the chosen body |
| 2 | `CWObject_RPG::OnIncludeTemplate` (WObj_RPG.cpp:26) | **0x00030F30** (100) | 0x00031080 (463) | 0x31080 compares the key name and calls `CRPG_Object::CreateObject` 0x8C540 for `RPGOBJECT` and `IncludeDialogue` 0x30FA0 for `DIALOGUE`, then stores the index at +0x1D0: the sibling `OnEvalKey`, not the include handler |
| 3 | `CWObject_RailWagon::OnIncludeTemplate` (WObj_Rail.cpp:581) | **0x00048080** (507) | 0x000477C0 (2155) | 0x477C0 is `OnEvalKey`: 2155 bytes of `TEAM`/`STATIC`/`NOLIGHT`/`RELOADTIME`/`MOVEMENT_*` keys and it calls the RPG `OnEvalKey` 0x31080 as its default |
| 4 | `CWObject_Model::OnIncludeTemplate` (WObj_System.cpp:215) | **0x00053B40** (223) | 0x53C20 (730), 0x544D0 (892), 0x54B50 (801) | 0x53C20 adds `BSPMODELINDEX`/`PHYSMODEL` = `OnEvalKey`; 0x544D0 handles `RANDOMSOUND0..2`/`WAITSPAWN` = `OnMessage`; 0x54B50 calls 0x53C20 and adds `WAITSPAWN`/`LIGHTINGMODE` = `CWObject_Static::OnEvalKey` |
| 5 | `CWObject_BloodEffect::OnIncludeTemplate` (WObj_BloodEffects.cpp:670) | **0x00070320** (553) | 0x6FFC0 (864) | 0x6FFC0 compares `WALLMARK`/`FLOORMARK` against key names and calls `Ext_Model::OnEvalKey` 0x10A210 = `OnEvalKey` |
| 6 | `CAI_WeaponHandler::GetWeaponType` (AI_ItemHandler.cpp:1799) | **0x00098A40** (1633) | 0xC8FA0 (1015) | 0xC8FA0 keeps only `TURRET`/`BIGALIEN`/`SMALLALIEN`/`RIOTGUARD` and calls seven AI helpers: a different type mapper, not this ladder |
| 7 | `CAI_Core::SetActionFromKeys` (AICore.cpp:11365) | **0x000BE180** (528) | 0xBE162 (557) | 0xBE162 starts mid-instruction (`edi=edi; cmp esp,ecx; sbb`), has no prologue, and its 0xBE162-0xBE38F range overlaps the chosen body: misaligned interior entry |
| 8 | `CAI_Action_Scan::StrToParam` (AI_Action.cpp:10491) | **0x000E1090** (632) | 0xDF1A0 (706) | 0xDF1A0 carries `PROPABILITY`/`INTERVAL` plus `BEHAVIOUR`/`GOAL`/`RANGE`/`GOALRELATION`/`GOALLOOK`, the `CAI_Action` base ladder |
| 9 | `CRPG_Object_MiniGun::OnIncludeClass` (WRPGMiniGun.cpp:28) | **0x000FC070** (241) | 0xFC170 (957) | 0xFC170 calls the weapon `OnEvalKey` 0x100C70 and carries `SECONDARY_WAIT`/`ATTACHPOINTS`/`ROTTRACK`/`BUILDUPDELAY` |
| 10 | `CRPG_Object_Rifle::OnIncludeClass` (WRPGRifle.cpp:49) | **0x000FD720** (147) | 0xFD7C0 (618) | 0xFD7C0 calls 0x100C70 and adds `FLASHLIGHT_COLOR`/`FLASHLIGHT_RANGE` = `OnEvalKey` |
| 11 | `CRPG_Object_Summon::OnIncludeClass` (WRPGSummon.cpp:61) | **0x000FEA20** (211) | 0xFEB00 (1191) | 0xFEB00 is 1191 bytes of `MELEE_*`/`SUMMON_*` keys via 0xF70D0 = `OnEvalKey` |
| 12 | `CRPG_Object_Weapon::OnIncludeClass` (WRPGWeapon.cpp:44) | **0x00100BD0** (147) | 0x100C70 (724) | 0x100C70 calls the Damage helpers 0x33530/0x2EEE90 and the summon `OnEvalKey` 0xFEB00 = `OnEvalKey` |
| 13 | `CWObject_ProjectileCluster::OnIncludeTemplate` (WObj_Projectile_SE.cpp:482) | **0x00104730** (960) | 0x1054A0 (1077) | 0x1054A0 carries `PCLU_PROJECTILES`/`VELOCITY`/`ACCELERATION`/`DAMAGERANGE`/`PERF_*` and the per-key helpers 0x104AF0-0x105470 = `OnEvalKey` |
| 14 | `CWObject_Ext_Model::OnIncludeTemplate` (WObj_Spells.cpp:61) | **0x00109F90** (630) | 0x10A210 (1944) | 0x10A210 carries `DURATION`/`DESTROYDELAY`/`COLORS*`/`ANIMATTR*`/`RANDMODEL*` and calls `Model::OnEvalKey` 0x53C20 = `OnEvalKey` |
| 15 | `CWObject_Character::OnIncludeClass` (WObj_CharCreate.cpp:527) | **0x00152210** (321) | 0x164360 (4247) | 0x164360 is 4247 bytes with a single shared literal and calls 0x151630/0x16BF80; a character handler, not a 22-entry precache list |
| 16 | `CWorldDataCore::Resource_WorldNeedXDF` (WDataCore.cpp:2568) | **0x001F0980** (1158) | 0x1F01B0 (1996) | 0x1F01B0 also builds `_Server.XDF`/`_Server.XDL` and is 838 bytes larger: the server sibling, not the client `_Precache` path |
| 17 | `CWRes_XWResource::Create` (WDataRes_XW.cpp:614) | **0x002003D0** (1558) | 0x2004A9 (1341) | 0x2004A9 begins mid-instruction inside 0x2003D0-0x2009EE at the `RESOURCES` read, no prologue, reads the caller's frame: split interior entry |
| 18 | `CRenderContextPS3::Con_gl_anisotropy` (MRenderPS3_Cmd.cpp:46) | **0x0023C760** (302) | 0x23BEE0 (1113) | 0x23BEE0 is `Con_ChangePicMip`: `r_PicMip%d`, `r_AutoPicMip%d`, `r_AutoPicMipOrder%d` |
| 19 | `CRenderContextPS3::Con_gl_vsync` (MRenderPS3_Cmd.cpp:58) | **0x00243C80** (259) | 0x2431B0 (245), 0x243A80 (771) | 0x2431B0 also stores +0xB0 and writes `VID_VSYNC` but without the early-out compare, the shape of a plain setter; 0x243A80 is a 771-byte renderer routine that writes +0xB0 among other fields |
| 20 | `CConsole::Register` (MConsole.cpp:1570) | **0x003D87C0** (432) | 0x3D878C (484) | 0x3D878C starts at a stack slot, calls 0x2F3810/0x4252B0 and ends on int3 padding: interior fragment of the preceding function |
| 21 | `CTC_BinkTexture::UpdateVolume` (MTextureContainerBink.cpp:774) | **0x003EF9D0** (672) | 0x3F2CF0 (255) | 0x3F2CF0 compares +0x2C4 with its argument and then calls the chosen body: the volume setter that notifies `UpdateVolume` |
| 22 | `CTexture::Virtual_Read` (MTextureContainers.cpp:1065) | **0x003F4AE0** (1748) | 0x3F3790 (4400) | 0x3F3790 repeats the same seven names but reserves a 0xB14-byte frame and runs 999 instructions, against 0x104 bytes and 425 for the chosen body |

Evidence for the chosen body, group by group:

- **1.** `0x000141C0` resolves `SYSTEM` through 0x557AA4, finds the `CSystem` descriptor
  0x53A210 among the registry children, then sets `GAME_EXTRACONTENTKEY` to
  `FFFFFFFFFFFFFFFF`; the literal order and the descriptor constant are the reference's.
- **2.** `0x00030F30` calls the base include 0x00053B40, then `FindChild` through vtable
  +0x90 with `RPGOBJECT` (0x4F38EC) and `DIALOGUE` (0x4F38E0) — the reference's two
  children, in order, with the two dispatches (0x000F6390 and 0x00030FA0).
- **3.** `0x00048080` makes sixteen include calls in the reference's order (`LASERBEAM`,
  `PROJECTILE`, `MUZZLEFLASH`, twelve `SOUND_*`, `DESTROY_EFFECT`) and ends with
  0x00030F30, the RPG base include.
- **4.** `0x00053B40` makes exactly seven include calls with `MODEL`, `MODEL0`, `MODEL1`,
  `MODEL2`, `SOUND`, `SOUND0`, `SOUND1`, each passed through 0x000F65A0/0x000F6640.
- **5.** `0x00070320` calls `Ext_Model::OnIncludeTemplate` 0x00109F90 first, then loops
  over `GetValue("WALLMARK")` and `GetValue("FLOORMARK")` exactly as the reference.
- **6.** `0x00098A40` has the whole prefix ladder `MELEE`/`FIST`/`DRILL`/`BIGALIEN`/
  `HEAD`/`SMALLALIEN`/`RANGED`/`RAPIDFIRE`/`AREA`/`ROCKET`/`PERSISTENT`/`GRENADE`/
  `NONWEAPON` in reference order.
- **7.** `0x000BE180` tests `m_AH.HasActionOverrides()` at +0x2DC, builds the empty `CStr`,
  then scans the key list at +0x2E0 for `AI_POSITION` and `AI_TARGET`.
- **8.** `0x000E1090` tests `MAXRANGE`, `THRESHOLD`, `ALERTNESS`, `SECONLY`,
  `PROPABILITY`, `INTERVAL` in order, each with its result-type store — the reference's
  six and nothing else.
- **9-14.** Each chosen body calls its parent's include handler first (`0x00100BD0` for
  MiniGun and Rifle, `0x000F6C60` for Summon, `0x000FEA20` for Weapon, `0x00109F90` for
  ProjectileCluster and Ext_Model) and then lists only the reference's keys. The rejected
  sibling calls the corresponding `OnEvalKey` (`0x00100C70`, `0x000FEB00`, `0x000F70D0`,
  `0x0010A210`) and adds the registry-only keys.
- **15.** `0x00152210` is a flat list of 22 literal pushes, each dispatched through a
  `CWorldData` virtual slot (+0x70, +0x80, +0x94, +0x98, +0xAC) with no local `CStr`
  construction. Nine of the literals are the reference's names in order (`Sprite`,
  `ActionCutscenePickup`, `DroppableItem`, `GibSystem`, `LaserBeam`, `SpotLightVolume`,
  `Registry\Map`, `hitEffect_blood01`, `hitEffect_bloodspurt01`); the rest are
  `gui_sneak_*`, `gui_night_*`, `gui_m_*`, `D_Body_Dragdoll001`, `lasersight` and
  `Sprite:lasersight`, which the 2006 body does not precache. This is the one **medium**
  include row: the body is a character precache list, but the shipped list was reworked and
  the name covers the nine-name match, not the whole body. The 2006 body
  precaches more names than the 2004 build does; the shipped list is the head of that
  list, in order.
- **16.** `0x001F0980` builds `XDF\` + name + `_Precache.XDF` (and the `.XDL` form), then
  resolves `SYSTEM` and calls FileExists/XDF_Use. The reference has no `_Server` path.
- **17.** `0x002003D0` runs `CWResource::Create`, builds `WORLDS\` + name, tests
  FileExists, then the `RESOURCES`/`RESOURCE` loop with the RcNr bounds check and the data
  read — the reference line for line.
- **18.** `0x0023C760` compares `m_Anisotropy`, stores it and the pending-texture-update
  flag, then `SetValuef("R_ANISOTROPY")` on the `SYSTEM` environment.
- **19.** `0x00243C80` compares the byte at +0xB0 with the argument, returns when they are
  equal, stores it, then `SetValuei("VID_VSYNC")`. The 2006 body tests `m_VSync` before the
  environment write and the chosen body does the same member test at +0xB0. The two
  rejected bodies also touch +0xB0, so the early-out — not the store — is the
  discriminator.
- **20.** `0x003D87C0` makes twenty `RegFunction` calls through 0x003C8E30 with the
  command names in reference order (`echo`/`ConOut`/`cls`/`history`/`commands`/`help` ...
  `mcc_gaf`/`exec`).
- **21.** `0x003EF9D0` returns when `m_hBink` at +0x250 is null, takes `Snd_Use3D` from the
  `SYSTEM` environment, computes 19600 or 32767 times `m_volume` times `m_Mainvolume`,
  clamps at 33 and calls `BinkSetVolume`.
- **22.** `0x003F4AE0` carries `NAME`, `PROPERTIES`, `TXTPROP_FLAGS`, `TXTPROP_FILTER`,
  `PALETTEINDEX`, `PALETTE`, `MIPMAP` in reference order and a `ret 12` epilogue (the
  three-argument signature). This is one of the two **medium** rows: the discriminator
  against 0x003F3790 is the frame, not a literal the other body lacks. The reference reader's
  locals are one `CStr` and one `spCImagePalette`, which fits the 0x104-byte frame of
  0x003F4AE0; 0x003F3790 reserves 0xB14 bytes and runs 999 instructions.

## The three groups that are name collisions, not duplicates

`GetDesc` in `XRVBOperators.h` (ten rows), `GetDesc` in `XRVBOperators_NVidia.h` (two) and
`GetString` in `MMath.h` (two) are not one reference function matched by several bodies.
Each row's `reference_line` is a different definition of a same-named inline, and each
shipped body carries exactly that definition's literal. The group key drops the line
number, which is what makes them look duplicated. All fourteen addresses were named
against their own line.

For the twelve `GetDesc` rows the class is independently fixed: `known_vtables.csv` puts
each address at +0x014 of its class's table, the slot `0x003342E0` (already named
`cxr_vboperator_nv20_fresnel_get_desc`) fills for its class.

| VA | class | literal | table evidence |
|---|---|---|---|
| 0x0002F110 | `CXR_VBOperator_Offset` | `UVW Coordinate offset.` | +0x014 of 0x004F2EB0 |
| 0x0002F150 | `CXR_VBOperator_Scroll` | `UVW Coordinate Scroll.` | +0x014 of 0x004F2E18 |
| 0x0002F190 | `CXR_VBOperator_Scale` | `UVW Coordinate scaling.` | +0x014 of 0x004F2D68 |
| 0x0002F1D0 | `CXR_VBOperator_Rotate` | `UVW Coordinate rotation.` | +0x014 of 0x004F2B20 |
| 0x0002F210 | `CXR_VBOperator_GenReflection` | `Environment-mapping generation for cube maps using view-space pos/normal.` | +0x014 of 0x004F29FC |
| 0x0002F240 | `CXR_VBOperator_GenEnv` | `Simple and fast environment-mapping generation using view-space normals.` | +0x014 of 0x004F28D4 |
| 0x0002F270 | `CXR_VBOperator_GenEnv2` | `Environment-mapping suitable for world geometry.` | +0x014 of 0x004F2EF4 |
| 0x0002F2A0 | `CXR_VBOperator_Wave` | `Sine-wave vertex pertubation with normal.` | +0x014 of 0x004F2E74 |
| 0x0002F2E0 | `CXR_VBOperator_GenColorViewN` | `View normal color-component generator.` | +0x014 of 0x004F2DB0 |
| 0x0002F360 | `CXR_VBOperator_Particles` | `Convert mesh to particles.` | +0x014 of 0x004F2A38 |
| 0x0002F500 | `CXR_VBOperator_NV20_RMBM2D` | `NV20-only Reflection mapped bump mapping.` | +0x014 of 0x004F2A80 |
| 0x0002F530 | `CXR_VBOperator_MultiTxt` | `Single pass multitexturing blending setup.` | +0x014 of 0x004F2950 |

Each of these bodies is 35 bytes and 12 instructions: push the literal, call the `CStr`
constructor 0x002F1030, return.

`GetString` in `MMath.h`:

| VA | class | literal | evidence |
|---|---|---|---|
| 0x00142470 | `CBox3Dfp32` (`TBox<fp32>`, MMath.h:7360) | `(%.3f,%.3f,%.3f), (%.3f,%.3f,%.3f)` | 80 bytes, 26 instructions, six format fields = box min and max |
| 0x001D90B0 | `CAxisRotfp32` (`TAxisRot<fp32>`, MMath.h:6647) | `Axis (%.3f,%.3f,%.3f), Angle %.3f` | 55 bytes, 17 instructions, axis and angle |

## The three unresolved groups

| reference | addresses | why no body can be chosen |
|---|---|---|
| `CWObject_Object::SPhysBase::OnEvalKey` (WObj_Object.cpp:434) | 0x0003D860 (344), 0x00056DA0 (1213), 0x00083290 (710) | The reference handles `VISIBILITYMASK` (a hash, no literal) and, in the default branch, `CompareSubStr("BSPMODELINDEX")` + `$WORLD:%d` + `atoi(name+13)` into the two `m_PhysPrim` physmodel slots, after calling `SBreakableBase::OnEvalKey`. None of the three bodies does that. 0x00083290 is `CWObject_RigidBody::OnEvalKey` (`HARDCOLLISIONSOUND`, `COLLISIONSOUND`, `AUTOACTIVATE`, then `Model::OnEvalKey` 0x00053C20); 0x00056DA0 handles `MODEL`, `PHYSMODEL`, `TRIGGEROBJECTS`, `MODE`, `ACTIVE`, `TARGET` and is 1213 bytes; 0x0003D860 handles only `BSPMODELINDEX` and `LIGHTINGMODE` before `Model::OnEvalKey`. The shipped SPhysBase work is inlined into a caller that the queue does not hold, so no address here is the function. |
| `CXWC_Tracer_Light::Parse` (XWTrace.cpp:81) | 0x00041380 (2393), 0x001096B0 (658) | `Parse` reads `LIGHT_ID`, `LIGHT_RANGE`, `LIGHT`, `LIGHT_COLOR`, `LIGHT_DIRECTION`, `LIGHT_TYPE`, `LIGHT_TRACELEN`, `LIGHT_PROJMAP`, `LIGHT_PROJMAPORIGIN`, `LIGHT_FLAGS`, `LIGHT_SPOTWIDTH`, `LIGHT_SPOTHEIGHT`. `LIGHT_ID` is not in the image, and only 0x00041380 references the others, in the order of the light object's `OnEvalKey` (`LIGHT_INDEX`, `LIGHT_FLARE*`, `LIGHT_FLICKER*`, `LIGHT_MASTER`, `LIGHT_POWER`, ending in `Model::OnEvalKey`). 0x001096B0 has only `LIGHT_COLOR` and `LIGHT_RANGE`, plus `DURATION`/`SPAWN_DESTROY`, and calls the rigid-body `OnEvalKey` 0x00083290: a light-ish object handler, not the tracer parser. No body is `Parse`. |
| `CTextureContainer_VirtualXTC::ScanImageList` (MTextureContainers.cpp:6407) | 0x003F60F0 (2467), 0x003F7040 (2408) | Both bodies are the same function: identical literal set (`PALETTES`, `PALETTE`, `IMAGEDIRECTORY4`, `IMAGE`), the same first eight calls, the same `ret` epilogue, separated by a 12-byte frame difference (0x530 against 0x524) and 59 bytes of code. Nothing in either body argues for one over the other, so the group is left unresolved rather than guessed. |

## Names appended

36 rows, seven columns each, no duplicate VA, no duplicate name. All are function starts;
none is an entry from `src/recomp_missing_entries.c`. The addresses are absent from the five
dumps, so the observed-set count in `coverage.py` does not move.

| VA | name | subsystem | confidence |
|---|---|---|---|
| 0x000141C0 | `cgame_context_mod_con_unlockall` | game | high |
| 0x0002F110 | `cxr_vboperator_offset_get_desc` | renderer | high |
| 0x0002F150 | `cxr_vboperator_scroll_get_desc` | renderer | high |
| 0x0002F190 | `cxr_vboperator_scale_get_desc` | renderer | high |
| 0x0002F1D0 | `cxr_vboperator_rotate_get_desc` | renderer | high |
| 0x0002F210 | `cxr_vboperator_genreflection_get_desc` | renderer | high |
| 0x0002F240 | `cxr_vboperator_genenv_get_desc` | renderer | high |
| 0x0002F270 | `cxr_vboperator_genenv2_get_desc` | renderer | high |
| 0x0002F2A0 | `cxr_vboperator_wave_get_desc` | renderer | high |
| 0x0002F2E0 | `cxr_vboperator_gencolorviewn_get_desc` | renderer | high |
| 0x0002F360 | `cxr_vboperator_particles_get_desc` | renderer | high |
| 0x0002F500 | `cxr_vboperator_nv20_rmbm2d_get_desc` | renderer | high |
| 0x0002F530 | `cxr_vboperator_multitxt_get_desc` | renderer | high |
| 0x00030F30 | `cwobject_rpg_on_include_template` | world | high |
| 0x00048080 | `cwobject_railwagon_on_include_template` | world | high |
| 0x00053B40 | `cwobject_model_on_include_template` | world | high |
| 0x00070320 | `cwobject_blood_effect_on_include_template` | world | high |
| 0x00098A40 | `cai_weapon_handler_get_weapon_type` | ai | high |
| 0x000BE180 | `cai_core_set_action_from_keys` | ai | high |
| 0x000E1090 | `cai_action_scan_str_to_param` | ai | high |
| 0x000FC070 | `crpg_object_minigun_on_include_class` | gameplay | high |
| 0x000FD720 | `crpg_object_rifle_on_include_class` | gameplay | high |
| 0x000FEA20 | `crpg_object_summon_on_include_class` | gameplay | high |
| 0x00100BD0 | `crpg_object_weapon_on_include_class` | gameplay | high |
| 0x00104730 | `cwobject_projectile_cluster_on_include_template` | world | high |
| 0x00109F90 | `cwobject_ext_model_on_include_template` | world | high |
| 0x00142470 | `cbox3dfp32_get_string` | math | high |
| 0x00152210 | `cwobject_character_on_include_class` | engine | medium |
| 0x001D90B0 | `caxisrotfp32_get_string` | math | high |
| 0x001F0980 | `cworld_data_core_resource_world_need_xdf` | engine | high |
| 0x002003D0 | `cwres_xwresource_create` | engine | high |
| 0x0023C760 | `crender_context_ps3_con_gl_anisotropy` | renderer | high |
| 0x00243C80 | `crender_context_ps3_con_gl_vsync` | renderer | high |
| 0x003D87C0 | `cconsole_register` | engine | high |
| 0x003EF9D0 | `ctc_bink_texture_update_volume` | engine | high |
| 0x003F4AE0 | `ctexture_virtual_read` | engine | medium |

## Where this can be wrong

- **Sibling handlers share their literals.** `OnIncludeTemplate` and `OnEvalKey` of the same
  class repeat the same registry key names, and the include/`OnEvalKey` pairs above are
  separated by one fact: which base handler the body calls. If the 2004 build reordered that
  inheritance, the pair flips. The base call and the extra keys (e.g. `SECONDARY_WAIT` only
  in `OnEvalKey`) make the flip unlikely for groups 2-14.
- **The `GetDesc`/`GetString` names rest on slot and literal evidence, not body size.** All
  twelve `GetDesc` bodies are identical in shape (35 bytes, 12 instructions); only the
  literal and the vtable slot separate them. The vtable slot is independent of the string
  matcher, which is why that group's merge was safe to split.
- **`0x003F4AE0` is a shape decision.** Two bodies with the same seven names; the smaller
  frame and the header-only signature were preferred. If the 2004 build folded the image
  read into `Virtual_Read`, the name belongs to `0x003F3790` and this row is wrong.
- **The character precache list was reworked.** `0x00152210` matches nine of the
  reference's names in order but interleaves UI sounds the 2006 body does not carry, so its
  name covers the matching part. Neither candidate is a line-for-line body.
- **Interior entries look like functions.** The generator emits a second `Original:` record
  for some labels (`0x00014221`, `0x0002004A9`), and one was misaligned (`0x000BE162`).
  Each was rejected by range overlap with the chosen body, which is the test that
  distinguishes a fold from a real second function.
- **The three unresolved groups are unresolved because the reference work is absent**, not
  because the bodies were unread: `VISIBILITYMASK` has no literal, `LIGHT_ID` is not in the
  image, and the two `ScanImageList` bodies are indistinguishable. They stay out of the
  symbol table.

## Verification

```
$ python3 tools/function_names/coverage.py --audit-parser
pause    : 548 (expected 548)
move     : 442 (expected 442)
interact : 449 (expected 449)
attack   : 818 (expected 818)
parser audit                   : PASS

$ python3 -m unittest discover -s tools/function_names/tests -p 'test_*.py' -q
Ran 22 tests in 0.082s
OK
```

`coverage.py` reconciliation is OK, `--audit-csv` and `--audit-disposition` pass. The symbol
table now holds 1,206 rows, 518 of them functions the five dumps never saw (36 more than
before this pass); the observed-set counts (688 named of 2,871) are unchanged because none of
the 36 addresses appears in a dump. The vtable-slot figure in `coverage.py` (7,890 of 11,629)
reflects `known_inherited_slots.csv`, a table another pass added to the tree at 14:30 today;
this pass did not touch it.

Files changed:

- `tools/function_names/known_symbols.csv` — 36 rows appended.
- `pipeline/omarchy-profile-20261203/duplicate-string-claims-20261205.md` — this report.

`src/`, `src/recomp/gen/`, `AGENTS.md`, `REPO_MAP.md`, `coverage.py`, the vtable and class
tables, the slot tables, the dumps and `/tmp/sbengine` were not modified.
