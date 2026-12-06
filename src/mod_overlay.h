/* Mod overlay: resolve a guest-relative path to a file in a mod directory.
 *
 * The guest reaches every asset through xbox_translate_path(), which builds a
 * host path from the game directory. This resolves the same relative path in
 * an overlay directory first; the caller substitutes the result when the file
 * exists. Nothing here touches game state, and an unset root means disabled.
 *
 * Keys are case-folded and use '/' separators, so a mod directory mirrors the
 * disc layout: "DATA\\0_Files\\x.xrg" -> "<root>/data/0_files/x.xrg".
 */
#ifndef MOD_OVERLAY_H
#define MOD_OVERLAY_H

#include <stddef.h>

#include "recomp_hook.h"

/* Set the overlay root. Returns 0 on success, -1 if root is NULL or empty. */
int mod_overlay_init(const char *root);

/* 1 when a root is set. */
int mod_overlay_enabled(void);

/* Normalise a guest-relative path into a lookup key.
 * Returns 0 on success, -1 when the path escapes the root, is empty, absolute,
 * or contains a drive letter. */
int mod_overlay_key(const char *relative, char *out, size_t out_size);

/* 1 when <root>/<key> exists as a regular file, with the host path in out. */
int mod_overlay_resolve(const char *relative, char *out, size_t out_size);

/* Guest asset paths that may be served from the overlay: D:\<rel> and
 * Z:\FileCache\<rel> resolve to the same key, so a mod file beats a stale
 * cache copy. Returns 0 on success, -1 for any other drive or shape. */
int mod_overlay_guest_key(const char *guest_path, char *out, size_t out_size);

/* Hook for g_xbox_asset_path_hook. Serves a read-only guest open from the
 * overlay: disposition must be open or open-if, and the access mask must not
 * ask to write, append or delete. Returns 1 with the host path in out. */
int mod_overlay_asset_path(const char *guest_path, unsigned disposition,
                           unsigned options, unsigned access,
                           char *out, unsigned out_size);

#endif

/* Multi-mod mode: a folder of mods, each with a mod.ini and either a files/
 * tree or root-relative paths. Replaces the single root when loaded. */
int mod_overlay_load_mods(const char *mods_dir);

/* As above, and apply every [hooks] entry and plugin = entry in load order.
 * A NULL callback skips that class of code mod; the standalone test uses
 * NULL for both. */
typedef int (*mod_plugin_manifest_fn)(const char *mod_dir, const char *plugin,
                                      const char *mod_name, int force);

int mod_overlay_load_mods_with_hooks(const char *mods_dir,
                                     recomp_hook_manifest_fn hooks_apply,
                                     mod_plugin_manifest_fn plugin_apply);
int mod_overlay_mod_count(void);
