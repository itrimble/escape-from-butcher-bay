/* shoulder-cam: an external third-person camera offset, built as
 * shoulder_cam.dylib / shoulder_cam.so.
 *
 * The plugin links no game symbols.  It replaces
 * CWClient_Mod::Render_GetCamera (0x00188870), chains to the untouched
 * function, and moves the returned view matrix's translation by a
 * configurable world-space offset along the camera's own right, forward and
 * up axes.  The result is a shoulder-level camera with the same look
 * direction; the 2D HUD is untouched.
 *
 * The camera record is 16 floats.  The shipped 4:3 view is a D3D-style view
 * matrix: rows 0/1/2 are right/forward/up and the translation sits in column
 * 3 (m[3], m[7], m[11]); row 3 is (0,0,0,1).  Moving the eye by `delta`
 * therefore subtracts R * delta from that column.  If a title hands over a
 * camera-to-world matrix instead (translation in row 3), the same offsets are
 * added there.
 *
 * RECOMP_CAM_RIGHT, RECOMP_CAM_UP and RECOMP_CAM_FORWARD are world units
 * (defaults 0.75, 0.25, 0.0).  RECOMP_CAM_TOGGLE names a file that must exist;
 * without it the plugin is always active.
 */
#include "efbb_mod_api.h"

#include <math.h>
#include <stdlib.h>
#include <unistd.h>

#define DEFAULT_RIGHT   0.75f
#define DEFAULT_UP      0.25f
#define DEFAULT_FORWARD 0.0f

static const EfbbModApi *s_api;
static int s_logged_camera;
static int s_logged_offset;
static float s_right = DEFAULT_RIGHT;
static float s_up = DEFAULT_UP;
static float s_forward = DEFAULT_FORWARD;

static float env_offset(const char *name, float def)
{
    const char *env = getenv(name);
    float value = (env && *env) ? (float)atof(env) : def;

    if (!(value >= -5.0f && value <= 5.0f))
        value = def;
    return value;
}

/* The camera function runs many times per frame.  A syscall per call cost
 * about a quarter of the frame rate, so the gate is re-read only every 64
 * calls; the capture flips it seconds apart. */
static int gate_open(void)
{
    static const char *toggle;
    static int checked;
    static int cached = 1;
    static unsigned tick;

    if (!checked) {
        checked = 1;
        toggle = getenv("RECOMP_CAM_TOGGLE");
        if (toggle == NULL || toggle[0] == '\0')
            toggle = NULL;
    }
    if (toggle == NULL)
        return 1;
    if ((tick++ & 63u) == 0u)
        cached = access(toggle, F_OK) == 0;
    return cached;
}

static void log_camera(uint32_t ptr, const float *m)
{
    s_api->log(0, "shoulder_cam: camera 0x%08X", ptr);
    s_api->log(0, "  %8.4f %8.4f %8.4f %8.4f", (double)m[0], (double)m[1],
               (double)m[2], (double)m[3]);
    s_api->log(0, "  %8.4f %8.4f %8.4f %8.4f", (double)m[4], (double)m[5],
               (double)m[6], (double)m[7]);
    s_api->log(0, "  %8.4f %8.4f %8.4f %8.4f", (double)m[8], (double)m[9],
               (double)m[10], (double)m[11]);
    s_api->log(0, "  %8.4f %8.4f %8.4f %8.4f", (double)m[12], (double)m[13],
               (double)m[14], (double)m[15]);
}

static void camera_hook(void)
{
    uint32_t va = s_api->current_va();
    uint32_t esp = s_api->guest_esp();
    uint32_t ptr = 0;
    int have_arg = esp != 0
                   && s_api->read_guest(esp + 4u, &ptr, sizeof ptr) && ptr != 0;

    s_api->call_original(va);
    if (!have_arg || !gate_open())
        return;

    {
        float m[16];
        float right = s_right;
        float up = s_up;
        float forward = s_forward;
        float tcol;
        float trow;
        const char *layout = "none";

        if (!s_api->read_guest(ptr, m, sizeof m))
            return;
        tcol = fabsf(m[3]) + fabsf(m[7]) + fabsf(m[11]);
        trow = fabsf(m[12]) + fabsf(m[13]) + fabsf(m[14]);
        if (!s_logged_camera) {
            s_logged_camera = 1;
            log_camera(ptr, m);
        }
        if (tcol > 1e-3f && trow < 1e-3f) {
            /* View matrix: translate the eye, t' = t - R * delta. */
            m[3]  -= m[0] * right + m[4] * forward + m[8] * up;
            m[7]  -= m[1] * right + m[5] * forward + m[9] * up;
            m[11] -= m[2] * right + m[6] * forward + m[10] * up;
            layout = "view";
        } else if (trow > 1e-3f && tcol < 1e-3f) {
            /* Camera-to-world: the position is row 3, the axes are rows. */
            m[12] += m[0] * right + m[4] * forward + m[8] * up;
            m[13] += m[1] * right + m[5] * forward + m[9] * up;
            m[14] += m[2] * right + m[6] * forward + m[10] * up;
            layout = "world";
        }
        if (!s_api->write_guest(ptr, m, sizeof m))
            return;
        if (!s_logged_offset) {
            s_logged_offset = 1;
            s_api->log(0,
                       "shoulder_cam: offset right=%.3f up=%.3f forward=%.3f "
                       "(%s layout)",
                       (double)right, (double)up, (double)forward, layout);
        }
    }
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;
    s_right = env_offset("RECOMP_CAM_RIGHT", DEFAULT_RIGHT);
    s_up = env_offset("RECOMP_CAM_UP", DEFAULT_UP);
    s_forward = env_offset("RECOMP_CAM_FORWARD", DEFAULT_FORWARD);
    return api->register_hook("shoulder-cam", "cwclient_mod_render_get_camera",
                              EFBB_HOOK_REPLACE, camera_hook, 0) == 0 ? 0 : -1;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
