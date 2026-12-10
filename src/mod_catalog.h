/* Mod catalog: a folder of mods, each with a mod.ini.
 *
 * Load order is load_order.txt, then priority, then folder name. The first
 * mod in that order keeps a file; a later claim is logged and dropped.
 * [hooks] lines and a plugin = entry are handed to the callbacks in the same
 * order. A NULL callback skips that class. The standalone test passes NULL
 * for both.
 *
 * After a successful load, mod_overlay_resolve uses this catalog instead of
 * the single overlay root.
 */
#ifndef MOD_CATALOG_H
#define MOD_CATALOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*mod_catalog_hook_fn)(const char *target, const char *spec,
                                   const char *mod, int force);
typedef int (*mod_catalog_plugin_fn)(const char *mod_dir, const char *plugin,
                                     const char *mod_name, int force);

/* Returns 0 when the folder was read, -1 when mods_dir is empty or missing.
 * A folder with no enabled mods still returns 0 and leaves the count at 0. */
int mod_catalog_load(const char *mods_dir);

int mod_catalog_load_hooks(const char *mods_dir,
                           mod_catalog_hook_fn hooks_apply,
                           mod_catalog_plugin_fn plugin_apply);

int mod_catalog_count(void);

/* key is already normalised by mod_overlay_key. Returns 1 with the host
 * path of the winning mod's regular file. */
int mod_catalog_resolve(const char *key, char *out, size_t out_size);

/* Every mod folder, including ones with enabled = false. The load count
 * above stays the enabled set, because a disabled mod is not in the game.
 * hook_name / hook_va / via come from those keys, or from a comment when
 * the key is absent. note is the comment text. */
typedef struct ModCatalogRow {
    char folder[128];
    char name[128];
    char version[32];
    char plugin[128];
    char root[1024];
    char hook_name[96];
    char hook_va[32];
    char via[32];
    char note[480];
    int priority;
    int enabled;
    int force;
} ModCatalogRow;

int mod_catalog_row_count(void);
int mod_catalog_row(int index, ModCatalogRow *out);
const char *mod_catalog_dir(void);

/* Re-read mod.ini rows. Does not load or unload plugins, and does not
 * change which files the running game resolves. Pass NULL to use the
 * directory from the last load. Returns 0 when the folder was read. */
int mod_catalog_refresh_rows(const char *mods_dir);

#ifdef __cplusplus
}
#endif

#endif
