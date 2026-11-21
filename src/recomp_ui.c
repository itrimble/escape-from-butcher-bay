/* Guest UI entry points missed by function discovery. */
#define RECOMP_GENERATED_CODE
#include "recomp_funcs.h"

/* The translator followed a debug-trap slide after sub_001945B0 and
 * folded this separate vtable target into that function. Preserve its
 * thiscall registers, nested calls, and final virtual tail dispatch. */
void sub_00194620(void)
{
    uint32_t frame = g_seh_ebp;
    uint32_t saved_esp;
    uint32_t flags_value;

    PUSH32(esp, esi);
    PUSH32(esp, edi);
    edi = ecx;
    eax = edi;
    g_ebp = g_seh_ebp = frame;
    PUSH32(esp, 0x0019462Bu);
    RECOMP_ABI_CALL(0x001945B0u, sub_001945B0);

    eax = MEM32(edi);
    ecx = edi;
    esi = edi;
    saved_esp = esp;
    g_ebp = g_seh_ebp = frame;
    PUSH32(esp, 0x00194634u);
    RECOMP_ICALL_SAFE_AT(MEM32(eax + 0x38), saved_esp, 0x00194631u);

    while (eax) {
        eax = MEM32(esi + 0x54) | 1u;
        edx = MEM32(esi);
        saved_esp = esp;
        PUSH32(esp, edi);
        ecx = esi;
        MEM32(esi + 0x54) = eax;
        g_ebp = g_seh_ebp = frame;
        PUSH32(esp, 0x00194649u);
        RECOMP_ICALL_SAFE_AT(MEM32(edx + 0x38), saved_esp, 0x00194646u);

        ecx = eax;
        g_ebp = g_seh_ebp = frame;
        PUSH32(esp, 0x00194650u);
        RECOMP_ABI_CALL(0x00194430u, sub_00194430);

        eax = MEM32(esi);
        ecx = esi;
        saved_esp = esp;
        g_ebp = g_seh_ebp = frame;
        PUSH32(esp, 0x00194657u);
        RECOMP_ICALL_SAFE_AT(MEM32(eax + 0x38), saved_esp, 0x00194654u);

        esi = eax;
        edx = MEM32(esi);
        ecx = esi;
        saved_esp = esp;
        g_ebp = g_seh_ebp = frame;
        PUSH32(esp, 0x00194660u);
        RECOMP_ICALL_SAFE_AT(MEM32(edx + 0x38), saved_esp, 0x0019465Du);
    }

    flags_value = MEM32(esi + 0x54) | 1u;
    MEM32(esi + 0x54) = flags_value;
    eax = MEM32(edi);
    ecx = edi;
    POP32(esp, edi);
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) |
               (RECOMP_PARITY8(flags_value) ? 4u : 0u) |
               ((flags_value >> 31) ? 0x80u : 0u);
    g_seh_ebp = frame;
    RECOMP_ITAIL(MEM32(eax + 0xD4));
}
