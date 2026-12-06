/* Mod code hooks for indirect guest calls -- registry and trampolines.
 *
 * See recomp_hook.h for the contract.  The registry is filled before guest
 * code starts and read-only afterwards; dispatch costs one branch when empty.
 */
#include "recomp_hook.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECOMP_HOOK_MAX_SLOTS     32
#define RECOMP_HOOK_MAX_PER_SLOT   8
#define RECOMP_HOOK_NAME          72
#define RECOMP_HOOK_MOD           40

typedef struct {
    recomp_hook_fn fn;
    char mod[RECOMP_HOOK_MOD];
    unsigned char kind;
    unsigned char fired;
} recomp_hook_entry;

typedef struct {
    uint32_t va;
    char name[RECOMP_HOOK_NAME];
    recomp_hook_entry hooks[RECOMP_HOOK_MAX_PER_SLOT];
    int hook_count;
    int replace_index;          /* entry that runs instead of the original */
    recomp_hook_fn trampoline;
} recomp_hook_slot;

typedef struct {
    uint32_t va;
    const char *name;
} recomp_hook_symbol;

#include "recomp_hook_symbols.inc"

int g_recomp_hook_count;

static recomp_hook_slot s_slots[RECOMP_HOOK_MAX_SLOTS];
static int s_slot_count;
static recomp_hook_fn (*s_resolve_original)(uint32_t va);

#if defined(_MSC_VER)
#  define HOOK_TLS __declspec(thread)
#elif defined(__GNUC__) || defined(__clang__)
#  define HOOK_TLS __thread
#else
#  define HOOK_TLS _Thread_local
#endif
static HOOK_TLS uint32_t s_current_va;

/* ---- trampolines --------------------------------------------------------
 *
 * recomp_lookup_manual has to return a function pointer for a hooked VA, and
 * C has no per-address closures.  A fixed pool of 32 tiny functions, each
 * bound to its slot index, is enough: a slot never moves once allocated. */
static void hook_dispatch(unsigned index);

#define RECOMP_HOOK_TRAMPOLINE_LIST(X) \
    X(0)  X(1)  X(2)  X(3)  X(4)  X(5)  X(6)  X(7) \
    X(8)  X(9)  X(10) X(11) X(12) X(13) X(14) X(15) \
    X(16) X(17) X(18) X(19) X(20) X(21) X(22) X(23) \
    X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31)

#define RECOMP_HOOK_TRAMPOLINE_DEF(i) \
    static void hook_trampoline_##i(void) { hook_dispatch(i); }
RECOMP_HOOK_TRAMPOLINE_LIST(RECOMP_HOOK_TRAMPOLINE_DEF)

#define RECOMP_HOOK_TRAMPOLINE_ENTRY(i) hook_trampoline_##i,
static recomp_hook_fn const k_trampolines[] = {
    RECOMP_HOOK_TRAMPOLINE_LIST(RECOMP_HOOK_TRAMPOLINE_ENTRY)
};
_Static_assert(sizeof k_trampolines / sizeof k_trampolines[0]
               == RECOMP_HOOK_MAX_SLOTS,
               "trampoline pool and slot table must have the same size");

/* ---- names and addresses ------------------------------------------------ */

static const char *name_for_va(uint32_t va)
{
    unsigned i;

    for (i = 0; i < k_recomp_hook_symbol_count; i++)
        if (k_recomp_hook_symbols[i].va == va)
            return k_recomp_hook_symbols[i].name;
    return NULL;
}

/* Lower-case, punctuation to '_', collapsed and trimmed.  CamelCase is split
 * on a capital that follows a lower-case letter or digit, so the table's
 * snake_case label matches "CWClient_Mod::Render_GetCamera" too. */
static int normalise(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    int pending_sep = 0;
    int after_word = 0;   /* previous input char was lower-case or a digit */

    if (in == NULL || out == NULL || cap < 2)
        return -1;
    while (*in != '\0') {
        unsigned char c = (unsigned char)*in++;
        int upper = c >= 'A' && c <= 'Z';

        if (upper && after_word)
            pending_sep = 1;
        if (upper)
            c = (unsigned char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (pending_sep && o > 0) {
                if (o + 2 >= cap)
                    return -1;
                out[o++] = '_';
            }
            pending_sep = 0;
            if (o + 1 >= cap)
                return -1;
            out[o++] = (char)c;
            after_word = !upper;
        } else {
            if (o > 0)
                pending_sep = 1;
            after_word = 0;
        }
    }
    out[o] = '\0';
    return o > 0 ? 0 : -1;
}

static int parse_va(const char *text, uint32_t *va)
{
    const char *p = text;
    char *end = NULL;
    unsigned long long value;

    if (text == NULL || va == NULL)
        return 0;
    if ((p[0] == 'v' || p[0] == 'V') && (p[1] == 'a' || p[1] == 'A')
        && p[2] == ':')
        p += 3;
    if (p[0] != '0' || (p[1] != 'x' && p[1] != 'X'))
        return 0;
    value = strtoull(p + 2, &end, 16);
    if (end == p + 2 || *end != '\0' || value == 0 || value > 0xFFFFFFFFull)
        return 0;
    *va = (uint32_t)value;
    return 1;
}

int recomp_hook_resolve(const char *target, uint32_t *va,
                        char *name, size_t name_size)
{
    char norm[96];
    unsigned i;

    if (target == NULL || va == NULL)
        return RECOMP_HOOK_ERR_ARG;
    if (parse_va(target, va)) {
        if (name != NULL && name_size > 0)
            snprintf(name, name_size, "0x%08X", *va);
        return RECOMP_HOOK_OK;
    }
    if (normalise(target, norm, sizeof norm) != 0)
        return RECOMP_HOOK_ERR_SYMBOL;
    if (getenv("RECOMP_HOOK_DEBUG") != NULL)
        fprintf(stderr, "[HOOK] resolve \"%s\" -> \"%s\"\n", target, norm);
    for (i = 0; i < k_recomp_hook_symbol_count; i++) {
        if (strcmp(k_recomp_hook_symbols[i].name, norm) == 0) {
            *va = k_recomp_hook_symbols[i].va;
            if (name != NULL && name_size > 0)
                snprintf(name, name_size, "%s", norm);
            return RECOMP_HOOK_OK;
        }
    }
    return RECOMP_HOOK_ERR_SYMBOL;
}

/* ---- registration ------------------------------------------------------- */

static const char *kind_name(int kind)
{
    switch (kind) {
    case RECOMP_HOOK_BEFORE:  return "before";
    case RECOMP_HOOK_AFTER:   return "after";
    case RECOMP_HOOK_REPLACE: return "replace";
    default:                  return "?";
    }
}

static void log_register(const recomp_hook_slot *slot, int kind,
                         const char *mod)
{
    fprintf(stderr, "[HOOK] %s: %s %s @ 0x%08X\n",
            mod && mod[0] ? mod : "mod", kind_name(kind), slot->name, slot->va);
    fflush(stderr);
}

int recomp_hook_register(uint32_t va, int kind, recomp_hook_fn fn,
                         const char *mod, int force)
{
    recomp_hook_slot *slot = NULL;
    const char *known;
    char owner[RECOMP_HOOK_MOD];
    int i;

    if (va == 0 || fn == NULL || kind < RECOMP_HOOK_BEFORE
        || kind > RECOMP_HOOK_REPLACE)
        return RECOMP_HOOK_ERR_ARG;
    snprintf(owner, sizeof owner, "%s", mod && mod[0] ? mod : "mod");

    for (i = 0; i < s_slot_count; i++) {
        if (s_slots[i].va == va) {
            slot = &s_slots[i];
            break;
        }
    }
    if (slot == NULL) {
        if (s_slot_count >= RECOMP_HOOK_MAX_SLOTS) {
            fprintf(stderr, "[HOOK] full: cannot hook %s (0x%08X)\n",
                    name_for_va(va) ? name_for_va(va) : "va", va);
            return RECOMP_HOOK_ERR_FULL;
        }
        slot = &s_slots[s_slot_count];
        memset(slot, 0, sizeof *slot);
        slot->va = va;
        slot->replace_index = -1;
        known = name_for_va(va);
        if (known != NULL)
            snprintf(slot->name, sizeof slot->name, "%s", known);
        else
            snprintf(slot->name, sizeof slot->name, "0x%08X", va);
        slot->trampoline = k_trampolines[s_slot_count];
        s_slot_count++;
        g_recomp_hook_count = s_slot_count;
    }

    if (kind == RECOMP_HOOK_REPLACE && slot->replace_index >= 0) {
        recomp_hook_entry *old = &slot->hooks[slot->replace_index];

        if (!force) {
            fprintf(stderr,
                    "[HOOK] CONFLICT replace %s @ 0x%08X: %s kept, %s ignored "
                    "(set force = true to override)\n",
                    slot->name, slot->va, old->mod, owner);
            fflush(stderr);
            return RECOMP_HOOK_ERR_CONFLICT;
        }
        fprintf(stderr,
                "[HOOK] CONFLICT replace %s @ 0x%08X: %s overrides %s (force)\n",
                slot->name, slot->va, owner, old->mod);
        snprintf(old->mod, sizeof old->mod, "%s", owner);
        old->fn = fn;
        old->fired = 0;
        fflush(stderr);
        return RECOMP_HOOK_OK;
    }
    if (slot->hook_count >= RECOMP_HOOK_MAX_PER_SLOT) {
        fprintf(stderr, "[HOOK] %s @ 0x%08X already has %d hooks\n",
                slot->name, slot->va, slot->hook_count);
        return RECOMP_HOOK_ERR_FULL;
    }

    i = slot->hook_count++;
    slot->hooks[i].fn = fn;
    slot->hooks[i].kind = (unsigned char)kind;
    slot->hooks[i].fired = 0;
    snprintf(slot->hooks[i].mod, sizeof slot->hooks[i].mod, "%s", owner);
    if (kind == RECOMP_HOOK_REPLACE)
        slot->replace_index = i;

    log_register(slot, kind, owner);
    return RECOMP_HOOK_OK;
}

int recomp_hook_register_named(const char *target, int kind, recomp_hook_fn fn,
                               const char *mod, int force)
{
    uint32_t va = 0;

    if (recomp_hook_resolve(target, &va, NULL, 0) != RECOMP_HOOK_OK) {
        fprintf(stderr, "[HOOK] unknown symbol \"%s\" (mod %s)\n",
                target ? target : "", mod ? mod : "?");
        fflush(stderr);
        return RECOMP_HOOK_ERR_SYMBOL;
    }
    return recomp_hook_register(va, kind, fn, mod, force);
}

/* ---- dispatch ----------------------------------------------------------- */

static void run_entry(recomp_hook_slot *slot, recomp_hook_entry *entry)
{
    uint32_t previous = s_current_va;

    if (!entry->fired) {
        entry->fired = 1;
        fprintf(stderr, "[HOOK] first fire: %s %s @ 0x%08X (%s)\n",
                kind_name(entry->kind), slot->name, slot->va, entry->mod);
        fflush(stderr);
    }
    s_current_va = slot->va;
    entry->fn();
    s_current_va = previous;
}

static void hook_dispatch(unsigned index)
{
    recomp_hook_slot *slot = &s_slots[index];
    int i;

    for (i = 0; i < slot->hook_count; i++)
        if (slot->hooks[i].kind == RECOMP_HOOK_BEFORE)
            run_entry(slot, &slot->hooks[i]);

    if (slot->replace_index >= 0) {
        run_entry(slot, &slot->hooks[slot->replace_index]);
    } else if (s_resolve_original != NULL) {
        recomp_hook_fn fn = s_resolve_original(slot->va);
        if (fn != NULL)
            fn();
        else
            fprintf(stderr, "[HOOK] %s @ 0x%08X has no original to call\n",
                    slot->name, slot->va);
    }

    for (i = 0; i < slot->hook_count; i++)
        if (slot->hooks[i].kind == RECOMP_HOOK_AFTER)
            run_entry(slot, &slot->hooks[i]);
}

recomp_hook_fn recomp_hook_lookup(uint32_t va)
{
    int i;

    for (i = 0; i < s_slot_count; i++)
        if (s_slots[i].va == va)
            return s_slots[i].trampoline;
    return NULL;
}

int recomp_hook_call_original(uint32_t va)
{
    recomp_hook_fn fn = s_resolve_original ? s_resolve_original(va) : NULL;

    if (fn == NULL)
        return 0;
    fn();
    return 1;
}

uint32_t recomp_hook_current_va(void)
{
    return s_current_va;
}

void recomp_hook_set_original_resolver(recomp_hook_fn (*resolve)(uint32_t va))
{
    s_resolve_original = resolve;
}

void recomp_hook_reset(void)
{
    memset(s_slots, 0, sizeof s_slots);
    s_slot_count = 0;
    g_recomp_hook_count = 0;
}

void recomp_hook_dump(void)
{
    int i, k;

    fprintf(stderr, "[HOOK] %d hooked address(es)\n", s_slot_count);
    for (i = 0; i < s_slot_count; i++) {
        fprintf(stderr, "[HOOK]   %s @ 0x%08X\n",
                s_slots[i].name, s_slots[i].va);
        for (k = 0; k < s_slots[i].hook_count; k++) {
            recomp_hook_entry *e = &s_slots[i].hooks[k];
            fprintf(stderr, "[HOOK]     %-7s %s%s\n", kind_name(e->kind),
                    e->mod, e->fired ? " (fired)" : "");
        }
    }
    fflush(stderr);
}
