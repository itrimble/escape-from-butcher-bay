#ifndef NV2A_VSH_LIGHT_H
#define NV2A_VSH_LIGHT_H

#include <stdint.h>
#include <string.h>
#include "nv2a_vsh_interp.h"

/* The RT recorder currently applies one rigid transform to raw positions.
 * Indexed constants can drive vertex deformation, so conservatively exclude
 * programs that read one until the shader is evaluated for RT geometry. This
 * can also exclude programs where the indexed read only affects other outputs. */
static int vsh_reads_relative_constant(const Nv2aVshProgramInfo *prog)
{
    if (!prog || prog->count > NV2A_VSH_SLOTS)
        return 1;
    for (uint32_t i = 0; i < prog->count; i++) {
        const uint32_t *ins = prog->words[i];
        if (!((ins[3] >> 1) & 1u))
            continue;
        uint32_t mac = (ins[1] >> 21) & 15u;
        uint32_t ilu = (ins[1] >> 25) & 7u;
        unsigned reads = 0;
        switch (mac) {
        case 1: case 13: reads |= 1u; break;
        case 2: case 5: case 6: case 7: case 8:
        case 9: case 10: case 11: case 12: reads |= 3u; break;
        case 3: reads |= 5u; break;
        case 4: reads |= 7u; break;
        }
        if (ilu)
            reads |= 4u;
        unsigned a = (ins[2] >> 26) & 3u;
        unsigned b = (ins[2] >> 11) & 3u;
        unsigned c = (ins[3] >> 28) & 3u;
        if (((reads & 1u) && (a == 0u || a == 3u)) ||
            ((reads & 2u) && (b == 0u || b == 3u)) ||
            ((reads & 4u) && (c == 0u || c == 3u)))
            return 1;
    }
    return 0;
}

/* Scan a Kelvin VSH program once at compile time to identify if it computes a
 * per-light vector (Kelvin ADD mac==3: _a + _c, or MAD mac==4: _a*_b + _c, with
 * 1-hop MOV temp tracking) where c[k] holds an object-space point/spot light
 * position combined with vertex position v0. This deliberately accepts only
 * xyz-preserving operand swizzles and non-negated MOV provenance; other valid
 * shader forms may be missed rather than treated as a light. Returns k or -1. */
static int detect_vsh_light_const(const Nv2aVshProgramInfo *prog)
{
    if (!prog || prog->count > NV2A_VSH_SLOTS)
        return -1;

    uint8_t reg_is_v0[13];
    int16_t reg_const[13];
    memset(reg_is_v0, 0, sizeof reg_is_v0);
    for (int r = 0; r < 13; r++)
        reg_const[r] = -1;

    int mad_fallback = -1;
    for (uint32_t i = 0; i < prog->count; i++) {
        const uint32_t *ins = prog->words[i];
        uint32_t mac      = (ins[1] >> 21) & 0xFu;
        uint32_t ilu      = (ins[1] >> 25) & 0x7u;
        uint32_t rel      = (ins[3] >> 1) & 1u;
        uint32_t vreg     = (ins[1] >> 9) & 0xFu;
        uint32_t cidx     = (ins[1] >> 13) & 0xFFu;
        uint32_t tdst     = (ins[3] >> 20) & 0xFu;
        uint32_t mac_mask = (ins[3] >> 24) & 0xFu;
        uint32_t ilu_mask = (ins[3] >> 16) & 0xFu;
        uint32_t oaddr    = (ins[3] >> 3) & 0xFFu;
        uint32_t to_o     = (ins[3] >> 11) & 1u;

        /* Slot 0 (_a), Slot 1 (_b), Slot 2 (_c) per nv2a_vsh_msl.c */
        uint32_t neg0 = (ins[1] >> 8) & 1u;
        uint32_t sw0  = ins[1] & 0xFFu;
        uint32_t mx0  = (ins[2] >> 26) & 3u;
        uint32_t r0   = (ins[2] >> 28) & 0xFu;

        uint32_t neg1 = (ins[2] >> 25) & 1u;
        uint32_t sw1  = (ins[2] >> 17) & 0xFFu;
        uint32_t mx1  = (ins[2] >> 11) & 3u;
        uint32_t r1   = (ins[2] >> 13) & 0xFu;

        uint32_t neg2 = (ins[2] >> 10) & 1u;
        uint32_t sw2  = (ins[2] >> 2) & 0xFFu;
        uint32_t mx2  = (ins[3] >> 28) & 3u;
        uint32_t r2   = ((ins[2] & 3u) << 2) | ((ins[3] >> 30) & 3u);

        auto is_v0_slot = [&](uint32_t mx, uint32_t reg, uint32_t sw) -> int {
            if ((sw & 0xFCu) != 0x18u) return 0; /* xyz must remain xyz */
            if (mx == 2u && vreg == 0u) return 1;
            if (mx == 1u && reg <= 12u && reg_is_v0[reg]) return 1;
            return 0;
        };
        auto const_slot = [&](uint32_t mx, uint32_t reg, uint32_t sw) -> int {
            if ((sw & 0xFCu) != 0x18u) return -1;
            if ((mx == 0u || mx == 3u) && !rel && cidx >= 7u && cidx < 180u) return (int)cidx;
            if (mx == 1u && reg <= 12u && reg_const[reg] >= 7) return (int)reg_const[reg];
            return -1;
        };

        if (mac == 3u) {
            /* Kelvin ADD: _a + _c (slots 0 and 2). Look for c[k] - v0 or v0 - c[k]. */
            int a_v0 = is_v0_slot(mx0, r0, sw0);
            int c_v0 = is_v0_slot(mx2, r2, sw2);
            int a_ck = const_slot(mx0, r0, sw0);
            int c_ck = const_slot(mx2, r2, sw2);
            if ((neg0 ^ neg2) != 0u) {
                if (a_v0 && c_ck >= 7) return c_ck;
                if (c_v0 && a_ck >= 7) return a_ck;
            }
        } else if (mac == 4u && mad_fallback < 0) {
            /* Kelvin MAD: _a * _b + _c. Catch light vector offset into oT2/temp. */
            int ab_v0 = is_v0_slot(mx0, r0, sw0) || is_v0_slot(mx1, r1, sw1);
            int c_ck  = const_slot(mx2, r2, sw2);
            if (ab_v0 && c_ck >= 7 &&
                ((to_o && oaddr == 11u) || ((neg0 ^ neg1) != neg2))) {
                mad_fallback = c_ck;
            }
        }

        /* Maintain 1-hop MOV provenance for temp registers R0..R12. */
        if (mac && mac != 13u && (mac_mask & 0xEu) && tdst <= 12u) {
            if (mac == 1u && !neg0 && (mac_mask & 0xEu) == 0xEu) {
                reg_is_v0[tdst] = (uint8_t)is_v0_slot(mx0, r0, sw0);
                reg_const[tdst] = (int16_t)const_slot(mx0, r0, sw0);
            } else {
                reg_is_v0[tdst] = 0;
                reg_const[tdst] = -1;
            }
        }
        /* ILU writes the encoded temp when unpaired, or R1 when paired with
         * any MAC. Its xyz writes invalidate provenance even if the MAC
         * instruction just established it in the same slot. */
        uint32_t ilu_dst = mac ? 1u : tdst;
        if (ilu && (ilu_mask & 0xEu) && ilu_dst <= 12u) {
            reg_is_v0[ilu_dst] = 0;
            reg_const[ilu_dst] = -1;
        }
    }
    return mad_fallback;
}

#endif
