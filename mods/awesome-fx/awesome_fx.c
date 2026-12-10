/* awesome-fx: turns on the host grade for Proudi's Awesome FX preset.
 *
 * The plugin links no game symbols and registers no guest hook. The grade
 * itself is src/awesome_fx_grade.c, applied to the SDL framebuffer after
 * the display gamma and before the mod desk is drawn. Setting
 * EFBB_AWESOME_FX is the switch. The mod ships off, so a boot that does
 * not load this plugin leaves the picture alone.
 *
 * ReShade and the SweetFX shader sources are not part of this mod.
 */
#include "efbb_mod_api.h"

#include <stdlib.h>

static const EfbbModApi *s_api;

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;
    setenv("EFBB_AWESOME_FX", "1", 1);
    api->log(0, "awesome-fx: grade on (sat -0.20, defog 0.10, curve 0.15, "
                "sharpen 0.85). SMAA, bloom and HDR are not applied");
    return 0;
}

void efbb_mod_shutdown(void)
{
    s_api = NULL;
}
