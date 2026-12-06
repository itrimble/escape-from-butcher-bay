/* Built-in hook implementations and the [hooks] manifest parser. */
#include "recomp_mod_hooks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "recomp_types.h"     /* g_esp, g_xbox_mem_offset, recomp_lookup* */
#include "warp_guest_mem.h"   /* range-checked guest reads */
#include "mod_plugin.h"       /* dlopen loader for shared-object mods */

#define VIEWPORT_BYTES 0x13Cu
#define VIEWPORT_FOV_OFFSET 0x04u
#define VIEWPORT_ASPECT_OFFSET 0x08u

/* ---- guest helpers ------------------------------------------------------ */

static int guest_read(uint32_t va, void *out, size_t size)
{
    return efbb_warp_guest_read((const void *)(uintptr_t)g_xbox_mem_offset,
                                va, out, size);
}

static float *guest_float_ptr(uint32_t va, size_t size)
{
    uint64_t end = (uint64_t)va + (uint64_t)size;

    if (g_xbox_mem_offset == 0 || va < 0x10000u || size > 0x1000u)
        return NULL;
    if (va < 0x04000000u) {
        if (end > 0x04000000ull)
            return NULL;
    } else if (!guest_vmem_committed(va, (uint32_t)size)) {
        return NULL;
    }
    return (float *)((uintptr_t)g_xbox_mem_offset + va);
}

/* Render_ModifyViewport(this, CRC_Viewport *viewport): the argument is at
 * [esp+4] on entry to a replace hook, before the callee pops it.  The record
 * is 0x13C bytes and the engine copies it into the render context immediately
 * after this call returns. */
static int viewport_argument(uint32_t *out)
{
    uint32_t ptr = 0;

    if (out == NULL || g_esp < 0x10000u || g_esp > 0x7FFE0000u)
        return 0;
    if (!guest_read(g_esp + 4u, &ptr, sizeof ptr) || ptr == 0)
        return 0;
    *out = ptr;
    return 1;
}

/* Diagnostic: dump the 0x13C-byte viewport on the first two calls.  On the
 * record the renderer consumes, FOV is at +0x04 (90.0), aspect at +0x08
 * (1.3333), and the frustum plane block starts at +0xA0.  Run this before
 * changing a new level's projection so the offsets are checked, not guessed. */
void recomp_mod_hook_viewport_dump(void)
{
    uint32_t va = recomp_hook_current_va();
    uint32_t ptr = 0;
    int have_arg = viewport_argument(&ptr);
    static int count;

    recomp_hook_call_original(va);
    if (!have_arg || count >= 2)
        return;
    {
        float *vp = guest_float_ptr(ptr, VIEWPORT_BYTES);
        int i;

        if (vp == NULL)
            return;
        count++;
        fprintf(stderr, "[MOD] viewport_dump %d ptr=0x%08X\n", count, ptr);
        for (i = 0; i < (int)(VIEWPORT_BYTES / 4u); i += 8) {
            int k;
            fprintf(stderr, "  %02X:", i * 4);
            for (k = 0; k < 8 && i + k < (int)(VIEWPORT_BYTES / 4u); k++)
                fprintf(stderr, " %11.5g", (double)vp[i + k]);
            fputc('\n', stderr);
        }
        fflush(stderr);
    }
}

/* ---- widescreen_16x10: a wider FOV for a 16:10 display ----------------
 *
 * Render_ModifyViewport receives the CRC_Viewport the engine is about to copy
 * into the render context.  The live record (see viewport_dump) carries the
 * vertical FOV 90.0 at +0x04 and the 4:3 aspect 1.3333 at +0x08.  Raising the
 * FOV to 100.3889 widens the view; the aspect is deliberately left alone so
 * the 2D HUD keeps its screen-space anchors.  RECOMP_WS_FOV overrides the
 * angle and RECOMP_WS_TOGGLE names a file that enables the change, which lets
 * the proof capture baseline and modded frames from one boot. */
static float widescreen_target_fov(void)
{
    const char *env = getenv("RECOMP_WS_FOV");
    float fov = (env && *env) ? (float)atof(env) : 100.3889f;

    if (fov < 10.0f || fov > 170.0f)
        fov = 100.3889f;
    return fov;
}

void recomp_mod_hook_widescreen_16x10(void)
{
    uint32_t va = recomp_hook_current_va();
    uint32_t ptr = 0;
    int have_arg = viewport_argument(&ptr);
    static int logged;
    const char *toggle = getenv("RECOMP_WS_TOGGLE");

    recomp_hook_call_original(va);
    if (!have_arg)
        return;
    if (toggle != NULL && toggle[0] != '\0' && access(toggle, F_OK) != 0)
        return;
    {
        float *vp = guest_float_ptr(ptr, VIEWPORT_BYTES);
        float *fov;

        if (vp == NULL)
            return;
        fov = &vp[VIEWPORT_FOV_OFFSET / 4u];
        if (*fov > 10.0f && *fov < 170.0f) {
            float old_value = *fov;
            float new_value = widescreen_target_fov();

            *fov = new_value;
            if (!logged) {
                logged = 1;
                fprintf(stderr,
                        "[MOD] widescreen_16x10: viewport 0x%08X "
                        "FOV %.4f -> %.4f (aspect %.4f unchanged)\n",
                        ptr, (double)old_value, (double)new_value,
                        (double)vp[VIEWPORT_ASPECT_OFFSET / 4u]);
                fflush(stderr);
            }
        }
    }
}

int recomp_mod_plugin_apply(const char *mod_dir, const char *plugin,
                            const char *mod_name, int force)
{
    return mod_plugin_load(mod_dir, plugin, mod_name, efbb_mod_api(), force);
}

/* ---- manifest ----------------------------------------------------------- */

typedef struct {
    const char *name;
    int kind;
    recomp_hook_fn fn;
} recomp_builtin_hook;

static const recomp_builtin_hook k_builtins[] = {
    { "viewport_dump", RECOMP_HOOK_REPLACE, recomp_mod_hook_viewport_dump },
    { "widescreen_16x10", RECOMP_HOOK_REPLACE,
      recomp_mod_hook_widescreen_16x10 }
};

static int kind_from_text(const char *text)
{
    if (strcmp(text, "before") == 0)  return RECOMP_HOOK_BEFORE;
    if (strcmp(text, "after") == 0)   return RECOMP_HOOK_AFTER;
    if (strcmp(text, "replace") == 0) return RECOMP_HOOK_REPLACE;
    return -1;
}

void recomp_mod_hooks_install(void)
{
    recomp_hook_set_original_resolver(recomp_lookup_manual_original);
}

int recomp_mod_hooks_manifest(const char *target, const char *spec,
                              const char *mod, int force)
{
    char kind_text[16] = { 0 };
    char impl_text[72] = { 0 };
    int consumed = 0;
    int kind;
    unsigned i;

    if (target == NULL || spec == NULL)
        return RECOMP_HOOK_ERR_ARG;
    if (sscanf(spec, "%15s %71s %n", kind_text, impl_text, &consumed) < 2) {
        fprintf(stderr, "[HOOK] %s: bad hook spec \"%s\" "
                        "(want: <before|after|replace> <implementation>)\n",
                mod ? mod : "mod", spec);
        return RECOMP_HOOK_ERR_ARG;
    }
    if (strstr(spec + consumed, "force") != NULL)
        force = 1;
    kind = kind_from_text(kind_text);
    if (kind < 0) {
        fprintf(stderr, "[HOOK] %s: unknown kind \"%s\" for %s\n",
                mod ? mod : "mod", kind_text, target);
        return RECOMP_HOOK_ERR_ARG;
    }
    for (i = 0; i < sizeof k_builtins / sizeof k_builtins[0]; i++) {
        if (strcmp(k_builtins[i].name, impl_text) != 0)
            continue;
        if (k_builtins[i].kind != kind) {
            fprintf(stderr,
                    "[HOOK] %s: %s is a %s implementation, manifest asked for %s\n",
                    mod ? mod : "mod", impl_text,
                    k_builtins[i].kind == RECOMP_HOOK_REPLACE ? "replace" : "hook",
                    kind_text);
            return RECOMP_HOOK_ERR_ARG;
        }
        return recomp_hook_register_named(target, kind, k_builtins[i].fn,
                                          mod, force);
    }
    fprintf(stderr, "[HOOK] %s: unknown implementation \"%s\" for %s\n",
            mod ? mod : "mod", impl_text, target);
    return RECOMP_HOOK_ERR_SYMBOL;
}
