/* zoom-lens: an external code mod, built as zoom_lens.dylib / zoom_lens.so.
 *
 * It links no game symbols.  Everything arrives through EfbbModApi: the hook
 * registration, the guest reads/writes and the original-function chain.  The
 * target is
 *
 *     CWClient_Mod::Render_ModifyViewport     (vtable +0x320, VA 0x0022A6D0)
 *
 * a name that is not in the per-function symbol table (that function's symbol
 * is `wclient_render_modify_viewport`); it resolves through the labelled
 * vtable slot, which is what the Class::Method resolver added.
 *
 * The method runs once per frame through the client object's vtable and fills
 * the CRC_Viewport the engine copies into its render context.  On the record
 * the FOV is the float at +0x04.  While /tmp/zoom-lens-on exists the hook
 * narrows the FOV to 65% of its shipped value, so the view zooms in; removing
 * the file restores it, and a before/after pair comes from one boot.
 */
#include "efbb_mod_api.h"

#include <unistd.h>

#define ZOOM_LENS_GATE "/tmp/zoom-lens-on"
#define ZOOM_LENS_SCALE 0.65f
#define ZOOM_LENS_MIN_FOV 20.0f

static const EfbbModApi *s_api;
static int s_zoomed_once;

static void zoom_viewport(void)
{
    uint32_t va = s_api->current_va();
    uint32_t esp = s_api->guest_esp();
    uint32_t ptr = 0;
    int have_arg = esp != 0 && s_api->read_guest(esp + 4u, &ptr, sizeof ptr)
                   && ptr != 0;

    s_api->call_original(va);
    if (!have_arg || access(ZOOM_LENS_GATE, F_OK) != 0)
        return;
    {
        float fov = 0.0f;

        if (!s_api->read_guest(ptr + 4u, &fov, sizeof fov))
            return;
        fov *= ZOOM_LENS_SCALE;
        if (fov < ZOOM_LENS_MIN_FOV)
            fov = ZOOM_LENS_MIN_FOV;
        if (!s_api->write_guest(ptr + 4u, &fov, sizeof fov))
            return;
        if (!s_zoomed_once) {
            s_api->log(0, "zoom-lens: CWClient_Mod::Render_ModifyViewport @ 0x%08X, FOV now %.1f",
                       va, (double)fov);
            s_zoomed_once = 1;
        }
    }
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    int rc;

    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return 1;
    s_api = api;

    rc = api->register_hook("zoom-lens", "CWClient_Mod::Render_ModifyViewport",
                            EFBB_HOOK_REPLACE, zoom_viewport, 1);
    if (rc != 0) {
        api->log(1, "zoom-lens: CWClient_Mod::Render_ModifyViewport did not resolve (%d)",
                 rc);
        return rc != 0;
    }
    api->log(0, "zoom-lens: registered on CWClient_Mod::Render_ModifyViewport");
    return 0;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
