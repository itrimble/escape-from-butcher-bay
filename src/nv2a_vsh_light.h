#ifndef NV2A_VSH_LIGHT_H
#define NV2A_VSH_LIGHT_H

#include <stdint.h>
#include <string.h>
#include "nv2a_vsh_interp.h"

/* Scan a Kelvin VSH program once at compile time to identify if it computes a
 * per-light vector (Kelvin ADD mac==3: _a + _c, or MAD mac==4: _a*_b + _c, with
 * 1-hop MOV temp tracking) where c[k] holds an object-space point/spot light
 * position combined with vertex position v0. Returns k or -1 if none. */
static int detect_vsh_light_const(const Nv2aVshProgramInfo *prog)
{
    if (!prog)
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
        uint32_t rel      = (ins[3] >> 1) & 1u;
        uint32_t vreg     = (ins[1] >> 9) & 0xFu;
        uint32_t cidx     = (ins[1] >> 13) & 0xFFu;
        uint32_t tdst     = (ins[3] >> 20) & 0xFu;
        uint32_t mac_mask = (ins[3] >> 24) & 0xFu;
        uint32_t oaddr    = (ins[3] >> 3) & 0xFFu;
        uint32_t to_o     = (ins[3] >> 11) & 1u;

        /* Slot 0 (_a), Slot 1 (_b), Slot 2 (_c) per nv2a_vsh_msl.c */
        uint32_t neg0 = (ins[1] >> 8) & 1u;
        uint32_t mx0  = (ins[2] >> 26) & 3u;
        uint32_t r0   = (ins[2] >> 28) & 0xFu;

        uint32_t neg1 = (ins[2] >> 25) & 1u;
        uint32_t mx1  = (ins[2] >> 11) & 3u;
        uint32_t r1   = (ins[2] >> 13) & 0xFu;

        uint32_t neg2 = (ins[2] >> 10) & 1u;
        uint32_t mx2  = (ins[3] >> 28) & 3u;
        uint32_t r2   = ((ins[2] & 3u) << 2) | ((ins[3] >> 30) & 3u);

        auto is_v0_slot = [&](uint32_t mx, uint32_t reg) -> int {
            if (mx == 2u && vreg == 0u) return 1;
            if (mx == 1u && reg <= 12u && reg_is_v0[reg]) return 1;
            return 0;
        };
        auto const_slot = [&](uint32_t mx, uint32_t reg) -> int {
            if ((mx == 0u || mx == 3u) && !rel && cidx >= 7u && cidx < 180u) return (int)cidx;
            if (mx == 1u && reg <= 12u && reg_const[reg] >= 7) return (int)reg_const[reg];
            return -1;
        };

        if (mac == 3u) {
            /* Kelvin ADD: _a + _c (slots 0 and 2). Look for c[k] - v0 or v0 - c[k]. */
            int a_v0 = is_v0_slot(mx0, r0);
            int c_v0 = is_v0_slot(mx2, r2);
            int a_ck = const_slot(mx0, r0);
            int c_ck = const_slot(mx2, r2);
            if ((neg0 ^ neg2) != 0u) {
                if (a_v0 && c_ck >= 7) return c_ck;
                if (c_v0 && a_ck >= 7) return a_ck;
            }
        } else if (mac == 4u && mad_fallback < 0) {
            /* Kelvin MAD: _a * _b + _c. Catch light vector offset into oT2/temp. */
            int ab_v0 = is_v0_slot(mx0, r0) || is_v0_slot(mx1, r1);
            int c_ck  = const_slot(mx2, r2);
            if (ab_v0 && c_ck >= 7 &&
                ((to_o && oaddr == 11u) || ((neg0 ^ neg1) != neg2))) {
                mad_fallback = c_ck;
            }
        }

        /* Maintain 1-hop MOV provenance for temp registers R0..R12. */
        if (mac_mask && tdst <= 12u) {
            if (mac == 1u && (mac_mask & 0xEu) == 0xEu) {
                reg_is_v0[tdst] = (uint8_t)is_v0_slot(mx0, r0);
                reg_const[tdst] = (int16_t)const_slot(mx0, r0);
            } else {
                reg_is_v0[tdst] = 0;
                reg_const[tdst] = -1;
            }
        }
    }
    return mad_fallback;
}

#endif
