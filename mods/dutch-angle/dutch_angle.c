/* dutch-angle: an external code mod, built as dutch_angle.dylib / .so.
 *
 * It links no game symbols.  Everything it needs arrives through EfbbModApi:
 * the hook registration, the camera argument, guest reads/writes and the
 * original-function chain.  The effect is a 14-degree roll of the camera
 * basis (right and up rows) about the forward row; the 2D HUD stays level. */
#include "efbb_mod_api.h"

#include <math.h>

#define CAMERA_ROLL_DEGREES 14.0f

static const EfbbModApi *s_api;

static void camera_roll(void)
{
    uint32_t va = s_api->current_va();
    uint32_t esp = s_api->guest_esp();
    uint32_t ptr = 0;
    static int logged;
    int have_arg = esp != 0
                   && s_api->read_guest(esp + 4u, &ptr, sizeof ptr) && ptr != 0;

    s_api->call_original(va);
    if (have_arg) {
        float m[16];
        const float angle = CAMERA_ROLL_DEGREES * 3.14159265358979f / 180.0f;
        const float c = cosf(angle);
        const float s = sinf(angle);
        int col;

        if (s_api->read_guest(ptr, m, sizeof m)) {
            for (col = 0; col < 4; col++) {
                float a = m[col];       /* right, row0 */
                float b = m[8 + col];   /* up,    row2 */
                m[col] = c * a + s * b;
                m[8 + col] = -s * a + c * b;
            }
            s_api->write_guest(ptr, m, sizeof m);
            if (!logged) {
                logged = 1;
                s_api->log(0, "camera_roll: camera 0x%08X rolled %.1f degrees",
                           ptr, (double)CAMERA_ROLL_DEGREES);
            }
        }
    }
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;
    return api->register_hook("dutch-angle", "cwclient_mod_render_get_camera",
                              EFBB_HOOK_REPLACE, camera_roll, 0) == 0 ? 0 : -1;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
