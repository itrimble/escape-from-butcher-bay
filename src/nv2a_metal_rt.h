/* Optional Hybrid Metal Ray-Traced Shadow Pass for Escape from Butcher Bay.
 *
 * Builds a cached BLAS pool (MTLPrimitiveAccelerationStructure) and per-frame
 * view-space TLAS (MTLInstanceAccelerationStructure) from live opaque 3D draws,
 * then dispatches an MSL 3.1 compute shadow-ray pass against the resolved
 * Depth32Float_Stencil8 buffer followed by a 3x3 depth-aware bilateral soften
 * pass. Outputs an R8Unorm visibility mask composited by metal_present.mm
 * prior to MTLFXSpatialScaler.
 *
 * Gracefully degrades to a no-op (returning nil) when !device.supportsRaytracing
 * or when RECOMP_HYBRID_RT=0 / enableHybridRTShadows=0. */
#ifndef NV2A_METAL_RT_H
#define NV2A_METAL_RT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __OBJC__
#import <Metal/Metal.h>

/* Initialize Metal ray tracing pipelines, BLAS cache, and triple-buffered TLAS rings.
 * Returns 1 if hardware ray tracing is available and initialized, 0 otherwise. */
int nv2a_metal_rt_init(id<MTLDevice> device);

/* Record an opaque depth-writing 3D draw's geometry & view transform for the
 * current frame's TLAS. Safe to call on every opaque VSH draw; filters out 2D/UI
 * and non-perspective passes automatically. */
void nv2a_metal_rt_record_draw(id<MTLBuffer> vbo_buf,
                               size_t pos_off,
                               uint32_t stride,
                               uint32_t vertex_count,
                               id<MTLBuffer> ibo_buf,
                               size_t ibo_off,
                               uint32_t tri_count,
                               uint32_t phys_addr,
                               const float *vsh_constants,
                               uint32_t guest_w,
                               uint32_t guest_h);

/* Record an active Starbreeze 3D dynamic point/spot light from a per-light
 * lighting or shadow-volume Kelvin VSH pass (`light_const_reg` holds object-
 * space light position transformed through Object-to-View c[4..6]). */
void nv2a_metal_rt_record_light(const float *vsh_constants,
                                int light_const_reg,
                                uint32_t guest_w,
                                uint32_t guest_h);

/* Diagnostic only: count light-pass candidates and recognized shaders. */
void nv2a_metal_rt_note_light_draw(int recognized);

/* Encode any pending BLAS builds, the per-frame TLAS build, the MSL compute
 * ray-traced shadow pass, and the depth-aware bilateral soften pass into `cmd`.
 * Returns an R8Unorm shadow visibility texture (1.0 = lit, 0.0 = occluded) from
 * a triple-buffered ring, or nil if RT is inactive or the frame has no 3D scene. */
id<MTLTexture> nv2a_metal_rt_encode_shadows(id<MTLCommandBuffer> cmd,
                                            id<MTLTexture> resolved_depth,
                                            uint32_t host_w,
                                            uint32_t host_h);

/* Discard recorded draws for the current frame without encoding RT work. */
void nv2a_metal_rt_reset_frame(void);

/* Query whether hardware RT shadows are currently active. */
int nv2a_metal_rt_is_supported(void);

#endif /* __OBJC__ */

#endif /* NV2A_METAL_RT_H */
