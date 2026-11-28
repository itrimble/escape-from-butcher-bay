#include <cassert>

#include "nv2a_vsh_light.h"

static Nv2aVshProgramInfo add_program(unsigned a_mux, unsigned c_mux,
                                      unsigned c_swizzle, bool negate_c,
                                      bool relative)
{
    Nv2aVshProgramInfo program = {};
    program.count = 1;
    program.words[0][1] = (3u << 21) | (42u << 13);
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

    assert(detect_vsh_light_const(&constant_zero) == 42);
    assert(detect_vsh_light_const(&constant_three) == 42);
    assert(detect_vsh_light_const(&temporary) == -1);
    assert(detect_vsh_light_const(&addition) == -1);
    assert(detect_vsh_light_const(&relative) == -1);
    return 0;
}
