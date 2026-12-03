/**
 * Opt-in direct-call bitmap profiler.
 *
 * Built only with -DRECOMP_CALL_PROFILE=ON. The generated RECOMP_ABI_CALL
 * macro calls recomp_call_profile_hit(va) at every direct call site that uses
 * the macro; indirect calls stay on recomp_lookup and are not covered here.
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
 */

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_BASE   0x00011000u
#define PROFILE_END    0x004EE380u
#define PROFILE_STRIDE 1u
#define PROFILE_BITS   ((PROFILE_END - PROFILE_BASE) / PROFILE_STRIDE)
#define PROFILE_WORDS  ((PROFILE_BITS + 63u) / 64u)

static uint64_t g_bits[PROFILE_WORDS];
static volatile sig_atomic_t g_clear_request;
static volatile sig_atomic_t g_dump_request;
static volatile sig_atomic_t g_armed;
static char g_dump_prefix[512];
static unsigned g_dump_sequence;
static int g_enabled = -1;

static void profile_signal(int sig)
{
    if (sig == SIGUSR1)
        g_clear_request = 1;
    else if (sig == SIGUSR2)
        g_dump_request = 1;
}

static void profile_init(void)
{
    const char *enable;
    const char *path;
    struct sigaction sa;

    enable = getenv("RECOMP_CALL_PROFILE");
    g_enabled = enable && enable[0] && enable[0] != '0';
    if (!g_enabled)
        return;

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

void recomp_call_profile_hit(uint32_t va)
{
    uint32_t offset, index;
    uint64_t mask;

    if (g_enabled < 0)
        profile_init();
    if (!g_enabled)
        return;

    if (g_clear_request) {
        memset(g_bits, 0, sizeof g_bits);
        g_clear_request = 0;
        g_armed = 1;
    }
    if (g_dump_request) {
        if (g_armed)
            profile_write_dump();
        g_dump_request = 0;
        g_armed = 0;
    }

    if (va < PROFILE_BASE || va >= PROFILE_END)
        return;
    offset = va - PROFILE_BASE;
    index = offset / PROFILE_STRIDE;
    mask = 1ull << (index & 63u);
    __atomic_fetch_or(&g_bits[index >> 6], mask, __ATOMIC_RELAXED);
}
