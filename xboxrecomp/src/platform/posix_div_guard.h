/*
 * posix_div_guard.h -- recover a guest div/idiv by zero on x86-64 Linux.
 *
 * The recompiler lifts a guest div/idiv to C "/" and "%". C leaves a zero
 * divisor undefined. The arm64 build's SDIV returns 0 and the guest carries
 * on, while x86-64 raises #DE, which surfaces as SIGFPE and kills the
 * process. A worker thread racing a level stream can hand the divide a zero
 * divisor that arm64 never reports, so the two builds disagree about whether
 * the title runs at all.
 *
 * xbox_PosixDivFault() is called from the host's SIGFPE handler with the
 * handler's ucontext_t *. It decodes the faulting instruction and, when it is
 * a div/idiv whose divisor is zero (or the one signed overflow case),
 * completes it with the arm64 result and advances RIP. Returns 1 when the
 * thread can resume, 0 when the fault is something else and the caller's
 * normal crash path should still report it.
 *
 * Scope: x86-64 Linux only. On every other host it is an inline 0. Only
 * register-operand div/idiv is completed; the generated code materialises a
 * divisor in a register, and a form this does not understand is reported
 * rather than guessed at.
 */
#ifndef XBOXRECOMP_POSIX_DIV_GUARD_H
#define XBOXRECOMP_POSIX_DIV_GUARD_H

#ifdef __cplusplus
extern "C" {
#endif

/* ucv is a ucontext_t * from a SA_SIGINFO SIGFPE handler. */
int xbox_PosixDivFault(void *ucv);

#ifdef __cplusplus
}
#endif

#endif /* XBOXRECOMP_POSIX_DIV_GUARD_H */
