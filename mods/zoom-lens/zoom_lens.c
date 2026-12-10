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
 *
 * The pair is a BEFORE and an AFTER hook, not a replace.  The before hook
 * captures the viewport pointer while the argument is still on the guest
 * stack; the after hook narrows whatever filled the record -- the game's own
 * override, or the widescreen mod's replace hook -- so the two compose.  As a
 * replace it would take the address from widescreen-16x10 (both target
 * 0x0022A6D0) and whichever loaded last would own the FOV.
 */
#include "efbb_mod_api.h"

#include <unistd.h>

#define ZOOM_LENS_GATE "/tmp/zoom-lens-on"
#define ZOOM_LENS_SCALE 0.65f
#define ZOOM_LENS_MIN_FOV 20.0f

static const EfbbModApi *s_api;
static int s_zoomed_once;
static uint32_t s_viewport_ptr;

/* The method's only argument is the CRC_Viewport pointer.  A before hook takes
 * it while it is still at [esp+4]: the callee cleans that argument with
 * `ret 4`, so by the after hook the stack has moved and reading it then yields
 * whatever the caller left behind (a garbage FOV). */
static void zoom_capture(void)
{
    uint32_t esp = s_api->guest_esp();
    uint32_t ptr = 0;

    if (esp == 0 || !s_api->read_guest(esp + 4u, &ptr, sizeof ptr))
        ptr = 0;
    s_viewport_ptr = ptr;
}

/* Runs after the game's override or the widescreen mod's replace hook has
 * filled the viewport, so the zoom is applied on top of their result. */
static void zoom_apply(void)
{
    uint32_t va = s_api->current_va();
    uint32_t ptr = s_viewport_ptr;
    float fov = 0.0f;

    if (ptr == 0 || access(ZOOM_LENS_GATE, F_OK) != 0)
        return;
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

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    int rc;

    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return 1;
    s_api = api;

    rc = api->register_hook("zoom-lens", "CWClient_Mod::Render_ModifyViewport",
                            EFBB_HOOK_BEFORE, zoom_capture, 0);
    if (rc == 0)
        rc = api->register_hook("zoom-lens", "CWClient_Mod::Render_ModifyViewport",
                                EFBB_HOOK_AFTER, zoom_apply, 0);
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
