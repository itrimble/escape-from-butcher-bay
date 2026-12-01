/*
 * Inline PsCreateSystemThreadEx when the thread-stack pool is empty.
 *
 * A title's CRT thread stub enters __SEH_prolog (sub esp, 0x18; push
 * ebx/esi/edi), clobbers esi the way rep movsd does, and calls
 * PsTerminateSystemThread. On a spawned worker that call ExitThread's and
 * never returns. On the inline fallback -- the pool is full, so the routine
 * runs on the caller's registers -- terminate returns, the stub never runs
 * __SEH_epilog, and the caller's esp, esi and fs:[0] would come back wrong.
 *
 * This drives that fallback through the real ordinal-255 thunk. The worker
 * is a stand-in with the same unbalanced prolog and esi clobber, not a copy
 * of the title's stub and not a copy of the restore. The values checked
 * afterwards are the ones saved on entry to the call.
 */
#include "kernel.h"
#include "xbox_memory_layout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*recomp_func_t)(void);

#define MAIN_VA   0x00100000u
#define LEAKY_VA  0x00100020u
#define PROOF_VA  0x00100030u
#define ORD_CREATE    255u
#define ORD_TERMINATE 258u

static ptrdiff_t g_off;
static uint32_t g_create_va;
static uint32_t g_terminate_va;
static int failures;

static volatile int leaky_returned;
static volatile int proof_body;
static volatile int proof_returned;
static volatile uint32_t proof_entry_esi;

recomp_func_t recomp_lookup(uint32_t xbox_va);
recomp_func_t recomp_lookup_manual(uint32_t xbox_va);

extern recomp_func_t recomp_lookup_kernel(uint32_t xbox_va);
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
extern RECOMP_TLS uint32_t g_ebp, g_seh_ebp;
extern RECOMP_TLS uint32_t g_fs_base;

static void check(int ok, const char *what, const char *detail)
{
    printf("  %-66s %s", what, ok ? "PASS" : "FAIL");
    if (!ok && detail)
        printf(" -- %s", detail);
    putchar('\n');
    if (!ok)
        failures++;
}

static void guest_store(uint32_t va, uint32_t val)
{
    *(volatile uint32_t *)((uintptr_t)va + (uintptr_t)g_off) = val;
}

static uint32_t guest_load(uint32_t va)
{
    return *(volatile uint32_t *)((uintptr_t)va + (uintptr_t)g_off);
}

/* stdcall: dummy return, then the one exit-status argument. The thunk pops
 * both. On the inline path this returns; on a spawned worker it does not.
 * The lookup has to happen on this thread: every ordinal shares one
 * dispatcher and the slot lives in thread-local state set by the lookup. */
static void call_terminate(uint32_t status)
{
    recomp_func_t fn = recomp_lookup_kernel(g_terminate_va);

    g_esp -= 4;
    guest_store(g_esp, status);
    g_esp -= 4;
    guest_store(g_esp, 0x00410000u);
    fn();
}

static void main_worker(void)
{
    /* First PsCreateSystemThreadEx in INLINE mode. It inherits registers
     * and must return. It is not the pool-exhausted path. */
}

/* __SEH_prolog's allocation and the three callee-saved pushes, then the
 * rep movsd clobber, then the real terminate thunk, then a fall-off with
 * no epilog. */
static void leaky_worker(void)
{
    g_esp -= 0x18;
    g_esp -= 4;
    guest_store(g_esp, g_ebx);
    g_esp -= 4;
    guest_store(g_esp, g_esi);
    g_esp -= 4;
    guest_store(g_esp, g_edi);
    g_esi = 0;
    g_ebx = 0;
    g_edi = 0;
    /* The prolog publishes a registration record and points fs:[0] at it.
     * The missing epilog is what used to put the caller's head back. */
    if (g_fs_base)
        guest_store(g_fs_base, 0xE11E0001u);
    call_terminate(0x22);
    __atomic_store_n(&leaky_returned, 1, __ATOMIC_RELEASE);
}

static void proof_worker(void)
{
    __atomic_store_n(&proof_entry_esi, g_esi, __ATOMIC_RELEASE);
    __atomic_store_n(&proof_body, 1, __ATOMIC_RELEASE);
    g_esi = 0;
    call_terminate(0);
    __atomic_store_n(&proof_returned, 1, __ATOMIC_RELEASE);
}

recomp_func_t recomp_lookup(uint32_t xbox_va)
{
    if (xbox_va == MAIN_VA)
        return main_worker;
    if (xbox_va == LEAKY_VA)
        return leaky_worker;
    if (xbox_va == PROOF_VA)
        return proof_worker;
    return NULL;
}

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    (void)xbox_va;
    return NULL;
}

static unsigned char *load_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long n;

    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    n = ftell(f);
    if (n <= 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    buf = malloc((size_t)n);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

/* Ten dwords of arguments plus the dummy return. g_esp on entry is the
 * caller's esp before those pushes; a balanced stdcall comes back to it. */
static void call_create(uint32_t routine, uint32_t handle_va)
{
    uint32_t pre = g_esp;
    uint32_t sp = pre - 44u;
    int i;

    guest_store(sp + 0, 0x00420000u);
    guest_store(sp + 4, handle_va);
    for (i = 2; i <= 9; i++)
        guest_store(sp + (uint32_t)i * 4u, 0);
    guest_store(sp + 24, 0x11111111u); /* ctx1 */
    guest_store(sp + 28, 0x22222222u); /* ctx2 */
    guest_store(sp + 40, routine);
    g_esp = sp;
    /* Same dispatcher for every ordinal. Resolve on this thread so the
     * slot is 255, not whichever lookup ran last. */
    recomp_lookup_kernel(g_create_va)();
    (void)pre;
}

static int wait_flag(volatile int *flag)
{
    int i;

    for (i = 0; i < 2000; i++) {
        if (__atomic_load_n(flag, __ATOMIC_ACQUIRE))
            return 1;
        Sleep(1);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "tools/conformance/test.xbe";
    size_t xbe_len = 0;
    unsigned char *xbe;
    uint32_t block;
    uint32_t handle_va;
    uint32_t thunk_va;
    uint32_t tops[XBOX_MAX_THREAD_STACKS];
    uint32_t main_esp, main_esi;
    uint32_t entry_esp, entry_esi, entry_ebx, entry_edi, entry_eax;
    uint32_t entry_fs0 = 0;
    uint32_t after_esp, after_esi;
    char detail[160];
    int i;
    int pool_ok = 1;

    setvbuf(stdout, NULL, _IONBF, 0);

    xbe = load_file(path, &xbe_len);
    if (!xbe) {
        printf("cannot read %s -- run: python3 tools/conformance/mkxbe.py\n",
               path);
        return 2;
    }
    if (!xbox_MemoryLayoutInit(xbe, xbe_len)) {
        printf("xbox_MemoryLayoutInit failed\n");
        free(xbe);
        return 2;
    }
    free(xbe);
    g_off = xbox_GetMemoryOffset();

    /* HeapAlloc zeroes the block. The thunks sit 128 bytes in so the
     * bridge's lookbehind stays inside this block instead of the stack
     * that ends at the heap base. The PHANDLE is a different dword. */
    block = xbox_HeapAlloc(256, 16);
    if (!block) {
        printf("handle slot alloc failed\n");
        return 2;
    }
    handle_va = block;
    thunk_va = block + 128;
    guest_store(thunk_va, 0x80000000u | ORD_CREATE);
    guest_store(thunk_va + 4, 0x80000000u | ORD_TERMINATE);
    xbox_kernel_set_thunk_address(thunk_va, 2);
    xbox_kernel_bridge_init();
    g_create_va = guest_load(thunk_va);
    g_terminate_va = guest_load(thunk_va + 4);
    if (!recomp_lookup_kernel(g_create_va) || !recomp_lookup_kernel(g_terminate_va)) {
        printf("ordinal 255/258 did not resolve\n");
        return 2;
    }

    /* Caller registers. The assertion below compares against these saved
     * entry values, not against a traced object pointer. */
    g_esi = g_esp ^ 0xA5A5A5A5u;
    if (g_esi == 0)
        g_esi = 1;
    g_ebx = g_esi ^ 0x11111111u;
    g_edi = g_esi ^ 0x22222222u;
    g_ebp = g_esi ^ 0x33333333u;
    g_seh_ebp = g_ebp;

    main_esp = g_esp;
    main_esi = g_esi;
    call_create(MAIN_VA, handle_va);
    snprintf(detail, sizeof detail, "esp 0x%08X (entry 0x%08X) esi 0x%08X",
             g_esp, main_esp, g_esi);
    check(g_esp == main_esp && g_esi == main_esi,
          "first inline call returns the caller's esp and esi", detail);

    for (i = 0; i < XBOX_MAX_THREAD_STACKS; i++) {
        tops[i] = xbox_AllocThreadStack();
        if (!tops[i])
            pool_ok = 0;
    }
    check(pool_ok, "all thread stacks fill the pool", NULL);
    if (!pool_ok)
        return 1;

    entry_esp = g_esp;
    entry_esi = g_esi;
    entry_ebx = g_ebx;
    entry_edi = g_edi;
    entry_eax = entry_esi ^ 0xFFFFFFFFu;
    g_eax = entry_eax;
    check(g_fs_base != 0, "caller has a TIB for fs:[0]", NULL);
    if (g_fs_base) {
        entry_fs0 = 0x00F74100u;
        guest_store(g_fs_base, entry_fs0);
    }
    guest_store(handle_va, 0);
    call_create(LEAKY_VA, handle_va);

    snprintf(detail, sizeof detail,
             "entry_esp=0x%08X esp=0x%08X entry_esi=0x%08X esi=0x%08X",
             entry_esp, g_esp, entry_esi, g_esi);
    printf("  inline restore: %s\n", detail);
    check(g_esp == entry_esp, "inline worker restores caller esp", detail);
    check(g_esi == entry_esi, "inline worker preserves caller esi", detail);
    snprintf(detail, sizeof detail, "fs:[0]=0x%08X entry=0x%08X",
             g_fs_base ? guest_load(g_fs_base) : 0, entry_fs0);
    check(g_fs_base && guest_load(g_fs_base) == entry_fs0,
          "inline worker restores caller fs:[0]", detail);
    snprintf(detail, sizeof detail, "ebx 0x%08X edi 0x%08X", g_ebx, g_edi);
    check(g_ebx == entry_ebx && g_edi == entry_edi,
          "inline worker preserves caller ebx and edi", detail);
    snprintf(detail, sizeof detail, "eax 0x%08X", g_eax);
    check(g_eax == 0 && g_eax != entry_eax,
          "inline create returns STATUS_SUCCESS and does not restore eax",
          detail);
    check(__atomic_load_n(&leaky_returned, __ATOMIC_ACQUIRE) == 1,
          "inline PsTerminateSystemThread returns to the worker", NULL);
    {
        uint32_t token = guest_load(handle_va);
        snprintf(detail, sizeof detail, "token=0x%08X", token);
        /* The worker has already exited on this thread. The placeholder
         * 0xBEEF0001 is not a waitable; the shipped path publishes a
         * handle-table token for a signaled event instead. */
        check(token != 0 && token != 0xBEEF0001u
              && (token & 0xFF000000u) == 0x48000000u,
              "inline PHANDLE is a handle-table token", detail);
    }

    xbox_FreeThreadStack(tops[0]);
    after_esp = g_esp;
    after_esi = g_esi;
    guest_store(handle_va, 0);
    call_create(PROOF_VA, handle_va);
    snprintf(detail, sizeof detail, "esp 0x%08X esi 0x%08X", g_esp, g_esi);
    check(g_esp == after_esp && g_esi == after_esi,
          "spawned create leaves the caller's esp and esi", detail);
    check(wait_flag(&proof_body), "spawned worker entered its body", NULL);
    Sleep(200);
    snprintf(detail, sizeof detail, "returned=%d entry_esi=0x%08X",
             __atomic_load_n(&proof_returned, __ATOMIC_ACQUIRE),
             __atomic_load_n(&proof_entry_esi, __ATOMIC_ACQUIRE));
    check(__atomic_load_n(&proof_returned, __ATOMIC_ACQUIRE) == 0,
          "spawned PsTerminateSystemThread does not return", detail);

    printf("\n%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
