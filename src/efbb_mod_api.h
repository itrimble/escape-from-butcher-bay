/* Minimal, versioned C ABI for out-of-process code mods.
 *
 * A mod is a shared object (dutch_angle.dylib on macOS, .so on Linux) that
 * exports efbb_mod_init and, optionally, efbb_mod_shutdown.  It links no game
 * symbols: everything it may touch arrives through EfbbModApi.  The struct is
 * append-only; bump EFBB_MOD_API_VERSION when an existing field changes
 * meaning or is removed. */
#ifndef EFBB_MOD_API_H
#define EFBB_MOD_API_H

#include <stddef.h>
#include <stdint.h>

#define EFBB_MOD_API_VERSION 1u

enum efbb_hook_kind {
    EFBB_HOOK_BEFORE  = 0,
    EFBB_HOOK_AFTER   = 1,
    EFBB_HOOK_REPLACE = 2
};

/* Guest functions and hook bodies are void(void): arguments and results travel
 * through the runtime register globals, exactly as in recomp_hook.h. */
typedef void (*EfbbHookFn)(void);

typedef struct EfbbModApi {
    uint32_t api_version;

    /* Resolve a known_symbols name, Class::Method or 0xVA and register fn.
     * kind is one of efbb_hook_kind; force overrides a replace conflict. */
    int (*register_hook)(const char *mod_name, const char *symbol_or_va,
                         int kind, EfbbHookFn fn, int force);

    /* Known symbol or 0xVA to guest VA; 0 when it cannot be resolved. */
    uint32_t (*resolve_symbol)(const char *symbol_or_va);

    /* Host base of guest RAM.  Prefer read_guest/write_guest, which bounds
     * check the guest VA. */
    void *(*guest_ram_base)(void);

    int (*read_guest)(uint32_t va, void *out, size_t size);
    int (*write_guest)(uint32_t va, const void *src, size_t size);

    /* The guest ESP and VA of the hook currently running. */
    uint32_t (*guest_esp)(void);
    uint32_t (*current_va)(void);
    void (*call_original)(uint32_t va);

    /* printf-style line; level 0 is info, 1 is warning. */
    void (*log)(int level, const char *format, ...);
} EfbbModApi;

#ifdef __cplusplus
extern "C" {
#endif

/* The API the game hands to every plugin.  Defined in efbb_mod_api.c. */
const EfbbModApi *efbb_mod_api(void);

/* Required entry point.  Return 0 on success; anything else is a load error. */
int efbb_mod_init(const EfbbModApi *api, const char *mod_dir);

/* Optional entry point, called before dlclose on a clean exit. */
void efbb_mod_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif
