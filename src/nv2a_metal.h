/* Native macOS Metal NV2A backend implementing the nv2a_backend.h interface. */
#ifndef NV2A_METAL_H
#define NV2A_METAL_H

#include <stdint.h>
#include "nv2a_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

int      nv2a_metal_probe(void);
int      nv2a_metal_draw_flat(const Nv2aSurface *surface, const Nv2aAccelVertex *vertices,
                              uint32_t count, const Nv2aAccelTexture *textures,
                              unsigned texture_count, const Nv2aRenderState *state,
                              float *depth, uint32_t depth_stride, uint32_t *passed_pixels);
int      nv2a_metal_draw_vsh(const Nv2aSurface *surface, const Nv2aGpuVshBatch *batch,
                             const Nv2aAccelTexture *textures, unsigned texture_count,
                             const Nv2aRenderState *state,
                             float *depth, uint32_t depth_stride, uint32_t *passed_pixels);
unsigned nv2a_metal_clear(const Nv2aSurface *surface, unsigned flags, uint32_t argb,
                          float depth, unsigned stencil, unsigned left, unsigned bottom,
                          unsigned right, unsigned top, float *zbuf, uint8_t *stencil_buf);
void     nv2a_metal_sync_surfaces(uint32_t address, uint64_t bytes, unsigned attachments);
void     nv2a_metal_guest_write(uint32_t address, uint64_t bytes);
void     nv2a_metal_discard_range(uint32_t address, uint64_t bytes);
uint32_t nv2a_metal_read_visibility(int discard);
int      nv2a_metal_submit_visibility_report(uint32_t guest_va, uint64_t stamp, uint32_t cpu_count);
void     nv2a_metal_poll_visibility(int wait_all);

/* Shader-cache sizes and the ray-traced light counters, for a scene-ready
 * sample. Null outputs are skipped. Safe before the renderer is initialised. */
void efbb_present_probe(uint32_t *vsh, uint32_t *psh, uint32_t *frame_lights,
                        uint32_t *light_peak, uint64_t *light_accepted,
                        uint64_t *light_candidates, uint64_t *rt_frames);

#ifdef __cplusplus
}
#endif

#endif /* NV2A_METAL_H */
