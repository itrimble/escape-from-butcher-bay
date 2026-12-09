/* Mod overlay: resolve a guest-relative path to a file in a mod directory.
 *
 * The guest reaches every asset through one open path. This resolves the
 * same relative path in an overlay directory first; the caller substitutes
 * the result when the file exists. Nothing here touches game state, and an
 * unset root with an empty catalog means disabled.
 *
 * Keys are case-folded and use '/' separators, so a mod directory mirrors the
 * disc layout: "DATA\\0_Files\\x.xrg" -> "<root>/data/0_files/x.xrg".
 * While a catalog has mods loaded, lookups use the catalog and not the
 * single root.
 */
#ifndef MOD_OVERLAY_H
#define MOD_OVERLAY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Set the overlay root. Returns 0 on success, -1 if root is NULL or empty. */
int mod_overlay_init(const char *root);

/* 1 when a root is set or a catalog has enabled mods. */
int mod_overlay_enabled(void);

/* Normalise a guest-relative path into a lookup key.
 * Returns 0 on success, -1 when the path escapes the root, is empty, absolute,
 * or contains a drive letter. */
int mod_overlay_key(const char *relative, char *out, size_t out_size);

/* 1 when the catalog or <root>/<key> exists as a regular file, with the host
 * path in out. */
int mod_overlay_resolve(const char *relative, char *out, size_t out_size);

/* Guest asset paths that may be served from the overlay: D:\<rel> and
 * Z:\FileCache\<rel> resolve to the same key, so a mod file beats a stale
 * cache copy. Returns 0 on success, -1 for any other drive or shape. */
int mod_overlay_guest_key(const char *guest_path, char *out, size_t out_size);

/* Hook for g_xbox_asset_path_hook. Serves a read-only guest open from the
 * overlay: disposition must be open or open-if, and the access mask must not
 * ask to write, append or delete. Returns 1 with the host path in out.
 * A directory open (options bit 0) is never served. */
int mod_overlay_asset_path(const char *guest_path, unsigned disposition,
                           unsigned options, unsigned access,
                           char *out, unsigned out_size);

#ifdef __cplusplus
}
#endif

#endif
