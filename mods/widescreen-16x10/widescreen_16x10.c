/* widescreen-16x10: strict Hor+ at a 16:10 aspect, built as
 * widescreen_16x10.dylib / widescreen_16x10.so.
 *
 * The plugin links no game symbols.  It replaces
 * CWorld_ClientCore::Render_ModifyViewport (0x0022A6D0), the last edit to the
 * CRC_Viewport the engine copies into its render context, and rewrites two
 * fields:
 *
 *   +0x04  horizontal field of view, degrees
 *   +0x08  aspect ratio
 *
 * The vertical field of view is what the shipped 4:3 view was composed for, so
 * the new horizontal angle is derived from it rather than set to a constant:
 *
 *   tan(new_fov / 2) = tan(old_fov / 2) * new_aspect / old_aspect
 *
 * With the shipped 90 degrees at 4:3 that is 100.3889 degrees at 16:10;
 * RECOMP_WS_ASPECT overrides the aspect (default 1.6).  The mod manifest does
 * not set an aspect, and the plugin publishes the chosen value through
 * RECOMP_WS_ASPECT for the host renderer, which uses the same number to size
 * its internal target, present it, and keep the 2D HUD in a centred 4:3
 * pillarbox.
 *
 * RECOMP_WS_TOGGLE names a file that must exist for the change to apply.  The
 * host uses the same gate, so a single boot can dump an unmodified frame and
 * a modded frame from the same camera.
 */
#include "efbb_mod_api.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define VIEWPORT_FOV_OFFSET    0x04u
#define VIEWPORT_ASPECT_OFFSET 0x08u
#define DEFAULT_ASPECT         1.6f
#define MIN_ASPECT             1.0f
#define MAX_ASPECT             3.0f
#define PI_F                   3.14159265358979323846f

static const EfbbModApi *s_api;
static float s_aspect = DEFAULT_ASPECT;

static int gate_open(void)
{
    const char *toggle = getenv("RECOMP_WS_TOGGLE");

    return toggle == NULL || toggle[0] == '\0' || access(toggle, F_OK) == 0;
}

static float read_aspect(void)
{
    const char *env = getenv("RECOMP_WS_ASPECT");
    float aspect = (env && *env) ? (float)atof(env) : DEFAULT_ASPECT;

    if (!(aspect >= MIN_ASPECT && aspect <= MAX_ASPECT))
        aspect = DEFAULT_ASPECT;
    return aspect;
}

static void viewport_hook(void)
{
    uint32_t va = s_api->current_va();
    uint32_t esp = s_api->guest_esp();
    uint32_t ptr = 0;
    int have_arg = esp != 0
                   && s_api->read_guest(esp + 4u, &ptr, sizeof ptr) && ptr != 0;

    /* Run the game's own override first: it may write the viewport. */
    s_api->call_original(va);
    if (!have_arg || !gate_open())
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
            float new_fov = 2.0f * atanf(tanf(half) * s_aspect / aspect)
                            * (180.0f / PI_F);
            static int logged;

            if (!s_api->write_guest(ptr + VIEWPORT_ASPECT_OFFSET,
                                    &s_aspect, sizeof s_aspect)
                || !s_api->write_guest(ptr + VIEWPORT_FOV_OFFSET,
                                       &new_fov, sizeof new_fov))
                return;
            if (!logged) {
                logged = 1;
                s_api->log(0,
                           "widescreen_16x10: viewport 0x%08X FOV %.4f -> %.4f "
                           "aspect %.4f -> %.4f",
                           ptr, (double)fov, (double)new_fov,
                           (double)aspect, (double)s_aspect);
            }
        }
    }
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    char text[32];

    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;
    s_aspect = read_aspect();

    /* The host renderer reads the same variable before it builds its render
     * config.  Publish the default so enabling the mod is enough. */
    if (getenv("RECOMP_WS_ASPECT") == NULL) {
        snprintf(text, sizeof text, "%.4f", (double)s_aspect);
        setenv("RECOMP_WS_ASPECT", text, 1);
    }

    return api->register_hook("widescreen-16x10",
                              "wclient_render_modify_viewport",
                              EFBB_HOOK_REPLACE, viewport_hook, 0) == 0 ? 0 : -1;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
