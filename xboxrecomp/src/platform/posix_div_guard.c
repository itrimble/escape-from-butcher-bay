/*
 * posix_div_guard.c -- complete a guest div/idiv by zero on x86-64 Linux with
 * the result the arm64 build produces.
 *
 * The recompiler lifts a guest div/idiv to C "/" and "%". C leaves a zero
 * divisor undefined: arm64's SDIV returns 0 and the guest carries on, while
 * x86-64 raises #DE, delivered as SIGFPE, and the process dies. A worker
 * thread racing a level stream can hand the divide a zero divisor that the
 * arm64 host never reports, so the same build "works on the Mac" and dies on
 * the Deck.
 *
 * This is the recovery the SIGFPE handler calls before its generic crash
 * path. It decodes the faulting instruction, and if it is a register-operand
 * div/idiv with a zero divisor it writes quotient 0 and remainder 0, advances
 * RIP and lets the thread resume. That is exactly what the arm64 build gets
 * from SDIV, so the two hosts agree without touching the re-lifted C.
 *
 * Deliberately narrow:
 *   - register operands only. Every divide the lifter emits materialises the
 *     divisor in a register; a memory-form fault is left to the crash path
 *     rather than guessed at with a hand-rolled effective address.
 *   - zero divisor only. A non-zero divisor that still faults means the
 *     quotient overflowed, which is a different guest bug and is left
 *     visible.
 */
#define _GNU_SOURCE 1

#include "posix_div_guard.h"

#if defined(__x86_64__) && defined(__linux__)

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mmio_decode_x86_64.h"

#define DIV_GROUP3_DIV  6
#define DIV_GROUP3_IDIV 7

/* Legacy prefix bytes this decoder folds into the length. The two it refuses
 * change the effective address (segment base, 32-bit addressing) and cannot
 * appear on a register operand in generated code. Returns the offset of the
 * opcode, or -1 for a form it will not decode. */
static int div_prefixes(const uint8_t *p, int *opsz16, int *rex)
{
    int i = 0;

    *opsz16 = 0;
    *rex = 0;
    for (;;) {
        uint8_t b = p[i];

        if (b == 0x66) {
            *opsz16 = 1;
        } else if (b == 0x67 || b == 0x64 || b == 0x65) {
            return -1;
        } else if (b != 0xF0 && b != 0xF2 && b != 0xF3 &&
                   b != 0x2E && b != 0x36 && b != 0x3E && b != 0x26) {
            break;
        }
        if (++i > 12)
            return -1;
    }
    if (p[i] >= 0x40 && p[i] <= 0x4F)
        *rex = p[i++];
    return i;
}

int xbox_PosixDivFault(void *ucv)
{
    mmio_ctx_t *uc = (mmio_ctx_t *)ucv;
    uintptr_t pc = MMIO_CTX_PC(uc);
    const uint8_t *p = (const uint8_t *)pc;
    int i, opsz16, rex, mod, reg, rm, rip_rel, oplen, width, is_signed;
    uint64_t divisor;
    static int logged;

    if (!uc || !p)
        return 0;
    i = div_prefixes(p, &opsz16, &rex);
    if (i < 0)
        return 0;
    if (p[i] != 0xF7)           /* group 3 at 32/64-bit; 0xF6 is byte-width */
        return 0;
    i++;
    oplen = mmio_x86_modrm(p + i, (rex >> 2) & 1, rex & 1,
                           &mod, &reg, &rm, &rip_rel);
    if (mod != 3)
        return 0;
    if (reg != DIV_GROUP3_DIV && reg != DIV_GROUP3_IDIV)
        return 0;
    is_signed = reg == DIV_GROUP3_IDIV;
    width = (rex & 8) ? 8 : (opsz16 ? 2 : 4);
    (void)rip_rel;
    divisor = mmio_x86_read_operand_reg(uc, rm, width, 1);
    if (divisor != 0)
        return 0;

    /* The arm64 result for a zero divisor: SDIV gives 0, and the lifted
     * "/" and "%" both read 0. */
    mmio_x86_write_operand_reg(uc, 0, 0, width, 1);   /* quotient  -> rax/ax */
    mmio_x86_write_operand_reg(uc, 2, 0, width, 1);   /* remainder -> rdx/dx */
    MMIO_CTX_SET_PC(uc, pc + (uintptr_t)(i + oplen));

    if (logged < 8) {
        logged++;
        fprintf(stderr, "  [DIV] guest %s by zero at host pc 0x%lx -> 0 "
                        "(arm64 SDIV result)\n",
                is_signed ? "idiv" : "div", (unsigned long)pc);
        if (logged == 8)
            fprintf(stderr, "  [DIV] further guest divides by zero are silent\n");
    }
    return 1;
}

#else /* !(__x86_64__ && __linux__) */

int xbox_PosixDivFault(void *ucv)
{
    (void)ucv;
    return 0;
}

#endif
