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

typedef struct {
    uint64_t frame;
    uint64_t build_drops, staging_drops, instance_drops, deform_build_drops;
    uint32_t instances, pending_builds, deform_pending_builds, alpha_tagged_instances, alpha_snapshots, alpha_trace;
    uint32_t alpha_overflow;
} Nv2aRtFrameStats;

/* Cumulative light counters for a scene-ready sample. `frame_lights` is the
 * in-progress frame and is cleared when that frame is encoded. `light_peak`
 * is the highest frame count seen. `accepted` and `candidates` advance only
 * while RECOMP_RT_LIGHT_DIAG is set. */
typedef struct {
    uint32_t frame_lights;
    uint32_t light_peak;
    uint64_t accepted;
    uint64_t candidates;
    uint64_t rt_frames;
} Nv2aLightProbe;

#ifdef __cplusplus
extern "C" {
#endif
void nv2a_metal_rt_light_probe(Nv2aLightProbe *out);
#ifdef __cplusplus
}
#endif

#ifdef __OBJC__
#import <Metal/Metal.h>

/* Initialize Metal ray tracing pipelines, BLAS cache, and triple-buffered TLAS rings.
 * Returns 1 if hardware ray tracing is available and initialized, 0 otherwise. */
int nv2a_metal_rt_init(id<MTLDevice> device);

/* Record an opaque depth-writing 3D draw's geometry & view transform for the
 * current frame's TLAS. Safe to call on every opaque VSH draw; filters out 2D/UI
 * and non-perspective passes automatically. Returns 1 only for a recorded draw. */
int nv2a_metal_rt_record_draw(id<MTLBuffer> vbo_buf,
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

/* Like record_draw, but positions are already in camera view space. The
 * constants still identify the camera; the TLAS instance uses identity. */
int nv2a_metal_rt_record_view_draw(id<MTLBuffer> vbo_buf, size_t pos_off,
                                  uint32_t stride, uint32_t vertex_count,
                                  id<MTLBuffer> ibo_buf, size_t ibo_off,
                                  uint32_t tri_count, uint32_t phys_addr,
                                  const float *vsh_constants,
                                  uint32_t guest_w, uint32_t guest_h);

/* Diagnostic packed rigid geometry uses the ordinary object-to-view
 * transform, with its own ray mask for same-frame reference comparisons. */
int nv2a_metal_rt_record_packed_draw(id<MTLBuffer> vbo_buf, size_t pos_off,
                                    uint32_t stride, uint32_t vertex_count,
                                    id<MTLBuffer> ibo_buf, size_t ibo_off,
                                    uint32_t tri_count, uint32_t phys_addr,
                                    const float *vsh_constants,
                                    uint32_t guest_w, uint32_t guest_h);

/* Mode-5 diagnostic: tag an alpha-tested draw with its own ray mask. This
 * does not implement texture-aware alpha testing for ray intersections. */
int nv2a_metal_rt_alpha_diag_enabled(void);
/* Experimental: snapshot varying/index data and retain the sampled resources
 * for the most recently recorded alpha instance. No ray shader consumes it yet. */
int nv2a_metal_rt_attach_alpha_material(const void *varyings, uint32_t vertex_count,
                                       id<MTLBuffer> indices, size_t index_offset,
                                       uint32_t triangle_count, id<MTLTexture> texture,
                                       id<MTLSamplerState> sampler, uint32_t alpha_ref);
int nv2a_metal_rt_record_alpha_draw(id<MTLBuffer> vbo_buf, size_t pos_off,
                                   uint32_t stride, uint32_t vertex_count,
                                   id<MTLBuffer> ibo_buf, size_t ibo_off,
                                   uint32_t tri_count, uint32_t phys_addr,
                                   const float *vsh_constants,
                                   uint32_t guest_w, uint32_t guest_h,
                                   int positions_in_view);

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

/* Diagnostic baseline-only shadow mask for the most recently encoded frame;
 * nil unless RECOMP_RT_DIAG_GEOMETRY_AB is enabled and encoding succeeded. */
id<MTLTexture> nv2a_metal_rt_reference_mask(void);

/* Snapshot of the last successfully encoded frame, read on its producer thread. */
void nv2a_metal_rt_get_frame_stats(Nv2aRtFrameStats *out);

/* Discard recorded draws for the current frame without encoding RT work. */
void nv2a_metal_rt_reset_frame(void);

/* Query whether hardware RT shadows are currently active. */
int nv2a_metal_rt_is_supported(void);

#endif /* __OBJC__ */

#endif /* NV2A_METAL_RT_H */
