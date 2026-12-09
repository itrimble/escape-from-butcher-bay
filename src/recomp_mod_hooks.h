/* Game-side hook implementations a mod manifest can name.
 *
 * A mod.ini may select a built-in hook body. A plugin = line is loaded
 * separately through recomp_mod_plugin_apply, which hands the mod only
 * EfbbModApi.  This file is the game's implementation table.
 *
 * Manifest form (inside a [hooks] section):
 *     <symbol or 0xVA> = <before|after|replace> <implementation> [force]
 */
#ifndef RECOMP_MOD_HOOKS_H
#define RECOMP_MOD_HOOKS_H

#include "recomp_hook.h"
#include <stdint.h>

/* Install the original-function resolver.  Call once before mod loading. */
void recomp_mod_hooks_install(void);
int recomp_mod_plugin_apply(const char *mod_dir, const char *plugin,
                            const char *mod_name, int force);

/* recomp_hook_manifest_fn: parse one [hooks] entry and register it.  Returns
 * a RECOMP_HOOK_* status so the loader can count accepted and rejected lines. */
int recomp_mod_hooks_manifest(const char *target, const char *spec,
                              const char *mod, int force);

/* Defined in src/recomp_manual.c: the manual override, then generated code,
 * then the kernel bridge, with no mod hooks in the chain. */
recomp_hook_fn recomp_lookup_manual_original(uint32_t va);

void recomp_mod_hook_viewport_dump(void);

#endif /* RECOMP_MOD_HOOKS_H */
