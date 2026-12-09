/* Mod code hooks for indirect guest calls.
 *
 * RECOMP_ICALL resolves every indirect call through recomp_lookup_manual()
 * before the generated dispatch table.  This module lets a mod register a
 * before, after or replace hook for a guest function, keyed by its label in
 * tools/function_names/known_symbols.csv or by guest VA.  The lookup chain
 * returns a trampoline, so generated guest C stays untouched.
 *
 * Semantics:
 *   before  - runs in registration (load) order, before the original
 *   replace - runs instead of the original; one per address
 *   after   - runs in registration order, after the original or replacement
 *
 * Several mods may add before/after hooks to one address.  A second replace
 * is a conflict and is ignored unless the manifest says force = true.
 *
 * Cost when no hooks are registered is one load of g_recomp_hook_count and a
 * branch that is not taken.  Hooks are registered once, before guest code runs.
 */
#ifndef RECOMP_HOOK_H
#define RECOMP_HOOK_H

#include <stddef.h>
#include <stdint.h>

/* Guest functions and hook bodies are all void(void); arguments and results
 * travel through the runtime's register globals.  Kept independent of
 * recomp_types.h so this module and its standalone test carry no guest
 * runtime. */
typedef void (*recomp_hook_fn)(void);

enum recomp_hook_kind {
    RECOMP_HOOK_BEFORE  = 0,
    RECOMP_HOOK_AFTER   = 1,
    RECOMP_HOOK_REPLACE = 2
};

enum recomp_hook_status {
    RECOMP_HOOK_OK           =  0,
    RECOMP_HOOK_ERR_ARG      = -1,
    RECOMP_HOOK_ERR_FULL     = -2,
    RECOMP_HOOK_ERR_CONFLICT = -3,
    RECOMP_HOOK_ERR_SYMBOL   = -4
};

/* Number of addresses that currently have a hook.  Read by the ICALL fast
 * path, which does nothing else when this is zero. */
extern int g_recomp_hook_count;

/* Register a hook for a guest VA.  mod is a short owner label for the log.
 * force only matters for replace: it overrides an existing replace hook. */
int recomp_hook_register(uint32_t va, int kind, recomp_hook_fn fn,
                         const char *mod, int force);

/* Resolve target (a known_symbols name, "Class::Method", or 0xVA) and
 * register.  name, when not NULL, receives a display name for the VA. */
int recomp_hook_register_named(const char *target, int kind, recomp_hook_fn fn,
                               const char *mod, int force);

/* Resolve a symbol name or guest VA.  Returns RECOMP_HOOK_OK and fills va
 * and name on success.  Normalisation folds case, accepts :: . / spaces and
 * collapses other punctuation to '_'. */
int recomp_hook_resolve(const char *target, uint32_t *va,
                        char *name, size_t name_size);

/* Trampoline for a hooked VA, or NULL.  Called from recomp_lookup_manual. */
recomp_hook_fn recomp_hook_lookup(uint32_t va);

/* Call the unhooked function: manual override, then generated code, then the
 * kernel bridge.  For replace hooks that want to chain.  Returns 1 when a
 * function ran, 0 when the VA has no implementation. */
int recomp_hook_call_original(uint32_t va);

/* Guest VA of the hook currently running, or 0 outside a hook.  A replace
 * hook passes this to recomp_hook_call_original so it need not hard-code its
 * own target. */
uint32_t recomp_hook_current_va(void);

/* The game installs its original-function resolver once at startup.  Tests
 * install a stub. */
void recomp_hook_set_original_resolver(recomp_hook_fn (*resolve)(uint32_t va));

/* Clear every registration.  For tests and a future mod reload. */
void recomp_hook_reset(void);

/* One line per hooked address and hook, in load order. */
void recomp_hook_dump(void);

/* Manifest support.  mod.ini names a built-in implementation in the form
 *   <target> = <before|after|replace> <implementation> [force]
 * The mod catalog calls apply for each entry; the game supplies the function
 * that knows the built-in implementations. */
typedef int (*recomp_hook_manifest_fn)(const char *target, const char *spec,
                                       const char *mod, int force);

#endif /* RECOMP_HOOK_H */
