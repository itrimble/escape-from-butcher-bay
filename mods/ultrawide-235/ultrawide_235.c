/* ultrawide-235: Hor+ at pixel aspect 2.35, built as ultrawide_235.so.
 *
 * The 18 Mar 2021 3440x1440 guide (step 4, signed Me A230385) picks in-game
 * pixel aspect "1: 3 -> 2.35". That is this number. It is not a 3440x1440
 * mode, and the guide's Nvidia Inspector, Windows XP and console
 * antialias steps are not applied.
 *
 * Same viewport record as widescreen-16x10:
 *
 *   CWorld_ClientCore::Render_ModifyViewport (0x0022A6D0)
 *   +0x04  horizontal field of view, degrees
 *   +0x08  aspect ratio
 *
 *   tan(new_fov / 2) = tan(old_fov / 2) * 2.35 / old_aspect
 *
 * The plugin publishes 2.35 through RECOMP_WS_ASPECT only when it actually
 * takes the hook. Priority 0 loads it after the priority-10 mods, so
 * Widescreen and Zoom Lens keep the hook and the host aspect stays put.
 * Zoom Lens registers that hook with force.
 */
#include "efbb_mod_api.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define VIEWPORT_FOV_OFFSET    0x04u
#define VIEWPORT_ASPECT_OFFSET 0x08u
#define TARGET_ASPECT          2.35f
#define PI_F                   3.14159265358979323846f

static const EfbbModApi *s_api;

static void viewport_hook(void)
{
    uint32_t va = s_api->current_va();
    uint32_t esp = s_api->guest_esp();
    uint32_t ptr = 0;
    int have_arg = esp != 0
                   && s_api->read_guest(esp + 4u, &ptr, sizeof ptr) && ptr != 0;

    s_api->call_original(va);
    if (!have_arg)
        return;

    {
        float fov;
        float aspect;

        if (!s_api->read_guest(ptr + VIEWPORT_FOV_OFFSET, &fov, sizeof fov)
            || !s_api->read_guest(ptr + VIEWPORT_ASPECT_OFFSET, &aspect,
                                  sizeof aspect))
            return;
        if (!(fov > 10.0f && fov < 170.0f && aspect > 0.5f && aspect <= 3.0f))
            return;
        {
            float half = fov * 0.5f * (PI_F / 180.0f);
            float new_fov = 2.0f * atanf(tanf(half) * TARGET_ASPECT / aspect)
                            * (180.0f / PI_F);
            static int logged;
            float written = TARGET_ASPECT;

            if (!s_api->write_guest(ptr + VIEWPORT_ASPECT_OFFSET,
                                    &written, sizeof written)
                || !s_api->write_guest(ptr + VIEWPORT_FOV_OFFSET,
                                       &new_fov, sizeof new_fov))
                return;
            if (!logged) {
                logged = 1;
                s_api->log(0,
                           "ultrawide-235: viewport 0x%08X FOV %.4f -> %.4f "
                           "aspect %.4f -> 2.35",
                           ptr, (double)fov, (double)new_fov, (double)aspect);
            }
        }
    }
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    int rc;
    char text[32];

    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;
    rc = api->register_hook("ultrawide-235",
                            "wclient_render_modify_viewport",
                            EFBB_HOOK_REPLACE, viewport_hook, 0);
    /* -3 is the hook table's conflict code. The other mod keeps the slot. */
    if (rc == -3) {
        api->log(0, "ultrawide-235: viewport hook already taken. "
                    "Turn Widescreen and Zoom Lens off, then relaunch. "
                    "Aspect unchanged");
        return 0;
    }
    if (rc != 0) {
        api->log(1, "ultrawide-235: viewport hook failed (%d)", rc);
        return -1;
    }
    snprintf(text, sizeof text, "%.4f", (double)TARGET_ASPECT);
    setenv("RECOMP_WS_ASPECT", text, 1);
    api->log(0, "ultrawide-235: Hor+ 2.35, RECOMP_WS_ASPECT set");
    return 0;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
