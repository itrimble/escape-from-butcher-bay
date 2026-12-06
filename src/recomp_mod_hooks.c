/* Built-in hook implementations and the [hooks] manifest parser. */
#include "recomp_mod_hooks.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"     /* g_esp, g_xbox_mem_offset, recomp_lookup* */
#include "warp_guest_mem.h"   /* range-checked guest reads */

#define CAMERA_ROLL_DEGREES 14.0f
#define CAMERA_MATRIX_BYTES 64u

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

/* Thiscall Render_GetCamera(this, CMat4Dfp32 *camera): the one argument is at
 * [esp+4] on entry to a replace hook, before the callee pops it. */
static int camera_argument(uint32_t *out)
{
    uint32_t ptr = 0;

    if (out == NULL || g_esp < 0x10000u || g_esp > 0x7FFE0000u)
        return 0;
    if (!guest_read(g_esp + 4u, &ptr, sizeof ptr) || ptr == 0)
        return 0;
    *out = ptr;
    return 1;
}

static void log_matrix(const char *tag, uint32_t ptr, const float *m)
{
    fprintf(stderr, "[MOD] %s camera=0x%08X\n", tag, ptr);
    fprintf(stderr, "  row0 %.5f %.5f %.5f %.5f\n", m[0], m[1], m[2], m[3]);
    fprintf(stderr, "  row1 %.5f %.5f %.5f %.5f\n", m[4], m[5], m[6], m[7]);
    fprintf(stderr, "  row2 %.5f %.5f %.5f %.5f\n", m[8], m[9], m[10], m[11]);
    fprintf(stderr, "  row3 %.5f %.5f %.5f %.5f\n", m[12], m[13], m[14], m[15]);
    fflush(stderr);
}

/* ---- camera_roll: the proof-of-concept code mod -------------------------
 *
 * Render_GetCamera fills a CMat4Dfp32 whose first three rows are the camera
 * basis.  The observed in-level basis is row0 = right, row1 = forward
 * (0,0,-1), row2 = up (0,1,0), with the translation in row3.  Rotating the
 * right and up rows about the forward row is an orthonormal roll: the world
 * leans, the 2D HUD stays level, and geometry, winding and depth are
 * untouched.  A replace hook reads the argument before the original pops it,
 * chains to the untouched implementation, then edits the matrix it produced. */
void recomp_mod_hook_camera_roll(void)
{
    uint32_t va = recomp_hook_current_va();
    uint32_t ptr = 0;
    int have_arg = camera_argument(&ptr);
    static int logged;

    recomp_hook_call_original(va);
    if (!have_arg)
        return;

    {
        float *m = guest_float_ptr(ptr, CAMERA_MATRIX_BYTES);
        const float angle = CAMERA_ROLL_DEGREES * 3.14159265358979f / 180.0f;
        float c, s;
        int col;

        if (m == NULL)
            return;
        if (!logged) {
            logged = 1;
            log_matrix("camera_roll input", ptr, m);
            fprintf(stderr, "[MOD] camera_roll: applying %.1f degrees\n",
                    (double)CAMERA_ROLL_DEGREES);
            fflush(stderr);
        }
        c = cosf(angle);
        s = sinf(angle);
        for (col = 0; col < 4; col++) {
            float a = m[col];          /* right, row0 */
            float b = m[8 + col];      /* up,    row2 */
            m[col] = c * a + s * b;
            m[8 + col] = -s * a + c * b;
        }
    }
}

/* Diagnostic: dump the matrix once per call for the first three calls. */
void recomp_mod_hook_camera_dump(void)
{
    uint32_t va = recomp_hook_current_va();
    uint32_t ptr = 0;
    int have_arg = camera_argument(&ptr);
    static int count;

    recomp_hook_call_original(va);
    if (!have_arg || count >= 3)
        return;
    {
        float *m = guest_float_ptr(ptr, CAMERA_MATRIX_BYTES);
        if (m == NULL)
            return;
        count++;
        log_matrix("camera_dump", ptr, m);
    }
}

/* ---- manifest ----------------------------------------------------------- */

typedef struct {
    const char *name;
    int kind;
    recomp_hook_fn fn;
} recomp_builtin_hook;

static const recomp_builtin_hook k_builtins[] = {
    { "camera_roll", RECOMP_HOOK_REPLACE, recomp_mod_hook_camera_roll },
    { "camera_dump", RECOMP_HOOK_REPLACE, recomp_mod_hook_camera_dump }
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
