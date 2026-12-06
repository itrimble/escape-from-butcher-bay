/* Host implementation of the EfbbModApi handed to shared-object mods. */
#include "efbb_mod_api.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "recomp_hook.h"
#include "recomp_types.h"   /* g_esp, g_xbox_mem_offset */

#define GUEST_RAM_LOW   0x00010000u
#define GUEST_RAM_HIGH  0x7FFE0000u

static int api_read_guest(uint32_t va, void *out, size_t size)
{
    if (out == NULL || size == 0 || va < GUEST_RAM_LOW
        || va > GUEST_RAM_HIGH || size > GUEST_RAM_HIGH - va)
        return 0;
    memcpy(out, (const void *)XBOX_PTR(va), size);
    return 1;
}

static int api_write_guest(uint32_t va, const void *src, size_t size)
{
    if (src == NULL || size == 0 || va < GUEST_RAM_LOW
        || va > GUEST_RAM_HIGH || size > GUEST_RAM_HIGH - va)
        return 0;
    memcpy((void *)XBOX_PTR(va), src, size);
    return 1;
}

static int api_register_hook(const char *mod_name, const char *symbol_or_va,
                             int kind, EfbbHookFn fn, int force)
{
    return recomp_hook_register_named(symbol_or_va, kind, fn, mod_name, force);
}

static uint32_t api_resolve_symbol(const char *symbol_or_va)
{
    uint32_t va = 0;

    if (symbol_or_va == NULL
        || recomp_hook_resolve(symbol_or_va, &va, NULL, 0) != RECOMP_HOOK_OK)
        return 0;
    return va;
}

static void *api_guest_ram_base(void)
{
    return (void *)(uintptr_t)g_xbox_mem_offset;
}

static uint32_t api_guest_esp(void)
{
    return g_esp;
}

static uint32_t api_current_va(void)
{
    return recomp_hook_current_va();
}

static void api_call_original(uint32_t va)
{
    recomp_hook_call_original(va);
}

static void api_log(int level, const char *format, ...)
{
    va_list ap;

    fprintf(stderr, "[PLUGIN]%s ", level > 0 ? " warning:" : "");
    va_start(ap, format);
    vfprintf(stderr, format != NULL ? format : "", ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
}

static const EfbbModApi s_api = {
    EFBB_MOD_API_VERSION,
    api_register_hook,
    api_resolve_symbol,
    api_guest_ram_base,
    api_read_guest,
    api_write_guest,
    api_guest_esp,
    api_current_va,
    api_call_original,
    api_log
};

const EfbbModApi *efbb_mod_api(void)
{
    return &s_api;
}
