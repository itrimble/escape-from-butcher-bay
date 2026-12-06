/* Runtime configuration and feature flags for the native macOS Metal NV2A
 * renderer, 4K MetalFX upscaler, post-processing, and hybrid RT shadow pass.
 *
 * Values load once from settings.ini (if present) and can be overridden by
 * environment variables for rapid A/B benchmarking. */
#ifndef NV2A_RENDER_CONFIG_H
#define NV2A_RENDER_CONFIG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int   use_metal;                /* 1 = Metal backend (default on macOS), 0 = CGL OpenGL */
    int   widescreen;               /* 1 = 16:9 Hor+ (1920x1080 -> 3840x2160), 0 = 4:3 (1920x1440 -> 2880x2160) */
    int   internal_scale;           /* 1..3; guest 640x480 scaled strictly <= 2048px wide */
    int   msaa_sample_count;        /* 1 or 4 */
    int   max_anisotropy;           /* 1..16 (default 16) */
    float lod_bias;                 /* negative LOD bias for crisp MetalFX input (default -0.35) */
    int   hdr_offscreen;            /* 1 = RGBA16Float offscreen color targets, 0 = BGRA8Unorm */
    int   enable_metalfx_spatial;   /* 1 = MTLFXSpatialScaler to 4K drawable */
    int   enable_cas;               /* 1 = Contrast Adaptive Sharpening */
    float cas_sharpness;            /* 0.0..1.0 (default 0.55) */
    int   enable_procedural_detail; /* 1 = distance-faded surface/world micro-detail */
    float detail_strength;          /* micro-detail contrast amplitude (default 0.045) */
    float detail_scale;             /* spatial frequency multiplier (default 2.5) */
    float detail_fade_near;         /* eye-space distance where detail begins fading (default 4.0) */
    float detail_fade_far;          /* eye-space distance where detail reaches zero (default 28.0) */
    int   enable_hybrid_rt_shadows; /* 1 = Metal BLAS/TLAS compute shadow pass (when supported) */
    float rt_shadow_strength;       /* 0.0..1.0 compositing strength (default 0.65) */
    float shadow_depth_bias;        /* constant depth bias for shadow-volume draws */
    float shadow_slope_bias;        /* slope-scaled depth bias for shadow-volume draws */
    float display_gamma;            /* CRT-to-sRGB display gamma lift (default 1.5) */
    int   direct_metal_present;     /* 1 = direct CAMetalLayer presenter, 0 = SDL readback path */
    int   target_4k_present;        /* 0 = native Retina drawable up to 4K (default), 1 = force 4K supersample in windows */
    int   metal_drawable_count;     /* 2 or 3 (default 3 with immediate WindowServer handoff) */
    int   enable_hdr_display;       /* 1 = macOS XDR/EDR RGBA16Float Extended Linear sRGB output (Shift+F5) */
    int   glyph_style;              /* -1 = auto, 0 = Xbox, 1 = PlayStation, 2 = Computer (PC) */
    int   show_osd;                 /* 1 = draw native-4K live settings/controls overlay (F10) */
    float stick_deadzone;           /* radial deadzone 0..0.45 (default 0.08) */
    float stick_curve;              /* response curve exponent 0.5..3.0 (default 1.0) */
    float stick_sensitivity;        /* stick multiplier 0.25..2.5 (default 1.0) */
    float mkb_sensitivity;          /* mouse aim sensitivity 0.1..5.0 (default 1.0) */
    int   mkb_invert_y;             /* 1 = invert vertical mouse aim */
} Nv2aRenderConfig;

const Nv2aRenderConfig *nv2a_render_config_get(void);
Nv2aRenderConfig       *nv2a_render_config_mut(void);
void nv2a_render_config_save(const Nv2aRenderConfig *cfg);
void nv2a_render_config_log(const Nv2aRenderConfig *cfg);

/* Render aspect requested by a widescreen code mod through RECOMP_WS_ASPECT,
 * or 0 when none is active.  RECOMP_WS_TOGGLE, when set, names a file that
 * must exist; the plugin uses the same gate, so the host and the guest change
 * together and one boot can prove a before/after pair. */
float nv2a_render_config_ws_aspect(void);

/* Compute the host internal render resolution for a guest surface, enforcing
 * Starbreeze's 2048px width ceiling while scaling 640x480 to 1920x1080 (16:9)
 * or 1920x1440 (4:3). */
void nv2a_render_config_target_size(const Nv2aRenderConfig *cfg,
                                    uint32_t guest_w, uint32_t guest_h,
                                    uint32_t *out_w, uint32_t *out_h);

/* Target 4K output dimensions for MTLFXSpatialScaler / CAMetalLayer. */
void nv2a_render_config_output_4k_size(const Nv2aRenderConfig *cfg,
                                       uint32_t *out_w, uint32_t *out_h);

#ifdef __cplusplus
}
#endif

#endif /* NV2A_RENDER_CONFIG_H */
