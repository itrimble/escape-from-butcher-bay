/* Clean-room, zero-symbol Xbox guest struct offsets and typed helpers for
 * EfbbModApi v1 plugins.
 *
 * Every offset, flag bit, and size constant in this header is verified directly
 * against Xbox retail lifted C (src/recomp/gen/) as documented in
 * docs/game-map/structs.md.  Do not mix PC Developer's Cut offsets here.
 *
 * Usage in a plugin:
 *   #include "efbb_mod_api.h"
 *   #include "efbb_game_offsets.h"
 */
#ifndef EFBB_GAME_OFFSETS_H
#define EFBB_GAME_OFFSETS_H

#include <stddef.h>
#include <stdint.h>

/* ---- Global Guest Constants, Vtables & Viewport Stack --------------------- */
#define EFBB_VA_TICK_TIME_CONST              0x00518FE8u /* const float 0.05f (20 Hz) */
#define EFBB_VT_CWOBJECT_CHARACTER           0x00502828u /* CWObject_Character vtable */
#define EFBB_VA_RC_VP_STACK_PTR              0x00559AB0u /* CRenderContext vp stack ptr (+0x18 = CRC_Viewport*) */
#define EFBB_VA_RC_VP_STACK_INDEX            0x00559AB4u /* int32_t top-of-stack viewport index */

/* ---- CRC_Viewport (0x13C bytes, 0 B drift vs PC MSystem.dll) ------------ */
#define EFBB_VIEWPORT_SIZE                   0x13Cu
#define EFBB_OFF_VIEWPORT_B_ORTHO            0x000u /* int32_t */
#define EFBB_OFF_VIEWPORT_FOV                0x004u /* float (degrees, default 90.0f) */
#define EFBB_OFF_VIEWPORT_FOV_ASPECT         0x008u /* float (default 1.3333334f) */
#define EFBB_OFF_VIEWPORT_SCALE              0x00Cu /* float (default 1.0f) */
#define EFBB_OFF_VIEWPORT_ASPECT_RATIO       0x010u /* float (default 1.0f) */
#define EFBB_OFF_VIEWPORT_PIXEL_ASPECT_X     0x014u /* float */
#define EFBB_OFF_VIEWPORT_PIXEL_ASPECT_Y     0x018u /* float */
#define EFBB_OFF_VIEWPORT_X_SCALE            0x01Cu /* float */
#define EFBB_OFF_VIEWPORT_Y_SCALE            0x020u /* float */
#define EFBB_OFF_VIEWPORT_FRONT_PLANE        0x024u /* float (default 4.0f) */
#define EFBB_OFF_VIEWPORT_BACK_PLANE         0x028u /* float (default 2048.0f) */
#define EFBB_OFF_VIEWPORT_CLIP               0x02Cu /* int32_t[6] (CClipRect) */
#define EFBB_OFF_VIEWPORT_RECT               0x044u /* int32_t[4] (CRct) */
#define EFBB_OFF_VIEWPORT_B_DIRTY            0x054u /* uint8_t (1 = rebuild proj) */
#define EFBB_OFF_VIEWPORT_PROJ_MATRIX        0x058u /* float[16] (CMat4Dfp32) */
#define EFBB_OFF_VIEWPORT_N_VIEW_VERTICES    0x098u /* int32_t */
#define EFBB_OFF_VIEWPORT_VIEW_VERTICES      0x09Cu /* float[24] (CVec3Dfp32[8]) */
#define EFBB_OFF_VIEWPORT_VIEW_PLANES        0x0FCu /* float[16] (CPlane3Dfp32[4]) */

/* ---- CWObject_CoreData / CWObject / CWObject_Character ------------------ */
#define EFBB_OFF_OBJ_ROT_VEL                 0x044u /* float[4] (CAxisRotfp32) */
#define EFBB_OFF_OBJ_VEL                     0x054u /* float[3] (vx, vy, vz) */
#define EFBB_OFF_OBJ_LAST_POS_MATRIX         0x068u /* float[16] (CMat4Dfp32) */
#define EFBB_OFF_OBJ_POS_MATRIX              0x0A8u /* float[16] (CMat4Dfp32) */
#define EFBB_OFF_OBJ_POS                     0x0D8u /* float[3] (x, y, z) */
#define EFBB_OFF_OBJ_CLIENT_FLAGS            0x134u /* uint32_t */
#define EFBB_OFF_OBJ_I_CLASS                 0x138u /* uint32_t */
#define EFBB_OFF_OBJ_I_OBJECT                0x13Cu /* uint16_t */
#define EFBB_OFF_OBJ_DATA1                   0x164u /* uint32_t (PhysType >> 12 & 0xF) */
#define EFBB_OFF_OBJ_CLIENT_DATA_PTR         0x184u /* CWO_Character_ClientData* */

#define EFBB_OBJ_CLIENTFLAG_CUTSCENE         0x04000000u

/* PhysType extracted via (m_Data1 >> 12) & 0xFu */
#define EFBB_PHYS_TYPE_SHIFT                 12u
#define EFBB_PHYS_TYPE_MASK                  0xFu
#define EFBB_PHYS_TYPE_STAND                 0
#define EFBB_PHYS_TYPE_CROUCH                1
#define EFBB_PHYS_TYPE_NOCLIP                2
#define EFBB_PHYS_TYPE_DEAD                  3
#define EFBB_PHYS_TYPE_LADDER                4
#define EFBB_PHYS_TYPE_SPECTATOR             5

/* CWObject_Character server-only fields */
#define EFBB_OFF_CHAR_WSERVER_PTR            0x1D0u /* CWServer_Mod* */
#define EFBB_OFF_CHAR_RPG_PTR                0x1E4u /* CRPG_Object_Char* */
#define EFBB_OFF_CHAR_FLAGS                  0x1FCu /* uint32_t */
#define EFBB_OFF_CHAR_STEALTH_TICKS          0x3B4u /* int32_t (PC: +0x3B0) */
#define EFBB_OFF_CHAR_STEALTH_MAX_TICKS      0x3B8u /* int32_t (PC: +0x3B4) */
#define EFBB_OFF_CHAR_AI_PTR                 0x410u /* CAI_Core* */

#define EFBB_CHAR_FLAG_NONIGHTVISION         0x00100000u

/* ---- CWO_Character_ClientData (*(CWObject+0x184)) ----------------------- */
#define EFBB_OFF_CHAR_CD_DIRTY_MASK          0x000Cu /* uint32_t */
#define EFBB_OFF_CHAR_CD_CONTROL_DT          0x0024u /* float */
#define EFBB_OFF_CHAR_CD_LOOK_ROLL           0x01E8u /* float (turns [0..1)) */
#define EFBB_OFF_CHAR_CD_LOOK_PITCH          0x01ECu /* float (turns [-0.249..0.249]) */
#define EFBB_OFF_CHAR_CD_LOOK_YAW            0x01F0u /* float (turns [0..1)) */
#define EFBB_OFF_CHAR_CD_CONTROL_PRESS       0x01F4u /* uint32_t */
#define EFBB_OFF_CHAR_CD_HEALTH              0x090Cu /* uint8_t (0..255) */
#define EFBB_OFF_CHAR_CD_PHYS_FLAGS          0x0910u /* uint8_t */
#define EFBB_OFF_CHAR_CD_ITEM0_NUM           0x099Cu /* int16_t (primary ammo) */
#define EFBB_OFF_CHAR_CD_ITEM1_NUM           0x099Eu /* int16_t (secondary count) */
#define EFBB_OFF_CHAR_CD_ITEM0_FLAGS         0x0A40u /* uint8_t (0 = unarmed) */
#define EFBB_OFF_CHAR_CD_ITEM0_MODELS        0x0A42u /* int16_t[4] */
#define EFBB_OFF_CHAR_CD_ITEM1_FLAGS         0x0AC8u /* uint8_t */
#define EFBB_OFF_CHAR_CD_ITEM1_MODELS        0x0ACAu /* int16_t[4] */
#define EFBB_OFF_CHAR_CD_MONEY               0x0B50u /* int16_t */
#define EFBB_OFF_CHAR_CD_STEALTH_VISIBILITY  0x0B78u /* uint8_t (0..255 light exp) */
#define EFBB_OFF_CHAR_CD_EXTRA_FLAGS         0x0C04u /* uint32_t */
#define EFBB_OFF_CHAR_CD_MAX_HEALTH          0x0C50u /* uint8_t (0..255) */
#define EFBB_OFF_CHAR_CD_PHYS_WIDTH          0x0C52u /* uint8_t */
#define EFBB_OFF_CHAR_CD_PHYS_HEIGHT         0x0C53u /* uint8_t */
#define EFBB_OFF_CHAR_CD_PHYS_HEIGHT_CROUCH  0x0C54u /* uint8_t */
#define EFBB_OFF_CHAR_CD_I_PLAYER            0x0C6Eu /* int16_t (-1 = NPC, >= 0 = player) */
#define EFBB_OFF_CHAR_CD_BACKPLANE           0x0D74u /* float */
#define EFBB_OFF_CHAR_CD_EYESHINE            0x117Cu /* uint8_t (PC: +0x11BC) */

#define EFBB_CHAR_DIRTY_HEALTH               0x00000001u
#define EFBB_CHAR_DIRTY_ITEM_NUM             0x00000010u
#define EFBB_CHAR_DIRTY_ITEM_FLAGS           0x00000080u
#define EFBB_CHAR_DIRTY_STEALTH              0x00000800u
#define EFBB_CHAR_DIRTY_EXTRA_FLAGS          0x00004000u
#define EFBB_CHAR_DIRTY_MAX_HEALTH           0x00008000u
#define EFBB_CHAR_DIRTY_EYESHINE             0x00008000u

#define EFBB_CONTROLBITS_JUMP                0x00000001u
#define EFBB_CONTROLBITS_CROUCH              0x00000008u

/* ---- CRPG_Object_Char / CRPG_Object_Item / CRPG_Object_Gun / CAI_Core --- */
#define EFBB_OFF_RPG_CHAR_CHILDREN           0x0018u /* TArray<CRPG_Object*>* */
#define EFBB_OFF_RPG_CHAR_ATTRIB_ARRAY       0x0020u /* TThinArray<int16_t>* */
#define EFBB_OFF_RPG_CHAR_MANAREG_DELAY      0x0054u /* int32_t */
#define EFBB_OFF_RPG_CHAR_MANAREG_AMOUNT     0x005Cu /* int32_t */
#define EFBB_OFF_RPG_CHAR_MANAREG_RATE       0x0060u /* int32_t */
#define EFBB_OFF_RPG_CHAR_HEALTH_REC_DELAY   0x006Cu /* int32_t */

#define EFBB_OFF_RPG_ITEM_NUM_ITEMS          0x012Cu /* int32_t */
#define EFBB_OFF_RPG_ITEM_FLAGS              0x014Cu /* uint8_t */
#define EFBB_OFF_RPG_GUN_LOADED_AMMO         0x01F8u /* int16_t */
#define EFBB_OFF_RPG_GUN_MAGAZINE_AMMO       0x0230u /* int32_t */

#define EFBB_OFF_AI_CORE_STEALTH_TENSION     0x0364u /* int32_t (0..3) */
#define EFBB_OFF_AI_CORE_STEALTH_TICK        0x0368u /* int32_t */

/* ---- CGameContext / CGameContextMod ------------------------------------- */
#define EFBB_OFF_GAMECTX_FLAGS               0x0084u /* uint32_t */
#define EFBB_OFF_GAMECTX_REQ_MAP_CSTR        0x00F8u /* CStr (data ptr at +0x00FC) */
#define EFBB_OFF_GAMECTX_CUR_MAP_CSTR        0x0100u /* CStr (data ptr at +0x0104) */
#define EFBB_OFF_GAMECTX_WSERVER_PTR         0x0128u /* CWServer_Mod* */
#define EFBB_OFF_GAMECTX_WCLIENTS_PTR        0x0130u /* TArray<CWClient_Mod*>* */
#define EFBB_OFF_GAMECTX_FRONTEND_PTR        0x0134u /* CWFrontEnd_Mod* */
#define EFBB_OFF_GAMECTX_MOD_DEFER_FLAGS     0x1214u /* uint32_t */

/* ---- CWClient_Mod / CWorld_ClientCore ----------------------------------- */
#define EFBB_OFF_WCLIENT_MODE                0x0234u /* uint32_t */
#define EFBB_OFF_WCLIENT_STATE               0x0238u /* uint32_t */
#define EFBB_OFF_WCLIENT_I_LOCAL_PLAYER      0x0248u /* int32_t */
#define EFBB_OFF_WCLIENT_I_GAME_OBJ          0x024Cu /* int32_t */
#define EFBB_OFF_WCLIENT_LAST_CAMERA         0x0564u /* float[16] (CMat4Dfp32) */
#define EFBB_OFF_WCLIENT_LAST_VIEWPORT       0x05A4u /* CRC_Viewport (0x13C B) */
#define EFBB_OFF_WCLIENT_TIME_SCALE          0x0870u /* float */
#define EFBB_OFF_WCLIENT_GAME_TICK           0x0874u /* int32_t */
#define EFBB_OFF_WCLIENT_RENDER_TICK_FRAC    0x0880u /* float */
#define EFBB_OFF_WCLIENT_OBJECTS_ARRAY       0x0B0Cu /* TArray<CWObject_Client*>* */
#define EFBB_OFF_WCLIENT_CLIENT_OBJS_ARRAY   0x0B18u /* TArray<CWObject_Client*>* */
#define EFBB_OFF_WCLIENT_CLIENT_OBJ_BASE     0x0B1Cu /* int32_t */
#define EFBB_OFF_WCLIENT_LAST_LOOK_TIME      0x1720u /* double */
#define EFBB_OFF_WCLIENT_CONTROL_PRESS       0x1778u /* uint32_t */
#define EFBB_OFF_WCLIENT_SP_WND              0x1784u /* CMWnd* (non-NULL = fullscr GUI) */
#define EFBB_OFF_WCLIENT_HUD_FLAGS           0x1CD0u /* uint32_t (bit 0x02 = HideHud) */
#define EFBB_OFF_WCLIENT_LOOK_VEL_X          0x1CD4u /* float */
#define EFBB_OFF_WCLIENT_LOOK_VEL_Y          0x1CD8u /* float */
#define EFBB_OFF_WCLIENT_ENVBOX_PHASE        0x1D0Cu /* int32_t */

#define EFBB_WCLIENT_MODE_PAUSE              0x00000020u
#define EFBB_WCLIENT_STATE_INGAME            3u
#define EFBB_WCLIENT_HUD_HIDE                0x00000002u

/* ---- CWServer_Mod / CWorld_ServerCore / CWFrontEnd_Mod ------------------ */
#define EFBB_OFF_WSERVER_WORLD_NAME_CSTR     0x021Cu /* CStr (data ptr at +0x0220) */
#define EFBB_OFF_WSERVER_MODE                0x0248u /* uint32_t */
#define EFBB_OFF_WSERVER_TIME_SCALE          0x0270u /* float */
#define EFBB_OFF_WSERVER_GAME_TIME           0x0278u /* double */
#define EFBB_OFF_WSERVER_GAME_TICK           0x02E0u /* int32_t */

#define EFBB_WSERVER_MODE_PAUSE              0x00000080u

#define EFBB_OFF_FRONTEND_DESKTOP_PTR        0x000Cu /* CMWnd* (non-NULL = menu open) */
#define EFBB_OFF_FRONTEND_GAMECTX_PTR        0x0014u /* CGameContext* */
#define EFBB_OFF_FRONTEND_CUBE_SHOULD_RENDER 0x83C4u /* uint8_t */

/* ---- Typed Guest Memory & Domain Helpers (when EfbbModApi is included) ---- */
#ifdef EFBB_MOD_API_H

static inline int efbb_read_u8(const EfbbModApi *api, uint32_t va, uint8_t *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_read_i16(const EfbbModApi *api, uint32_t va, int16_t *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_read_u16(const EfbbModApi *api, uint32_t va, uint16_t *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_read_u32(const EfbbModApi *api, uint32_t va, uint32_t *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_read_i32(const EfbbModApi *api, uint32_t va, int32_t *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_read_f32(const EfbbModApi *api, uint32_t va, float *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_read_f64(const EfbbModApi *api, uint32_t va, double *out)
{
    return api != NULL && out != NULL && api->read_guest(va, out, sizeof *out);
}

static inline int efbb_write_u8(const EfbbModApi *api, uint32_t va, uint8_t val)
{
    return api != NULL && api->write_guest(va, &val, sizeof val);
}

static inline int efbb_write_i16(const EfbbModApi *api, uint32_t va, int16_t val)
{
    return api != NULL && api->write_guest(va, &val, sizeof val);
}

static inline int efbb_write_u32(const EfbbModApi *api, uint32_t va, uint32_t val)
{
    return api != NULL && api->write_guest(va, &val, sizeof val);
}

static inline int efbb_write_f32(const EfbbModApi *api, uint32_t va, float val)
{
    return api != NULL && api->write_guest(va, &val, sizeof val);
}

/* Read stack argument slot (slot 1 = [esp+4], slot 2 = [esp+8], ...). */
static inline int efbb_read_stack_u32(const EfbbModApi *api, uint32_t slot,
                                      uint32_t *out)
{
    uint32_t esp;
    if (api == NULL || out == NULL || slot == 0u)
        return 0;
    esp = api->guest_esp();
    if (esp == 0u)
        return 0;
    return api->read_guest(esp + slot * 4u, out, sizeof *out);
}

static inline int efbb_viewport_set_fov(const EfbbModApi *api, uint32_t vp_va,
                                        float fov_deg)
{
    return efbb_write_f32(api, vp_va + EFBB_OFF_VIEWPORT_FOV, fov_deg)
           && efbb_write_u8(api, vp_va + EFBB_OFF_VIEWPORT_B_DIRTY, 1u);
}

static inline int efbb_viewport_set_aspect(const EfbbModApi *api, uint32_t vp_va,
                                           float fov_aspect)
{
    return efbb_write_f32(api, vp_va + EFBB_OFF_VIEWPORT_FOV_ASPECT, fov_aspect)
           && efbb_write_u8(api, vp_va + EFBB_OFF_VIEWPORT_B_DIRTY, 1u);
}

static inline int efbb_obj_get_pos(const EfbbModApi *api, uint32_t obj_va,
                                   float out_xyz[3])
{
    return api != NULL && out_xyz != NULL
           && api->read_guest(obj_va + EFBB_OFF_OBJ_POS, out_xyz,
                              sizeof(float) * 3u);
}

static inline int efbb_obj_get_vel(const EfbbModApi *api, uint32_t obj_va,
                                   float out_xyz[3])
{
    return api != NULL && out_xyz != NULL
           && api->read_guest(obj_va + EFBB_OFF_OBJ_VEL, out_xyz,
                              sizeof(float) * 3u);
}

static inline int efbb_mat4_read(const EfbbModApi *api, uint32_t va,
                                 float out_m[16])
{
    return api != NULL && out_m != NULL
           && api->read_guest(va, out_m, sizeof(float) * 16u);
}

static inline int efbb_mat4_write(const EfbbModApi *api, uint32_t va,
                                  const float m[16])
{
    return api != NULL && m != NULL
           && api->write_guest(va, m, sizeof(float) * 16u);
}

static inline int efbb_obj_get_phys_type(const EfbbModApi *api, uint32_t obj_va,
                                         int *out_phys)
{
    uint32_t data1 = 0;
    if (out_phys == NULL || !efbb_read_u32(api, obj_va + EFBB_OFF_OBJ_DATA1, &data1))
        return 0;
    *out_phys = (int)((data1 >> EFBB_PHYS_TYPE_SHIFT) & EFBB_PHYS_TYPE_MASK);
    return 1;
}

static inline int efbb_obj_set_phys_type(const EfbbModApi *api, uint32_t obj_va,
                                         int phys_type)
{
    uint32_t data1 = 0;
    uint32_t mask = EFBB_PHYS_TYPE_MASK << EFBB_PHYS_TYPE_SHIFT;
    uint32_t bits = ((uint32_t)phys_type & EFBB_PHYS_TYPE_MASK) << EFBB_PHYS_TYPE_SHIFT;
    if (!efbb_read_u32(api, obj_va + EFBB_OFF_OBJ_DATA1, &data1))
        return 0;
    return efbb_write_u32(api, obj_va + EFBB_OFF_OBJ_DATA1, (data1 & ~mask) | bits);
}

static inline int efbb_char_cd_is_player(const EfbbModApi *api, uint32_t cd_va,
                                         int *out_is_player)
{
    int16_t idx = -1;
    if (out_is_player == NULL
        || !efbb_read_i16(api, cd_va + EFBB_OFF_CHAR_CD_I_PLAYER, &idx))
        return 0;
    *out_is_player = (idx >= 0) ? 1 : 0;
    return 1;
}

static inline int efbb_char_get_client_data(const EfbbModApi *api, uint32_t obj_va,
                                            uint32_t *out_cd_va)
{
    return efbb_read_u32(api, obj_va + EFBB_OFF_OBJ_CLIENT_DATA_PTR, out_cd_va)
           && *out_cd_va != 0u;
}

static inline int efbb_char_cd_get_health(const EfbbModApi *api, uint32_t cd_va,
                                          uint8_t *out_hp, uint8_t *out_max_hp)
{
    if (out_hp != NULL && !efbb_read_u8(api, cd_va + EFBB_OFF_CHAR_CD_HEALTH, out_hp))
        return 0;
    if (out_max_hp != NULL
        && !efbb_read_u8(api, cd_va + EFBB_OFF_CHAR_CD_MAX_HEALTH, out_max_hp))
        return 0;
    return 1;
}

static inline int efbb_char_cd_get_eyeshine(const EfbbModApi *api, uint32_t cd_va,
                                            uint8_t *out_on)
{
    return efbb_read_u8(api, cd_va + EFBB_OFF_CHAR_CD_EYESHINE, out_on);
}

static inline int efbb_char_cd_set_eyeshine(const EfbbModApi *api, uint32_t cd_va,
                                            uint8_t on)
{
    uint32_t dirty = 0;
    if (!efbb_write_u8(api, cd_va + EFBB_OFF_CHAR_CD_EYESHINE, on ? 1u : 0u))
        return 0;
    if (!efbb_read_u32(api, cd_va + EFBB_OFF_CHAR_CD_DIRTY_MASK, &dirty))
        return 0;
    return efbb_write_u32(api, cd_va + EFBB_OFF_CHAR_CD_DIRTY_MASK,
                          dirty | EFBB_CHAR_DIRTY_EYESHINE);
}

static inline int efbb_char_cd_get_look(const EfbbModApi *api, uint32_t cd_va,
                                        float *out_pitch_turns,
                                        float *out_yaw_turns)
{
    if (out_pitch_turns != NULL
        && !efbb_read_f32(api, cd_va + EFBB_OFF_CHAR_CD_LOOK_PITCH, out_pitch_turns))
        return 0;
    if (out_yaw_turns != NULL
        && !efbb_read_f32(api, cd_va + EFBB_OFF_CHAR_CD_LOOK_YAW, out_yaw_turns))
        return 0;
    return 1;
}

static inline int efbb_char_cd_get_stealth(const EfbbModApi *api, uint32_t cd_va,
                                           uint8_t *out_vis)
{
    return efbb_read_u8(api, cd_va + EFBB_OFF_CHAR_CD_STEALTH_VISIBILITY, out_vis);
}

static inline int efbb_char_cd_get_primary_ammo(const EfbbModApi *api,
                                                uint32_t cd_va,
                                                int16_t *out_ammo)
{
    return efbb_read_i16(api, cd_va + EFBB_OFF_CHAR_CD_ITEM0_NUM, out_ammo);
}

static inline int efbb_client_is_paused(const EfbbModApi *api, uint32_t client_va,
                                        int *out_paused)
{
    uint32_t mode = 0;
    if (out_paused == NULL
        || !efbb_read_u32(api, client_va + EFBB_OFF_WCLIENT_MODE, &mode))
        return 0;
    *out_paused = (mode & EFBB_WCLIENT_MODE_PAUSE) != 0u ? 1 : 0;
    return 1;
}

#endif /* EFBB_MOD_API_H */

#endif /* EFBB_GAME_OFFSETS_H */
