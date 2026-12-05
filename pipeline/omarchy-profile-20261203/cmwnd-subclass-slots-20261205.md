# The last 47 observed-unnamed slot addresses, 2026-12-05

The work list was every vtable address that is in the five profile dumps and still has no row in
`known_symbols.csv`: **47 distinct addresses spread over 171 slot rows and 135 classes**. Twenty of
those addresses now carry a symbol; one more (`0x00194620`) keeps a slot label and no symbol for the
parser reason below; the remaining 27 are unresolved with the body that would settle them. Nothing
was named from a slot index. Each name is either a copy of an identical address that already carries
a label at the same offset, or the 2006 declaration whose body the shipped code reproduces.

Two findings changed what could be named. The tail rows of `CMWnd_CubeMenu_Select_SaveGame` are not
that class's slots, and a block of four entries that follows several class tables in `.rdata` is an
array-data vtable rather than the class's own virtuals. Both are read off the bytes rather than
assumed, and both are recorded here because they are why some addresses look like slots and are not.

## Method, and the copy list

For each address the first question is whether the same address already carries a label at the same
offset in a table whose class is labelled. That resolves three groups without reading a body:

| address | rows | label | how |
|---|---|---|---|
| `0x00194620` | 80 | `SetFocus` | identical VA to `CMWnd +0x03C` (76 rows were unlabelled; `CMWnd`, `CMWnd_CharacterList`, `CMWnd_CubeMenu_Fork` and `CMWnd_L2ClientContainer` already carried it) |
| `0x000A7730` | 18 | `GetType` | identical VA to nine already-labelled `CRPG_Object_* +0x044` rows; six bytes, `mov eax,2; ret`, and `TYPE_ITEM` is 2 in the `CRPG_Object` enum |

Everything else is a body read against a declaration, and the declaration is named in the row.

`0x000A7730` is an identical-code fold: the same six bytes also fill `CXR_VBOperator +0x018` in
three operator tables, where the declaration is `GetNumParams`. One address carries one name, so the
row takes the name of the thirteen-table majority (`crpg_object_item_get_type`) and the fold is
recorded rather than hidden. The other direction was available and equally arbitrary; what matters is
that the row says which declaration the body belongs to.

## Table ends first

Three of the 47 live in rows that are past a class's table, or that belong to a vtable that is not a
class table at all.

**`CMWnd_CubeMenu_Select_SaveGame` ends at `+0x134`.** Its table `0x00507358` holds 78 entries, the
same count as `CMWnd_CubeMenu`. The CSV row carries two more, `+0x138` and `+0x13C`, and they are
the `CMWnd_FrontEndInfo` vtable at `0x00507490`:

```
0x00507490  0x001B35D0   setter, m_pFrontEnd = arg
0x00507494  0x003DAE40   empty OnPostSetClientGame
0x00507498  0x001B70E0   slot 0 of CMWnd_View_Texture's table
```

`CMWnd_FrontEndInfo` is a plain class with two virtuals (`WFrontEndInfo.h:5-22`); its constructor is
inlined, so the only addresses that describe it are these two. Every class with an `m_FrontEndInfo`
member stores `0x00507490` there - six constructor sites do, at `0x001B3706`, `0x001B3C5C`,
`0x001B4011`, `0x001B45B6`, `0x001B8F70` and `0x001B9696` - which is what makes `0x001B35D0`
`SetClientGame` rather than a member of the window class. Its 12-byte body stores the first argument
at `this+4`, and `+4` is exactly where `m_pFrontEnd` sits behind the vptr.

**`CXR_Skeleton` ends at `+0x10`.** Its own table is five entries, `MRTC_GetRuntimeClass`,
`MRTC_VirtualCheck`, the deleting destructor `0x0034CAC0`, `MRTC_ClassName` and `MRTC_Delete`.
`+0x014 .. +0x020` are a `CArrayData` vtable:

```
0x5139D8  0x0034FAA0   AllocObjects: allocates n*0x30 + 4
0x5139DC  0x001CAB60   FreeScalar: free(pObj)
0x5139E0  0x0034FAB0   Copy: rep movsd 12 dwords (one 0x30-byte element)
0x5139E4  0x003695C0   ClassName: returns "Unknown type" (Mda.h:466)
```

The four signatures are `CArrayData`'s pure virtuals in `Mda.h:224-228`. The same four-entry shape
(the addresses differ per instantiation, the roles do not) sits after `CLogFile` at `+0x01C`,
after `CXR_Anim_Base` at `+0x034`, after `CTextureContainer_Blur` at `+0x064`, and after nine other
class tables. `CXR_Skeleton`'s row is therefore four slots too long, and `0x0034FAA0` and
`0x001CAB60` are named for what they are - `array_data_alloc_objects` and `array_data_free_scalar` -
not for a class slot they do not occupy. No slot row was appended for either.

`0x000896F0` sits in the same position for a second element type (`CLogFile +0x028`,
`CTextureContainer_Blur +0x068`) and stays unresolved: its body takes `(pObj, nElem)` but never
loops over `nElem`, and frees the block behind the pointer rather than the elements, so neither
`FreeScalar` nor `ResetObjects` fits it as written.

The other two table ends the pass touched were already known and did not change any row here:
`CSoundContext_Xbox` ends at 79 slots (`+0x13C` is another class's deleting destructor) and
`CTextureContext` at `+0x09C` (`+0x0A0` is the `0x00517C08` MRTC header).

## The twenty names

| VA | class and slot | name | conf | source |
|---|---|---|---|---|
| `0x0002E770` | `CConsole +0x000` | `cconsole_mrtc_get_runtime_class` | high | Mrtc.h:1828 |
| `0x000A7730` | 18 `CRPG_Object_* +0x044` | `crpg_object_item_get_type` | high | WRPGItem.h:271 |
| `0x001B35D0` | `CMWnd_FrontEndInfo` vtable slot 0 (not a slot of `Select_SaveGame`) | `cmwnd_front_end_info_set_client_game` | high | WFrontEndInfo.h:15 |
| `0x001B36C0` | `CMWnd_ModGameMenu +0x074`, `_ModBriefing/_ModSelectClass/_P4Dialogue +0x078` | `cmwnd_get_info_member` | high | MWinCtrlMod.h:411 |
| `0x001B4570` | `CMWnd_CubeMenu +0x000` | `cmwnd_cube_menu_mrtc_get_runtime_class` | high | Mrtc.h:1828 |
| `0x001C0970` | `CMWnd_ModButton/_CubeButton/_CubeOptionButton +0x0D4` | `cmwnd_mod_button_on_set_focus` | high | MWinCtrlMod.cpp:2399 |
| `0x001CAB60` | `CArrayData` vtable, six class rows | `array_data_free_scalar` | high | Mda.h:225 |
| `0x0034FAA0` | `CXR_Skeleton +0x014` | `array_data_alloc_objects` | high | Mda.h:224 |
| `0x00327180` | `CXR_BlockNav_Grid(+_GameWorld) +0x01C` | `block_nav_grid_get_at` | high | XRBlockNavGrid_Shared.h:185 |
| `0x0037A9D0` | `CXR_Anim_Base +0x01C` | `cxr_anim_base_get_sequence` | high | XRAnim.h:953 |
| `0x003696B0` | `CXR_Model_Sky +0x07C` | `cxr_model_sky_get_interface` | high | WSky.h:470 |
| `0x003F6CB0` | `CTextureContainer_Plain +0x028` | `ctexturecontainer_plain_get_texture_id` | high | MTexture.h:264 |
| `0x003F8360` | `CTextureContainer_VirtualXTC +0x028` | `ctexturecontainer_virtualxtc_get_texture_id` | high | MTextureContainers.h:338 |
| `0x003FAE80` | `CTextureContext +0x08C` | `ctexture_context_add_texture_class` | high | MTexture.h:398 |
| `0x001F6530` | `CWRes_AnimGraph +0x04C` | `cwres_anim_graph_get_anim_graph` | high | WDataRes_AnimGraph.h:35 |
| `0x001FA710` | `CWRes_Wave +0x04C` | `cwres_wave_get_sound` | high | WDataRes_Sound.h:71 |
| `0x00113D40` | five `CXR_Model_Muzzle*` tables `+0x030` | `cxr_model_muzzle_get_param` | medium | XRClass.h:868 |
| `0x001E7170` | `CWorld_Navgraph_Pathfinder_AStar +0x038` | `navgraph_pathfinder_astar_search_destroy` | high | WNavGraph_Pathfinder.h:282 |
| `0x003FC850` | `CTextureContainer_VirtualXTC2 +0x03C` | `ctexturecontainer_virtualxtc2_get_texture_desc` | high | MTextureContainerXTC2.h:150 |
| `0x003FC8C0` | `CTextureContainer_VirtualXTC2 +0x040` | `ctexturecontainer_virtualxtc2_get_texture_properties` | high | MTextureContainerXTC2.h:154 |

The four that carry more than one class each, and why one name serves them:

- **`0x001B36C0`** is seven bytes, `lea eax,[ecx+0x10C]; ret`. `CMWnd_ModGameMenu` embeds a
  `CMWnd_FrontEndInfo` at `+0x10C` and overrides `GetFrontEndInfo`; `CMWnd_ModBriefing`,
  `CMWnd_ModSelectClass` and `CMWnd_P4Dialogue` embed a `CMWnd_ClientInfo` at the same offset and
  override `GetClientInfo`. The compiled body cannot tell the two declarations apart, so the symbol
  is deliberately neutral and the per-class slot rows carry the declaration.
- **`0x001C0970`** is `CMWnd_ModButton::OnSetFocus` (`MWinCtrlMod.cpp:2399-2404`): return when
  `m_NoSounds` (this+0x15E) is set, otherwise `MACRO_GetRegisterObject(CConsole, pCon,
  "SYSTEM.CONSOLE")`, which is the literal at `0x004F1D78` plus a safe_cast against descriptor
  `0x00545B48`. `CMWnd_CubeButton` and `CMWnd_CubeOptionButton` derive from `CMWnd_ModButton` and
  declare no override, so they inherit the same body.
- **`0x00327180`** clamps a `CVec3Dint32` against the tile dimensions, indexes the tile table with a
  0x60-byte stride, decompresses through `0x00326EE0` when the tile is not resident and stamps the
  access counter at grid+0x84. The provider declares `GetAt(const CVec3Dint32&)` as its only virtual
  besides the destructor (`XRBlockNavGrid_Shared.h:185`), and the world-side
  `IsGroundTraversableImpl` reads cells through grid `+0x1C`.
- **`0x00113D40`** returns `arg == 10`. `+0x030` carries `GetParam` in every model table with a
  labelled row (`CXR_Model_TriangleMesh +0x030 = 0x0036C4E0`, `XRClass.h:868`), and the muzzle
  models share that block - `GetBound_Box`, `PreRender` and `OnRender` sit at `+0x44/+0x48/+0x4C` in
  both. It is medium, not high, because the 2004 muzzle class has no header, so what parameter 10
  means is not recorded anywhere.

### The three that read off a neighbour's label

`CTextureContainer_Plain +0x028` and `CTextureContainer_VirtualXTC +0x028` are `GetTextureID`
because `+0x028` already carries that label in `_Blur` and `_ShadowDecals`, and both bodies agree:
the Plain body indexes `m_lspTextures` and returns the `CTexture`'s `+8`, which is `m_TextureID`
(`MTexture.h:32`), and the VirtualXTC body tail-calls it.

`CTextureContainer_VirtualXTC2 +0x03C` and `+0x040` are `GetTextureDesc` and `GetTextureProperties`.
The first takes three arguments, fills the target image through its `+0x28` slot and writes the
mipmap count from the nibble at `entry+0x15` into the third argument; the second copies 16 bytes into
its second argument, and `CTC_TextureProperties` is exactly 16 bytes (`MTexture.h:156-177`).

`CTextureContext +0x08C` is `AddTextureClass`: it scans `m_lpTC` (this+8) for a null entry, grows the
array through `0x002F4920` when full, stores its argument and returns the index. Its neighbours
confirm the pairing - `+0x084` (`0x003FADE0`) does the same for `m_lpRC` at this+0x48, and `+0x090`
(`0x003FAF00`) removes from `m_lpTC`.

`CWRes_AnimGraph +0x04C` and `CWRes_Wave +0x04C` are each the only virtual the class adds to
`CWResource`, and each sits at the first dword past `CWResource`'s block (the next dword starts a
`CReferenceCount` table at `0x0002C370`). `GetAnimGraph` returns `m_spAnimGraph` (this+0x28) after a
lazy load; `GetSound` returns `&m_SoundDesc` (this+0x30) when the byte at `+0x48` is set.

`CXR_Model_Sky +0x07C` returns `this+0x0C` for a non-null `this`, and `+0x0C` is where the secondary
`CXR_SkyInterface` base begins, because `CXR_Model`'s `CReferenceCount` header is 12 bytes. That is
`Sky_GetInterface` (`WSky.h:470`).

## Per class

Eighty classes carry one row each, the `SetFocus` copy, and all eighty now have a slot label:

```
CMWnd (base) and 79 CMWnd_* subclasses:  80 classes, 80 SetFocus rows, 80 labelled (copy)
```

Nine of those classes carry a second row as well. Their table, and the 55 non-CMWnd classes:

| class | rows in the list | labelled | named VA |
|---|---|---|---|
| `CConsole` | 1 | 1 | 1 |
| `CDisplayContextXbox` | 1 | 0 | 0 |
| `CInputContext_XTL` | 1 | 0 | 0 |
| `CLogFile` | 1 | 0 | 0 |
| `CMSound_Codec_XACM` | 1 | 0 | 0 |
| `CRPG_Object` | 1 | 0 | 1 |
| `CRPG_Object_Ammo` | 2 | 1 | 1 |
| `CRPG_Object_Collectable` | 2 | 1 | 1 |
| `CRPG_Object_CreatureAttack` | 2 | 1 | 1 |
| `CRPG_Object_Drill` | 2 | 1 | 1 |
| `CRPG_Object_Gun` | 2 | 1 | 1 |
| `CRPG_Object_Item` | 2 | 1 | 1 |
| `CRPG_Object_Melee` | 2 | 1 | 1 |
| `CRPG_Object_MiniGun` | 2 | 1 | 1 |
| `CRPG_Object_Pickup` | 2 | 1 | 1 |
| `CRPG_Object_Rifle` | 2 | 1 | 1 |
| `CRPG_Object_ShotGun` | 2 | 1 | 1 |
| `CRPG_Object_ShotGun_Pit` | 2 | 1 | 1 |
| `CRPG_Object_Summon` | 1 | 1 | 1 |
| `CRPG_Object_Throw` | 1 | 1 | 1 |
| `CRPG_Object_Weapon` | 2 | 1 | 1 |
| `CSoundContext_Xbox` | 2 | 0 | 0 |
| `CTextureContainer_Blur` | 2 | 0 | 0 |
| `CTextureContainer_Plain` | 1 | 1 | 1 |
| `CTextureContainer_ShadowDecals` | 2 | 0 | 0 |
| `CTextureContainer_Video_XMV` | 1 | 0 | 0 |
| `CTextureContainer_VirtualXTC` | 1 | 1 | 1 |
| `CTextureContainer_VirtualXTC2` | 2 | 2 | 2 |
| `CTextureContext` | 2 | 1 | 1 |
| `CWBN_SearchResult` | 2 | 0 | 1 |
| `CWClient_Mod` | 2 | 0 | 0 |
| `CWFrontEnd_Mod` | 1 | 1 | 0 |
| `CWRes_AnimGraph` | 1 | 1 | 1 |
| `CWRes_Wave` | 1 | 1 | 1 |
| `CWorld_ClientCore` | 1 | 0 | 0 |
| `CWorld_Navgraph_Pathfinder_AStar` | 1 | 1 | 1 |
| `CWorld_ServerCore` | 1 | 0 | 1 |
| `CXR_Anim_Base` | 2 | 1 | 2 |
| `CXR_BlockNav_Grid` | 1 | 1 | 1 |
| `CXR_BlockNav_Grid_GameWorld` | 2 | 1 | 1 |
| `CXR_EngineImpl` | 1 | 0 | 0 |
| `CXR_Model_MuzzleAttackDroid` | 1 | 1 | 1 |
| `CXR_Model_MuzzleFlame` | 2 | 1 | 1 |
| `CXR_Model_MuzzleRiot` | 1 | 1 | 1 |
| `CXR_Model_MuzzleRiotSingle` | 1 | 1 | 1 |
| `CXR_Model_MuzzleShotgun` | 1 | 1 | 1 |
| `CXR_Model_RocketTrail` | 1 | 0 | 1 |
| `CXR_Model_Sky` | 2 | 1 | 1 |
| `CXR_Model_TriangleMesh` | 3 | 0 | 0 |
| `CXR_Skeleton` | 2 | 0 | 2 |
| `CXR_VBOperator_GenAlphaLava` | 1 | 1 | 1 |
| `CXR_VBOperator_GenColorViewN` | 1 | 1 | 1 |
| `CXR_VBOperator_TextureAnim` | 1 | 1 | 1 |
| `CXRealityApp` | 1 | 0 | 0 |
| `CXW_SurfaceKeyFrame` | 1 | 0 | 0 |

CMWnd classes with two rows: `CMWnd_CubeMenu` (`+0x000` descriptor, `+0x03C`), `CMWnd_CubeButton`,
`CMWnd_CubeOptionButton` and `CMWnd_ModButton` (`+0x0D4` OnSetFocus, `+0x03C`), `CMWnd_ModGameMenu`
(`+0x074`, `+0x03C`), `CMWnd_ModBriefing`, `CMWnd_ModSelectClass` and `CMWnd_P4Dialogue` (`+0x078`,
`+0x03C`), and `CMWnd_CubeMenu_Select_SaveGame` (`+0x138`, which is not a slot, and `+0x03C`).

`CXR_Skeleton` shows `named 2` while `labelled 0`: both addresses are array-data helpers, named by
what they do, and neither row is a slot of that class. The same asymmetry shows in
`CWorld_ServerCore`, `CXR_Model_RocketTrail` and `CWBN_SearchResult` for `0x001CAB60`.

## The 27 that stay unresolved

Each keeps a reason. Twelve are the same addresses earlier passes refused, unchanged:
`0x0002DF70`, `0x00187E20`, `0x0022B810`, `0x00243540`, `0x0033B990`, `0x003DD5E0`, `0x003EB840`,
`0x003F2030`, `0x003FAC50` and the three `CXR_Model_TriangleMesh` slots. Their reports
(`thin-families-20261205.md`, `context-slots-20261205.md`, `review-queue-pass2-20261205.md`) are the
places to read them; nothing in this pass changed the evidence.

- **`0x000188D0` `CXRealityApp +0x024`.** A 2.7 KB frame reading `this+0x800` and `this+0x354` and
  building a camera record. `CXRealityApp` has no definition in the 2006 tree (only a friend
  declaration at `MConsole.h:72`) and the earlier `RenderStats` match was proved wrong
  (`backlog-20261205.md:107`).
- **`0x000896F0`** — see **Table ends**: an array-data free variant whose body does not loop over
  its count, so neither `FreeScalar` nor `ResetObjects` fits as written.
- **`0x000F8D90` `CRPG_Object_{Ammo,Collectable,CreatureAttack,Item,Melee,Pickup} +0x09C`.** Two
  arguments; it safe-casts the second against descriptor `0x00545FD0` and either calls that object's
  `+0x10C` or returns this+0x12C. The 2006 item declaration drifts by several slots by index 39
  (`source_slots` still maps `+0x078` as declared slot 31) and the candidates around the ammo block -
  `GetAmmo`, `GetAmmoDraw`, `DrawAmmo` - are described nowhere closely enough for the body to pick
  one.
- **`0x00101540` `CRPG_Object_{Drill,Gun,MiniGun,Rifle,ShotGun,ShotGun_Pit,Weapon} +0x09C`.**
  Returns `this+0x230` when the second argument is 1 and the int16 at `this+0x1F8` otherwise. Two
  ammunition-shaped fields, same index drift, no declaration that fixes which accessor this is.
- **`0x00114660` `CXR_Model_MuzzleFlame +0x090`.** 1.5 KB muzzle update using the fields at
  `this+0xD0`/`+0xC8` and a `CMTime` argument; the 2004 muzzle class has no header, and the
  neighbouring `+0x094` is the shared four-argument false stub.
- **`0x00194620` `CMWnd +0x03C`, the one labelled-but-unnamed address.** `SetFocus` is labelled in
  all 80 tables that carry it, but seeding a symbol moves the five-dump parser baseline from
  548/442/449/818 to 549/442/449/819: the translator folded the body into `0x001945B0`'s decode, and
  `name_from_profile.py` treats a known symbol inside a generated function's range as its own entry.
  The slot label is the name; the symbol stays unseeded, which is the same call the fork pass made.
- **`0x001ABEC0` `CWFrontEnd_Mod +0x0F8`.** `mov eax,[ecx+eax*4+0xC]; ret 4`, an indexed getter over
  the table at `+0x0C`. No `CWFrontEnd` or `CWFrontEnd_Mod` declaration has that shape
  (`frontend-slots-20261205.md:115`).
- **`0x001DED60` `CXR_BlockNav_Grid_GameWorld +0x030`.** Converts a box's two corners to cell
  coordinates with `m_CellsPerUnit` at grid+0x3C, then walks a 0x101C-stride hash unlinking tiles.
  No single declaration covers both halves, and `+0x018` already carries
  `nav_grid_cell_world_bounds`.
- **`0x001E0920` `CWBN_SearchResult +0x014`.** A three-statement reset: zero this+0x0C, destroy a
  `CStr`-like member at this+0x14, zero this+0x10. `CXBN_SearchResult` is only ever forward-declared
  in the tree (`AI_Pathfinder.h:53`), so there is nothing to read it against.
- **`0x00336480` `CTextureContainer_ShadowDecals +0x05C`** and **`0x00336B70` `+0x070`.**
  The class's tail arities are 2, 2, 4, 1, 1, 0, while the 2006 appended block declares
  `Shadow_Begin` (4), `Shadow_AddModel` (4), `Shadow_End` (1) and `Shadow_GetTextureID` (1); the two
  ladders do not line up, and `+0x070` returns a sign-extended byte member that no declared
  zero-argument accessor reads.
- **`0x00336D80` `CTextureContainer_Blur +0x060`.** Six arguments, 1.1 KB, and the Blur container is
  Xbox-only: there is no declaration in the tree to read it against.
- **`0x00354250` `CXW_SurfaceKeyFrame +0x014`.** Copies the layer arrays out of an argument object,
  so it is `operator=` or `Duplicate`; the body's second stack argument is a source object, which fits
  `operator=(const CXW_SurfaceKeyFrame&)` only if the hidden return pointer is the first, and the
  two candidates cannot be separated without knowing which.
- **`0x00368B60` `CXR_Model_Sky +0x048`.** One argument, read as a `CMTime` through the pointer, plus
  the sky member at `this+0x108`. `+0x048` is `PreRender` in the labelled `TriangleMesh` table, but
  that takes six arguments; the 2004 sky class has no header.
- **`0x003E9120` `CTextureContainer_Video_XMV +0x018`.** One argument; walks the stream array at
  `this+0x1C` against the clock. The 2004 XMV container is not in the tree, and the class's table
  does not follow the 2006 `CTextureContainer` order either.

## What the slots say about the classes

- `CMWnd_ModButton::OnSetFocus` does the `SYSTEM.CONSOLE` lookup that its 2006 body has commented
  out on the line after it: the shipped build still resolves the object, and no sound call follows.
  Three button classes share it.
- `CMWnd_CubeMenu_Select_SaveGame` has no appended virtuals at all: its 78 slots are `CMWnd_CubeMenu`'s
  byte for byte except for the descriptor, the destructor and the six CubeMenu overrides.
- `CTextureContainer_VirtualXTC2`'s descriptor array is 0x2C bytes per entry, not the 0x34 of the
  2006 unpacked `CTextureDesc` and not the 0x20 of the packed one, so the 2004 structure is a third
  layout; the `GetTextureDesc`/`GetTextureProperties` pair still reads its width, height, format and
  mipmap nibble at `+0x15..+0x1C`.
- `CXR_BlockNav_Grid_GameWorld` overrides the tile source and the layout setup (`+0x018`, `+0x02C`,
  `+0x030`) but inherits the cell accessor, which stays `0x00327180`.

## Files and verification

- `tools/function_names/known_families_slots.csv` - 109 rows appended, 251 -> 360. 76 are the
  `SetFocus` copies, 7 the `GetType`/`GetNumParams` copies, 26 the body-read slots (the 20 named
  addresses plus the six extra rows that share three of them).
- `tools/function_names/known_symbols.csv` - 20 rows, 888 -> 908, no duplicate VA, every VA a
  function start.
- `pipeline/omarchy-profile-20261203/dispositions-20261205.csv` - regenerated: 599 -> 619 named,
  2,272 -> 2,252 rejected.
- `pipeline/omarchy-profile-20261203/coverage-20261205.md` - the numbers table and audit trail
  refreshed (619 named, 908 symbol rows, 2,817 labelled slots), because the tool tests check those
  figures against the CSVs.
- `pipeline/omarchy-profile-20261203/cmwnd-subclass-slots-20261205.md` - this report.

`coverage.py --write` also rewrites `known_classes.csv` and `class-status-20261205.csv`. This pass is
not allowed to edit `known_classes.csv`, so both were restored to their committed contents; their
`labelled_slots` column therefore still shows the pre-pass counts, and the next `--write` will
refresh them together.

`python3 tools/function_names/coverage.py --audit-parser` still prints 548 / 442 / 449 / 818, PASS.
`--audit-csv`, `--audit-disposition`, `--audit-classes` and `--check` pass, and
`python3 -m unittest discover -s tools/function_names/tests` runs 22 tests, OK. Coverage after the
pass: 619 named of 2,871 observed (21.56%), 2,817 of 11,633 slots labelled (24.22%), 908 symbol rows.
