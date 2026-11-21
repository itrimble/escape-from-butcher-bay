/*
 * NV2A Kelvin vertex program -> GLSL translator.
 *
 * Backend-agnostic generator emitting GLSL 410 core (macOS CGL), GLSL 310 es,
 * or GLSL 450 (Vulkan / SPIR-V) from the exact instruction encoding decoded by
 * nv2a_vsh_interp.c. Also emits a Transform Feedback verification variant so
 * every generated shader is checked against vsh_run_decoded on live vertices
 * before being promoted onto the GPU draw path.
 */
#ifndef NV2A_VSH_GLSL_H
#define NV2A_VSH_GLSL_H

#include <stdint.h>
#include "nv2a_vsh_interp.h"

typedef struct {
    int vulkan;       /* 0 = OpenGL 410 core, 1 = Vulkan GLSL 450 */
    int zero_to_one;  /* 1 = [0,1] clip depth, 0 = [-1,1] GL clip depth */
    int tf_verify;    /* 1 = emit Transform Feedback verification shader */
} Nv2aVshGlslOpts;

/* Emit complete GLSL vertex shader source (caller frees). Returns NULL on
 * allocation failure or unsupported program (e.g. writes c[]). */
char *nv2a_vsh_emit_glsl(const Nv2aVshProgramInfo *prog, uint16_t packed11_mask,
                         const Nv2aVshGlslOpts *opts);

#endif /* NV2A_VSH_GLSL_H */
