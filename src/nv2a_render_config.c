#include "nv2a_render_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

float nv2a_render_config_ws_aspect(void)
{
    const char *env = getenv("RECOMP_WS_ASPECT");
    const char *toggle = getenv("RECOMP_WS_TOGGLE");
    float aspect;

    if (env == NULL || env[0] == '\0')
        return 0.0f;
    if (toggle != NULL && toggle[0] != '\0' && access(toggle, F_OK) != 0)
        return 0.0f;
    aspect = (float)atof(env);
    if (!(aspect >= 1.0f && aspect <= 3.0f))
        return 0.0f;
    return aspect;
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
        } else if (strcmp(key, "enableHDRDisplay") == 0 || strcmp(key, "enable_hdr_display") == 0) {
            c->enable_hdr_display = atoi(val) != 0;
        } else if (strcmp(key, "glyphStyle") == 0 || strcmp(key, "glyph_style") == 0) {
            if (strcmp(val, "auto") == 0 || strcmp(val, "-1") == 0) c->glyph_style = -1;
            else if (strcmp(val, "ps") == 0 || strcmp(val, "playstation") == 0 || strcmp(val, "1") == 0) c->glyph_style = 1;
            else if (strcmp(val, "pc") == 0 || strcmp(val, "kb") == 0 || strcmp(val, "computer") == 0 || strcmp(val, "2") == 0) c->glyph_style = 2;
            else c->glyph_style = 0;
        } else if (strcmp(key, "stickDeadzone") == 0 || strcmp(key, "stick_deadzone") == 0) {
            c->stick_deadzone = (float)atof(val);
        } else if (strcmp(key, "stickCurve") == 0 || strcmp(key, "stick_curve") == 0) {
            c->stick_curve = (float)atof(val);
        } else if (strcmp(key, "stickSensitivity") == 0 || strcmp(key, "stick_sensitivity") == 0) {
            c->stick_sensitivity = (float)atof(val);
        } else if (strcmp(key, "mkbSensitivity") == 0 || strcmp(key, "mkb_sensitivity") == 0) {
            c->mkb_sensitivity = (float)atof(val);
        } else if (strcmp(key, "mkbInvertY") == 0 || strcmp(key, "mkb_invert_y") == 0) {
            c->mkb_invert_y = atoi(val) != 0;
        }
    }
    fclose(f);
}

static int s_cfg_inited;
static Nv2aRenderConfig s_cfg;

Nv2aRenderConfig *nv2a_render_config_mut(void)
{
    if (s_cfg_inited)
        return &s_cfg;
    s_cfg_inited = 1;

    memset(&s_cfg, 0, sizeof s_cfg);
#ifdef __APPLE__
    s_cfg.use_metal = 1;
#else
    s_cfg.use_metal = 0;
#endif
    s_cfg.widescreen = 1;
    s_cfg.internal_scale = 3;          /* 640x480 -> 1920x1080 (16:9) or 1920x1440 (4:3), <= 2048w */
    s_cfg.msaa_sample_count = 4;
    s_cfg.max_anisotropy = 16;
    s_cfg.lod_bias = -0.35f;
    s_cfg.hdr_offscreen = 1;
    s_cfg.enable_metalfx_spatial = 1;
    s_cfg.enable_cas = 1;
    s_cfg.cas_sharpness = 0.55f;
    s_cfg.enable_procedural_detail = 1;
    s_cfg.detail_strength = 0.045f;
    s_cfg.detail_scale = 2.5f;
    s_cfg.detail_fade_near = 4.0f;
    s_cfg.detail_fade_far = 28.0f;
    s_cfg.enable_hybrid_rt_shadows = 1;
    s_cfg.rt_shadow_strength = 0.38f;
    s_cfg.shadow_depth_bias = 1.5f;
    s_cfg.shadow_slope_bias = 0.5f;
    s_cfg.display_gamma = 1.5f;
    s_cfg.direct_metal_present = 1;
    s_cfg.target_4k_present = 0;       /* native Retina drawable in windows (e.g. 2560x1440), full 4K in fullscreen */
    s_cfg.metal_drawable_count = 3;    /* 3 drawables + immediate WindowServer handoff = 0.02ms nextDrawable, 0 drops */
    s_cfg.glyph_style = -1;            /* auto-switch PlayStation / Computer (PC) / Xbox */
    s_cfg.show_osd = 0;
    s_cfg.stick_deadzone = 0.08f;
    s_cfg.stick_curve = 1.0f;
    s_cfg.stick_sensitivity = 1.0f;
    s_cfg.mkb_sensitivity = 1.0f;
    s_cfg.mkb_invert_y = 0;

    load_from_ini(&s_cfg);

    /* Environment overrides (take priority over settings.ini). */
    {
        const char *be = getenv("RECOMP_NV2A_BACKEND");
        if (be && *be) {
            if (strcmp(be, "gl") == 0 || strcmp(be, "opengl") == 0)
                s_cfg.use_metal = 0;
            else if (strcmp(be, "metal") == 0)
                s_cfg.use_metal = 1;
        }
    }
    s_cfg.widescreen = env_bool("RECOMP_WIDESCREEN", s_cfg.widescreen);
    s_cfg.internal_scale = env_int("RECOMP_INTERNAL_SCALE", s_cfg.internal_scale, 1, 3);
    s_cfg.msaa_sample_count = env_int("RECOMP_MSAA", s_cfg.msaa_sample_count, 1, 4);
    if (s_cfg.msaa_sample_count != 1 && s_cfg.msaa_sample_count != 2 && s_cfg.msaa_sample_count != 4)
        s_cfg.msaa_sample_count = 4;
    s_cfg.max_anisotropy = env_int("RECOMP_MAX_ANISO", s_cfg.max_anisotropy, 1, 16);
    s_cfg.hdr_offscreen = env_bool("RECOMP_HDR_FBO", s_cfg.hdr_offscreen);
    s_cfg.enable_metalfx_spatial = env_bool("RECOMP_METALFX", s_cfg.enable_metalfx_spatial);
    s_cfg.lod_bias = env_float("RECOMP_LOD_BIAS",
                               s_cfg.enable_metalfx_spatial ? s_cfg.lod_bias : 0.0f,
                               -2.0f, 1.0f);
    s_cfg.enable_cas = env_bool("RECOMP_CAS", s_cfg.enable_cas);
    s_cfg.cas_sharpness = env_float("RECOMP_CAS_SHARPNESS", s_cfg.cas_sharpness, 0.0f, 1.0f);
    s_cfg.enable_procedural_detail = env_bool("RECOMP_PROCEDURAL_DETAIL", s_cfg.enable_procedural_detail);
    s_cfg.detail_strength = env_float("RECOMP_DETAIL_STRENGTH", s_cfg.detail_strength, 0.0f, 0.25f);
    s_cfg.detail_scale = env_float("RECOMP_DETAIL_SCALE", s_cfg.detail_scale, 0.25f, 16.0f);
    s_cfg.detail_fade_near = env_float("RECOMP_DETAIL_FADE_NEAR", s_cfg.detail_fade_near, 0.1f, 100.0f);
    s_cfg.detail_fade_far = env_float("RECOMP_DETAIL_FADE_FAR", s_cfg.detail_fade_far, 1.0f, 200.0f);
    s_cfg.enable_hybrid_rt_shadows = env_bool("RECOMP_HYBRID_RT", s_cfg.enable_hybrid_rt_shadows);
    s_cfg.rt_shadow_strength = env_float("RECOMP_RT_SHADOW_STRENGTH", s_cfg.rt_shadow_strength, 0.0f, 1.0f);
    s_cfg.shadow_depth_bias = env_float("RECOMP_SHADOW_DEPTH_BIAS", s_cfg.shadow_depth_bias, -32.0f, 32.0f);
    s_cfg.shadow_slope_bias = env_float("RECOMP_SHADOW_SLOPE_BIAS", s_cfg.shadow_slope_bias, -16.0f, 16.0f);
    s_cfg.display_gamma = env_float("RECOMP_DISPLAY_GAMMA", s_cfg.display_gamma, 0.5f, 3.0f);
    s_cfg.direct_metal_present = env_bool("RECOMP_METAL_PRESENT", s_cfg.direct_metal_present);
    s_cfg.target_4k_present = env_bool("RECOMP_TARGET_4K", s_cfg.target_4k_present);
    s_cfg.metal_drawable_count = env_int("RECOMP_METAL_DRAWABLES", s_cfg.metal_drawable_count, 2, 3);
    s_cfg.enable_hdr_display = env_bool("RECOMP_HDR_DISPLAY", s_cfg.enable_hdr_display);
    {
        const char *g = getenv("RECOMP_GLYPHS");
        if (g && *g) {
            if (strcmp(g, "auto") == 0) s_cfg.glyph_style = -1;
            else if (strcmp(g, "ps") == 0 || strcmp(g, "playstation") == 0) s_cfg.glyph_style = 1;
            else if (strcmp(g, "pc") == 0 || strcmp(g, "kb") == 0 || strcmp(g, "computer") == 0) s_cfg.glyph_style = 2;
            else if (strcmp(g, "xbox") == 0) s_cfg.glyph_style = 0;
        }
    }
    s_cfg.stick_deadzone = env_float("RECOMP_STICK_DEADZONE", s_cfg.stick_deadzone, 0.0f, 0.45f);
    s_cfg.stick_curve = env_float("RECOMP_STICK_CURVE", s_cfg.stick_curve, 0.5f, 3.0f);
    s_cfg.stick_sensitivity = env_float("RECOMP_STICK_SENS", s_cfg.stick_sensitivity, 0.25f, 2.5f);
    s_cfg.mkb_sensitivity = env_float("RECOMP_MKB_SENS", s_cfg.mkb_sensitivity, 0.1f, 5.0f);
    s_cfg.mkb_invert_y = env_bool("RECOMP_MKB_INVERT_Y", s_cfg.mkb_invert_y);

    return &s_cfg;
}

const Nv2aRenderConfig *nv2a_render_config_get(void)
{
    return nv2a_render_config_mut();
}

static int is_persisted_render_key(const char *key)
{
    static const char *const kKeys[] = {
        "widescreen",
        "enableMetalFXSpatial", "enable_metalfx_spatial",
        "enableCAS", "enable_cas",
        "casSharpness", "cas_sharpness",
        "enableProceduralDetail", "enable_procedural_detail",
        "enableHybridRTShadows", "enable_hybrid_rt_shadows",
        "enableHDRDisplay", "enable_hdr_display",
        "glyphStyle", "glyph_style",
        "stickDeadzone", "stick_deadzone",
        "stickCurve", "stick_curve",
        "stickSensitivity", "stick_sensitivity",
        "mkbSensitivity", "mkb_sensitivity",
        "mkbInvertY", "mkb_invert_y",
        NULL
    };
    for (int i = 0; kKeys[i]; i++) {
        if (strcmp(key, kKeys[i]) == 0)
            return 1;
    }
    return 0;
}

void nv2a_render_config_save(const Nv2aRenderConfig *cfg)
{
    if (!cfg)
        return;

    /* Preserve window_mode / window_w / window_h and any unrelated user keys. */
    char preserved[8192];
    size_t plen = 0;
    FILE *in = fopen("settings.ini", "r");
    if (in) {
        char line[256];
        while (fgets(line, sizeof line, in)) {
            char key[64];
            if (sscanf(line, " %63[A-Za-z0-9_] =", key) == 1 && is_persisted_render_key(key))
                continue;
            size_t len = strlen(line);
            if (plen + len < sizeof preserved - 1) {
                memcpy(preserved + plen, line, len);
                plen += len;
            }
        }
        fclose(in);
    }
    preserved[plen] = '\0';

    const char *glyph_str = (cfg->glyph_style < 0) ? "auto" :
                            (cfg->glyph_style == 1) ? "ps" :
                            (cfg->glyph_style == 2) ? "pc" : "xbox";

    FILE *out = fopen("settings.ini.tmp", "w");
    if (!out)
        return;
    if (plen) {
        fwrite(preserved, 1, plen, out);
        if (preserved[plen - 1] != '\n')
            fputc('\n', out);
    }
    fprintf(out,
            "widescreen = %d\n"
            "enableMetalFXSpatial = %d\n"
            "enableCAS = %d\n"
            "casSharpness = %.2f\n"
            "enableProceduralDetail = %d\n"
            "enableHybridRTShadows = %d\n"
            "enableHDRDisplay = %d\n"
            "glyphStyle = %s\n"
            "stickDeadzone = %.2f\n"
            "stickCurve = %.2f\n"
            "stickSensitivity = %.2f\n"
            "mkbSensitivity = %.2f\n"
            "mkbInvertY = %d\n",
            cfg->widescreen ? 1 : 0,
            cfg->enable_metalfx_spatial ? 1 : 0,
            cfg->enable_cas ? 1 : 0,
            cfg->cas_sharpness,
            cfg->enable_procedural_detail ? 1 : 0,
            cfg->enable_hybrid_rt_shadows ? 1 : 0,
            cfg->enable_hdr_display ? 1 : 0,
            glyph_str,
            cfg->stick_deadzone,
            cfg->stick_curve,
            cfg->stick_sensitivity,
            cfg->mkb_sensitivity,
            cfg->mkb_invert_y ? 1 : 0);
    if (fclose(out) == 0)
        rename("settings.ini.tmp", "settings.ini");
    else
        remove("settings.ini.tmp");
}

void nv2a_render_config_log(const Nv2aRenderConfig *cfg)
{
    uint32_t iw = 0, ih = 0, ow = 0, oh = 0;
    char aspect_text[16] = "4:3";
    float ws_aspect = nv2a_render_config_ws_aspect();

    if (ws_aspect > 0.0f)
        snprintf(aspect_text, sizeof aspect_text, "%.3g:1", (double)ws_aspect);
    else if (cfg->widescreen)
        snprintf(aspect_text, sizeof aspect_text, "16:9");
    nv2a_render_config_target_size(cfg, 640, 480, &iw, &ih);
    nv2a_render_config_output_4k_size(cfg, &ow, &oh);
    fprintf(stderr,
            "[NV2A CFG] backend=%s aspect=%s internal=%ux%u (scale=%dx) output=%ux%u "
            "msaa=%dx aniso=%dx lod_bias=%.2f hdr=%d metalfx=%d cas=%d(%.2f) "
            "detail=%d(%.3f) rt=%d(%.2f) drawables=%d shadow_bias=(%.1f,%.1f)\n",
            cfg->use_metal ? "metal" : "gl",
            aspect_text,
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
    float ws_aspect = nv2a_render_config_ws_aspect();

    /* A widescreen code mod names its display aspect.  The guest still emits
     * 640x480, but 3x 640x480 -> 1920x1200 at 1.6 gives square pixels at the
     * 2.5x vertical scale, exactly undoing the anamorphic projection. */
    if (ws_aspect > 0.0f && scale > 1u && guest_w * 3u == guest_h * 4u) {
        h = (uint32_t)((double)w / (double)ws_aspect + 0.5);
        if (h < guest_h)
            h = guest_h;
    } else if (cfg && cfg->widescreen && scale > 1u &&
        guest_w * 3u == guest_h * 4u) {
        /* For 16:9 Hor+ widescreen with 640x480 anamorphic Xbox output, map
         * 3x 640x480 -> 1920x1080 (exact 16:9 square pixels, width <= 2048px cap)
         * and scale proportional auxiliary surfaces (e.g. 320x240 bloom -> 960x540). */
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
    float ws_aspect = nv2a_render_config_ws_aspect();

    if (ws_aspect > 0.0f) {
        *out_w = 3840u;
        *out_h = (uint32_t)(3840.0 / (double)ws_aspect + 0.5);
        if (*out_h < 1u)
            *out_h = 1u;
    } else if (cfg && cfg->widescreen) {
        *out_w = 3840u;
        *out_h = 2160u;
    } else {
        *out_w = 2880u;
        *out_h = 2160u;
    }
}
