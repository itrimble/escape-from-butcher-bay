/* Optional Hybrid Metal Ray-Traced Shadow Pass (Stage 4).
 *
 * Uses Starbreeze's exact per-draw Kelvin vertex shader transform layout:
 *   c[4..6] = 3x4 Object-to-View matrix (puts all scene geometry into a
 *             single camera view space with the eye at (0,0,0) looking +Z)
 *   c[0..3] = Model-View-Projection (c[0] = fx*c[4], c[1] = fy*c[5], c[3] = c[6])
 *   c[190]  = viewport scale (sx, sy, sz, w_scale)
 *   c[191]  = viewport offset (ox, oy, oz, 0)
 *
 * Pipeline (encoded asynchronously on the shared scene MTLCommandBuffer):
 *   1. Cached BLAS pool (256 LRU slots keyed by guest phys_addr, tri_count,
 *      vertex_count, and fingerprints of all positions and triangle indices).
 *      Cache misses copy compact
 *      float3 positions + uint16 indices into a 3-slot shared staging buffer
 *      and build up to 32 new BLASes/frame on GPU without blocking.
 *   2. Per-frame TLAS (MTLInstanceAccelerationStructure, PreferFastBuild)
 *      populated directly with each instance's 4x3 Object-to-View transform.
 *   3. Half-resolution MSL 3.1 compute shadow-ray pass using
 *      metal::raytracing::intersector<triangle_data, instancing> with
 *      accept_any_intersection(true):
 *        - Reconstructs exact view-space position P_view from Depth32Float_Stencil8
 *        - Reconstructs edge-preserving view-space normal N_view via min-diff
 *          depth derivatives (zero silhouette edge halos)
 *        - Offsets ray origin along N_view with distance-scaled bias to
 *          eliminate self-intersection shadow acne
 *        - Traces a world-locked medium-range key-light ray with smooth
 *          distance falloff so indoor ceilings do not darken rooms while
 *          guards, crates, barrels, columns, and railings cast crisp shadows
 *   4. 3x3 depth-aware bilateral soften compute pass -> triple-buffered
 *      R8Unorm visibility mask composited by metal_present.mm before MetalFX. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nv2a_metal_rt.h"
#include "nv2a_render_config.h"

static NSString *const kRtShadowShaderSource = @R"(
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;

struct RtParams {
    uint2  mask_size;
    uint2  depth_size;
    float2 guest_size;
    float2 proj_scale;     /* (fx * c[190].x, fy * c[190].y) */
    float2 proj_offset;    /* (c[191].x, c[191].y) */
    float  w_to_view_z;    /* 16777215.0 / c[190].w */
    float  max_ray_dist;
    float4 light_dir_meta; /* xyz = fallback key light dir, w = active local light count */
    float4 lights_view[4]; /* xyz = view-space position, w = effective range */
};

static inline float3 reconstruct_view_pos(uint2 dpix, float d, constant RtParams &u) {
    float2 gp = (float2(dpix) + 0.5f) / float2(u.depth_size) * u.guest_size;
    float vz = d * u.w_to_view_z;
    float vx = ((gp.x - u.proj_offset.x) / u.proj_scale.x) * vz;
    float vy = ((gp.y - u.proj_offset.y) / u.proj_scale.y) * vz;
    return float3(vx, vy, vz);
}

static inline float read_depth_clamped(depth2d<float, access::read> depth_tex,
                                       int2 p, uint2 dim) {
    int2 c = clamp(p, int2(0), int2(int(dim.x) - 1, int(dim.y) - 1));
    return depth_tex.read(uint2(c));
}

kernel void rt_shadow_trace_cs(
    uint2 gid [[thread_position_in_grid]],
    constant RtParams &u [[buffer(0)]],
    instance_acceleration_structure tlas [[buffer(1)]],
    depth2d<float, access::read> depth_tex [[texture(0)]],
    texture2d<float, access::write> raw_mask [[texture(1)]])
{
    if (gid.x >= u.mask_size.x || gid.y >= u.mask_size.y)
        return;

    /* Map half-res mask pixel center to full-res resolved depth texel. */
    uint2 dpix = min(uint2((float2(gid) + 0.5f) / float2(u.mask_size) * float2(u.depth_size)),
                     u.depth_size - 1u);
    float d_c = depth_tex.read(dpix);

    /* Skip cleared far/skybox pixels and invalid/near-zero depth. */
    if (d_c <= 0.00002f || d_c >= 0.992f || isnan(d_c)) {
        raw_mask.write(float4(1.0f), gid);
        return;
    }

    float3 P = reconstruct_view_pos(dpix, d_c, u);
    if (P.z <= 2.0f || P.z > 12000.0f) {
        raw_mask.write(float4(1.0f), gid);
        return;
    }

    /* Reconstruct view-space normal using minimum-depth-difference neighbors so
     * foreground silhouettes never bleed across depth discontinuities. */
    int2 ip = int2(dpix);
    float d_r = read_depth_clamped(depth_tex, ip + int2( 2,  0), u.depth_size);
    float d_l = read_depth_clamped(depth_tex, ip + int2(-2,  0), u.depth_size);
    float d_d = read_depth_clamped(depth_tex, ip + int2( 0,  2), u.depth_size);
    float d_u = read_depth_clamped(depth_tex, ip + int2( 0, -2), u.depth_size);

    float3 dpdx = (fabs(d_r - d_c) <= fabs(d_l - d_c))
                  ? (reconstruct_view_pos(uint2(clamp(ip + int2(2, 0), int2(0), int2(u.depth_size) - 1)), d_r, u) - P)
                  : (P - reconstruct_view_pos(uint2(clamp(ip + int2(-2, 0), int2(0), int2(u.depth_size) - 1)), d_l, u));
    float3 dpdy = (fabs(d_d - d_c) <= fabs(d_u - d_c))
                  ? (reconstruct_view_pos(uint2(clamp(ip + int2(0, 2), int2(0), int2(u.depth_size) - 1)), d_d, u) - P)
                  : (P - reconstruct_view_pos(uint2(clamp(ip + int2(0, -2), int2(0), int2(u.depth_size) - 1)), d_u, u));

    /* Screen X = +X_view, screen Y = +Y_view (down), +Z_view = forward:
     * cross(dpdy, dpdx) faces toward camera (-Z_view). Flip to face eye if needed. */
    float3 N = cross(dpdy, dpdx);
    float nlen = length(N);
    if (nlen < 1e-5f) {
        raw_mask.write(float4(1.0f), gid);
        return;
    }
    N /= nlen;
    if (dot(N, -P) < 0.0f)
        N = -N;

    /* Select strongest front-facing dynamic scene light in view space, falling
     * back seamlessly to the world-locked directional key light when no local
     * point/spot light illuminates this surface. Still 1 ray per half-res pixel! */
    float3 ray_dir = u.light_dir_meta.xyz;
    float ray_max_t = u.max_ray_dist;
    float ndotl = dot(N, ray_dir);
    float best_score = 0.0f;
    uint lcount = uint(u.light_dir_meta.w + 0.5f);
    for (uint li = 0u; li < lcount && li < 4u; li++) {
        float3 to_l = u.lights_view[li].xyz - P;
        float dist = length(to_l);
        float max_r = u.lights_view[li].w;
        if (dist > 6.0f && dist < max_r) {
            float3 ldir = to_l / dist;
            float l_ndotl = dot(N, ldir);
            if (l_ndotl > 0.10f) {
                float atten = 1.0f - (dist / max_r);
                float score = l_ndotl * atten * atten;
                if (score > best_score) {
                    best_score = score;
                    ray_dir = ldir;
                    ndotl = l_ndotl;
                    ray_max_t = min(dist - 4.0f, u.max_ray_dist);
                }
            }
        }
    }

    /* Surfaces already facing away from the active light are darkened by bump/cube
     * lighting; leave visibility=1 to avoid crushing backfaces or stencil shadows. */
    if (ndotl <= 0.08f || ray_max_t <= 4.0f) {
        raw_mask.write(float4(1.0f), gid);
        return;
    }

    /* Distance-scaled normal & view bias eliminates self-intersection shadow acne. */
    float normal_bias = max(2.0f, P.z * 0.0055f);
    float min_t = max(1.0f, P.z * 0.0020f);
    if (ray_max_t <= min_t + 1.0f) {
        raw_mask.write(float4(1.0f), gid);
        return;
    }
    float3 view_dir = normalize(-P);

    ray r;
    r.origin = P + N * normal_bias + view_dir * (normal_bias * 0.35f);
    r.direction = ray_dir;
    r.min_distance = min_t;
    r.max_distance = ray_max_t;

    intersector<triangle_data, instancing> inter;
    inter.assume_geometry_type(geometry_type::triangle);
    inter.force_opacity(forced_opacity::opaque);
    inter.accept_any_intersection(true);

    auto res = inter.intersect(r, tlas, 0xFFu);
    float vis = 1.0f;
    if (res.type != intersection_type::none) {
        /* Smooth distance attenuation prevents hard cutoffs on tall ceilings
         * while preserving crisp medium-range contact & architectural shadows. */
        float dist_fade = smoothstep(ray_max_t, ray_max_t * 0.55f, res.distance);
        float angle_fade = smoothstep(0.08f, 0.28f, ndotl);
        vis = 1.0f - dist_fade * angle_fade;
    }
    raw_mask.write(float4(vis), gid);
}

/* 3x3 depth-aware bilateral filter softens single-ray aliasing without bleeding
 * shadows across geometry edges. */
constant float kBilateralSpatial[3] = {0.25f, 0.5f, 0.25f};

kernel void rt_shadow_bilateral_cs(
    uint2 gid [[thread_position_in_grid]],
    constant RtParams &u [[buffer(0)]],
    depth2d<float, access::read> depth_tex [[texture(0)]],
    texture2d<float, access::read> raw_mask [[texture(1)]],
    texture2d<float, access::write> out_mask [[texture(2)]])
{
    if (gid.x >= u.mask_size.x || gid.y >= u.mask_size.y)
        return;

    uint2 dpix_c = min(uint2((float2(gid) + 0.5f) / float2(u.mask_size) * float2(u.depth_size)),
                       u.depth_size - 1u);
    float d_c = depth_tex.read(dpix_c);
    if (d_c <= 0.00002f || d_c >= 0.992f || isnan(d_c)) {
        out_mask.write(float4(1.0f), gid);
        return;
    }

    float z_c = d_c * u.w_to_view_z;
    float z_thresh = max(12.0f, z_c * 0.035f);
    float inv_2sig2 = 1.0f / (2.0f * z_thresh * z_thresh);

    float sum = 0.0f;
    float wsum = 0.0f;

    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            int2 np = clamp(int2(gid) + int2(dx, dy), int2(0), int2(u.mask_size) - 1);
            uint2 ndp = min(uint2((float2(np) + 0.5f) / float2(u.mask_size) * float2(u.depth_size)),
                            u.depth_size - 1u);
            float dz = depth_tex.read(ndp) * u.w_to_view_z - z_c;
            float w = kBilateralSpatial[dx + 1] * kBilateralSpatial[dy + 1] * exp(-(dz * dz) * inv_2sig2);
            sum += raw_mask.read(uint2(np)).r * w;
            wsum += w;
        }
    }

    float vis = (wsum > 1e-5f) ? (sum / wsum) : 1.0f;
    out_mask.write(float4(clamp(vis, 0.0f, 1.0f)), gid);
}
)";

enum {
    RT_RING_SLOTS       = 3,
    RT_BLAS_CACHE_SLOTS = 256,
    RT_MAX_INSTANCES    = 256,
    RT_MAX_NEW_BLAS_PER_FRAME = 32,
    RT_MAX_SCENE_LIGHTS = 16,
    RT_STAGING_BYTES    = 16 << 20, /* 16 MB per ring slot for cache-miss BLAS vertex/index staging */
};

struct RtParamsHost {
    uint32_t mask_size[2];
    uint32_t depth_size[2];
    float    guest_size[2];
    float    proj_scale[2];
    float    proj_offset[2];
    float    w_to_view_z;
    float    max_ray_dist;
    float    light_dir_meta[4]; /* xyz = fallback dir, w = (float)light_count */
    float    lights_view[4][4];
};
static_assert(sizeof(RtParamsHost) == 128, "RtParamsHost size mismatch");

struct RecordedLight {
    simd_float3 pos_view;
    uint32_t    hits;
};

struct BlasEntry {
    int        valid;
    uint32_t   phys_addr;
    uint32_t   tri_count;
    uint32_t   vertex_count;
    uint32_t   stride;
    uint64_t   pos_hash;
    uint64_t   index_hash;
    uint64_t   last_used;
    id<MTLAccelerationStructure> blas;
};

struct PendingBlasBuild {
    unsigned blas_slot;
    size_t   v_off;
    size_t   i_off;
    uint32_t vertex_count;
    uint32_t tri_count;
};

struct RecordedInstance {
    unsigned blas_slot;
    MTLPackedFloat4x3 xform;
};

static id<MTLDevice> s_rt_device = nil;
static int s_rt_supported = 0;
static id<MTLComputePipelineState> s_trace_pso = nil;
static id<MTLComputePipelineState> s_bilateral_pso = nil;

static BlasEntry s_blas_cache[RT_BLAS_CACHE_SLOTS];
static uint64_t  s_blas_clock = 0;

/* Per-frame recorded instances, dynamic lights & pending BLAS builds */
static RecordedInstance s_frame_insts[RT_MAX_INSTANCES];
static unsigned s_frame_inst_count = 0;
static RecordedLight s_frame_lights[RT_MAX_SCENE_LIGHTS];
static unsigned s_frame_light_count = 0;
static PendingBlasBuild s_pending_builds[RT_MAX_NEW_BLAS_PER_FRAME];
static unsigned s_pending_build_count = 0;

/* Camera / projection calibration extracted from the largest valid 3D draw */
static int      s_has_camera = 0;
static uint32_t s_cam_best_tris = 0;
static float    s_cam_guest_w = 640.0f, s_cam_guest_h = 480.0f;
static float    s_cam_proj_scale_x = 240.0f, s_cam_proj_scale_y = 320.0f;
static float    s_cam_proj_off_x = 320.0f, s_cam_proj_off_y = 240.0f;
static float    s_cam_w_to_view_z = 176800.0f;
static simd_float3 s_cam_world_rot_row0 = {1.0f, 0.0f, 0.0f};
static simd_float3 s_cam_world_rot_row1 = {0.0f, 1.0f, 0.0f};
static simd_float3 s_cam_world_rot_row2 = {0.0f, 0.0f, 1.0f};

/* Triple-buffered GPU resources (zero CPU/GPU stalls across frames) */
static unsigned s_ring_idx = 0;
static id<MTLBuffer> s_staging_buf[RT_RING_SLOTS];
static size_t        s_staging_used = 0;
static id<MTLBuffer> s_inst_desc_buf[RT_RING_SLOTS];
static id<MTLAccelerationStructure> s_tlas_ring[RT_RING_SLOTS];
static size_t        s_tlas_cap[RT_RING_SLOTS];
static id<MTLBuffer> s_scratch_buf[RT_RING_SLOTS];
static size_t        s_scratch_cap[RT_RING_SLOTS];
static id<MTLTexture> s_raw_mask_ring[RT_RING_SLOTS];
static id<MTLTexture> s_out_mask_ring[RT_RING_SLOTS];
static id<MTLCommandBuffer> s_ring_cmd[RT_RING_SLOTS];
static NSArray<id<MTLAccelerationStructure>> *s_ring_retained_blas[RT_RING_SLOTS];
static int s_ring_ready = 0;

/* Diagnostic counters */
static uint64_t s_rt_frames = 0;
static uint64_t s_rt_blas_hits = 0;
static uint64_t s_rt_blas_builds = 0;
static uint64_t s_light_candidates, s_light_recognized, s_light_attempts;
static uint64_t s_light_bad_input, s_light_bad_viewport, s_light_bad_constant;
static uint64_t s_light_bad_matrix, s_light_bad_position, s_light_accepted, s_light_full;

static int light_diag_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = getenv("RECOMP_RT_LIGHT_DIAG") != NULL;
    return enabled;
}

void nv2a_metal_rt_note_light_draw(int recognized)
{
    if (light_diag_enabled()) {
        s_light_candidates++;
        if (recognized)
            s_light_recognized++;
    }
}

static inline uint64_t pos_fingerprint(const uint8_t *base, uint32_t stride, uint32_t vcount)
{
    uint64_t h = 0x9E3779B97F4A7C15ull ^ ((uint64_t)vcount << 32) ^ stride;
    for (uint32_t i = 0; i < vcount; i++) {
        uint32_t w0 = 0, w1 = 0, w2 = 0;
        const uint8_t *p = base + (size_t)i * stride;
        memcpy(&w0, p + 0, 4);
        memcpy(&w1, p + 4, 4);
        memcpy(&w2, p + 8, 4);
        h = (h ^ ((uint64_t)w0 | ((uint64_t)w1 << 32))) * 0xBF58476D1CE4E5B9ull;
        h = (h ^ (uint64_t)w2) * 0x94D049BB133111EBull;
    }
    return h ^ (h >> 31);
}

static inline uint64_t index_fingerprint(const uint8_t *base, size_t bytes)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < bytes; i++)
        h = (h ^ base[i]) * 0x100000001B3ull;
    return h;
}

int nv2a_metal_rt_init(id<MTLDevice> device)
{
    @autoreleasepool {
        if (!device || !device.supportsRaytracing) {
            fprintf(stderr, "[NV2A METAL RT] hardware ray tracing unsupported on device; using raster/stencil shadows\n");
            s_rt_supported = 0;
            return 0;
        }

        s_rt_device = device;
        MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
        opts.languageVersion = MTLLanguageVersion3_1;
        opts.mathMode = MTLMathModeFast;
        NSError *err = nil;
        id<MTLLibrary> lib = [device newLibraryWithSource:kRtShadowShaderSource options:opts error:&err];
        if (!lib) {
            fprintf(stderr, "[NV2A METAL RT] MSL compile error: %s\n",
                    err ? err.localizedDescription.UTF8String : "unknown");
            s_rt_supported = 0;
            return 0;
        }

        id<MTLFunction> f_trace = [lib newFunctionWithName:@"rt_shadow_trace_cs"];
        id<MTLFunction> f_bilat = [lib newFunctionWithName:@"rt_shadow_bilateral_cs"];
        s_trace_pso = [device newComputePipelineStateWithFunction:f_trace error:&err];
        if (!s_trace_pso) {
            fprintf(stderr, "[NV2A METAL RT] trace PSO error: %s\n",
                    err ? err.localizedDescription.UTF8String : "unknown");
            s_rt_supported = 0;
            return 0;
        }
        s_bilateral_pso = [device newComputePipelineStateWithFunction:f_bilat error:&err];
        if (!s_bilateral_pso) {
            fprintf(stderr, "[NV2A METAL RT] bilateral PSO error: %s\n",
                    err ? err.localizedDescription.UTF8String : "unknown");
            s_rt_supported = 0;
            return 0;
        }

        for (unsigned i = 0; i < RT_RING_SLOTS; i++) {
            s_staging_buf[i] = [device newBufferWithLength:RT_STAGING_BYTES
                                                   options:MTLResourceStorageModeShared];
            s_inst_desc_buf[i] = [device newBufferWithLength:RT_MAX_INSTANCES * sizeof(MTLAccelerationStructureInstanceDescriptor)
                                                     options:MTLResourceStorageModeShared];
            if (!s_staging_buf[i] || !s_inst_desc_buf[i]) {
                s_rt_supported = 0;
                return 0;
            }
        }

        s_rt_supported = 1;
        fprintf(stderr, "[NV2A METAL RT] Hybrid Metal Ray-Traced Shadow Pass ready "
                        "(BLAS cache=%u, max instances=%u, half-res + 3x3 bilateral)\n",
                RT_BLAS_CACHE_SLOTS, RT_MAX_INSTANCES);
        return 1;
    }
}

int nv2a_metal_rt_is_supported(void)
{
    return s_rt_supported;
}

void nv2a_metal_rt_reset_frame(void)
{
    s_frame_inst_count = 0;
    s_frame_light_count = 0;
    s_pending_build_count = 0;
    s_has_camera = 0;
    s_cam_best_tris = 0;
    s_staging_used = 0;
    s_ring_ready = 0;
}

void nv2a_metal_rt_record_light(const float *c, int light_const_reg,
                                uint32_t guest_w, uint32_t guest_h)
{
    int diag = light_diag_enabled();
    if (diag) s_light_attempts++;
    if (!s_rt_supported || !c || light_const_reg < 7 || light_const_reg >= 188) {
        if (diag) s_light_bad_input++;
        return;
    }

    const float *c4 = c + 4 * 4;
    const float *c5 = c + 5 * 4;
    const float *c6 = c + 6 * 4;
    const float *c190 = c + 190 * 4;
    const float *c191 = c + 191 * 4;
    const float *lc = c + light_const_reg * 4;

    if (fabsf(c191[0] - (float)guest_w * 0.5f) > 24.0f ||
        fabsf(c191[1] - (float)guest_h * 0.5f) > 24.0f ||
        fabsf(c190[3]) < 1.0f || !isfinite(c190[3])) {
        if (diag) s_light_bad_viewport++;
        return;
    }
    if (!isfinite(lc[0]) || !isfinite(lc[1]) || !isfinite(lc[2])) {
        if (diag) s_light_bad_constant++;
        return;
    }

    float len4_sq = c4[0]*c4[0] + c4[1]*c4[1] + c4[2]*c4[2];
    float len5_sq = c5[0]*c5[0] + c5[1]*c5[1] + c5[2]*c5[2];
    float len6_sq = c6[0]*c6[0] + c6[1]*c6[1] + c6[2]*c6[2];
    if (len4_sq < 1e-4f || len5_sq < 1e-4f || len6_sq < 1e-4f ||
        len4_sq > 1e4f || len5_sq > 1e4f || len6_sq > 1e4f) {
        if (diag) s_light_bad_matrix++;
        return;
    }

    /* Transform object-space light position through Starbreeze's Object-to-View c[4..6]. */
    simd_float3 lv = simd_make_float3(
        c4[0]*lc[0] + c4[1]*lc[1] + c4[2]*lc[2] + c4[3],
        c5[0]*lc[0] + c5[1]*lc[1] + c5[2]*lc[2] + c5[3],
        c6[0]*lc[0] + c6[1]*lc[1] + c6[2]*lc[2] + c6[3]);
    float d = simd_length(lv);
    if (!isfinite(d) || d < 8.0f || d > 2400.0f || lv.z < -350.0f) {
        if (diag) s_light_bad_position++;
        return;
    }

    /* Cluster nearby light samples so dominant scene lights rise to the top. */
    for (unsigned i = 0; i < s_frame_light_count; i++) {
        if (simd_distance(s_frame_lights[i].pos_view, lv) < 28.0f) {
            s_frame_lights[i].hits++;
            if (diag) s_light_accepted++;
            return;
        }
    }
    if (s_frame_light_count < RT_MAX_SCENE_LIGHTS) {
        s_frame_lights[s_frame_light_count].pos_view = lv;
        s_frame_lights[s_frame_light_count].hits = 1;
        s_frame_light_count++;
        if (diag) s_light_accepted++;
    } else if (diag) {
        s_light_full++;
    }
}

static void ensure_ring_slot_free(void)
{
    if (s_ring_ready)
        return;
    id<MTLCommandBuffer> prev = s_ring_cmd[s_ring_idx];
    if (prev && prev.status >= MTLCommandBufferStatusCommitted &&
        prev.status < MTLCommandBufferStatusCompleted) {
        [prev waitUntilCompleted];
    }
    s_ring_cmd[s_ring_idx] = nil;
    s_ring_retained_blas[s_ring_idx] = nil;
    s_ring_ready = 1;
}

void nv2a_metal_rt_record_draw(id<MTLBuffer> vbo_buf,
                               size_t pos_off,
                               uint32_t stride,
                               uint32_t vertex_count,
                               id<MTLBuffer> ibo_buf,
                               size_t ibo_off,
                               uint32_t tri_count,
                               uint32_t phys_addr,
                               const float *c,
                               uint32_t guest_w,
                               uint32_t guest_h)
{
    if (!s_rt_supported || !c || !vbo_buf || !ibo_buf)
        return;
    if (tri_count < 8u || vertex_count < 3u || stride < 12u || s_frame_inst_count >= RT_MAX_INSTANCES)
        return;

    /* Validate Starbreeze Kelvin Object-to-View (c[4..6]) and MVP (c[0..3]) + viewport (c[190..191]). */
    const float *c0 = c + 0 * 4;
    const float *c1 = c + 1 * 4;
    const float *c3 = c + 3 * 4;
    const float *c4 = c + 4 * 4;
    const float *c5 = c + 5 * 4;
    const float *c6 = c + 6 * 4;
    const float *c190 = c + 190 * 4;
    const float *c191 = c + 191 * 4;

    /* Must match full-scene 3D viewport center and valid W-depth scale. */
    if (fabsf(c191[0] - (float)guest_w * 0.5f) > 24.0f ||
        fabsf(c191[1] - (float)guest_h * 0.5f) > 24.0f ||
        fabsf(c190[3]) < 1.0f || !isfinite(c190[3]))
        return;

    /* Verify c[3] == c[6] (perspective w = view_z) and non-degenerate orthogonal rows in c[4..6]. */
    float len4_sq = c4[0]*c4[0] + c4[1]*c4[1] + c4[2]*c4[2];
    float len5_sq = c5[0]*c5[0] + c5[1]*c5[1] + c5[2]*c5[2];
    float len6_sq = c6[0]*c6[0] + c6[1]*c6[1] + c6[2]*c6[2];
    if (len4_sq < 1e-4f || len5_sq < 1e-4f || len6_sq < 1e-4f ||
        len4_sq > 1e4f || len5_sq > 1e4f || len6_sq > 1e4f)
        return;

    float d36 = fabsf(c3[0] - c6[0]) + fabsf(c3[1] - c6[1]) + fabsf(c3[2] - c6[2]);
    if (d36 > 0.08f * sqrtf(len6_sq))
        return;

    /* Extract focal scale fx, fy from c[0] = fx*c[4] and c[1] = fy*c[5]. */
    float fx = (c0[0]*c4[0] + c0[1]*c4[1] + c0[2]*c4[2]) / len4_sq;
    float fy = (c1[0]*c5[0] + c1[1]*c5[1] + c1[2]*c5[2]) / len5_sq;
    if (!isfinite(fx) || !isfinite(fy) || fabsf(fx) < 40.0f || fabsf(fy) < 40.0f)
        return;

    /* Verify c[0] is colinear with c[4] (rejects skewed/UI matrices). */
    float err_x = fabsf(c0[0] - fx*c4[0]) + fabsf(c0[1] - fx*c4[1]) + fabsf(c0[2] - fx*c4[2]);
    float err_y = fabsf(c1[0] - fy*c5[0]) + fabsf(c1[1] - fy*c5[1]) + fabsf(c1[2] - fy*c5[2]);
    if (err_x > 2.5f * fabsf(fx) * 0.02f + 0.5f || err_y > 2.5f * fabsf(fy) * 0.02f + 0.5f)
        return;

    /* Update per-frame camera calibration from the largest rigid world mesh (unit rotation rows). */
    int is_rigid = (fabsf(len4_sq - 1.0f) < 0.06f &&
                    fabsf(len5_sq - 1.0f) < 0.06f &&
                    fabsf(len6_sq - 1.0f) < 0.06f);
    if (!s_has_camera || (is_rigid && tri_count > s_cam_best_tris)) {
        s_has_camera = 1;
        if (is_rigid) {
            s_cam_best_tris = tri_count;
            s_cam_world_rot_row0 = simd_make_float3(c4[0], c4[1], c4[2]);
            s_cam_world_rot_row1 = simd_make_float3(c5[0], c5[1], c5[2]);
            s_cam_world_rot_row2 = simd_make_float3(c6[0], c6[1], c6[2]);
        }
        s_cam_guest_w = (float)guest_w;
        s_cam_guest_h = (float)guest_h;
        s_cam_proj_scale_x = fx * c190[0];
        s_cam_proj_scale_y = fy * c190[1];
        s_cam_proj_off_x = c191[0];
        s_cam_proj_off_y = c191[1];
        s_cam_w_to_view_z = 16777215.0f / c190[3];
    }

    const uint8_t *vsrc = (const uint8_t *)vbo_buf.contents + pos_off;
    const uint8_t *isrc = (const uint8_t *)ibo_buf.contents + ibo_off;
    size_t index_bytes = (size_t)tri_count * 3u * sizeof(uint16_t);
    uint64_t phash = pos_fingerprint(vsrc, stride, vertex_count);
    uint64_t ihash = index_fingerprint(isrc, index_bytes);

    /* Look up BLAS in LRU cache. */
    int slot = -1;
    int oldest = 0;
    for (unsigned i = 0; i < RT_BLAS_CACHE_SLOTS; i++) {
        BlasEntry *e = &s_blas_cache[i];
        if (e->valid && e->phys_addr == phys_addr && e->tri_count == tri_count &&
            e->vertex_count == vertex_count && e->stride == stride && e->pos_hash == phash &&
            e->index_hash == ihash) {
            e->last_used = ++s_blas_clock;
            slot = (int)i;
            s_rt_blas_hits++;
            break;
        }
        if (!e->valid && slot < 0)
            slot = (int)i;
        if (s_blas_cache[i].last_used < s_blas_cache[oldest].last_used)
            oldest = (int)i;
    }

    int need_build = 0;
    if (slot < 0) {
        slot = oldest;
        need_build = 1;
    } else if (!s_blas_cache[slot].valid || !s_blas_cache[slot].blas) {
        need_build = 1;
    }

    if (need_build) {
        if (s_pending_build_count >= RT_MAX_NEW_BLAS_PER_FRAME)
            return;
        ensure_ring_slot_free();

        size_t v_bytes = (size_t)vertex_count * 12u;
        size_t i_bytes = (size_t)tri_count * 3u * sizeof(uint16_t);
        size_t v_off = (s_staging_used + 15u) & ~(size_t)15u;
        size_t i_off = (v_off + v_bytes + 15u) & ~(size_t)15u;
        if (i_off + i_bytes > RT_STAGING_BYTES)
            return;

        uint8_t *dst_base = (uint8_t *)s_staging_buf[s_ring_idx].contents;
        /* Pack tightly as float3 (stride 12) for fastest BLAS build & traversal. */
        uint8_t *vdst = dst_base + v_off;
        for (uint32_t v = 0; v < vertex_count; v++)
            memcpy(vdst + (size_t)v * 12u, vsrc + (size_t)v * stride, 12u);
        memcpy(dst_base + i_off, isrc, i_bytes);
        s_staging_used = i_off + i_bytes;

        BlasEntry *e = &s_blas_cache[slot];
        e->valid = 1;
        e->phys_addr = phys_addr;
        e->tri_count = tri_count;
        e->vertex_count = vertex_count;
        e->stride = stride;
        e->pos_hash = phash;
        e->index_hash = ihash;
        e->last_used = ++s_blas_clock;
        e->blas = nil;

        PendingBlasBuild *pb = &s_pending_builds[s_pending_build_count++];
        pb->blas_slot = (unsigned)slot;
        pb->v_off = v_off;
        pb->i_off = i_off;
        pb->vertex_count = vertex_count;
        pb->tri_count = tri_count;
    }

    /* Record TLAS instance with Object-to-View transform c[4..6] in MTLPackedFloat4x3 columns. */
    RecordedInstance *ri = &s_frame_insts[s_frame_inst_count++];
    ri->blas_slot = (unsigned)slot;
    ri->xform.columns[0] = MTLPackedFloat3Make(c4[0], c5[0], c6[0]);
    ri->xform.columns[1] = MTLPackedFloat3Make(c4[1], c5[1], c6[1]);
    ri->xform.columns[2] = MTLPackedFloat3Make(c4[2], c5[2], c6[2]);
    ri->xform.columns[3] = MTLPackedFloat3Make(c4[3], c5[3], c6[3]);
}

static void ensure_scratch(unsigned ridx, size_t need_bytes)
{
    if (need_bytes < 65536u)
        need_bytes = 65536u;
    if (s_scratch_buf[ridx] && s_scratch_cap[ridx] >= need_bytes)
        return;
    size_t alloc_sz = need_bytes + (need_bytes >> 2);
    s_scratch_buf[ridx] = [s_rt_device newBufferWithLength:alloc_sz
                                                   options:MTLResourceStorageModePrivate];
    s_scratch_cap[ridx] = alloc_sz;
}

static void ensure_mask_textures(unsigned ridx, uint32_t mw, uint32_t mh)
{
    if (s_raw_mask_ring[ridx] && s_raw_mask_ring[ridx].width == mw && s_raw_mask_ring[ridx].height == mh)
        return;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                  width:mw
                                                                                 height:mh
                                                                              mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    td.storageMode = MTLStorageModePrivate;
    s_raw_mask_ring[ridx] = [s_rt_device newTextureWithDescriptor:td];
    s_out_mask_ring[ridx] = [s_rt_device newTextureWithDescriptor:td];
}

id<MTLTexture> nv2a_metal_rt_encode_shadows(id<MTLCommandBuffer> cmd,
                                            id<MTLTexture> resolved_depth,
                                            uint32_t host_w,
                                            uint32_t host_h)
{
    @autoreleasepool {
        if (!s_rt_supported || !cmd || !resolved_depth || !s_has_camera || s_frame_inst_count == 0) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }

        unsigned ridx = s_ring_idx;
        ensure_ring_slot_free();
        id<MTLBuffer> stage = s_staging_buf[ridx];

        /* Step 1: Allocate & encode any cache-miss BLAS builds for this frame. */
        size_t max_scratch = 0;
        NSMutableArray<MTLPrimitiveAccelerationStructureDescriptor *> *blas_descs = nil;
        if (s_pending_build_count > 0) {
            blas_descs = [NSMutableArray arrayWithCapacity:s_pending_build_count];
            for (unsigned i = 0; i < s_pending_build_count; i++) {
                const PendingBlasBuild *pb = &s_pending_builds[i];
                MTLAccelerationStructureTriangleGeometryDescriptor *geo =
                    [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
                geo.vertexBuffer = stage;
                geo.vertexBufferOffset = pb->v_off;
                geo.vertexFormat = MTLAttributeFormatFloat3;
                geo.vertexStride = 12;
                geo.indexBuffer = stage;
                geo.indexBufferOffset = pb->i_off;
                geo.indexType = MTLIndexTypeUInt16;
                geo.triangleCount = pb->tri_count;
                geo.opaque = YES;

                MTLPrimitiveAccelerationStructureDescriptor *desc =
                    [MTLPrimitiveAccelerationStructureDescriptor descriptor];
                desc.geometryDescriptors = @[geo];
                desc.usage = MTLAccelerationStructureUsagePreferFastBuild;

                MTLAccelerationStructureSizes sizes =
                    [s_rt_device accelerationStructureSizesWithDescriptor:desc];
                if (sizes.buildScratchBufferSize > max_scratch)
                    max_scratch = sizes.buildScratchBufferSize;
                s_blas_cache[pb->blas_slot].blas =
                    [s_rt_device newAccelerationStructureWithSize:sizes.accelerationStructureSize];
                [blas_descs addObject:desc];
            }
        }

        /* Collect unique BLAS objects referenced by this frame's instances. */
        NSMutableArray<id<MTLAccelerationStructure>> *inst_blas_list =
            [NSMutableArray arrayWithCapacity:s_frame_inst_count];
        int slot_to_list_idx[RT_BLAS_CACHE_SLOTS];
        for (unsigned i = 0; i < RT_BLAS_CACHE_SLOTS; i++)
            slot_to_list_idx[i] = -1;

        MTLAccelerationStructureInstanceDescriptor *idesc =
            (MTLAccelerationStructureInstanceDescriptor *)s_inst_desc_buf[ridx].contents;
        unsigned valid_insts = 0;
        for (unsigned i = 0; i < s_frame_inst_count; i++) {
            unsigned bs = s_frame_insts[i].blas_slot;
            id<MTLAccelerationStructure> blas = s_blas_cache[bs].blas;
            if (!blas)
                continue;
            int list_idx = slot_to_list_idx[bs];
            if (list_idx < 0) {
                list_idx = (int)inst_blas_list.count;
                slot_to_list_idx[bs] = list_idx;
                [inst_blas_list addObject:blas];
            }
            MTLAccelerationStructureInstanceDescriptor *d = &idesc[valid_insts++];
            d->transformationMatrix = s_frame_insts[i].xform;
            d->options = MTLAccelerationStructureInstanceOptionOpaque;
            d->mask = 0xFFu;
            d->intersectionFunctionTableOffset = 0;
            d->accelerationStructureIndex = (uint32_t)list_idx;
        }

        if (valid_insts == 0 || inst_blas_list.count == 0) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }

        MTLInstanceAccelerationStructureDescriptor *tlas_desc =
            [MTLInstanceAccelerationStructureDescriptor descriptor];
        tlas_desc.instancedAccelerationStructures = inst_blas_list;
        tlas_desc.instanceCount = valid_insts;
        tlas_desc.instanceDescriptorBuffer = s_inst_desc_buf[ridx];
        tlas_desc.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeDefault;
        tlas_desc.usage = MTLAccelerationStructureUsagePreferFastBuild;

        MTLAccelerationStructureSizes tlas_sizes =
            [s_rt_device accelerationStructureSizesWithDescriptor:tlas_desc];
        if (tlas_sizes.buildScratchBufferSize > max_scratch)
            max_scratch = tlas_sizes.buildScratchBufferSize;
        ensure_scratch(ridx, max_scratch);

        if (!s_tlas_ring[ridx] || s_tlas_cap[ridx] < tlas_sizes.accelerationStructureSize) {
            size_t alloc_sz = tlas_sizes.accelerationStructureSize + 65536u;
            s_tlas_ring[ridx] = [s_rt_device newAccelerationStructureWithSize:alloc_sz];
            s_tlas_cap[ridx] = alloc_sz;
        }

        id<MTLAccelerationStructure> tlas = s_tlas_ring[ridx];
        id<MTLBuffer> scratch = s_scratch_buf[ridx];
        if (!tlas || !scratch) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }

        /* Step 2: Encode BLAS builds + TLAS build on GPU acceleration-structure encoder. */
        id<MTLAccelerationStructureCommandEncoder> as_enc = [cmd accelerationStructureCommandEncoder];
        as_enc.label = @"Hybrid RT BLAS/TLAS Build";
        for (unsigned i = 0; i < s_pending_build_count; i++) {
            id<MTLAccelerationStructure> blas = s_blas_cache[s_pending_builds[i].blas_slot].blas;
            if (blas) {
                [as_enc buildAccelerationStructure:blas
                                        descriptor:blas_descs[i]
                                     scratchBuffer:scratch
                               scratchBufferOffset:0];
                s_rt_blas_builds++;
            }
        }
        [as_enc buildAccelerationStructure:tlas
                                descriptor:tlas_desc
                             scratchBuffer:scratch
                       scratchBufferOffset:0];
        [as_enc endEncoding];

        /* Step 3: Half-res MSL compute shadow-ray pass + 3x3 depth-aware bilateral soften. */
        uint32_t mw = (host_w + 1u) / 2u;
        uint32_t mh = (host_h + 1u) / 2u;
        if (mw < 1u) mw = 1u;
        if (mh < 1u) mh = 1u;
        ensure_mask_textures(ridx, mw, mh);

        /* Transform world-locked directional key light into current camera view space. */
        simd_float3 light_world = simd_normalize(simd_make_float3(0.32f, 0.38f, 0.868f));
        simd_float3 light_view = simd_make_float3(
            simd_dot(s_cam_world_rot_row0, light_world),
            simd_dot(s_cam_world_rot_row1, light_world),
            simd_dot(s_cam_world_rot_row2, light_world));
        float lv_len = simd_length(light_view);
        if (lv_len > 1e-4f)
            light_view /= lv_len;
        else
            light_view = simd_make_float3(0.25f, -0.85f, 0.46f);

        RtParamsHost params;
        memset(&params, 0, sizeof params);
        params.mask_size[0] = mw;
        params.mask_size[1] = mh;
        params.depth_size[0] = (uint32_t)resolved_depth.width;
        params.depth_size[1] = (uint32_t)resolved_depth.height;
        params.guest_size[0] = s_cam_guest_w;
        params.guest_size[1] = s_cam_guest_h;
        params.proj_scale[0] = s_cam_proj_scale_x;
        params.proj_scale[1] = s_cam_proj_scale_y;
        params.proj_offset[0] = s_cam_proj_off_x;
        params.proj_offset[1] = s_cam_proj_off_y;
        params.w_to_view_z = s_cam_w_to_view_z;
        params.max_ray_dist = 220.0f; /* Medium-range architectural & contact shadows */
        params.light_dir_meta[0] = light_view.x;
        params.light_dir_meta[1] = light_view.y;
        params.light_dir_meta[2] = light_view.z;
        params.light_dir_meta[3] = 0.0f;

        /* Pick up to 4 most dominant nearby scene lights extracted this frame. */
        unsigned picked = 0;
        int used_light[RT_MAX_SCENE_LIGHTS] = {0};
        while (picked < 4u && picked < s_frame_light_count) {
            int best_i = -1;
            float best_score = -1.0f;
            for (unsigned i = 0; i < s_frame_light_count; i++) {
                if (used_light[i])
                    continue;
                float dist = simd_length(s_frame_lights[i].pos_view);
                float score = (float)s_frame_lights[i].hits / (1.0f + dist * 0.004f);
                if (score > best_score) {
                    best_score = score;
                    best_i = (int)i;
                }
            }
            if (best_i < 0)
                break;
            used_light[best_i] = 1;
            simd_float3 lp = s_frame_lights[best_i].pos_view;
            params.lights_view[picked][0] = lp.x;
            params.lights_view[picked][1] = lp.y;
            params.lights_view[picked][2] = lp.z;
            params.lights_view[picked][3] = 520.0f; /* local shadow range */
            picked++;
        }
        params.light_dir_meta[3] = (float)picked;

        id<MTLComputeCommandEncoder> ce = [cmd computeCommandEncoder];
        ce.label = @"Hybrid RT Shadow Trace + Bilateral";

        /* Make every referenced BLAS resident for indirect TLAS traversal. */
        for (id<MTLAccelerationStructure> b in inst_blas_list)
            [ce useResource:b usage:MTLResourceUsageRead];

        MTLSize tg = MTLSizeMake(16, 16, 1);
        MTLSize grid = MTLSizeMake(mw, mh, 1);

        [ce setComputePipelineState:s_trace_pso];
        [ce setBytes:&params length:sizeof params atIndex:0];
        [ce setAccelerationStructure:tlas atBufferIndex:1];
        [ce setTexture:resolved_depth atIndex:0];
        [ce setTexture:s_raw_mask_ring[ridx] atIndex:1];
        [ce dispatchThreads:grid threadsPerThreadgroup:tg];

        [ce setComputePipelineState:s_bilateral_pso];
        [ce setBytes:&params length:sizeof params atIndex:0];
        [ce setTexture:resolved_depth atIndex:0];
        [ce setTexture:s_raw_mask_ring[ridx] atIndex:1];
        [ce setTexture:s_out_mask_ring[ridx] atIndex:2];
        [ce dispatchThreads:grid threadsPerThreadgroup:tg];

        [ce endEncoding];

        id<MTLTexture> out_tex = s_out_mask_ring[ridx];
        s_ring_cmd[ridx] = cmd;
        s_ring_retained_blas[ridx] = inst_blas_list;
        s_ring_idx = (s_ring_idx + 1u) % RT_RING_SLOTS;
        s_rt_frames++;

        if ((s_rt_frames == 1 || (s_rt_frames % 300) == 0) && getenv("RECOMP_NV2A_DIAG")) {
            fprintf(stderr,
                    "[NV2A METAL RT] frame=%llu insts=%u unique_blas=%lu mask=%ux%u "
                    "blas_hits=%llu blas_builds=%llu lights=%u/%u light_view=(%.2f,%.2f,%.2f)\n",
                    (unsigned long long)s_rt_frames, valid_insts,
                    (unsigned long)inst_blas_list.count, mw, mh,
                    (unsigned long long)s_rt_blas_hits,
                    (unsigned long long)s_rt_blas_builds,
                    picked, s_frame_light_count,
                    light_view.x, light_view.y, light_view.z);
        }
        if ((s_rt_frames == 1 || (s_rt_frames % 300) == 0) && light_diag_enabled()) {
            fprintf(stderr, "[NV2A RT LIGHT] cumulative candidates=%llu recognized=%llu "
                    "attempts=%llu accepted=%llu bad_input=%llu viewport=%llu "
                    "constant=%llu matrix=%llu position=%llu full=%llu\n",
                    (unsigned long long)s_light_candidates,
                    (unsigned long long)s_light_recognized,
                    (unsigned long long)s_light_attempts,
                    (unsigned long long)s_light_accepted,
                    (unsigned long long)s_light_bad_input,
                    (unsigned long long)s_light_bad_viewport,
                    (unsigned long long)s_light_bad_constant,
                    (unsigned long long)s_light_bad_matrix,
                    (unsigned long long)s_light_bad_position,
                    (unsigned long long)s_light_full);
        }

        nv2a_metal_rt_reset_frame();
        return out_tex;
    }
}
