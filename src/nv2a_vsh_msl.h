/* NV2A Kelvin vertex program -> Metal Shading Language (MSL 3.1) translator.
 *
 * Uses Programmable Vertex Pulling (PVP) so any combination of NV2A vertex
 * attribute formats/strides/immediates runs without MTLVertexDescriptor
 * pipeline state permutations, while sharing the exact same MTLBuffer VBO
 * slices with Metal Ray Tracing BLAS construction. */
#ifndef NV2A_VSH_MSL_H
#define NV2A_VSH_MSL_H

#include <stdint.h>
#include "nv2a_vsh_interp.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Shared MSL header defining VertexOut, VshUniforms, VshAttrDesc, and FlatVertex
 * used by both nv2a_vsh_msl.c and nv2a_combiner_msl.c. */
const char *nv2a_msl_common_header(void);

/* Emit a complete MSL vertex shader function named `vsh_main` for `prog`.
 * Caller frees the returned string. Returns NULL on error or writes_const. */
char *nv2a_vsh_emit_msl(const Nv2aVshProgramInfo *prog);

/* Emit the built-in MSL vertex shader `flat_vsh_main` for pre-transformed
 * Nv2aAccelVertex batches (2D UI, XMV video quads, copyright splash). */
const char *nv2a_flat_vsh_msl_source(void);

#ifdef __cplusplus
}
#endif

#endif /* NV2A_VSH_MSL_H */
