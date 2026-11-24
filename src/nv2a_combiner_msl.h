/* NV2A register combiner & texture shader -> Metal Shading Language (MSL 3.1)
 * fragment shader translator. */
#ifndef NV2A_COMBINER_MSL_H
#define NV2A_COMBINER_MSL_H

#include <stdint.h>
#include "nv2a_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Emit a complete MSL fragment shader function named `psh_main`.
 * - cp: NULL selects the hardcoded fast-path modes (texture_count 0..5);
 *       non-NULL emits the exact programmable NV2A register combiner + texture shaders.
 * - w_depth: non-zero emits [[depth(any)]] perspective W-depth computation.
 * - early_z: non-zero adds [[early_fragment_tests]] (only when !w_depth && no discard).
 * Caller frees the returned string. */
char *nv2a_psh_emit_msl(const Nv2aCombinerProgram *cp, int w_depth, int early_z);

#ifdef __cplusplus
}
#endif

#endif /* NV2A_COMBINER_MSL_H */
