/* trailer-director: zero-symbol cinematic camera, HUD hide, Eyeshine cue &
 * NoClip plugin, built as trailer_director.dylib / trailer_director.so.
 *
 * Links no game symbols: everything arrives through EfbbModApi v1 and the
 * verified Xbox struct offsets in mods/include/efbb_game_offsets.h.
 *
 * Hook targets (registered via api->register_hook):
 *   - CWClient_Mod::Render_GetCamera             (0x00188870)
 *   - CWClient_Mod::Render_GUI                   (0x00187D90)
 *   - CWObject_Character::OnRefresh_ServerOnly   (0x0013EDF0)
 *   - CGameContext::RenderClient                 (0x000242F0)
 */
#include "efbb_mod_api.h"
#include "efbb_game_offsets.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PI_F 3.14159265358979323846f
#define DEFAULT_PAN_FRAMES 120

typedef struct {
    const char *path;
    uint32_t tick;
    int cached;
} toggle_gate_t;

static const EfbbModApi *s_api;

static int s_hide_hud_env;
static toggle_gate_t s_hud_gate;
static int s_last_hud_hidden = -1;
static uint32_t s_client_va;

static float s_pan[5]; /* dx, dy, dz, dyaw, dpitch */
static int s_pan_active;
static int s_pan_frames = DEFAULT_PAN_FRAMES;
static int s_pan_step;
static toggle_gate_t s_pan_gate;

static int s_eyeshine_at_frame = -1;
static toggle_gate_t s_eyeshine_gate;
static int s_eyeshine_state = -1;

static int s_noclip_env;
static toggle_gate_t s_noclip_gate;
static int s_noclip_state = -1;
static uint32_t s_player_obj_va;

static uint32_t s_gui_frame;

/* Parse a base-10 integer without calling atoi/strtol (not in check_mods allowlist). */
static int parse_int(const char *s, int def)
{
    int sign = 1;
    int acc = 0;
    int digits = 0;

    if (s == NULL || s[0] == '\0')
        return def;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        acc = acc * 10 + (*s - '0');
        digits++;
        s++;
    }
    return digits > 0 ? sign * acc : def;
}

static int parse_csv_floats(const char *s, float out[5])
{
    int idx = 0;
    const char *p = s;

    memset(out, 0, sizeof(float) * 5u);
    if (s == NULL || s[0] == '\0')
        return 0;

    while (*p != '\0' && idx < 5) {
        char buf[48];
        size_t len = 0;

        while (*p != '\0' && *p != ',' && len + 1u < sizeof buf)
            buf[len++] = *p++;
        while (*p != '\0' && *p != ',')
            p++;
        buf[len] = '\0';
        out[idx++] = (float)atof(buf);
        if (*p == ',')
            p++;
    }
    return idx;
}

static float clampf(float v, float lo, float hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static float smoothstep01(float t)
{
    t = clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static int gate_is_open(toggle_gate_t *g, uint32_t mask, int default_open)
{
    if (g->path == NULL || g->path[0] == '\0')
        return default_open;
    if ((g->tick++ & mask) == 0u)
        g->cached = (access(g->path, F_OK) == 0) ? 1 : 0;
    return g->cached;
}

static void rotate_row_pair(float *row_a, float *row_b, float angle_rad)
{
    float c = cosf(angle_rad);
    float s = sinf(angle_rad);
    int col;

    for (col = 0; col < 3; col++) {
        float a = row_a[col];
        float b = row_b[col];
        row_a[col] = c * a + s * b;
        row_b[col] = -s * a + c * b;
    }
}

static void camera_hook(void)
{
    uint32_t va = s_api->current_va();
    uint32_t ptr = 0;
    int have_camera = s_pan_active && efbb_read_stack_u32(s_api, 1u, &ptr);
    float m[16];
    float t;
    float ease;
    float dx, dy, dz, yaw_rad, pitch_rad;
    float tcol, trow;

    s_api->call_original(va);
    if (!have_camera || ptr == 0u)
        return;
    if (!gate_is_open(&s_pan_gate, 63u, 1))
        return;

    if (s_pan_step < s_pan_frames)
        s_pan_step++;
    t = (s_pan_frames > 0) ? (float)s_pan_step / (float)s_pan_frames : 1.0f;
    ease = smoothstep01(t);

    dx = s_pan[0] * ease;
    dy = s_pan[1] * ease;
    dz = s_pan[2] * ease;
    yaw_rad = s_pan[3] * ease * (PI_F / 180.0f);
    pitch_rad = s_pan[4] * ease * (PI_F / 180.0f);

    if (!efbb_mat4_read(s_api, ptr, m))
        return;

    /* Rotate camera basis smoothly: pitch about right (row 0), yaw about up (row 2). */
    if (fabsf(pitch_rad) > 1e-6f)
        rotate_row_pair(&m[4], &m[8], pitch_rad);
    if (fabsf(yaw_rad) > 1e-6f)
        rotate_row_pair(&m[0], &m[4], yaw_rad);

    tcol = fabsf(m[3]) + fabsf(m[7]) + fabsf(m[11]);
    trow = fabsf(m[12]) + fabsf(m[13]) + fabsf(m[14]);
    if (tcol > 1e-3f && trow < 1e-3f) {
        /* View matrix: t' = t - R * delta */
        m[3]  -= m[0] * dx + m[4] * dz + m[8]  * dy;
        m[7]  -= m[1] * dx + m[5] * dz + m[9]  * dy;
        m[11] -= m[2] * dx + m[6] * dz + m[10] * dy;
    } else if (trow > 1e-3f && tcol < 1e-3f) {
        /* Camera-to-world: position sits in row 3 */
        m[12] += m[0] * dx + m[4] * dz + m[8]  * dy;
        m[13] += m[1] * dx + m[5] * dz + m[9]  * dy;
        m[14] += m[2] * dx + m[6] * dz + m[10] * dy;
    }

    (void)efbb_mat4_write(s_api, ptr, m);
}

static void capture_client_hook(void)
{
    uint32_t client_va = 0;

    if (efbb_read_stack_u32(s_api, 3u, &client_va)
        && client_va >= 0x00010000u && (client_va & 3u) == 0u) {
        if (s_client_va != client_va) {
            s_client_va = client_va;
            s_api->log(0, "trailer_director: CWClient_Mod @ 0x%08X", client_va);
        }
    }
}

static uint32_t find_player_obj_from_stack(uint32_t cd_va)
{
    uint32_t vt = 0;
    uint32_t cd_ptr = 0;
    uint32_t esp;
    uint32_t off;

    if (s_player_obj_va != 0u
        && efbb_read_u32(s_api, s_player_obj_va, &vt)
        && vt == EFBB_VT_CWOBJECT_CHARACTER
        && efbb_read_u32(s_api, s_player_obj_va + EFBB_OFF_OBJ_CLIENT_DATA_PTR,
                         &cd_ptr)
        && cd_ptr == cd_va) {
        return s_player_obj_va;
    }

    esp = s_api->guest_esp();
    if (esp == 0u)
        return 0u;

    for (off = 0x08u; off <= 0x800u; off += 4u) {
        uint32_t cand = 0;
        if (!efbb_read_u32(s_api, esp + off, &cand))
            continue;
        if (cand < 0x00010000u || (cand & 3u) != 0u)
            continue;
        if (efbb_read_u32(s_api, cand, &vt)
            && vt == EFBB_VT_CWOBJECT_CHARACTER
            && efbb_read_u32(s_api, cand + EFBB_OFF_OBJ_CLIENT_DATA_PTR,
                             &cd_ptr)
            && cd_ptr == cd_va) {
            if (s_player_obj_va != cand) {
                s_player_obj_va = cand;
                s_api->log(0, "trailer_director: player CWObject_Character @ 0x%08X",
                           cand);
            }
            return cand;
        }
    }
    return 0u;
}

static void gui_hook(void)
{
    uint32_t va = s_api->current_va();
    uint32_t client_va;
    uint32_t saved_hud_flags = 0;
    int have_flags = 0;
    int hide;

    s_gui_frame++;
    hide = s_hide_hud_env || gate_is_open(&s_hud_gate, 15u, 0);
    if (hide != s_last_hud_hidden) {
        s_last_hud_hidden = hide;
        s_api->log(0, "trailer_director: HUD %s at frame %u",
                   hide ? "hidden" : "visible", s_gui_frame);
    }

    if (!hide) {
        s_api->call_original(va);
        return;
    }

    client_va = s_client_va;
    if (client_va != 0u
        && efbb_read_u32(s_api, client_va + EFBB_OFF_WCLIENT_HUD_FLAGS,
                         &saved_hud_flags)) {
        have_flags = 1;
        (void)efbb_write_u32(s_api, client_va + EFBB_OFF_WCLIENT_HUD_FLAGS,
                             saved_hud_flags | EFBB_WCLIENT_HUD_HIDE);
    }

    /* Always chain to original so __thiscall ret 4 cleans up esp. */
    s_api->call_original(va);

    if (have_flags) {
        (void)efbb_write_u32(s_api, client_va + EFBB_OFF_WCLIENT_HUD_FLAGS,
                             saved_hud_flags);
    }
}

static void character_refresh_hook(void)
{
    uint32_t va = s_api->current_va();
    uint32_t cd_va = 0;
    uint32_t obj_va = 0;
    int is_player = 0;

    if (!efbb_read_stack_u32(s_api, 1u, &cd_va) || cd_va == 0u
        || !efbb_char_cd_is_player(s_api, cd_va, &is_player) || !is_player) {
        s_api->call_original(va);
        return;
    }

    obj_va = find_player_obj_from_stack(cd_va);

    /* Apply Eyeshine & NoClip before call_original so OnRefresh_ServerOnly
     * immediately flushes m_DirtyMask (0x8000 << 16) on this same tick. */
    if (s_eyeshine_at_frame >= 0 || s_eyeshine_gate.path != NULL) {
        int want_eye = (s_eyeshine_at_frame >= 0
                        && (int)s_gui_frame >= s_eyeshine_at_frame)
                       || gate_is_open(&s_eyeshine_gate, 3u, 0);
        if (want_eye) {
            uint32_t cflags = 0;
            uint8_t cur_eye = 0;

            if (obj_va != 0u
                && efbb_read_u32(s_api, obj_va + EFBB_OFF_CHAR_FLAGS, &cflags)
                && (cflags & EFBB_CHAR_FLAG_NONIGHTVISION) != 0u) {
                (void)efbb_write_u32(s_api, obj_va + EFBB_OFF_CHAR_FLAGS,
                                     cflags & ~EFBB_CHAR_FLAG_NONIGHTVISION);
            }
            if (!efbb_char_cd_get_eyeshine(s_api, cd_va, &cur_eye)
                || cur_eye == 0u) {
                (void)efbb_char_cd_set_eyeshine(s_api, cd_va, 1u);
            }
            if (s_eyeshine_state != 1) {
                s_eyeshine_state = 1;
                s_api->log(0, "trailer_director: eyeshine ON at frame %u",
                           s_gui_frame);
            }
        } else if (s_eyeshine_state == 1) {
            (void)efbb_char_cd_set_eyeshine(s_api, cd_va, 0u);
            s_eyeshine_state = 0;
            s_api->log(0, "trailer_director: eyeshine OFF at frame %u",
                       s_gui_frame);
        }
    }

    if ((s_noclip_env != 0 || s_noclip_gate.path != NULL) && obj_va != 0u) {
        int want_noclip = s_noclip_env || gate_is_open(&s_noclip_gate, 3u, 0);
        if (want_noclip) {
            int phys = 0;
            if (!efbb_obj_get_phys_type(s_api, obj_va, &phys)
                || phys != EFBB_PHYS_TYPE_NOCLIP) {
                (void)efbb_obj_set_phys_type(s_api, obj_va,
                                             EFBB_PHYS_TYPE_NOCLIP);
            }
            if (s_noclip_state != 1) {
                s_noclip_state = 1;
                s_api->log(0, "trailer_director: noclip ON at frame %u",
                           s_gui_frame);
            }
        } else if (s_noclip_state == 1) {
            (void)efbb_obj_set_phys_type(s_api, obj_va, EFBB_PHYS_TYPE_STAND);
            s_noclip_state = 0;
            s_api->log(0, "trailer_director: noclip OFF at frame %u",
                       s_gui_frame);
        }
    }

    s_api->call_original(va);
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    const char *env;

    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;

    s_hide_hud_env = parse_int(getenv("RECOMP_DIRECTOR_HIDE_HUD"), 0) != 0;
    s_hud_gate.path = getenv("RECOMP_DIRECTOR_HUD_TOGGLE");

    env = getenv("RECOMP_DIRECTOR_PAN");
    if (env != NULL && env[0] != '\0' && parse_csv_floats(env, s_pan) > 0) {
        int i;
        for (i = 0; i < 5; i++) {
            if (fabsf(s_pan[i]) > 1e-6f) {
                s_pan_active = 1;
                break;
            }
        }
    }
    s_pan_frames = parse_int(getenv("RECOMP_DIRECTOR_PAN_FRAMES"),
                             DEFAULT_PAN_FRAMES);
    if (s_pan_frames < 1)
        s_pan_frames = 1;
    s_pan_gate.path = getenv("RECOMP_DIRECTOR_PAN_TOGGLE");

    s_eyeshine_at_frame = parse_int(getenv("RECOMP_DIRECTOR_EYESHINE_AT_FRAME"),
                                    -1);
    s_eyeshine_gate.path = getenv("RECOMP_DIRECTOR_EYESHINE_TOGGLE");

    s_noclip_env = parse_int(getenv("RECOMP_DIRECTOR_NOCLIP"), 0) != 0;
    s_noclip_gate.path = getenv("RECOMP_DIRECTOR_NOCLIP_TOGGLE");

    if (api->register_hook("trailer-director", "0x000242F0",
                           EFBB_HOOK_BEFORE, capture_client_hook, 0) != 0)
        return -1;
    if (s_pan_active
        && api->register_hook("trailer-director", "CWClient_Mod::Render_GetCamera",
                           EFBB_HOOK_REPLACE, camera_hook, 0) != 0)
        return -1;
    if (api->register_hook("trailer-director", "CWClient_Mod::Render_GUI",
                           EFBB_HOOK_REPLACE, gui_hook, 0) != 0)
        return -1;
    if (api->register_hook("trailer-director",
                           "CWObject_Character::OnRefresh_ServerOnly",
                           EFBB_HOOK_REPLACE, character_refresh_hook, 0) != 0)
        return -1;

    api->log(0,
             "trailer-director: ready (hide_hud=%d pan=%d eyeshine_frame=%d "
             "noclip=%d)",
             s_hide_hud_env, s_pan_active, s_eyeshine_at_frame, s_noclip_env);
    return 0;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
