/**
 * Opt-in call profiler: a direct-call presence bitmap and, optionally,
 * (caller, callee) pair counts.
 *
 * Built only with -DRECOMP_CALL_PROFILE=ON. The generated RECOMP_ABI_CALL
 * macro calls recomp_call_profile_hit(va) at every call site that uses the
 * macro. The va is the callee; the caller is the guest return address the
 * call site pushed, which is still on top of the guest stack when the hook
 * runs, so no change to the generated macro is needed to recover it.
 *
 * Runtime control is deliberately signal-based so a harness can bracket an
 * action without a game hotkey:
 *
 *   kill -USR1 <pid>   clear the bitmap and arm a window
 *   kill -USR2 <pid>   write the bitmap and disarm
 *
 * Every dump gets its own suffix from RECOMP_TRACE_DUMP_PATH, e.g.
 * /tmp/efbb-trace.1.txt. The bitmap covers 0x00011000..0x004EE380 at byte
 * granularity (about 640 KB of BSS), so no allocation happens on the hit path.
 * Only the profile build pays for the call; default builds compile the macro
 * away entirely.
 *
 * RECOMP_CALL_PAIRS=1 additionally aggregates (caller, callee, count) in a
 * fixed open-addressed table: the callee is the hook argument and the caller
 * is the return address read from the guest stack. Both direct and indirect
 * calls are recorded, because the macro cannot tell them apart; the analysis
 * side maps each caller VA back to the generated call site. Pair mode writes
 * the same numbered dump on SIGUSR2, and again at exit. The bitmap behaviour
 * is unchanged when the mode is off.
 */

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"

#define PROFILE_BASE   0x00011000u
#define PROFILE_END    0x004EE380u
#define PROFILE_STRIDE 1u
#define PROFILE_BITS   ((PROFILE_END - PROFILE_BASE) / PROFILE_STRIDE)
#define PROFILE_WORDS  ((PROFILE_BITS + 63u) / 64u)

#define PAIR_CAPACITY  (1u << 20)
#define PAIR_PROBES    64u

typedef struct {
    uint32_t caller;
    uint32_t callee;
    uint32_t count;
} pair_slot;

static uint64_t g_bits[PROFILE_WORDS];
static volatile sig_atomic_t g_clear_request;
static volatile sig_atomic_t g_dump_request;
static volatile sig_atomic_t g_armed;
static char g_dump_prefix[512];
static unsigned g_dump_sequence;
static int g_enabled = -1;

static pair_slot *g_pairs;
static unsigned g_pair_used;
static unsigned long g_pair_dropped;
static int g_pairs_enabled = -1;

static void profile_signal(int sig)
{
    if (sig == SIGUSR1)
        g_clear_request = 1;
    else if (sig == SIGUSR2)
        g_dump_request = 1;
}

static void pairs_write_dump(void);

static void pairs_init(void)
{
    const char *enable = getenv("RECOMP_CALL_PAIRS");

    g_pairs_enabled = enable && enable[0] && enable[0] != '0';
    if (!g_pairs_enabled)
        return;
    g_pairs = calloc(PAIR_CAPACITY, sizeof *g_pairs);
    if (!g_pairs) {
        fprintf(stderr, "[PROFILE] cannot allocate the call-pair table\n");
        g_pairs_enabled = 0;
        return;
    }
    atexit(pairs_write_dump);
}

static void profile_init(void)
{
    const char *enable;
    const char *path;
    struct sigaction sa;

    enable = getenv("RECOMP_CALL_PROFILE");
    g_enabled = enable && enable[0] && enable[0] != '0';
    pairs_init();

    path = getenv("RECOMP_TRACE_DUMP_PATH");
    if (path && path[0]) {
        strncpy(g_dump_prefix, path, sizeof g_dump_prefix - 1);
        g_dump_prefix[sizeof g_dump_prefix - 1] = '\0';
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = profile_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGUSR1, &sa, NULL);
    sigaction(SIGUSR2, &sa, NULL);
}

static void profile_write_dump(void)
{
    char path[600];
    FILE *f;
    unsigned wi;

    if (!g_dump_prefix[0])
        return;
    snprintf(path, sizeof path, "%s.%u.txt", g_dump_prefix, ++g_dump_sequence);
    f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "[PROFILE] cannot write %s\n", path);
        return;
    }
    for (wi = 0; wi < PROFILE_WORDS; wi++) {
        uint64_t word = __atomic_load_n(&g_bits[wi], __ATOMIC_RELAXED);
        while (word) {
            unsigned bit = (unsigned)__builtin_ctzll(word);
            uint32_t va = PROFILE_BASE + ((wi * 64u + bit) * PROFILE_STRIDE);
            fprintf(f, "0x%08X\n", va);
            word &= word - 1;
        }
    }
    fclose(f);
    fprintf(stderr, "[PROFILE] dumped %s\n", path);
}

static void pairs_write_dump(void)
{
    char path[600];
    FILE *f;
    unsigned i;

    if (!g_pairs_enabled || !g_dump_prefix[0])
        return;
    snprintf(path, sizeof path, "%s.%u.txt", g_dump_prefix, ++g_dump_sequence);
    f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "[PROFILE] cannot write %s\n", path);
        return;
    }
    for (i = 0; i < PAIR_CAPACITY; i++) {
        uint32_t caller = __atomic_load_n(&g_pairs[i].caller, __ATOMIC_RELAXED);
        if (!caller)
            continue;
        fprintf(f, "0x%08X 0x%08X %u\n", caller,
                __atomic_load_n(&g_pairs[i].callee, __ATOMIC_RELAXED),
                __atomic_load_n(&g_pairs[i].count, __ATOMIC_RELAXED));
    }
    fclose(f);
    fprintf(stderr, "[PROFILE] dumped %u call pairs (%lu dropped) to %s\n",
            g_pair_used, g_pair_dropped, path);
}

/* Guest return address on top of the simulated stack: the call site pushed it
 * immediately before RECOMP_ABI_CALL ran the hook. */
static uint32_t caller_from_stack(void)
{
    return MEM32(g_esp);
}

static void pair_record(uint32_t caller, uint32_t callee)
{
    uint32_t hash = (caller * 2654435761u) ^ (callee * 2246822519u);
    unsigned probe;

    if (g_pair_used * 10u >= PAIR_CAPACITY * 9u) {
        g_pair_dropped++;
        return;
    }
    for (probe = 0; probe < PAIR_PROBES; probe++) {
        pair_slot *slot = &g_pairs[(hash + probe) & (PAIR_CAPACITY - 1u)];
        uint32_t seen = __atomic_load_n(&slot->caller, __ATOMIC_RELAXED);

        if (!seen) {
            uint32_t empty = 0;
            if (__atomic_compare_exchange_n(&slot->caller, &empty, caller, 0,
                                            __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
                __atomic_store_n(&slot->callee, callee, __ATOMIC_RELAXED);
                __atomic_fetch_add(&slot->count, 1u, __ATOMIC_RELAXED);
                __atomic_fetch_add(&g_pair_used, 1u, __ATOMIC_RELAXED);
                return;
            }
            seen = empty;
        }
        if (seen == caller &&
            __atomic_load_n(&slot->callee, __ATOMIC_RELAXED) == callee) {
            __atomic_fetch_add(&slot->count, 1u, __ATOMIC_RELAXED);
            return;
        }
    }
    g_pair_dropped++;
}

void recomp_call_profile_hit(uint32_t va)
{
    uint32_t offset, index;
    uint64_t mask;

    if (g_enabled < 0)
        profile_init();

    if (g_pairs_enabled)
        pair_record(caller_from_stack(), va);

    if (g_clear_request) {
        memset(g_bits, 0, sizeof g_bits);
        g_clear_request = 0;
        g_armed = 1;
    }
    if (g_dump_request) {
        if (g_enabled && g_armed)
            profile_write_dump();
        pairs_write_dump();
        g_dump_request = 0;
        g_armed = 0;
    }

    if (!g_enabled)
        return;

    if (va < PROFILE_BASE || va >= PROFILE_END)
        return;
    offset = va - PROFILE_BASE;
    index = offset / PROFILE_STRIDE;
    mask = 1ull << (index & 63u);
    __atomic_fetch_or(&g_bits[index >> 6], mask, __ATOMIC_RELAXED);
}
