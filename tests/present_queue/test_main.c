#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef void (*guest_function)(void);
guest_function recomp_lookup_manual(uint32_t address);
void sub_00242570(void);
void recomp_present_wait_unlocked(void);

volatile uint32_t g_icall_trace[16], g_icall_trace_idx;
volatile uint64_t g_icall_count;
_Thread_local uint32_t g_eax, g_ebx, g_ecx, g_edi, g_edx, g_eflags, g_esp;
ptrdiff_t g_xbox_mem_offset;

void sub_00194620(void) {}
void sub_00206790(void) {}
void sub_00326590(void) {}
void sub_0033D9D0(void) {}
void sub_00355600(void) {}
void sub_003BC070(void) {}

static atomic_int writers;
static atomic_int overlap;
static atomic_uint retirements;
static int needs_wait = 1;

static void touch_queue(void)
{
    if (atomic_fetch_add(&writers, 1) != 0)
        atomic_store(&overlap, 1);
    sched_yield();
    atomic_fetch_sub(&writers, 1);
}

void sub_00241B70(void)
{
    touch_queue();
    atomic_fetch_add(&retirements, 1);
}

void sub_00241C00(void)
{
    touch_queue();
}

void sub_00242500(void)
{
    /* Retiring a frame while the consumer is waiting must acquire the lock. */
    recomp_lookup_manual(0x00241B70u)();
}

void sub_00242570_body(void)
{
    if (needs_wait) {
        needs_wait = 0;
        recomp_present_wait_unlocked();
    }
    touch_queue();
}

static void *callbacks(void *unused)
{
    guest_function retire = recomp_lookup_manual(0x00241B70u);
    guest_function enqueue = recomp_lookup_manual(0x00241C00u);

    (void)unused;
    for (int i = 0; i < 4000; i++) {
        enqueue();
        retire();
    }
    return NULL;
}

int main(void)
{
    void *ram = calloc(1, 0x560000u);
    pthread_t thread;

    if (!ram)
        return 1;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)ram;

    sub_00242570();
    if (atomic_load(&retirements) != 1 || pthread_create(&thread, NULL, callbacks, NULL) != 0)
        return 1;
    for (int i = 0; i < 4000; i++)
        sub_00242570();
    pthread_join(thread, NULL);
    free(ram);

    if (atomic_load(&overlap) || atomic_load(&retirements) != 4001) {
        fputs("Display queue operations overlapped or a retirement was lost\n", stderr);
        return 1;
    }
    return 0;
}
