#include <cstdio>

#include "nv2a_vsh_light.h"
#include "nv2a_rt_vsh_geometry.h"

static Nv2aVshProgramInfo add_program(unsigned a_mux, unsigned c_mux,
                                      unsigned c_swizzle, bool negate_c,
                                      bool relative)
{
    Nv2aVshProgramInfo program = {};
    program.count = 1;
    program.words[0][1] = (3u << 21) | (42u << 13) | 0x1bu;
    program.words[0][2] = (a_mux << 26) | (c_swizzle << 2) |
                          (unsigned(negate_c) << 10);
    program.words[0][3] = (c_mux << 28) | (unsigned(relative) << 1);
    return program;
}

int main()
{
    /* These use the same xyzw swizzle but different C source selectors. */
    auto constant_zero = add_program(2, 0, 0x1b, true, false);
    auto constant_three = add_program(2, 3, 0x1b, true, false);
    auto temporary = add_program(2, 1, 0x18, true, false);
    auto addition = add_program(2, 0, 0x1b, false, false);
    auto relative = add_program(2, 0, 0x1b, true, true);
    auto broadcast_position = constant_zero;
    broadcast_position.words[0][1] &= ~0xffu; /* v0.xxxx */
    auto broadcast_constant = add_program(2, 0, 0x00, true, false);
    auto moved_position = constant_zero;
    moved_position.count = 2;
    for (int word = 0; word < 4; ++word)
        moved_position.words[1][word] = moved_position.words[0][word];
    moved_position.words[0][1] = (1u << 21) | 0x1bu; /* MOV R3.xyz, v0 */
    moved_position.words[0][2] = (2u << 26);
    moved_position.words[0][3] = (0xEu << 24) | (3u << 20);
    moved_position.words[1][2] = (moved_position.words[1][2] & ~(3u << 26)) |
                                 (1u << 26) | (3u << 28); /* A = R3 */
    auto negated_move = moved_position;
    negated_move.words[0][1] |= (1u << 8);
    auto swizzled_move = moved_position;
    swizzled_move.words[0][1] &= ~0xffu;
    auto ilu_overwrites_position = moved_position;
    ilu_overwrites_position.count = 3;
    for (int word = 0; word < 4; ++word)
        ilu_overwrites_position.words[2][word] = ilu_overwrites_position.words[1][word];
    for (int word = 0; word < 4; ++word)
        ilu_overwrites_position.words[1][word] = 0;
    ilu_overwrites_position.words[1][1] = 1u << 25; /* ILU-only -> R3.x */
    ilu_overwrites_position.words[1][3] = (8u << 16) | (3u << 20);
    auto ilu_overwrites_w_only = ilu_overwrites_position;
    ilu_overwrites_w_only.words[1][3] = (1u << 16) | (3u << 20);
    auto mac_overwrites_w_only = ilu_overwrites_position;
    mac_overwrites_w_only.words[1][1] = (1u << 21) | 0x1bu; /* MOV R3.w */
    mac_overwrites_w_only.words[1][2] = (2u << 26);
    mac_overwrites_w_only.words[1][3] = (1u << 24) | (3u << 20);
    auto mac_overwrites_x = mac_overwrites_w_only;
    mac_overwrites_x.words[1][3] = (8u << 24) | (3u << 20);
    auto paired_ilu_overwrites_r1 = ilu_overwrites_position;
    paired_ilu_overwrites_r1.words[0][3] = (0xEu << 24) | (1u << 20);
    paired_ilu_overwrites_r1.words[1][1] |= 2u << 21; /* paired ILU -> R1.x */
    paired_ilu_overwrites_r1.words[2][2] &= ~(15u << 28);
    paired_ilu_overwrites_r1.words[2][2] |= 1u << 28;
    Nv2aVshProgramInfo invalid_count = {};
    invalid_count.count = NV2A_VSH_SLOTS + 1;

    struct Case { const char *name; const Nv2aVshProgramInfo *program; int expected; };
    const Case cases[] = {
        {"constant selector 0", &constant_zero, 42},
        {"constant selector 3", &constant_three, 42},
        {"temporary selector", &temporary, -1},
        {"addition", &addition, -1},
        {"relative", &relative, -1},
        {"broadcast position", &broadcast_position, -1},
        {"broadcast constant", &broadcast_constant, -1},
        {"moved position", &moved_position, 42},
        {"negated moved position", &negated_move, -1},
        {"broadcast moved position", &swizzled_move, -1},
        {"ILU overwrote position x", &ilu_overwrites_position, -1},
        {"ILU overwrote position w only", &ilu_overwrites_w_only, 42},
        {"MAC overwrote position w only", &mac_overwrites_w_only, 42},
        {"MAC overwrote position x", &mac_overwrites_x, -1},
        {"paired ILU overwrote R1 x", &paired_ilu_overwrites_r1, -1},
        {"invalid instruction count", &invalid_count, -1},
        {"null", nullptr, -1},
    };
    int failures = 0;
    {
        const float guest_immediate[4] = {3, 4, 5, 6};
        float fallback[4] = {}, pulled[4] = {};
        nv2a_rt_vsh_fallback_value(3, guest_immediate, fallback);
        if (!nv2a_rt_vsh_pull(nullptr, 0, 0, 0, 2, 3, 0, fallback, pulled) ||
            pulled[0] != 0 || pulled[1] != 0 || pulled[2] != 0 || pulled[3] != 1) {
            std::fprintf(stderr, "zero-stride attribute differs from raster default\n"); ++failures;
        }
        nv2a_rt_vsh_fallback_value(0, guest_immediate, fallback);
        if (!nv2a_rt_vsh_pull(nullptr, 0, 0, 0, 2, 0, 0, fallback, pulled) ||
            pulled[0] != 3 || pulled[1] != 4 || pulled[2] != 5 || pulled[3] != 6) {
            std::fprintf(stderr, "absent attribute lost guest immediate\n"); ++failures;
        }
    }
    {
        float positions[2][4] = {{2, 3, 4, 1}, {5, 6, 7, 1}};
        Nv2aRtVshInput attr = {};
        attr.base = (const uint8_t *)positions;
        attr.length = sizeof positions;
        attr.stride = sizeof positions[0];
        attr.type = 2; attr.size = 4;
        if (!nv2a_rt_vsh_f32_has_unit_w(&attr, 2)) {
            std::fprintf(stderr, "unit homogeneous positions rejected\n"); ++failures;
        }
        positions[1][3] = 2;
        if (nv2a_rt_vsh_f32_has_unit_w(&attr, 2)) {
            std::fprintf(stderr, "non-unit homogeneous position accepted\n"); ++failures;
        }
        positions[1][3] = NAN;
        if (nv2a_rt_vsh_f32_has_unit_w(&attr, 2)) {
            std::fprintf(stderr, "NaN homogeneous position accepted\n"); ++failures;
        }
        positions[1][3] = 1;
        attr.length--;
        if (nv2a_rt_vsh_f32_has_unit_w(&attr, 2)) {
            std::fprintf(stderr, "truncated homogeneous positions accepted\n"); ++failures;
        }
        attr.length++;
        attr.stride = 0;
        if (nv2a_rt_vsh_f32_has_unit_w(&attr, 2)) {
            std::fprintf(stderr, "immediate homogeneous input accepted\n"); ++failures;
        }
        attr.stride = sizeof positions[0];
        if (nv2a_rt_vsh_f32_has_unit_w(&attr, 0)) {
            std::fprintf(stderr, "empty homogeneous input accepted\n"); ++failures;
        }
    }
    {
        const uint8_t packed_positions[] = {0xfe, 0xff, 0x04, 0x00, 0x06, 0x00,
                                            0x02, 0x00, 0xfc, 0xff, 0x08, 0x00};
        Nv2aRtVshInput attr = {};
        attr.base = packed_positions; attr.length = sizeof packed_positions;
        attr.stride = 6; attr.type = 5; attr.size = 3;
        float constants[192 * 4] = {};
        constants[44 * 4] = 0.5f; constants[44 * 4 + 1] = 2.0f;
        constants[44 * 4 + 2] = 0.25f; constants[44 * 4 + 3] = 1.0f;
        constants[45 * 4] = 1.0f; constants[45 * 4 + 1] = -1.0f;
        float decoded[6] = {};
        if (!nv2a_rt_vsh_decode_scaled_s16(&attr, 2, constants, decoded) ||
            decoded[0] != 0 || decoded[1] != 7 || decoded[2] != 1.5f ||
            decoded[3] != 2 || decoded[4] != -9 || decoded[5] != 2) {
            std::fprintf(stderr, "packed-position scale/offset decode failed\n");
            ++failures;
        }
        attr.length--;
        if (nv2a_rt_vsh_decode_scaled_s16(&attr, 2, constants, decoded)) {
            std::fprintf(stderr, "truncated packed positions accepted\n"); ++failures;
        }
        attr.length++;
        constants[45 * 4 + 3] = 0.5f;
        if (nv2a_rt_vsh_decode_scaled_s16(&attr, 2, constants, decoded)) {
            std::fprintf(stderr, "non-unit packed homogeneous coordinate accepted\n"); ++failures;
        }
        constants[45 * 4 + 3] = 0;
        constants[44 * 4] = NAN;
        if (nv2a_rt_vsh_decode_scaled_s16(&attr, 2, constants, decoded)) {
            std::fprintf(stderr, "non-finite packed-position scale accepted\n"); ++failures;
        }
    }
    {
        const float immediate[4] = {3, 4, 5, 6};
        float pulled[4] = {};
        const uint8_t snorm[] = {0x00, 0x80, 0xff, 0x7f};
        const uint8_t bgra[] = {0, 127, 255, 64};
        const uint8_t values[] = {0, 0, 0x80, 0x3f, 0, 0, 0x20, 0x40};
        const uint8_t packed[] = {0xff, 0x03, 0x20, 0x80};
        const float screen[] = {420, -30, 4, 33550};
        const float scale[] = {200, -300}, offset[] = {320, 240};
        float view[3] = {};
        if (!nv2a_rt_vsh_pull(nullptr, 0, 0, 0, 2, 0, 0, immediate, pulled) ||
            pulled[0] != 3 || pulled[3] != 6 ||
            !nv2a_rt_vsh_pull(snorm, sizeof snorm, 0, 4, 1, 2, 0, immediate, pulled) ||
            pulled[0] != -1 || pulled[1] != 1 || pulled[2] != 0 || pulled[3] != 1 ||
            nv2a_rt_vsh_pull(snorm, sizeof snorm, 0, 4, 1, 2, 1, immediate, pulled) ||
            !nv2a_rt_vsh_pull(bgra, sizeof bgra, 0, 4, 0, 4, 0, immediate, pulled) ||
            pulled[0] != 1 || pulled[2] != 0 ||
            !nv2a_rt_vsh_pull(values, sizeof values, 0, 8, 2, 2, 0, immediate, pulled) ||
            pulled[0] != 1 || pulled[1] != 2.5f ||
            !nv2a_rt_vsh_pull(bgra, sizeof bgra, 0, 4, 4, 3, 0, immediate, pulled) ||
            pulled[0] != 0 || pulled[2] != 1 || pulled[3] != 1 ||
            !nv2a_rt_vsh_pull(snorm, sizeof snorm, 0, 4, 5, 2, 0, immediate, pulled) ||
            pulled[0] != -32768 || pulled[1] != 32767 ||
            !nv2a_rt_vsh_pull(packed, sizeof packed, 0, 4, 6, 3, 0, immediate, pulled) ||
            pulled[0] != 1 || pulled[1] >= -1 || pulled[2] >= -1 ||
            !nv2a_rt_vsh_to_view(screen, 3355, scale, offset, view) ||
            fabsf(view[0] - 5) > 1e-5f || fabsf(view[1] - 9) > 1e-5f ||
            fabsf(view[2] - 10) > 1e-5f ||
            nv2a_rt_vsh_to_view(screen, 0, scale, offset, view)) {
            std::fprintf(stderr, "RT VSH input or view reconstruction failed\n");
            ++failures;
        }
    }
    /* Real indexed-constant multiply from a Feed Ward program whose position
     * uses weighted matrix rows, plus a relative bit with no constant read. */
    Nv2aVshProgramInfo deform = {};
    deform.count = 1;
    deform.words[0][1] = 0x0088c855u;
    deform.words[0][2] = 0x4836d86cu;
    deform.words[0][3] = 0x1f000002u;
    Nv2aVshProgramInfo unused_relative = {};
    unused_relative.count = 1;
    unused_relative.words[0][3] = 2u;
    if (!vsh_reads_relative_constant(&deform) ||
        vsh_reads_relative_constant(&unused_relative) ||
        vsh_reads_relative_constant(&constant_zero) ||
        !vsh_reads_relative_constant(&relative)) {
        std::fprintf(stderr, "relative constant detection failed\n");
        ++failures;
    }
    for (const auto &test : cases) {
        int actual = detect_vsh_light_const(test.program);
        if (actual != test.expected) {
            std::fprintf(stderr, "%s: expected %d, got %d\n", test.name, test.expected, actual);
            ++failures;
        }
    }
    return failures ? 1 : 0;
}
