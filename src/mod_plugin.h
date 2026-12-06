/* dlopen loader for shared-object code mods. */
#ifndef MOD_PLUGIN_H
#define MOD_PLUGIN_H

#include "efbb_mod_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The API the game hands to every plugin.  Defined in efbb_mod_api.c. */
const EfbbModApi *efbb_mod_api(void);

/* Resolve plugin inside mod_dir (auto .dylib/.so, no traversal), check its
 * ABI, and call efbb_mod_init.  Returns 0 on success, -1 on failure. */
int mod_plugin_load(const char *mod_dir, const char *plugin,
                    const char *mod_name, const EfbbModApi *api, int force);

/* Call efbb_mod_shutdown (if exported) and dlclose every loaded plugin. */
void mod_plugin_unload_all(void);

int mod_plugin_count(void);

#ifdef __cplusplus
}
#endif

#endif
