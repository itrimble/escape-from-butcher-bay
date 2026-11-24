/* These pushbuffer fixtures do not boot a guest or run guest callbacks. */
#include "xbox_memory_layout.h"

typedef void (*guest_function)(void);

RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp;
RECOMP_TLS uint32_t g_ebp, g_seh_ebp, g_eflags;
unsigned nv2a_test_stack_requests;

static void guest_callback(void)
{
}

guest_function recomp_lookup(uint32_t address)
{
    if (address == 0x00241C00u || address == 0x00206790u)
        return guest_callback;
    return NULL;
}

guest_function recomp_lookup_manual(uint32_t address)
{
    (void)address;
    return NULL;
}

uint32_t xbox_GetDisplayFramebuffer(uint32_t *pitch)
{
    if (pitch)
        *pitch = 0;
    return 0;
}

int xbox_worker_stack_alloc(void)
{
    nv2a_test_stack_requests++;
    return -1;
}

void xbox_worker_stack_free(int slot)
{
    (void)slot;
}

void xbox_BridgeSignalGuestEvent(uint32_t guest_va)
{
    (void)guest_va;
}
