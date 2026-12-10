/* Direct CAMetalLayer low-latency 4K presenter for Escape from Butcher Bay.
 *
 * Runs on a dedicated QOS_CLASS_USER_INTERACTIVE presenter pthread so
 * [CAMetalLayer nextDrawable] NEVER blocks the SDL main thread (keeping
 * controller and keyboard input polling at <= 2 ms latency).
 *
 * Pass order:
 *   1. Acquire CAMetalDrawable first, then late-latch the newest published
 *      scene texture (discarding any stale intermediate frames).
 *   2. Scene resolve / HDR-to-BGRA8Unorm + optional Hybrid RT shadow composite
 *   3. MTLFXSpatialScaler (1920x1080 -> 3840x2160 or 1920x1440 -> 2880x2160)
 *   4. Contrast Adaptive Sharpening (CAS) + CRT-to-sRGB gamma lift + aspect-fit
 *      into CAMetalLayer drawable
 *   5. Non-blocking presentation (default maximumDrawableCount = 2 for minimum
 *      compositor queue lag; configurable 2..3 via RECOMP_METAL_DRAWABLES,
 *      displaySyncEnabled = vsync, ZERO waitUntilCompleted). */
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <QuartzCore/CAMetalLayer.h>
#import <dispatch/dispatch.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "metal_present.h"
#include "nv2a_metal_rt.h"
#include "nv2a_glyphs.h"
#include "nv2a_render_config.h"
#include "warp_hotkeys.h"
#include "warp_probe.h"
#include "mod_manager.h"

extern "C" int mkb_is_captured(void);
extern "C" const char *xbox_InputControllerName(uint32_t dwPort);
extern "C" int xbox_InputConsumeToast(char *buf, size_t cap);

static NSString *const kPresentShaderSource = @R"(
#include <metal_stdlib>
using namespace metal;

struct PresentVertexOut {
    float4 pos [[position]];
    float2 uv;
};

struct PreScaleParams {
    float rt_strength;
    int   has_rt_mask;
    int   is_hdr;
    float pad;
};

struct CasParams {
    float2 inv_src_size;
    float2 dst_scale;
    float2 dst_offset;
    float  sharpness;
    float  inv_gamma;
    int    enable_cas;
    int    enable_hdr_out;
    float  edr_headroom;
    float  pad;
};

struct OsdParams {
    int   is_hdr_out;
    float pad0;
    float pad1;
    float pad2;
};

struct UiRectsBuf {
    uint   count;
    uint   pad0;
    uint   pad1;
    uint   pad2;
    float4 rects[32]; /* xy = min_uv, zw = max_uv */
};

static inline bool uv_in_ui_rect(float2 uv, constant UiRectsBuf &ui) {
    uint n = min(ui.count, 32u);
    for (uint i = 0u; i < n; i++) {
        float4 r = ui.rects[i];
        if (uv.x >= r.x && uv.x <= r.z && uv.y >= r.y && uv.y <= r.w)
            return true;
    }
    return false;
}

vertex PresentVertexOut present_vs(uint vid [[vertex_id]]) {
    PresentVertexOut o;
    float2 p = float2((vid == 1) ? 3.0f : -1.0f,
                      (vid == 2) ? -3.0f : 1.0f);
    o.pos = float4(p, 0.0f, 1.0f);
    o.uv  = float2((p.x + 1.0f) * 0.5f, (1.0f - p.y) * 0.5f);
    return o;
}

/* Prepare scene color for MTLFXSpatialScaler: composite optional Hybrid RT shadow
 * mask (without double-darkening pixels already in stencil shadow or 2D HUD UI)
 * and clamp/encode to BGRA8Unorm. */
fragment float4 prescale_fs(PresentVertexOut in [[stage_in]],
                            constant PreScaleParams &u [[buffer(0)]],
                            constant UiRectsBuf &ui [[buffer(1)]],
                            texture2d<float> scene_tex [[texture(0)]],
                            texture2d<float> rt_mask [[texture(1)]],
                            sampler lin_samp [[sampler(0)]]) {
    float4 c = scene_tex.sample(lin_samp, in.uv);
    if (u.has_rt_mask != 0 && !uv_in_ui_rect(in.uv, ui)) {
        float vis = rt_mask.sample(lin_samp, in.uv).r;
        float lum = dot(c.rgb, float3(0.2126f, 0.7152f, 0.0722f));
        /* Only modulate lit pixels so existing stencil shadows are not crushed twice. */
        float lit_weight = smoothstep(0.03f, 0.14f, lum);
        float factor = mix(1.0f, mix(1.0f - u.rt_strength, 1.0f, vis), lit_weight);
        c.rgb *= factor;
    }
    return float4(clamp(c.rgb, 0.0f, 1.0f), 1.0f);
}

/* AMD FidelityFX-style Contrast Adaptive Sharpening (CAS) + display gamma lift +
 * aspect-preserving letterbox/pillarbox composite into the CAMetalLayer drawable.
 * Softens sharpening inside 2D HUD / text regions to avoid ringing halos. */
fragment float4 cas_present_fs(PresentVertexOut in [[stage_in]],
                               constant CasParams &u [[buffer(0)]],
                               constant UiRectsBuf &ui [[buffer(1)]],
                               texture2d<float> src_tex [[texture(0)]],
                               sampler lin_samp [[sampler(0)]]) {
    float2 uv = (in.uv - u.dst_offset) / u.dst_scale;
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f) {
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    }

    float eff_sharp = uv_in_ui_rect(uv, ui) ? (u.sharpness * 0.18f) : u.sharpness;
    float3 col;
    if (u.enable_cas != 0 && eff_sharp > 0.001f) {
        float2 d = u.inv_src_size;
        float3 e = src_tex.sample(lin_samp, uv).rgb;
        float3 b = src_tex.sample(lin_samp, uv + float2(0.0f, -d.y)).rgb;
        float3 h = src_tex.sample(lin_samp, uv + float2(0.0f,  d.y)).rgb;
        float3 l = src_tex.sample(lin_samp, uv + float2(-d.x, 0.0f)).rgb;
        float3 r = src_tex.sample(lin_samp, uv + float2( d.x, 0.0f)).rgb;

        float3 a = src_tex.sample(lin_samp, uv + float2(-d.x, -d.y)).rgb;
        float3 c = src_tex.sample(lin_samp, uv + float2( d.x, -d.y)).rgb;
        float3 g = src_tex.sample(lin_samp, uv + float2(-d.x,  d.y)).rgb;
        float3 i = src_tex.sample(lin_samp, uv + float2( d.x,  d.y)).rgb;

        float3 mn = min(min(min(b, h), min(l, r)), e);
        float3 mx = max(max(max(b, h), max(l, r)), e);
        float3 mn2 = min(mn, min(min(a, c), min(g, i)));
        float3 mx2 = max(mx, max(max(a, c), max(g, i)));
        mn = (mn + mn2) * 0.5f;
        mx = (mx + mx2) * 0.5f;

        float3 rcp_mx = 1.0f / max(mx, float3(1e-4f));
        float3 amp = clamp(min(mn, 1.0f - mx) * rcp_mx, 0.0f, 1.0f);
        amp = sqrt(amp);

        float peak = -1.0f / mix(8.0f, 5.0f, clamp(eff_sharp, 0.0f, 1.0f));
        float3 w = amp * peak;
        float3 rcp_w = 1.0f / (1.0f + 4.0f * w);
        col = clamp(((b + h + l + r) * w + e) * rcp_w, 0.0f, 1.0f);
    } else {
        col = clamp(src_tex.sample(lin_samp, uv).rgb, 0.0f, 1.0f);
    }

    if (fabs(u.inv_gamma - 1.0f) > 0.001f) {
        col = pow(max(col, float3(0.0f)), float3(u.inv_gamma));
    }
    if (u.enable_hdr_out != 0) {
        /* Extended Linear sRGB output for macOS XDR / EDR displays: preserve
         * reference SDR midtones/shadows and smoothly boost bright 3D lights,
         * muzzle flashes, and Eyeshine above 0.72 luminance (skipping 2D UI). */
        float3 lin = pow(max(col, float3(0.0f)), float3(2.2f));
        if (!uv_in_ui_rect(uv, ui) && u.edr_headroom > 1.05f) {
            float lum = dot(col, float3(0.2126f, 0.7152f, 0.0722f));
            float hi = smoothstep(0.72f, 1.0f, lum);
            float boost = mix(1.0f, min(u.edr_headroom, 1.85f), hi * hi);
            lin *= boost;
        }
        return float4(lin, 1.0f);
    }
    return float4(col, 1.0f);
}

/* Native-4K premultiplied-alpha CoreGraphics OSD & Toast composite pass. */
fragment float4 osd_fs(PresentVertexOut in [[stage_in]],
                       constant OsdParams &u [[buffer(0)]],
                       texture2d<float> osd_tex [[texture(0)]],
                       sampler lin_samp [[sampler(0)]]) {
    float4 c = osd_tex.sample(lin_samp, in.uv);
    if (u.is_hdr_out != 0 && c.a > 1e-4f) {
        float3 straight = clamp(c.rgb / c.a, 0.0f, 1.0f);
        c.rgb = pow(straight, float3(2.2f)) * c.a;
    }
    return c;
}
)";

struct PreScaleParamsHost {
    float rt_strength;
    int   has_rt_mask;
    int   is_hdr;
    float pad;
};

struct CasParamsHost {
    float inv_src_size[2];
    float dst_scale[2];
    float dst_offset[2];
    float sharpness;
    float inv_gamma;
    int   enable_cas;
    int   enable_hdr_out;
    float edr_headroom;
    float pad;
};

struct OsdParamsHost {
    int   is_hdr_out;
    float pad[3];
};

struct UiRectsHost {
    uint32_t count;
    uint32_t pad[3];
    float    rects[METAL_MAX_UI_RECTS][4];
};

static pthread_mutex_t s_pres_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  s_pres_cond = PTHREAD_COND_INITIALIZER;
static pthread_t       s_pres_thread;
static int             s_pres_thread_running = 0;
static int             s_pres_stop = 0;
static int             s_force_redraw = 0;

static CAMetalLayer *s_layer = nil;
static id<MTLDevice> s_pres_device = nil;
static id<MTLCommandQueue> s_pres_queue = nil;
static id<MTLRenderPipelineState> s_prescale_pso = nil;
static id<MTLRenderPipelineState> s_cas_pso = nil;
static id<MTLRenderPipelineState> s_cas_pso_hdr = nil;
static id<MTLRenderPipelineState> s_osd_pso = nil;
static id<MTLRenderPipelineState> s_osd_pso_hdr = nil;
static id<MTLSamplerState> s_lin_sampler = nil;
static id<MTLFXSpatialScaler> s_scaler = nil;
static id<MTLTexture> s_prescale_tex = nil;
static id<MTLTexture> s_snap_nort_tex = nil;
static id<MTLTexture> s_snap_reference_tex = nil;
static id<MTLTexture> s_snap_fx_tex = nil;
static id<MTLTexture> s_upscaled_tex = nil;
static id<MTLTexture> s_dummy_mask = nil;
static id<MTLTexture> s_osd_tex = nil;
static id<MTLCommandBuffer> s_last_pres_cmd = nil;
static uint32_t s_scaler_in_w = 0, s_scaler_in_h = 0;
static uint32_t s_scaler_out_w = 0, s_scaler_out_h = 0;
static int s_drawable_w = 0, s_drawable_h = 0;
static int s_drawable_count = 2;
static float s_backing_scale = 2.0f;
static int s_vsync = 1;
static int s_hdr_active = 0;
static float s_edr_headroom = 1.0f;
static CGColorSpaceRef s_edr_colorspace = NULL;
static volatile int s_attached = 0;

/* In-flight presentation semaphore matching maximumDrawableCount (default 2). */
static dispatch_semaphore_t s_inflight_sem = nil;

/* Latest published scene texture & 2D UI protection rects from NV2A executor thread. */
static id<MTLTexture> s_published_color = nil;
static id<MTLTexture> s_published_rt_mask = nil;
static id<MTLTexture> s_published_rt_reference_mask = nil;
static id<MTLBuffer> s_published_color_marker = nil;
static uint32_t s_published_w = 0, s_published_h = 0;
static int s_published_hdr = 0;
static UiRectsHost s_published_ui = {};
static uint64_t s_published_seq = 0;
static uint64_t s_published_ns = 0;
static uint64_t s_shown_seq = 0;
static uint64_t s_presented_count = 0;
static uint64_t s_fresh_count = 0;
static uint64_t s_skipped_stale_count = 0;
static uint64_t s_scene_gpu_us_sum = 0;
static uint64_t s_scene_gpu_count = 0;
static uint64_t s_pres_gpu_us_sum = 0;
static uint64_t s_pres_gpu_count = 0;

extern "C" void metal_present_record_scene_gpu_us(uint64_t us)
{
    if (us > 0 && us < 500000ull) {
        __atomic_add_fetch(&s_scene_gpu_us_sum, us, __ATOMIC_RELAXED);
        __atomic_add_fetch(&s_scene_gpu_count, 1, __ATOMIC_RELAXED);
    }
}

/* Live Toast notification & Native-4K OSD state (protected by s_pres_lock). */
static char     s_toast_msg[160] = "";
static uint64_t s_toast_until_ns = 0;
static uint64_t s_toast_seq = 0;
static int      s_osd_dirty = 1;
static double   s_live_fps = 60.0;

static uint64_t pres_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* A stamp identifies the mask producer, not the independently ringed color. */
static int64_t rt_diag_mask_frame(id<MTLBuffer> buffer, uint32_t width)
{
    if (!buffer || width < 8 || buffer.length < 8 || !buffer.contents)
        return -1;
    const uint8_t *p = (const uint8_t *)buffer.contents;
    if (p[0] != 82 || p[1] != 84 || p[2] != 53 || p[3] != 1)
        return -1;
    return (int64_t)((uint32_t)p[4] | ((uint32_t)p[5] << 8) |
                     ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24));
}

/* Write a top-down BGRA8 buffer as a 24-bit BMP for still-frame capture. */
static void write_bmp_bgra(const char *path, const void *pixels, uint32_t w, uint32_t h)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    uint32_t row_stride = ((w * 3u) + 3u) & ~3u;
    uint32_t img_bytes = row_stride * h;
    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    uint32_t fsize = 54u + img_bytes;
    memcpy(hdr + 2, &fsize, 4);
    uint32_t off = 54u;
    memcpy(hdr + 10, &off, 4);
    uint32_t dib = 40u;
    memcpy(hdr + 14, &dib, 4);
    memcpy(hdr + 18, &w, 4);
    int32_t neg_h = -(int32_t)h;
    memcpy(hdr + 22, &neg_h, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &img_bytes, 4);
    fwrite(hdr, 1, 54, f);
    uint8_t *row_out = (uint8_t *)calloc(1, row_stride);
    const uint8_t *src = (const uint8_t *)pixels;
    if (row_out) {
        for (uint32_t y = 0; y < h; y++) {
            const uint8_t *srow = src + (size_t)y * w * 4u;
            for (uint32_t x = 0; x < w; x++) {
                row_out[x * 3 + 0] = srow[x * 4 + 0]; /* B */
                row_out[x * 3 + 1] = srow[x * 4 + 1]; /* G */
                row_out[x * 3 + 2] = srow[x * 4 + 2]; /* R */
            }
            fwrite(row_out, 1, row_stride, f);
        }
        free(row_out);
    }
    fclose(f);
}

/* Presented frames since the current request id became ready. Reset when the
 * published request id changes. Not a guest-frame delta. */
static uint32_t s_scene_post_ready;
static uint32_t s_scene_post_req;

static void scene_stamp_for_present(EfbbSceneStampFields *out)
{
    EfbbSceneStampFields stamp;

    memset(&stamp, 0, sizeof stamp);
    (void)efbb_scene_stamp_copy(&stamp);
    if (stamp.request_id != s_scene_post_req) {
        s_scene_post_req = stamp.request_id;
        s_scene_post_ready = 0;
    }
    if (stamp.ready) {
        if (s_scene_post_ready < UINT32_MAX)
            s_scene_post_ready++;
        stamp.post_ready_frames = s_scene_post_ready;
    } else {
        stamp.post_ready_frames = 0;
    }
    *out = stamp;
}

/* Write the stamp before the bitmap so a reader that sees the bitmap also
 * sees a finished stamp. A short write is removed rather than left to decode. */
static void scene_write_sidecar(const char *dir, unsigned index,
                                const EfbbSceneStampFields *stamp)
{
    char path[512];
    uint8_t bytes[EFBB_SCENE_STAMP_BYTES];
    FILE *fp;
    const char *level;

    if (!dir || !stamp || !efbb_scene_stamp_encode(bytes, stamp))
        return;
    snprintf(path, sizeof path, "%s/snap_%03u.stamp", dir, index);
    fp = fopen(path, "wb");
    if (!fp)
        return;
    if (fwrite(bytes, 1, sizeof bytes, fp) != sizeof bytes) {
        fclose(fp);
        remove(path);
        return;
    }
    if (fclose(fp) != 0) {
        remove(path);
        return;
    }
    level = stamp->level[0] ? stamp->level : "-";
    fprintf(stderr,
            "[SCENE] snap=%u level=%s load=%u req=%u post=%u ready=%u frame=%llu\n",
            index, level, stamp->load_refcount, stamp->request_id,
            stamp->post_ready_frames, (unsigned)stamp->ready,
            (unsigned long long)stamp->guest_frame);
    fflush(stderr);
}

static void *metal_present_thread_main(void *arg);

static void ensure_pipelines(id<MTLDevice> dev)
{
    if (s_cas_pso && s_prescale_pso)
        return;

    NSError *err = nil;
    MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
    opts.languageVersion = MTLLanguageVersion3_1;
    id<MTLLibrary> lib = [dev newLibraryWithSource:kPresentShaderSource options:opts error:&err];
    if (!lib) {
        fprintf(stderr, "[METAL PRESENT] shader compile error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");
        return;
    }

    id<MTLFunction> vs = [lib newFunctionWithName:@"present_vs"];
    id<MTLFunction> ps_pre = [lib newFunctionWithName:@"prescale_fs"];
    id<MTLFunction> ps_cas = [lib newFunctionWithName:@"cas_present_fs"];
    id<MTLFunction> ps_osd = [lib newFunctionWithName:@"osd_fs"];

    MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
    pd.vertexFunction = vs;
    pd.fragmentFunction = ps_pre;
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    s_prescale_pso = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    if (!s_prescale_pso)
        fprintf(stderr, "[METAL PRESENT] prescale PSO error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");

    pd.fragmentFunction = ps_cas;
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    s_cas_pso = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    if (!s_cas_pso)
        fprintf(stderr, "[METAL PRESENT] CAS PSO error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");

    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    s_cas_pso_hdr = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    if (!s_cas_pso_hdr)
        fprintf(stderr, "[METAL PRESENT] CAS HDR PSO error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");

    pd.fragmentFunction = ps_osd;
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    pd.colorAttachments[0].blendingEnabled = YES;
    pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne; /* Premultiplied CoreGraphics alpha */
    pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pd.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
    pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
    pd.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pd.colorAttachments[0].alphaBlendOperation = MTLBlendOperationAdd;
    s_osd_pso = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    if (!s_osd_pso)
        fprintf(stderr, "[METAL PRESENT] OSD PSO error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");

    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    s_osd_pso_hdr = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    if (!s_osd_pso_hdr)
        fprintf(stderr, "[METAL PRESENT] OSD HDR PSO error: %s\n",
                err ? err.localizedDescription.UTF8String : "unknown");

    MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
    sd.minFilter = MTLSamplerMinMagFilterLinear;
    sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
    sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
    sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    s_lin_sampler = [dev newSamplerStateWithDescriptor:sd];

    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                  width:1
                                                                                 height:1
                                                                              mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    s_dummy_mask = [dev newTextureWithDescriptor:td];
    uint8_t one = 255;
    [s_dummy_mask replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&one bytesPerRow:1];
}

static void configure_layer_size(CAMetalLayer *layer, int draw_w, int draw_h, float scale)
{
    const Nv2aRenderConfig *cfg = nv2a_render_config_get();
    uint32_t target_w = (uint32_t)(draw_w > 0 ? draw_w : 1280);
    uint32_t target_h = (uint32_t)(draw_h > 0 ? draw_h : 720);

    if (cfg->target_4k_present) {
        uint32_t w4k = 0, h4k = 0;
        nv2a_render_config_output_4k_size(cfg, &w4k, &h4k);
        if (target_w < w4k || target_h < h4k) {
            /* Optional forced 4K supersampling even in smaller windows (RECOMP_TARGET_4K=1). */
            double sx = (double)w4k / (double)target_w;
            double sy = (double)h4k / (double)target_h;
            double s = (sx < sy) ? sx : sy;
            if (s > 1.0) {
                target_w = (uint32_t)(target_w * s + 0.5);
                target_h = (uint32_t)(target_h * s + 0.5);
            }
        }
    }
    /* Clamp proportionally to 4K ceiling (3840x2160) so fullscreen Retina displays
     * (e.g. 4608x2592) hit exact 4K while preserving aspect ratio cleanly. */
    if (target_w > 3840u || target_h > 2160u) {
        double sx = 3840.0 / (double)target_w;
        double sy = 2160.0 / (double)target_h;
        double s = (sx < sy) ? sx : sy;
        target_w = (uint32_t)(target_w * s + 0.5);
        target_h = (uint32_t)(target_h * s + 0.5);
    }
    if (target_w < 1u) target_w = 1u;
    if (target_h < 1u) target_h = 1u;

    layer.contentsScale = (scale > 0.5f) ? scale : 2.0f;
    layer.drawableSize = CGSizeMake((CGFloat)target_w, (CGFloat)target_h);
    s_drawable_w = (int)target_w;
    s_drawable_h = (int)target_h;
}

static void ensure_scaler_resources(id<MTLDevice> dev, uint32_t in_w, uint32_t in_h,
                                    uint32_t out_w, uint32_t out_h)
{
    const Nv2aRenderConfig *cfg = nv2a_render_config_get();

    if (!s_prescale_tex || s_prescale_tex.width != in_w || s_prescale_tex.height != in_h) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:in_w
                                                                                     height:in_h
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModePrivate;
        s_prescale_tex = [dev newTextureWithDescriptor:td];
    }

    if (!cfg->enable_metalfx_spatial || out_w < in_w || out_h < in_h ||
        (out_w == in_w && out_h == in_h)) {
        s_scaler = nil;
        s_upscaled_tex = nil;
        s_scaler_in_w = in_w;
        s_scaler_in_h = in_h;
        s_scaler_out_w = in_w;
        s_scaler_out_h = in_h;
        return;
    }

    if (s_scaler && s_upscaled_tex &&
        s_scaler_in_w == in_w && s_scaler_in_h == in_h &&
        s_scaler_out_w == out_w && s_scaler_out_h == out_h)
        return;

    MTLTextureDescriptor *od = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                  width:out_w
                                                                                 height:out_h
                                                                              mipmapped:NO];
    od.usage = MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    od.storageMode = MTLStorageModePrivate;
    s_upscaled_tex = [dev newTextureWithDescriptor:od];

    MTLFXSpatialScalerDescriptor *sd = [[MTLFXSpatialScalerDescriptor alloc] init];
    sd.inputWidth = in_w;
    sd.inputHeight = in_h;
    sd.outputWidth = out_w;
    sd.outputHeight = out_h;
    sd.colorTextureFormat = MTLPixelFormatBGRA8Unorm;
    sd.outputTextureFormat = MTLPixelFormatBGRA8Unorm;
    sd.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;

    s_scaler = [sd newSpatialScalerWithDevice:dev];
    if (s_scaler) {
        s_scaler_in_w = in_w;
        s_scaler_in_h = in_h;
        s_scaler_out_w = out_w;
        s_scaler_out_h = out_h;
        fprintf(stderr, "[METAL PRESENT] MTLFXSpatialScaler ready: %ux%u -> %ux%u (BGRA8Unorm, perceptual)\n",
                in_w, in_h, out_w, out_h);
    } else {
        fprintf(stderr, "[METAL PRESENT] MTLFXSpatialScaler unavailable for %ux%u -> %ux%u; using linear+CAS\n",
                in_w, in_h, out_w, out_h);
        s_upscaled_tex = nil;
    }
}

static void apply_layer_hdr_locked(CAMetalLayer *layer, int want_hdr)
{
    float headroom = 1.0f;
    NSScreen *scr = [NSScreen mainScreen];
    if (scr) {
        CGFloat max_edr = scr.maximumExtendedDynamicRangeColorComponentValue;
        CGFloat pot_edr = scr.maximumPotentialExtendedDynamicRangeColorComponentValue;
        CGFloat best = (max_edr > 1.0) ? max_edr : pot_edr;
        if (best > 1.0)
            headroom = (float)best;
    }
    int active = (want_hdr && headroom > 1.05f && s_cas_pso_hdr != nil) ? 1 : 0;
    if (active) {
        if (!s_edr_colorspace)
            s_edr_colorspace = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearSRGB);
        layer.pixelFormat = MTLPixelFormatRGBA16Float;
        layer.wantsExtendedDynamicRangeContent = YES;
        layer.colorspace = s_edr_colorspace;
    } else {
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.wantsExtendedDynamicRangeContent = NO;
        layer.colorspace = nil;
    }
    s_hdr_active = active;
    s_edr_headroom = active ? headroom : 1.0f;
}

extern "C" int metal_present_attach_layer(void *ca_metal_layer, int drawable_w, int drawable_h,
                                          float backing_scale, int vsync)
{
    @autoreleasepool {
        if (!ca_metal_layer)
            return 0;
        CAMetalLayer *layer = (__bridge CAMetalLayer *)ca_metal_layer;
        id<MTLDevice> dev = s_pres_device ? s_pres_device : MTLCreateSystemDefaultDevice();
        if (!dev)
            return 0;

        const Nv2aRenderConfig *cfg = nv2a_render_config_get();
        int drawables = (cfg->metal_drawable_count == 3) ? 3 : 2;

        pthread_mutex_lock(&s_pres_lock);
        s_pres_device = dev;
        if (!s_pres_queue)
            s_pres_queue = [dev newCommandQueue];
        s_drawable_count = drawables;
        s_inflight_sem = dispatch_semaphore_create(drawables);

        ensure_pipelines(dev);
        layer.device = dev;
        apply_layer_hdr_locked(layer, cfg->enable_hdr_display);
        {
            const char *snap_dir = getenv("RECOMP_METAL_SNAP_DIR");
            layer.framebufferOnly = (snap_dir && *snap_dir) ? NO : YES;
        }
        layer.maximumDrawableCount = (NSUInteger)drawables;
        layer.displaySyncEnabled = vsync ? YES : NO;
        s_vsync = vsync;
        s_backing_scale = backing_scale;
        configure_layer_size(layer, drawable_w, drawable_h, backing_scale);

        s_layer = layer;
        s_pres_stop = 0;
        s_force_redraw = 0;
        s_shown_seq = 0;
        if (!s_pres_thread_running) {
            if (pthread_create(&s_pres_thread, NULL, metal_present_thread_main, NULL) == 0) {
                s_pres_thread_running = 1;
            } else {
                fprintf(stderr, "[METAL PRESENT] failed to create presenter thread\n");
                s_layer = nil;
                pthread_mutex_unlock(&s_pres_lock);
                return 0;
            }
        }
        __atomic_store_n(&s_attached, 1, __ATOMIC_RELEASE);
        pthread_mutex_unlock(&s_pres_lock);

        fprintf(stderr, "[METAL PRESENT] CAMetalLayer attached: %dx%d (scale=%.1f, drawables=%d, late-latch, dedicated thread, vsync=%s, device=%s)\n",
                s_drawable_w, s_drawable_h, s_backing_scale, s_drawable_count,
                vsync ? "on" : "off", dev.name.UTF8String);
        return 1;
    }
}

extern "C" void metal_present_resize(int drawable_w, int drawable_h, float backing_scale)
{
    @autoreleasepool {
        pthread_mutex_lock(&s_pres_lock);
        if (s_layer && drawable_w > 0 && drawable_h > 0) {
            s_backing_scale = backing_scale;
            configure_layer_size(s_layer, drawable_w, drawable_h, backing_scale);
            s_force_redraw = 1;
            pthread_cond_signal(&s_pres_cond);
        }
        pthread_mutex_unlock(&s_pres_lock);
    }
}

extern "C" void metal_present_detach(void)
{
    pthread_t tid;
    int need_join = 0;

    pthread_mutex_lock(&s_pres_lock);
    __atomic_store_n(&s_attached, 0, __ATOMIC_RELEASE);
    s_pres_stop = 1;
    need_join = s_pres_thread_running;
    tid = s_pres_thread;
    s_pres_thread_running = 0;
    pthread_cond_broadcast(&s_pres_cond);
    pthread_mutex_unlock(&s_pres_lock);

    if (need_join)
        pthread_join(tid, NULL);

    @autoreleasepool {
        if (s_last_pres_cmd) {
            [s_last_pres_cmd waitUntilCompleted];
            s_last_pres_cmd = nil;
        }
        pthread_mutex_lock(&s_pres_lock);
        s_layer = nil;
        s_published_color = nil;
        s_published_rt_mask = nil;
        s_published_rt_reference_mask = nil;
        s_published_color_marker = nil;
        s_scaler = nil;
        s_prescale_tex = nil;
        s_snap_nort_tex = nil;
        s_snap_reference_tex = nil;
        s_snap_fx_tex = nil;
        s_upscaled_tex = nil;
        s_osd_tex = nil;
        s_inflight_sem = nil;
        pthread_mutex_unlock(&s_pres_lock);
    }
}

extern "C" void metal_present_show_toast(const char *msg)
{
    if (!msg || !*msg)
        return;
    uint64_t now = pres_now_ns();
    pthread_mutex_lock(&s_pres_lock);
    snprintf(s_toast_msg, sizeof s_toast_msg, "%s", msg);
    s_toast_until_ns = now + 2600000000ull; /* 2.6 seconds */
    s_toast_seq++;
    s_osd_dirty = 1;
    s_force_redraw = 1;
    pthread_cond_signal(&s_pres_cond);
    pthread_mutex_unlock(&s_pres_lock);
}

extern "C" void metal_present_notify_osd_dirty(void)
{
    pthread_mutex_lock(&s_pres_lock);
    s_osd_dirty = 1;
    s_force_redraw = 1;
    pthread_cond_signal(&s_pres_cond);
    pthread_mutex_unlock(&s_pres_lock);
}

extern "C" int metal_present_set_hdr_display(int enabled)
{
    int active = 0;
    @autoreleasepool {
        pthread_mutex_lock(&s_pres_lock);
        if (s_layer) {
            apply_layer_hdr_locked(s_layer, enabled);
            s_osd_dirty = 1;
            s_force_redraw = 1;
            pthread_cond_signal(&s_pres_cond);
        }
        active = s_hdr_active;
        pthread_mutex_unlock(&s_pres_lock);
    }
    return active;
}

extern "C" int metal_present_hdr_display_active(void)
{
    pthread_mutex_lock(&s_pres_lock);
    int a = s_hdr_active;
    pthread_mutex_unlock(&s_pres_lock);
    return a;
}

extern "C" int metal_present_is_active(void)
{
    return __atomic_load_n(&s_attached, __ATOMIC_ACQUIRE) != 0;
}

extern "C" void metal_present_get_stats(uint64_t *presented_out, uint64_t *fresh_out)
{
    if (presented_out)
        *presented_out = __atomic_load_n(&s_presented_count, __ATOMIC_RELAXED);
    if (fresh_out)
        *fresh_out = __atomic_load_n(&s_fresh_count, __ATOMIC_RELAXED);
}

void metal_present_get_shared_device_queue(id<MTLDevice> *dev_out, id<MTLCommandQueue> *queue_out)
{
    pthread_mutex_lock(&s_pres_lock);
    if (dev_out) *dev_out = s_pres_device;
    if (queue_out) *queue_out = s_pres_queue;
    pthread_mutex_unlock(&s_pres_lock);
}

void metal_present_set_shared_device_queue(id<MTLDevice> dev, id<MTLCommandQueue> queue)
{
    pthread_mutex_lock(&s_pres_lock);
    if (dev && !s_pres_device) s_pres_device = dev;
    if (queue && !s_pres_queue) s_pres_queue = queue;
    pthread_mutex_unlock(&s_pres_lock);
}

void metal_present_publish_texture(id<MTLDevice> device,
                                   id<MTLCommandQueue> queue,
                                   id<MTLTexture> color_tex,
                                   id<MTLTexture> rt_shadow_mask,
                                   id<MTLTexture> rt_reference_mask,
                                   id<MTLBuffer> color_marker,
                                   uint32_t src_w, uint32_t src_h,
                                   int is_hdr,
                                   const MetalUiRect *ui_rects,
                                   uint32_t ui_rect_count)
{
    if (!color_tex || !metal_present_is_active())
        return;

    uint64_t now_ns = pres_now_ns();
    pthread_mutex_lock(&s_pres_lock);
    if (device)
        s_pres_device = device;
    if (queue)
        s_pres_queue = queue;
    s_published_color = color_tex;
    s_published_rt_mask = rt_shadow_mask;
    s_published_rt_reference_mask = rt_reference_mask;
    s_published_color_marker = color_marker;
    s_published_w = src_w;
    s_published_h = src_h;
    s_published_hdr = is_hdr;
    if (ui_rects && ui_rect_count > 0) {
        uint32_t n = ui_rect_count > METAL_MAX_UI_RECTS ? METAL_MAX_UI_RECTS : ui_rect_count;
        s_published_ui.count = n;
        for (uint32_t i = 0; i < n; i++) {
            s_published_ui.rects[i][0] = ui_rects[i].min_x;
            s_published_ui.rects[i][1] = ui_rects[i].min_y;
            s_published_ui.rects[i][2] = ui_rects[i].max_x;
            s_published_ui.rects[i][3] = ui_rects[i].max_y;
        }
    } else {
        s_published_ui.count = 0;
    }
    s_published_ns = now_ns;
    s_published_seq++;
    if (rt_shadow_mask && getenv("RECOMP_RT_FRAME_DIAG")) {
        Nv2aRtFrameStats stats = {};
        nv2a_metal_rt_get_frame_stats(&stats);
        fprintf(stderr, "[RT FRAME] seq=%llu frame=%llu instances=%u builds=%u drops_build=%llu drops_staging=%llu drops_instances=%llu drops_deform=%llu deform_builds=%u alpha_tagged=%u alpha_snapshots=%u alpha_trace=%u alpha_overflow=%u\n",
                (unsigned long long)s_published_seq, (unsigned long long)stats.frame,
                stats.instances, stats.pending_builds, (unsigned long long)stats.build_drops,
                (unsigned long long)stats.staging_drops, (unsigned long long)stats.instance_drops,
                (unsigned long long)stats.deform_build_drops, stats.deform_pending_builds, stats.alpha_tagged_instances, stats.alpha_snapshots, stats.alpha_trace, stats.alpha_overflow);
    }
    pthread_cond_signal(&s_pres_cond);
    pthread_mutex_unlock(&s_pres_lock);
}

/* Non-blocking main-thread hook: only signals the presenter thread on expose/resize
 * so the SDL main thread never blocks in [CAMetalLayer nextDrawable]. */
extern "C" int metal_present_tick(int force_redraw)
{
    if (!force_redraw || !metal_present_is_active())
        return 0;
    pthread_mutex_lock(&s_pres_lock);
    s_force_redraw = 1;
    pthread_cond_signal(&s_pres_cond);
    pthread_mutex_unlock(&s_pres_lock);
    return 0;
}

static void *metal_present_thread_main(void *arg)
{
    (void)arg;
    pthread_setname_np("metal-present");
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);

    const char *fps_log_env = getenv("RECOMP_PRESENT_FPS_LOG");
    int log_latency = (fps_log_env && *fps_log_env && *fps_log_env != '0');
    uint64_t lat_frames = 0, age_us_sum = 0, age_us_max = 0;
    uint64_t nd_us_sum = 0, nd_us_max = 0;
    uint64_t fps_t0_ns = pres_now_ns(), fps_frames0 = 0;
    uint64_t last_osd_render_ns = 0, last_osd_toast_seq = 0, last_warp_rev = 0, last_mod_rev = 0;
    uint32_t last_osd_w = 0, last_osd_h = 0;
    int last_osd_panel = -1, last_osd_warp = -1, last_osd_glyph = -1, last_osd_mkb = -1;
    int last_osd_mods = -1;
    int last_osd_toast_q = 0;

    for (;;) {
        @autoreleasepool {
            CAMetalLayer *layer = nil;
            dispatch_semaphore_t sem = nil;

            pthread_mutex_lock(&s_pres_lock);
            while (!s_pres_stop &&
                   (!s_layer || !s_published_color ||
                    (!s_force_redraw && s_published_seq == s_shown_seq))) {
                pthread_cond_wait(&s_pres_cond, &s_pres_lock);
            }
            if (s_pres_stop || !s_layer) {
                pthread_mutex_unlock(&s_pres_lock);
                break;
            }
            layer = s_layer;
            sem = s_inflight_sem;
            pthread_mutex_unlock(&s_pres_lock);

            if (!sem)
                continue;

            /* Pace in-flight GPU work to maximumDrawableCount without blocking GPU completion. */
            if (dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC)) != 0)
                continue;

            /* Acquire drawable BEFORE latching the published texture so any newer guest frame
             * produced during the VSync wait is presented immediately (late-latching). */
            uint64_t t_nd0 = pres_now_ns();
            id<CAMetalDrawable> drawable = [layer nextDrawable];
            uint64_t nd_us = (pres_now_ns() - t_nd0) / 1000ull;
            if (!drawable) {
                dispatch_semaphore_signal(sem);
                continue;
            }

            /* Consume any controller connect/disconnect notification from xinput_device.c. */
            {
                char input_toast[160];
                if (xbox_InputConsumeToast(input_toast, sizeof input_toast))
                    metal_present_show_toast(input_toast);
            }

            id<MTLDevice> dev = nil;
            id<MTLCommandQueue> queue = nil;
            id<MTLTexture> color_tex = nil;
            id<MTLTexture> rt_mask = nil;
            id<MTLTexture> rt_reference_mask = nil;
            id<MTLBuffer> color_marker = nil;
            uint32_t src_w = 0, src_h = 0;
            int is_hdr = 0, was_forced = 0;
            uint64_t seq = 0, prev_shown = 0, pub_ns = 0;
            UiRectsHost ui_rects = {};
            char toast_msg[160] = "";
            uint64_t toast_until_ns = 0, toast_seq = 0;
            int osd_dirty_req = 0;

            pthread_mutex_lock(&s_pres_lock);
            if (s_pres_stop || !s_layer || !s_published_color) {
                int stop = s_pres_stop;
                pthread_mutex_unlock(&s_pres_lock);
                dispatch_semaphore_signal(sem);
                if (stop)
                    break;
                continue;
            }
            dev = s_pres_device;
            queue = s_pres_queue;
            color_tex = s_published_color;
            rt_mask = s_published_rt_mask;
            rt_reference_mask = s_published_rt_reference_mask;
            color_marker = s_published_color_marker;
            src_w = s_published_w;
            src_h = s_published_h;
            is_hdr = s_published_hdr;
            ui_rects = s_published_ui;
            seq = s_published_seq;
            pub_ns = s_published_ns;
            prev_shown = s_shown_seq;
            was_forced = s_force_redraw;
            s_force_redraw = 0;
            memcpy(toast_msg, s_toast_msg, sizeof toast_msg);
            toast_until_ns = s_toast_until_ns;
            toast_seq = s_toast_seq;
            osd_dirty_req = s_osd_dirty;
            s_osd_dirty = 0;
            if (seq != prev_shown)
                s_shown_seq = seq;
            pthread_mutex_unlock(&s_pres_lock);

            if (!dev || !queue || !color_tex || !src_w || !src_h ||
                (seq == prev_shown && !was_forced)) {
                dispatch_semaphore_signal(sem);
                continue;
            }

            if (!s_cas_pso || !s_prescale_pso) {
                dispatch_semaphore_signal(sem);
                continue;
            }

            if (prev_shown > 0 && seq > prev_shown + 1)
                __atomic_add_fetch(&s_skipped_stale_count, seq - prev_shown - 1, __ATOMIC_RELAXED);

            const Nv2aRenderConfig *cfg = nv2a_render_config_get();
            uint32_t out_w = (uint32_t)drawable.texture.width;
            uint32_t out_h = (uint32_t)drawable.texture.height;

            /* Compute aspect-fitted target rect.  A widescreen code mod names
             * its own aspect (16:10 by default) and gates it with the same
             * toggle file the guest hook uses. */
            float ws_aspect = nv2a_render_config_ws_aspect();
            double want_aspect = ws_aspect > 0.0f
                ? (double)ws_aspect
                : (cfg->widescreen ? (16.0 / 9.0) : (4.0 / 3.0));
            double dst_aspect = (double)out_w / (double)out_h;
            float dst_scale_x = 1.0f, dst_scale_y = 1.0f;
            float dst_off_x = 0.0f, dst_off_y = 0.0f;
            uint32_t scale_out_w = out_w, scale_out_h = out_h;
            if (dst_aspect > want_aspect + 0.001) {
                dst_scale_x = (float)(want_aspect / dst_aspect);
                dst_off_x = (1.0f - dst_scale_x) * 0.5f;
                scale_out_w = (uint32_t)(out_w * dst_scale_x + 0.5);
            } else if (dst_aspect < want_aspect - 0.001) {
                dst_scale_y = (float)(dst_aspect / want_aspect);
                dst_off_y = (1.0f - dst_scale_y) * 0.5f;
                scale_out_h = (uint32_t)(out_h * dst_scale_y + 0.5);
            }
            if (scale_out_w < 1u) scale_out_w = 1u;
            if (scale_out_h < 1u) scale_out_h = 1u;

            ensure_scaler_resources(dev, src_w, src_h, scale_out_w, scale_out_h);

            id<MTLCommandBuffer> cmd = [queue commandBuffer];
            cmd.label = @"EFBB Present (MetalFX + CAS)";
            [cmd addCompletedHandler:^(id<MTLCommandBuffer> _Nonnull cb) {
                CFTimeInterval dt = cb.GPUEndTime - cb.GPUStartTime;
                if (dt > 0.0 && dt < 0.5) {
                    __atomic_add_fetch(&s_pres_gpu_us_sum, (uint64_t)(dt * 1e6), __ATOMIC_RELAXED);
                    __atomic_add_fetch(&s_pres_gpu_count, 1, __ATOMIC_RELAXED);
                }
                dispatch_semaphore_signal(sem);
            }];

            /* Update rolling 1-second present FPS & refresh cached Native-4K OSD only on change. */
            uint64_t now_pres_ns = pres_now_ns();
            if (now_pres_ns - fps_t0_ns >= 1000000000ull) {
                uint64_t p_now = __atomic_load_n(&s_presented_count, __ATOMIC_RELAXED);
                double dt = (double)(now_pres_ns - fps_t0_ns) / 1e9;
                if (dt > 0.05)
                    s_live_fps = (double)(p_now - fps_frames0) / dt;
                if (getenv("RECOMP_PRESENT_FPS_LOG"))
                    fprintf(stderr, "[METAL PRESENT] fps=%.2f\n", s_live_fps);
                fps_t0_ns = now_pres_ns;
                fps_frames0 = p_now;
            }

            float toast_alpha = 0.0f;
            if (toast_msg[0] && toast_until_ns > now_pres_ns) {
                uint64_t rem = toast_until_ns - now_pres_ns;
                toast_alpha = (rem < 400000000ull) ? ((float)rem / 400000000.0f) : 1.0f;
            }
            int show_panel = cfg->show_osd ? 1 : 0;
            int show_warp = efbb_warp_menu_is_open() ? 1 : 0;
            int show_mods = efbb_mod_manager_is_open() ? 1 : 0;
            uint64_t warp_rev = efbb_warp_ui_revision();
            uint64_t mod_rev = efbb_mod_manager_revision();
            int active_glyph = nv2a_glyphs_resolved_style();
            int mkb_cap = mkb_is_captured();
            int toast_q = (int)(toast_alpha * 12.0f + 0.5f); /* 12 discrete fade steps max */
            if (!show_panel && !show_warp && !show_mods && toast_q <= 0) {
                s_osd_tex = nil;
                last_osd_panel = 0;
                last_osd_warp = 0;
                last_osd_mods = 0;
                last_osd_toast_q = 0;
            } else {
                int need_osd = osd_dirty_req || !s_osd_tex ||
                               last_osd_w != out_w || last_osd_h != out_h ||
                               last_osd_panel != show_panel ||
                               last_osd_warp != show_warp ||
                               last_osd_mods != show_mods ||
                               last_warp_rev != warp_rev ||
                               last_mod_rev != mod_rev ||
                               last_osd_glyph != active_glyph ||
                               last_osd_mkb != mkb_cap ||
                               last_osd_toast_seq != toast_seq ||
                               last_osd_toast_q != toast_q ||
                               (show_panel && (now_pres_ns - last_osd_render_ns) >= 1000000000ull);
                if (need_osd) {
                    EfbbWarpUiSnapshot warp_snap;
                    if (show_warp)
                        efbb_warp_get_ui_snapshot(&warp_snap);
                    s_osd_tex = nv2a_glyphs_render_osd(dev, out_w, out_h, show_panel,
                                                       show_warp ? &warp_snap : NULL,
                                                       toast_q > 0 ? toast_msg : NULL,
                                                       (float)toast_q / 12.0f,
                                                       active_glyph, mkb_cap,
                                                       xbox_InputControllerName(0),
                                                       s_live_fps);
                    last_osd_w = out_w;
                    last_osd_h = out_h;
                    last_osd_panel = show_panel;
                    last_osd_warp = show_warp;
                    last_osd_mods = show_mods;
                    last_warp_rev = warp_rev;
                    last_mod_rev = mod_rev;
                    last_osd_glyph = active_glyph;
                    last_osd_mkb = mkb_cap;
                    last_osd_toast_seq = toast_seq;
                    last_osd_toast_q = toast_q;
                    last_osd_render_ns = now_pres_ns;
                }
            }

            /* Step 1: Resolve/composite RT shadow mask & convert to BGRA8Unorm input for MetalFX. */
            {
                MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = s_prescale_tex;
                rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                enc.label = @"PreScale + RT Shadow Composite";
                [enc setRenderPipelineState:s_prescale_pso];
                struct PreScaleParamsHost p = {
                    cfg->rt_shadow_strength,
                    (rt_mask != nil && cfg->enable_hybrid_rt_shadows) ? 1 : 0,
                    is_hdr,
                    0.0f
                };
                [enc setFragmentBytes:&p length:sizeof p atIndex:0];
                [enc setFragmentBytes:&ui_rects length:sizeof ui_rects atIndex:1];
                [enc setFragmentTexture:color_tex atIndex:0];
                [enc setFragmentTexture:(rt_mask ? rt_mask : s_dummy_mask) atIndex:1];
                [enc setFragmentSamplerState:s_lin_sampler atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [enc endEncoding];
            }

            /* Step 2: MTLFXSpatialScaler (e.g. 1920x1080 -> 3840x2160). */
            id<MTLTexture> cas_src = s_prescale_tex;
            if (s_scaler && s_upscaled_tex) {
                s_scaler.colorTexture = s_prescale_tex;
                s_scaler.outputTexture = s_upscaled_tex;
                [s_scaler encodeToCommandBuffer:cmd];
                cas_src = s_upscaled_tex;
            }

            /* Step 3: CAS + Display Gamma + Letterbox + Native-4K OSD into CAMetalLayer drawable. */
            {
                int drawable_is_hdr = (drawable.texture.pixelFormat == MTLPixelFormatRGBA16Float) ? 1 : 0;
                float headroom = drawable_is_hdr ? s_edr_headroom : 1.0f;
                id<MTLRenderPipelineState> cas_pso = (drawable_is_hdr && s_cas_pso_hdr) ? s_cas_pso_hdr : s_cas_pso;
                id<MTLRenderPipelineState> osd_pso = (drawable_is_hdr && s_osd_pso_hdr) ? s_osd_pso_hdr : s_osd_pso;

                MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = drawable.texture;
                rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
                enc.label = @"CAS + Gamma + Native-4K OSD Present";
                [enc setRenderPipelineState:cas_pso];
                struct CasParamsHost cp = {
                    { 1.0f / (float)cas_src.width, 1.0f / (float)cas_src.height },
                    { dst_scale_x, dst_scale_y },
                    { dst_off_x, dst_off_y },
                    cfg->cas_sharpness,
                    (cfg->display_gamma > 0.1f) ? (1.0f / cfg->display_gamma) : 1.0f,
                    cfg->enable_cas,
                    drawable_is_hdr,
                    headroom,
                    0.0f
                };
                [enc setFragmentBytes:&cp length:sizeof cp atIndex:0];
                [enc setFragmentBytes:&ui_rects length:sizeof ui_rects atIndex:1];
                [enc setFragmentTexture:cas_src atIndex:0];
                [enc setFragmentSamplerState:s_lin_sampler atIndex:0];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];

                if (s_osd_tex && osd_pso) {
                    struct OsdParamsHost op = { drawable_is_hdr, { 0.0f, 0.0f, 0.0f } };
                    [enc setRenderPipelineState:osd_pso];
                    [enc setFragmentBytes:&op length:sizeof op atIndex:0];
                    [enc setFragmentTexture:s_osd_tex atIndex:0];
                    [enc setFragmentSamplerState:s_lin_sampler atIndex:0];
                    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                }
                [enc endEncoding];
            }

            const char *snap_dir = getenv("RECOMP_METAL_SNAP_DIR");
            int do_snap = 0;
            static uint64_t s_last_snap_frame = 0;
            static unsigned s_snap_idx = 0;
            id<MTLBuffer> snap_buf = nil;
            id<MTLBuffer> mask_buf = nil, reference_mask_buf = nil, before_buf = nil, after_buf = nil, reference_color_buf = nil, color_marker_buf = nil;
            id<MTLBuffer> fx_buf[4] = { nil, nil, nil, nil };
            int fx_ready = 0;
            id<MTLTexture> mask_tex = nil;
            uint32_t snap_w = 0, snap_h = 0, mask_w = 0, mask_h = 0, mask_row = 0;
            uint32_t ab_w = 0, ab_h = 0;
            uint64_t pres_now_count = __atomic_load_n(&s_presented_count, __ATOMIC_RELAXED);
            uint64_t fresh_now_count = __atomic_load_n(&s_fresh_count, __ATOMIC_RELAXED);
            /* Capture window for footage: while RECOMP_METAL_SNAP_TRIGGER exists,
             * dump every (or every Nth) fresh present instead of the 2 s cadence.
             * Stride 0 or 1 keeps every frame; 2 halves it for 30 fps output. */
            const char *snap_trigger = getenv("RECOMP_METAL_SNAP_TRIGGER");
            int snap_triggered = (snap_trigger && *snap_trigger) ? 1 : 0;
            int snap_window = snap_triggered ? (access(snap_trigger, F_OK) == 0) : 0;
            const char *snap_stride_s = getenv("RECOMP_METAL_SNAP_STRIDE");
            unsigned snap_stride = (snap_stride_s && *snap_stride_s)
                ? (unsigned)atoi(snap_stride_s) : 0;
            int snap_gate = snap_triggered
                ? (snap_window && (snap_stride <= 1 || (fresh_now_count % snap_stride) == 0))
                : (pres_now_count == 10 || (pres_now_count >= s_last_snap_frame + 120));
            if (snap_dir && *snap_dir && seq != prev_shown && snap_gate) {
                do_snap = 1;
                s_last_snap_frame = pres_now_count;
                snap_w = out_w;
                snap_h = out_h;
                size_t row_b = (size_t)snap_w * 4u;
                snap_buf = [dev newBufferWithLength:row_b * snap_h options:MTLResourceStorageModeShared];
                /* RECOMP_METAL_SNAP_MASK also dumps the R8 RT shadow visibility
                 * mask (1 = lit, 0 = occluded) beside the composited frame so a
                 * capture shows the ray-traced term on its own. */
                /* Use the mask captured under s_pres_lock with color_tex/seq.
                 * The publisher may already have replaced the global mask. */
                if (getenv("RECOMP_METAL_SNAP_MASK") && rt_mask) {
                    mask_tex = rt_mask;
                    mask_w = (uint32_t)mask_tex.width;
                    mask_h = (uint32_t)mask_tex.height;
                    mask_row = (mask_w + 255u) & ~255u;
                    mask_buf = [dev newBufferWithLength:(size_t)mask_row * mask_h
                                                options:MTLResourceStorageModeShared];
                    if (rt_reference_mask && rt_reference_mask.width == mask_w &&
                        rt_reference_mask.height == mask_h)
                        reference_mask_buf = [dev newBufferWithLength:(size_t)mask_row * mask_h
                                                              options:MTLResourceStorageModeShared];
                }
                if (getenv("RECOMP_RT_DIAG_STAMP") && color_marker && color_marker.length >= 8)
                    color_marker_buf = [dev newBufferWithLength:8 options:MTLResourceStorageModeShared];
                /* RECOMP_METAL_SNAP_RT_AB re-runs only the pre-scale pass with
                 * the RT composite bypassed. Both pre-scale images come from the
                 * same frame, so the pair isolates the ray-traced term with no
                 * camera motion or temporal lighting noise between them. */
                if (getenv("RECOMP_METAL_SNAP_RT_AB") && s_prescale_tex) {
                    ab_w = (uint32_t)s_prescale_tex.width;
                    ab_h = (uint32_t)s_prescale_tex.height;
                    if (!s_snap_nort_tex || s_snap_nort_tex.width != ab_w ||
                        s_snap_nort_tex.height != ab_h) {
                        MTLTextureDescriptor *td =
                            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                              width:ab_w
                                                                             height:ab_h
                                                                          mipmapped:NO];
                        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                        td.storageMode = MTLStorageModePrivate;
                        s_snap_nort_tex = [dev newTextureWithDescriptor:td];
                    }
                    if (s_snap_nort_tex) {
                        MTLRenderPassDescriptor *ab_rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                        ab_rpd.colorAttachments[0].texture = s_snap_nort_tex;
                        ab_rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                        ab_rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                        id<MTLRenderCommandEncoder> ab_enc =
                            [cmd renderCommandEncoderWithDescriptor:ab_rpd];
                        ab_enc.label = @"PreScale RT-Off (A/B capture)";
                        [ab_enc setRenderPipelineState:s_prescale_pso];
                        struct PreScaleParamsHost abp = { cfg->rt_shadow_strength, 0, is_hdr, 0.0f };
                        [ab_enc setFragmentBytes:&abp length:sizeof abp atIndex:0];
                        [ab_enc setFragmentBytes:&ui_rects length:sizeof ui_rects atIndex:1];
                        [ab_enc setFragmentTexture:color_tex atIndex:0];
                        [ab_enc setFragmentTexture:s_dummy_mask atIndex:1];
                        [ab_enc setFragmentSamplerState:s_lin_sampler atIndex:0];
                        [ab_enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                        [ab_enc endEncoding];

                        size_t ab_row = (size_t)ab_w * 4u;
                        before_buf = [dev newBufferWithLength:ab_row * ab_h
                                                     options:MTLResourceStorageModeShared];
                        after_buf = [dev newBufferWithLength:ab_row * ab_h
                                                    options:MTLResourceStorageModeShared];
                    }
                    /* Optional same-frame color comparison against the
                     * opaque reference, using the same scene input and UI. */
                    if (getenv("RECOMP_METAL_SNAP_RT_REFERENCE") && rt_reference_mask) {
                        if (!s_snap_reference_tex || s_snap_reference_tex.width != ab_w ||
                            s_snap_reference_tex.height != ab_h) {
                            MTLTextureDescriptor *rd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                                         width:ab_w height:ab_h mipmapped:NO];
                            rd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                            rd.storageMode = MTLStorageModePrivate;
                            s_snap_reference_tex = [dev newTextureWithDescriptor:rd];
                        }
                        if (s_snap_reference_tex) {
                            MTLRenderPassDescriptor *rd = [MTLRenderPassDescriptor renderPassDescriptor];
                            rd.colorAttachments[0].texture = s_snap_reference_tex;
                            rd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                            rd.colorAttachments[0].storeAction = MTLStoreActionStore;
                            id<MTLRenderCommandEncoder> re = [cmd renderCommandEncoderWithDescriptor:rd];
                            if (re) {
                                re.label = @"PreScale RT opaque reference (A/B capture)";
                                [re setRenderPipelineState:s_prescale_pso];
                                struct PreScaleParamsHost rp = {cfg->rt_shadow_strength, 1, is_hdr, 0.0f};
                                [re setFragmentBytes:&rp length:sizeof rp atIndex:0];
                                [re setFragmentBytes:&ui_rects length:sizeof ui_rects atIndex:1];
                                [re setFragmentTexture:color_tex atIndex:0];
                                [re setFragmentTexture:rt_reference_mask atIndex:1];
                                [re setFragmentSamplerState:s_lin_sampler atIndex:0];
                                [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                                [re endEncoding];
                                reference_color_buf = [dev newBufferWithLength:(size_t)ab_w * 4u * ab_h
                                                                         options:MTLResourceStorageModeShared];
                            }
                        }
                    }
                }
                /* RECOMP_METAL_SNAP_FX_AB dumps the same frame through the
                 * final present pass with MetalFX and CAS individually
                 * bypassed, so the on/off slices share one frame. */
                if (snap_buf && getenv("RECOMP_METAL_SNAP_FX_AB") &&
                    s_prescale_tex && s_upscaled_tex && s_cas_pso) {
                    const char *fx_trig = getenv("RECOMP_METAL_SNAP_FX_TRIGGER");
                    int trig_ok = 1;
                    if (fx_trig && *fx_trig) {
                        FILE *tf = fopen(fx_trig, "rb");
                        trig_ok = (tf != NULL);
                        if (tf)
                            fclose(tf);
                    }
                    if (trig_ok) {
                        if (!s_snap_fx_tex || s_snap_fx_tex.width != out_w ||
                            s_snap_fx_tex.height != out_h) {
                            MTLTextureDescriptor *td =
                                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                  width:out_w
                                                                                 height:out_h
                                                                              mipmapped:NO];
                            td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                            td.storageMode = MTLStorageModePrivate;
                            s_snap_fx_tex = [dev newTextureWithDescriptor:td];
                        }
                        if (s_snap_fx_tex) {
                            id<MTLTexture> srcs[4] = { s_upscaled_tex, s_prescale_tex,
                                                       s_upscaled_tex, s_prescale_tex };
                            int fx_cas[4] = { 1, 1, 0, 0 }; /* MFX on, MFX off, CAS off, both off */
                            size_t fx_row = (size_t)out_w * 4u;
                            for (int vi = 0; vi < 4; vi++) {
                                fx_buf[vi] = [dev newBufferWithLength:fx_row * out_h
                                                              options:MTLResourceStorageModeShared];
                                if (!fx_buf[vi])
                                    continue;
                                MTLRenderPassDescriptor *fx_rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                                fx_rpd.colorAttachments[0].texture = s_snap_fx_tex;
                                fx_rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                                fx_rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                                id<MTLRenderCommandEncoder> fx_enc =
                                    [cmd renderCommandEncoderWithDescriptor:fx_rpd];
                                fx_enc.label = @"FX A/B (MetalFX / CAS)";
                                [fx_enc setRenderPipelineState:s_cas_pso];
                                struct CasParamsHost fcp = {
                                    { 1.0f / (float)srcs[vi].width, 1.0f / (float)srcs[vi].height },
                                    { dst_scale_x, dst_scale_y },
                                    { dst_off_x, dst_off_y },
                                    cfg->cas_sharpness,
                                    (cfg->display_gamma > 0.1f) ? (1.0f / cfg->display_gamma) : 1.0f,
                                    fx_cas[vi],
                                    0,
                                    1.0f,
                                    0.0f
                                };
                                [fx_enc setFragmentBytes:&fcp length:sizeof fcp atIndex:0];
                                [fx_enc setFragmentBytes:&ui_rects length:sizeof ui_rects atIndex:1];
                                [fx_enc setFragmentTexture:srcs[vi] atIndex:0];
                                [fx_enc setFragmentSamplerState:s_lin_sampler atIndex:0];
                                [fx_enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                                [fx_enc endEncoding];
                                id<MTLBlitCommandEncoder> fb = [cmd blitCommandEncoder];
                                [fb copyFromTexture:s_snap_fx_tex
                                        sourceSlice:0 sourceLevel:0
                                       sourceOrigin:MTLOriginMake(0, 0, 0)
                                         sourceSize:MTLSizeMake(out_w, out_h, 1)
                                           toBuffer:fx_buf[vi]
                                  destinationOffset:0
                             destinationBytesPerRow:fx_row
                           destinationBytesPerImage:fx_row * out_h];
                                [fb endEncoding];
                            }
                            fx_ready = 1;
                        }
                    }
                }
                if (snap_buf) {
                    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
                    [blit copyFromTexture:drawable.texture
                              sourceSlice:0 sourceLevel:0
                             sourceOrigin:MTLOriginMake(0, 0, 0)
                               sourceSize:MTLSizeMake(snap_w, snap_h, 1)
                                 toBuffer:snap_buf
                        destinationOffset:0
                   destinationBytesPerRow:row_b
                 destinationBytesPerImage:row_b * snap_h];
                    if (mask_tex && mask_buf) {
                        [blit copyFromTexture:mask_tex
                                  sourceSlice:0 sourceLevel:0
                                 sourceOrigin:MTLOriginMake(0, 0, 0)
                                   sourceSize:MTLSizeMake(mask_w, mask_h, 1)
                                     toBuffer:mask_buf
                            destinationOffset:0
                       destinationBytesPerRow:mask_row
                     destinationBytesPerImage:(size_t)mask_row * mask_h];
                    }
                    if (reference_mask_buf) {
                        [blit copyFromTexture:rt_reference_mask
                                  sourceSlice:0 sourceLevel:0
                                 sourceOrigin:MTLOriginMake(0, 0, 0)
                                   sourceSize:MTLSizeMake(mask_w, mask_h, 1)
                                     toBuffer:reference_mask_buf
                            destinationOffset:0
                       destinationBytesPerRow:mask_row
                     destinationBytesPerImage:(size_t)mask_row * mask_h];
                    }
                    if (color_marker_buf)
                        [blit copyFromBuffer:color_marker sourceOffset:0 toBuffer:color_marker_buf destinationOffset:0 size:8];
                    if (before_buf && after_buf) {
                        size_t ab_row = (size_t)ab_w * 4u;
                        [blit copyFromTexture:s_snap_nort_tex
                                  sourceSlice:0 sourceLevel:0
                                 sourceOrigin:MTLOriginMake(0, 0, 0)
                                   sourceSize:MTLSizeMake(ab_w, ab_h, 1)
                                     toBuffer:before_buf
                            destinationOffset:0
                       destinationBytesPerRow:ab_row
                     destinationBytesPerImage:ab_row * ab_h];
                        [blit copyFromTexture:s_prescale_tex
                                  sourceSlice:0 sourceLevel:0
                                 sourceOrigin:MTLOriginMake(0, 0, 0)
                                   sourceSize:MTLSizeMake(ab_w, ab_h, 1)
                                     toBuffer:after_buf
                            destinationOffset:0
                       destinationBytesPerRow:ab_row
                     destinationBytesPerImage:ab_row * ab_h];
                    }
                    if (reference_color_buf)
                        [blit copyFromTexture:s_snap_reference_tex sourceSlice:0 sourceLevel:0
                                 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(ab_w, ab_h, 1)
                                     toBuffer:reference_color_buf destinationOffset:0
                       destinationBytesPerRow:(size_t)ab_w * 4u destinationBytesPerImage:(size_t)ab_w * 4u * ab_h];
                    [blit endEncoding];
                } else {
                    do_snap = 0;
                }
            }

            [cmd presentDrawable:drawable];
            [cmd commit];
            s_last_pres_cmd = cmd;

            if (do_snap && snap_buf) {
                [cmd waitUntilCompleted];
                if (cmd.status != MTLCommandBufferStatusCompleted) {
                    fprintf(stderr, "[METAL PRESENT] snapshot command failed; capture discarded\n");
                    do_snap = 0;
                }
            }
            EfbbSceneStampFields scene_stamp;
            scene_stamp_for_present(&scene_stamp);

            if (do_snap && snap_buf) {
                char path[512];
                unsigned snap_index = s_snap_idx++;
                scene_write_sidecar(snap_dir, snap_index, &scene_stamp);
                if (getenv("RECOMP_RT_FRAME_DIAG")) {
                    if (getenv("RECOMP_RT_DIAG_STAMP"))
                        fprintf(stderr, "[RT SNAP] index=%u seq=%llu mask_frame=%lld ref_frame=%lld color_frame=%lld\n",
                                snap_index, (unsigned long long)seq,
                                (long long)rt_diag_mask_frame(mask_buf, mask_w),
                                (long long)rt_diag_mask_frame(reference_mask_buf, mask_w),
                                (long long)rt_diag_mask_frame(color_marker_buf, 8));
                    else
                        fprintf(stderr, "[RT SNAP] index=%u seq=%llu\n", snap_index, (unsigned long long)seq);
                }
                snprintf(path, sizeof path, "%s/snap_%03u.bmp", snap_dir, snap_index);
                write_bmp_bgra(path, snap_buf.contents, snap_w, snap_h);
                fprintf(stderr, "[METAL PRESENT] captured %ux%u -> %s\n", snap_w, snap_h, path);
                if (mask_tex && mask_buf) {
                    char mpath[512];
                    snprintf(mpath, sizeof mpath, "%s/snap_%03u_mask.pgm", snap_dir, snap_index);
                    FILE *mf = fopen(mpath, "wb");
                    if (mf) {
                        fprintf(mf, "P5\n%u %u\n255\n", mask_w, mask_h);
                        const uint8_t *msrc = (const uint8_t *)mask_buf.contents;
                        for (uint32_t y = 0; y < mask_h; y++)
                            fwrite(msrc + (size_t)y * mask_row, 1, mask_w, mf);
                        fclose(mf);
                        fprintf(stderr, "[METAL PRESENT] rt mask %ux%u -> %s\n",
                                mask_w, mask_h, mpath);
                    }
                }
                if (reference_mask_buf) {
                    char mpath[512];
                    snprintf(mpath, sizeof mpath, "%s/snap_%03u_static_mask.pgm", snap_dir, snap_index);
                    FILE *mf = fopen(mpath, "wb");
                    if (mf) {
                        fprintf(mf, "P5\n%u %u\n255\n", mask_w, mask_h);
                        const uint8_t *msrc = (const uint8_t *)reference_mask_buf.contents;
                        for (uint32_t y = 0; y < mask_h; y++)
                            fwrite(msrc + (size_t)y * mask_row, 1, mask_w, mf);
                        fclose(mf);
                    }
                }
                if (before_buf && after_buf) {
                    char apath[512];
                    snprintf(apath, sizeof apath, "%s/snap_%03u_rt_off.bmp",
                             snap_dir, snap_index);
                    write_bmp_bgra(apath, before_buf.contents, ab_w, ab_h);
                    snprintf(apath, sizeof apath, "%s/snap_%03u_rt_on.bmp",
                             snap_dir, snap_index);
                    write_bmp_bgra(apath, after_buf.contents, ab_w, ab_h);
                    fprintf(stderr, "[METAL PRESENT] rt a/b %ux%u -> %s/snap_%03u_rt_{off,on}.bmp\n",
                            ab_w, ab_h, snap_dir, snap_index);
                }
                if (reference_color_buf) {
                    char rpath[512];
                    snprintf(rpath, sizeof rpath, "%s/snap_%03u_rt_reference.bmp", snap_dir, snap_index);
                    write_bmp_bgra(rpath, reference_color_buf.contents, ab_w, ab_h);
                }
                if (fx_ready) {
                    static const char *fx_names[4] = { "fx_mfx_on", "fx_mfx_off",
                                                       "fx_cas_off", "fx_all_off" };
                    for (int vi = 0; vi < 4; vi++) {
                        if (!fx_buf[vi])
                            continue;
                        char fpath[512];
                        snprintf(fpath, sizeof fpath, "%s/snap_%03u_%s.bmp",
                                 snap_dir, snap_index, fx_names[vi]);
                        write_bmp_bgra(fpath, fx_buf[vi].contents, out_w, out_h);
                    }
                    fprintf(stderr, "[METAL PRESENT] fx a/b %ux%u -> %s/snap_%03u_fx_*.bmp\n",
                            out_w, out_h, snap_dir, snap_index);
                }
            }

            __atomic_add_fetch(&s_presented_count, 1, __ATOMIC_RELAXED);
            if (seq != prev_shown)
                __atomic_add_fetch(&s_fresh_count, 1, __ATOMIC_RELAXED);

            if (log_latency && pub_ns) {
                uint64_t age_us = (pres_now_ns() - pub_ns) / 1000ull;
                age_us_sum += age_us;
                if (age_us > age_us_max) age_us_max = age_us;
                nd_us_sum += nd_us;
                if (nd_us > nd_us_max) nd_us_max = nd_us;
                if (++lat_frames >= 120) {
                    uint64_t sg_us = __atomic_exchange_n(&s_scene_gpu_us_sum, 0, __ATOMIC_RELAXED);
                    uint64_t sg_n  = __atomic_exchange_n(&s_scene_gpu_count, 0, __ATOMIC_RELAXED);
                    uint64_t pg_us = __atomic_exchange_n(&s_pres_gpu_us_sum, 0, __ATOMIC_RELAXED);
                    uint64_t pg_n  = __atomic_exchange_n(&s_pres_gpu_count, 0, __ATOMIC_RELAXED);
                    double sg_ms = sg_n ? ((double)sg_us / (double)sg_n / 1000.0) : 0.0;
                    double pg_ms = pg_n ? ((double)pg_us / (double)pg_n / 1000.0) : 0.0;
                    fprintf(stderr,
                            "[METAL PRESENT] latency: publish->commit avg=%.2fms max=%.2fms | "
                            "nextDrawable avg=%.2fms max=%.2fms | scene_cmd_avg=%.2fms scene_cmds=%llu "
                            "present_cmd_avg=%.2fms present_cmds=%llu | skipped_stale=%llu\n",
                            (double)age_us_sum / (double)lat_frames / 1000.0,
                            (double)age_us_max / 1000.0,
                            (double)nd_us_sum / (double)lat_frames / 1000.0,
                            (double)nd_us_max / 1000.0,
                            sg_ms, (unsigned long long)sg_n, pg_ms, (unsigned long long)pg_n,
                            (unsigned long long)__atomic_load_n(&s_skipped_stale_count, __ATOMIC_RELAXED));
                    lat_frames = 0;
                    age_us_sum = 0; age_us_max = 0;
                    nd_us_sum = 0; nd_us_max = 0;
                }
            }
        }
    }
    return NULL;
}
