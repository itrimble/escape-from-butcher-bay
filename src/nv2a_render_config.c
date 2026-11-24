#include "nv2a_render_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int env_bool(const char *name, int def_val)
{
    const char *e = getenv(name);
    if (!e || !*e)
        return def_val;
    if (strcmp(e, "0") == 0 || strcmp(e, "false") == 0 || strcmp(e, "off") == 0)
        return 0;
    return 1;
}

static int env_int(const char *name, int def_val, int lo, int hi)
{
    const char *e = getenv(name);
    int v = (e && *e) ? atoi(e) : def_val;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}

static float env_float(const char *name, float def_val, float lo, float hi)
{
    const char *e = getenv(name);
    float v = (e && *e) ? (float)atof(e) : def_val;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}

static void load_from_ini(Nv2aRenderConfig *c)
{
    FILE *f = fopen("settings.ini", "r");
    char line[256];
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char key[64], val[64];
        if (sscanf(line, " %63[A-Za-z0-9_] = %63s", key, val) != 2)
            continue;
        if (strcmp(key, "backend") == 0) {
            c->use_metal = (strcmp(val, "gl") != 0 && strcmp(val, "opengl") != 0);
        } else if (strcmp(key, "widescreen") == 0) {
            c->widescreen = atoi(val) != 0;
        } else if (strcmp(key, "internal_scale") == 0) {
            c->internal_scale = atoi(val);
        } else if (strcmp(key, "msaaSampleCount") == 0 || strcmp(key, "msaa_sample_count") == 0) {
            c->msaa_sample_count = atoi(val);
        } else if (strcmp(key, "maxAnisotropy") == 0 || strcmp(key, "max_anisotropy") == 0) {
            c->max_anisotropy = atoi(val);
        } else if (strcmp(key, "enableMetalFXSpatial") == 0 || strcmp(key, "enable_metalfx_spatial") == 0) {
            c->enable_metalfx_spatial = atoi(val) != 0;
        } else if (strcmp(key, "enableCAS") == 0 || strcmp(key, "enable_cas") == 0) {
            c->enable_cas = atoi(val) != 0;
        } else if (strcmp(key, "casSharpness") == 0 || strcmp(key, "cas_sharpness") == 0) {
            c->cas_sharpness = (float)atof(val);
        } else if (strcmp(key, "enableProceduralDetail") == 0 || strcmp(key, "enable_procedural_detail") == 0) {
            c->enable_procedural_detail = atoi(val) != 0;
        } else if (strcmp(key, "enableHybridRTShadows") == 0 || strcmp(key, "enable_hybrid_rt_shadows") == 0) {
            c->enable_hybrid_rt_shadows = atoi(val) != 0;
        } else if (strcmp(key, "rtShadowStrength") == 0 || strcmp(key, "rt_shadow_strength") == 0) {
            c->rt_shadow_strength = (float)atof(val);
        } else if (strcmp(key, "hdrOffscreen") == 0 || strcmp(key, "hdr_offscreen") == 0) {
            c->hdr_offscreen = atoi(val) != 0;
        } else if (strcmp(key, "target4KPresent") == 0 || strcmp(key, "target_4k_present") == 0) {
            c->target_4k_present = atoi(val) != 0;
        } else if (strcmp(key, "metalDrawableCount") == 0 || strcmp(key, "metal_drawable_count") == 0) {
            c->metal_drawable_count = atoi(val);
        }
    }
    fclose(f);
}

const Nv2aRenderConfig *nv2a_render_config_get(void)
{
    static int inited;
    static Nv2aRenderConfig cfg;

    if (inited)
        return &cfg;
    inited = 1;

    memset(&cfg, 0, sizeof cfg);
#ifdef __APPLE__
    cfg.use_metal = 1;
#else
    cfg.use_metal = 0;
#endif
    cfg.widescreen = 1;
    cfg.internal_scale = 3;          /* 640x480 -> 1920x1080 (16:9) or 1920x1440 (4:3), <= 2048w */
    cfg.msaa_sample_count = 4;
    cfg.max_anisotropy = 16;
    cfg.lod_bias = -0.35f;
    cfg.hdr_offscreen = 1;
    cfg.enable_metalfx_spatial = 1;
    cfg.enable_cas = 1;
    cfg.cas_sharpness = 0.55f;
    cfg.enable_procedural_detail = 1;
    cfg.detail_strength = 0.045f;
    cfg.detail_scale = 2.5f;
    cfg.detail_fade_near = 4.0f;
    cfg.detail_fade_far = 28.0f;
    cfg.enable_hybrid_rt_shadows = 1;
    cfg.rt_shadow_strength = 0.38f;
    cfg.shadow_depth_bias = 1.5f;
    cfg.shadow_slope_bias = 0.5f;
    cfg.display_gamma = 1.5f;
    cfg.direct_metal_present = 1;
    cfg.target_4k_present = 0;       /* native Retina drawable in windows (e.g. 2560x1440), full 4K in fullscreen */
    cfg.metal_drawable_count = 3;    /* 3 drawables + immediate WindowServer handoff = 0.02ms nextDrawable, 0 drops */

    load_from_ini(&cfg);

    /* Environment overrides (take priority over settings.ini). */
    {
        const char *be = getenv("RECOMP_NV2A_BACKEND");
        if (be && *be) {
            if (strcmp(be, "gl") == 0 || strcmp(be, "opengl") == 0)
                cfg.use_metal = 0;
            else if (strcmp(be, "metal") == 0)
                cfg.use_metal = 1;
        }
    }
    cfg.widescreen = env_bool("RECOMP_WIDESCREEN", cfg.widescreen);
    cfg.internal_scale = env_int("RECOMP_INTERNAL_SCALE", cfg.internal_scale, 1, 3);
    cfg.msaa_sample_count = env_int("RECOMP_MSAA", cfg.msaa_sample_count, 1, 4);
    if (cfg.msaa_sample_count != 1 && cfg.msaa_sample_count != 2 && cfg.msaa_sample_count != 4)
        cfg.msaa_sample_count = 4;
    cfg.max_anisotropy = env_int("RECOMP_MAX_ANISO", cfg.max_anisotropy, 1, 16);
    cfg.hdr_offscreen = env_bool("RECOMP_HDR_FBO", cfg.hdr_offscreen);
    cfg.enable_metalfx_spatial = env_bool("RECOMP_METALFX", cfg.enable_metalfx_spatial);
    cfg.lod_bias = env_float("RECOMP_LOD_BIAS",
                             cfg.enable_metalfx_spatial ? cfg.lod_bias : 0.0f,
                             -2.0f, 1.0f);
    cfg.enable_cas = env_bool("RECOMP_CAS", cfg.enable_cas);
    cfg.cas_sharpness = env_float("RECOMP_CAS_SHARPNESS", cfg.cas_sharpness, 0.0f, 1.0f);
    cfg.enable_procedural_detail = env_bool("RECOMP_PROCEDURAL_DETAIL", cfg.enable_procedural_detail);
    cfg.detail_strength = env_float("RECOMP_DETAIL_STRENGTH", cfg.detail_strength, 0.0f, 0.25f);
    cfg.detail_scale = env_float("RECOMP_DETAIL_SCALE", cfg.detail_scale, 0.25f, 16.0f);
    cfg.detail_fade_near = env_float("RECOMP_DETAIL_FADE_NEAR", cfg.detail_fade_near, 0.1f, 100.0f);
    cfg.detail_fade_far = env_float("RECOMP_DETAIL_FADE_FAR", cfg.detail_fade_far, 1.0f, 200.0f);
    cfg.enable_hybrid_rt_shadows = env_bool("RECOMP_HYBRID_RT", cfg.enable_hybrid_rt_shadows);
    cfg.rt_shadow_strength = env_float("RECOMP_RT_SHADOW_STRENGTH", cfg.rt_shadow_strength, 0.0f, 1.0f);
    cfg.shadow_depth_bias = env_float("RECOMP_SHADOW_DEPTH_BIAS", cfg.shadow_depth_bias, -32.0f, 32.0f);
    cfg.shadow_slope_bias = env_float("RECOMP_SHADOW_SLOPE_BIAS", cfg.shadow_slope_bias, -16.0f, 16.0f);
    cfg.display_gamma = env_float("RECOMP_DISPLAY_GAMMA", cfg.display_gamma, 0.5f, 3.0f);
    cfg.direct_metal_present = env_bool("RECOMP_METAL_PRESENT", cfg.direct_metal_present);
    cfg.target_4k_present = env_bool("RECOMP_TARGET_4K", cfg.target_4k_present);
    cfg.metal_drawable_count = env_int("RECOMP_METAL_DRAWABLES", cfg.metal_drawable_count, 2, 3);

    return &cfg;
}

void nv2a_render_config_log(const Nv2aRenderConfig *cfg)
{
    uint32_t iw = 0, ih = 0, ow = 0, oh = 0;
    nv2a_render_config_target_size(cfg, 640, 480, &iw, &ih);
    nv2a_render_config_output_4k_size(cfg, &ow, &oh);
    fprintf(stderr,
            "[NV2A CFG] backend=%s aspect=%s internal=%ux%u (scale=%dx) output=%ux%u "
            "msaa=%dx aniso=%dx lod_bias=%.2f hdr=%d metalfx=%d cas=%d(%.2f) "
            "detail=%d(%.3f) rt=%d(%.2f) drawables=%d shadow_bias=(%.1f,%.1f)\n",
            cfg->use_metal ? "metal" : "gl",
            cfg->widescreen ? "16:9" : "4:3",
            iw, ih, cfg->internal_scale, ow, oh,
            cfg->msaa_sample_count, cfg->max_anisotropy, cfg->lod_bias,
            cfg->hdr_offscreen, cfg->enable_metalfx_spatial,
            cfg->enable_cas, cfg->cas_sharpness,
            cfg->enable_procedural_detail, cfg->detail_strength,
            cfg->enable_hybrid_rt_shadows, cfg->rt_shadow_strength,
            cfg->metal_drawable_count,
            cfg->shadow_depth_bias, cfg->shadow_slope_bias);
}

void nv2a_render_config_target_size(const Nv2aRenderConfig *cfg,
                                    uint32_t guest_w, uint32_t guest_h,
                                    uint32_t *out_w, uint32_t *out_h)
{
    uint32_t scale = (cfg && cfg->internal_scale >= 1) ? (uint32_t)cfg->internal_scale : 1u;
    uint32_t w = guest_w * scale;
    uint32_t h = guest_h * scale;

    /* For 16:9 Hor+ widescreen with 640x480 anamorphic Xbox output, map
     * 3x 640x480 -> 1920x1080 (exact 16:9 square pixels, width <= 2048px cap)
     * and scale proportional auxiliary surfaces (e.g. 320x240 bloom -> 960x540). */
    if (cfg && cfg->widescreen && scale > 1u &&
        guest_w * 3u == guest_h * 4u) {
        h = (w * 9u + 8u) / 16u;
        if (h < guest_h)
            h = guest_h;
    }

    /* Enforce Starbreeze's 2048px width ceiling strictly. */
    if (w > 2048u) {
        h = (uint32_t)(((uint64_t)h * 2048u) / w);
        w = 2048u;
    }
    if (w < 1u) w = 1u;
    if (h < 1u) h = 1u;
    *out_w = w;
    *out_h = h;
}

void nv2a_render_config_output_4k_size(const Nv2aRenderConfig *cfg,
                                       uint32_t *out_w, uint32_t *out_h)
{
    if (cfg && cfg->widescreen) {
        *out_w = 3840u;
        *out_h = 2160u;
    } else {
        *out_w = 2880u;
        *out_h = 2160u;
    }
}
