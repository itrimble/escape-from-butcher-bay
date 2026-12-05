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

#endif
