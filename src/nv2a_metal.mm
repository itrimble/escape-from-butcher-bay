/* Native macOS Metal NV2A backend implementing the nv2a_backend.h interface.
 *
 * Architecture:
 *  - True RGBA throughout (BGRA8Unorm / RGBA16Float render targets, native
 *    BC1/BC2/BC3 S3TC textures, zero OpenGL BGRA swizzle or Y-flip hacks).
 *  - Native Metal [0.0, 1.0] NDC depth with Depth32Float_Stencil8 attachments,
 *    MTLDepthClipModeClamp, hardware depth bias, and shadow-volume near-plane
 *    cap protection.
 *  - High-resolution internal rendering (1920x1080 16:9 Hor+ or 1920x1440 4:3,
 *    strictly <= 2048px width for Starbreeze projection stability) + 4x MSAA
 *    (MTLStorageModePrivate + StoreAndMultisampleResolve).
 *  - Full guest mipmap chains + GPU mipmap generation + 16x anisotropic
 *    trilinear MTLSamplerState cache + negative LOD bias.
 *  - Programmable Vertex Pulling (PVP) on 3-slot MTLBuffer rings with 2-way
 *    VBO slice deduplication; coalesced MTLRenderCommandEncoders; asynchronous
 *    MTLVisibilityResultModeCounting occlusion queries.
 *  - Zero-readback GPU-to-GPU present snapshots publishing directly into
 *    CAMetalLayer + MTLFXSpatialScaler (4K) + CAS via metal_present.mm, with
 *    exact guest-resolution downsample readback for headless/dump runs. */

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#include <simd/simd.h>

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern "C" {
#include "nv2a_metal.h"
#include "nv2a_vsh_msl.h"
#include "nv2a_combiner_msl.h"
#include "nv2a_render_config.h"
#include "nv2a_vsh_interp.h"
#include "../d3d/d3d8_swizzle.h"
}
#include "nv2a_vsh_light.h"
#include "nv2a_rt_vsh_geometry.h"
#include "nv2a_metal_seed.h"
#include "nv2a_metal_depth_copy.h"
#include "nv2a_metal_frame_marker.h"
#include "nv2a_metal_present_copy.h"
#include "nv2a_rt_depth_provenance.h"
#include "metal_present.h"
#include "nv2a_glyphs.h"

#ifdef HAVE_NV2A_METAL_RT
#include "nv2a_metal_rt.h"
#endif

extern "C" ptrdiff_t xbox_GetMemoryOffset(void);

/* ── Host-side MSL uniform structs (binary-identical to nv2a_vsh_msl.c) ── */

struct alignas(16) VshAttrDescHost {
    uint32_t offset;
    uint32_t stride;
    uint32_t type;
    uint32_t size;
    simd_float4 imm;
};
static_assert(sizeof(VshAttrDescHost) == 32, "VshAttrDescHost size mismatch");

struct alignas(16) VshUniformsHost {
    simd_float4 c[192];
    simd_float2 surface_size;
    simd_float2 vsh_aa_scale;
    float       vsh_clip_z_offset;
    int32_t     vsh_clip_near_z;
    int32_t     vsh_fog_enable;
    int32_t     vsh_fog_mode;
    simd_float2 vsh_fog_param;
    int32_t     vsh_cube_stage2;
    int32_t     vsh_shadow_volume;
    simd_float2 vsh_tex_scale[4];
    VshAttrDescHost attrs[16];
    simd_float4 ui_params;      /* x: 2D HUD x scale about screen centre */
};
static_assert(offsetof(VshUniformsHost, surface_size) == 3072, "VshUniformsHost offset mismatch");
static_assert(offsetof(VshUniformsHost, attrs) == 3152, "VshUniformsHost attrs offset mismatch");
static_assert(offsetof(VshUniformsHost, ui_params) == 3664, "VshUniformsHost ui_params offset mismatch");
static_assert(sizeof(VshUniformsHost) == 3680, "VshUniformsHost size mismatch");

struct alignas(16) FragUniformsHost {
    simd_float4 rc_c0[8];
    simd_float4 rc_c1[8];
    simd_float4 rc_final_c0;
    simd_float4 rc_final_c1;
    simd_float4 rc_fog_color;
    simd_float2 rc_tex_scale[4];
    simd_float4 rc_border_color[4];
    simd_float4 w_depth_params;
    int32_t     w_depth_cull;
    int32_t     alpha_func;
    int32_t     alpha_ref;
    int32_t     texture_count;
    float       lod_bias;
    int32_t     quantize_8bit;
    int32_t     detail_enable;
    float       detail_strength;
    float       detail_scale;
    float       detail_fade_near;
    float       detail_fade_far;
    int32_t     is_scene_lit;
};
static_assert(offsetof(FragUniformsHost, rc_border_color) == 336, "FragUniformsHost border offset");
static_assert(sizeof(FragUniformsHost) == 464, "FragUniformsHost size mismatch");
static_assert(sizeof(Nv2aAccelVertex) == 168, "Nv2aAccelVertex size mismatch with MSL FlatVertexIn");

/* ── Utility MSL shaders (clear, blit/seed/downsample, depth seed/export) ── */

static NSString *const kUtilShaderSource = @R"(
#include <metal_stdlib>
using namespace metal;

struct UtilVOut {
    float4 pos [[position]];
    float2 uv;
};

struct ClearParams {
    float4 color;
    float  depth;
    float  pad[3];
};

struct BlitParams {
    float2 uv_min;
    float2 uv_max;
};

vertex UtilVOut util_quad_vs(uint vid [[vertex_id]]) {
    UtilVOut o;
    float2 p = float2((vid == 1) ? 3.0f : -1.0f,
                      (vid == 2) ? -3.0f : 1.0f);
    o.pos = float4(p, 0.0f, 1.0f);
    o.uv  = float2((p.x + 1.0f) * 0.5f, (1.0f - p.y) * 0.5f);
    return o;
}

vertex UtilVOut util_rect_vs(uint vid [[vertex_id]],
                             constant float4 &rect [[buffer(0)]]) {
    /* rect = (ndc_x0, ndc_y0, ndc_x1, ndc_y1) */
    UtilVOut o;
    float2 corner = float2((vid == 1 || vid == 3 || vid == 4) ? 1.0f : 0.0f,
                           (vid == 2 || vid == 4 || vid == 5) ? 1.0f : 0.0f);
    float2 p = mix(rect.xy, rect.zw, corner);
    o.pos = float4(p, 0.0f, 1.0f);
    o.uv  = corner;
    return o;
}

fragment float4 util_clear_color_fs(UtilVOut in [[stage_in]],
                                    constant ClearParams &u [[buffer(0)]]) {
    return u.color;
}

struct ClearDepthOut {
    float4 color [[color(0)]];
    float  depth [[depth(any)]];
};

fragment ClearDepthOut util_clear_depth_fs(UtilVOut in [[stage_in]],
                                           constant ClearParams &u [[buffer(0)]]) {
    ClearDepthOut o;
    o.color = u.color;
    o.depth = u.depth;
    return o;
}

fragment float4 util_blit_fs(UtilVOut in [[stage_in]],
                             constant BlitParams &u [[buffer(0)]],
                             texture2d<float> src [[texture(0)]],
                             sampler samp [[sampler(0)]]) {
    float2 uv = mix(u.uv_min, u.uv_max, in.uv);
    return clamp(src.sample(samp, uv), 0.0f, 1.0f);
}

struct DepthSeedOut {
    float depth [[depth(any)]];
};

fragment DepthSeedOut util_depth_seed_fs(UtilVOut in [[stage_in]],
                                         texture2d<float> src [[texture(0)]],
                                         sampler samp [[sampler(0)]]) {
    DepthSeedOut o;
    float z = src.sample(samp, in.uv).r;
    o.depth = isnan(z) ? 0.0f : clamp(z * (1.0f / 16777215.0f), 0.0f, 1.0f);
    return o;
}

fragment float util_depth_export_fs(UtilVOut in [[stage_in]],
                                    depth2d<float> src [[texture(0)]],
                                    sampler samp [[sampler(0)]]) {
    float d = src.sample(samp, in.uv);
    return clamp(d, 0.0f, 1.0f) * 16777215.0f;
}
)";

/* ── Constants & Core State ── */

enum {
    RING_SLOTS = 3,
    VBO_RING_BYTES = 32 << 20,
    IBO_RING_BYTES = 4 << 20,
    UNI_RING_BYTES = 16 << 20,
    VSH_MAX_SLICE = 8192,
    VSH_VBO_CACHE_SLOTS = 4096,
    VSH_VBO_CACHE_MAX_BYTES = 1 << 20,
    COLOR_TARGETS = 16,
    DEPTH_TARGETS = 8,
    ZBUF_W = 1280,
    ZBUF_H = 1024,
    TEXTURE_CACHE_SLOTS = 2048,
    TEXTURE_CACHE_LIVE = 1536,
    VSH_CACHE_SLOTS = 128,
    PSH_CACHE_SLOTS = 256,
    PSO_CACHE_SLOTS = 2048,
    DSS_CACHE_SLOTS = 512,
    SAMPLER_CACHE_SLOTS = 128,
    VIS_SLOTS = 4096,
    VIS_REPORT_RING = 256,
    SNAP_RING_SLOTS = 4,
};

struct NvRect {
    unsigned left, bottom, right, top;
};

struct ColorTarget {
    Nv2aSurface    surface;
    id<MTLTexture> tex;        /* single-sample resolved (or direct when msaa=1) */
    id<MTLTexture> msaa_tex;   /* non-nil when sample_count > 1 */
    unsigned       guest_w, guest_h;
    unsigned       host_w, host_h;
    unsigned       sample_count;
    MTLPixelFormat format;
    int            is_hdr;
    NvRect         valid, dirty, dirty_probe;
    int            has_valid, has_dirty;
    uint64_t       guest_hash;
    uint64_t       dirty_guest_hash;
    uint32_t       hash_epoch;
    unsigned       serial;
    uint64_t       last_used;
    int            in_use;
};

struct DepthTarget {
    float         *zbuf;
    uint8_t       *stencil;
    id<MTLTexture> tex;        /* single-sample Depth32Float_Stencil8 (resolved) */
    id<MTLTexture> msaa_tex;   /* non-nil when sample_count > 1 */
    unsigned       guest_w, guest_h;
    unsigned       host_w, host_h;
    unsigned       sample_count;
    NvRect         valid, dirty;
    int            has_valid, has_dirty;
    uint64_t       last_used;
    int            in_use;
    uint64_t       diag_draw_seq, diag_clear_seq;
    double         diag_clear_depth;
    int            diag_clear_full;
    ColorTarget   *diag_draw_target;
    uint32_t       diag_draw_count, diag_draw_flags, diag_draw_func;
    NvRect         diag_draw_rect;
};

struct TextureEntry {
    Nv2aTexture    descriptor;
    id<MTLTexture> tex;        /* actual texture (or swizzle view for 0x1E) */
    id<MTLTexture> base_tex;   /* backing allocation when tex is a swizzle view */
    uint64_t       hash;
    uint64_t       last_used;
    size_t         bytes;
    uint32_t       epoch;
    int            is_cube;
    int            has_mips;
    int            glyph_id;
    int            valid;
};

struct TexRangeEntry {
    uint32_t base, end, pal;
    uint16_t slot, pad;
};

struct VshShaderEntry {
    int            valid;
    uint32_t       shader_id;
    uint64_t       hash;
    uint16_t       input_mask;
    int            light_const_reg;
    int            rt_relative_constants;
    id<MTLFunction> fn;
    uint64_t       last_used;
};

struct PshShaderEntry {
    int            valid;
    uint32_t       shader_id;
    int            has_combiner;
    int            w_depth;
    int            early_z;
    Nv2aCombiner   key;
    uint8_t        stage_mode[4];
    uint8_t        border_mask;
    uint32_t       clip_plane_mode;
    id<MTLFunction> fn;
    uint64_t       last_used;
};

struct PsoKey {
    uint32_t vsh_id;
    uint32_t psh_id;
    uint32_t color_fmt;
    uint32_t depth_fmt;
    uint8_t  sample_count;
    uint8_t  color_mask;
    uint8_t  blend_enable;
    uint8_t  src_rgb;
    uint8_t  dst_rgb;
    uint8_t  src_a;
    uint8_t  dst_a;
    uint8_t  op_rgb;
    uint8_t  op_a;
    uint8_t  pad[3];
};

struct PsoEntry {
    int                        valid;
    PsoKey                     key;
    id<MTLRenderPipelineState> pso;
    uint64_t                   last_used;
};

struct DssKey {
    uint8_t  depth_test;
    uint8_t  depth_func;
    uint8_t  depth_write;
    uint8_t  stencil_enable;
    uint8_t  stencil_func;
    uint8_t  stencil_rmask;
    uint8_t  stencil_wmask;
    uint8_t  stencil_fail;
    uint8_t  stencil_zfail;
    uint8_t  stencil_zpass;
};

struct DssEntry {
    int                       valid;
    DssKey                    key;
    id<MTLDepthStencilState>  dss;
};

struct SamplerKey {
    uint8_t linear;
    uint8_t has_mips;
    uint8_t addr_u;
    uint8_t addr_v;
    uint8_t aniso;
    uint8_t is_cube;
};

struct SamplerEntry {
    int                 valid;
    SamplerKey          key;
    id<MTLSamplerState> samp;
};

struct VshVboCacheEntry {
    uint32_t addr;
    uint32_t bytes;
    uint32_t ring_gen;
    uint32_t pad;
    uint64_t hash;
    size_t   vbo_off;
};

struct PendingVisReport {
    uint32_t guest_va;
    uint64_t stamp;
    uint32_t cpu_count;
    uint32_t clear_gen;
    uint32_t slot_first;
    uint32_t slot_count;
    uint64_t cmd_seq;
    id<MTLCommandBuffer> cmd_ref;
};

/* ── Global Backend State (single-threaded on NV2A executor thread) ── */

static int s_initialized = 0;
static id<MTLDevice>       s_device = nil;
static id<MTLCommandQueue> s_queue = nil;
static id<MTLCommandBuffer> s_cmd = nil;
static id<MTLCommandBuffer> s_last_committed_cmd = nil;
static id<MTLRenderCommandEncoder> s_enc = nil;
static ColorTarget *s_enc_color = NULL;
static DepthTarget *s_enc_depth = NULL;
static uint64_t s_cmd_next_seq = 1;
static uint64_t s_cmd_committed_seq = 0;
static volatile uint64_t s_cmd_completed_seq = 0;
static int s_supports_depth_resolve = 0;

/* Ring buffers */
static id<MTLBuffer> s_vbo_ring[RING_SLOTS];
static id<MTLCommandBuffer> s_vbo_cmd[RING_SLOTS];
static unsigned s_vbo_idx = 0;
static size_t s_vbo_used = 0;
static uint32_t s_vbo_gen = 1;

static id<MTLBuffer> s_ibo_ring[RING_SLOTS];
static id<MTLCommandBuffer> s_ibo_cmd[RING_SLOTS];
static unsigned s_ibo_idx = 0;
static size_t s_ibo_used = 0;

static id<MTLBuffer> s_uni_ring[RING_SLOTS];
static id<MTLCommandBuffer> s_uni_cmd[RING_SLOTS];
static unsigned s_uni_idx = 0;
static size_t s_uni_used = 0;

static VshVboCacheEntry s_vbo_cache[VSH_VBO_CACHE_SLOTS];
static unsigned s_vbo_victim = 0;

/* Utility pipelines & dummy resources */
static id<MTLFunction> s_flat_vsh_fn = nil;
static id<MTLFunction> s_util_quad_vs = nil;
static id<MTLFunction> s_util_rect_vs = nil;
static id<MTLFunction> s_util_clear_color_fs = nil;
static id<MTLFunction> s_util_clear_depth_fs = nil;
static id<MTLFunction> s_util_blit_fs = nil;
static id<MTLFunction> s_util_depth_seed_fs = nil;
static id<MTLFunction> s_util_depth_export_fs = nil;
static id<MTLSamplerState> s_util_linear_samp = nil;
static id<MTLSamplerState> s_util_nearest_samp = nil;
static id<MTLTexture> s_dummy_2d = nil;
static id<MTLTexture> s_dummy_cube = nil;

/* Utility PSO caches (small, keyed by format + msaa + mask) */
struct UtilPsoKey {
    uint8_t  kind; /* 0=clear_color, 1=clear_depth, 2=blit, 3=depth_seed, 4=depth_export */
    uint8_t  sample_count;
    uint8_t  color_mask;
    uint8_t  has_depth;
    uint32_t color_fmt;
};
struct UtilPsoEntry {
    int valid;
    UtilPsoKey key;
    id<MTLRenderPipelineState> pso;
};
static UtilPsoEntry s_util_psos[128];

/* Targets & Caches */
static ColorTarget s_color_targets[COLOR_TARGETS];
static DepthTarget s_depth_targets[DEPTH_TARGETS];
static uint64_t s_target_clock = 0;
static uint64_t s_depth_clock = 0;
static ColorTarget *s_last_scene_target = NULL;
static DepthTarget *s_last_scene_depth = NULL;
static Nv2aRtDepthSelection s_last_scene_depth_selection;
static uint64_t s_rt_depth_diag_seq = 0;
static Nv2aRtDepthProvenance s_rt_depth_provenance;
static Nv2aRtDepthProvenance s_rt_saved_depth_provenance;
static int rt_depth_provenance_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RECOMP_RT_DEPTH_PROVENANCE") != NULL;
    return enabled;
}
/* Match the existing OpenGL diagnostic; never change the default stencil path. */
static int metal_diag_no_stencil(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        enabled = getenv("RECOMP_NV2A_DIAG_NO_STENCIL") != NULL;
        if (enabled)
            fprintf(stderr, "[NV2A METAL] diagnostic: stencil disabled\n");
    }
    return enabled;
}
static id<MTLTexture> s_rt_diag_saved_depth = nil;
static Nv2aRtDepthSnapshotGuard s_rt_depth_snapshot;
static unsigned s_rt_diag_opaque_draws = 0;
static DepthTarget *s_rt_diag_opaque_depth = NULL;
static ColorTarget *s_rt_diag_opaque_target = NULL;
static id<MTLTexture> s_rt_diag_opaque_depth_texture = nil;

/* A clear or CPU seed also invalidates the earlier opaque-scene marker: a
 * later postprocess quad must not save that newly cleared/seeded depth as if
 * it still contained the prior scene. */
static void rt_depth_forget_replaced_scene(DepthTarget *dt)
{
    if (dt && s_last_scene_depth == dt)
        s_last_scene_depth = NULL;
    nv2a_rt_depth_selection_invalidate(&s_last_scene_depth_selection, dt);
    nv2a_rt_depth_snapshot_invalidate(&s_rt_depth_snapshot, dt);
    if (s_rt_depth_provenance.depth_target == dt)
        nv2a_rt_depth_provenance_reset(&s_rt_depth_provenance);
    if (dt && s_rt_diag_opaque_depth == dt) {
        s_rt_diag_opaque_draws = 0;
        s_rt_diag_opaque_depth = NULL;
        s_rt_diag_opaque_depth_texture = nil;
        s_rt_diag_opaque_target = NULL;
    }
}
#ifdef HAVE_NV2A_METAL_RT
/* Dump each recorded or conservatively skipped program once to investigate
 * whether raw RT positions match the vertex shader's position calculation. */
static void rt_diag_record_program(const Nv2aVshProgramInfo *prog, uint32_t triangles, int recorded)
{
    static int enabled = -1;
    static struct { uint64_t hash; int recorded; } seen[128];
    static unsigned count = 0;
    if (enabled < 0)
        enabled = getenv("RECOMP_RT_VSH_DIAG") != NULL;
    if (!enabled || !prog)
        return;
    for (unsigned i = 0; i < count; i++)
        if (seen[i].hash == prog->hash && seen[i].recorded == recorded)
            return;
    if (count == sizeof seen / sizeof seen[0])
        return;
    seen[count].hash = prog->hash;
    seen[count++].recorded = recorded;
    fprintf(stderr, "[RT VSH] hash=%016llx inputs=%04x triangles=%u instructions=%u recorded=%d\n",
            (unsigned long long)prog->hash, (unsigned)prog->input_mask,
            triangles, prog->count, recorded);
    for (uint32_t i = 0; i < prog->count && i < NV2A_VSH_SLOTS; i++)
        fprintf(stderr, "[RT VSH] %03u %08x %08x %08x %08x\n", i,
                prog->words[i][0], prog->words[i][1], prog->words[i][2], prog->words[i][3]);
}

/* The A/B tag identifies geometry, not the fragment alpha calculation. Keep
 * a bounded, opt-in inventory of the raster state for eligible alpha draws,
 * including whether recording succeeded, to guide material implementation. */
static void rt_diag_alpha_material(const Nv2aVshProgramInfo *prog,
                                   const Nv2aRenderState *state,
                                   const Nv2aAccelTexture *textures,
                                   unsigned texture_count, int recorded)
{
    struct Key {
        uint64_t vsh_hash;
        uint32_t input_mask, alpha_func, alpha_ref, texture_count, has_combiner, recorded;
        Nv2aCombiner rc;
        uint8_t stage_mode[4], border_mask;
        uint32_t clip_plane_mode;
        float fog_color[4], tex_scale[4][2], border_color[4][4];
        Nv2aTexture texture[4];
    };
    static Key seen[64];
    static unsigned count;
    static int overflow_reported;
    static int enabled = -1;
    if (enabled < 0)
        enabled = getenv("RECOMP_RT_ALPHA_MATERIAL_DIAG") != NULL;
    if (!enabled || !prog || !state || texture_count > 4 || (texture_count && !textures))
        return;
    Key key = {};
    key.vsh_hash = prog->hash;
    key.input_mask = prog->input_mask;
    key.alpha_func = state->alpha_func;
    key.alpha_ref = state->alpha_ref & 255u;
    key.texture_count = texture_count;
    key.recorded = recorded != 0;
    if (state->combiner) {
        key.has_combiner = 1;
        key.rc = state->combiner->rc;
        memcpy(key.stage_mode, state->combiner->stage_mode, sizeof key.stage_mode);
        key.border_mask = state->combiner->border_mask;
        key.clip_plane_mode = state->combiner->clip_plane_mode;
        memcpy(key.fog_color, state->combiner->fog_color, sizeof key.fog_color);
        memcpy(key.tex_scale, state->combiner->tex_scale, sizeof key.tex_scale);
        memcpy(key.border_color, state->combiner->border_color, sizeof key.border_color);
    }
    for (unsigned i = 0; i < texture_count; i++)
        key.texture[i] = textures[i].texture;
    for (unsigned i = 0; i < count; i++)
        if (memcmp(&seen[i], &key, sizeof key) == 0)
            return;
    if (count == sizeof seen / sizeof seen[0]) {
        if (!overflow_reported) {
            overflow_reported = 1;
            fprintf(stderr, "[RT ALPHA MATERIAL] inventory limit reached; later materials omitted\n");
        }
        return;
    }
    seen[count++] = key;
    fprintf(stderr, "[RT ALPHA MATERIAL] vsh=%016llx inputs=%04x func=%u ref=%u textures=%u combiner=%u recorded=%u modes=%u,%u,%u,%u border=%02x clip=%08x\n",
            (unsigned long long)key.vsh_hash, key.input_mask, key.alpha_func, key.alpha_ref,
            key.texture_count, key.has_combiner, key.recorded, key.stage_mode[0], key.stage_mode[1],
            key.stage_mode[2], key.stage_mode[3], key.border_mask, key.clip_plane_mode);
    if (key.has_combiner) {
        fprintf(stderr, "[RT ALPHA MATERIAL] control=%08x stage_program=%08x dot=%08x other=%08x final=%08x,%08x constants=%08x,%08x\n",
                key.rc.control, key.rc.stage_program, key.rc.dot_rgbmapping, key.rc.other_stage_input,
                key.rc.final0, key.rc.final1, key.rc.final_c0, key.rc.final_c1);
        for (unsigned i = 0; i < 8; i++)
            fprintf(stderr, "[RT ALPHA MATERIAL] stage=%u color=%08x,%08x alpha=%08x,%08x factors=%08x,%08x\n",
                    i, key.rc.color_icw[i], key.rc.color_ocw[i], key.rc.alpha_icw[i],
                    key.rc.alpha_ocw[i], key.rc.factor0[i], key.rc.factor1[i]);
        fprintf(stderr, "[RT ALPHA MATERIAL] fog=%g,%g,%g,%g\n", key.fog_color[0], key.fog_color[1],
                key.fog_color[2], key.fog_color[3]);
        for (unsigned i = 0; i < 4; i++)
            fprintf(stderr, "[RT ALPHA MATERIAL] mapping=%u scale=%g,%g border=%g,%g,%g,%g\n",
                    i, key.tex_scale[i][0], key.tex_scale[i][1], key.border_color[i][0],
                    key.border_color[i][1], key.border_color[i][2], key.border_color[i][3]);
    }
    for (unsigned i = 0; i < texture_count; i++) {
        const Nv2aTexture *t = &key.texture[i];
        fprintf(stderr, "[RT ALPHA MATERIAL] texture=%u offset=%08x size=%ux%u format=%08x pitch=%u wrap=%u,%u levels=%u filter=%08x palette=%08x face_stride=%u\n",
                i, t->offset, t->width, t->height, t->color, t->pitch, t->addr_u, t->addr_v,
                t->levels, t->filter, t->palette, t->face_stride);
    }
}
#endif
struct RtDepthEvent {
    char kind;
    unsigned slot, count, flags, func, color;
    NvRect rect;
};
static RtDepthEvent s_rt_depth_history[128];
static unsigned s_rt_depth_history_count = 0;

static int rt_depth_history_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RECOMP_RT_DEPTH_HISTORY") != NULL;
    return enabled;
}

static void rt_depth_history(char kind, DepthTarget *dt, ColorTarget *color,
                             unsigned count, unsigned flags, unsigned func, NvRect rect)
{
    if (!rt_depth_history_enabled() || !dt) return;
    RtDepthEvent &event = s_rt_depth_history[s_rt_depth_history_count++ % 128u];
    event = {kind, (unsigned)(dt - s_depth_targets), count, flags, func,
             color ? color->surface.color_va : 0, rect};
}

static int rt_depth_diag_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *value = getenv("RECOMP_RT_TRACE_DIAG");
        enabled = value && value[0] && value[0] != '0';
    }
    return enabled;
}

static TextureEntry s_tex_cache[TEXTURE_CACHE_SLOTS];
static TexRangeEntry s_tex_ranges[TEXTURE_CACHE_SLOTS];
static unsigned s_tex_range_count = 0;
static unsigned s_tex_cache_live = 0;
static uint32_t s_tex_min_addr = 0xFFFFFFFFu, s_tex_max_addr = 0;
static uint32_t s_tex_local_epoch = 0;
static uint64_t s_tex_clock = 0;

static VshShaderEntry s_vsh_cache[VSH_CACHE_SLOTS];
static VshShaderEntry *s_vsh_mru = NULL;
static uint32_t s_vsh_next_id = 1;
static uint64_t s_vsh_clock = 0;

static PshShaderEntry s_psh_cache[PSH_CACHE_SLOTS];
static uint32_t s_psh_next_id = 1;
static uint64_t s_psh_clock = 0;

extern "C" void efbb_present_probe(uint32_t *vsh, uint32_t *psh, uint32_t *frame_lights,
                        uint32_t *light_peak, uint64_t *light_accepted,
                        uint64_t *light_candidates, uint64_t *rt_frames)
{
    Nv2aLightProbe lights;

    if (vsh)
        *vsh = s_vsh_next_id > 0u ? s_vsh_next_id - 1u : 0u;
    if (psh)
        *psh = s_psh_next_id > 0u ? s_psh_next_id - 1u : 0u;
    memset(&lights, 0, sizeof lights);
#ifdef HAVE_NV2A_METAL_RT
    nv2a_metal_rt_light_probe(&lights);
#endif
    if (frame_lights)
        *frame_lights = lights.frame_lights;
    if (light_peak)
        *light_peak = lights.light_peak;
    if (light_accepted)
        *light_accepted = lights.accepted;
    if (light_candidates)
        *light_candidates = lights.candidates;
    if (rt_frames)
        *rt_frames = lights.rt_frames;
}

static PsoEntry s_pso_cache[PSO_CACHE_SLOTS];
static uint64_t s_pso_clock = 0;

static DssEntry s_dss_cache[DSS_CACHE_SLOTS];
static SamplerEntry s_sampler_cache[SAMPLER_CACHE_SLOTS];

/* Visibility counting */
static id<MTLBuffer> s_vis_buf = nil;
static uint32_t s_vis_slot_tail = 0;
static uint32_t s_vis_cur_first = 0;
static uint32_t s_vis_cur_count = 0;
static PendingVisReport s_vis_reports[VIS_REPORT_RING];
static uint32_t s_vis_rep_head = 0, s_vis_rep_tail = 0;
static uint32_t s_vis_clear_gen = 1, s_vis_resolved_gen = 0, s_vis_resolved_sum = 0;
static uint32_t s_vis_accumulated = 0;
static int s_enc_vis_active = 0;

/* Snapshot textures for self-RT reads. */
static id<MTLTexture> s_snap_ring[4][SNAP_RING_SLOTS];
static unsigned s_snap_next[4];
static id<MTLTexture> s_readback_tex = nil;
static id<MTLTexture> s_depth_export_tex = nil;
static id<MTLBuffer>  s_readback_buf = nil;
static size_t s_readback_buf_cap = 0;

/* Decoders */
static uint32_t *s_decoded_tex = NULL;
static size_t s_decoded_pixels = 0;
static uint32_t *s_swizzle_x = NULL, *s_swizzle_y = NULL;
static unsigned s_swizzle_w = 0, s_swizzle_h = 0;
static uint32_t *s_lut16[4];

/* Counters */
static uint64_t s_draws_vsh = 0, s_draws_flat = 0, s_cube_blend_draws = 0;
static uint64_t s_shadow_vol_draws = 0, s_tex_hits = 0, s_tex_uploads = 0;
static uint64_t s_vbo_hits = 0, s_vbo_misses = 0;
static uint64_t s_scanout_direct = 0, s_scanout_readback = 0;

/* ── Small Helpers ── */

static inline uint64_t hash_bytes(const uint8_t *p, size_t n, uint64_t seed)
{
    const uint64_t k = 0x9E3779B97F4A7C15ull;
    uint64_t a = seed ^ k, b = seed + n, c = ~seed, d = seed * k;
    size_t i = 0;
    for (; i + 32 <= n; i += 32) {
        uint64_t w0, w1, w2, w3;
        memcpy(&w0, p + i, 8); memcpy(&w1, p + i + 8, 8);
        memcpy(&w2, p + i + 16, 8); memcpy(&w3, p + i + 24, 8);
        a = (a ^ w0) * k; a ^= a >> 29;
        b = (b ^ w1) * k; b ^= b >> 29;
        c = (c ^ w2) * k; c ^= c >> 29;
        d = (d ^ w3) * k; d ^= d >> 29;
    }
    uint64_t h = a ^ (b << 1) ^ (c << 2) ^ (d << 3) ^ n;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, p + i, 8);
        h = (h ^ w) * k; h ^= h >> 31;
    }
    for (; i < n; i++)
        h = (h ^ p[i]) * k;
    h ^= h >> 33; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33;
    return h;
}

static inline void rect_union(NvRect *a, NvRect b)
{
    if (b.left < a->left) a->left = b.left;
    if (b.bottom < a->bottom) a->bottom = b.bottom;
    if (b.right > a->right) a->right = b.right;
    if (b.top > a->top) a->top = b.top;
}

static unsigned missing_rectangles(NvRect draw, const NvRect *previous, NvRect out[4])
{
    if (!previous) {
        out[0] = draw;
        return 1;
    }
    NvRect bounds = *previous;
    if (draw.left < bounds.left) bounds.left = draw.left;
    if (draw.bottom < bounds.bottom) bounds.bottom = draw.bottom;
    if (draw.right > bounds.right) bounds.right = draw.right;
    if (draw.top > bounds.top) bounds.top = draw.top;
    unsigned count = 0;
    if (bounds.bottom < previous->bottom)
        out[count++] = (NvRect){bounds.left, bounds.bottom, bounds.right, previous->bottom};
    if (bounds.top > previous->top)
        out[count++] = (NvRect){bounds.left, previous->top, bounds.right, bounds.top};
    if (bounds.left < previous->left)
        out[count++] = (NvRect){bounds.left, previous->bottom, previous->left, previous->top};
    if (bounds.right > previous->right)
        out[count++] = (NvRect){previous->right, previous->bottom, bounds.right, previous->top};
    return count;
}

static inline simd_float4 unpack_rgba_simd(uint32_t argb)
{
    return simd_make_float4((float)((argb >> 16) & 0xFFu) / 255.0f,
                            (float)((argb >>  8) & 0xFFu) / 255.0f,
                            (float)((argb      ) & 0xFFu) / 255.0f,
                            (float)((argb >> 24) & 0xFFu) / 255.0f);
}

static inline bool is_shadow_volume_draw(const Nv2aRenderState *state)
{
    return state->color_mask == 0 &&
           state->stencil_enable != 0 &&
           (state->stencil_write_mask & 0xFFu) != 0 &&
           !state->depth_write &&
           (state->stencil_zfail != 0x1E00u || state->stencil_zpass != 0x1E00u);
}

static inline MTLCompareFunction gl_to_mtl_compare(uint32_t f)
{
    switch (f) {
    case 0x200: return MTLCompareFunctionNever;
    case 0x201: return MTLCompareFunctionLess;
    case 0x202: return MTLCompareFunctionEqual;
    case 0x203: return MTLCompareFunctionLessEqual;
    case 0x204: return MTLCompareFunctionGreater;
    case 0x205: return MTLCompareFunctionNotEqual;
    case 0x206: return MTLCompareFunctionGreaterEqual;
    default:    return MTLCompareFunctionAlways;
    }
}

static inline MTLStencilOperation gl_to_mtl_stencil_op(uint32_t op, int *ok)
{
    switch (op) {
    case 0x0000: return MTLStencilOperationZero;
    case 0x1E00: return MTLStencilOperationKeep;
    case 0x1E01: return MTLStencilOperationReplace;
    case 0x1E02: return MTLStencilOperationIncrementClamp;
    case 0x1E03: return MTLStencilOperationDecrementClamp;
    case 0x150A: return MTLStencilOperationInvert;
    case 0x8507: return MTLStencilOperationIncrementWrap;
    case 0x8508: return MTLStencilOperationDecrementWrap;
    default:
        if (ok) *ok = 0;
        return MTLStencilOperationKeep;
    }
}

static inline MTLBlendFactor gl_to_mtl_blend_factor(uint32_t f, int *ok)
{
    switch (f) {
    case 0x0000: return MTLBlendFactorZero;
    case 0x0001: return MTLBlendFactorOne;
    case 0x0300: return MTLBlendFactorSourceColor;
    case 0x0301: return MTLBlendFactorOneMinusSourceColor;
    case 0x0302: return MTLBlendFactorSourceAlpha;
    case 0x0303: return MTLBlendFactorOneMinusSourceAlpha;
    case 0x0304: return MTLBlendFactorDestinationAlpha;
    case 0x0305: return MTLBlendFactorOneMinusDestinationAlpha;
    case 0x0306: return MTLBlendFactorDestinationColor;
    case 0x0307: return MTLBlendFactorOneMinusDestinationColor;
    case 0x0308: return MTLBlendFactorSourceAlphaSaturated;
    case 0x8001: return MTLBlendFactorBlendColor;
    case 0x8002: return MTLBlendFactorOneMinusBlendColor;
    case 0x8003: return MTLBlendFactorBlendAlpha;
    case 0x8004: return MTLBlendFactorOneMinusBlendAlpha;
    default:
        if (ok) *ok = 0;
        return MTLBlendFactorOne;
    }
}

static inline MTLBlendOperation gl_to_mtl_blend_op(uint32_t eq, int *ok)
{
    switch (eq) {
    case 0x0000:
    case 0x8006: return MTLBlendOperationAdd;
    case 0x800A: return MTLBlendOperationSubtract;
    case 0x800B: return MTLBlendOperationReverseSubtract;
    case 0x8007: return MTLBlendOperationMin;
    case 0x8008: return MTLBlendOperationMax;
    default:
        if (ok) *ok = 0;
        return MTLBlendOperationAdd;
    }
}

static inline MTLColorWriteMask nv2a_to_mtl_color_mask(uint32_t mask)
{
    MTLColorWriteMask m = MTLColorWriteMaskNone;
    if (mask & 0x00010000u) m |= MTLColorWriteMaskRed;
    if (mask & 0x00000100u) m |= MTLColorWriteMaskGreen;
    if (mask & 0x00000001u) m |= MTLColorWriteMaskBlue;
    if (mask & 0x01000000u) m |= MTLColorWriteMaskAlpha;
    return m;
}

static inline MTLColorWriteMask clear_flags_to_mtl_mask(unsigned flags)
{
    MTLColorWriteMask m = MTLColorWriteMaskNone;
    if (flags & 0x10u) m |= MTLColorWriteMaskRed;
    if (flags & 0x20u) m |= MTLColorWriteMaskGreen;
    if (flags & 0x40u) m |= MTLColorWriteMaskBlue;
    if (flags & 0x80u) m |= MTLColorWriteMaskAlpha;
    return m;
}

static inline MTLSamplerAddressMode nv2a_to_mtl_wrap(uint32_t mode)
{
    if (mode == 1) return MTLSamplerAddressModeRepeat;
    if (mode == 2) return MTLSamplerAddressModeMirrorRepeat;
    return MTLSamplerAddressModeClampToEdge;
}

/* Scale a guest-space rect to host-target pixel rect. */
static inline NvRect scale_rect_to_host(NvRect r, unsigned gw, unsigned gh,
                                      unsigned hw, unsigned hh)
{
    if (gw == hw && gh == hh) {
        if (r.right > hw) r.right = hw;
        if (r.top > hh) r.top = hh;
        return r;
    }
    NvRect o;
    o.left   = (unsigned)(((uint64_t)r.left * hw) / gw);
    o.bottom = (unsigned)(((uint64_t)r.bottom * hh) / gh);
    o.right  = (unsigned)(((uint64_t)r.right * hw + gw - 1u) / gw);
    o.top    = (unsigned)(((uint64_t)r.top * hh + gh - 1u) / gh);
    if (o.left > hw) o.left = hw;
    if (o.bottom > hh) o.bottom = hh;
    if (o.right > hw) o.right = hw;
    if (o.top > hh) o.top = hh;
    if (o.right <= o.left && o.left < hw) o.right = o.left + 1u;
    if (o.top <= o.bottom && o.bottom < hh) o.top = o.bottom + 1u;
    return o;
}

/* ── Command Buffer & Render Encoder Management ── */

static void end_active_encoder(void)
{
    if (s_enc) {
        [s_enc endEncoding];
        s_enc = nil;
        s_enc_color = NULL;
        s_enc_depth = NULL;
        s_enc_vis_active = 0;
    }
}

static id<MTLCommandBuffer> ensure_cmd_buffer(void)
{
    if (!s_cmd) {
        s_cmd = [s_queue commandBuffer];
        s_cmd.label = @"EFBB NV2A Frame";
    }
    return s_cmd;
}

/* Experiment: preserve depth before a postprocess quad replaces it. */
static void rt_diag_save_depth_before_quad(DepthTarget *dt, ColorTarget *target, NvRect rect)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = getenv("RECOMP_RT_DIAG_PRESERVE_DEPTH") != NULL;
    if (!enabled || s_rt_depth_snapshot.saved || !s_rt_diag_opaque_draws || !dt || !dt->tex)
        return;
    if (dt->sample_count > 1 && !s_supports_depth_resolve)
        return;
    end_active_encoder();
    if (!s_rt_diag_saved_depth || s_rt_diag_saved_depth.width != dt->host_w ||
        s_rt_diag_saved_depth.height != dt->host_h ||
        s_rt_diag_saved_depth.pixelFormat != dt->tex.pixelFormat) {
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:dt->tex.pixelFormat
                                                                                       width:dt->host_w height:dt->host_h mipmapped:NO];
        desc.usage = MTLTextureUsageShaderRead;
        desc.storageMode = MTLStorageModePrivate;
        s_rt_diag_saved_depth = [s_device newTextureWithDescriptor:desc];
    }
    if (!s_rt_diag_saved_depth)
        return;
    if (!nv2a_metal_copy_resolved_depth(ensure_cmd_buffer(), dt->tex, s_rt_diag_saved_depth))
        return;
    if (rt_depth_provenance_enabled()) {
        nv2a_rt_depth_provenance_reset(&s_rt_saved_depth_provenance);
        if (nv2a_rt_depth_provenance_matches_depth(&s_rt_depth_provenance, dt, (__bridge const void *)dt->tex))
            s_rt_saved_depth_provenance = s_rt_depth_provenance;
    }
    nv2a_rt_depth_snapshot_save(&s_rt_depth_snapshot, dt, dt->tex);
    rt_depth_history('P', dt, target, 2, 0, 0, rect);
}

static id<MTLCommandBuffer> commit_cmd_buffer(int wait_complete)
{
    end_active_encoder();
    if (!s_cmd)
        return nil;
    id<MTLCommandBuffer> cb = s_cmd;
    uint64_t seq = s_cmd_next_seq++;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> _Nonnull completed) {
        CFTimeInterval dt = completed.GPUEndTime - completed.GPUStartTime;
        if (dt > 0.0 && dt < 0.5)
            metal_present_record_scene_gpu_us((uint64_t)(dt * 1e6));
        uint64_t prev = __atomic_load_n(&s_cmd_completed_seq, __ATOMIC_RELAXED);
        while (seq > prev && !__atomic_compare_exchange_n(
                &s_cmd_completed_seq, &prev, seq, 1, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {}
    }];
    [cb commit];
    s_cmd_committed_seq = seq;
    s_last_committed_cmd = cb;
    s_cmd = nil;
    if (wait_complete)
        [cb waitUntilCompleted];
    return cb;
}

/* Bind or reuse the coalesced render command encoder for (target, dt). */
static id<MTLRenderCommandEncoder> begin_scene_encoder(ColorTarget *target, DepthTarget *dt,
                                                       int clear_color, MTLClearColor cc,
                                                       int clear_depth, double cd,
                                                       int clear_stencil, uint32_t cs)
{
    if (s_enc && s_enc_color == target && s_enc_depth == dt &&
        !clear_color && !clear_depth && !clear_stencil) {
        return s_enc;
    }
    end_active_encoder();

    id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
    MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];

    if (target) {
        if (target->sample_count > 1 && target->msaa_tex) {
            rpd.colorAttachments[0].texture = target->msaa_tex;
            rpd.colorAttachments[0].resolveTexture = target->tex;
            rpd.colorAttachments[0].storeAction = MTLStoreActionStoreAndMultisampleResolve;
        } else {
            rpd.colorAttachments[0].texture = target->tex;
            rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
        }
        rpd.colorAttachments[0].loadAction = clear_color ? MTLLoadActionClear : MTLLoadActionLoad;
        if (clear_color)
            rpd.colorAttachments[0].clearColor = cc;
    }

    if (dt) {
        if (dt->sample_count > 1 && dt->msaa_tex) {
            rpd.depthAttachment.texture = dt->msaa_tex;
            if (s_supports_depth_resolve && dt->tex) {
                rpd.depthAttachment.resolveTexture = dt->tex;
                rpd.depthAttachment.depthResolveFilter = MTLMultisampleDepthResolveFilterMin;
                rpd.depthAttachment.storeAction = MTLStoreActionStoreAndMultisampleResolve;
            } else {
                rpd.depthAttachment.storeAction = MTLStoreActionStore;
            }
            rpd.stencilAttachment.texture = dt->msaa_tex;
            rpd.stencilAttachment.storeAction = MTLStoreActionStore;
        } else {
            rpd.depthAttachment.texture = dt->tex;
            rpd.depthAttachment.storeAction = MTLStoreActionStore;
            rpd.stencilAttachment.texture = dt->tex;
            rpd.stencilAttachment.storeAction = MTLStoreActionStore;
        }
        rpd.depthAttachment.loadAction = clear_depth ? MTLLoadActionClear : MTLLoadActionLoad;
        if (clear_depth)
            rpd.depthAttachment.clearDepth = cd;
        rpd.stencilAttachment.loadAction = clear_stencil ? MTLLoadActionClear : MTLLoadActionLoad;
        if (clear_stencil)
            rpd.stencilAttachment.clearStencil = cs;
    }

    rpd.visibilityResultBuffer = s_vis_buf;

    s_enc = [cmd renderCommandEncoderWithDescriptor:rpd];
    s_enc_color = target;
    s_enc_depth = dt;
    s_enc_vis_active = 0;

    if (target) {
        MTLViewport vp = {0.0, 0.0, (double)target->host_w, (double)target->host_h, 0.0, 1.0};
        [s_enc setViewport:vp];
        [s_enc setDepthClipMode:MTLDepthClipModeClamp];
    } else if (dt) {
        MTLViewport vp = {0.0, 0.0, (double)dt->host_w, (double)dt->host_h, 0.0, 1.0};
        [s_enc setViewport:vp];
        [s_enc setDepthClipMode:MTLDepthClipModeClamp];
    }
    return s_enc;
}

/* ── Ring Buffer Allocation (3-slot shared pools, zero mid-frame stalls) ── */

static void wait_ring_cmd(id<MTLCommandBuffer> __strong *slot_cmd)
{
    if (!*slot_cmd)
        return;
    if (*slot_cmd == s_cmd && s_cmd)
        *slot_cmd = commit_cmd_buffer(0);
    if (*slot_cmd && (*slot_cmd).status >= MTLCommandBufferStatusCommitted &&
        (*slot_cmd).status < MTLCommandBufferStatusCompleted) {
        [*slot_cmd waitUntilCompleted];
    }
    *slot_cmd = nil;
}

static void rotate_vbo_ring(void)
{
    s_vbo_cmd[s_vbo_idx] = s_cmd ? s_cmd : s_last_committed_cmd;
    unsigned next = (s_vbo_idx + 1u) % RING_SLOTS;
    wait_ring_cmd(&s_vbo_cmd[next]);
    s_vbo_idx = next;
    s_vbo_used = 0;
    if (++s_vbo_gen == 0) {
        memset(s_vbo_cache, 0, sizeof s_vbo_cache);
        s_vbo_gen = 1;
    }
}

static size_t alloc_vbo_in_ring(size_t bytes, const void *src)
{
    size_t off = (s_vbo_used + 15u) & ~(size_t)15u;
    if (bytes > VBO_RING_BYTES)
        return (size_t)-1;
    if (off + bytes > VBO_RING_BYTES) {
        rotate_vbo_ring();
        off = 0;
    }
    memcpy((uint8_t *)s_vbo_ring[s_vbo_idx].contents + off, src, bytes);
    s_vbo_used = off + bytes;
    return off;
}

static id<MTLBuffer> alloc_ibo(size_t bytes, size_t *out_off, void **out_ptr)
{
    size_t off = (s_ibo_used + 15u) & ~(size_t)15u;
    if (bytes > IBO_RING_BYTES)
        return nil;
    if (off + bytes > IBO_RING_BYTES) {
        s_ibo_cmd[s_ibo_idx] = s_cmd ? s_cmd : s_last_committed_cmd;
        unsigned next = (s_ibo_idx + 1u) % RING_SLOTS;
        wait_ring_cmd(&s_ibo_cmd[next]);
        s_ibo_idx = next;
        off = 0;
    }
    *out_off = off;
    *out_ptr = (uint8_t *)s_ibo_ring[s_ibo_idx].contents + off;
    s_ibo_used = off + bytes;
    return s_ibo_ring[s_ibo_idx];
}

static id<MTLBuffer> alloc_uniform(const void *src, size_t bytes, size_t *out_off)
{
    size_t aligned = (bytes + 255u) & ~(size_t)255u;
    size_t off = (s_uni_used + 255u) & ~(size_t)255u;
    if (aligned > UNI_RING_BYTES)
        return nil;
    if (off + aligned > UNI_RING_BYTES) {
        s_uni_cmd[s_uni_idx] = s_cmd ? s_cmd : s_last_committed_cmd;
        unsigned next = (s_uni_idx + 1u) % RING_SLOTS;
        wait_ring_cmd(&s_uni_cmd[next]);
        s_uni_idx = next;
        off = 0;
    }
    memcpy((uint8_t *)s_uni_ring[s_uni_idx].contents + off, src, bytes);
    *out_off = off;
    s_uni_used = off + aligned;
    return s_uni_ring[s_uni_idx];
}

/* ── Utility PSO & DSS Caches ── */

static id<MTLRenderPipelineState> get_util_pso(const UtilPsoKey &k)
{
    for (unsigned i = 0; i < 128; i++) {
        if (s_util_psos[i].valid && memcmp(&s_util_psos[i].key, &k, sizeof k) == 0)
            return s_util_psos[i].pso;
        if (!s_util_psos[i].valid) {
            MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
            pd.rasterSampleCount = k.sample_count;
            switch (k.kind) {
            case 0:
                pd.vertexFunction = s_util_quad_vs;
                pd.fragmentFunction = s_util_clear_color_fs;
                pd.colorAttachments[0].pixelFormat = (MTLPixelFormat)k.color_fmt;
                pd.colorAttachments[0].writeMask = (MTLColorWriteMask)k.color_mask;
                if (k.has_depth) {
                    pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                    pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                }
                break;
            case 1:
                pd.vertexFunction = s_util_quad_vs;
                pd.fragmentFunction = s_util_clear_depth_fs;
                pd.colorAttachments[0].pixelFormat = (MTLPixelFormat)k.color_fmt;
                pd.colorAttachments[0].writeMask = (MTLColorWriteMask)k.color_mask;
                pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                break;
            case 2:
                pd.vertexFunction = s_util_rect_vs;
                pd.fragmentFunction = s_util_blit_fs;
                pd.colorAttachments[0].pixelFormat = (MTLPixelFormat)k.color_fmt;
                pd.colorAttachments[0].writeMask = MTLColorWriteMaskAll;
                if (k.has_depth) {
                    pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                    pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                }
                break;
            case 3:
                pd.vertexFunction = s_util_rect_vs;
                pd.fragmentFunction = s_util_depth_seed_fs;
                pd.colorAttachments[0].pixelFormat = MTLPixelFormatInvalid;
                pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
                break;
            case 4:
                pd.vertexFunction = s_util_quad_vs;
                pd.fragmentFunction = s_util_depth_export_fs;
                pd.colorAttachments[0].pixelFormat = MTLPixelFormatR32Float;
                break;
            }
            NSError *err = nil;
            id<MTLRenderPipelineState> pso = [s_device newRenderPipelineStateWithDescriptor:pd error:&err];
            if (!pso) {
                fprintf(stderr, "[NV2A METAL] util PSO error (kind=%u): %s\n",
                        k.kind, err ? err.localizedDescription.UTF8String : "unknown");
                return nil;
            }
            s_util_psos[i].valid = 1;
            s_util_psos[i].key = k;
            s_util_psos[i].pso = pso;
            return pso;
        }
    }
    return nil;
}

static id<MTLDepthStencilState> get_dss(const DssKey &k)
{
    uint32_t h = (uint32_t)hash_bytes((const uint8_t *)&k, sizeof k, 0x12345678u);
    unsigned idx = h & (DSS_CACHE_SLOTS - 1u);
    for (unsigned step = 0; step < DSS_CACHE_SLOTS; step++) {
        DssEntry *e = &s_dss_cache[(idx + step) & (DSS_CACHE_SLOTS - 1u)];
        if (e->valid && memcmp(&e->key, &k, sizeof k) == 0)
            return e->dss;
        if (!e->valid) {
            MTLDepthStencilDescriptor *d = [[MTLDepthStencilDescriptor alloc] init];
            d.depthCompareFunction = k.depth_test ? (MTLCompareFunction)k.depth_func : MTLCompareFunctionAlways;
            d.depthWriteEnabled = k.depth_write ? YES : NO;
            if (k.stencil_enable) {
                MTLStencilDescriptor *s = [[MTLStencilDescriptor alloc] init];
                s.stencilCompareFunction = (MTLCompareFunction)k.stencil_func;
                s.readMask = k.stencil_rmask;
                s.writeMask = k.stencil_wmask;
                s.stencilFailureOperation = (MTLStencilOperation)k.stencil_fail;
                s.depthFailureOperation = (MTLStencilOperation)k.stencil_zfail;
                s.depthStencilPassOperation = (MTLStencilOperation)k.stencil_zpass;
                d.frontFaceStencil = s;
                d.backFaceStencil = s;
            }
            e->dss = [s_device newDepthStencilStateWithDescriptor:d];
            e->key = k;
            e->valid = 1;
            return e->dss;
        }
    }
    return nil;
}

static id<MTLSamplerState> get_sampler(int linear, int has_mips, uint32_t addr_u,
                                       uint32_t addr_v, int is_cube)
{
    const Nv2aRenderConfig *cfg = nv2a_render_config_get();
    SamplerKey k;
    k.linear   = linear ? 1 : 0;
    k.has_mips = has_mips ? 1 : 0;
    k.addr_u   = (uint8_t)nv2a_to_mtl_wrap(addr_u);
    k.addr_v   = (uint8_t)nv2a_to_mtl_wrap(addr_v);
    k.is_cube  = is_cube ? 1 : 0;
    k.aniso    = (uint8_t)((linear && has_mips && !is_cube && cfg->max_anisotropy > 1)
                           ? cfg->max_anisotropy : 1);

    for (unsigned i = 0; i < SAMPLER_CACHE_SLOTS; i++) {
        if (s_sampler_cache[i].valid && memcmp(&s_sampler_cache[i].key, &k, sizeof k) == 0)
            return s_sampler_cache[i].samp;
        if (!s_sampler_cache[i].valid) {
            MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
            sd.minFilter = k.linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
            sd.magFilter = k.linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
            sd.mipFilter = k.has_mips
                           ? (k.linear ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNearest)
                           : MTLSamplerMipFilterNotMipmapped;
            sd.sAddressMode = (MTLSamplerAddressMode)k.addr_u;
            sd.tAddressMode = (MTLSamplerAddressMode)k.addr_v;
            sd.rAddressMode = MTLSamplerAddressModeClampToEdge;
            sd.maxAnisotropy = k.aniso;
            s_sampler_cache[i].samp = [s_device newSamplerStateWithDescriptor:sd];
            s_sampler_cache[i].key = k;
            s_sampler_cache[i].valid = 1;
            return s_sampler_cache[i].samp;
        }
    }
    return s_util_linear_samp;
}

/* ── Shader & PSO Caches ── */

/* Per-frame 2D HUD / UI screen-space UV bounds for RT/CAS isolation (zero MSAA spill). */
static MetalUiRect s_ui_rects[METAL_MAX_UI_RECTS];
static uint32_t    s_ui_rect_count = 0;
/* Diagnostic origins do not affect the rectangles sent to the presenter. */
static ColorTarget *s_ui_rect_origins[METAL_MAX_UI_RECTS];
static const void *s_ui_rect_origin_textures[METAL_MAX_UI_RECTS];
static uint32_t s_ui_rect_origin_addresses[METAL_MAX_UI_RECTS];
static unsigned char s_ui_rect_mixed[METAL_MAX_UI_RECTS];
static int rt_ui_history_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RECOMP_RT_UI_HISTORY") != NULL;
    return enabled;
}
#ifdef HAVE_NV2A_METAL_RT
static int         s_rt_inited_once = 0;
#endif

static void record_ui_rect(ColorTarget *target, float x0, float y0, float x1, float y1, float gw, float gh)
{
    if (gw <= 0.0f || gh <= 0.0f || x1 <= x0 || y1 <= y0)
        return;
    float u0 = x0 / gw, v0 = y0 / gh;
    float u1 = x1 / gw, v1 = y1 / gh;
    if (u0 < 0.0f) u0 = 0.0f;
    if (v0 < 0.0f) v0 = 0.0f;
    if (u1 > 1.0f) u1 = 1.0f;
    if (v1 > 1.0f) v1 = 1.0f;
    float area = (u1 - u0) * (v1 - v0);
    /* Ignore degenerate slivers and full-screen post-process washes/fades. */
    if (area < 0.00004f || area > 0.85f)
        return;

    /* Coalesce nearby HUD quads (e.g. consecutive font glyphs / health segments). */
    const float margin = 0.022f;
    for (uint32_t i = 0; i < s_ui_rect_count; i++) {
        MetalUiRect *r = &s_ui_rects[i];
        if (u0 <= r->max_x + margin && u1 >= r->min_x - margin &&
            v0 <= r->max_y + margin && v1 >= r->min_y - margin) {
            float nx0 = fminf(r->min_x, u0), ny0 = fminf(r->min_y, v0);
            float nx1 = fmaxf(r->max_x, u1), ny1 = fmaxf(r->max_y, v1);
            if ((nx1 - nx0) * (ny1 - ny0) <= 0.40f) {
                if (rt_ui_history_enabled() &&
                    (s_ui_rect_origins[i] != target ||
                     s_ui_rect_origin_textures[i] != (__bridge const void *)target->tex))
                    s_ui_rect_mixed[i] = 1;
                r->min_x = nx0; r->min_y = ny0;
                r->max_x = nx1; r->max_y = ny1;
                return;
            }
        }
    }
    if (s_ui_rect_count < METAL_MAX_UI_RECTS) {
        unsigned index = s_ui_rect_count++;
        s_ui_rects[index] = (MetalUiRect){ u0, v0, u1, v1 };
        if (rt_ui_history_enabled()) {
            s_ui_rect_origins[index] = target;
            s_ui_rect_origin_textures[index] = (__bridge const void *)target->tex;
            s_ui_rect_origin_addresses[index] = target->surface.color_va;
            s_ui_rect_mixed[index] = 0;
        }
    }
}

static VshShaderEntry *get_vsh_shader(const Nv2aVshProgramInfo *prog)
{
    if (s_vsh_mru && s_vsh_mru->valid && s_vsh_mru->hash == prog->hash) {
        s_vsh_mru->last_used = ++s_vsh_clock;
        return s_vsh_mru;
    }
    VshShaderEntry *slot = NULL, *oldest = &s_vsh_cache[0];
    for (unsigned i = 0; i < VSH_CACHE_SLOTS; i++) {
        VshShaderEntry *e = &s_vsh_cache[i];
        if (!e->valid) {
            if (!slot) slot = e;
            continue;
        }
        if (e->hash == prog->hash) {
            e->last_used = ++s_vsh_clock;
            s_vsh_mru = e;
            return e;
        }
        if (e->last_used < oldest->last_used)
            oldest = e;
    }
    if (!slot) slot = oldest;
    if (s_vsh_mru == slot) s_vsh_mru = NULL;
    *slot = VshShaderEntry{};
    slot->valid = 1;
    slot->shader_id = s_vsh_next_id++;
    slot->hash = prog->hash;
    slot->input_mask = prog->input_mask;
    slot->light_const_reg = detect_vsh_light_const(prog);
    slot->rt_relative_constants = vsh_reads_relative_constant(prog);
    slot->last_used = ++s_vsh_clock;

    char *src = nv2a_vsh_emit_msl(prog);
    if (!src)
        return slot;

    @autoreleasepool {
        NSString *nsrc = [NSString stringWithUTF8String:src];
        free(src);
        MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
        opts.languageVersion = MTLLanguageVersion3_1;
        opts.mathMode = MTLMathModeFast;
        NSError *err = nil;
        id<MTLLibrary> lib = [s_device newLibraryWithSource:nsrc options:opts error:&err];
        if (!lib) {
            fprintf(stderr, "[NV2A METAL] VSH compile failed hash=%016llx: %s\n",
                    (unsigned long long)prog->hash,
                    err ? err.localizedDescription.UTF8String : "unknown");
            return slot;
        }
        slot->fn = [lib newFunctionWithName:@"vsh_main"];
    }
    s_vsh_mru = slot;
    return slot;
}

static void generic_combiner_key(const Nv2aCombinerProgram *cp, Nv2aCombiner *key, uint32_t *clip)
{
    *key = cp->rc;
    memset(key->factor0, 0, sizeof key->factor0);
    memset(key->factor1, 0, sizeof key->factor1);
    key->final_c0 = key->final_c1 = 0;
    uint32_t n = key->control & 0xFFu;
    for (uint32_t st = n > 8 ? 8 : n; st < 8; st++) {
        key->color_icw[st] = key->alpha_icw[st] = 0;
        key->color_ocw[st] = key->alpha_ocw[st] = 0;
    }
    *clip = 0;
    int has_dot = 0;
    for (unsigned st = 0; st < 4; st++) {
        if (cp->stage_mode[st] == 5)
            *clip |= cp->clip_plane_mode & (0xFu << (st * 4));
        if (cp->stage_mode[st] == 9 || cp->stage_mode[st] == 14 ||
            cp->stage_mode[st] == 17 || cp->stage_mode[st] == 34)
            has_dot = 1;
    }
    if (!has_dot) {
        key->dot_rgbmapping = 0;
        key->other_stage_input = 0;
    }
}

static PshShaderEntry *get_psh_shader(const Nv2aCombinerProgram *cp, int w_depth, int early_z)
{
    Nv2aCombiner key;
    uint32_t clip = 0;
    uint8_t modes[4] = {0, 0, 0, 0};
    uint8_t bmask = cp ? cp->border_mask : 0u;
    int has_cp = cp != NULL;
    memset(&key, 0, sizeof key);
    if (has_cp) {
        generic_combiner_key(cp, &key, &clip);
        memcpy(modes, cp->stage_mode, 4);
    }

    PshShaderEntry *slot = NULL, *oldest = &s_psh_cache[0];
    for (unsigned i = 0; i < PSH_CACHE_SLOTS; i++) {
        PshShaderEntry *e = &s_psh_cache[i];
        if (!e->valid) {
            if (!slot) slot = e;
            continue;
        }
        if (e->has_combiner == has_cp && e->w_depth == w_depth && e->early_z == early_z &&
            e->border_mask == bmask && e->clip_plane_mode == clip &&
            memcmp(e->stage_mode, modes, 4) == 0 && memcmp(&e->key, &key, sizeof key) == 0) {
            e->last_used = ++s_psh_clock;
            return e;
        }
        if (e->last_used < oldest->last_used)
            oldest = e;
    }
    if (!slot) slot = oldest;
    *slot = PshShaderEntry{};
    slot->valid = 1;
    slot->shader_id = s_psh_next_id++;
    slot->has_combiner = has_cp;
    slot->w_depth = w_depth;
    slot->early_z = early_z;
    slot->border_mask = bmask;
    slot->clip_plane_mode = clip;
    slot->key = key;
    memcpy(slot->stage_mode, modes, 4);
    slot->last_used = ++s_psh_clock;

    char *src = nv2a_psh_emit_msl(cp, w_depth, early_z);
    if (!src)
        return slot;

    @autoreleasepool {
        NSString *nsrc = [NSString stringWithUTF8String:src];
        free(src);
        MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
        opts.languageVersion = MTLLanguageVersion3_1;
        opts.mathMode = MTLMathModeFast;
        NSError *err = nil;
        id<MTLLibrary> lib = [s_device newLibraryWithSource:nsrc options:opts error:&err];
        if (!lib) {
            fprintf(stderr, "[NV2A METAL] PSH compile failed (cp=%d wd=%d): %s\n",
                    has_cp, w_depth, err ? err.localizedDescription.UTF8String : "unknown");
            return slot;
        }
        slot->fn = [lib newFunctionWithName:@"psh_main"];
    }
    return slot;
}

static id<MTLRenderPipelineState> get_draw_pso(id<MTLFunction> vfn, id<MTLFunction> ffn,
                                               const PsoKey &k)
{
    uint32_t h = (uint32_t)hash_bytes((const uint8_t *)&k, sizeof k, 0xCAFEBABEu);
    unsigned idx = h & (PSO_CACHE_SLOTS - 1u);
    PsoEntry *oldest = &s_pso_cache[idx];
    for (unsigned step = 0; step < 32; step++) {
        PsoEntry *e = &s_pso_cache[(idx + step) & (PSO_CACHE_SLOTS - 1u)];
        if (e->valid && memcmp(&e->key, &k, sizeof k) == 0) {
            e->last_used = ++s_pso_clock;
            return e->pso;
        }
        if (!e->valid) {
            oldest = e;
            break;
        }
        if (e->last_used < oldest->last_used)
            oldest = e;
    }

    MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
    pd.vertexFunction = vfn;
    pd.fragmentFunction = ffn;
    pd.rasterSampleCount = k.sample_count;
    pd.colorAttachments[0].pixelFormat = (MTLPixelFormat)k.color_fmt;
    pd.colorAttachments[0].writeMask = (MTLColorWriteMask)k.color_mask;
    pd.colorAttachments[0].blendingEnabled = k.blend_enable ? YES : NO;
    if (k.blend_enable) {
        pd.colorAttachments[0].sourceRGBBlendFactor = (MTLBlendFactor)k.src_rgb;
        pd.colorAttachments[0].destinationRGBBlendFactor = (MTLBlendFactor)k.dst_rgb;
        pd.colorAttachments[0].rgbBlendOperation = (MTLBlendOperation)k.op_rgb;
        pd.colorAttachments[0].sourceAlphaBlendFactor = (MTLBlendFactor)k.src_a;
        pd.colorAttachments[0].destinationAlphaBlendFactor = (MTLBlendFactor)k.dst_a;
        pd.colorAttachments[0].alphaBlendOperation = (MTLBlendOperation)k.op_a;
    }
    if (k.depth_fmt != MTLPixelFormatInvalid) {
        pd.depthAttachmentPixelFormat = (MTLPixelFormat)k.depth_fmt;
        pd.stencilAttachmentPixelFormat = (MTLPixelFormat)k.depth_fmt;
    }

    NSError *err = nil;
    id<MTLRenderPipelineState> pso = [s_device newRenderPipelineStateWithDescriptor:pd error:&err];
    if (!pso) {
        fprintf(stderr, "[NV2A METAL] draw PSO error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");
        return nil;
    }
    oldest->valid = 1;
    oldest->key = k;
    oldest->pso = pso;
    oldest->last_used = ++s_pso_clock;
    return pso;
}

/* ── Texture Decoding, Mipmap Chains & Cache ── */

static size_t texture_source_bytes_level(uint32_t fmt, unsigned w, unsigned h, unsigned pitch)
{
    size_t row;
    switch (fmt) {
    case 0x0C: case 0x0E: case 0x0F:
        return (size_t)((w + 3u) / 4u) * ((h + 3u) / 4u) * (fmt == 0x0C ? 8u : 16u);
    case 0x00: case 0x0B: case 0x19:
    case 0x02: case 0x03: case 0x04: case 0x05:
    case 0x06: case 0x07:
        if ((w & (w - 1u)) || (h & (h - 1u)))
            return 0;
        return (size_t)w * h * ((fmt == 0x06 || fmt == 0x07) ? 4u
                                : (fmt >= 0x02 && fmt <= 0x05) ? 2u : 1u);
    case 0x12: case 0x1E:
        row = (size_t)w * 4u;
        break;
    case 0x10: case 0x11: case 0x1C: case 0x1D:
        row = (size_t)w * 2u;
        break;
    case 0x24: case 0x25:
        row = ((size_t)(w + 1u) & ~(size_t)1u) * 2u;
        break;
    case 0x13: case 0x1F:
        row = (size_t)w;
        break;
    default:
        return 0;
    }
    if (pitch < row)
        return 0;
    return (size_t)(h - 1u) * pitch + row;
}

static size_t texture_source_bytes(const Nv2aTexture *t)
{
    return texture_source_bytes_level(t->color, t->width, t->height, t->pitch);
}

static uint32_t *ensure_decoded(size_t pixels)
{
    if (pixels > s_decoded_pixels) {
        uint32_t *buf = (uint32_t *)realloc(s_decoded_tex, pixels * sizeof *buf);
        if (!buf)
            return NULL;
        s_decoded_tex = buf;
        s_decoded_pixels = pixels;
    }
    return s_decoded_tex;
}

static int swizzle_tables(unsigned w, unsigned h)
{
    if (w == s_swizzle_w && h == s_swizzle_h)
        return 1;
    uint32_t *xs = (uint32_t *)realloc(s_swizzle_x, w * sizeof *xs);
    if (!xs) return 0;
    s_swizzle_x = xs;
    uint32_t *ys = (uint32_t *)realloc(s_swizzle_y, h * sizeof *ys);
    if (!ys) return 0;
    s_swizzle_y = ys;
    uint32_t mask_x, mask_y;
    xbox_swizzle_masks(w, h, &mask_x, &mask_y);
    for (unsigned x = 0; x < w; x++) s_swizzle_x[x] = swizzle_deposit(x, mask_x);
    for (unsigned y = 0; y < h; y++) s_swizzle_y[y] = swizzle_deposit(y, mask_y);
    s_swizzle_w = w;
    s_swizzle_h = h;
    return 1;
}

static const uint32_t *lut16_for(uint32_t fmt)
{
    unsigned which;
    switch (fmt) {
    case 0x02: case 0x10: which = 0; break;
    case 0x03: case 0x1C: which = 1; break;
    case 0x04: case 0x1D: which = 2; break;
    case 0x05: case 0x11: which = 3; break;
    default: return NULL;
    }
    if (!s_lut16[which]) {
        uint32_t *t = (uint32_t *)malloc(65536 * sizeof *t);
        if (!t) return NULL;
        for (uint32_t v = 0; v < 65536; v++) {
            uint32_t a, r, g, b;
            switch (which) {
            case 0: case 1:
                a = (which == 1 || (v & 0x8000u)) ? 255u : 0u;
                r = d3d8_expand_channel((v >> 10) & 31u, 5);
                g = d3d8_expand_channel((v >> 5) & 31u, 5);
                b = d3d8_expand_channel(v & 31u, 5);
                break;
            case 2:
                a = d3d8_expand_channel((v >> 12) & 15u, 4);
                r = d3d8_expand_channel((v >> 8) & 15u, 4);
                g = d3d8_expand_channel((v >> 4) & 15u, 4);
                b = d3d8_expand_channel(v & 15u, 4);
                break;
            default:
                a = 255u;
                r = d3d8_expand_channel((v >> 11) & 31u, 5);
                g = d3d8_expand_channel((v >> 5) & 63u, 6);
                b = d3d8_expand_channel(v & 31u, 5);
                break;
            }
            t[v] = (a << 24) | (r << 16) | (g << 8) | b;
        }
        s_lut16[which] = t;
    }
    return s_lut16[which];
}

static inline uint32_t yuv_to_argb(int y, int cu, int cv)
{
    int c = y - 16;
    int r = (298 * c + 409 * cv + 128) >> 8;
    int g = (298 * c - 100 * cu - 208 * cv + 128) >> 8;
    int b = (298 * c + 516 * cu + 128) >> 8;
    r = r < 0 ? 0 : (r > 255 ? 255 : r);
    g = g < 0 ? 0 : (g > 255 ? 255 : g);
    b = b < 0 ? 0 : (b > 255 ? 255 : b);
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static int fast_decode(const Nv2aTexture *t, const uint8_t *src, const uint8_t *palette,
                       uint32_t *out)
{
    unsigned w = t->width, h = t->height;
    uint32_t fmt = t->color;
    int swizzled = d3d8_format_is_swizzled(fmt);

    if (swizzled && !swizzle_tables(w, h))
        return 0;
    switch (fmt) {
    case 0x06: case 0x07: case 0x12: case 0x1E: {
        uint32_t or_mask = (fmt == 0x07 || fmt == 0x1E) ? 0xFF000000u : 0u;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            if (swizzled) {
                const uint32_t *s = (const uint32_t *)src;
                uint32_t yo = s_swizzle_y[y];
                for (unsigned x = 0; x < w; x++)
                    row[x] = s[s_swizzle_x[x] | yo] | or_mask;
            } else {
                const uint32_t *s = (const uint32_t *)(src + (size_t)y * t->pitch);
                for (unsigned x = 0; x < w; x++)
                    row[x] = s[x] | or_mask;
            }
        }
        return 1;
    }
    case 0x0B:
        if (!palette) return 0;
        /* fallthrough */
    case 0x00: case 0x13: case 0x19: case 0x1F: {
        const uint32_t *pal = (const uint32_t *)palette;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            const uint8_t *s = swizzled ? src : src + (size_t)y * t->pitch;
            uint32_t yo = swizzled ? s_swizzle_y[y] : 0;
            for (unsigned x = 0; x < w; x++) {
                uint32_t v = s[swizzled ? (s_swizzle_x[x] | yo) : x];
                if (fmt == 0x0B)
                    row[x] = pal[v];
                else if (fmt == 0x00 || fmt == 0x13)
                    row[x] = 0xFF000000u | v * 0x010101u;
                else
                    row[x] = (v << 24) | 0x00FFFFFFu;
            }
        }
        return 1;
    }
    case 0x02: case 0x03: case 0x04: case 0x05:
    case 0x10: case 0x11: case 0x1C: case 0x1D: {
        const uint32_t *lut = lut16_for(fmt);
        if (!lut) return 0;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            if (swizzled) {
                const uint16_t *s = (const uint16_t *)src;
                uint32_t yo = s_swizzle_y[y];
                for (unsigned x = 0; x < w; x++)
                    row[x] = lut[s[s_swizzle_x[x] | yo]];
            } else {
                const uint16_t *s = (const uint16_t *)(src + (size_t)y * t->pitch);
                for (unsigned x = 0; x < w; x++)
                    row[x] = lut[s[x]];
            }
        }
        return 1;
    }
    case 0x24: case 0x25: {
        unsigned yoff = fmt == 0x24 ? 0u : 1u;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            const uint8_t *s = src + (size_t)y * t->pitch;
            for (unsigned x = 0; x + 1 < w; x += 2) {
                const uint8_t *g = s + (size_t)x * 2;
                int cu = (int)g[1 - yoff] - 128, cv = (int)g[3 - yoff] - 128;
                row[x] = yuv_to_argb(g[yoff], cu, cv);
                row[x + 1] = yuv_to_argb(g[2 + yoff], cu, cv);
            }
            if (w & 1u) {
                const uint8_t *g = s + (size_t)(w - 1u) * 2;
                row[w - 1u] = yuv_to_argb(g[yoff], (int)g[1 - yoff] - 128,
                                          (int)g[3 - yoff] - 128);
            }
        }
        return 1;
    }
    default:
        return 0;
    }
}

static void tex_cache_note_range(uint32_t addr, size_t span)
{
    uint32_t base = addr & 0x03FFFFFFu;
    uint32_t end = base + (uint32_t)(span ? span : 1u);
    if (base < s_tex_min_addr) s_tex_min_addr = base;
    if (end > s_tex_max_addr) s_tex_max_addr = end;
}

static void tex_cache_add_range(unsigned slot, uint32_t addr, size_t span, uint32_t palette)
{
    tex_cache_note_range(addr, span);
    if (palette) tex_cache_note_range(palette, 1024);
    if (s_tex_range_count < TEXTURE_CACHE_SLOTS) {
        uint32_t base = addr & 0x03FFFFFFu;
        TexRangeEntry *r = &s_tex_ranges[s_tex_range_count++];
        r->base = base;
        r->end = base + (uint32_t)(span ? span : 1u);
        r->pal = palette ? (palette & 0x03FFFFFFu) : 0u;
        r->slot = (uint16_t)slot;
        r->pad = 0;
    }
}

static void invalidate_textures(uint32_t address, uint64_t bytes)
{
    if (!s_tex_range_count)
        return;
    uint32_t at = address & 0x03FFFFFFu;
    uint64_t end64 = (uint64_t)at + (bytes ? bytes : 0x04000000u);
    if (end64 <= (uint64_t)s_tex_min_addr || (uint64_t)at >= (uint64_t)s_tex_max_addr)
        return;
    uint32_t end = end64 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)end64;
    for (unsigned k = 0; k < s_tex_range_count; k++) {
        const TexRangeEntry *r = &s_tex_ranges[k];
        if (r->base < end && r->end > at)
            s_tex_cache[r->slot].epoch = 0;
        else if (r->pal && r->pal < end && r->pal + 1024u > at)
            s_tex_cache[r->slot].epoch = 0;
    }
}

static uint64_t descriptor_hash(const Nv2aTexture *t, int is_cube)
{
    return hash_bytes((const uint8_t *)t, sizeof *t, (uint64_t)is_cube * 131u + 17u);
}

static void evict_textures(void)
{
    uint64_t oldest = s_tex_clock, newest = 0;
    for (unsigned i = 0; i < TEXTURE_CACHE_SLOTS; i++) {
        if (s_tex_cache[i].valid) {
            if (s_tex_cache[i].last_used < oldest) oldest = s_tex_cache[i].last_used;
            if (s_tex_cache[i].last_used > newest) newest = s_tex_cache[i].last_used;
        }
    }
    uint64_t cutoff = oldest + (newest - oldest) / 4u;
    static TextureEntry survivors[TEXTURE_CACHE_SLOTS];
    unsigned kept = 0;
    for (unsigned i = 0; i < TEXTURE_CACHE_SLOTS; i++) {
        TextureEntry *e = &s_tex_cache[i];
        if (!e->valid) continue;
        if (e->last_used <= cutoff) {
            e->tex = nil;
            e->base_tex = nil;
            e->valid = 0;
        } else {
            survivors[kept++] = *e;
            e->tex = nil;
            e->base_tex = nil;
            e->valid = 0;
        }
    }
    s_tex_cache_live = 0;
    s_tex_min_addr = 0xFFFFFFFFu;
    s_tex_max_addr = 0;
    s_tex_range_count = 0;
    for (unsigned k = 0; k < kept; k++) {
        TextureEntry *s = &survivors[k];
        unsigned i = (unsigned)descriptor_hash(&s->descriptor, s->is_cube) & (TEXTURE_CACHE_SLOTS - 1u);
        while (s_tex_cache[i].valid)
            i = (i + 1u) & (TEXTURE_CACHE_SLOTS - 1u);
        s_tex_cache[i] = *s;
        s->tex = nil;
        s->base_tex = nil;
        tex_cache_add_range(i, s_tex_cache[i].descriptor.offset, s_tex_cache[i].bytes,
                            s_tex_cache[i].descriptor.palette);
        s_tex_cache_live++;
    }
}

/* ── ColorTarget & DepthTarget Management (with 3-layer stale-RT protection) ── */

static int target_rows_overlap(const ColorTarget *t, NvRect r, uint32_t address, uint64_t bytes)
{
    const Nv2aSurface *surface = &t->surface;
    uint32_t at = address & 0x03FFFFFFu;
    uint32_t base = surface->color_va & 0x03FFFFFFu;
    if (!bytes)
        return 1;
    uint64_t lo = (uint64_t)base + (uint64_t)r.bottom * surface->pitch + (uint64_t)r.left * 4u;
    uint64_t hi = (uint64_t)base + (uint64_t)(r.top ? r.top - 1u : 0u) * surface->pitch +
                  (uint64_t)r.right * 4u;
    if ((uint64_t)at + bytes <= lo || at >= hi)
        return 0;
    unsigned row_bytes = (r.right - r.left) * 4u;
    for (unsigned y = r.bottom; y < r.top; y++) {
        uint64_t row = (uint64_t)base + (uint64_t)y * surface->pitch + (uint64_t)r.left * 4u;
        if (row < (uint64_t)at + bytes && row + row_bytes > at)
            return 1;
    }
    return 0;
}

static uint64_t target_guest_hash(const ColorTarget *t)
{
    const Nv2aSurface *surface = &t->surface;
    const uint8_t *rows = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                            surface->color_va) +
                          (size_t)t->valid.bottom * surface->pitch;
    return hash_bytes(rows, (size_t)(t->valid.top - t->valid.bottom) * surface->pitch,
                      t->valid.left | ((uint64_t)t->valid.right << 16));
}

static uint64_t target_dirty_probe_hash(const ColorTarget *t)
{
    const Nv2aSurface *surface = &t->surface;
    NvRect r = t->dirty_probe;
    if (r.right <= r.left || r.top <= r.bottom || !surface->pitch)
        return 0;
    const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                            surface->color_va);
    size_t row_bytes = (size_t)(r.right - r.left) * 4u;
    size_t span = row_bytes < 64u ? row_bytes : 64u;
    unsigned rows[3];
    rows[0] = r.bottom;
    rows[1] = r.bottom + (r.top - r.bottom) / 2u;
    rows[2] = r.top - 1u;
    uint64_t h = ((uint64_t)r.left << 32) | ((uint64_t)r.bottom << 16) | r.top;
    for (unsigned i = 0; i < 3; i++) {
        const uint8_t *p = base + (size_t)rows[i] * surface->pitch + (size_t)r.left * 4u;
        h = hash_bytes(p, span, h);
    }
    return h;
}

static void mark_target_dirty(ColorTarget *t, NvRect r)
{
    if (t->has_dirty) {
        rect_union(&t->dirty, r);
        return;
    }
    t->dirty = r;
    t->dirty_probe = r;
    t->dirty_guest_hash = target_dirty_probe_hash(t);
    t->has_dirty = 1;
}

static void discard_target(ColorTarget *t)
{
    if (s_enc_color == t)
        end_active_encoder();
    t->has_dirty = 0;
    t->has_valid = 0;
    t->serial++;
}

static int target_guest_repurposed(const ColorTarget *t)
{
    return t->has_dirty && target_dirty_probe_hash(t) != t->dirty_guest_hash;
}

static int targets_alias(const Nv2aSurface *a, const Nv2aSurface *b)
{
    uint64_t a0 = a->color_va & 0x03FFFFFFu, b0 = b->color_va & 0x03FFFFFFu;
    uint64_t a1 = a0 + (uint64_t)a->pitch * a->height;
    uint64_t b1 = b0 + (uint64_t)b->pitch * b->height;
    return a0 < b1 && b0 < a1;
}

static int color_range_hits_pending(uint32_t address, uint64_t bytes)
{
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        const ColorTarget *t = &s_color_targets[k];
        if (t->in_use && t->has_dirty && (!bytes || t->surface.bytes_per_pixel != 4 ||
                                          target_rows_overlap(t, t->dirty, address, bytes)))
            return 1;
    }
    return 0;
}

static void alloc_color_target_textures(ColorTarget *t, unsigned gw, unsigned gh)
{
    const Nv2aRenderConfig *cfg = nv2a_render_config_get();
    uint32_t hw = gw, hh = gh;
    nv2a_render_config_target_size(cfg, gw, gh, &hw, &hh);

    unsigned samples = (gw >= 512 && gh >= 384 && cfg->msaa_sample_count > 1)
                       ? (unsigned)cfg->msaa_sample_count : 1u;
    MTLPixelFormat fmt = cfg->hdr_offscreen ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;

    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                  width:hw
                                                                                 height:hh
                                                                              mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModePrivate;
    t->tex = [s_device newTextureWithDescriptor:td];
    t->tex.label = [NSString stringWithFormat:@"ColorTarget_%08X_%ux%u", t->surface.color_va, hw, hh];

    if (samples > 1) {
        MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                      width:hw
                                                                                     height:hh
                                                                                  mipmapped:NO];
        md.textureType = MTLTextureType2DMultisample;
        md.sampleCount = samples;
        md.usage = MTLTextureUsageRenderTarget;
        md.storageMode = MTLStorageModePrivate;
        t->msaa_tex = [s_device newTextureWithDescriptor:md];
        t->msaa_tex.label = [NSString stringWithFormat:@"ColorTargetMSAA_%08X_%ux%u_%ux",
                             t->surface.color_va, hw, hh, samples];
    } else {
        t->msaa_tex = nil;
    }

    t->guest_w = gw;
    t->guest_h = gh;
    t->host_w = hw;
    t->host_h = hh;
    t->sample_count = samples;
    t->format = fmt;
    t->is_hdr = (fmt == MTLPixelFormatRGBA16Float) ? 1 : 0;
}

/* Upload a guest RAM color rect into ColorTarget (works for any MSAA/HDR/scale). */
static void seed_color_rect(ColorTarget *t, NvRect r)
{
    unsigned w = r.right - r.left, h = r.top - r.bottom;
    if (!w || !h)
        return;

    end_active_encoder();
    const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + t->surface.color_va);
    id<MTLTexture> seed = nv2a_metal_seed_texture(s_device, MTLPixelFormatBGRA8Unorm, w, h,
        base + (size_t)r.bottom * t->surface.pitch + (size_t)r.left * 4u, t->surface.pitch);
    if (!seed) return;

    id<MTLRenderCommandEncoder> enc = begin_scene_encoder(t, NULL, 0, {}, 0, 1.0, 0, 0);
    UtilPsoKey pk = {2, (uint8_t)t->sample_count, (uint8_t)MTLColorWriteMaskAll, 0, (uint32_t)t->format};
    id<MTLRenderPipelineState> pso = get_util_pso(pk);
    if (!pso)
        return;

    float x0 = 2.0f * (float)r.left   / (float)t->guest_w - 1.0f;
    float x1 = 2.0f * (float)r.right  / (float)t->guest_w - 1.0f;
    float y0 = 1.0f - 2.0f * (float)r.bottom / (float)t->guest_h;
    float y1 = 1.0f - 2.0f * (float)r.top    / (float)t->guest_h;
    float rect_ndc[4] = {x0, y0, x1, y1};
    struct { float uv_min[2]; float uv_max[2]; } bp = {
        {0.0f, 0.0f},
        {1.0f, 1.0f}
    };

    [enc setRenderPipelineState:pso];
    [enc setCullMode:MTLCullModeNone];
    [enc setVertexBytes:rect_ndc length:sizeof rect_ndc atIndex:0];
    [enc setFragmentBytes:&bp length:sizeof bp atIndex:0];
    [enc setFragmentTexture:seed atIndex:0];
    [enc setFragmentSamplerState:s_util_nearest_samp atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    end_active_encoder();
}

/* Synchronously read a ColorTarget's dirty rect back to guest RAM at guest resolution. */
static void sync_target_to_guest(ColorTarget *t)
{
    if (!t->has_dirty)
        return;
    const Nv2aSurface *surface = &t->surface;
    NvRect d = t->dirty;
    unsigned rw = d.right - d.left, rh = d.top - d.bottom;
    if (!rw || !rh) {
        t->has_dirty = 0;
        return;
    }

    end_active_encoder();

    id<MTLTexture> src_tex = t->tex;
    unsigned read_x = d.left, read_y = d.bottom;

    if (t->host_w != t->guest_w || t->host_h != t->guest_h || t->is_hdr) {
        /* Downsample & convert to guest-sized BGRA8Unorm for exact CPU/BMP readback. */
        if (!s_readback_tex || s_readback_tex.width != t->guest_w || s_readback_tex.height != t->guest_h) {
            MTLTextureDescriptor *rd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:t->guest_w
                                                                                         height:t->guest_h
                                                                                      mipmapped:NO];
            rd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            rd.storageMode = MTLStorageModePrivate;
            s_readback_tex = [s_device newTextureWithDescriptor:rd];
        }
        id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
        MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        rpd.colorAttachments[0].texture = s_readback_tex;
        rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
        UtilPsoKey pk = {2, 1, (uint8_t)MTLColorWriteMaskAll, 0, (uint32_t)MTLPixelFormatBGRA8Unorm};
        [enc setRenderPipelineState:get_util_pso(pk)];
        float rect_ndc[4] = {-1.0f, 1.0f, 1.0f, -1.0f};
        struct { float uv_min[2]; float uv_max[2]; } bp = {{0.0f, 0.0f}, {1.0f, 1.0f}};
        [enc setVertexBytes:rect_ndc length:sizeof rect_ndc atIndex:0];
        [enc setFragmentBytes:&bp length:sizeof bp atIndex:0];
        [enc setFragmentTexture:t->tex atIndex:0];
        [enc setFragmentSamplerState:s_util_linear_samp atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        [enc endEncoding];
        src_tex = s_readback_tex;
    }

    size_t row_bytes = (size_t)rw * 4u;
    size_t total_bytes = row_bytes * rh;
    if (total_bytes > s_readback_buf_cap) {
        s_readback_buf = [s_device newBufferWithLength:total_bytes options:MTLResourceStorageModeShared];
        s_readback_buf_cap = total_bytes;
    }
    id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:src_tex
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(read_x, read_y, 0)
               sourceSize:MTLSizeMake(rw, rh, 1)
                 toBuffer:s_readback_buf
        destinationOffset:0
   destinationBytesPerRow:row_bytes
 destinationBytesPerImage:total_bytes];
    [blit endEncoding];
    commit_cmd_buffer(1);

    uint8_t *guest = (uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + surface->color_va) +
                     (size_t)d.bottom * surface->pitch + (size_t)d.left * 4u;
    const uint8_t *src = (const uint8_t *)s_readback_buf.contents;
    for (unsigned y = 0; y < rh; y++)
        memcpy(guest + (size_t)y * surface->pitch, src + (size_t)y * row_bytes, row_bytes);

    t->has_dirty = 0;
    invalidate_textures(surface->color_va + (uint32_t)d.bottom * surface->pitch,
                        (uint64_t)(d.top - d.bottom) * surface->pitch);
    t->guest_hash = target_guest_hash(t);
    t->hash_epoch = nv2a_pb_write_epoch();
}

static ColorTarget *use_color_target(const Nv2aSurface *surface)
{
    nv2a_pb_drain_contig_frees();
    ColorTarget *found = NULL, *slot = NULL;
    for (unsigned i = 0; i < COLOR_TARGETS; i++) {
        ColorTarget *t = &s_color_targets[i];
        if (t->in_use && t->surface.color_va == surface->color_va &&
            t->surface.pitch == surface->pitch &&
            t->surface.bytes_per_pixel == surface->bytes_per_pixel) {
            found = t;
            unsigned want_gw = surface->pitch / 4u;
            unsigned want_gh = surface->height > t->guest_h ? surface->height : t->guest_h;
            uint32_t want_hw = 0, want_hh = 0;
            nv2a_render_config_target_size(nv2a_render_config_get(), want_gw, want_gh,
                                           &want_hw, &want_hh);
            if (surface->height > t->guest_h || t->host_w != want_hw || t->host_h != want_hh) {
                if (t->has_dirty)
                    sync_target_to_guest(t);
                if (s_enc_color == t)
                    end_active_encoder();
                alloc_color_target_textures(t, want_gw, want_gh);
                t->has_valid = 0;
                t->has_dirty = 0;
                t->serial++;
            }
            if (t->surface.width < surface->width) t->surface.width = surface->width;
            if (t->surface.height < surface->height) t->surface.height = surface->height;
            break;
        }
    }
    if (!found) {
        for (unsigned i = 0; i < COLOR_TARGETS; i++) {
            ColorTarget *t = &s_color_targets[i];
            if (t->in_use && targets_alias(&t->surface, surface)) {
                if (t->has_dirty) {
                    if (target_guest_repurposed(t))
                        discard_target(t);
                    else
                        sync_target_to_guest(t);
                }
                t->has_valid = 0;
            }
        }
        for (unsigned i = 0; i < COLOR_TARGETS && !slot; i++)
            if (!s_color_targets[i].in_use)
                slot = &s_color_targets[i];
        if (!slot) {
            slot = &s_color_targets[0];
            for (unsigned i = 1; i < COLOR_TARGETS; i++)
                if (s_color_targets[i].last_used < slot->last_used)
                    slot = &s_color_targets[i];
            if (slot->has_dirty) {
                if (target_guest_repurposed(slot))
                    discard_target(slot);
                else
                    sync_target_to_guest(slot);
            }
            if (s_enc_color == slot)
                end_active_encoder();
        }
        *slot = ColorTarget{};
        slot->in_use = 1;
        slot->surface = *surface;
        unsigned alloc_w = surface->pitch / 4u;
        unsigned alloc_h = surface->height ? surface->height : 1u;
        alloc_color_target_textures(slot, alloc_w, alloc_h);
        found = slot;
    }
    found->last_used = ++s_target_clock;
    if (found->has_valid && !found->has_dirty &&
        found->hash_epoch != nv2a_pb_write_epoch()) {
        found->hash_epoch = nv2a_pb_write_epoch();
        if (target_guest_hash(found) != found->guest_hash)
            found->has_valid = 0;
    }
    return found;
}

static void alloc_depth_target_textures(DepthTarget *dt, unsigned gw, unsigned gh,
                                        unsigned hw, unsigned hh, unsigned samples)
{
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float_Stencil8
                                                                                  width:hw
                                                                                 height:hh
                                                                              mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModePrivate;
    dt->tex = [s_device newTextureWithDescriptor:td];
    dt->tex.label = [NSString stringWithFormat:@"DepthTarget_%ux%u", hw, hh];

    if (samples > 1) {
        MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float_Stencil8
                                                                                      width:hw
                                                                                     height:hh
                                                                                  mipmapped:NO];
        md.textureType = MTLTextureType2DMultisample;
        md.sampleCount = samples;
        md.usage = MTLTextureUsageRenderTarget;
        md.storageMode = MTLStorageModePrivate;
        dt->msaa_tex = [s_device newTextureWithDescriptor:md];
        dt->msaa_tex.label = [NSString stringWithFormat:@"DepthTargetMSAA_%ux%u_%ux", hw, hh, samples];
    } else {
        dt->msaa_tex = nil;
    }

    dt->guest_w = gw;
    dt->guest_h = gh;
    dt->host_w = hw;
    dt->host_h = hh;
    dt->sample_count = samples;
}

static void export_depth_target(DepthTarget *dt)
{
    if (!dt->has_dirty || !dt->zbuf)
        return;
    NvRect r = dt->dirty;
    if (r.right > dt->guest_w) r.right = dt->guest_w;
    if (r.top > dt->guest_h) r.top = dt->guest_h;
    unsigned rw = r.right - r.left, rh = r.top - r.bottom;
    dt->has_dirty = 0;
    if (!rw || !rh)
        return;

    end_active_encoder();
    if (!s_depth_export_tex || s_depth_export_tex.width != dt->guest_w || s_depth_export_tex.height != dt->guest_h) {
        MTLTextureDescriptor *ed = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float
                                                                                      width:dt->guest_w
                                                                                     height:dt->guest_h
                                                                                  mipmapped:NO];
        ed.usage = MTLTextureUsageRenderTarget;
        ed.storageMode = MTLStorageModePrivate;
        s_depth_export_tex = [s_device newTextureWithDescriptor:ed];
    }

    id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
    MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = s_depth_export_tex;
    rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
    UtilPsoKey pk = {4, 1, (uint8_t)MTLColorWriteMaskAll, 0, (uint32_t)MTLPixelFormatR32Float};
    [enc setRenderPipelineState:get_util_pso(pk)];
    [enc setFragmentTexture:dt->tex atIndex:0];
    [enc setFragmentSamplerState:s_util_nearest_samp atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];

    size_t row_bytes = (size_t)rw * sizeof(float);
    size_t total_bytes = row_bytes * rh;
    if (total_bytes > s_readback_buf_cap) {
        s_readback_buf = [s_device newBufferWithLength:total_bytes options:MTLResourceStorageModeShared];
        s_readback_buf_cap = total_bytes;
    }
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:s_depth_export_tex
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(r.left, r.bottom, 0)
               sourceSize:MTLSizeMake(rw, rh, 1)
                 toBuffer:s_readback_buf
        destinationOffset:0
   destinationBytesPerRow:row_bytes
 destinationBytesPerImage:total_bytes];
    [blit endEncoding];
    commit_cmd_buffer(1);

    const float *src = (const float *)s_readback_buf.contents;
    for (unsigned y = 0; y < rh; y++) {
        memcpy(dt->zbuf + (size_t)(r.bottom + y) * ZBUF_W + r.left,
               src + (size_t)y * rw, row_bytes);
    }
}

static void seed_depth_rect(DepthTarget *dt, NvRect r)
{
    if (!dt->zbuf)
        return;
    if (r.right > dt->guest_w) r.right = dt->guest_w;
    if (r.top > dt->guest_h) r.top = dt->guest_h;
    unsigned w = r.right - r.left, h = r.top - r.bottom;
    if (!w || !h)
        return;

    rt_depth_forget_replaced_scene(dt);
    end_active_encoder();
    id<MTLTexture> seed = nv2a_metal_seed_texture(s_device, MTLPixelFormatR32Float, w, h,
        dt->zbuf + (size_t)r.bottom * ZBUF_W + r.left, ZBUF_W * sizeof(float));
    if (!seed) return;

    id<MTLRenderCommandEncoder> enc = begin_scene_encoder(NULL, dt, 0, {}, 0, 1.0, 0, 0);
    UtilPsoKey pk = {3, (uint8_t)dt->sample_count, 0, 1, (uint32_t)MTLPixelFormatInvalid};
    id<MTLRenderPipelineState> pso = get_util_pso(pk);
    DssKey dk = {1, (uint8_t)MTLCompareFunctionAlways, 1, 0, 0, 0, 0, 0, 0, 0};
    if (!pso)
        return;
    float x0 = 2.0f * (float)r.left   / (float)dt->guest_w - 1.0f;
    float x1 = 2.0f * (float)r.right  / (float)dt->guest_w - 1.0f;
    float y0 = 1.0f - 2.0f * (float)r.bottom / (float)dt->guest_h;
    float y1 = 1.0f - 2.0f * (float)r.top    / (float)dt->guest_h;
    float rect_ndc[4] = {x0, y0, x1, y1};
    [enc setRenderPipelineState:pso];
    [enc setDepthStencilState:get_dss(dk)];
    [enc setCullMode:MTLCullModeNone];
    [enc setVertexBytes:rect_ndc length:sizeof rect_ndc atIndex:0];
    [enc setFragmentTexture:seed atIndex:0];
    [enc setFragmentSamplerState:s_util_nearest_samp atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    end_active_encoder();
    rt_depth_history('S', dt, NULL, 0, 0, 0, r);
}

static void cover_depth(DepthTarget *dt, NvRect need)
{
    if (need.right > dt->guest_w) need.right = dt->guest_w;
    if (need.top > dt->guest_h) need.top = dt->guest_h;
    if (need.left >= need.right || need.bottom >= need.top)
        return;
    NvRect uploads[4];
    unsigned count = missing_rectangles(need, dt->has_valid ? &dt->valid : NULL, uploads);
    for (unsigned i = 0; i < count; i++)
        seed_depth_rect(dt, uploads[i]);
    if (dt->has_valid)
        rect_union(&dt->valid, need);
    else
        dt->valid = need;
    dt->has_valid = 1;
}

static DepthTarget *use_depth_target(float *zbuf, uint8_t *stencil,
                                     unsigned gw, unsigned gh,
                                     unsigned hw, unsigned hh, unsigned samples)
{
    DepthTarget *dt = NULL;
    for (unsigned i = 0; i < DEPTH_TARGETS && !dt; i++) {
        if (s_depth_targets[i].in_use && s_depth_targets[i].zbuf == zbuf &&
            s_depth_targets[i].host_w == hw && s_depth_targets[i].host_h == hh &&
            s_depth_targets[i].sample_count == samples) {
            dt = &s_depth_targets[i];
        }
    }
    if (!dt) {
        /* If another DepthTarget owns the same zbuf at a different resolution/msaa, reuse it. */
        for (unsigned i = 0; i < DEPTH_TARGETS && !dt; i++) {
            if (s_depth_targets[i].in_use && s_depth_targets[i].zbuf == zbuf) {
                dt = &s_depth_targets[i];
                if (s_enc_depth == dt) end_active_encoder();
                export_depth_target(dt);
                rt_depth_forget_replaced_scene(dt);
                alloc_depth_target_textures(dt, gw, gh, hw, hh, samples);
                dt->has_valid = 0;
                dt->has_dirty = 0;
            }
        }
    }
    if (!dt) {
        for (unsigned i = 0; i < DEPTH_TARGETS && !dt; i++)
            if (!s_depth_targets[i].in_use)
                dt = &s_depth_targets[i];
        if (!dt) {
            dt = &s_depth_targets[0];
            for (unsigned i = 1; i < DEPTH_TARGETS; i++)
                if (s_depth_targets[i].last_used < dt->last_used)
                    dt = &s_depth_targets[i];
            if (s_enc_depth == dt) end_active_encoder();
            export_depth_target(dt);
        }
        if (dt->in_use)
            rt_depth_forget_replaced_scene(dt);
        *dt = DepthTarget{};
        dt->in_use = 1;
        dt->zbuf = zbuf;
        dt->stencil = stencil;
        alloc_depth_target_textures(dt, gw, gh, hw, hh, samples);
    }
    if (stencil && dt->stencil != stencil) {
        dt->stencil = stencil;
    }
    dt->last_used = ++s_depth_clock;
    return dt;
}

static void dirty_depth(DepthTarget *dt, NvRect r)
{
    if (dt->has_dirty) rect_union(&dt->dirty, r);
    else dt->dirty = r;
    dt->has_dirty = 1;
}

/* ── Sampled Texture Binding (including deferred ColorTarget direct/snapshot sampling) ── */

struct BoundStageTex {
    id<MTLTexture>      tex;
    id<MTLSamplerState> samp;
    int                 is_cube;
    uint32_t            deferred_color_va;
    unsigned            deferred_color_kind; /* 0=other, 1=direct, 2=snapshot */
};

/* Optional ordered evidence of draws sampling guest texture addresses that
 * match known color targets. Address matches indicate possible dependence;
 * shader math, aliasing, and overwritten pixels still require investigation. */
struct RtColorEvent {
    uint32_t destination, source, triangles, stage, blend, depth_write, binding;
    ColorTarget *destination_target;
    const void *destination_texture;
    unsigned destination_serial_after_draw;
};
struct RtPostColorWrite {
    NvRect rect;
    uint64_t vertex_shader;
    uint32_t triangles, blend, blend_src, blend_dst, depth_write, alpha_test, texture_count;
    char kind; /* V: clip rectangle, F: vertex bounds */
};
static RtColorEvent s_rt_color_history[256];
static RtPostColorWrite s_rt_post_color_history[16];
static unsigned s_rt_color_history_count;
static ColorTarget *s_rt_prior_color_destination;
static id<MTLTexture> s_rt_prior_color_texture;
static unsigned s_rt_prior_color_serial;
static unsigned s_rt_color_post_writes;
static unsigned s_rt_color_post_triangles;
static unsigned s_rt_color_post_blend;
static unsigned s_rt_color_post_depth_write;
static int rt_color_history_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RECOMP_RT_COLOR_HISTORY") != NULL;
    return enabled;
}
static void rt_color_history_note(ColorTarget *target, const Nv2aAccelTexture *textures,
                                  unsigned count, const BoundStageTex bound[4],
                                  const Nv2aRenderState *state, unsigned triangles,
                                  NvRect rect, char kind, uint64_t vertex_shader)
{
    if (!rt_color_history_enabled() || !target || !state) return;
    if (s_rt_color_history_count &&
        s_rt_color_history[(s_rt_color_history_count - 1u) % 256u].destination_target == target) {
        unsigned index = s_rt_color_post_writes++;
        if (getenv("RECOMP_RT_POST_HISTORY")) {
            RtPostColorWrite &write = s_rt_post_color_history[index % 16u];
            write = {rect, vertex_shader, triangles, state->blend_enable, state->blend_src,
                     state->blend_dst, state->depth_write, state->alpha_test_enable, count, kind};
        }
        s_rt_color_post_triangles = triangles;
        s_rt_color_post_blend = state->blend_enable;
        s_rt_color_post_depth_write = state->depth_write;
    }
    if (!textures) return;
    for (unsigned stage = 0; stage < count && stage < 4; stage++) {
        if (!bound[stage].tex) continue;
        if (bound[stage].deferred_color_kind) {
            RtColorEvent &event = s_rt_color_history[s_rt_color_history_count++ % 256u];
            event = {target->surface.color_va, bound[stage].deferred_color_va, triangles,
                     stage, state->blend_enable, state->depth_write,
                     bound[stage].deferred_color_kind, target,
                     (__bridge const void *)target->tex, target->serial + 1u};
            s_rt_color_post_writes = 0;
            continue;
        }
        uint32_t source = textures[stage].texture.offset & 0x03ffffffu;
        for (unsigned i = 0; i < COLOR_TARGETS; i++) {
            const ColorTarget *candidate = &s_color_targets[i];
            if (!candidate->in_use || (candidate->surface.color_va & 0x03ffffffu) != source)
                continue;
            RtColorEvent &event = s_rt_color_history[s_rt_color_history_count++ % 256u];
            event = {target->surface.color_va, candidate->surface.color_va, triangles, stage,
                     state->blend_enable, state->depth_write, 0, target,
                     (__bridge const void *)target->tex, target->serial + 1u};
            s_rt_color_post_writes = 0;
            break;
        }
    }
}

static int bind_deferred_color_view(const Nv2aTexture *texture, int linear_filter,
                                    unsigned stage, ColorTarget *draw_target,
                                    int draw_writes_color, BoundStageTex *out)
{
    if (stage >= 4 || texture->face_stride || texture->palette ||
        (texture->color != 0x12 && texture->color != 0x1E))
        return 0;
    size_t bytes = texture_source_bytes(texture);
    if (!bytes || (texture->pitch % 4u))
        return 0;
    uint32_t at = texture->offset & 0x03FFFFFFu;
    if (bytes > 0x04000000u - at)
        return 0;

    ColorTarget *src_rt = NULL;
    uint32_t x = 0, y = 0;
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        ColorTarget *t = &s_color_targets[k];
        if (!t->in_use || !t->has_dirty || t->surface.bytes_per_pixel != 4)
            continue;
        if (texture->pitch != t->surface.pitch)
            continue;
        uint32_t base = t->surface.color_va & 0x03FFFFFFu;
        uint64_t end = (uint64_t)base + (uint64_t)t->guest_h * t->surface.pitch;
        if (at < base || at >= end)
            continue;
        uint32_t delta = at - base;
        uint32_t dy = delta / t->surface.pitch;
        uint32_t dx = (delta % t->surface.pitch) / 4u;
        if (dx + texture->width > t->guest_w || dy + texture->height > t->guest_h)
            continue;
        src_rt = t;
        x = dx;
        y = dy;
        break;
    }
    if (!src_rt)
        return 0;

    /* Ensure the source RT's render pass is ended & resolved before sampling it. */
    if (s_enc_color == src_rt)
        end_active_encoder();

    int same_rt = (draw_target != NULL && src_rt == draw_target);
    int full_view = (x == 0 && y == 0 && texture->width == src_rt->guest_w &&
                     texture->height == src_rt->guest_h);

    if (full_view && (!same_rt || !draw_writes_color)) {
        out->tex = src_rt->tex;
        out->samp = get_sampler(linear_filter, 0, texture->addr_u, texture->addr_v, 0);
        out->is_cube = 0;
        out->deferred_color_va = src_rt->surface.color_va;
        out->deferred_color_kind = 1;
        return 1;
    }

    /* Sub-rect or true self-RT read: GPU blit-copy into a per-stage snapshot texture. */
    NvRect hr = scale_rect_to_host((NvRect){x, y, x + texture->width, y + texture->height},
                                 src_rt->guest_w, src_rt->guest_h,
                                 src_rt->host_w, src_rt->host_h);
    unsigned sw = hr.right - hr.left, sh = hr.top - hr.bottom;
    if (!sw || !sh)
        return 0;

    unsigned slot = s_snap_next[stage]++ % SNAP_RING_SLOTS;
    id<MTLTexture> snap = s_snap_ring[stage][slot];
    if (!snap || snap.width != sw || snap.height != sh || snap.pixelFormat != src_rt->format) {
        MTLTextureDescriptor *sd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:src_rt->format
                                                                                      width:sw
                                                                                     height:sh
                                                                                  mipmapped:NO];
        sd.usage = MTLTextureUsageShaderRead;
        sd.storageMode = MTLStorageModePrivate;
        snap = [s_device newTextureWithDescriptor:sd];
        s_snap_ring[stage][slot] = snap;
    }

    end_active_encoder();
    id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:src_rt->tex
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(hr.left, hr.bottom, 0)
               sourceSize:MTLSizeMake(sw, sh, 1)
                toTexture:snap
         destinationSlice:0
         destinationLevel:0
        destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];

    out->tex = snap;
    out->samp = get_sampler(linear_filter, 0, texture->addr_u, texture->addr_v, 0);
    out->is_cube = 0;
    out->deferred_color_va = src_rt->surface.color_va;
    out->deferred_color_kind = 2;
    return 1;
}

static void sync_color_internal(uint32_t address, uint64_t bytes, unsigned reason);

static int prepare_stage_texture(const Nv2aAccelTexture *input, unsigned stage,
                                 ColorTarget *draw_target, int draw_writes_color,
                                 BoundStageTex *out)
{
    const Nv2aTexture *texture = &input->texture;
    int linear_filter = input->linear_filter;
    unsigned faces = texture->face_stride ? 6u : 1u;
    int is_cube = (faces == 6u);
    size_t palette_bytes = texture->palette ? 1024u : 0u;

    if (!texture->width || !texture->height ||
        texture->width > 2048 || texture->height > 2048)
        return 0;

    size_t face_bytes = texture_source_bytes(texture);
    size_t bytes = face_bytes;
    if (is_cube) {
        if (!bytes || bytes > texture->face_stride || texture->face_stride > 0x04000000u ||
            (uint64_t)texture->offset + 5ull * texture->face_stride + bytes > (1ull << 32))
            return 0;
        bytes += 5u * (size_t)texture->face_stride;
    }

    nv2a_pb_drain_contig_frees();
    if (!is_cube && bind_deferred_color_view(texture, linear_filter, stage,
                                             draw_target, draw_writes_color, out))
        return 1;

    /* Non-renderable format guard (Phase C stale ColorTarget protection). */
    int non_renderable = is_cube ||
                         texture->color == 0x0B || texture->color == 0x0C ||
                         texture->color == 0x0E || texture->color == 0x0F ||
                         texture->color == 0x24 || texture->color == 0x25;
    if (non_renderable && bytes && color_range_hits_pending(texture->offset, bytes))
        nv2a_metal_discard_range(texture->offset, bytes);

    if (!bytes || color_range_hits_pending(texture->offset, bytes)) {
        sync_color_internal(texture->offset, bytes,
                            bytes ? NV2A_FLUSH_TEXTURE : NV2A_FLUSH_TEXTURE_UNKNOWN);
    }
    if (palette_bytes)
        sync_color_internal(texture->palette, palette_bytes, NV2A_FLUSH_TEXTURE_PALETTE);

    uint32_t win = texture->offset & 0xFC000000u;
    if (!bytes || (win && win != 0x80000000u) ||
        bytes > 0x04000000u - (texture->offset & 0x03FFFFFFu))
        return 0;
    if (palette_bytes && (((texture->palette & 0xFC000000u) &&
                           (texture->palette & 0xFC000000u) != 0x80000000u) ||
                          (texture->palette & 0x03FFFFFFu) > 0x04000000u - 1024u))
        return 0;

    const uint8_t *source = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + texture->offset);
    const uint8_t *palette = palette_bytes
                             ? (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + texture->palette)
                             : NULL;

    uint32_t epoch = nv2a_pb_write_epoch() + s_tex_local_epoch;
    unsigned idx = (unsigned)descriptor_hash(texture, is_cube) & (TEXTURE_CACHE_SLOTS - 1u);
    TextureEntry *entry = NULL;
    while (s_tex_cache[idx].valid) {
        TextureEntry *e = &s_tex_cache[idx];
        if (e->is_cube == is_cube && memcmp(&e->descriptor, texture, sizeof *texture) == 0) {
            entry = e;
            break;
        }
        idx = (idx + 1u) & (TEXTURE_CACHE_SLOTS - 1u);
    }

    int is_linear_2d = !is_cube &&
                       (texture->color == 0x10 || texture->color == 0x11 ||
                        texture->color == 0x12 || texture->color == 0x13 ||
                        texture->color == 0x1C || texture->color == 0x1E ||
                        texture->color == 0x1D || texture->color == 0x1F ||
                        texture->color == 0x24 || texture->color == 0x25);
    int static_fresh = entry && entry->epoch != 0 && !is_linear_2d &&
                       (uint32_t)(epoch - entry->epoch) < 240u;

    if (entry && (entry->epoch == epoch || static_fresh)) {
        entry->last_used = ++s_tex_clock;
        s_tex_hits++;
        if (entry->glyph_id != NV2A_GLYPH_NONE) {
            id<MTLTexture> rep = nv2a_glyphs_get_texture(s_device, s_queue,
                                                         (Nv2aGlyphId)entry->glyph_id,
                                                         nv2a_glyphs_resolved_style());
            if (rep) {
                out->tex = rep;
                out->samp = get_sampler(1, 1, texture->addr_u, texture->addr_v, 0);
                out->is_cube = 0;
                return 1;
            }
        }
        out->tex = entry->tex;
        out->samp = get_sampler(linear_filter, entry->has_mips, texture->addr_u, texture->addr_v, is_cube);
        out->is_cube = is_cube;
        return 1;
    }

    uint64_t content = hash_bytes(source, bytes, 0);
    if (palette_bytes)
        content = hash_bytes(palette, palette_bytes, content);
    if (entry && entry->hash == content) {
        entry->epoch = epoch;
        entry->last_used = ++s_tex_clock;
        s_tex_hits++;
        if (entry->glyph_id != NV2A_GLYPH_NONE) {
            id<MTLTexture> rep = nv2a_glyphs_get_texture(s_device, s_queue,
                                                         (Nv2aGlyphId)entry->glyph_id,
                                                         nv2a_glyphs_resolved_style());
            if (rep) {
                out->tex = rep;
                out->samp = get_sampler(1, 1, texture->addr_u, texture->addr_v, 0);
                out->is_cube = 0;
                return 1;
            }
        }
        out->tex = entry->tex;
        out->samp = get_sampler(linear_filter, entry->has_mips, texture->addr_u, texture->addr_v, is_cube);
        out->is_cube = is_cube;
        return 1;
    }

    if (!entry) {
        if (s_tex_cache_live >= TEXTURE_CACHE_LIVE) {
            evict_textures();
            idx = (unsigned)descriptor_hash(texture, is_cube) & (TEXTURE_CACHE_SLOTS - 1u);
        }
        while (s_tex_cache[idx].valid)
            idx = (idx + 1u) & (TEXTURE_CACHE_SLOTS - 1u);
        entry = &s_tex_cache[idx];
        *entry = TextureEntry{};
        entry->descriptor = *texture;
        entry->is_cube = is_cube;
        entry->valid = 1;
        tex_cache_add_range(idx, texture->offset, bytes, texture->palette);
        s_tex_cache_live++;
    }

    /* Determine pixel format & mipmap count. */
    uint32_t ram_avail = 0x04000000u - (texture->offset & 0x03FFFFFFu);
    MTLPixelFormat mtl_fmt = MTLPixelFormatBGRA8Unorm;
    int is_bc = 0;
    if (!is_cube && (texture->color == 0x0C || texture->color == 0x0E || texture->color == 0x0F)) {
        is_bc = 1;
        mtl_fmt = (texture->color == 0x0C) ? MTLPixelFormatBC1_RGBA
                : (texture->color == 0x0E) ? MTLPixelFormatBC2_RGBA
                                           : MTLPixelFormatBC3_RGBA;
    }

    unsigned mip_levels = 1u;
    int auto_gen_mips = 0;
    if (!is_cube && !is_linear_2d && texture->width >= 4 && texture->height >= 4) {
        unsigned max_mips = 1u, mw = texture->width, mh = texture->height;
        while (mw > 1u || mh > 1u) {
            if (mw > 1u) mw >>= 1u;
            if (mh > 1u) mh >>= 1u;
            max_mips++;
        }
        if (texture->levels > 1u) {
            /* Walk guest mip chain and count how many valid levels fit in RAM. */
            unsigned want = texture->levels < max_mips ? texture->levels : max_mips;
            size_t total = 0;
            mw = texture->width;
            mh = texture->height;
            unsigned fit = 0;
            for (unsigned lvl = 0; lvl < want; lvl++) {
                size_t lb = texture_source_bytes_level(texture->color, mw, mh, 0);
                if (!lb || total + lb > ram_avail)
                    break;
                total += lb;
                fit++;
                if (mw > 1u) mw >>= 1u;
                if (mh > 1u) mh >>= 1u;
            }
            if (fit >= 1u)
                mip_levels = fit;
        } else if (!is_bc) {
            mip_levels = max_mips;
            auto_gen_mips = 1;
        }
    }

    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:mtl_fmt
                                                                                  width:texture->width
                                                                                 height:texture->height
                                                                              mipmapped:(mip_levels > 1u)];
    td.mipmapLevelCount = mip_levels;
    if (is_cube) {
        td.textureType = MTLTextureType2DArray;
        td.arrayLength = 6;
    }
    td.usage = MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;

    id<MTLTexture> base_tex = [s_device newTextureWithDescriptor:td];
    if (!base_tex)
        return 0;

    int ok = 1;
    if (is_bc) {
        size_t off = 0;
        unsigned mw = texture->width, mh = texture->height;
        unsigned block_bytes = (texture->color == 0x0C) ? 8u : 16u;
        for (unsigned lvl = 0; lvl < mip_levels; lvl++) {
            unsigned bw = (mw + 3u) / 4u;
            unsigned bh = (mh + 3u) / 4u;
            size_t row_b = (size_t)bw * block_bytes;
            [base_tex replaceRegion:MTLRegionMake2D(0, 0, mw, mh)
                        mipmapLevel:lvl
                          withBytes:source + off
                        bytesPerRow:row_b];
            off += row_b * bh;
            if (mw > 1u) mw >>= 1u;
            if (mh > 1u) mh >>= 1u;
        }
    } else if (!is_cube && (texture->color == 0x12 || texture->color == 0x1E) &&
               (texture->pitch % 4u) == 0) {
        [base_tex replaceRegion:MTLRegionMake2D(0, 0, texture->width, texture->height)
                    mipmapLevel:0
                      withBytes:source
                    bytesPerRow:texture->pitch];
    } else if (!is_cube) {
        size_t off = 0;
        unsigned mw = texture->width, mh = texture->height;
        unsigned upload_levels = auto_gen_mips ? 1u : mip_levels;
        for (unsigned lvl = 0; lvl < upload_levels && ok; lvl++) {
            uint32_t *buf = ensure_decoded((size_t)mw * mh);
            if (!buf) { ok = 0; break; }
            Nv2aTexture sub = *texture;
            sub.width = mw;
            sub.height = mh;
            sub.offset = texture->offset + (uint32_t)off;
            if (!fast_decode(&sub, source + off, palette, buf))
                ok = nv2a_backend_decode_texture(&sub, buf);
            if (ok) {
                [base_tex replaceRegion:MTLRegionMake2D(0, 0, mw, mh)
                            mipmapLevel:lvl
                              withBytes:buf
                            bytesPerRow:(size_t)mw * 4u];
            }
            off += texture_source_bytes_level(texture->color, mw, mh, texture->pitch);
            if (mw > 1u) mw >>= 1u;
            if (mh > 1u) mh >>= 1u;
        }
    } else {
        size_t face_pixels = (size_t)texture->width * texture->height;
        uint32_t *buf = ensure_decoded(face_pixels);
        if (!buf)
            return 0;
        for (unsigned face = 0; face < 6u && ok; face++) {
            Nv2aTexture one = *texture;
            one.offset += face * texture->face_stride;
            const uint8_t *fsrc = source + (size_t)face * texture->face_stride;
            if (!fast_decode(&one, fsrc, palette, buf))
                ok = nv2a_backend_decode_texture(&one, buf);
            if (ok) {
                [base_tex replaceRegion:MTLRegionMake2D(0, 0, texture->width, texture->height)
                            mipmapLevel:0
                                  slice:face
                              withBytes:buf
                            bytesPerRow:(size_t)texture->width * 4u
                          bytesPerImage:face_pixels * 4u];
            }
        }
    }

    if (!ok) {
        entry->epoch = 0;
        entry->hash = ~content;
        return 0;
    }

    if (auto_gen_mips && mip_levels > 1u) {
        end_active_encoder();
        id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
        id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
        [blit generateMipmapsForTexture:base_tex];
        [blit endEncoding];
    }

    id<MTLTexture> view_tex = base_tex;
    if (!is_cube && texture->color == 0x1E) {
        /* X8R8G8B8 forces alpha = 1.0 via hardware texture swizzle view. */
        MTLTextureSwizzleChannels swz = MTLTextureSwizzleChannelsMake(
            MTLTextureSwizzleRed, MTLTextureSwizzleGreen,
            MTLTextureSwizzleBlue, MTLTextureSwizzleOne);
        view_tex = [base_tex newTextureViewWithPixelFormat:mtl_fmt
                                               textureType:MTLTextureType2D
                                                    levels:NSMakeRange(0, mip_levels)
                                                    slices:NSMakeRange(0, 1)
                                                   swizzle:swz];
    }

    entry->base_tex = base_tex;
    entry->tex = view_tex;
    entry->hash = content;
    entry->epoch = epoch;
    entry->bytes = bytes;
    entry->has_mips = (mip_levels > 1u) ? 1 : 0;
    entry->glyph_id = !is_cube
                      ? (int)nv2a_glyphs_match(content, texture->width, texture->height, texture->color)
                      : NV2A_GLYPH_NONE;
    entry->last_used = ++s_tex_clock;
    s_tex_uploads++;

    if (entry->glyph_id != NV2A_GLYPH_NONE) {
        id<MTLTexture> rep = nv2a_glyphs_get_texture(s_device, s_queue,
                                                     (Nv2aGlyphId)entry->glyph_id,
                                                     nv2a_glyphs_resolved_style());
        if (rep) {
            out->tex = rep;
            out->samp = get_sampler(1, 1, texture->addr_u, texture->addr_v, 0);
            out->is_cube = 0;
            return 1;
        }
    }
    out->tex = entry->tex;
    out->samp = get_sampler(linear_filter, entry->has_mips, texture->addr_u, texture->addr_v, is_cube);
    out->is_cube = is_cube;
    return 1;
}

/* ── Visibility Queries (Async MTLVisibilityResultModeCounting) ── */

static void vis_write_guest_report(uint32_t guest_va, uint64_t stamp, uint32_t total)
{
    uint8_t *mem = (uint8_t *)xbox_GetMemoryOffset();
    memcpy(mem + guest_va, &stamp, 8);
    memcpy(mem + guest_va + 8, &total, 4);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memset(mem + guest_va + 12, 0, 4);
}

extern "C" void nv2a_metal_poll_visibility(int wait_all);

static uint32_t alloc_vis_slot(void)
{
    /* Must be called BEFORE begin_scene_encoder() so flushing cannot end the active encoder. */
    if (s_vis_rep_head != s_vis_rep_tail) {
        uint32_t oldest = s_vis_reports[s_vis_rep_head & (VIS_REPORT_RING - 1u)].slot_first;
        if ((uint32_t)(s_vis_slot_tail - oldest) >= VIS_SLOTS - 32u)
            nv2a_metal_poll_visibility(1);
    }
    if (s_vis_cur_count >= VIS_SLOTS - 32u) {
        commit_cmd_buffer(1);
        const uint64_t *vp = (const uint64_t *)s_vis_buf.contents;
        uint32_t sum = 0;
        for (uint32_t k = 0; k < s_vis_cur_count; k++)
            sum += (uint32_t)vp[(s_vis_cur_first + k) & (VIS_SLOTS - 1u)];
        s_vis_accumulated += sum;
        s_vis_cur_first = s_vis_slot_tail;
        s_vis_cur_count = 0;
    }
    uint32_t slot = s_vis_slot_tail++ & (VIS_SLOTS - 1u);
    s_vis_cur_count++;
    return slot;
}

extern "C" void nv2a_metal_poll_visibility(int wait_all)
{
    if (s_vis_rep_head == s_vis_rep_tail)
        return;
    const uint64_t *vp = (const uint64_t *)s_vis_buf.contents;
    while (s_vis_rep_head != s_vis_rep_tail) {
        PendingVisReport *r = &s_vis_reports[s_vis_rep_head & (VIS_REPORT_RING - 1u)];
        uint64_t done = __atomic_load_n(&s_cmd_completed_seq, __ATOMIC_ACQUIRE);
        if (r->cmd_seq > done) {
            if (!wait_all) {
                if (r->cmd_seq > s_cmd_committed_seq && s_cmd)
                    commit_cmd_buffer(0);
                break;
            }
            if (r->cmd_seq > s_cmd_committed_seq && s_cmd)
                r->cmd_ref = commit_cmd_buffer(1);
            else if (r->cmd_ref)
                [r->cmd_ref waitUntilCompleted];
        }
        uint32_t delta = 0;
        for (uint32_t k = 0; k < r->slot_count; k++)
            delta += (uint32_t)vp[(r->slot_first + k) & (VIS_SLOTS - 1u)];
        if (r->clear_gen != s_vis_resolved_gen) {
            s_vis_resolved_gen = r->clear_gen;
            s_vis_resolved_sum = 0;
        }
        s_vis_resolved_sum += delta;
        vis_write_guest_report(r->guest_va, r->stamp, r->cpu_count + s_vis_resolved_sum);
        r->cmd_ref = nil;
        s_vis_rep_head++;
    }
}

extern "C" int nv2a_metal_submit_visibility_report(uint32_t guest_va, uint64_t stamp,
                                                   uint32_t cpu_count)
{
    if (!s_initialized || s_initialized < 0)
        return 0;
    if (!s_vis_cur_count && s_vis_rep_head == s_vis_rep_tail) {
        if (s_vis_clear_gen != s_vis_resolved_gen) {
            s_vis_resolved_gen = s_vis_clear_gen;
            s_vis_resolved_sum = 0;
        }
        vis_write_guest_report(guest_va, stamp, cpu_count + s_vis_resolved_sum);
        return 1;
    }
    if ((s_vis_rep_tail - s_vis_rep_head) >= VIS_REPORT_RING)
        nv2a_metal_poll_visibility(1);

    PendingVisReport *r = &s_vis_reports[s_vis_rep_tail & (VIS_REPORT_RING - 1u)];
    r->guest_va = guest_va;
    r->stamp = stamp;
    r->cpu_count = cpu_count;
    r->clear_gen = s_vis_clear_gen;
    r->slot_first = s_vis_cur_first;
    r->slot_count = s_vis_cur_count;
    r->cmd_seq = s_cmd ? s_cmd_next_seq : s_cmd_committed_seq;
    r->cmd_ref = s_cmd ? s_cmd : s_last_committed_cmd;
    s_vis_rep_tail++;
    s_vis_cur_first = s_vis_slot_tail;
    s_vis_cur_count = 0;
    return 1;
}

extern "C" uint32_t nv2a_metal_read_visibility(int discard)
{
    if (discard) {
        s_vis_clear_gen++;
        s_vis_cur_first = s_vis_slot_tail;
        s_vis_cur_count = 0;
        s_vis_accumulated = 0;
        return 0;
    }
    nv2a_metal_poll_visibility(1);
    if (s_vis_cur_count > 0) {
        commit_cmd_buffer(1);
        const uint64_t *vp = (const uint64_t *)s_vis_buf.contents;
        for (uint32_t k = 0; k < s_vis_cur_count; k++)
            s_vis_accumulated += (uint32_t)vp[(s_vis_cur_first + k) & (VIS_SLOTS - 1u)];
        s_vis_cur_first = s_vis_slot_tail;
        s_vis_cur_count = 0;
    }
    uint32_t out = s_vis_accumulated;
    s_vis_accumulated = 0;
    return out;
}

/* ── Initialization ── */

static int init_metal(void)
{
    @autoreleasepool {
        /* Share device & queue with metal_present.mm so scene & present serialize on one queue. */
        id<MTLDevice> shared_dev = nil;
        id<MTLCommandQueue> shared_q = nil;
        metal_present_get_shared_device_queue(&shared_dev, &shared_q);
        s_device = shared_dev ? shared_dev : MTLCreateSystemDefaultDevice();
        if (!s_device) {
            fprintf(stderr, "[NV2A METAL] no Metal device available\n");
            return 0;
        }
        s_queue = shared_q ? shared_q : [s_device newCommandQueue];
        if (!s_queue) {
            fprintf(stderr, "[NV2A METAL] failed to create command queue\n");
            return 0;
        }
        metal_present_set_shared_device_queue(s_device, s_queue);
        s_supports_depth_resolve = [s_device supportsFamily:MTLGPUFamilyApple7] ? 1 : 0;

        /* Compile utility shaders. */
        MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
        opts.languageVersion = MTLLanguageVersion3_1;
        opts.mathMode = MTLMathModeFast;
        NSError *err = nil;
        id<MTLLibrary> ulib = [s_device newLibraryWithSource:kUtilShaderSource options:opts error:&err];
        if (!ulib) {
            fprintf(stderr, "[NV2A METAL] utility shader error: %s\n",
                    err ? err.localizedDescription.UTF8String : "unknown");
            return 0;
        }
        s_util_quad_vs        = [ulib newFunctionWithName:@"util_quad_vs"];
        s_util_rect_vs        = [ulib newFunctionWithName:@"util_rect_vs"];
        s_util_clear_color_fs = [ulib newFunctionWithName:@"util_clear_color_fs"];
        s_util_clear_depth_fs = [ulib newFunctionWithName:@"util_clear_depth_fs"];
        s_util_blit_fs        = [ulib newFunctionWithName:@"util_blit_fs"];
        s_util_depth_seed_fs   = [ulib newFunctionWithName:@"util_depth_seed_fs"];
        s_util_depth_export_fs = [ulib newFunctionWithName:@"util_depth_export_fs"];

        /* Compile built-in flat_vsh_main. */
        NSString *flat_src = [NSString stringWithFormat:@"%s\n%s",
                              nv2a_msl_common_header(), nv2a_flat_vsh_msl_source()];
        id<MTLLibrary> flib = [s_device newLibraryWithSource:flat_src options:opts error:&err];
        if (!flib) {
            fprintf(stderr, "[NV2A METAL] flat VSH error: %s\n",
                    err ? err.localizedDescription.UTF8String : "unknown");
            return 0;
        }
        s_flat_vsh_fn = [flib newFunctionWithName:@"flat_vsh_main"];

        /* Samplers & dummy textures. */
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = MTLSamplerMinMagFilterLinear;
        sd.magFilter = MTLSamplerMinMagFilterLinear;
        sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
        sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
        sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
        s_util_linear_samp = [s_device newSamplerStateWithDescriptor:sd];
        sd.minFilter = MTLSamplerMinMagFilterNearest;
        sd.magFilter = MTLSamplerMinMagFilterNearest;
        s_util_nearest_samp = [s_device newSamplerStateWithDescriptor:sd];

        MTLTextureDescriptor *d2 = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:1 height:1 mipmapped:NO];
        d2.usage = MTLTextureUsageShaderRead;
        d2.storageMode = MTLStorageModeShared;
        s_dummy_2d = [s_device newTextureWithDescriptor:d2];
        uint32_t zero_px = 0;
        [s_dummy_2d replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&zero_px bytesPerRow:4];

        d2.textureType = MTLTextureType2DArray;
        d2.arrayLength = 6;
        s_dummy_cube = [s_device newTextureWithDescriptor:d2];
        for (unsigned f = 0; f < 6; f++) {
            [s_dummy_cube replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                            mipmapLevel:0 slice:f
                              withBytes:&zero_px bytesPerRow:4 bytesPerImage:4];
        }

        /* Allocate 3-slot shared buffer rings & visibility result buffer. */
        for (unsigned i = 0; i < RING_SLOTS; i++) {
            s_vbo_ring[i] = [s_device newBufferWithLength:VBO_RING_BYTES options:MTLResourceStorageModeShared];
            s_ibo_ring[i] = [s_device newBufferWithLength:IBO_RING_BYTES options:MTLResourceStorageModeShared];
            s_uni_ring[i] = [s_device newBufferWithLength:UNI_RING_BYTES options:MTLResourceStorageModeShared];
            if (!s_vbo_ring[i] || !s_ibo_ring[i] || !s_uni_ring[i])
                return 0;
        }
        s_vis_buf = [s_device newBufferWithLength:VIS_SLOTS * sizeof(uint64_t)
                                          options:MTLResourceStorageModeShared];
        memset(s_vis_buf.contents, 0, VIS_SLOTS * sizeof(uint64_t));

        const Nv2aRenderConfig *cfg = nv2a_render_config_get();
        int metalfx_ok = [MTLFXSpatialScalerDescriptor supportsDevice:s_device] ? 1 : 0;
        fprintf(stderr,
                "[NV2A METAL] initialized device='%s' raytracing=%s metalfx=%s depth_resolve=%s\n",
                s_device.name.UTF8String,
                s_device.supportsRaytracing ? "YES" : "NO",
                metalfx_ok ? "YES" : "NO",
                s_supports_depth_resolve ? "YES" : "NO");
        nv2a_render_config_log(cfg);

#ifdef HAVE_NV2A_METAL_RT
        if (cfg->enable_hybrid_rt_shadows) {
            nv2a_metal_rt_init(s_device);
            s_rt_inited_once = 1;
        }
#endif
        return 1;
    }
}

static int ensure_initialized(void)
{
    if (!s_initialized)
        s_initialized = init_metal() ? 1 : -1;
    return s_initialized > 0;
}

extern "C" int nv2a_metal_probe(void)
{
    return ensure_initialized() ? 0 : 1;
}

/* ── Shared Fragment Uniform Packing ── */

static void fill_frag_uniforms(FragUniformsHost *fu, const Nv2aRenderState *state,
                               const Nv2aCombinerProgram *combiner,
                               unsigned eff_tex_count, int w_depth, int shadow_vol,
                               int is_scene_lit, float host_scale_x)
{
    const Nv2aRenderConfig *cfg = nv2a_render_config_get();
    memset(fu, 0, sizeof *fu);

    if (combiner) {
        for (unsigned i = 0; i < 8; i++) {
            fu->rc_c0[i] = unpack_rgba_simd(combiner->rc.factor0[i]);
            fu->rc_c1[i] = unpack_rgba_simd(combiner->rc.factor1[i]);
        }
        fu->rc_final_c0 = unpack_rgba_simd(combiner->rc.final_c0);
        fu->rc_final_c1 = unpack_rgba_simd(combiner->rc.final_c1);
        fu->rc_fog_color = simd_make_float4(combiner->fog_color[0], combiner->fog_color[1],
                                            combiner->fog_color[2], combiner->fog_color[3]);
        for (unsigned i = 0; i < 4; i++) {
            fu->rc_tex_scale[i] = simd_make_float2(combiner->tex_scale[i][0], combiner->tex_scale[i][1]);
            fu->rc_border_color[i] = simd_make_float4(combiner->border_color[i][0],
                                                      combiner->border_color[i][1],
                                                      combiner->border_color[i][2],
                                                      combiner->border_color[i][3]);
        }
    }

    if (w_depth) {
        float slope = state->depth_offset_fill ? state->depth_offset_factor : 0.0f;
        float bias  = state->depth_offset_fill ? state->depth_offset_bias : 0.0f;
        if (shadow_vol) {
            slope += cfg->shadow_slope_bias;
            bias  += cfg->shadow_depth_bias;
        }
        /* Compensate dfdx/dfdy shrinking by 1/scale at higher internal resolution
         * so oblique shadow-volume polygon offset retains full geometric separation. */
        if (host_scale_x > 1.0f)
            slope *= host_scale_x;
        fu->w_depth_params = simd_make_float4(state->depth_min, state->depth_max, slope, bias);
        /* Do not discard shadow-volume caps at near/far clip bounds: clamp seals them. */
        fu->w_depth_cull = (state->depth_clip_cull != 0 && !shadow_vol) ? 1 : 0;
    }

    fu->alpha_func = (state->alpha_test_enable && state->alpha_func <= 0x207)
                     ? (int32_t)state->alpha_func : 0;
    fu->alpha_ref = (int32_t)(state->alpha_ref & 255u);
    fu->texture_count = (int32_t)eff_tex_count;
    fu->lod_bias = cfg->lod_bias;
    fu->quantize_8bit = cfg->hdr_offscreen ? 0 : 1;
    fu->detail_enable = cfg->enable_procedural_detail ? 1 : 0;
    fu->detail_strength = cfg->detail_strength;
    fu->detail_scale = cfg->detail_scale;
    fu->detail_fade_near = cfg->detail_fade_near;
    fu->detail_fade_far = cfg->detail_fade_far;
    fu->is_scene_lit = is_scene_lit ? 1 : 0;
}

static uint32_t vsh_attr_elem_bytes(const Nv2aVshAttr *a)
{
    uint32_t n = a->size < 4 ? a->size : 4;
    switch (a->type) {
    case 0: case 6: return 4;
    case 1: case 5: return 2u * n;
    case 4:         return n;
    case 2:         return 4u * n;
    default:        return 0;
    }
}

/* Defined beside the flat path; declared here so both draw paths can apply
 * the 2D HUD pillarbox through the shared vertex-shader uniform. */
static float ui_pillarbox_scale(void);

/* ── nv2a_metal_draw_vsh (Programmable Kelvin Vertex Program Path) ── */

extern "C" int nv2a_metal_draw_vsh(const Nv2aSurface *surface, const Nv2aGpuVshBatch *batch,
                                   const Nv2aAccelTexture *textures, unsigned texture_count,
                                   const Nv2aRenderState *state,
                                   float *depth, uint32_t depth_stride, uint32_t *passed_pixels)
{
    @autoreleasepool {
        Nv2aVshProgramInfo prog;
        const Nv2aCombinerProgram *combiner = state->combiner;
        unsigned width = surface->width, height = surface->height;
        int count_pixels = passed_pixels != NULL;
        int write_color = state->color_mask != 0;
        int stencil_on = !metal_diag_no_stencil() && state->stencil_enable != 0;
        int depth_on = state->depth_test_enable || state->depth_write;

        if (!batch || batch->index_count < 3 || texture_count > 4 ||
            (texture_count && !textures) ||
            (!combiner && texture_count == 4 && !textures[2].texture.face_stride) ||
            state->clip_x >= width || state->clip_y >= height ||
            !width || !height || width > 4096 || height > 1024 ||
            (surface->pitch % 4u) || surface->pitch < width * 4u ||
            surface->pitch / 4u > 4096 || surface->bytes_per_pixel != 4)
            return 0;

        int state_ok = 1;
        MTLBlendFactor b_src = MTLBlendFactorOne, b_dst = MTLBlendFactorZero;
        MTLBlendOperation b_op = MTLBlendOperationAdd;
        if (write_color && state->blend_enable) {
            b_src = gl_to_mtl_blend_factor(state->blend_src, &state_ok);
            b_dst = gl_to_mtl_blend_factor(state->blend_dst, &state_ok);
            b_op  = gl_to_mtl_blend_op(state->blend_eq, &state_ok);
            if (!state_ok) return 0;
        }
        if ((depth_on || stencil_on) && (!depth || depth_stride != ZBUF_W ||
                                         width > ZBUF_W || height > ZBUF_H))
            return 0;
        if (stencil_on) {
            if (state->stencil_func < 0x200 || state->stencil_func > 0x207) return 0;
            gl_to_mtl_stencil_op(state->stencil_fail, &state_ok);
            gl_to_mtl_stencil_op(state->stencil_zfail, &state_ok);
            gl_to_mtl_stencil_op(state->stencil_zpass, &state_ok);
            if (!state_ok) return 0;
        }
        if (state->depth_test_enable && (state->depth_func < 0x200 || state->depth_func > 0x207))
            return 0;

        if (!nv2a_vsh_get_program(&prog) || prog.writes_const)
            return 0;
        if (!ensure_initialized())
            return 0;

        /* Skip GL_FRONT_AND_BACK culled draws cleanly. */
        if (state->cull_enable && state->cull_face == 0x0408) {
            if (passed_pixels) *passed_pixels = 0;
            return 1;
        }

        /* Index range & triangle expansion count. */
        uint32_t n = batch->index_count, lo = 0xFFFFFFFFu, hi = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t idx = batch->indices[i];
            if (idx < lo) lo = idx;
            if (idx > hi) hi = idx;
        }
        uint32_t base_vertex = batch->inline_active ? 0u : lo;
        uint32_t span = batch->inline_active ? (hi + 1u) : (hi - lo + 1u);
        if (span == 0 || span > VSH_MAX_SLICE)
            return 0;

        uint32_t tri_count = 0;
        switch (batch->prim) {
        case 5: tri_count = n / 3; break;
        case 6: tri_count = n >= 3 ? n - 2 : 0; break;
        case 7: case 10: tri_count = n >= 3 ? n - 2 : 0; break;
        case 8: tri_count = (n / 4) * 2; break;
        case 9: tri_count = n >= 4 ? ((n - 2) / 2) * 2 : 0; break;
        default: return 0;
        }
        if (!tri_count) {
            if (passed_pixels) *passed_pixels = 0;
            return 1;
        }

        /* Coalesce interleaved vertex streams & validate attributes. */
        struct StreamGroup {
            uint32_t stride, min_off, max_end;
            size_t   vbo_off;
        } groups[16];
        unsigned ngroups = 0;
        int attr_group[16];

        for (unsigned a = 0; a < 16; a++) {
            attr_group[a] = -1;
            if (!(prog.input_mask & (1u << a)))
                continue;
            const Nv2aVshAttr *at = &batch->attr[a];
            if (!at->size || !at->stride)
                continue;
            uint32_t eb = vsh_attr_elem_bytes(at);
            if (!eb || at->size > 4)
                return 0;
            if (batch->inline_active) {
                uint64_t end = (uint64_t)at->offset + (uint64_t)hi * at->stride + eb;
                if (end > (uint64_t)batch->inline_count * 4u)
                    return 0;
            } else {
                uint32_t win = at->offset & 0xFC000000u;
                uint32_t rel = at->offset & 0x03FFFFFFu;
                uint64_t end = (uint64_t)rel + (uint64_t)hi * at->stride + eb;
                if (!at->offset || (win && win != 0x80000000u) || end > 0x04000000u)
                    return 0;
                int found = -1;
                for (unsigned g = 0; g < ngroups; g++) {
                    if (groups[g].stride != at->stride) continue;
                    uint32_t mn = at->offset < groups[g].min_off ? at->offset : groups[g].min_off;
                    uint32_t mx = (at->offset + eb) > groups[g].max_end ? (at->offset + eb) : groups[g].max_end;
                    if (mx - mn <= at->stride) {
                        groups[g].min_off = mn;
                        groups[g].max_end = mx;
                        found = (int)g;
                        break;
                    }
                }
                if (found < 0) {
                    found = (int)ngroups++;
                    groups[found].stride = at->stride;
                    groups[found].min_off = at->offset;
                    groups[found].max_end = at->offset + eb;
                    groups[found].vbo_off = 0;
                }
                attr_group[a] = found;
            }
        }

        VshShaderEntry *vs = get_vsh_shader(&prog);
        if (!vs || !vs->fn)
            return 0;

        /* Upload vertex streams into shared Metal VBO ring (with 2-way dedup cache). */
        size_t inline_vbo_off = 0;
        if (batch->inline_active) {
            inline_vbo_off = alloc_vbo_in_ring((size_t)batch->inline_count * 4u, batch->inline_buf);
            if (inline_vbo_off == (size_t)-1)
                return 0;
        } else {
            const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
            size_t g_bytes[16], miss_bytes = 0, total_bytes = 0;
            uint32_t g_phys[16];
            uint64_t g_hash[16];
            const uint8_t *g_src[16];
            int g_hit[16];

            for (unsigned g = 0; g < ngroups; g++) {
                size_t bytes = (size_t)(hi - lo) * groups[g].stride +
                               (size_t)(groups[g].max_end - groups[g].min_off);
                if (bytes > VBO_RING_BYTES)
                    return 0;
                uint32_t phys = (groups[g].min_off + lo * groups[g].stride) & 0x03FFFFFFu;
                const uint8_t *src = mem + (size_t)groups[g].min_off + (size_t)lo * groups[g].stride;
                g_bytes[g] = bytes;
                g_phys[g] = phys;
                g_src[g] = src;
                g_hit[g] = 0;
                total_bytes += (bytes + 15u) & ~(size_t)15u;
                if (bytes <= VSH_VBO_CACHE_MAX_BYTES) {
                    uint64_t h = hash_bytes(src, bytes, 0);
                    unsigned slot = ((phys * 2654435761u) ^ ((uint32_t)bytes * 40503u)) &
                                    (VSH_VBO_CACHE_SLOTS - 1u);
                    VshVboCacheEntry *c0 = &s_vbo_cache[slot];
                    VshVboCacheEntry *c1 = &s_vbo_cache[slot ^ 1u];
                    g_hash[g] = h;
                    if (c0->ring_gen == s_vbo_gen && c0->addr == phys &&
                        c0->bytes == bytes && c0->hash == h) {
                        groups[g].vbo_off = c0->vbo_off;
                        g_hit[g] = 1;
                        s_vbo_hits++;
                    } else if (c1->ring_gen == s_vbo_gen && c1->addr == phys &&
                               c1->bytes == bytes && c1->hash == h) {
                        groups[g].vbo_off = c1->vbo_off;
                        g_hit[g] = 1;
                        s_vbo_hits++;
                    }
                }
                if (!g_hit[g])
                    miss_bytes += (bytes + 15u) & ~(size_t)15u;
            }
            if (total_bytes > VBO_RING_BYTES)
                return 0;
            if (miss_bytes > 0) {
                size_t aligned = (s_vbo_used + 15u) & ~(size_t)15u;
                if (aligned + miss_bytes > VBO_RING_BYTES) {
                    rotate_vbo_ring();
                    for (unsigned g = 0; g < ngroups; g++) g_hit[g] = 0;
                }
                for (unsigned g = 0; g < ngroups; g++) {
                    if (g_hit[g]) continue;
                    size_t off = alloc_vbo_in_ring(g_bytes[g], g_src[g]);
                    groups[g].vbo_off = off;
                    s_vbo_misses++;
                    if (g_bytes[g] <= VSH_VBO_CACHE_MAX_BYTES) {
                        unsigned slot = ((g_phys[g] * 2654435761u) ^ ((uint32_t)g_bytes[g] * 40503u)) &
                                        (VSH_VBO_CACHE_SLOTS - 1u);
                        VshVboCacheEntry *c0 = &s_vbo_cache[slot];
                        VshVboCacheEntry *c1 = &s_vbo_cache[slot ^ 1u];
                        VshVboCacheEntry *dst = (c0->ring_gen != s_vbo_gen) ? c0 :
                                                (c1->ring_gen != s_vbo_gen) ? c1 :
                                                ((s_vbo_victim++ & 1u) ? c1 : c0);
                        dst->addr = g_phys[g];
                        dst->bytes = (uint32_t)g_bytes[g];
                        dst->ring_gen = s_vbo_gen;
                        dst->hash = g_hash[g];
                        dst->vbo_off = off;
                    }
                }
            }
        }
        id<MTLBuffer> vbo_buf = s_vbo_ring[s_vbo_idx];

        /* Detect RC_EVAL_CUBE_LIGHT self-sampling pass -> native hardware blend. */
        int cube_blend = !combiner && texture_count == 4 &&
                         write_color && !state->blend_enable && !state->alpha_test_enable &&
                         !textures[3].texture.face_stride && !textures[3].texture.palette &&
                         (textures[3].texture.color == 0x12 || textures[3].texture.color == 0x1E) &&
                         textures[3].texture.pitch == surface->pitch &&
                         (textures[3].texture.offset & 0x03FFFFFFu) == (surface->color_va & 0x03FFFFFFu);

        ColorTarget *target = use_color_target(surface);

        BoundStageTex bound[4] = {};
        id<MTLTexture> cube_tex = s_dummy_cube;
        id<MTLSamplerState> cube_samp = s_util_linear_samp;
        unsigned upload_count = cube_blend ? 3u : texture_count;
        for (unsigned st = 0; st < upload_count; st++) {
            if (combiner && (combiner->stage_mode[st] < 1 || combiner->stage_mode[st] > 3) &&
                combiner->stage_mode[st] != 9 && combiner->stage_mode[st] != 14 &&
                combiner->stage_mode[st] != 33 && combiner->stage_mode[st] != 34)
                continue;
            if (!prepare_stage_texture(&textures[st], st, target, write_color, &bound[st]))
                return 0;
            if (bound[st].is_cube) {
                cube_tex = bound[st].tex;
                cube_samp = bound[st].samp;
            }
        }

        /* Seed color target if needed. */
        NvRect draw = {state->clip_x, state->clip_y, width, height};
        if (write_color) {
            NvRect uploads[4];
            unsigned nu = missing_rectangles(draw, target->has_valid ? &target->valid : NULL, uploads);
            for (unsigned i = 0; i < nu; i++)
                seed_color_rect(target, uploads[i]);
            if (target->has_valid) rect_union(&target->valid, draw);
            else target->valid = draw;
            target->has_valid = 1;
        }

        /* Prepare depth/stencil target matching ColorTarget resolution & MSAA. */
        uint8_t *stencil = state->zeta_stencil ? state->zeta_stencil : state->stencil_pixels;
        DepthTarget *dt = NULL;
        if (depth_on || stencil_on) {
            dt = use_depth_target(depth, stencil, target->guest_w, target->guest_h,
                                  target->host_w, target->host_h, target->sample_count);
            cover_depth(dt, draw);
        }

        bool shadow_vol = is_shadow_volume_draw(state);
        if (shadow_vol) {
            s_shadow_vol_draws++;
            static unsigned sv_logged = 0;
            if (sv_logged < 8 && getenv("RECOMP_NV2A_DIAG")) {
                sv_logged++;
                fprintf(stderr,
                        "[NV2A METAL] shadow_vol #%u: dfunc=0x%X wdepth=%d cull=%u/0x%X/0x%X "
                        "sfunc=0x%X ops=0x%X/0x%X/0x%X offset=%u(%.2f,%.2f)\n",
                        sv_logged, state->depth_func, state->depth_perspective,
                        state->cull_enable, state->cull_face, state->front_face,
                        state->stencil_func, state->stencil_fail, state->stencil_zfail,
                        state->stencil_zpass, state->depth_offset_fill,
                        state->depth_offset_factor, state->depth_offset_bias);
            }
        }

        /* Fragment shader & PSO selection. */
        int w_depth = depth_on && state->depth_perspective &&
                      !state->depth_float && state->depth_zeta_format == 2;
        int clip_stage = 0;
        if (combiner)
            for (unsigned st = 0; st < 4; st++)
                clip_stage |= (combiner->stage_mode[st] == 5);
        int early_z = !w_depth && !state->alpha_test_enable && !clip_stage;
        PshShaderEntry *ps = get_psh_shader(combiner, w_depth, early_z);
        if (!ps || !ps->fn)
            return 0;

        PsoKey pk;
        memset(&pk, 0, sizeof pk);
        pk.vsh_id = vs->shader_id;
        pk.psh_id = ps->shader_id;
        pk.color_fmt = (uint32_t)target->format;
        pk.depth_fmt = dt ? (uint32_t)MTLPixelFormatDepth32Float_Stencil8 : (uint32_t)MTLPixelFormatInvalid;
        pk.sample_count = (uint8_t)target->sample_count;
        pk.color_mask = (uint8_t)nv2a_to_mtl_color_mask(state->color_mask);
        if (cube_blend) {
            pk.blend_enable = 1;
            pk.src_rgb = (uint8_t)MTLBlendFactorDestinationAlpha;
            pk.dst_rgb = (uint8_t)MTLBlendFactorOne;
            pk.op_rgb  = (uint8_t)MTLBlendOperationAdd;
            pk.src_a   = (uint8_t)MTLBlendFactorZero;
            pk.dst_a   = (uint8_t)MTLBlendFactorSourceAlpha;
            pk.op_a    = (uint8_t)MTLBlendOperationAdd;
        } else if (write_color && state->blend_enable) {
            pk.blend_enable = 1;
            pk.src_rgb = pk.src_a = (uint8_t)b_src;
            pk.dst_rgb = pk.dst_a = (uint8_t)b_dst;
            pk.op_rgb  = pk.op_a  = (uint8_t)b_op;
        }
        id<MTLRenderPipelineState> pso = get_draw_pso(vs->fn, ps->fn, pk);
        if (!pso)
            return 0;

        /* Expand triangle indices into IBO ring. */
        uint32_t tri_indices = tri_count * 3u;
        size_t ibo_bytes = (size_t)tri_indices * sizeof(uint16_t);
        size_t ibo_off = 0;
        void *ibo_ptr = NULL;
        id<MTLBuffer> ibo_buf = alloc_ibo(ibo_bytes, &ibo_off, &ibo_ptr);
        if (!ibo_buf)
            return 0;
        {
            uint16_t *dst_ib = (uint16_t *)ibo_ptr;
            uint32_t o = 0;
            const uint32_t *idx = batch->indices;
            switch (batch->prim) {
            case 5:
                for (uint32_t i = 0; i + 2 < n; i += 3) {
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                }
                break;
            case 6:
                for (uint32_t i = 0; i + 2 < n; i++) {
                    if (i & 1u) {
                        dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                        dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                        dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                    } else {
                        dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                        dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                        dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                    }
                }
                break;
            case 7: case 10:
                for (uint32_t i = 1; i + 1 < n; i++) {
                    dst_ib[o++] = (uint16_t)(idx[0] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                }
                break;
            case 8:
                for (uint32_t i = 0; i + 3 < n; i += 4) {
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 3] - base_vertex);
                }
                break;
            case 9:
                for (uint32_t i = 0; i + 3 < n; i += 2) {
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 3] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 3] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                }
                break;
            }
        }

        /* Pack vertex & fragment uniforms into 256-byte-aligned uniform ring. */
        VshUniformsHost vu;
        memset(&vu, 0, sizeof vu);
        memcpy(vu.c, nv2a_vsh_constants_ptr(), sizeof vu.c);
        vu.surface_size = simd_make_float2((float)target->guest_w, (float)target->guest_h);
        if (!depth_on && !stencil_on) {
            /* 2D cutscene/video quads arrive through this path too. Log the
             * small textured batches so a full-screen quad can be told from
             * the HUD before changing which draws get the pillarbox. */
            static unsigned vsh2d_diag;
            const char *vsh2d_want = getenv("RECOMP_VSH_DIAG");
            float vsh_ui = (tri_count > 2u) ? ui_pillarbox_scale() : 1.0f;
            if (vsh2d_want && vsh2d_want[0] != '0' && texture_count &&
                tri_count <= 16u && vsh2d_diag < 80u) {
                fprintf(stderr,
                        "[VSH2D] prim=%u tris=%u tex0=%ux%u color=0x%X "
                        "ui_scale=%.4f hash=%016llX\n",
                        batch->prim, tri_count, textures[0].texture.width,
                        textures[0].texture.height, textures[0].texture.color,
                        (double)vsh_ui, (unsigned long long)prog.hash);
                fflush(stderr);
                vsh2d_diag++;
            }
            /* A two-triangle batch is a screen quad, not shaped HUD text. The
             * flat path already leaves full-screen washes alone; do the same
             * here so a fade or a full-screen cutscene quad is not squeezed
             * into the 4:3 HUD box and does not leave the live scene at the
             * sides. Textured HUD (font atlases, health bars) is many
             * triangles and keeps the pillarbox. */
            vu.ui_params = simd_make_float4(vsh_ui, 0.0f, 0.0f, 0.0f);
        } else {
            vu.ui_params = simd_make_float4(1.0f, 0.0f, 0.0f, 0.0f);
        }
        vu.vsh_aa_scale = simd_make_float2(batch->aa_sx, batch->aa_sy);
        vu.vsh_clip_z_offset = batch->clip_near_z;
        vu.vsh_clip_near_z = batch->clip_near_z_enable ? 1 : 0;
        vu.vsh_fog_enable = batch->fog_enable ? 1 : 0;
        vu.vsh_fog_mode = (int32_t)batch->fog_mode;
        vu.vsh_fog_param = simd_make_float2(batch->fog_param[0], batch->fog_param[1]);
        vu.vsh_cube_stage2 = (!combiner && texture_count == 4) ? 1 : 0;
        vu.vsh_shadow_volume = shadow_vol ? 1 : 0;
        for (unsigned st = 0; st < 4; st++)
            vu.vsh_tex_scale[st] = simd_make_float2(batch->tex_u_scale[st], batch->tex_v_scale[st]);
        for (unsigned a = 0; a < 16; a++) {
            const Nv2aVshAttr *at = &batch->attr[a];
            if ((prog.input_mask & (1u << a)) && at->size && at->stride) {
                size_t off = batch->inline_active
                             ? (inline_vbo_off + at->offset)
                             : (groups[attr_group[a]].vbo_off + (at->offset - groups[attr_group[a]].min_off));
                vu.attrs[a].offset = (uint32_t)off;
                vu.attrs[a].stride = at->stride;
                vu.attrs[a].type   = at->type;
                vu.attrs[a].size   = at->size;
                vu.attrs[a].imm    = simd_make_float4(0.0f, 0.0f, 0.0f, 1.0f);
            } else {
                vu.attrs[a].offset = 0;
                vu.attrs[a].stride = 0;
                vu.attrs[a].type   = 0;
                vu.attrs[a].size   = 0;
                float fallback[4];
                nv2a_rt_vsh_fallback_value(at->size, batch->imm_attr[a], fallback);
                vu.attrs[a].imm = simd_make_float4(fallback[0], fallback[1], fallback[2], fallback[3]);
            }
        }

        int is_scene_lit = write_color && depth_on && target->guest_w >= 512 &&
                           (texture_count >= 1 || cube_blend);
        float host_scale_x = target->guest_w ? ((float)target->host_w / (float)target->guest_w) : 1.0f;
        FragUniformsHost fu;
        fill_frag_uniforms(&fu, state, combiner, cube_blend ? 5u : texture_count,
                           w_depth, shadow_vol ? 1 : 0, is_scene_lit, host_scale_x);
        if (!depth_on && !stencil_on)
            fu.lod_bias = 0.0f;

        size_t vu_off = 0, fu_off = 0;
        id<MTLBuffer> vu_buf = alloc_uniform(&vu, sizeof vu, &vu_off);
        id<MTLBuffer> fu_buf = alloc_uniform(&fu, sizeof fu, &fu_off);
        if (!vu_buf || !fu_buf)
            return 0;

        uint32_t vis_slot = count_pixels ? alloc_vis_slot() : 0u;

        /* Encode draw into coalesced Metal render pass. */
        if (w_depth && state->depth_write && state->depth_test_enable &&
            state->depth_func == 0x207u && state->blend_enable && tri_count == 2 &&
            dt && dt == s_rt_diag_opaque_depth && dt->tex == s_rt_diag_opaque_depth_texture &&
            s_rt_diag_opaque_target && target != s_rt_diag_opaque_target)
            rt_diag_save_depth_before_quad(dt, target, draw);
        id<MTLRenderCommandEncoder> enc = begin_scene_encoder(target, dt, 0, {}, 0, 1.0, 0, 0);
        [enc setRenderPipelineState:pso];

        if (dt) {
            DssKey dk = {};
            dk.depth_test = (depth_on || stencil_on) ? 1 : 0;
            dk.depth_func = (uint8_t)(state->depth_test_enable ? gl_to_mtl_compare(state->depth_func)
                                                               : MTLCompareFunctionAlways);
            /* Diagnostic experiment only: determine whether blended two-triangle
             * W-depth draws overwrite scene depth before RT samples it. */
            static int diag_skip_blended_quad_depth = -1;
            if (diag_skip_blended_quad_depth < 0)
                diag_skip_blended_quad_depth = getenv("RECOMP_RT_DIAG_SKIP_BLEND_QUAD_DEPTH") != NULL;
            int skip_quad_depth = diag_skip_blended_quad_depth && w_depth &&
                                  state->blend_enable && tri_count == 2;
            dk.depth_write = state->depth_write && !skip_quad_depth ? 1 : 0;
            dk.stencil_enable = stencil_on ? 1 : 0;
            if (stencil_on) {
                dk.stencil_func  = (uint8_t)gl_to_mtl_compare(state->stencil_func);
                dk.stencil_rmask = (uint8_t)(state->stencil_func_mask & 0xFFu);
                dk.stencil_wmask = (uint8_t)(state->stencil_write_mask & 0xFFu);
                dk.stencil_fail  = (uint8_t)gl_to_mtl_stencil_op(state->stencil_fail, NULL);
                dk.stencil_zfail = (uint8_t)gl_to_mtl_stencil_op(state->stencil_zfail, NULL);
                dk.stencil_zpass = (uint8_t)gl_to_mtl_stencil_op(state->stencil_zpass, NULL);
            }
            [enc setDepthStencilState:get_dss(dk)];
            if (stencil_on)
                [enc setStencilReferenceValue:(state->stencil_ref & 0xFFu)];
        }

        if (state->cull_enable && (state->cull_face == 0x0404 || state->cull_face == 0x0405) &&
            (state->front_face == 0x0900 || state->front_face == 0x0901)) {
            [enc setFrontFacingWinding:(state->front_face == 0x0900)
                                       ? MTLWindingClockwise
                                       : MTLWindingCounterClockwise];
            [enc setCullMode:(state->cull_face == 0x0404) ? MTLCullModeFront : MTLCullModeBack];
        } else {
            [enc setCullMode:MTLCullModeNone];
        }

        /* Hardware depth bias for Z-buffered shadow volumes & polygon offset. */
        const Nv2aRenderConfig *cfg = nv2a_render_config_get();
        if (!w_depth && shadow_vol) {
            [enc setDepthBias:cfg->shadow_depth_bias slopeScale:cfg->shadow_slope_bias clamp:0.0f];
        } else if (!w_depth && state->depth_offset_fill) {
            [enc setDepthBias:state->depth_offset_bias slopeScale:state->depth_offset_factor clamp:0.0f];
        } else {
            [enc setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
        }

        if (write_color && state->blend_enable && !cube_blend) {
            simd_float4 bc = unpack_rgba_simd(state->blend_color);
            [enc setBlendColorRed:bc.x green:bc.y blue:bc.z alpha:bc.w];
        }

        NvRect hr = scale_rect_to_host(draw, target->guest_w, target->guest_h,
                                     target->host_w, target->host_h);
        MTLScissorRect sc = {hr.left, hr.bottom, hr.right - hr.left, hr.top - hr.bottom};
        [enc setScissorRect:sc];

        if (count_pixels) {
            [enc setVisibilityResultMode:MTLVisibilityResultModeCounting offset:vis_slot * sizeof(uint64_t)];
            s_enc_vis_active = 1;
        } else if (s_enc_vis_active) {
            [enc setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
            s_enc_vis_active = 0;
        }

        [enc setVertexBuffer:vu_buf offset:vu_off atIndex:0];
        [enc setVertexBuffer:vbo_buf offset:0 atIndex:1];
        [enc setFragmentBuffer:fu_buf offset:fu_off atIndex:0];
        for (unsigned st = 0; st < 4; st++) {
            id<MTLTexture> t2d = (bound[st].tex && !bound[st].is_cube) ? bound[st].tex : s_dummy_2d;
            id<MTLSamplerState> smp = (bound[st].samp && !bound[st].is_cube) ? bound[st].samp : s_util_linear_samp;
            [enc setFragmentTexture:t2d atIndex:st];
            [enc setFragmentSamplerState:smp atIndex:st];
        }
        [enc setFragmentTexture:cube_tex atIndex:4];
        [enc setFragmentSamplerState:cube_samp atIndex:4];

        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:tri_indices
                         indexType:MTLIndexTypeUInt16
                       indexBuffer:ibo_buf
                 indexBufferOffset:ibo_off];

#ifdef HAVE_NV2A_METAL_RT
        if (cfg->enable_hybrid_rt_shadows && target->guest_w >= 512) {
            static int audit_deform = -1;
            static struct { uint64_t hash; uint32_t state; double last; } audit_seen[512];
            static unsigned audit_count = 0;
            if (audit_deform < 0)
                audit_deform = getenv("RECOMP_RT_VSH_AUDIT") != NULL;
            if (audit_deform) {
                uint32_t audit_state = (batch->attr[0].type & 15u) |
                    ((batch->attr[0].size & 7u) << 4) |
                    ((state->depth_write != 0) << 7) | ((state->blend_enable != 0) << 8) |
                    ((shadow_vol != 0) << 9) | ((batch->inline_active != 0) << 10) |
                    ((vs->rt_relative_constants != 0) << 11) | ((attr_group[0] >= 0) << 12);
                unsigned slot = 0;
                while (slot < audit_count &&
                       (audit_seen[slot].hash != prog.hash || audit_seen[slot].state != audit_state)) slot++;
                if (slot == audit_count && audit_count < 512u) {
                    audit_seen[slot].hash = prog.hash;
                    audit_seen[slot].state = audit_state;
                    audit_seen[slot].last = 0;
                    audit_count++;
                }
                struct timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                double now = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
                if (slot < audit_count && (audit_seen[slot].last == 0 || now - audit_seen[slot].last >= 5.0)) {
                    audit_seen[slot].last = now;
                    fprintf(stderr, "[RT VSH AUDIT] hash=%016llx inputs=%04x depth_write=%d blend=%d shadow=%d "
                                "inline=%d groups=%u group0=%d type0=%u size0=%u tris=%u relative=%d\n",
                        (unsigned long long)prog.hash, (unsigned)prog.input_mask,
                        state->depth_write, state->blend_enable, shadow_vol, batch->inline_active, ngroups, attr_group[0],
                        batch->attr[0].type, batch->attr[0].size, tri_count, vs->rt_relative_constants);
                }
                if (state->depth_write && !state->blend_enable && !shadow_vol &&
                    !batch->inline_active && batch->attr[0].type == 5)
                    rt_diag_record_program(&prog, tri_count, 0);
            }
            if (!s_rt_inited_once) {
                nv2a_metal_rt_init(s_device);
                s_rt_inited_once = 1;
            }
            /* Any later opaque scene draw can make an earlier snapshot stale,
             * including draws excluded from RT by the shader or buffer checks. */
            if (state->depth_write && !state->blend_enable && !shadow_vol &&
                s_rt_depth_snapshot.saved)
                nv2a_rt_depth_snapshot_invalidate(&s_rt_depth_snapshot, dt);
            if (state->depth_write && !state->blend_enable && !shadow_vol &&
                !batch->inline_active && ngroups > 0 && attr_group[0] >= 0 &&
                batch->attr[0].size >= 3 &&
                (batch->attr[0].type == 2 || batch->attr[0].type == 5)) {
                size_t pos_off = groups[attr_group[0]].vbo_off +
                                 (batch->attr[0].offset - groups[attr_group[0]].min_off);
                uint32_t phys = (groups[attr_group[0]].min_off +
                                 lo * groups[attr_group[0]].stride) & 0x03FFFFFFu;
                const float *constants = nv2a_vsh_constants_ptr();
                int recorded = 0;
                bool alpha_diag = state->alpha_test_enable && nv2a_metal_rt_alpha_diag_enabled();
                if (!vs->rt_relative_constants && batch->attr[0].type == 2) {
                    int affine_position = batch->attr[0].size == 3;
                    if (batch->attr[0].size == 4) {
                        Nv2aRtVshInput attr = {};
                        attr.base = (const uint8_t *)vbo_buf.contents;
                        attr.length = vbo_buf.length;
                        attr.offset = pos_off;
                        attr.stride = batch->attr[0].stride;
                        attr.type = batch->attr[0].type;
                        attr.size = batch->attr[0].size;
                        affine_position = nv2a_rt_vsh_f32_has_unit_w(&attr, span);
                    }
                    if (affine_position) {
                        if (alpha_diag)
                            recorded = nv2a_metal_rt_record_alpha_draw(vbo_buf, pos_off, batch->attr[0].stride, span,
                                      ibo_buf, ibo_off, tri_count, phys, constants, target->guest_w, target->guest_h, 0);
                        else
                            recorded = nv2a_metal_rt_record_draw(vbo_buf, pos_off, batch->attr[0].stride, span,
                                      ibo_buf, ibo_off, tri_count, phys, constants, target->guest_w, target->guest_h);
                    }
                } else if (!vs->rt_relative_constants && batch->attr[0].type == 5) {
                    /* Opt-in for the observed packed-position program only:
                     * it decodes v0 with c44/c45 before the rigid transform. */
                    static int rigid_s16_diag = -1;
                    if (rigid_s16_diag < 0)
                        rigid_s16_diag = getenv("RECOMP_RT_DIAG_RIGID_S16") != NULL;
                    if (rigid_s16_diag && prog.hash == 0xc02a0736f7716da5ull && constants) {
                        id<MTLBuffer> decoded = [s_device newBufferWithLength:(size_t)span * 3u * sizeof(float)
                                                                     options:MTLResourceStorageModeShared];
                        Nv2aRtVshInput attr = {};
                        attr.base = (const uint8_t *)vbo_buf.contents;
                        attr.length = vbo_buf.length;
                        attr.offset = pos_off;
                        attr.stride = batch->attr[0].stride;
                        attr.type = batch->attr[0].type;
                        attr.size = batch->attr[0].size;
                        memcpy(attr.immediate, batch->imm_attr[0], sizeof attr.immediate);
                        if (decoded && decoded.contents &&
                            nv2a_rt_vsh_decode_scaled_s16(&attr, span, constants, (float *)decoded.contents)) {
                            if (alpha_diag)
                                recorded = nv2a_metal_rt_record_alpha_draw(decoded, 0, 12, span, ibo_buf, ibo_off,
                                            tri_count, phys, constants, target->guest_w, target->guest_h, 0);
                            else
                                recorded = nv2a_metal_rt_record_packed_draw(decoded, 0, 12, span, ibo_buf, ibo_off,
                                            tri_count, phys, constants, target->guest_w, target->guest_h);
                        }
                    }
                } else if (vs->rt_relative_constants) {
                    /* Experimental: these captured programs have tested
                     * perspective epilogues. Other indexed shaders stay excluded. */
                    static int deform_diag = -1;
                    if (deform_diag < 0)
                        deform_diag = getenv("RECOMP_RT_DIAG_DEFORM_VSH") != NULL;
                    if (deform_diag && (prog.hash == 0xabbdc5e01e36fa76ull ||
                                        prog.hash == 0xebadfed8d7348105ull) && constants) {
                        id<MTLBuffer> view = [s_device newBufferWithLength:(size_t)span * 3u * sizeof(float)
                                                                  options:MTLResourceStorageModeShared];
                        int valid = view && view.contents && vbo_buf.contents;
                        Nv2aRtVshInput attrs[16] = {};
                        for (unsigned a = 0; valid && a < 16; a++) {
                            const Nv2aVshAttr *at = &batch->attr[a];
                            nv2a_rt_vsh_fallback_value(at->size, batch->imm_attr[a], attrs[a].immediate);
                            attrs[a].stride = at->stride;
                            attrs[a].size = at->size;
                            attrs[a].type = at->type;
                            if ((prog.input_mask & (1u << a)) && at->size && at->stride) {
                                int group = attr_group[a];
                                if (group < 0) { valid = 0; break; }
                                attrs[a].base = (const uint8_t *)vbo_buf.contents;
                                attrs[a].length = vbo_buf.length;
                                attrs[a].offset = groups[group].vbo_off + at->offset - groups[group].min_off;
                            }
                        }
                        if (valid)
                            valid = nv2a_rt_vsh_deform(attrs, prog.input_mask, span, constants,
                                                       (float *)view.contents, nv2a_vsh_run);
                        if (valid) {
                            if (alpha_diag)
                                recorded = nv2a_metal_rt_record_alpha_draw(view, 0, 12, span, ibo_buf, ibo_off,
                                            tri_count, phys, constants, target->guest_w, target->guest_h, 1);
                            else
                                recorded = nv2a_metal_rt_record_view_draw(view, 0, 12, span, ibo_buf, ibo_off,
                                            tri_count, phys, constants, target->guest_w, target->guest_h);
                        }
                    }
                }
                rt_diag_record_program(&prog, tri_count, recorded);
                if (alpha_diag)
                    rt_diag_alpha_material(&prog, state, textures, texture_count, recorded);
                /* Preserve a restricted, observed material's inputs per
                 * instance for future alpha-aware traversal. Nothing in the
                 * current shadow kernel consumes these snapshots. */
                if (recorded && alpha_diag && (getenv("RECOMP_RT_DIAG_ALPHA_SNAPSHOT") ||
                    getenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW")) &&
                    prog.hash == 0xcacfe14ee2ceaf61ull && !combiner && texture_count == 1 &&
                    textures[0].texture.color == 0x0fu && state->alpha_func == 518u &&
                    !bound[0].is_cube && bound[0].tex && bound[0].samp &&
                    vbo_buf.contents && span && span <= 65536u) {
                    Nv2aRtVshInput attrs[16] = {};
                    int valid = 1;
                    for (unsigned a = 0; a < 16; a++) {
                        const Nv2aVshAttr *at = &batch->attr[a];
                        nv2a_rt_vsh_fallback_value(at->size, batch->imm_attr[a], attrs[a].immediate);
                        attrs[a].stride = at->stride;
                        attrs[a].size = at->size;
                        attrs[a].type = at->type;
                        if ((prog.input_mask & (1u << a)) && at->size && at->stride) {
                            int group = attr_group[a];
                            if (group < 0) { valid = 0; break; }
                            attrs[a].base = (const uint8_t *)vbo_buf.contents;
                            attrs[a].length = vbo_buf.length;
                            attrs[a].offset = groups[group].vbo_off + at->offset - groups[group].min_off;
                        }
                    }
                    Nv2aRtAlphaVarying *values = (Nv2aRtAlphaVarying *)malloc((size_t)span * sizeof(*values));
                    const float scale[2] = {batch->tex_u_scale[0], batch->tex_v_scale[0]};
                    if (valid && values &&
                        nv2a_rt_vsh_alpha_varyings(attrs, prog.input_mask, span, scale, values, nv2a_vsh_run))
                        nv2a_metal_rt_attach_alpha_material(values, span, ibo_buf, ibo_off, tri_count,
                                                           bound[0].tex, bound[0].samp, state->alpha_ref & 255u);
                    free(values);
                }
                if (recorded) {
                    s_rt_diag_opaque_draws++;
                    s_rt_diag_opaque_depth = dt;
                    s_rt_diag_opaque_depth_texture = dt ? dt->tex : nil;
                    s_rt_diag_opaque_target = target;
                }
            }
            bool light_pass = cube_blend || shadow_vol ||
                              (state->blend_enable && b_src == MTLBlendFactorOne &&
                               b_dst == MTLBlendFactorOne);
            static int light_diag = -1;
            if (light_diag < 0)
                light_diag = getenv("RECOMP_RT_LIGHT_DIAG") != NULL;
            if (light_diag && light_pass)
                nv2a_metal_rt_note_light_draw(vs->light_const_reg >= 0);
            if (vs->light_const_reg >= 0 && light_pass) {
                nv2a_metal_rt_record_light(nv2a_vsh_constants_ptr(), vs->light_const_reg,
                                           target->guest_w, target->guest_h);
            }
        }
#endif

        if (count_pixels)
            *passed_pixels = 0;
        if (write_color) {
            rt_color_history_note(target, textures, texture_count, bound, state, tri_count,
                                  draw, 'V', prog.hash);
            mark_target_dirty(target, draw);
            target->serial++;
            if (target->guest_w >= 512 && target->guest_h >= 384) {
                s_last_scene_target = target;
                if (!depth_on && !stencil_on && !cube_blend)
                    record_ui_rect(target, (float)draw.left, (float)draw.bottom,
                                   (float)draw.right, (float)draw.top,
                                   (float)target->guest_w, (float)target->guest_h);
            }
        }
        if (dt && (state->depth_write || (stencil_on && (state->stencil_write_mask & 255u)))) {
            dirty_depth(dt, draw);
            if (state->depth_write && rt_depth_provenance_enabled())
                nv2a_rt_depth_provenance_note(&s_rt_depth_provenance, dt, (__bridge const void *)dt->tex, target);
            if (state->depth_write)
                rt_depth_history('V', dt, target, tri_count,
                                 (state->depth_test_enable ? 1u : 0u) | (w_depth ? 2u : 0u) |
                                 (state->blend_enable ? 16u : 0u), state->depth_func, draw);
            if (state->depth_write && rt_depth_diag_enabled()) {
                dt->diag_draw_seq = ++s_rt_depth_diag_seq;
                dt->diag_draw_target = target;
                dt->diag_draw_count = tri_count;
                dt->diag_draw_func = state->depth_func;
                dt->diag_draw_flags = (state->depth_test_enable ? 1u : 0u) |
                    (w_depth ? 2u : 0u) | (shadow_vol ? 4u : 0u) |
                    (write_color ? 8u : 0u) | (state->blend_enable ? 16u : 0u);
                dt->diag_draw_rect = draw;
            }
            if (state->depth_write && target->guest_w >= 512 && target->guest_h >= 384) {
                s_last_scene_depth = dt;
                nv2a_rt_depth_selection_note(&s_last_scene_depth_selection, dt, (__bridge const void *)dt->tex);
            }
        }
        if (cube_blend)
            s_cube_blend_draws++;
        s_draws_vsh++;
        return 1;
    }
}

/* ── nv2a_metal_draw_flat (Pre-transformed 2D UI, XMV video, FFP fallback) ── */

/* A widescreen code mod renders 3D wide but keeps the shipped 4:3 HUD.  The
 * presenter stretches the 640x480 anamorphic buffer to the mod's aspect, so
 * the 2D draws must be compressed by (4:3)/aspect about the screen centre;
 * after the stretch they land in a centred 4:3 pillarbox with their original
 * proportions.  Both the flat and VSH paths apply it to NDC x through the
 * shared uniform.  The gate is the same RECOMP_WS_TOGGLE file the plugin uses,
 * re-read a few times a frame so one boot can capture both states. */
static float ui_pillarbox_scale(void)
{
    static float cached = 1.0f;
    static unsigned tick;
    static int logged;

    if ((tick++ & 63u) == 0u) {
        float aspect = nv2a_render_config_ws_aspect();
        cached = aspect > 0.0f ? (4.0f / 3.0f) / aspect : 1.0f;
        if (!logged && cached < 0.999f) {
            logged = 1;
            fprintf(stderr, "[MOD] 2D HUD pillarbox: x scale %.4f for aspect %.4f\n",
                    (double)cached, (double)aspect);
            fflush(stderr);
        }
    }
    return cached;
}

extern "C" int nv2a_metal_draw_flat(const Nv2aSurface *surface, const Nv2aAccelVertex *vertices,
                                    uint32_t count, const Nv2aAccelTexture *textures,
                                    unsigned texture_count, const Nv2aRenderState *state,
                                    float *depth, uint32_t depth_stride, uint32_t *passed_pixels)
{
    @autoreleasepool {
        const Nv2aCombinerProgram *combiner = state->combiner;
        unsigned width = surface->width, height = surface->height;
        int count_pixels = passed_pixels != NULL;
        int write_color = state->color_mask != 0;
        int stencil_on = !metal_diag_no_stencil() && state->stencil_enable != 0;
        int depth_on = state->depth_test_enable || state->depth_write;

        if (!vertices || !count || (count % 3u) || texture_count > 4 ||
            (texture_count && !textures) ||
            (!combiner && texture_count == 4 && !textures[2].texture.face_stride) ||
            state->clip_x >= width || state->clip_y >= height ||
            !width || !height || width > 4096 || height > 1024 ||
            (surface->pitch % 4u) || surface->pitch < width * 4u ||
            surface->pitch / 4u > 4096 || surface->bytes_per_pixel != 4)
            return 0;

        int state_ok = 1;
        MTLBlendFactor b_src = MTLBlendFactorOne, b_dst = MTLBlendFactorZero;
        MTLBlendOperation b_op = MTLBlendOperationAdd;
        if (write_color && state->blend_enable) {
            b_src = gl_to_mtl_blend_factor(state->blend_src, &state_ok);
            b_dst = gl_to_mtl_blend_factor(state->blend_dst, &state_ok);
            b_op  = gl_to_mtl_blend_op(state->blend_eq, &state_ok);
            if (!state_ok) return 0;
        }
        if ((depth_on || stencil_on) && (!depth || depth_stride != ZBUF_W ||
                                         width > ZBUF_W || height > ZBUF_H))
            return 0;
        if (stencil_on) {
            if (state->stencil_func < 0x200 || state->stencil_func > 0x207) return 0;
            gl_to_mtl_stencil_op(state->stencil_fail, &state_ok);
            gl_to_mtl_stencil_op(state->stencil_zfail, &state_ok);
            gl_to_mtl_stencil_op(state->stencil_zpass, &state_ok);
            if (!state_ok) return 0;
        }
        if (state->depth_test_enable && (state->depth_func < 0x200 || state->depth_func > 0x207))
            return 0;

        float left = (float)width, bottom = (float)height, right = 0.0f, top = 0.0f;
        for (uint32_t i = 0; i < count; i++) {
            const Nv2aVertex *v = &vertices[i].base;
            if (!isfinite(v->x) || !isfinite(v->y) || ((depth_on) && !isfinite(v->z)))
                return 0;
            left = fminf(left, v->x);
            bottom = fminf(bottom, v->y);
            right = fmaxf(right, v->x);
            top = fmaxf(top, v->y);
        }
        unsigned x = (unsigned)floorf(fmaxf(left, (float)state->clip_x));
        unsigned y = (unsigned)floorf(fmaxf(bottom, (float)state->clip_y));
        if ((float)x >= fminf(right, (float)width) || (float)y >= fminf(top, (float)height)) {
            if (passed_pixels) *passed_pixels = 0;
            return 1;
        }
        unsigned draw_w = (unsigned)ceilf(fminf(right, (float)width)) - x;
        unsigned draw_h = (unsigned)ceilf(fminf(top, (float)height)) - y;
        if (!draw_w || !draw_h) {
            if (passed_pixels) *passed_pixels = 0;
            return 1;
        }

        if (!ensure_initialized())
            return 0;
        if (state->cull_enable && state->cull_face == 0x0408) {
            if (passed_pixels) *passed_pixels = 0;
            return 1;
        }

        ColorTarget *target = use_color_target(surface);

        /* Only 2D draws that do not fill the frame: a full-screen wash is the
         * scene (or a fade), not the HUD. */
        float ui_scale = 1.0f;
        if (!depth_on && !stencil_on
            && (uint64_t)draw_w * 10u < (uint64_t)width * 9u
            && (uint64_t)draw_h * 10u < (uint64_t)height * 9u)
            ui_scale = ui_pillarbox_scale();

        /* A cutscene can be a large textured 2D quad over the 3D scene. Log
         * its shape and texture so a bad composite can be attributed to the
         * draw rather than guessed at. Silent unless RECOMP_FLAT_DIAG is set. */
        {
            static unsigned flat_diag;
            const char *want = getenv("RECOMP_FLAT_DIAG");
            if (want && want[0] != '0' && texture_count && flat_diag < 24u
                && (uint64_t)draw_w * draw_h > (uint64_t)width * height / 8u) {
                float u0 = vertices[0].base.u, u1 = u0;
                float v0 = vertices[0].base.v, v1 = v0;
                for (uint32_t i = 1; i < count; i++) {
                    u0 = fminf(u0, vertices[i].base.u);
                    u1 = fmaxf(u1, vertices[i].base.u);
                    v0 = fminf(v0, vertices[i].base.v);
                    v1 = fmaxf(v1, vertices[i].base.v);
                }
                fprintf(stderr,
                        "[FLAT] surface=%ux%u draw=%ux%u+%u+%u ui_scale=%.4f "
                        "depth=%d stencil=%d tex0=%ux%u color=0x%X off=0x%08X "
                        "uv=(%.2f,%.2f)-(%.2f,%.2f)\n",
                        width, height, draw_w, draw_h, x, y, (double)ui_scale,
                        depth_on, stencil_on,
                        textures[0].texture.width, textures[0].texture.height,
                        textures[0].texture.color, textures[0].texture.offset,
                        (double)u0, (double)v0, (double)u1, (double)v1);
                fflush(stderr);
                flat_diag++;
            }
        }

        BoundStageTex bound[4] = {};
        id<MTLTexture> cube_tex = s_dummy_cube;
        id<MTLSamplerState> cube_samp = s_util_linear_samp;
        for (unsigned st = 0; st < texture_count; st++) {
            if (combiner && (combiner->stage_mode[st] < 1 || combiner->stage_mode[st] > 3) &&
                combiner->stage_mode[st] != 9 && combiner->stage_mode[st] != 14 &&
                combiner->stage_mode[st] != 33 && combiner->stage_mode[st] != 34)
                continue;
            if (!prepare_stage_texture(&textures[st], st, target, write_color, &bound[st]))
                return 0;
            if (bound[st].is_cube) {
                cube_tex = bound[st].tex;
                cube_samp = bound[st].samp;
            }
        }

        NvRect draw = {x, y, x + draw_w, y + draw_h};
        if (write_color) {
            NvRect uploads[4];
            unsigned nu = missing_rectangles(draw, target->has_valid ? &target->valid : NULL, uploads);
            for (unsigned i = 0; i < nu; i++)
                seed_color_rect(target, uploads[i]);
            if (target->has_valid) rect_union(&target->valid, draw);
            else target->valid = draw;
            target->has_valid = 1;
        }

        uint8_t *stencil = state->zeta_stencil ? state->zeta_stencil : state->stencil_pixels;
        DepthTarget *dt = NULL;
        if (depth_on || stencil_on) {
            dt = use_depth_target(depth, stencil, target->guest_w, target->guest_h,
                                  target->host_w, target->host_h, target->sample_count);
            cover_depth(dt, draw);
        }

        int clip_stage = 0;
        if (combiner)
            for (unsigned st = 0; st < 4; st++)
                clip_stage |= (combiner->stage_mode[st] == 5);
        int early_z = !state->alpha_test_enable && !clip_stage;
        PshShaderEntry *ps = get_psh_shader(combiner, 0, early_z);
        if (!ps || !ps->fn)
            return 0;

        PsoKey pk;
        memset(&pk, 0, sizeof pk);
        pk.vsh_id = 0; /* built-in flat_vsh_main */
        pk.psh_id = ps->shader_id;
        pk.color_fmt = (uint32_t)target->format;
        pk.depth_fmt = dt ? (uint32_t)MTLPixelFormatDepth32Float_Stencil8 : (uint32_t)MTLPixelFormatInvalid;
        pk.sample_count = (uint8_t)target->sample_count;
        pk.color_mask = (uint8_t)nv2a_to_mtl_color_mask(state->color_mask);
        if (write_color && state->blend_enable) {
            pk.blend_enable = 1;
            pk.src_rgb = pk.src_a = (uint8_t)b_src;
            pk.dst_rgb = pk.dst_a = (uint8_t)b_dst;
            pk.op_rgb  = pk.op_a  = (uint8_t)b_op;
        }
        id<MTLRenderPipelineState> pso = get_draw_pso(s_flat_vsh_fn, ps->fn, pk);
        if (!pso)
            return 0;

        size_t vbytes = (size_t)count * sizeof(Nv2aAccelVertex);
        size_t vbo_off = alloc_vbo_in_ring(vbytes, vertices);
        if (vbo_off == (size_t)-1)
            return 0;
        id<MTLBuffer> vbo_buf = s_vbo_ring[s_vbo_idx];

        VshUniformsHost vu;
        memset(&vu, 0, sizeof vu);
        vu.surface_size = simd_make_float2((float)target->guest_w, (float)target->guest_h);
        vu.ui_params = simd_make_float4(ui_scale, 0.0f, 0.0f, 0.0f);

        FragUniformsHost fu;
        fill_frag_uniforms(&fu, state, combiner, texture_count, 0, 0, 0, 1.0f);
        /* Keep UI / 2D flat draws razor sharp without negative LOD shimmer or procedural grain. */
        fu.lod_bias = 0.0f;
        fu.detail_enable = 0;

        size_t vu_off = 0, fu_off = 0;
        id<MTLBuffer> vu_buf = alloc_uniform(&vu, sizeof vu, &vu_off);
        id<MTLBuffer> fu_buf = alloc_uniform(&fu, sizeof fu, &fu_off);
        if (!vu_buf || !fu_buf)
            return 0;

        uint32_t vis_slot = count_pixels ? alloc_vis_slot() : 0u;
        id<MTLRenderCommandEncoder> enc = begin_scene_encoder(target, dt, 0, {}, 0, 1.0, 0, 0);
        [enc setRenderPipelineState:pso];

        if (dt) {
            DssKey dk = {};
            dk.depth_test = (depth_on || stencil_on) ? 1 : 0;
            dk.depth_func = (uint8_t)(state->depth_test_enable ? gl_to_mtl_compare(state->depth_func)
                                                               : MTLCompareFunctionAlways);
            dk.depth_write = state->depth_write ? 1 : 0;
            dk.stencil_enable = stencil_on ? 1 : 0;
            if (stencil_on) {
                dk.stencil_func  = (uint8_t)gl_to_mtl_compare(state->stencil_func);
                dk.stencil_rmask = (uint8_t)(state->stencil_func_mask & 0xFFu);
                dk.stencil_wmask = (uint8_t)(state->stencil_write_mask & 0xFFu);
                dk.stencil_fail  = (uint8_t)gl_to_mtl_stencil_op(state->stencil_fail, NULL);
                dk.stencil_zfail = (uint8_t)gl_to_mtl_stencil_op(state->stencil_zfail, NULL);
                dk.stencil_zpass = (uint8_t)gl_to_mtl_stencil_op(state->stencil_zpass, NULL);
            }
            [enc setDepthStencilState:get_dss(dk)];
            if (stencil_on)
                [enc setStencilReferenceValue:(state->stencil_ref & 0xFFu)];
        }

        if (state->cull_enable && (state->cull_face == 0x0404 || state->cull_face == 0x0405) &&
            (state->front_face == 0x0900 || state->front_face == 0x0901)) {
            [enc setFrontFacingWinding:(state->front_face == 0x0900)
                                       ? MTLWindingClockwise
                                       : MTLWindingCounterClockwise];
            [enc setCullMode:(state->cull_face == 0x0404) ? MTLCullModeFront : MTLCullModeBack];
        } else {
            [enc setCullMode:MTLCullModeNone];
        }
        [enc setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];

        if (write_color && state->blend_enable) {
            simd_float4 bc = unpack_rgba_simd(state->blend_color);
            [enc setBlendColorRed:bc.x green:bc.y blue:bc.z alpha:bc.w];
        }

        NvRect clip_r = {state->clip_x, state->clip_y, width, height};
        NvRect hr = scale_rect_to_host(clip_r, target->guest_w, target->guest_h,
                                     target->host_w, target->host_h);
        MTLScissorRect sc = {hr.left, hr.bottom, hr.right - hr.left, hr.top - hr.bottom};
        [enc setScissorRect:sc];

        if (count_pixels) {
            [enc setVisibilityResultMode:MTLVisibilityResultModeCounting offset:vis_slot * sizeof(uint64_t)];
            s_enc_vis_active = 1;
        } else if (s_enc_vis_active) {
            [enc setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
            s_enc_vis_active = 0;
        }

        [enc setVertexBuffer:vu_buf offset:vu_off atIndex:0];
        [enc setVertexBuffer:vbo_buf offset:vbo_off atIndex:1];
        [enc setFragmentBuffer:fu_buf offset:fu_off atIndex:0];
        for (unsigned st = 0; st < 4; st++) {
            id<MTLTexture> t2d = (bound[st].tex && !bound[st].is_cube) ? bound[st].tex : s_dummy_2d;
            id<MTLSamplerState> smp = (bound[st].samp && !bound[st].is_cube) ? bound[st].samp : s_util_linear_samp;
            [enc setFragmentTexture:t2d atIndex:st];
            [enc setFragmentSamplerState:smp atIndex:st];
        }
        [enc setFragmentTexture:cube_tex atIndex:4];
        [enc setFragmentSamplerState:cube_samp atIndex:4];

        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:count];

        if (count_pixels)
            *passed_pixels = 0;
        if (write_color) {
            rt_color_history_note(target, textures, texture_count, bound, state, count / 3u,
                                  draw, 'F', 0);
            mark_target_dirty(target, draw);
            target->serial++;
            if (target->guest_w >= 512 && target->guest_h >= 384) {
                s_last_scene_target = target;
                if (!depth_on && !stencil_on) {
                    float ui_x0 = (float)x, ui_x1 = (float)(x + draw_w);
                    if (ui_scale < 0.999f) {
                        float cx = (float)target->guest_w * 0.5f;
                        ui_x0 = cx + (ui_x0 - cx) * ui_scale;
                        ui_x1 = cx + (ui_x1 - cx) * ui_scale;
                    }
                    record_ui_rect(target, ui_x0, (float)y, ui_x1, (float)(y + draw_h),
                                   (float)target->guest_w, (float)target->guest_h);
                }
            }
        }
        if (dt && (state->depth_write || (stencil_on && (state->stencil_write_mask & 255u)))) {
            dirty_depth(dt, draw);
            if (state->depth_write && rt_depth_provenance_enabled())
                nv2a_rt_depth_provenance_note(&s_rt_depth_provenance, dt, (__bridge const void *)dt->tex, target);
            if (state->depth_write && !state->blend_enable)
                nv2a_rt_depth_snapshot_invalidate(&s_rt_depth_snapshot, dt);
            if (state->depth_write)
                rt_depth_history('F', dt, target, count / 3u,
                                 (state->depth_test_enable ? 1u : 0u) |
                                 (state->blend_enable ? 16u : 0u), state->depth_func, draw);
            if (state->depth_write && rt_depth_diag_enabled()) {
                dt->diag_draw_seq = ++s_rt_depth_diag_seq;
                dt->diag_draw_target = target;
                dt->diag_draw_count = count / 3u;
                dt->diag_draw_func = state->depth_func;
                dt->diag_draw_flags = (state->depth_test_enable ? 1u : 0u) |
                    (write_color ? 8u : 0u) | (state->blend_enable ? 16u : 0u) | 32u;
                dt->diag_draw_rect = draw;
            }
        }
        s_draws_flat++;
        return 1;
    }
}

/* ── nv2a_metal_clear ── */

extern "C" unsigned nv2a_metal_clear(const Nv2aSurface *surface, unsigned flags, uint32_t argb,
                                     float depth, unsigned stencil, unsigned left, unsigned bottom,
                                     unsigned right, unsigned top, float *zbuf, uint8_t *stencil_buf)
{
    @autoreleasepool {
        if (!ensure_initialized())
            return 0;
        if (right > surface->width) right = surface->width;
        if (top > surface->height) top = surface->height;
        if (left >= right || bottom >= top)
            return 0;

        NvRect r = {left, bottom, right, top};
        unsigned handled = 0;
        int want_color = (flags & 0xF0u) && surface->bytes_per_pixel == 4 &&
                         (surface->pitch % 4u) == 0 && surface->pitch / 4u <= 4096 &&
                         surface->height <= 1024;
        int want_ds = (flags & 3u) && zbuf && right <= ZBUF_W && top <= ZBUF_H;
        if (!want_color && !want_ds)
            return 0;

        ColorTarget *target = want_color ? use_color_target(surface) : NULL;
        unsigned gw = target ? target->guest_w : (surface->pitch / 4u ? surface->pitch / 4u : surface->width);
        unsigned gh = target ? target->guest_h : (surface->height ? surface->height : 1u);
        uint32_t hw = gw, hh = gh;
        unsigned samples = 1u;
        if (target) {
            hw = target->host_w;
            hh = target->host_h;
            samples = target->sample_count;
        } else {
            const Nv2aRenderConfig *cfg = nv2a_render_config_get();
            nv2a_render_config_target_size(cfg, gw, gh, &hw, &hh);
            samples = (gw >= 512 && gh >= 384 && cfg->msaa_sample_count > 1)
                      ? (unsigned)cfg->msaa_sample_count : 1u;
        }
        DepthTarget *dt = want_ds ? use_depth_target(zbuf, stencil_buf, gw, gh, hw, hh, samples) : NULL;

        if (target) {
            NvRect uploads[4];
            unsigned count = missing_rectangles(r, target->has_valid ? &target->valid : NULL, uploads);
            for (unsigned i = 0; i < count; i++) {
                NvRect u = uploads[i];
                if ((flags & 0xF0u) == 0xF0u &&
                    u.left >= r.left && u.right <= r.right &&
                    u.bottom >= r.bottom && u.top <= r.top)
                    continue;
                seed_color_rect(target, u);
            }
            if (target->has_valid) rect_union(&target->valid, r);
            else target->valid = r;
            target->has_valid = 1;
        }
        if (dt) {
            if ((flags & 3u) != 3u) {
                cover_depth(dt, r);
            } else {
                NvRect uploads[4];
                unsigned count = missing_rectangles(r, dt->has_valid ? &dt->valid : NULL, uploads);
                for (unsigned i = 0; i < count; i++) {
                    NvRect u = uploads[i];
                    if (!(u.left >= r.left && u.right <= r.right &&
                          u.bottom >= r.bottom && u.top <= r.top))
                        seed_depth_rect(dt, u);
                }
                if (dt->has_valid) rect_union(&dt->valid, r);
                else dt->valid = r;
                dt->has_valid = 1;
            }
        }

        double clear_d = depth > 16777215.0f ? 1.0 : (depth > 0.0f ? (double)depth / 16777215.0 : 0.0);
        MTLClearColor cc = MTLClearColorMake((double)((argb >> 16) & 0xFFu) / 255.0,
                                             (double)((argb >>  8) & 0xFFu) / 255.0,
                                             (double)((argb      ) & 0xFFu) / 255.0,
                                             (double)((argb >> 24) & 0xFFu) / 255.0);

        int full_rect = (left == 0 && bottom == 0 && right >= gw && top >= gh);
        int full_rgba = !want_color || ((flags & 0xF0u) == 0xF0u);
        if (dt && (flags & 1u))
            rt_depth_forget_replaced_scene(dt);
        if (dt && (flags & 1u))
            rt_depth_history('C', dt, target, 0, full_rect ? 1u : 0u, 0, r);
        if (dt && (flags & 1u) && rt_depth_diag_enabled()) {
            dt->diag_clear_seq = ++s_rt_depth_diag_seq;
            dt->diag_clear_depth = clear_d;
            dt->diag_clear_full = full_rect;
        }

        if (full_rect && want_ds && (flags & 1u) && gw >= 512 && gh >= 384)
            s_ui_rect_count = 0;

        if (full_rect && full_rgba) {
            /* Fast TBDR hardware tile clear (zero overdraw!). */
            begin_scene_encoder(target, dt,
                                want_color ? 1 : 0, cc,
                                (want_ds && (flags & 1u)) ? 1 : 0, clear_d,
                                (want_ds && (flags & 2u)) ? 1 : 0, stencil & 0xFFu);
        } else {
            /* Partial-rect or channel-masked clear via scissored fullscreen triangle. */
            id<MTLRenderCommandEncoder> enc = begin_scene_encoder(target, dt, 0, cc, 0, clear_d, 0, 0);
            NvRect hr = scale_rect_to_host(r, gw, gh, hw, hh);
            MTLScissorRect sc = {hr.left, hr.bottom, hr.right - hr.left, hr.top - hr.bottom};
            [enc setScissorRect:sc];
            [enc setCullMode:MTLCullModeNone];
            if (s_enc_vis_active) {
                [enc setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
                s_enc_vis_active = 0;
            }
            struct { float color[4]; float d; float pad[3]; } cp = {
                {(float)cc.red, (float)cc.green, (float)cc.blue, (float)cc.alpha},
                (float)clear_d, {0, 0, 0}
            };
            MTLColorWriteMask cm = want_color ? clear_flags_to_mtl_mask(flags) : MTLColorWriteMaskNone;
            int write_d = (want_ds && (flags & 1u)) ? 1 : 0;
            int write_s = (want_ds && (flags & 2u)) ? 1 : 0;
            UtilPsoKey pk = {
                (uint8_t)(write_d ? 1 : 0),
                (uint8_t)samples,
                (uint8_t)cm,
                (uint8_t)(dt ? 1 : 0),
                (uint32_t)(target ? target->format : MTLPixelFormatInvalid)
            };
            id<MTLRenderPipelineState> pso = get_util_pso(pk);
            if (pso) {
                [enc setRenderPipelineState:pso];
                if (dt) {
                    DssKey dk = {};
                    dk.depth_test = 1;
                    dk.depth_func = (uint8_t)MTLCompareFunctionAlways;
                    dk.depth_write = (uint8_t)write_d;
                    dk.stencil_enable = (uint8_t)write_s;
                    if (write_s) {
                        dk.stencil_func = (uint8_t)MTLCompareFunctionAlways;
                        dk.stencil_rmask = 0xFF;
                        dk.stencil_wmask = 0xFF;
                        dk.stencil_fail = (uint8_t)MTLStencilOperationReplace;
                        dk.stencil_zfail = (uint8_t)MTLStencilOperationReplace;
                        dk.stencil_zpass = (uint8_t)MTLStencilOperationReplace;
                    }
                    [enc setDepthStencilState:get_dss(dk)];
                    if (write_s)
                        [enc setStencilReferenceValue:(stencil & 0xFFu)];
                }
                [enc setFragmentBytes:&cp length:sizeof cp atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            }
        }

        if (target) {
            mark_target_dirty(target, r);
            target->serial++;
            handled |= flags & 0xF0u;
        }
        if (dt) {
            dirty_depth(dt, r);
            handled |= flags & 3u;
        }
        return handled;
    }
}

/* ── Scanout, Surface Sync, Guest Writes & Contiguous Free Discard ── */

static ColorTarget *find_scanout_target(uint32_t address, uint64_t bytes)
{
    ColorTarget *best = NULL;
    uint32_t phys = address & 0x03FFFFFFu;
    for (unsigned i = 0; i < COLOR_TARGETS; i++) {
        ColorTarget *t = &s_color_targets[i];
        if (!t->in_use || !t->has_valid)
            continue;
        if ((t->surface.color_va & 0x03FFFFFFu) == phys)
            return t;
        if (bytes && target_rows_overlap(t, t->valid, address, bytes)) {
            if (!best || t->last_used > best->last_used)
                best = t;
        }
    }
    return best;
}

static void publish_scanout_to_metal_layer(uint32_t address, uint64_t bytes)
{
    ColorTarget *t = find_scanout_target(address, bytes);
    id<MTLTexture> pub_tex = nil;
    id<MTLTexture> rt_mask = nil;
    id<MTLTexture> rt_reference_mask = nil;
    id<MTLBuffer> color_marker = nil;
    uint32_t pub_w = 0, pub_h = 0;
    int is_hdr = 0;

    if (t && t->tex) {
        /* End active render pass so MSAA resolves into t->tex! */
        end_active_encoder();

        id<MTLCommandBuffer> cmd = ensure_cmd_buffer();
        id<MTLTexture> dst = nv2a_metal_new_present_copy(s_device, cmd, t->tex);
        if (!dst) {
            fprintf(stderr, "[NV2A METAL] color snapshot allocation or blit failed; dropping presentation\n");
#ifdef HAVE_NV2A_METAL_RT
            nv2a_metal_rt_reset_frame();
#endif
            commit_cmd_buffer(0);
            s_rt_color_history_count = s_rt_depth_history_count = 0;
            s_rt_color_post_writes = 0;
            s_rt_prior_color_destination = NULL;
            s_rt_prior_color_texture = nil;
            nv2a_rt_depth_snapshot_reset(&s_rt_depth_snapshot);
            nv2a_rt_depth_provenance_reset(&s_rt_depth_provenance);
            nv2a_rt_depth_provenance_reset(&s_rt_saved_depth_provenance);
            s_rt_diag_opaque_draws = 0;
            s_rt_diag_opaque_depth = NULL;
            s_rt_diag_opaque_depth_texture = nil;
            s_rt_diag_opaque_target = NULL;
            s_ui_rect_count = 0;
            return;
        }

        if (rt_color_history_enabled()) {
            static uint64_t history_frames = 0;
            static unsigned interval = 0;
            if (!interval) {
                const char *value = getenv("RECOMP_RT_COLOR_HISTORY_INTERVAL");
                char *end = NULL;
                unsigned long parsed = value ? strtoul(value, &end, 10) : 0;
                interval = value && end != value && !*end && parsed >= 1 && parsed <= 300
                    ? (unsigned)parsed : 300u;
            }
            if ((++history_frames % interval) == 0) {
                unsigned first = s_rt_color_history_count > 256u ? s_rt_color_history_count - 256u : 0;
                const RtColorEvent *last = s_rt_color_history_count
                    ? &s_rt_color_history[(s_rt_color_history_count - 1u) % 256u] : NULL;
                fprintf(stderr, "[RT COLOR HISTORY] scanout_no=%llu events=%u scanout=%08x requested=%08x exact=%u prior_target=%u prior_texture=%u prior_serial=%u current_target=%u current_texture=%u current_serial=%u serial_delta=%u post_writes=%u post_tris=%u post_blend=%u post_depth_write=%u\n",
                        (unsigned long long)history_frames, s_rt_color_history_count, t->surface.color_va,
                        address, (t->surface.color_va & 0x03ffffffu) == (address & 0x03ffffffu),
                        s_rt_prior_color_destination == t,
                        s_rt_prior_color_texture && s_rt_prior_color_texture == t->tex,
                        s_rt_prior_color_destination == t && s_rt_prior_color_serial == t->serial,
                        last && last->destination_target == t,
                        last && last->destination_target == t && last->destination_texture == (__bridge const void *)t->tex,
                        last && last->destination_target == t && last->destination_serial_after_draw == t->serial,
                        last && last->destination_target == t ? t->serial - last->destination_serial_after_draw : 0u,
                        last && last->destination_target == t ? s_rt_color_post_writes : 0u,
                        last && last->destination_target == t && s_rt_color_post_writes ? s_rt_color_post_triangles : 0u,
                        last && last->destination_target == t && s_rt_color_post_writes ? s_rt_color_post_blend : 0u,
                        last && last->destination_target == t && s_rt_color_post_writes ? s_rt_color_post_depth_write : 0u);
                for (unsigned i = first; i < s_rt_color_history_count; i++) {
                    const RtColorEvent &event = s_rt_color_history[i % 256u];
                    fprintf(stderr, "[RT COLOR HISTORY] dst=%08x src=%08x stage=%u tris=%u blend=%u depth_write=%u binding=%u\n",
                            event.destination, event.source, event.stage, event.triangles,
                            event.blend, event.depth_write, event.binding);
                }
                if (getenv("RECOMP_RT_POST_HISTORY") && last && last->destination_target == t) {
                    unsigned begin = s_rt_color_post_writes > 16u ? s_rt_color_post_writes - 16u : 0;
                    for (unsigned i = begin; i < s_rt_color_post_writes; i++) {
                        const RtPostColorWrite &write = s_rt_post_color_history[i % 16u];
                        fprintf(stderr, "[RT POST WRITE] n=%u kind=%c tris=%u blend=%u src=%x dst=%x depth_write=%u alpha=%u textures=%u vsh=%016llx rect=%u,%u,%u,%u\n",
                                i, write.kind, write.triangles, write.blend, write.blend_src, write.blend_dst,
                                write.depth_write, write.alpha_test, write.texture_count,
                                (unsigned long long)write.vertex_shader, write.rect.left, write.rect.bottom,
                                write.rect.right, write.rect.top);
                    }
                }
                if (rt_ui_history_enabled()) {
                    for (unsigned i = 0; i < s_ui_rect_count; i++) {
                        const MetalUiRect &rect = s_ui_rects[i];
                        const char *origin = s_ui_rect_mixed[i] ? "mixed" :
                            s_ui_rect_origins[i] == t && s_ui_rect_origin_textures[i] == (__bridge const void *)t->tex ? "scanout" : "other";
                        int last_target = !s_ui_rect_mixed[i] && last &&
                            s_ui_rect_origins[i] == last->destination_target &&
                            s_ui_rect_origin_textures[i] == last->destination_texture;
                        fprintf(stderr, "[RT UI HISTORY] index=%u origin=%s origin_va=%08x last_destination=%u rect=%.5f,%.5f,%.5f,%.5f\n",
                                i, origin, s_ui_rect_origin_addresses[i], last_target,
                                rect.min_x, rect.min_y, rect.max_x, rect.max_y);
                    }
                }
            }
            /* Remember the last sampled-color draw's actual destination and
             * version. A matching address alone cannot rule out target reuse
             * or a later overwrite between the draw and the next flip. */
            s_rt_prior_color_destination = NULL;
            s_rt_prior_color_texture = nil;
            if (s_rt_color_history_count) {
                const RtColorEvent &last = s_rt_color_history[(s_rt_color_history_count - 1u) % 256u];
                if (last.destination_target && last.destination_target->in_use &&
                    (__bridge const void *)last.destination_target->tex == last.destination_texture) {
                    s_rt_prior_color_destination = last.destination_target;
                    s_rt_prior_color_texture = last.destination_target->tex;
                    s_rt_prior_color_serial = last.destination_serial_after_draw;
                }
            }
        }

        if (rt_depth_history_enabled()) {
            static uint64_t history_frames = 0;
            if ((++history_frames % 300u) == 0) {
                unsigned first = s_rt_depth_history_count > 128u ? s_rt_depth_history_count - 128u : 0;
                fprintf(stderr, "[RT DEPTH HISTORY] frame=%llu events=%u scanout=%08x\n",
                        (unsigned long long)history_frames, s_rt_depth_history_count, t->surface.color_va);
                for (unsigned i = first; i < s_rt_depth_history_count; i++) {
                    const RtDepthEvent &e = s_rt_depth_history[i % 128u];
                    fprintf(stderr, "[RT DEPTH HISTORY] %c slot=%u tris=%u flags=%u func=%x color=%08x rect=%u,%u,%u,%u\n",
                            e.kind, e.slot, e.count, e.flags, e.func, e.color,
                            e.rect.left, e.rect.bottom, e.rect.right, e.rect.top);
                }
            }
        }
#ifdef HAVE_NV2A_METAL_RT
        const Nv2aRenderConfig *cfg = nv2a_render_config_get();
        static uint64_t rt_depth_diag_frames = 0;
        if (rt_depth_diag_enabled() && s_last_scene_depth &&
            (++rt_depth_diag_frames == 1 || (rt_depth_diag_frames % 300u) == 0)) {
            DepthTarget *dt = s_last_scene_depth;
            fprintf(stderr, "[NV2A RT DEPTH] draw_seq=%llu clear_seq=%llu clear=%.9f full=%d "
                            "draw_target_matches=%d valid=%d samples=%u\n",
                    (unsigned long long)dt->diag_draw_seq, (unsigned long long)dt->diag_clear_seq,
                    dt->diag_clear_depth, dt->diag_clear_full, dt->diag_draw_target == t,
                    dt->has_valid, dt->sample_count);
            fprintf(stderr, "[NV2A RT DEPTH] scanout=%08x last_scene=%08x\n",
                    t->surface.color_va, s_last_scene_target ? s_last_scene_target->surface.color_va : 0);
            for (unsigned di = 0; di < DEPTH_TARGETS; ++di) {
                DepthTarget *candidate = &s_depth_targets[di];
                if (!candidate->in_use)
                    continue;
                fprintf(stderr, "[NV2A RT DEPTH] slot=%u selected=%d size=%ux%u draw_seq=%llu "
                                "clear_seq=%llu clear=%.9f draw_color=%08x valid=%d "
                                "triangles=%u flags=%u func=%x rect=%u,%u,%u,%u\n",
                        di, candidate == dt, candidate->host_w, candidate->host_h,
                        (unsigned long long)candidate->diag_draw_seq,
                        (unsigned long long)candidate->diag_clear_seq, candidate->diag_clear_depth,
                        candidate->diag_draw_target ? candidate->diag_draw_target->surface.color_va : 0,
                        candidate->has_valid, candidate->diag_draw_count, candidate->diag_draw_flags,
                        candidate->diag_draw_func, candidate->diag_draw_rect.left,
                        candidate->diag_draw_rect.bottom, candidate->diag_draw_rect.right,
                        candidate->diag_draw_rect.top);
            }
        }
        if (cfg->enable_hybrid_rt_shadows && s_last_scene_depth && s_last_scene_depth->in_use &&
            s_last_scene_depth->has_valid && s_last_scene_depth->tex &&
            nv2a_rt_depth_selection_matches(&s_last_scene_depth_selection, s_last_scene_depth,
                                            (__bridge const void *)s_last_scene_depth->tex) &&
            s_last_scene_depth->host_w == t->host_w && s_last_scene_depth->host_h == t->host_h) {
            id<MTLTexture> rt_depth = s_last_scene_depth->tex;
            bool used_saved_depth = false;
            if (nv2a_rt_depth_snapshot_matches(&s_rt_depth_snapshot, s_last_scene_depth,
                                               s_last_scene_depth->tex) && s_rt_diag_saved_depth &&
                s_rt_diag_saved_depth.width == t->host_w && s_rt_diag_saved_depth.height == t->host_h) {
                rt_depth = s_rt_diag_saved_depth;
                used_saved_depth = true;
            }
            rt_mask = nv2a_metal_rt_encode_shadows(cmd, rt_depth,
                                                   t->host_w, t->host_h);
            rt_reference_mask = nv2a_metal_rt_reference_mask();
            if (rt_mask && rt_depth_provenance_enabled()) {
                const Nv2aRtDepthProvenance *prov = used_saved_depth ? &s_rt_saved_depth_provenance : &s_rt_depth_provenance;
                Nv2aRtFrameStats stats = {};
                nv2a_metal_rt_get_frame_stats(&stats);
                int depth_match = nv2a_rt_depth_provenance_matches_depth(prov, s_last_scene_depth,
                                                                        (__bridge const void *)s_last_scene_depth->tex);
                fprintf(stderr, "[RT DEPTH PROVENANCE] frame=%llu source=%s writes_since_reset=%u latest_depth_match=%d latest_color_target_match=%d\n",
                        (unsigned long long)stats.frame, used_saved_depth ? "saved" : "current", prov->writes,
                        depth_match, depth_match && prov->color_target == t);
            }
            if (rt_mask && getenv("RECOMP_RT_DIAG_STAMP")) {
                id<MTLBuffer> marker = [s_device newBufferWithLength:8 options:MTLResourceStorageModeShared];
                Nv2aRtFrameStats stats = {};
                nv2a_metal_rt_get_frame_stats(&stats);
                if (nv2a_metal_encode_frame_marker(cmd, marker, (uint32_t)stats.frame))
                    color_marker = marker;
            }
        } else {
            nv2a_metal_rt_reset_frame();
        }
#endif
        /* Commit asynchronously (ZERO waitUntilCompleted!). */
        commit_cmd_buffer(0);
        pub_tex = dst;
        pub_w = t->host_w;
        pub_h = t->host_h;
        is_hdr = t->is_hdr;
    } else if (address) {
        /* Fallback for CPU-only splash screens written directly to guest RAM. */
        uint32_t phys = address & 0x03FFFFFFu;
        if (phys + 640u * 480u * 4u <= 0x04000000u) {
            MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:640 height:480 mipmapped:NO];
            cd.usage = MTLTextureUsageShaderRead;
            cd.storageMode = MTLStorageModeShared;
            id<MTLTexture> cpu_tex = [s_device newTextureWithDescriptor:cd];
            const uint8_t *src = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + address);
            [cpu_tex replaceRegion:MTLRegionMake2D(0, 0, 640, 480)
                       mipmapLevel:0 withBytes:src bytesPerRow:640u * 4u];
            pub_tex = cpu_tex;
            pub_w = 640;
            pub_h = 480;
            is_hdr = 0;
        }
    }

    /* Bound each diagnostic history to a scanout attempt, including misses. */
    if (!t || !t->tex) {
        s_rt_prior_color_destination = NULL;
        s_rt_prior_color_texture = nil;
    }
    s_rt_color_history_count = 0;
    s_rt_color_post_writes = 0;
    s_rt_depth_history_count = 0;
    nv2a_rt_depth_snapshot_reset(&s_rt_depth_snapshot);
    nv2a_rt_depth_provenance_reset(&s_rt_depth_provenance);
    nv2a_rt_depth_provenance_reset(&s_rt_saved_depth_provenance);
    s_rt_diag_opaque_draws = 0;
    s_rt_diag_opaque_depth = NULL;
    s_rt_diag_opaque_depth_texture = nil;
    s_rt_diag_opaque_target = NULL;
    if (pub_tex) {
        metal_present_publish_texture(s_device, s_queue, pub_tex, rt_mask, rt_reference_mask, color_marker, pub_w, pub_h, is_hdr,
                                      s_ui_rects, s_ui_rect_count);
        s_ui_rect_count = 0;
        s_scanout_direct++;
    }
}

static void sync_color_internal(uint32_t address, uint64_t bytes, unsigned reason)
{
    int check_repurposed = (reason == NV2A_FLUSH_TEXTURE ||
                            reason == NV2A_FLUSH_TEXTURE_UNKNOWN ||
                            reason == NV2A_FLUSH_TEXTURE_PALETTE ||
                            reason == NV2A_FLUSH_VERTEX ||
                            reason == NV2A_FLUSH_RT_SWITCH);
    nv2a_pb_drain_contig_frees();
    for (unsigned i = 0; i < COLOR_TARGETS; i++) {
        ColorTarget *t = &s_color_targets[i];
        if (!t->in_use || !t->has_dirty)
            continue;
        if (bytes && !target_rows_overlap(t, t->dirty, address, bytes))
            continue;
        if (check_repurposed && target_guest_repurposed(t)) {
            discard_target(t);
            continue;
        }
        sync_target_to_guest(t);
    }
}

extern "C" void nv2a_metal_sync_surfaces(uint32_t address, uint64_t bytes, unsigned attachments)
{
    @autoreleasepool {
        if (!s_initialized || s_initialized < 0)
            return;
        unsigned reason = NV2A_SYNC_REASON(attachments);
        if (reason >= NV2A_FLUSH_REASONS)
            reason = NV2A_FLUSH_UNSPECIFIED;

        if (attachments & (NV2A_SYNC_DEPTH | NV2A_SYNC_STENCIL)) {
            if (reason == NV2A_FLUSH_CLEAR) {
                for (unsigned i = 0; i < DEPTH_TARGETS; i++) {
                    if (s_depth_targets[i].in_use) {
                        if (s_enc_depth == &s_depth_targets[i])
                            end_active_encoder();
                        rt_depth_forget_replaced_scene(&s_depth_targets[i]);
                        s_depth_targets[i].has_valid = 0;
                        s_depth_targets[i].has_dirty = 0;
                    }
                }
            } else {
                const void *zd = NULL, *zs = NULL;
                int has_sw = (reason == NV2A_FLUSH_SOFTWARE && nv2a_pb_software_targets(&zd, &zs));
                for (unsigned i = 0; i < DEPTH_TARGETS; i++) {
                    DepthTarget *dt = &s_depth_targets[i];
                    if (!dt->in_use) continue;
                    if (has_sw && dt->zbuf != zd && (!zs || dt->stencil != zs))
                        continue;
                    export_depth_target(dt);
                    rt_depth_forget_replaced_scene(dt);
                    dt->has_valid = 0;
                }
            }
        }

        if (attachments & NV2A_SYNC_COLOR) {
            if (reason == NV2A_FLUSH_SCANOUT) {
                nv2a_metal_poll_visibility(0);
                static int want_dump = -1;
                if (want_dump < 0) {
                    const char *d1 = getenv("RECOMP_FB_DUMP");
                    const char *d2 = getenv("RECOMP_SDL_FRAME_CAPTURE");
                    want_dump = ((d1 && *d1) || (d2 && *d2)) ? 1 : 0;
                }
                if (metal_present_is_active() && !want_dump) {
                    publish_scanout_to_metal_layer(address, bytes);
                    return;
                }
                /* Headless or dump mode: read back into guest RAM. */
                nv2a_metal_poll_visibility(1);
#ifdef HAVE_NV2A_METAL_RT
                nv2a_metal_rt_reset_frame();
#endif
                sync_color_internal(address, bytes, reason);
                s_scanout_readback++;
                return;
            }
            sync_color_internal(address, bytes, reason);
        }
    }
}

extern "C" void nv2a_metal_guest_write(uint32_t address, uint64_t bytes)
{
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        ColorTarget *t = &s_color_targets[k];
        if (t->in_use && t->has_valid && !t->has_dirty &&
            target_rows_overlap(t, t->valid, address, bytes ? bytes : 0x04000000u))
            t->has_valid = 0;
    }
    invalidate_textures(address, bytes);
}

extern "C" void nv2a_metal_discard_range(uint32_t address, uint64_t bytes)
{
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        ColorTarget *t = &s_color_targets[k];
        if (!t->in_use)
            continue;
        if (!bytes) {
            if (t != s_enc_color)
                discard_target(t);
            continue;
        }
        if ((t->has_dirty && target_rows_overlap(t, t->dirty, address, bytes)) ||
            (t->has_valid && target_rows_overlap(t, t->valid, address, bytes)))
            discard_target(t);
    }
    invalidate_textures(address, bytes);
}
