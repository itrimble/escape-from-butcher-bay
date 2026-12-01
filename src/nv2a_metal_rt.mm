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
 *      closest-intersection traversal:
 *        - Reconstructs exact view-space position P_view from Depth32Float_Stencil8
 *        - Reconstructs edge-preserving view-space normal N_view via min-diff
 *          depth derivatives (zero silhouette edge halos)
 *        - Offsets ray origin along N_view with distance-scaled bias to
 *          eliminate self-intersection shadow acne
 *        - Traces a mesh-orientation-derived key-light ray with smooth
 *          distance falloff so indoor ceilings do not darken rooms while
 *          guards, crates, barrels, columns, and railings cast crisp shadows
 *   4. 3x3 depth-aware bilateral soften compute pass -> per-frame R8Unorm
 *      visibility mask composited by metal_present.mm before MetalFX.
 * RECOMP_RT_TRACE_DIAG=1 substitutes an unfiltered classification mask:
 * R8 values 8 NaN depth, 16 near/zero depth, 32 clear/far-one, 48 high non-one depth,
 * 64 invalid view position, 96 degenerate normal,
 * 128 unlit/back-facing, 159 short ray, 191 ray miss, 223 ray hit. Mode 2
 * packs one exact float depth into each group of four R8 pixels. Mode 3
 * uses a 0.999999 far cutoff; mode 4 additionally traces back-facing pixels.
 * In mode 5 (or mode 4 alpha-shadow diagnostics), RECOMP_RT_DIAG_STAMP reserves the first eight mask pixels for a
 * signature and the producing RT frame number. It does not stamp color.
 * Mode 5 plus RECOMP_RT_DIAG_GEOMETRY_AB and RECOMP_RT_DIAG_ALPHA_AB
 * compares all recorded geometry with a reference excluding alpha-tested
 * draws. This isolates those draws; it does not implement their transparency.
 * Mode 6 encodes hit distance as 1..254 relative to ray range, 255 for a
 * miss and 0 for a skipped ray. Mode 7 uses the same distance encoding with
 * the normal shadow path's depth and front-facing tests. Mode 8 compares the
 * camera and shadow hit identities: 0 skipped, 32 camera miss, 64 camera-depth
 * mismatch, 96 shadow miss, 128 invalid identity, 160 same instance, 176 a
 * different instance sharing a BLAS, 192 a different BLAS, and 224 the same
 * triangle. Mode 9 uses those identity codes only for an unfiltered shadow
 * ray newly darkened by non-static geometry; 32/64 remain inconclusive camera
 * misses/mismatches, and 0 means no classified new darkening or skipped.
 * With RECOMP_RT_DIAG_GEOMETRY_AB and RECOMP_RT_DIAG_BIAS_AB, mode 9's
 * reference repeats the full-geometry classification with twice the normal
 * origin bias; the shadow ray's minimum distance and range stay unchanged.
 * Diagnostic modes do not change normal shadows. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nv2a_metal_rt.h"
#include "nv2a_metal_mask_output.h"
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
    uint4  diag;           /* x = diagnostic classification mask */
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
    device const uint *instance_slots [[buffer(2)]],
    depth2d<float, access::read> depth_tex [[texture(0)]],
    texture2d<float, access::write> raw_mask [[texture(1)]])
{
    if (gid.x >= u.mask_size.x || gid.y >= u.mask_size.y)
        return;

    /* Optional provenance for camera or alpha-shadow diagnostics. The first eight mask pixels
     * contain a signature and the 32-bit RT frame number in little-endian
     * order; the remaining pixels retain the usual classification codes. */
    if ((u.diag.x == 5u || u.diag.x == 4u) && u.diag.z && u.mask_size.x >= 8u && gid.y == 0u && gid.x < 8u) {
        uint value = gid.x == 0u ? 82u : gid.x == 1u ? 84u : gid.x == 2u ? 53u :
                     gid.x == 3u ? 1u : ((u.diag.z >> ((gid.x - 4u) * 8u)) & 255u);
        raw_mask.write(float4(float(value) / 255.0f), gid);
        return;
    }

    if (u.diag.x == 2u) {
        uint2 sample_gid = uint2(gid.x & ~3u, gid.y);
        uint2 p = min(uint2((float2(sample_gid) + 0.5f) / float2(u.mask_size) * float2(u.depth_size)),
                      u.depth_size - 1u);
        uint bits = as_type<uint>(depth_tex.read(p));
        uint byte = (bits >> ((gid.x & 3u) * 8u)) & 255u;
        raw_mask.write(float4(float(byte) / 255.0f), gid);
        return;
    }
    /* Map half-res mask pixel center to full-res resolved depth texel. */
    uint2 dpix = min(uint2((float2(gid) + 0.5f) / float2(u.mask_size) * float2(u.depth_size)),
                     u.depth_size - 1u);
    float d_c = depth_tex.read(dpix);

    /* Skip cleared far/skybox pixels and invalid/near-zero depth. */
    bool distance_mode = u.diag.x == 6u || u.diag.x == 7u;
    bool identity_mode = u.diag.x == 8u || u.diag.x == 9u;
    bool diagnostic_skip_zero = distance_mode || identity_mode;
    float far_cutoff = u.diag.x >= 3u && u.diag.x != 7u && !identity_mode ? 0.999999f : 0.992f;
    if (d_c <= 0.00002f || d_c >= far_cutoff || isnan(d_c)) {
        float code = isnan(d_c) ? (8.0f / 255.0f) :
                     (d_c <= 0.00002f ? (16.0f / 255.0f) :
                      (d_c >= 0.999999f ? (32.0f / 255.0f) : (48.0f / 255.0f)));
        raw_mask.write(float4(diagnostic_skip_zero ? 0.0f : (u.diag.x ? code : 1.0f)), gid);
        return;
    }

    float3 P = reconstruct_view_pos(dpix, d_c, u);
    if (P.z <= 2.0f || P.z > 12000.0f) {
        raw_mask.write(float4(diagnostic_skip_zero ? 0.0f : (u.diag.x ? 0.25f : 1.0f)), gid);
        return;
    }

    /* Diagnostic 5 checks whether a camera ray reaches collected geometry at
     * the reconstructed depth. It is not a visibility or shadow mask. */
    uint camera_instance = 0u, camera_primitive = 0u;
    if (u.diag.x == 5u || identity_mode) {
        float distance_to_surface = length(P);
        float tolerance = max(5.0f, distance_to_surface * 0.05f);
        ray camera_ray;
        camera_ray.origin = float3(0.0f);
        camera_ray.direction = P / distance_to_surface;
        camera_ray.min_distance = 0.1f;
        camera_ray.max_distance = distance_to_surface + tolerance;
        intersector<triangle_data, instancing> camera_intersector;
        camera_intersector.assume_geometry_type(geometry_type::triangle);
        camera_intersector.force_opacity(forced_opacity::opaque);
        auto camera_hit = camera_intersector.intersect(camera_ray, tlas, u.diag.y ? u.diag.y : 0xFFu);
        if (!identity_mode) {
            float code = camera_hit.type == intersection_type::none ? 128.0f :
                         (fabs(camera_hit.distance - distance_to_surface) <= tolerance ? 223.0f : 191.0f);
            raw_mask.write(float4(code / 255.0f), gid);
            return;
        }
        if (camera_hit.type == intersection_type::none) {
            raw_mask.write(float4(32.0f / 255.0f), gid);
            return;
        }
        if (fabs(camera_hit.distance - distance_to_surface) > tolerance) {
            raw_mask.write(float4(64.0f / 255.0f), gid);
            return;
        }
        camera_instance = camera_hit.instance_id;
        camera_primitive = camera_hit.primitive_id;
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
        raw_mask.write(float4(diagnostic_skip_zero ? 0.0f : (u.diag.x ? 0.375f : 1.0f)), gid);
        return;
    }
    N /= nlen;
    if (dot(N, -P) < 0.0f)
        N = -N;

    /* Select strongest front-facing dynamic scene light in view space, falling
     * back to a heuristic directional key light when no local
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
    if (dot(ray_dir, ray_dir) < 1e-8f ||
        (ndotl <= 0.08f && u.diag.x != 4u && u.diag.x != 6u) || ray_max_t <= 4.0f) {
        raw_mask.write(float4(diagnostic_skip_zero ? 0.0f : (u.diag.x ? 0.5f : 1.0f)), gid);
        return;
    }

    /* Distance-scaled normal & view bias eliminates self-intersection shadow acne. */
    float normal_bias = max(2.0f, P.z * 0.0055f);
    if (u.diag.x == 9u && u.diag.z == 1u)
        normal_bias *= 2.0f;
    float min_t = max(1.0f, P.z * 0.0020f);
    if (ray_max_t <= min_t + 1.0f) {
        raw_mask.write(float4(diagnostic_skip_zero ? 0.0f : (u.diag.x ? 0.625f : 1.0f)), gid);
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
    auto res = inter.intersect(r, tlas, u.diag.y ? u.diag.y : 0xFFu);
    if (identity_mode) {
        /* Mode 9 reports hit identity only when the full geometry is darker
         * than static-only geometry for this same unfiltered shadow ray.
         * Unmatched camera rays retain modes 8's 32/64 inconclusive codes. */
        if (u.diag.x == 9u) {
            if (res.type == intersection_type::none) {
                raw_mask.write(float4(0.0f), gid);
                return;
            }
            auto ref = inter.intersect(r, tlas, 1u);
            float angle_fade = smoothstep(0.08f, 0.28f, ndotl);
            float full_vis = 1.0f - (1.0f - smoothstep(ray_max_t * 0.55f, ray_max_t, res.distance)) * angle_fade;
            float ref_vis = ref.type == intersection_type::none ? 1.0f :
                1.0f - (1.0f - smoothstep(ray_max_t * 0.55f, ray_max_t, ref.distance)) * angle_fade;
            if (full_vis + 1.0f / 255.0f >= ref_vis) {
                raw_mask.write(float4(0.0f), gid);
                return;
            }
        }
        float code = 96.0f;
        if (res.type != intersection_type::none) {
            if (camera_instance >= u.diag.w || res.instance_id >= u.diag.w)
                code = 128.0f;
            else if (res.instance_id == camera_instance)
                code = res.primitive_id == camera_primitive ? 224.0f : 160.0f;
            else
                code = instance_slots[res.instance_id] == instance_slots[camera_instance] ? 176.0f : 192.0f;
        }
        raw_mask.write(float4(code / 255.0f), gid);
        return;
    }
    if (distance_mode) {
        float code = res.type == intersection_type::none ? 255.0f :
                     1.0f + round(clamp(res.distance / ray_max_t, 0.0f, 1.0f) * 253.0f);
        raw_mask.write(float4(code / 255.0f), gid);
        return;
    }
    float vis = 1.0f;
    if (res.type != intersection_type::none) {
        /* Smooth distance attenuation prevents hard cutoffs on tall ceilings
         * while preserving crisp medium-range contact & architectural shadows. */
        float dist_fade = 1.0f - smoothstep(ray_max_t * 0.55f, ray_max_t, res.distance);
        float angle_fade = smoothstep(0.08f, 0.28f, ndotl);
        vis = 1.0f - dist_fade * angle_fade;
    }
    raw_mask.write(float4(u.diag.x ? (res.type == intersection_type::none ? 0.75f : 0.875f) : vis), gid);
}

/* Experimental mode-5 camera-depth diagnostic. The opaque reference uses
 * identical TLAS geometry; only supported snapshots receive alpha testing.
 * Explicit mip level zero is an approximation, not raster LOD parity. */
struct RtAlphaInstanceMetal { uint resource_index, vertex_count, triangle_count, alpha_ref; };
struct RtAlphaResources {
    array<device const uchar *, 32> data [[id(0)]];
    array<texture2d<float>, 32> textures [[id(32)]];
    array<sampler, 32> samplers [[id(64)]];
};
static inline float rt_alpha_distance(ray r, instance_acceleration_structure tlas,
    device const RtAlphaInstanceMetal *instances, constant RtAlphaResources &resources, uint instance_count)
{
    intersection_params opts; opts.force_opacity(forced_opacity::non_opaque);
    intersection_query<triangle_data, instancing> q;
    q.reset(r, tlas, 0xffu, opts);
    while (q.next()) {
        if (q.get_candidate_intersection_type() != intersection_type::triangle) continue;
        uint instance = q.get_candidate_instance_id();
        bool accept = true;
        if (instance < instance_count) {
            RtAlphaInstanceMetal m = instances[instance];
            uint prim = q.get_candidate_primitive_id();
            if (m.resource_index < 32u && prim < m.triangle_count) {
                device const uchar *data = resources.data[m.resource_index];
                device const float4 *v = (device const float4 *)data;
                device const ushort *indices = (device const ushort *)(data + m.vertex_count * 16u);
                ushort i0 = indices[prim * 3u], i1 = indices[prim * 3u + 1u], i2 = indices[prim * 3u + 2u];
                if (i0 < m.vertex_count && i1 < m.vertex_count && i2 < m.vertex_count) {
                    float2 b = q.get_candidate_triangle_barycentric_coord();
                    float4 vary = v[i0] * (1.0f - b.x - b.y) + v[i1] * b.x + v[i2] * b.y;
                    float divisor = vary.z != 0.0f ? vary.z : 1.0f;
                    float2 uv = vary.xy / divisor;
                    if (all(isfinite(vary)) && all(isfinite(uv))) {
                        float a = resources.textures[m.resource_index].sample(resources.samplers[m.resource_index], uv, level(0)).a;
                        if (isfinite(a)) {
                            int alpha = int(clamp(a * max(vary.w, 0.0f), 0.0f, 1.0f) * 255.0f + 0.5f);
                            accept = alpha >= int(m.alpha_ref);
                        }
                    }
                }
            }
        }
        if (accept) q.commit_triangle_intersection();
    }
    return q.get_committed_intersection_type() == intersection_type::none ? -1.0f : q.get_committed_distance();
}
kernel void rt_alpha_camera_cs(uint2 gid [[thread_position_in_grid]],
    constant RtParams &u [[buffer(0)]],
    instance_acceleration_structure tlas [[buffer(1)]],
    device const RtAlphaInstanceMetal *instances [[buffer(3)]],
    constant RtAlphaResources &resources [[buffer(4)]],
    depth2d<float, access::read> depth_tex [[texture(0)]],
    texture2d<float, access::write> raw_mask [[texture(1)]])
{
    if (gid.x >= u.mask_size.x || gid.y >= u.mask_size.y) return;
    if (u.diag.z && u.mask_size.x >= 8u && gid.y == 0u && gid.x < 8u) {
        uint v = gid.x == 0u ? 82u : gid.x == 1u ? 84u : gid.x == 2u ? 53u :
                 gid.x == 3u ? 1u : ((u.diag.z >> ((gid.x - 4u) * 8u)) & 255u);
        raw_mask.write(float4(float(v) / 255.0f), gid); return;
    }
    uint2 dpix = min(uint2((float2(gid) + 0.5f) / float2(u.mask_size) * float2(u.depth_size)), u.depth_size - 1u);
    float d = depth_tex.read(dpix);
    if (d <= 0.00002f || d >= 0.999999f || isnan(d)) {
        float code = isnan(d) ? 8.0f : d <= 0.00002f ? 16.0f : d >= 0.999999f ? 32.0f : 48.0f;
        raw_mask.write(float4(code / 255.0f), gid); return;
    }
    float3 p = reconstruct_view_pos(dpix, d, u);
    if (p.z <= 2.0f || p.z > 12000.0f) { raw_mask.write(float4(0.25f), gid); return; }
    float distance = length(p), tolerance = max(5.0f, distance * 0.05f);
    ray r; r.origin = float3(0.0f); r.direction = p / distance;
    r.min_distance = 0.1f; r.max_distance = distance + tolerance;
    float hit = rt_alpha_distance(r, tlas, instances, resources, u.diag.w);
    float code = hit < 0.0f ? 128.0f : fabs(hit - distance) <= tolerance ? 223.0f : 191.0f;
    raw_mask.write(float4(code / 255.0f), gid);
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
    if (u.diag.x == 0u && u.diag.z && u.mask_size.x >= 8u && gid.y == 0u && gid.x < 8u) {
        uint v = gid.x == 0u ? 82u : gid.x == 1u ? 84u : gid.x == 2u ? 53u :
                 gid.x == 3u ? 1u : ((u.diag.z >> ((gid.x - 4u) * 8u)) & 255u);
        out_mask.write(float4(float(v) / 255.0f), gid); return;
    }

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
    RT_DEFAULT_NEW_BLAS_PER_FRAME = 32,
    RT_MAX_NEW_BLAS_PER_FRAME = 64,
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
    uint32_t diag[4];
};
static_assert(sizeof(RtParamsHost) == 144, "RtParamsHost size mismatch");

/* Diagnostic-only view-space direction and ray length: x,y,z,range.
 * Reject malformed or non-finite values without modifying frame parameters. */
static bool rt_parse_diag_ray(const char *text, simd_float3 *direction, float *range)
{
    float x, y, z, distance;
    int end = 0;
    if (!text || !direction || !range ||
        sscanf(text, " %f , %f , %f , %f %n", &x, &y, &z, &distance, &end) != 4 ||
        !end || text[end] || !isfinite(x) || !isfinite(y) || !isfinite(z) ||
        !isfinite(distance) || distance <= 4.0f || distance > 12000.0f)
        return false;
    float len = hypotf(hypotf(x, y), z);
    if (!isfinite(len) || len < 1e-6f)
        return false;
    *direction = simd_make_float3(x / len, y / len, z / len);
    *range = distance;
    return true;
}

static uint32_t rt_diag_primary_mask(uint32_t mode, const char *setting)
{
    return (mode == 1u || mode == 3u || mode == 4u || mode == 6u || mode == 7u || mode == 8u || mode == 9u) && setting &&
           strcmp(setting, "1") == 0 ? 2u : 0u;
}

static unsigned rt_diag_build_budget(const char *text)
{
    unsigned value;
    int end = 0;
    if (!text || sscanf(text, " %u %n", &value, &end) != 1 || !end || text[end] ||
        value < 1u || value > RT_MAX_NEW_BLAS_PER_FRAME)
        return RT_DEFAULT_NEW_BLAS_PER_FRAME;
    return value;
}

static bool rt_parse_diag_range(const char *text, float *range)
{
    float value;
    int end = 0;
    if (!text || !range || sscanf(text, " %f %n", &value, &end) != 1 || !end || text[end] ||
        !isfinite(value) || value <= 4.0f || value > 12000.0f)
        return false;
    *range = value;
    return true;
}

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
    int      positions_in_view;
};

struct RecordedInstance {
    unsigned blas_slot;
    uint32_t ray_mask;
    MTLPackedFloat4x3 xform;
    id<MTLBuffer> alpha_data;
    id<MTLTexture> alpha_texture;
    id<MTLSamplerState> alpha_sampler;
    uint32_t alpha_vertex_count, alpha_triangle_count, alpha_ref;
};

/* Indexed by the compact TLAS instance ID, not by the shared BLAS slot.
 * UINT32_MAX denotes an instance without a supported alpha snapshot. The
 * ring table is valid only when that frame retained at least one snapshot. */
struct RtAlphaInstance {
    uint32_t resource_index, vertex_count, triangle_count, alpha_ref;
};

static id<MTLDevice> s_rt_device = nil;
static int s_rt_supported = 0;
static id<MTLComputePipelineState> s_trace_pso = nil;
static id<MTLComputePipelineState> s_bilateral_pso = nil;
static id<MTLComputePipelineState> s_alpha_camera_pso = nil;
static id<MTLComputePipelineState> s_alpha_shadow_pso = nil;
static id<MTLArgumentEncoder> s_alpha_argument_encoder = nil;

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
static uint32_t s_cam_light_source_addr = 0, s_cam_light_source_mask = 0;
static float    s_cam_guest_w = 640.0f, s_cam_guest_h = 480.0f;
static float    s_cam_proj_scale_x = 240.0f, s_cam_proj_scale_y = 320.0f;
static float    s_cam_proj_off_x = 320.0f, s_cam_proj_off_y = 240.0f;
static float    s_cam_w_to_view_z = 176800.0f;
static simd_float3 s_cam_world_rot_row0 = {1.0f, 0.0f, 0.0f};
static simd_float3 s_cam_world_rot_row1 = {0.0f, 1.0f, 0.0f};
static simd_float3 s_cam_world_rot_row2 = {0.0f, 0.0f, 1.0f};

/* A previous frame's basis is not evidence for the current frame. */
static simd_float3 rt_fallback_light_view(void)
{
    if (!s_cam_best_tris)
        return simd_make_float3(0, 0, 0);
    simd_float3 light_world = simd_normalize(simd_make_float3(0.32f, 0.38f, 0.868f));
    simd_float3 light_view = simd_make_float3(
        simd_dot(s_cam_world_rot_row0, light_world),
        simd_dot(s_cam_world_rot_row1, light_world),
        simd_dot(s_cam_world_rot_row2, light_world));
    float len = simd_length(light_view);
    return len > 1e-4f ? light_view / len : simd_make_float3(0, 0, 0);
}

/* Triple-buffered GPU resources (zero CPU/GPU stalls across frames) */
static unsigned s_ring_idx = 0;
static id<MTLBuffer> s_staging_buf[RT_RING_SLOTS];
static size_t        s_staging_used = 0;
static id<MTLBuffer> s_inst_desc_buf[RT_RING_SLOTS];
static id<MTLBuffer> s_inst_slot_buf[RT_RING_SLOTS];
static id<MTLBuffer> s_inst_alpha_buf[RT_RING_SLOTS];
static id<MTLBuffer> s_alpha_argument_buf[RT_RING_SLOTS];
static id<MTLAccelerationStructure> s_tlas_ring[RT_RING_SLOTS];
static size_t        s_tlas_cap[RT_RING_SLOTS];
static id<MTLBuffer> s_scratch_buf[RT_RING_SLOTS];
static size_t        s_scratch_cap[RT_RING_SLOTS];
static id<MTLTexture> s_raw_mask_ring[RT_RING_SLOTS];
static id<MTLTexture> s_out_mask_ring[RT_RING_SLOTS];
static id<MTLTexture> s_ref_raw_mask_ring[RT_RING_SLOTS];
static id<MTLTexture> s_ref_out_mask_ring[RT_RING_SLOTS];
static id<MTLTexture> s_last_reference_mask = nil;
static id<MTLCommandBuffer> s_ring_cmd[RT_RING_SLOTS];
static NSArray<id<MTLAccelerationStructure>> *s_ring_retained_blas[RT_RING_SLOTS];
static NSArray *s_ring_retained_alpha[RT_RING_SLOTS];
struct RingBuildRef {
    unsigned blas_slot;
    id<MTLAccelerationStructure> blas;
};
static RingBuildRef s_ring_builds[RT_RING_SLOTS][RT_MAX_NEW_BLAS_PER_FRAME];
static unsigned s_ring_build_count[RT_RING_SLOTS];
static uint64_t s_rt_failed_build_invalidations = 0;
static int s_ring_ready = 0;

/* Diagnostic counters */
static uint64_t s_rt_frames = 0;
static uint64_t s_rt_blas_hits = 0;
static uint64_t s_rt_blas_builds = 0;
static uint64_t s_rt_pending_reuses = 0;
static uint64_t s_rt_build_limit_drops = 0;
static uint64_t s_rt_deform_build_limit_drops = 0;
static uint64_t s_rt_staging_limit_drops = 0;
static uint64_t s_rt_instance_limit_drops = 0;
static uint64_t s_rt_small_build_drops = 0, s_rt_large_build_drops = 0;
static uint64_t s_rt_small_instance_drops = 0, s_rt_large_instance_drops = 0;
static uint64_t s_frame_build_start, s_frame_staging_start, s_frame_instance_start;
static uint64_t s_frame_deform_build_start;
static Nv2aRtFrameStats s_last_frame_stats = {};
static uint64_t s_light_candidates, s_light_recognized, s_light_attempts;
static uint64_t s_light_bad_input, s_light_bad_viewport, s_light_bad_constant;
static uint64_t s_light_bad_matrix, s_light_bad_position, s_light_accepted, s_light_full;
static uint32_t s_frame_light_peak = 0;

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

extern "C" void nv2a_metal_rt_light_probe(Nv2aLightProbe *out)
{
    if (!out)
        return;
    out->frame_lights = s_frame_light_count;
    out->light_peak = s_frame_light_peak;
    out->accepted = s_light_accepted;
    out->candidates = s_light_candidates;
    out->rt_frames = s_rt_frames;
}

/* Hash and validate in one pass; every component with an all-ones exponent is
 * either infinity or NaN. The memcpy loads also tolerate unaligned offsets. */
static inline bool pos_fingerprint(const uint8_t *base, uint32_t stride, uint32_t vcount,
                                   uint64_t *out)
{
    uint64_t h = 0x9E3779B97F4A7C15ull ^ ((uint64_t)vcount << 32) ^ stride;
    for (uint32_t i = 0; i < vcount; i++) {
        uint32_t w0 = 0, w1 = 0, w2 = 0;
        const uint8_t *p = base + (size_t)i * stride;
        memcpy(&w0, p + 0, 4);
        memcpy(&w1, p + 4, 4);
        memcpy(&w2, p + 8, 4);
        if ((w0 & 0x7f800000u) == 0x7f800000u ||
            (w1 & 0x7f800000u) == 0x7f800000u ||
            (w2 & 0x7f800000u) == 0x7f800000u)
            return false;
        h = (h ^ ((uint64_t)w0 | ((uint64_t)w1 << 32))) * 0xBF58476D1CE4E5B9ull;
        h = (h ^ (uint64_t)w2) * 0x94D049BB133111EBull;
    }
    *out = h ^ (h >> 31);
    return true;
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
        id<MTLFunction> f_alpha = [lib newFunctionWithName:@"rt_alpha_camera_cs"];
        if (f_alpha) {
            s_alpha_camera_pso = [device newComputePipelineStateWithFunction:f_alpha error:&err];
            s_alpha_argument_encoder = [f_alpha newArgumentEncoderWithBufferIndex:4];
        }
        /* Reuse the exact production ray setup for the experimental shadow
         * diagnostic. Compile a separate kernel so normal rendering never
         * gains additional required arguments or intersection-query cost. */
        if (getenv("RECOMP_RT_DIAG_ALPHA_SHADOW") || getenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW")) {
            NSRange start = [kRtShadowShaderSource rangeOfString:@"kernel void rt_shadow_trace_cs("];
            NSRange end = [kRtShadowShaderSource rangeOfString:@"/* Experimental mode-5 camera-depth diagnostic."];
            if (start.location != NSNotFound && end.location != NSNotFound && end.location > start.location) {
                NSString *body = [kRtShadowShaderSource substringWithRange:NSMakeRange(start.location, end.location - start.location)];
                body = [body stringByReplacingOccurrencesOfString:@"kernel void rt_shadow_trace_cs("
                                                      withString:@"kernel void rt_alpha_shadow_cs("];
                body = [body stringByReplacingOccurrencesOfString:@"device const uint *instance_slots [[buffer(2)]],"
                                                      withString:@"device const uint *instance_slots [[buffer(2)]], device const RtAlphaInstanceMetal *instances [[buffer(3)]], constant RtAlphaResources &resources [[buffer(4)]],"];
                body = [body stringByReplacingOccurrencesOfString:@"    intersector<triangle_data, instancing> inter;"
                    withString:@"    float alpha_hit = rt_alpha_distance(r, tlas, instances, resources, u.diag.w);\n    if (u.diag.x) { raw_mask.write(float4(alpha_hit < 0.0f ? 0.75f : 0.875f), gid); return; }\n    float alpha_vis = 1.0f;\n    if (alpha_hit >= 0.0f) { float dist_fade = 1.0f - smoothstep(ray_max_t * 0.55f, ray_max_t, alpha_hit); float angle_fade = smoothstep(0.08f, 0.28f, ndotl); alpha_vis = 1.0f - dist_fade * angle_fade; }\n    raw_mask.write(float4(alpha_vis), gid);\n    return;\n    intersector<triangle_data, instancing> inter;"];
                NSError *shadow_error = nil;
                if ([body containsString:@"rt_alpha_shadow_cs("] &&
                    [body containsString:@"constant RtAlphaResources &resources [[buffer(4)]]"] &&
                    [body containsString:@"float alpha_hit = rt_alpha_distance("]) {
                    NSString *alpha_source = [kRtShadowShaderSource stringByAppendingString:body];
                    id<MTLLibrary> alpha_lib = [device newLibraryWithSource:alpha_source options:opts error:&shadow_error];
                    id<MTLFunction> f_shadow = [alpha_lib newFunctionWithName:@"rt_alpha_shadow_cs"];
                    if (f_shadow)
                        s_alpha_shadow_pso = [device newComputePipelineStateWithFunction:f_shadow error:&shadow_error];
                }
                if (!s_alpha_shadow_pso)
                    fprintf(stderr, "[NV2A METAL RT] alpha shadow diagnostic unavailable: %s\n",
                            shadow_error ? shadow_error.localizedDescription.UTF8String : "shader generation failed");
            }
        }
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
            s_inst_slot_buf[i] = [device newBufferWithLength:RT_MAX_INSTANCES * sizeof(uint32_t)
                                                    options:MTLResourceStorageModeShared];
            if (!s_staging_buf[i] || !s_inst_desc_buf[i] || !s_inst_slot_buf[i]) {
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
    /* Pending entries have not been handed off as complete GPU builds. An
     * encode failure may have allocated their BLAS objects already, so clear
     * both the pointer and key rather than caching an unbuilt structure. */
    for (unsigned i = 0; i < s_pending_build_count; i++) {
        unsigned slot = s_pending_builds[i].blas_slot;
        if (slot < RT_BLAS_CACHE_SLOTS) {
            s_blas_cache[slot].blas = nil;
            s_blas_cache[slot].valid = 0;
        }
    }
    for (unsigned i = 0; i < s_frame_inst_count; i++) {
        s_frame_insts[i].alpha_data = nil;
        s_frame_insts[i].alpha_texture = nil;
        s_frame_insts[i].alpha_sampler = nil;
    }
    s_frame_inst_count = 0;
    s_frame_light_count = 0;
    s_pending_build_count = 0;
    s_has_camera = 0;
    s_cam_best_tris = 0;
    s_cam_light_source_addr = 0;
    s_cam_light_source_mask = 0;
    s_staging_used = 0;
    s_ring_ready = 0;
    s_frame_build_start = s_rt_build_limit_drops;
    s_frame_deform_build_start = s_rt_deform_build_limit_drops;
    s_frame_staging_start = s_rt_staging_limit_drops;
    s_frame_instance_start = s_rt_instance_limit_drops;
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

    if (!isfinite(c191[0]) || !isfinite(c191[1]) ||
        fabsf(c191[0] - (float)guest_w * 0.5f) > 24.0f ||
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
        if (s_frame_light_count > s_frame_light_peak)
            s_frame_light_peak = s_frame_light_count;
        if (diag) s_light_accepted++;
    } else if (diag) {
        s_light_full++;
    }
}

/* Called on the recorder thread. A failed GPU command must not leave its
 * newly built objects in the cache. Compare identities because the slot may
 * already have been evicted and reused by a newer mesh. */
static void rt_poll_build_results(void)
{
    for (unsigned ring = 0; ring < RT_RING_SLOTS; ring++) {
        id<MTLCommandBuffer> cmd = s_ring_cmd[ring];
        if (!cmd || !s_ring_build_count[ring])
            continue;
        MTLCommandBufferStatus status = cmd.status;
        if (status != MTLCommandBufferStatusCompleted && status != MTLCommandBufferStatusError)
            continue;
        int invalidated_frame = 0;
        for (unsigned i = 0; i < s_ring_build_count[ring]; i++) {
            RingBuildRef *ref = &s_ring_builds[ring][i];
            unsigned slot = ref->blas_slot;
            if (status == MTLCommandBufferStatusError && slot < RT_BLAS_CACHE_SLOTS &&
                ref->blas && s_blas_cache[slot].blas == ref->blas) {
                s_blas_cache[slot].blas = nil;
                s_blas_cache[slot].valid = 0;
                s_rt_failed_build_invalidations++;
                for (unsigned j = 0; j < s_frame_inst_count; j++) {
                    if (s_frame_insts[j].blas_slot == slot) {
                        s_frame_insts[j].blas_slot = RT_BLAS_CACHE_SLOTS;
                        invalidated_frame = 1;
                    }
                }
            }
            ref->blas = nil;
        }
        s_ring_build_count[ring] = 0;
        if (invalidated_frame) {
            /* Do not use camera calibration from a mesh just invalidated. */
            s_has_camera = 0;
            s_cam_best_tris = 0;
        }
    }
}

static bool ensure_ring_slot_free(void)
{
    if (s_ring_ready)
        return true;
    id<MTLCommandBuffer> prev = s_ring_cmd[s_ring_idx];
    /* Waiting on an uncommitted command buffer is unsafe; leave the ring
     * untouched and drop this frame rather than overwrite its resources. */
    if (prev && prev.status < MTLCommandBufferStatusCommitted)
        return false;
    if (prev && prev.status >= MTLCommandBufferStatusCommitted &&
        prev.status < MTLCommandBufferStatusCompleted) {
        [prev waitUntilCompleted];
    }
    rt_poll_build_results();
    s_ring_cmd[s_ring_idx] = nil;
    s_ring_retained_blas[s_ring_idx] = nil;
    s_ring_retained_alpha[s_ring_idx] = nil;
    s_ring_ready = 1;
    return true;
}

static int rt_record_draw(id<MTLBuffer> vbo_buf,
                               size_t pos_off,
                               uint32_t stride,
                               uint32_t vertex_count,
                               id<MTLBuffer> ibo_buf,
                               size_t ibo_off,
                               uint32_t tri_count,
                               uint32_t phys_addr,
                               const float *c,
                               uint32_t guest_w,
                               uint32_t guest_h,
                               int positions_in_view,
                               uint32_t ray_mask)
{
    if (!s_rt_supported || !c || !vbo_buf || !ibo_buf)
        return 0;
    static int diag_small_meshes = -1;
    static int diag_small_ab = -1;
    static unsigned build_budget = 0;
    if (diag_small_meshes < 0)
        diag_small_meshes = getenv("RECOMP_RT_DIAG_SMALL_MESHES") != NULL;
    if (diag_small_ab < 0)
        diag_small_ab = diag_small_meshes && getenv("RECOMP_RT_DIAG_SMALL_AB") &&
                        getenv("RECOMP_RT_DIAG_GEOMETRY_AB");
    if (!build_budget) {
        build_budget = rt_diag_build_budget(getenv("RECOMP_RT_DIAG_BUILD_BUDGET"));
        if (getenv("RECOMP_NV2A_DIAG"))
            fprintf(stderr, "[NV2A RT LIMITS] build_budget=%u\n", build_budget);
    }
    if ((!diag_small_meshes && tri_count < 8u) || tri_count == 0u || vertex_count < 3u ||
        stride < 12u)
        return 0;
    if (diag_small_ab && tri_count < 8u)
        ray_mask = 8u;
    if (s_frame_inst_count >= RT_MAX_INSTANCES) {
        s_rt_instance_limit_drops++;
        if (tri_count < 8u) s_rt_small_instance_drops++;
        else s_rt_large_instance_drops++;
        return 0;
    }

    /* The CPU fingerprints these ranges and Metal consumes every index when
     * building the BLAS. Reject truncated or invalid guest draws before either
     * access, using division so the checks cannot wrap on large counts. */
    if (!vbo_buf.contents || !ibo_buf.contents || pos_off > vbo_buf.length ||
        vbo_buf.length - pos_off < 12u ||
        (size_t)(vertex_count - 1u) > (vbo_buf.length - pos_off - 12u) / stride ||
        ibo_off > ibo_buf.length || (size_t)tri_count >
            (ibo_buf.length - ibo_off) / (3u * sizeof(uint16_t)))
        return 0;
    const uint8_t *index_data = (const uint8_t *)ibo_buf.contents + ibo_off;
    size_t index_count = (size_t)tri_count * 3u;
    for (size_t i = 0; i < index_count; i++) {
        uint16_t index;
        memcpy(&index, index_data + i * sizeof(index), sizeof index);
        if (index >= vertex_count)
            return 0;
    }
    /* Validate Starbreeze Kelvin Object-to-View (c[4..6]) and MVP (c[0..3]) + viewport (c[190..191]). */
    const float *c0 = c + 0 * 4;
    const float *c1 = c + 1 * 4;
    const float *c3 = c + 3 * 4;
    const float *c4 = c + 4 * 4;
    const float *c5 = c + 5 * 4;
    const float *c6 = c + 6 * 4;
    const float *c190 = c + 190 * 4;
    const float *c191 = c + 191 * 4;

    /* NaNs otherwise pass ordered comparisons and can poison the camera or
     * instance transform. Only inspect components used by this path. */
    for (unsigned i = 0; i < 4; i++)
        if (!isfinite(c0[i]) || !isfinite(c1[i]) || !isfinite(c3[i]))
            return 0;
    for (unsigned i = 0; i < 4; i++)
        if (!isfinite(c4[i]) || !isfinite(c5[i]) || !isfinite(c6[i]))
            return 0;
    if (!isfinite(c190[0]) || !isfinite(c190[1]) ||
        fabsf(c190[0]) < 1e-6f || fabsf(c190[1]) < 1e-6f ||
        !isfinite(c191[0]) || !isfinite(c191[1]))
        return 0;

    /* Must match full-scene 3D viewport center and valid W-depth scale. */
    if (fabsf(c191[0] - (float)guest_w * 0.5f) > 24.0f ||
        fabsf(c191[1] - (float)guest_h * 0.5f) > 24.0f ||
        fabsf(c190[3]) < 1.0f || !isfinite(c190[3]))
        return 0;

    /* Verify c[3] == c[6] (perspective w = view_z) and non-degenerate orthogonal rows in c[4..6]. */
    float len4_sq = c4[0]*c4[0] + c4[1]*c4[1] + c4[2]*c4[2];
    float len5_sq = c5[0]*c5[0] + c5[1]*c5[1] + c5[2]*c5[2];
    float len6_sq = c6[0]*c6[0] + c6[1]*c6[1] + c6[2]*c6[2];
    if (len4_sq < 1e-4f || len5_sq < 1e-4f || len6_sq < 1e-4f ||
        len4_sq > 1e4f || len5_sq > 1e4f || len6_sq > 1e4f)
        return 0;

    float d36 = fabsf(c3[0] - c6[0]) + fabsf(c3[1] - c6[1]) + fabsf(c3[2] - c6[2]);
    if (d36 > 0.08f * sqrtf(len6_sq) ||
        fabsf(c3[3] - c6[3]) > 0.08f * fmaxf(1.0f, fabsf(c6[3])))
        return 0;

    /* Extract focal scale fx, fy from c[0] = fx*c[4] and c[1] = fy*c[5]. */
    float fx = (c0[0]*c4[0] + c0[1]*c4[1] + c0[2]*c4[2]) / len4_sq;
    float fy = (c1[0]*c5[0] + c1[1]*c5[1] + c1[2]*c5[2]) / len5_sq;
    if (!isfinite(fx) || !isfinite(fy) || fabsf(fx) < 40.0f || fabsf(fy) < 40.0f)
        return 0;

    /* Verify c[0] is colinear with c[4] (rejects skewed/UI matrices). */
    float err_x = fabsf(c0[0] - fx*c4[0]) + fabsf(c0[1] - fx*c4[1]) + fabsf(c0[2] - fx*c4[2]);
    float err_y = fabsf(c1[0] - fy*c5[0]) + fabsf(c1[1] - fy*c5[1]) + fabsf(c1[2] - fy*c5[2]);
    float x_translation = fx * c4[3], y_translation = fy * c5[3];
    if (!isfinite(err_x) || !isfinite(err_y) || !isfinite(x_translation) || !isfinite(y_translation) ||
        err_x > 2.5f * fabsf(fx) * 0.02f + 0.5f || err_y > 2.5f * fabsf(fy) * 0.02f + 0.5f ||
        fabsf(c0[3] - x_translation) > 0.08f * fmaxf(1.0f, fabsf(x_translation)) ||
        fabsf(c1[3] - y_translation) > 0.08f * fmaxf(1.0f, fabsf(y_translation)))
        return 0;

    /* Reject non-finite positions in the declared vertex range before it is
     * staged for an acceleration-structure build, including unused vertices. */
    const uint8_t *vsrc = (const uint8_t *)vbo_buf.contents + pos_off;
    uint64_t phash;
    if (!pos_fingerprint(vsrc, stride, vertex_count, &phash))
        return 0;
    const uint8_t *isrc = index_data;
    size_t index_bytes = (size_t)tri_count * 3u * sizeof(uint16_t);
    uint64_t ihash = index_fingerprint(isrc, index_bytes);

    rt_poll_build_results();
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
            /* A queued build has no reusable structure yet; count those
             * separately as pending reuses rather than cache hits. */
            if (e->blas)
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
        /* A repeated mesh may already have a build queued for this frame.
         * Share that build across instances instead of consuming another slot. */
        for (unsigned i = 0; i < s_pending_build_count; i++) {
            if (s_pending_builds[i].blas_slot == (unsigned)slot) {
                need_build = 0;
                s_rt_pending_reuses++;
                break;
            }
        }
    }

    if (need_build) {
        if (s_pending_build_count >= build_budget) {
            s_rt_build_limit_drops++;
            if (positions_in_view) s_rt_deform_build_limit_drops++;
            if (tri_count < 8u) s_rt_small_build_drops++;
            else s_rt_large_build_drops++;
            return 0;
        }
        if (!ensure_ring_slot_free())
            return 0;

        size_t v_bytes = (size_t)vertex_count * 12u;
        size_t i_bytes = (size_t)tri_count * 3u * sizeof(uint16_t);
        size_t v_off = (s_staging_used + 15u) & ~(size_t)15u;
        size_t i_off = (v_off + v_bytes + 15u) & ~(size_t)15u;
        if (i_off + i_bytes > RT_STAGING_BYTES) {
            s_rt_staging_limit_drops++;
            return 0;
        }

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
        pb->positions_in_view = positions_in_view;
    }

    /* Update per-frame camera calibration from the largest rigid mesh.
     * Unit row lengths alone do not rule out a shear. This remains a mesh
     * heuristic, not proof that its object rotation equals the camera's. */
    float dot45 = c4[0]*c5[0] + c4[1]*c5[1] + c4[2]*c5[2];
    float dot46 = c4[0]*c6[0] + c4[1]*c6[1] + c4[2]*c6[2];
    float dot56 = c5[0]*c6[0] + c5[1]*c6[1] + c5[2]*c6[2];
    int is_rigid = (fabsf(len4_sq - 1.0f) < 0.06f &&
                    fabsf(len5_sq - 1.0f) < 0.06f &&
                    fabsf(len6_sq - 1.0f) < 0.06f &&
                    fabsf(dot45) < 0.06f && fabsf(dot46) < 0.06f && fabsf(dot56) < 0.06f);
    if (!s_has_camera || (is_rigid && tri_count > s_cam_best_tris)) {
        s_has_camera = 1;
        if (is_rigid) {
            s_cam_best_tris = tri_count;
            s_cam_light_source_addr = phys_addr;
            s_cam_light_source_mask = ray_mask;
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

    /* Record TLAS instance with Object-to-View transform c[4..6] in MTLPackedFloat4x3 columns. */
    RecordedInstance *ri = &s_frame_insts[s_frame_inst_count++];
    ri->alpha_data = nil;
    ri->alpha_texture = nil;
    ri->alpha_sampler = nil;
    ri->alpha_vertex_count = ri->alpha_triangle_count = ri->alpha_ref = 0;
    ri->blas_slot = (unsigned)slot;
    ri->ray_mask = ray_mask;
    if (positions_in_view) {
        ri->xform.columns[0] = MTLPackedFloat3Make(1, 0, 0);
        ri->xform.columns[1] = MTLPackedFloat3Make(0, 1, 0);
        ri->xform.columns[2] = MTLPackedFloat3Make(0, 0, 1);
        ri->xform.columns[3] = MTLPackedFloat3Make(0, 0, 0);
    } else {
        ri->xform.columns[0] = MTLPackedFloat3Make(c4[0], c5[0], c6[0]);
        ri->xform.columns[1] = MTLPackedFloat3Make(c4[1], c5[1], c6[1]);
        ri->xform.columns[2] = MTLPackedFloat3Make(c4[2], c5[2], c6[2]);
        ri->xform.columns[3] = MTLPackedFloat3Make(c4[3], c5[3], c6[3]);
    }
    return 1;
}

int nv2a_metal_rt_record_draw(id<MTLBuffer> vbo, size_t pos_off, uint32_t stride,
                              uint32_t vertices, id<MTLBuffer> ibo, size_t ibo_off,
                              uint32_t triangles, uint32_t phys_addr, const float *c,
                              uint32_t width, uint32_t height)
{
    return rt_record_draw(vbo, pos_off, stride, vertices, ibo, ibo_off, triangles,
                          phys_addr, c, width, height, 0, 1u);
}

int nv2a_metal_rt_record_view_draw(id<MTLBuffer> vbo, size_t pos_off, uint32_t stride,
                                   uint32_t vertices, id<MTLBuffer> ibo, size_t ibo_off,
                                   uint32_t triangles, uint32_t phys_addr, const float *c,
                                   uint32_t width, uint32_t height)
{
    return rt_record_draw(vbo, pos_off, stride, vertices, ibo, ibo_off, triangles,
                          phys_addr, c, width, height, 1, 2u);
}

int nv2a_metal_rt_record_packed_draw(id<MTLBuffer> vbo, size_t pos_off, uint32_t stride,
                                     uint32_t vertices, id<MTLBuffer> ibo, size_t ibo_off,
                                     uint32_t triangles, uint32_t phys_addr, const float *c,
                                     uint32_t width, uint32_t height)
{
    return rt_record_draw(vbo, pos_off, stride, vertices, ibo, ibo_off, triangles,
                          phys_addr, c, width, height, 0, 4u);
}

int nv2a_metal_rt_alpha_diag_enabled(void)
{
    const char *mode = getenv("RECOMP_RT_TRACE_DIAG");
    return getenv("RECOMP_RT_DIAG_ALPHA_AB") && getenv("RECOMP_RT_DIAG_GEOMETRY_AB") &&
           ((mode && (strcmp(mode, "5") == 0 ||
                      (strcmp(mode, "4") == 0 && getenv("RECOMP_RT_DIAG_ALPHA_SHADOW")))) ||
            ((!mode || !*mode || strcmp(mode, "0") == 0) && getenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW"))) &&
           !(getenv("RECOMP_RT_DIAG_SMALL_AB") && getenv("RECOMP_RT_DIAG_SMALL_MESHES"));
}

int nv2a_metal_rt_attach_alpha_material(const void *varyings, uint32_t vertices,
                                       id<MTLBuffer> indices, size_t index_offset,
                                       uint32_t triangles, id<MTLTexture> texture,
                                       id<MTLSamplerState> sampler, uint32_t alpha_ref)
{
    /* Four floats per vertex: undivided s/t/q and diffuse alpha. The
     * corresponding uint16 triangle indices immediately follow the vertices. */
    if (!s_frame_inst_count || !varyings || !vertices || !triangles || !indices ||
        !indices.contents || !texture || !sampler || alpha_ref > 255 ||
        index_offset > indices.length || (size_t)triangles >
        (indices.length - index_offset) / (3u * sizeof(uint16_t)))
        return 0;
    RecordedInstance *ri = &s_frame_insts[s_frame_inst_count - 1u];
    if (ri->ray_mask != 16u || ri->alpha_data)
        return 0;
    size_t vb = (size_t)vertices * 4u * sizeof(float);
    size_t ib = (size_t)triangles * 3u * sizeof(uint16_t);
    if (vb / (4u * sizeof(float)) != vertices || ib > SIZE_MAX - vb)
        return 0;
    const uint8_t *src = (const uint8_t *)indices.contents + index_offset;
    if (ri->blas_slot >= RT_BLAS_CACHE_SLOTS || !s_blas_cache[ri->blas_slot].valid ||
        s_blas_cache[ri->blas_slot].vertex_count != vertices ||
        s_blas_cache[ri->blas_slot].tri_count != triangles ||
        s_blas_cache[ri->blas_slot].index_hash != index_fingerprint(src, ib))
        return 0;
    for (size_t i = 0; i < (size_t)triangles * 3u; i++) {
        uint16_t index;
        memcpy(&index, src + i * sizeof index, sizeof index);
        if (index >= vertices) return 0;
    }
    id<MTLBuffer> data = [s_rt_device newBufferWithLength:vb + ib options:MTLResourceStorageModeShared];
    if (!data || !data.contents) return 0;
    memcpy(data.contents, varyings, vb);
    memcpy((uint8_t *)data.contents + vb, src, ib);
    ri->alpha_data = data;
    ri->alpha_texture = texture;
    ri->alpha_sampler = sampler;
    ri->alpha_vertex_count = vertices;
    ri->alpha_triangle_count = triangles;
    ri->alpha_ref = alpha_ref;
    return 1;
}

int nv2a_metal_rt_record_alpha_draw(id<MTLBuffer> vbo, size_t pos_off, uint32_t stride,
                                   uint32_t vertices, id<MTLBuffer> ibo, size_t ibo_off,
                                   uint32_t triangles, uint32_t phys_addr, const float *c,
                                   uint32_t width, uint32_t height, int positions_in_view)
{
    return rt_record_draw(vbo, pos_off, stride, vertices, ibo, ibo_off, triangles,
                          phys_addr, c, width, height, positions_in_view, 16u);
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

id<MTLTexture> nv2a_metal_rt_encode_shadows(id<MTLCommandBuffer> cmd,
                                            id<MTLTexture> resolved_depth,
                                            uint32_t host_w,
                                            uint32_t host_h)
{
    @autoreleasepool {
        s_last_reference_mask = nil;
        if (!s_rt_supported || !cmd || !resolved_depth || !s_has_camera || s_frame_inst_count == 0) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }

        unsigned ridx = s_ring_idx;
        if (!ensure_ring_slot_free()) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }
        if (!s_has_camera) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }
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
        NSMutableArray *alpha_resources = [NSMutableArray array];
        int slot_to_list_idx[RT_BLAS_CACHE_SLOTS];
        for (unsigned i = 0; i < RT_BLAS_CACHE_SLOTS; i++)
            slot_to_list_idx[i] = -1;

        MTLAccelerationStructureInstanceDescriptor *idesc =
            (MTLAccelerationStructureInstanceDescriptor *)s_inst_desc_buf[ridx].contents;
        uint32_t *instance_slots = (uint32_t *)s_inst_slot_buf[ridx].contents;
        RtAlphaInstance alpha_instances_by_tlas[RT_MAX_INSTANCES] = {};
        unsigned valid_insts = 0, alpha_instances = 0, alpha_overflow = 0;
        for (unsigned i = 0; i < s_frame_inst_count; i++) {
            unsigned bs = s_frame_insts[i].blas_slot;
            if (bs >= RT_BLAS_CACHE_SLOTS)
                continue;
            id<MTLAccelerationStructure> blas = s_blas_cache[bs].blas;
            if (!blas)
                continue;
            RtAlphaInstance *alpha = &alpha_instances_by_tlas[valid_insts];
            alpha->resource_index = UINT32_MAX;
            if (s_frame_insts[i].alpha_data && alpha_resources.count / 3u < 32u) {
                alpha->resource_index = (uint32_t)(alpha_resources.count / 3u);
                alpha->vertex_count = s_frame_insts[i].alpha_vertex_count;
                alpha->triangle_count = s_frame_insts[i].alpha_triangle_count;
                alpha->alpha_ref = s_frame_insts[i].alpha_ref;
                [alpha_resources addObject:s_frame_insts[i].alpha_data];
                [alpha_resources addObject:s_frame_insts[i].alpha_texture];
                [alpha_resources addObject:s_frame_insts[i].alpha_sampler];
            } else if (s_frame_insts[i].alpha_data) {
                /* The shader treats the UINT32_MAX sentinel as opaque. Keep
                 * earlier supported materials active rather than disabling
                 * the entire alpha path when this bounded table fills. */
                alpha_overflow++;
            }
            int list_idx = slot_to_list_idx[bs];
            if (list_idx < 0) {
                list_idx = (int)inst_blas_list.count;
                slot_to_list_idx[bs] = list_idx;
                [inst_blas_list addObject:blas];
            }
            instance_slots[valid_insts] = bs;
            MTLAccelerationStructureInstanceDescriptor *d = &idesc[valid_insts++];
            d->transformationMatrix = s_frame_insts[i].xform;
            d->options = MTLAccelerationStructureInstanceOptionOpaque;
            d->mask = s_frame_insts[i].ray_mask;
            if (d->mask == 16u) alpha_instances++;
            d->intersectionFunctionTableOffset = 0;
            d->accelerationStructureIndex = (uint32_t)list_idx;
        }

        if (valid_insts == 0 || inst_blas_list.count == 0) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }

        if (alpha_resources.count) {
            if (!s_inst_alpha_buf[ridx])
                s_inst_alpha_buf[ridx] = [s_rt_device newBufferWithLength:RT_MAX_INSTANCES * sizeof(RtAlphaInstance)
                                                                 options:MTLResourceStorageModeShared];
            if (s_inst_alpha_buf[ridx] && s_inst_alpha_buf[ridx].contents) {
                memcpy(s_inst_alpha_buf[ridx].contents, alpha_instances_by_tlas,
                       valid_insts * sizeof(RtAlphaInstance));
            } else {
                /* Preserve the existing opaque rendering if diagnostic
                 * material metadata cannot be allocated. */
                [alpha_resources removeAllObjects];
            }
        }

        unsigned alpha_resource_count = (unsigned)(alpha_resources.count / 3u);
        const char *alpha_mode = getenv("RECOMP_RT_TRACE_DIAG");
        bool alpha_experimental = (!alpha_mode || !*alpha_mode || strcmp(alpha_mode, "0") == 0) &&
                                  getenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW");
        bool alpha_shadow = alpha_experimental || (alpha_mode && strcmp(alpha_mode, "4") == 0 && getenv("RECOMP_RT_DIAG_ALPHA_SHADOW"));
        bool alpha_camera = alpha_mode && strcmp(alpha_mode, "5") == 0 && getenv("RECOMP_RT_DIAG_ALPHA_TRACE");
        id<MTLComputePipelineState> alpha_pipeline = alpha_shadow ? s_alpha_shadow_pso : s_alpha_camera_pso;
        bool alpha_trace = (alpha_shadow || alpha_camera) && nv2a_metal_rt_alpha_diag_enabled() &&
                           alpha_pipeline && s_alpha_argument_encoder && s_inst_alpha_buf[ridx] &&
                           alpha_resource_count > 0 && alpha_resource_count <= 32u;
        if (alpha_trace) {
            if (!s_alpha_argument_buf[ridx])
                s_alpha_argument_buf[ridx] = [s_rt_device newBufferWithLength:s_alpha_argument_encoder.encodedLength
                                                                      options:MTLResourceStorageModeShared];
            if (!s_alpha_argument_buf[ridx]) {
                alpha_trace = false;
            } else {
                [s_alpha_argument_encoder setArgumentBuffer:s_alpha_argument_buf[ridx] offset:0];
                for (unsigned i = 0; i < alpha_resource_count; i++) {
                    [s_alpha_argument_encoder setBuffer:(id<MTLBuffer>)alpha_resources[3u*i] offset:0 atIndex:i];
                    [s_alpha_argument_encoder setTexture:(id<MTLTexture>)alpha_resources[3u*i+1u] atIndex:32u+i];
                    [s_alpha_argument_encoder setSamplerState:(id<MTLSamplerState>)alpha_resources[3u*i+2u] atIndex:64u+i];
                }
            }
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

        /* Prepare outputs before encoding GPU work so allocation failure
         * cannot publish an uninitialized mask or leave untracked work. */
        uint32_t mw = (host_w + 1u) / 2u;
        uint32_t mh = (host_h + 1u) / 2u;
        if (mw < 1u) mw = 1u;
        if (mh < 1u) mh = 1u;
        const char *trace_diag = getenv("RECOMP_RT_TRACE_DIAG");
        int raw_is_output = trace_diag && trace_diag[0] && trace_diag[0] != '0';
        int geometry_ab = getenv("RECOMP_RT_DIAG_GEOMETRY_AB") != NULL;
        if (!nv2a_metal_prepare_mask_pair(s_rt_device, mw, mh, raw_is_output,
                                          &s_raw_mask_ring[ridx], &s_out_mask_ring[ridx]) ||
            (geometry_ab && !nv2a_metal_prepare_mask_pair(s_rt_device, mw, mh, raw_is_output,
                                                          &s_ref_raw_mask_ring[ridx], &s_ref_out_mask_ring[ridx]))) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }

        /* Step 2: Encode BLAS builds + TLAS build on GPU acceleration-structure encoder. */
        id<MTLAccelerationStructureCommandEncoder> as_enc = [cmd accelerationStructureCommandEncoder];
        if (!as_enc) {
            nv2a_metal_rt_reset_frame();
            return nil;
        }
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
        /* Approximate the view direction using the selected rigid mesh. Its
         * object rotation may differ from the camera, so this is a heuristic. */
        simd_float3 light_view = rt_fallback_light_view();

        RtParamsHost params;
        memset(&params, 0, sizeof params);
        params.mask_size[0] = mw;
        params.mask_size[1] = mh;
        params.depth_size[0] = (uint32_t)resolved_depth.width;
        params.depth_size[1] = (uint32_t)resolved_depth.height;
        params.diag[3] = valid_insts;
        params.guest_size[0] = s_cam_guest_w;
        params.guest_size[1] = s_cam_guest_h;
        params.proj_scale[0] = s_cam_proj_scale_x;
        params.proj_scale[1] = s_cam_proj_scale_y;
        params.proj_offset[0] = s_cam_proj_off_x;
        params.proj_offset[1] = s_cam_proj_off_y;
        params.w_to_view_z = s_cam_w_to_view_z;
        params.max_ray_dist = 220.0f; /* Medium-range architectural & contact shadows */
        params.diag[0] = trace_diag && trace_diag[0] && trace_diag[0] != '0'
            ? (trace_diag[0] == '9' ? 9u : trace_diag[0] == '8' ? 8u : trace_diag[0] == '7' ? 7u : trace_diag[0] == '6' ? 6u : trace_diag[0] == '5' ? 5u : trace_diag[0] == '4' ? 4u : trace_diag[0] == '3' ? 3u : trace_diag[0] == '2' ? 2u : 1u) : 0u;
        params.diag[1] = rt_diag_primary_mask(params.diag[0], getenv("RECOMP_RT_DIAG_DEFORM_ONLY"));
        if ((params.diag[0] == 5u || (params.diag[0] == 4u && alpha_shadow) || alpha_experimental) && getenv("RECOMP_RT_DIAG_STAMP"))
            params.diag[2] = (uint32_t)(s_rt_frames + 1u);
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

        /* Keep this control out of the normal shadow path. It deliberately
         * disables local lights so ray direction and range can be isolated. */
        simd_float3 diag_direction;
        float diag_distance;
        if ((params.diag[0] == 1u || params.diag[0] == 3u || params.diag[0] == 4u || params.diag[0] == 6u || params.diag[0] == 7u) &&
            rt_parse_diag_ray(getenv("RECOMP_RT_DIAG_RAY_VIEW"), &diag_direction, &diag_distance)) {
            params.light_dir_meta[0] = diag_direction.x;
            params.light_dir_meta[1] = diag_direction.y;
            params.light_dir_meta[2] = diag_direction.z;
            params.light_dir_meta[3] = 0.0f;
            params.max_ray_dist = diag_distance;
        }
        /* Range-only override preserves the game's per-pixel light selection. */
        if ((params.diag[0] == 1u || params.diag[0] == 3u || params.diag[0] == 4u || params.diag[0] == 6u || params.diag[0] == 7u) &&
            rt_parse_diag_range(getenv("RECOMP_RT_DIAG_RANGE"), &diag_distance))
            params.max_ray_dist = diag_distance;

        id<MTLComputeCommandEncoder> ce = [cmd computeCommandEncoder];
        if (!ce) {
            /* AS work is already in cmd. Keep its resources ring-owned until
             * the caller commits and that command buffer completes. */
            s_ring_cmd[ridx] = cmd;
            s_ring_retained_blas[ridx] = inst_blas_list;
            s_ring_retained_alpha[ridx] = alpha_resources;
            s_ring_idx = (s_ring_idx + 1u) % RT_RING_SLOTS;
            nv2a_metal_rt_reset_frame();
            return nil;
        }
        ce.label = @"Hybrid RT Shadow Trace + Bilateral";

        /* Make every referenced BLAS resident for indirect TLAS traversal. */
        for (id<MTLAccelerationStructure> b in inst_blas_list)
            [ce useResource:b usage:MTLResourceUsageRead];

        MTLSize tg = MTLSizeMake(16, 16, 1);
        MTLSize grid = MTLSizeMake(mw, mh, 1);

        [ce setComputePipelineState:alpha_trace ? alpha_pipeline : s_trace_pso];
        [ce setBytes:&params length:sizeof params atIndex:0];
        [ce setAccelerationStructure:tlas atBufferIndex:1];
        [ce setBuffer:s_inst_slot_buf[ridx] offset:0 atIndex:2];
        if (alpha_trace) {
            [ce setBuffer:s_inst_alpha_buf[ridx] offset:0 atIndex:3];
            [ce setBuffer:s_alpha_argument_buf[ridx] offset:0 atIndex:4];
            for (unsigned i = 0; i < alpha_resource_count; i++) {
                [ce useResource:(id<MTLResource>)alpha_resources[3u*i] usage:MTLResourceUsageRead];
                [ce useResource:(id<MTLResource>)alpha_resources[3u*i+1u] usage:MTLResourceUsageRead];
            }
        }
        [ce setTexture:resolved_depth atIndex:0];
        [ce setTexture:s_raw_mask_ring[ridx] atIndex:1];
        [ce dispatchThreads:grid threadsPerThreadgroup:tg];

        if (!params.diag[0]) {
            [ce memoryBarrierWithScope:MTLBarrierScopeTextures];
            [ce setComputePipelineState:s_bilateral_pso];
            [ce setBytes:&params length:sizeof params atIndex:0];
            [ce setTexture:resolved_depth atIndex:0];
            [ce setTexture:s_raw_mask_ring[ridx] atIndex:1];
            [ce setTexture:s_out_mask_ring[ridx] atIndex:2];
            [ce dispatchThreads:grid threadsPerThreadgroup:tg];
        }

        if (geometry_ab && s_ref_raw_mask_ring[ridx] && s_ref_out_mask_ring[ridx]) {
            /* Same frame; optionally isolate only small meshes while retaining
             * the other experimental instance classes in the reference. */
            bool bias_ab = params.diag[0] == 9u && getenv("RECOMP_RT_DIAG_BIAS_AB");
            params.diag[1] = alpha_trace ? 0u : nv2a_metal_rt_alpha_diag_enabled() ? 0xEFu : bias_ab ? 0u : ((getenv("RECOMP_RT_DIAG_SMALL_AB") &&
                              getenv("RECOMP_RT_DIAG_SMALL_MESHES")) ? 7u : 1u);
            if (params.diag[0] != 5u && !(params.diag[0] == 4u && alpha_shadow) && !alpha_experimental)
                params.diag[2] = bias_ab ? 1u : 0u;
            [ce setComputePipelineState:s_trace_pso];
            [ce setBytes:&params length:sizeof params atIndex:0];
            [ce setTexture:resolved_depth atIndex:0];
            [ce setTexture:s_ref_raw_mask_ring[ridx] atIndex:1];
            [ce dispatchThreads:grid threadsPerThreadgroup:tg];
            if (!params.diag[0]) {
                [ce memoryBarrierWithScope:MTLBarrierScopeTextures];
                [ce setComputePipelineState:s_bilateral_pso];
                [ce setBytes:&params length:sizeof params atIndex:0];
                [ce setTexture:resolved_depth atIndex:0];
                [ce setTexture:s_ref_raw_mask_ring[ridx] atIndex:1];
                [ce setTexture:s_ref_out_mask_ring[ridx] atIndex:2];
                [ce dispatchThreads:grid threadsPerThreadgroup:tg];
            }
            s_last_reference_mask = params.diag[0] ? s_ref_raw_mask_ring[ridx] : s_ref_out_mask_ring[ridx];
        }

        [ce endEncoding];

        s_ring_retained_alpha[ridx] = alpha_resources;

        id<MTLTexture> out_tex = params.diag[0] ? s_raw_mask_ring[ridx] : s_out_mask_ring[ridx];
        unsigned deform_pending_builds = 0;
        for (unsigned i = 0; i < s_pending_build_count; i++)
            deform_pending_builds += s_pending_builds[i].positions_in_view != 0;
        s_ring_build_count[ridx] = 0;
        for (unsigned i = 0; i < s_pending_build_count; i++) {
            unsigned slot = s_pending_builds[i].blas_slot;
            if (slot < RT_BLAS_CACHE_SLOTS && s_blas_cache[slot].blas) {
                RingBuildRef *ref = &s_ring_builds[ridx][s_ring_build_count[ridx]++];
                ref->blas_slot = slot;
                ref->blas = s_blas_cache[slot].blas;
            }
        }
        s_ring_cmd[ridx] = cmd;
        s_ring_retained_blas[ridx] = inst_blas_list;
        s_ring_idx = (s_ring_idx + 1u) % RT_RING_SLOTS;
        s_rt_frames++;
        s_last_frame_stats = {s_rt_frames,
                              s_rt_build_limit_drops - s_frame_build_start,
                              s_rt_staging_limit_drops - s_frame_staging_start,
                              s_rt_instance_limit_drops - s_frame_instance_start,
                              s_rt_deform_build_limit_drops - s_frame_deform_build_start,
                              valid_insts, s_pending_build_count, deform_pending_builds, alpha_instances,
                              (uint32_t)(alpha_resources.count / 3u), alpha_trace ? 1u : 0u, alpha_overflow};

        if ((s_rt_frames == 1 || (s_rt_frames % 300) == 0) && getenv("RECOMP_NV2A_DIAG")) {
            fprintf(stderr,
                    "[NV2A METAL RT] frame=%llu insts=%u unique_blas=%lu mask=%ux%u "
                    "blas_hits=%llu blas_builds=%llu pending_reuses=%llu lights=%u/%u light_view=(%.2f,%.2f,%.2f)\n",
                    (unsigned long long)s_rt_frames, valid_insts,
                    (unsigned long)inst_blas_list.count, mw, mh,
                    (unsigned long long)s_rt_blas_hits,
                    (unsigned long long)s_rt_blas_builds,
                    (unsigned long long)s_rt_pending_reuses,
                    picked, s_frame_light_count,
                    light_view.x, light_view.y, light_view.z);
            fprintf(stderr, "[NV2A RT LIMITS] cumulative build=%llu staging=%llu instances=%llu\n",
                    (unsigned long long)s_rt_build_limit_drops,
                    (unsigned long long)s_rt_staging_limit_drops,
                    (unsigned long long)s_rt_instance_limit_drops);
            fprintf(stderr, "[NV2A RT MESH DROPS] cumulative build_small=%llu build_large=%llu "
                            "instances_small=%llu instances_large=%llu\n",
                    (unsigned long long)s_rt_small_build_drops,
                    (unsigned long long)s_rt_large_build_drops,
                    (unsigned long long)s_rt_small_instance_drops,
                    (unsigned long long)s_rt_large_instance_drops);
            fprintf(stderr, "[NV2A RT CAMERA] selected_tris=%u phys=%08x mask=%u rows=(%.4f,%.4f,%.4f;%.4f,%.4f,%.4f;%.4f,%.4f,%.4f)\n",
                    s_cam_best_tris, s_cam_light_source_addr, s_cam_light_source_mask,
                    s_cam_world_rot_row0.x, s_cam_world_rot_row0.y, s_cam_world_rot_row0.z,
                    s_cam_world_rot_row1.x, s_cam_world_rot_row1.y, s_cam_world_rot_row1.z,
                    s_cam_world_rot_row2.x, s_cam_world_rot_row2.y, s_cam_world_rot_row2.z);
            if (params.diag[0])
                fprintf(stderr, "[NV2A RT TRACE] mode=%u w_to_view_z=%.6f proj=(%.6f,%.6f) depth=%ux%u\n",
                        params.diag[0], params.w_to_view_z,
                        params.proj_scale[0], params.proj_scale[1], params.depth_size[0], params.depth_size[1]);
            if (params.diag[0])
                fprintf(stderr, "[NV2A RT TRACE] ray_view=(%.3f,%.3f,%.3f) range=%.3f active_lights=%.0f primary_mask=%u\n",
                        params.light_dir_meta[0], params.light_dir_meta[1], params.light_dir_meta[2],
                        params.max_ray_dist, params.light_dir_meta[3],
                        rt_diag_primary_mask(params.diag[0], getenv("RECOMP_RT_DIAG_DEFORM_ONLY")));
            if (params.diag[0])
                for (unsigned li = 0; li < (unsigned)params.light_dir_meta[3]; ++li)
                    fprintf(stderr, "[NV2A RT TRACE] light%u=(%.3f,%.3f,%.3f) range=%.3f\n",
                            li, params.lights_view[li][0], params.lights_view[li][1],
                            params.lights_view[li][2], params.lights_view[li][3]);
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

        /* The pending builds were encoded into this command buffer; keep
         * their cache entries when clearing the rest of the frame state. */
        s_pending_build_count = 0;
        nv2a_metal_rt_reset_frame();
        return out_tex;
    }
}

id<MTLTexture> nv2a_metal_rt_reference_mask(void)
{
    return s_last_reference_mask;
}

void nv2a_metal_rt_get_frame_stats(Nv2aRtFrameStats *out)
{
    if (out)
        *out = s_last_frame_stats;
}
