/**
 * Manual function overrides and ICALL diagnostics
 *
 * This file provides:
 *   - recomp_lookup_manual()  : intercept specific Xbox VAs with hand-written code
 *   - recomp_icall_fail_log() : log when an indirect call target can't be resolved
 *   - ICALL trace ring buffer  : globals used by the RECOMP_ICALL macro
 *
 * The recomp pipeline generates an auto-dispatch table (recomp_lookup) that
 * resolves most function addresses. recomp_lookup_manual() is called FIRST,
 * giving you a chance to override any function with a custom implementation.
 *
 * Common reasons to add manual overrides:
 *   - Trace a function to understand call flow (wrap the generated version)
 *   - Fix a function the lifter translated incorrectly
 *   - Stub out a function that crashes (return early, set eax to a safe value)
 *   - Redirect a function to a native implementation (e.g., skip CRT init)
 *   - Intercept D3D/audio calls for custom rendering or sound
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "warp_hotkeys.h"
#include "warp_guest_mem.h"
#include "warp_probe.h"
#include "recomp_hook.h"

/* ── ICALL trace ring buffer ───────────────────────────────── */

/*
 * These globals are written by the RECOMP_ICALL macro (defined in
 * recomp_types.h) every time an indirect call is dispatched. When a
 * crash occurs, the VEH handler or recomp_icall_fail_log() can dump
 * the last 16 call targets to help you trace what happened.
 *
 * The runtime owns them: xbox_kernel defines all three in
 * src/kernel/xbox_memory_layout.c, and recomp_types.h declares them extern.
 * Declare, do not define -- a definition here as well is a duplicate symbol,
 * and a project copied from this template failed to link on all three:
 *
 *   xbox_memory_layout.obj : error LNK2005: g_icall_count already defined
 *                            in recomp_manual.obj
 */
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;

typedef void (*recomp_func_t)(void);

/* The generated dispatch table and the kernel bridge, both defined outside
 * this file.  Declared here so recomp_lookup_manual_original can express the
 * full fallback chain without pulling recomp_types.h into every edit. */
recomp_func_t recomp_lookup(uint32_t xbox_va);
recomp_func_t recomp_lookup_kernel(uint32_t xbox_va);

/* ── Register state (defined in xbox_memory_layout.c) ──────── */

/* TLS, matching xbox_memory_layout.c. A plain extern binds the template,
 * not this thread's registers, and cmpxchg8b would exchange the wrong ones. */
#if defined(_MSC_VER)
#  define RECOMP_TLS __declspec(thread)
#elif defined(__GNUC__) || defined(__clang__)
#  define RECOMP_TLS __thread
#else
#  define RECOMP_TLS _Thread_local
#endif
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp, g_eflags;
extern RECOMP_TLS uint32_t g_esp;
extern RECOMP_TLS double g_fp_stack[8];
extern RECOMP_TLS int g_fp_top;
extern ptrdiff_t g_xbox_mem_offset;
extern uint32_t g_xbox_code_lo, g_xbox_code_hi;

/* ── Phase 5.2: Fast PFB write-combine flush (sub_004B6210) ────────────────
 * On Xbox hardware, D3DDevice_KickOff sets PFB_WRITE (0xFD100410) bit 16 and
 * spins until the NV2A flushes its write-combining cache. Host CPUs and
 * nv2a_ack_thread share cache-coherent unified RAM, so a release/acquire fence
 * makes all pushbuffer writes visible immediately without stalling the guest
 * 30,000 times/sec waiting on nv2a_ack_thread. Preserves flip_held pacing if
 * NV097_FLIP_STALL is active. Set RECOMP_NO_PFB_FAST=1 to use lifted spin. */
extern void sub_004B6210_body(void);
extern int  nv2a_pb_exec_flip_poll(void);

void sub_004B6210(void)
{
    static int fast_pfb = -1;
    if (fast_pfb < 0)
        fast_pfb = getenv("RECOMP_NO_PFB_FAST") == NULL;
    if (!fast_pfb) {
        sub_004B6210_body();
        return;
    }
    uint32_t dev, regs;
    memcpy(&dev, (const void *)((uintptr_t)0x004C5DA8u + (uintptr_t)g_xbox_mem_offset), 4);
    memcpy(&regs, (const void *)((uintptr_t)(dev + 0x1C28u) + (uintptr_t)g_xbox_mem_offset), 4);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    while (nv2a_pb_exec_flip_poll())
        usleep(100);
    g_eax = regs;
    g_ecx = 0x00010000u;
    g_eflags = (g_eflags & ~0x8C5u) | 0x44u; /* ZF=1, PF=1 (test ..., 0x10000 == 0) */
    g_esp += 4u;
}

/* ── Phase 5.3: MSVC CRT x87 pow/atan2 special-case helpers ────────────────
 * 0x0041A0D4: DD D8 DD D8 D9 EE C3  (fstp st(0); fstp st(0); fldz; ret)
 * 0x0041A0DB: DD D8 DD D8 D9 E8 C3  (fstp st(0); fstp st(0); fld1; ret) */
static void manual_sub_0041A0D4(void)
{
    static int logs;
    if (logs < 8) {
        uint8_t *mem = (uint8_t *)g_xbox_mem_offset;
        uint32_t ret0 = 0, ret1 = 0;
        memcpy(&ret0, mem + g_esp, 4);
        if (g_seh_ebp >= 0x10000u && g_seh_ebp < 0x03FFFFF0u)
            memcpy(&ret1, mem + g_seh_ebp + 4u, 4);
        fprintf(stderr, "[CRT 41A0D4 #%d] st0=%g st1=%g ret=%08X caller=%08X\n",
                ++logs, g_fp_stack[g_fp_top], g_fp_stack[(g_fp_top + 1u) & 7u], ret0, ret1);
    }
    g_fp_top = (int)(((unsigned)g_fp_top + 1u) & 7u); /* fstp st(0) */
    g_fp_top = (int)(((unsigned)g_fp_top + 1u) & 7u); /* fstp st(0) */
    g_fp_top = (int)(((unsigned)g_fp_top + 7u) & 7u); /* fldz */
    g_fp_stack[g_fp_top] = 0.0;
    g_esp += 4u;
}

static void manual_sub_0041A0DB(void)
{
    g_fp_top = (int)(((unsigned)g_fp_top + 1u) & 7u); /* fstp st(0) */
    g_fp_top = (int)(((unsigned)g_fp_top + 1u) & 7u); /* fstp st(0) */
    g_fp_top = (int)(((unsigned)g_fp_top + 7u) & 7u); /* fld1 */
    g_fp_stack[g_fp_top] = 1.0;
    g_esp += 4u;
}

/* 0x00415104: MSVC memcpy 3-trailing-bytes switch tail (partner of sub_004150F0) */
static void manual_sub_00415104(void)
{
    uint8_t *mem = (uint8_t *)g_xbox_mem_offset;
    uint32_t ebp = g_seh_ebp;
    uint32_t eax;
    static int logs;
    if (logs < 8) {
        uint32_t caller = 0, dst0 = 0, len0 = 0;
        memcpy(&caller, mem + ebp + 4u, 4);
        memcpy(&dst0, mem + ebp + 8u, 4);
        memcpy(&len0, mem + ebp + 16u, 4);
        fprintf(stderr, "[CRT 415104 #%d] dst=%08X len=%u esi=%08X edi=%08X caller=%08X\n",
                ++logs, dst0, len0, g_esi, g_edi, caller);
    }
    mem[g_edi] = mem[g_esi];
    mem[g_edi + 1u] = mem[g_esi + 1u];
    mem[g_edi + 2u] = mem[g_esi + 2u];
    memcpy(&eax, mem + ebp + 8u, 4);
    g_eax = eax;
    memcpy(&g_esi, mem + g_esp, 4); g_esp += 4u;
    memcpy(&g_edi, mem + g_esp, 4); g_esp += 4u;
    g_esp = ebp;
    memcpy(&ebp, mem + g_esp, 4); g_esp += 4u;
    g_ebp = ebp;
    g_seh_ebp = ebp;
    g_esp += 4u;
}

/* Defined with the level-switcher hooks below; the input poll also drains the
 * host queue, because CGameContextMod::Simulate is not called while paused. */
static void efbb_run_pending_command(int from_simulate);

/* ── Direct XPP XInput* HLE overrides (Phase 5.1) ──────────────────────────
 *
 * Replaces the guest's XDK XPP/OHCI USB controller stack with direct calls to
 * xboxrecomp's host input layer (SDL2 GameController + keyboard + RECOMP_PAD_LIVE
 * + rumble). Bypasses OHCI entirely, eliminating the 1-in-3 OHCI IRQ hold-off
 * hang and background OHCI polling CPU overhead. Set RECOMP_NO_XPP_HLE=1 to
 * run the original lifted XPP/OHCI code instead. */
typedef struct {
    uint16_t wLeftMotorSpeed;
    uint16_t wRightMotorSpeed;
} XppVibration;

extern void     xbox_InputInit(void);
extern int      xbox_InputAnyOpen(void);
extern uint32_t xbox_InputSetState(uint32_t dwPort, XppVibration *pVibration);
extern int      usb_gamepad_report(int pad, uint8_t *out, int max);

void sub_004E7754_body(void);
void sub_004E7718_body(void);
void sub_004E7759_body(void);
void sub_004E7C36_body(void);
void sub_004E7C8C_body(void);
void sub_004E7C98_body(void);
void sub_004E7D0B_body(void);

#define XPP_DEV_GAMEPAD     0x004E6814u
#define XPP_DEV_MEMORY_UNIT 0x004E6798u
#define XPP_HANDLE_BASE     0x58505001u

static uint32_t xpp_reported_mask;
static uint32_t xpp_pkt[4];
static uint8_t  xpp_prev_report[4][18];
static int      xpp_prev_valid[4];

static int xpp_hle_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = getenv("RECOMP_NO_XPP_HLE") == NULL;
    return enabled;
}

static inline uint32_t xpp_mem32_read(uint32_t va)
{
    uint32_t v;
    memcpy(&v, (const void *)((uintptr_t)va + (uintptr_t)g_xbox_mem_offset), 4);
    return v;
}

static inline uint16_t xpp_mem16_read(uint32_t va)
{
    uint16_t v;
    memcpy(&v, (const void *)((uintptr_t)va + (uintptr_t)g_xbox_mem_offset), 2);
    return v;
}

static inline void xpp_mem32_write(uint32_t va, uint32_t v)
{
    memcpy((void *)((uintptr_t)va + (uintptr_t)g_xbox_mem_offset), &v, 4);
}

static uint32_t xpp_gamepad_mask(void)
{
    /* Port 0 is always present (host pad 0, keyboard, or RECOMP_PAD_LIVE). */
    return 0x1u;
}

/* XInitDevices(DWORD dwPreallocTypeCount, PXDEVICE_PREALLOC_TYPE PreallocTypes) — ret 8 */
void sub_004E7754(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7754_body();
        return;
    }
    uint32_t count = xpp_mem32_read(g_esp + 4u);
    xbox_InputInit();
    xpp_reported_mask = xpp_gamepad_mask();
    fprintf(stderr, "[XPP HLE] XInitDevices(count=%u) -> direct XInput active (OHCI bypassed)\n",
            count);
    fflush(stderr);
    g_eax = 0;
    g_esp += 12u;
}

/* XGetDevices / XGetDeviceStatus(PXPP_DEVICE_TYPE, PDWORD opt1, PDWORD opt2) — ret 12 */
void sub_004E7718(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7718_body();
        return;
    }
    uint32_t dev_type = xpp_mem32_read(g_esp + 4u);
    uint32_t out1 = xpp_mem32_read(g_esp + 8u);
    uint32_t out2 = xpp_mem32_read(g_esp + 12u);
    uint32_t mask = (dev_type == XPP_DEV_GAMEPAD) ? xpp_gamepad_mask() : 0u;
    if (out1)
        xpp_mem32_write(out1, mask);
    if (out2)
        xpp_mem32_write(out2, 0u);
    g_eax = mask;
    g_esp += 16u;
}

/* XGetDeviceChanges(PXPP_DEVICE_TYPE, PDWORD pdwInsertions, PDWORD pdwRemovals) — ret 12 */
void sub_004E7759(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7759_body();
        return;
    }
    uint32_t dev_type = xpp_mem32_read(g_esp + 4u);
    uint32_t p_ins = xpp_mem32_read(g_esp + 8u);
    uint32_t p_rem = xpp_mem32_read(g_esp + 12u);
    uint32_t ins = 0, rem = 0;
    if (dev_type == XPP_DEV_GAMEPAD) {
        uint32_t cur = xpp_gamepad_mask();
        ins = cur & ~xpp_reported_mask;
        rem = xpp_reported_mask & ~cur;
        xpp_reported_mask = cur;
    }
    if (p_ins)
        xpp_mem32_write(p_ins, ins);
    if (p_rem)
        xpp_mem32_write(p_rem, rem);
    g_eax = (ins | rem) ? 1u : 0u;
    g_esp += 16u;
}

/* XInputOpen(PXPP_DEVICE_TYPE, DWORD dwPort, DWORD dwSlot, PXINPUT_POLLING_PARAMETERS) — ret 16 */
void sub_004E7C36(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7C36_body();
        return;
    }
    uint32_t dev_type = xpp_mem32_read(g_esp + 4u);
    uint32_t port = xpp_mem32_read(g_esp + 8u);
    if (dev_type == XPP_DEV_GAMEPAD && port < 4u && (xpp_gamepad_mask() & (1u << port))) {
        g_eax = XPP_HANDLE_BASE + port;
    } else {
        g_eax = 0u;
    }
    g_esp += 20u;
}

/* XInputClose(HANDLE hDevice) — ret 4 */
void sub_004E7C8C(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7C8C_body();
        return;
    }
    uint32_t handle = xpp_mem32_read(g_esp + 4u);
    if (handle >= XPP_HANDLE_BASE && handle < XPP_HANDLE_BASE + 4u) {
        XppVibration zero = {0, 0};
        xbox_InputSetState(handle - XPP_HANDLE_BASE, &zero);
    }
    g_esp += 8u;
}

/* XInputGetState(HANDLE hDevice, PXINPUT_STATE pState) — ret 8 */
void sub_004E7C98(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7C98_body();
        return;
    }
    uint32_t handle = xpp_mem32_read(g_esp + 4u);
    uint32_t p_state = xpp_mem32_read(g_esp + 8u);
    if (handle < XPP_HANDLE_BASE || handle >= XPP_HANDLE_BASE + 4u || !p_state) {
        g_eax = 0x48Fu; /* ERROR_DEVICE_NOT_CONNECTED */
        g_esp += 12u;
        return;
    }
    uint32_t port = handle - XPP_HANDLE_BASE;
    uint8_t report[20];
    efbb_run_pending_command(0);
    if (efbb_warp_menu_is_open()) {
        memset(report, 0, sizeof report);
        report[1] = 20;
    } else {
        usb_gamepad_report((int)port, report, 20);
    }
    if (!xpp_prev_valid[port] || memcmp(xpp_prev_report[port], report + 2, 18) != 0) {
        memcpy(xpp_prev_report[port], report + 2, 18);
        xpp_prev_valid[port] = 1;
        xpp_pkt[port]++;
    }
    uint8_t *dst = (uint8_t *)((uintptr_t)p_state + (uintptr_t)g_xbox_mem_offset);
    memcpy(dst, &xpp_pkt[port], 4);
    memcpy(dst + 4, report + 2, 18);
    g_eax = 0u; /* ERROR_SUCCESS */
    g_esp += 12u;
}

/* XInputSetState(HANDLE hDevice, PXINPUT_FEEDBACK pFeedback) — ret 8 */
void sub_004E7D0B(void)
{
    if (!xpp_hle_enabled()) {
        sub_004E7D0B_body();
        return;
    }
    uint32_t handle = xpp_mem32_read(g_esp + 4u);
    uint32_t p_fb = xpp_mem32_read(g_esp + 8u);
    if (handle < XPP_HANDLE_BASE || handle >= XPP_HANDLE_BASE + 4u || !p_fb) {
        g_eax = 0x57u; /* ERROR_INVALID_PARAMETER */
        g_esp += 12u;
        return;
    }
    uint32_t port = handle - XPP_HANDLE_BASE;
    XppVibration vib;
    vib.wLeftMotorSpeed = xpp_mem16_read(p_fb + 0x42u);
    vib.wRightMotorSpeed = xpp_mem16_read(p_fb + 0x44u);
    xbox_InputSetState(port, &vib);
    xpp_mem32_write(p_fb, 0u); /* Header.dwStatus = ERROR_SUCCESS */
    g_eax = 0u;
    g_esp += 12u;
}

/* lock cmpxchg8b qword ptr [edi]. The only site is sub_00242570 at
 * 0x002425E6: EDX:EAX is the expected qword (EDX high), ECX:EBX is the
 * value stored on match (ECX high). The lifter left a no-op and then
 * treats an unchanged EDX:EAX as success, so the list at [edi] was never
 * emptied. Returns 1 when this form was performed. */
static int recomp_cmpxchg8b(const char *text)
{
    uint64_t *word, expected, replacement;
    uint32_t addr;
    int match;

    if (!text || !strstr(text, "cmpxchg8b") || !strstr(text, "[edi]"))
        return 0;
    addr = g_edi;
    if ((addr & 7u) || addr < 0x10000u || addr > 0x07FFFFF8u)
        return 0;
    word = (uint64_t *)((uintptr_t)addr + (uintptr_t)g_xbox_mem_offset);
    expected = ((uint64_t)g_edx << 32) | g_eax;
    replacement = ((uint64_t)g_ecx << 32) | g_ebx;
    /* The callback and guest can operate on the same list concurrently. */
    match = __atomic_compare_exchange_n(word, &expected, replacement, 0,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    if (match) {
        g_eflags |= 0x40u;
    } else {
        g_eax = (uint32_t)expected;
        g_edx = (uint32_t)(expected >> 32);
        g_eflags &= ~0x40u;
    }
    {
        static unsigned logged;
        if (__atomic_load_n(&logged, __ATOMIC_RELAXED) < 8 &&
            __atomic_fetch_add(&logged, 1, __ATOMIC_RELAXED) < 8) {
            fprintf(stderr, "[CMPXCHG8B] [%08X] %s  edx:eax=%08X:%08X\n",
                    addr, match ? "swapped" : "mismatch", g_edx, g_eax);
            fflush(stderr);
        }
    }
    return 1;
}

/* ── Manual function overrides ─────────────────────────────── */

/*
 * Return a function pointer to override the given Xbox VA, or NULL
 * to fall through to the auto-generated dispatch table.
 *
 * This is called on every indirect call (RECOMP_ICALL) and every
 * direct call through the dispatch table, so keep it fast. A chain
 * of if-statements on uint32_t compiles to a simple comparison
 * sequence; for large override tables, consider a sorted array
 * with binary search.
 *
 * Examples of common override patterns:
 *
 *   // Trace wrapper: log entry/exit around the generated function
 *   extern void sub_00012345(void);
 *   static void traced_sub_00012345(void) {
 *       fprintf(stderr, "[TRACE] sub_00012345 entered, eax=0x%08X\n", g_eax);
 *       sub_00012345();
 *       fprintf(stderr, "[TRACE] sub_00012345 returned, eax=0x%08X\n", g_eax);
 *   }
 *
 *   // Stub: skip a function entirely (return 0 in eax)
 *   static void stub_00067890(void) {
 *       g_eax = 0;
 *   }
 *
 *   // Fix: replace a broken lifted function with correct C
 *   static void fixed_sub_000ABCDE(void) {
 *       // Read arguments from stack/registers per calling convention
 *       uint32_t arg1 = g_ecx;
 *       uint32_t arg2 = MEM32(g_esp + 4);
 *       // ... correct implementation ...
 *       g_eax = result;
 *   }
 */
void sub_00355600(void);
void sub_00194620(void);
void sub_00206790(void);
void sub_00326590(void);
void sub_0033D9D0(void);
void sub_003BC070(void);
void sub_00241B70(void);
void sub_00241C00(void);
void sub_00242500(void);
void sub_00242570_body(void);
void sub_00014120(void);
void sub_000258B0(void);
void sub_002F1030(void);
void sub_003C7F60(void);

/* Execute a Starbreeze console script string directly on the guest main thread
 * via CStrF (0x002F1030) + ConExecute (0x003C7F60), preserving all guest CPU
 * registers and stack state. Returns 1 on dispatch, 0 if console not ready. */
static int guest_con_execute(const char *cmd)
{
    uint8_t *mem = (uint8_t *)g_xbox_mem_offset;
    size_t len;
    uint32_t saved_eax, saved_ecx, saved_edx, saved_ebx;
    uint32_t saved_esi, saved_edi, saved_ebp, saved_seh;
    uint32_t saved_eflags, saved_esp;
    uint32_t sp, fmt_va, str_va, cstr_va, dummy_ret = 0u;
    uint32_t ok;

    if (!mem || !cmd || !*cmd)
        return 1;
    len = strlen(cmd);
    if (len >= 240u)
        return 1;

    saved_eax = g_eax; saved_ecx = g_ecx; saved_edx = g_edx; saved_ebx = g_ebx;
    saved_esi = g_esi; saved_edi = g_edi; saved_ebp = g_ebp; saved_seh = g_seh_ebp;
    saved_eflags = g_eflags; saved_esp = g_esp;

    /* Scratch area below caller's stack: [fmt "%s", cmd, 8-byte CStr]. */
    sp = (saved_esp - 288u) & ~15u;
    fmt_va  = sp;
    str_va  = sp + 4u;
    cstr_va = sp + 256u;
    memcpy(mem + fmt_va, "%s", 3u);
    memcpy(mem + str_va, cmd, len + 1u);
    memset(mem + cstr_va, 0, 8u);

    /* Construct CStr at cstr_va via cdecl sub_002F1030(cstr_va, "%s", str_va). */
    g_esp = cstr_va;
    g_esp -= 4u; memcpy(mem + g_esp, &str_va, 4u);
    g_esp -= 4u; memcpy(mem + g_esp, &fmt_va, 4u);
    g_esp -= 4u; memcpy(mem + g_esp, &cstr_va, 4u);
    g_esp -= 4u; memcpy(mem + g_esp, &dummy_ret, 4u);
    sub_002F1030();
    g_esp += 12u; /* clean 3 cdecl args -> g_esp == cstr_va (8-byte CStr) */

    /* Execute via stdcall sub_003C7F60(CStr) — destroys & pops the 8-byte CStr. */
    g_esp -= 4u; memcpy(mem + g_esp, &dummy_ret, 4u);
    sub_003C7F60();
    ok = g_eax & 0xFFu;

    g_eax = saved_eax; g_ecx = saved_ecx; g_edx = saved_edx; g_ebx = saved_ebx;
    g_esi = saved_esi; g_edi = saved_edi; g_ebp = saved_ebp; g_seh_ebp = saved_seh;
    g_eflags = saved_eflags; g_esp = saved_esp;

    fprintf(stderr, "  [WARP] ConExecute(%s) -> %s\n", cmd, ok ? "ok" : "deferred/not-ready");
    fflush(stderr);
    return ok ? 1 : 0;
}

/* CGameContextMod::Simulate (0x00014120, vtable 0x004EFBB0+0x68).
 * Called once per frame via RECOMP_ICALL from the main loop (both in menus and
 * gameplay). Drains any host-queued level-switch console command right before
 * Simulate() processes CGameContext's deferred script queue. */
static RECOMP_TLS int s_warp_exec;
static uint64_t        s_warp_frame;

static void efbb_run_pending_command(int from_simulate)
{
    char cmd[256];

    if (s_warp_exec)
        return;
    if (!efbb_warp_guest_pop_command(cmd, sizeof cmd, from_simulate))
        return;
    s_warp_exec = 1;
    if (!guest_con_execute(cmd))
        efbb_warp_guest_requeue_command(cmd);
    s_warp_exec = 0;
}

static void manual_sub_00014120(void)
{
    /* The guest calls this once per frame with ecx = the CGameContext. Keep
     * the pointer so the level-state probe can read the engine's own view of
     * which level is loaded, and sample it once per frame. */
    efbb_warp_probe_set_context((uint32_t)g_ecx);
    efbb_warp_probe_tick(++s_warp_frame);
    efbb_run_pending_command(1);
    sub_00014120();
    /* After the frame: the guest may have opened or closed a level load, so
     * this is where a tracked map request can be matched against the level
     * the engine says it is in. */
    efbb_warp_check_scene_ready();
    /* Publish after the ready check so the stamp sees a request close on the
     * same guest frame. The presenter copies this; it does not read guest RAM. */
    efbb_scene_stamp_publish();
}

static int warp_guest_read(void *context, uint32_t address, void *out, size_t size)
{
    return efbb_warp_guest_read(context, address, out, size);
}

/* Observe a map-change request, before the guest processes it. This is not
 * evidence that the level has finished loading. */
static void manual_sub_000258B0(void)
{
    void *mem = (void *)g_xbox_mem_offset;
    uint32_t pdata;
    char name[64];
    efbb_warp_probe_set_context((uint32_t)g_ecx);
    if (g_esp <= UINT32_MAX - 8u &&
        warp_guest_read(mem, g_esp + 8u, &pdata, sizeof pdata) &&
        efbb_warp_read_map_name(warp_guest_read, mem, pdata, name, sizeof name))
        efbb_warp_note_map_requested(name);
    sub_000258B0();
}

/* These routines manipulate the same queue on the Xbox interrupt path.
 * The host runs the GPU callback and vblank on separate threads. */
static pthread_mutex_t present_queue_lock = PTHREAD_MUTEX_INITIALIZER;

static void trace_present_queue(const char *source, unsigned *sequence)
{
    static RECOMP_TLS int enabled = -1;

    if (enabled < 0)
        enabled = getenv("RECOMP_PRESENT_QUEUES") != NULL;
    if (!enabled)
        return;
    unsigned count = ++*sequence;
    if (count > 8 && count % 128)
        return;
    const volatile uint32_t *ram = (const volatile uint32_t *)g_xbox_mem_offset;
    fprintf(stderr, "[PRESENT] %s #%u ready=%08X tail=%08X pending=%08X vblank=%08X "
                    "display=%08X mode=%08X\n", source, count,
            ram[0x55C450 / 4], ram[0x55C454 / 4], ram[0x55C458 / 4],
            ram[0x557A58 / 4], ram[0x55C464 / 4], ram[0x53BFE0 / 4]);
}

/* The lifted pop reads and updates the ready head and tail in separate
 * operations. The interrupt cannot run partway through them on the Xbox. */
void sub_00242570(void)
{
    static unsigned sequence;
    pthread_mutex_lock(&present_queue_lock);
    sub_00242570_body();
    trace_present_queue("dequeue", &sequence);
    pthread_mutex_unlock(&present_queue_lock);
}

/* The lifted dequeue can wait for another frame to retire. Leave the
 * callback threads free to publish it, then resume the protected pop. */
void recomp_present_wait_unlocked(void)
{
    pthread_mutex_unlock(&present_queue_lock);
    sub_00242500();
    pthread_mutex_lock(&present_queue_lock);
}

/* The USB pad re-arms from a DPC. Those used to run on the timer thread,
 * which is the thread that stops inside a vblank. The present wait is on
 * the guest thread, so it can run them: otherwise the endpoint stays empty
 * and Options never shows up in a report. The helper saves the guest
 * register file. Missing in the present-queue test, which does not link
 * the kernel. */
extern int xbox_DpcDrainGuest(int *ran) __attribute__((weak));

static void drain_deferred(void)
{
    int ran = 0;
    int stuck;
    static int logged_ran, logged_busy;

    if (!xbox_DpcDrainGuest)
        return;
    stuck = xbox_DpcDrainGuest(&ran);
    if (ran > 0 && !logged_ran) {
        logged_ran = 1;
        fprintf(stderr, "[PRESENT] guest drained %d DPC%s\n",
                ran, ran == 1 ? "" : "s");
        fflush(stderr);
    }
    if (stuck && !logged_busy) {
        logged_busy = 1;
        fprintf(stderr, "[PRESENT] DPC drain left some queued (gate busy)\n");
        fflush(stderr);
    }
}

/* Nonzero while the swap-chain reset (sub_00240B00) rebuilds the lists. */
static volatile int present_reset_active;

static void present_retire(void)
{
    static int logged;
    static unsigned sequence;
    pthread_mutex_lock(&present_queue_lock);
    if (present_reset_active) {
        /* On the console the reset runs with the display interrupt
         * masked. Drop this vblank rather than retire into lists the
         * reset is rebuilding. */
        pthread_mutex_unlock(&present_queue_lock);
        return;
    }
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[PRESENT] serialized vblank retirement active\n");
    }
    sub_00241B70();
    trace_present_queue("retire", &sequence);
    pthread_mutex_unlock(&present_queue_lock);
}

/* The retired-frame wait at loc_00242530. On the console the vblank
 * interrupt preempts that spin and sub_00241B70 publishes 0x55C450.
 * Here the timer thread does it. When that thread stops inside a vblank
 * the ready list stays empty, the vblank queue keeps its node, and the
 * title never returns to read the pad. Wait one frame for the timer,
 * then run the same retire. Guest registers are restored: the lifted
 * spin still has its own eax/ecx/edx, and sub_00241B70 pops one return
 * slot. */
void recomp_present_spin_yield(void)
{
    const volatile uint32_t *ram =
        (const volatile uint32_t *)g_xbox_mem_offset;
    uint32_t esp, eax, ecx, edx, eflags;
    int slice;
    static _Thread_local int spinning;

    if (spinning || !ram)
        return;
    spinning = 1;
    /* Queue the pad's next read before sleeping, so the USB thread can
     * finish it during the wait. Drain again on the way out: the
     * completion DPC is what the title actually reads. */
    drain_deferred();
    if (ram[0x55C450u / 4] != 0)
        goto out;
    if (ram[0x557A58u / 4] == 0) {
        static _Thread_local unsigned empty_spins;
        if (++empty_spins == 1000u || (empty_spins > 1000u && (empty_spins % 8000u) == 0u)) {
            fprintf(stderr,
                    "[PRESENT] spin empty #%u ready=%08X/%08X free=%08X/%08X "
                    "vblank=%08X/%08X aux=%08X display=%08X last=%08X target=%08X "
                    "mode=%08X flag=%08X intv=%08X vbcnt=%08X slot=%u\n",
                    empty_spins,
                    ram[0x55C450u / 4], ram[0x55C454u / 4],
                    ram[0x55C458u / 4], ram[0x55C45Cu / 4],
                    ram[0x557A58u / 4], ram[0x557A5Cu / 4],
                    ram[0x55C460u / 4], ram[0x55C464u / 4],
                    ram[0x55C468u / 4], ram[0x55C46Cu / 4],
                    ram[0x53BFE0u / 4], ram[0x53BFDCu / 4],
                    ram[0x53BFE4u / 4], ram[0x557A54u / 4],
                    ram[0x55D588u / 4]);
            fflush(stderr);
            if (efbb_trace_enabled()) {
                uint32_t sp = g_esp, k, shown = 0;
                efbb_frame_mark_dump_once();
                efbb_last_frame_stack();
                fprintf(stderr, "[PRESENT] spin empty main esp=0x%08X rets:",
                        sp);
                for (k = 0; sp && k < 192u && shown < 6u; k++) {
                    uint32_t v = ram[(sp + k * 4u) / 4u];
                    if (v >= g_xbox_code_lo && v < g_xbox_code_hi) {
                        fprintf(stderr, " %08X", v);
                        shown++;
                    }
                }
                fputc('\n', stderr);
                fflush(stderr);
            }
        }
        usleep(250);
        drain_deferred();
        goto out;
    }
    for (slice = 0; slice < 32; slice++) {
        usleep(500);
        if (ram[0x55C450u / 4] != 0 || ram[0x557A58u / 4] == 0) {
            drain_deferred();
            goto out;
        }
    }

    esp = g_esp;
    eax = g_eax;
    ecx = g_ecx;
    edx = g_edx;
    eflags = g_eflags;
    g_esp = esp - 4;
    *(volatile uint32_t *)((uintptr_t)g_esp + (uintptr_t)g_xbox_mem_offset) = 0;
    present_retire();
    g_esp = esp;
    g_eax = eax;
    g_ecx = ecx;
    g_edx = edx;
    g_eflags = eflags;
    drain_deferred();
    {
        static unsigned takeovers;
        unsigned seq = ++takeovers;

        if (seq <= 4 || (seq % 64u) == 0) {
            fprintf(stderr,
                    "[PRESENT] spin retire #%u ready=%08X vblank=%08X\n",
                    seq, ram[0x55C450u / 4], ram[0x557A58u / 4]);
            fflush(stderr);
        }
    }
out:
    spinning = 0;
}

/* The swap-chain reset clears the ready and free lists and rebuilds the
 * free list from the frame records, without the host lock the vblank and
 * pushbuffer callbacks share. A vblank retiring the displayed record during
 * that rebuild can leave the record on no list: the title then waits in
 * sub_00242500 forever for a frame that cannot retire. */
void sub_00240B00_body(void);

void sub_00240B00(void)
{
    const volatile uint32_t *ram = (const volatile uint32_t *)g_xbox_mem_offset;
    static unsigned resets;
    unsigned n = ++resets;

    if (n <= 16)
        fprintf(stderr, "[PRESENT] reset #%u enter ready=%08X/%08X free=%08X/%08X "
                        "vblank=%08X/%08X display=%08X target=%08X\n", n,
                ram[0x55C450 / 4], ram[0x55C454 / 4], ram[0x55C458 / 4],
                ram[0x55C45C / 4], ram[0x557A58 / 4], ram[0x557A5C / 4],
                ram[0x55C464 / 4], ram[0x55C46C / 4]);
    pthread_mutex_lock(&present_queue_lock);
    present_reset_active = 1;
    pthread_mutex_unlock(&present_queue_lock);
    sub_00240B00_body();
    pthread_mutex_lock(&present_queue_lock);
    present_reset_active = 0;
    pthread_mutex_unlock(&present_queue_lock);
    if (n <= 16)
        fprintf(stderr, "[PRESENT] reset #%u leave ready=%08X/%08X free=%08X/%08X "
                        "vblank=%08X/%08X display=%08X target=%08X\n", n,
                ram[0x55C450 / 4], ram[0x55C454 / 4], ram[0x55C458 / 4],
                ram[0x55C45C / 4], ram[0x557A58 / 4], ram[0x557A5C / 4],
                ram[0x55C464 / 4], ram[0x55C46C / 4]);
}

static void present_enqueue(void)
{
    static int logged;
    static unsigned sequence;
    pthread_mutex_lock(&present_queue_lock);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[PRESENT] serialized pushbuffer callback active\n");
    }
    sub_00241C00();
    trace_present_queue("enqueue", &sequence);
    pthread_mutex_unlock(&present_queue_lock);
}

/* The hand-written overrides, unchanged.  Hooks wrap this, not replace it:
 * manual_builtin is also the first arm of recomp_lookup_manual_original, so a
 * mod hook on an address that already has an override still chains to it. */
static recomp_func_t manual_builtin(uint32_t xbox_va)
{
    /*
     * TODO: Add your overrides here. Examples:
     *
     * if (xbox_va == 0x00012345) return traced_sub_00012345;
     * if (xbox_va == 0x00067890) return stub_00067890;
     * if (xbox_va == 0x000ABCDE) return fixed_sub_000ABCDE;
     */

    /* Surface element reader. Folded into sub_00355000 by the lifter, so the
     * vtable slot 0x00355600 was not a dispatch entry and the call was skipped.
     * The skipped read left the stream on the element, and the following
     * string pass treated those bytes as a length. */
    if (xbox_va == 0x00355600u)
        return sub_00355600;
    if (xbox_va == 0x00194620u)
        return sub_00194620;
    if (xbox_va == 0x00206790u)
        return sub_00206790;
    if (xbox_va == 0x00326590u)
        return sub_00326590;
    if (xbox_va == 0x0033D9D0u)
        return sub_0033D9D0;
    if (xbox_va == 0x003BC070u)
        return sub_003BC070;
    if (xbox_va == 0x00241B70u)
        return present_retire;
    if (xbox_va == 0x00241C00u)
        return present_enqueue;
    if (xbox_va == 0x00014120u)
        return manual_sub_00014120;
    if (xbox_va == 0x000258B0u)
        return manual_sub_000258B0;
    {
        static int no_41a0d4 = -1, no_415104 = -1;
        if (no_41a0d4 < 0)
            no_41a0d4 = getenv("RECOMP_NO_MANUAL_CRT") != NULL || getenv("RECOMP_NO_41A0D4") != NULL;
        if (no_415104 < 0)
            no_415104 = getenv("RECOMP_NO_MANUAL_CRT") != NULL || getenv("RECOMP_NO_415104") != NULL;
        if (!no_41a0d4) {
            if (xbox_va == 0x0041A0D4u)
                return manual_sub_0041A0D4;
            if (xbox_va == 0x0041A0DBu)
                return manual_sub_0041A0DB;
        }
        if (!no_415104) {
            if (xbox_va == 0x00415104u)
                return manual_sub_00415104;
        }
    }

    (void)xbox_va;
    return (recomp_func_t)0;
}

/* ICALL dispatch entry.  With no mod hooks registered this is exactly the old
 * function: one global load and a not-taken branch, then manual_builtin. */
recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    if (g_recomp_hook_count != 0) {
        recomp_func_t hooked = (recomp_func_t)recomp_hook_lookup(xbox_va);
        if (hooked != NULL)
            return hooked;
    }
    return manual_builtin(xbox_va);
}

/* The unhooked chain, for a replace hook that wants to run the original:
 * hand-written override, then generated dispatch, then the kernel bridge.
 * This mirrors what RECOMP_ICALL does after recomp_lookup_manual. */
recomp_func_t recomp_lookup_manual_original(uint32_t xbox_va)
{
    recomp_func_t fn = manual_builtin(xbox_va);

    if (fn == NULL)
        fn = recomp_lookup(xbox_va);
    if (fn == NULL)
        fn = recomp_lookup_kernel(xbox_va);
    return fn;
}

/* ── ICALL failure logging ─────────────────────────────────── */

/*
 * Called when RECOMP_ICALL cannot resolve a target address.
 * This usually means one of:
 *   - A vtable dispatch to an address not in the dispatch table
 *   - A function pointer loaded from uninitialized or corrupt memory
 *   - A kernel thunk address that the bridge doesn't handle
 *
 * During early bring-up you will see many of these. Most are harmless
 * (the ICALL macro pops the dummy return address and continues).
 * Focus on the ones that cause crashes or incorrect behavior.
 */
void recomp_icall_fail_log(uint32_t va)
{
    enum { SLOTS = 64 };
    static RECOMP_TLS struct {
        uint32_t address;
        uint64_t hits;
    } seen[SLOTS];
    static RECOMP_TLS unsigned used;
    unsigned slot;

    for (slot = 0; slot < used && seen[slot].address != va; slot++)
        ;
    if (slot == used) {
        if (used == SLOTS)
            return;
        seen[used++].address = va;
    }
    uint64_t hits = ++seen[slot].hits;
    if (hits > 4 && (hits & (hits - 1)))
        return;

    const char *trace_va = getenv("RECOMP_ICALL_STACK_VA");
    fprintf(stderr, "[ICALL] Failed to resolve VA 0x%08X (target hits: %llu, total calls: %llu)\n",
            va, (unsigned long long)hits, (unsigned long long)g_icall_count);

    if (trace_va && strtoul(trace_va, NULL, 0) == va &&
        g_esp >= 0x10000u && g_esp <= 0x03FFFFC0u) {
        const volatile uint32_t *stack = (const volatile uint32_t *)
            ((uintptr_t)g_xbox_mem_offset + g_esp);
        fprintf(stderr, "  [ICALL] esp=%08X ecx=%08X stack:", g_esp, g_ecx);
        for (unsigned i = 0; i < 16; i++)
            fprintf(stderr, " %08X", stack[i]);
        fputc('\n', stderr);
    }

    /* Dump last 16 call targets from the ring buffer */
    fprintf(stderr, "  Recent ICALL targets:\n");
    for (int i = 0; i < 16; i++) {
        int idx = (g_icall_trace_idx - 16 + i) & 15;
        if (g_icall_trace[idx])
            fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
    }
    fflush(stderr);
}

/* An indirect call whose target is not code: a null or wild function pointer.
 *
 * Skipping these is right -- calling a data address is worse -- but skipping
 * them *silently* is not. They almost always arrive inside a loop, so the
 * symptom is a hang with no output rather than a diagnosable null vtable call.
 *
 * Rate-limited per address: a spin can produce millions of these, and the
 * useful information is which addresses occur, not how often.
 */
void recomp_icall_not_code_log(uint32_t va)
{
    enum { SLOTS = 16 };
    static RECOMP_TLS uint32_t seen[SLOTS];
    static RECOMP_TLS uint64_t hits[SLOTS];
    static RECOMP_TLS int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    /* Report at 1, 10, 100, 1000 ... rather than once. A single line says a
     * wild pointer was skipped; the progression says it is being skipped in a
     * loop, which is the difference between a curiosity and the reason the
     * title is hung. */
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped %llu time(s) "
                    "(null or wild function pointer, at call #%llu)\n",
            va, (unsigned long long)hits[i],
            (unsigned long long)g_icall_count);
    if (hits[i] == 1) {
        uint32_t ret_va = 0u;
        if (g_xbox_mem_offset && g_esp >= 0x10000u && g_esp <= 0x03FFFFFCu)
            memcpy(&ret_va, (const void *)((uintptr_t)g_xbox_mem_offset + g_esp), 4);
        fprintf(stderr, "  [ICALL] caller_ret=0x%08X esp=0x%08X ecx=0x%08X eax=0x%08X recent:",
                ret_va, g_esp, g_ecx, g_eax);
        for (int k = 8; k < 16; k++) {
            int idx = (g_icall_trace_idx - 16 + k) & 15;
            if (g_icall_trace[idx])
                fprintf(stderr, " %08X", g_icall_trace[idx]);
        }
        fputc('\n', stderr);
        if (g_xbox_mem_offset && g_ecx >= 0x10000u) {
            uint32_t obj = g_ecx;
            uint32_t obj_lo = (obj >= 0x80000000u && obj < 0x84000000u) ? (obj & 0x03FFFFFFu) : obj;
            if (obj_lo >= 0x10000u && obj_lo < 0x03FFFFE0u) {
                uint32_t w0 = 0, w1 = 0, w2 = 0, w3 = 0;
                memcpy(&w0, (const void *)((uintptr_t)g_xbox_mem_offset + obj_lo), 4);
                memcpy(&w1, (const void *)((uintptr_t)g_xbox_mem_offset + obj_lo + 4), 4);
                memcpy(&w2, (const void *)((uintptr_t)g_xbox_mem_offset + obj_lo + 8), 4);
                memcpy(&w3, (const void *)((uintptr_t)g_xbox_mem_offset + obj_lo + 12), 4);
                fprintf(stderr, "  [ICALL] [ecx]=%08X %08X %08X %08X", w0, w1, w2, w3);
                uint32_t vt = (w0 >= 0x80000000u && w0 < 0x84000000u) ? (w0 & 0x03FFFFFFu) : w0;
                if (vt >= 0x10000u && vt < 0x03FFFFE0u) {
                    uint32_t v0 = 0, v1 = 0, v2 = 0, v3 = 0;
                    memcpy(&v0, (const void *)((uintptr_t)g_xbox_mem_offset + vt), 4);
                    memcpy(&v1, (const void *)((uintptr_t)g_xbox_mem_offset + vt + 4), 4);
                    memcpy(&v2, (const void *)((uintptr_t)g_xbox_mem_offset + vt + 8), 4);
                    memcpy(&v3, (const void *)((uintptr_t)g_xbox_mem_offset + vt + 12), 4);
                    fprintf(stderr, " [[ecx]]=%08X %08X %08X %08X", v0, v1, v2, v3);
                }
                fputc('\n', stderr);
            }
        }
    }
    fflush(stderr);
}

/* ── Untranslated instructions ───────────────────────────────────────────
 *
 * The lifter emits RECOMP_UNIMPL(text, va) at every instruction it has no
 * translation for, in place of the bare comment it used to leave. The
 * instruction is still a no-op; this only stops the omission being silent.
 * RECOMP_UNIMPL_TRAP=1 aborts at the first hit, at the guest address of the
 * cause rather than wherever the damage surfaces. */
void recomp_unimpl(const char *text, uint32_t va)
{
    static int printed;
    const char *trap;
    int stop;

    if (recomp_cmpxchg8b(text))
        return;

    trap = getenv("RECOMP_UNIMPL_TRAP");
    stop = trap && *trap && *trap != '0';
    if (printed < 50 || stop) {
        printed++;
        fprintf(stderr,
                "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X"
                " (a no-op; set RECOMP_UNIMPL_TRAP=1 to stop here)\n",
                text, va);
        fflush(stderr);
    }
    if (stop) abort();
}
