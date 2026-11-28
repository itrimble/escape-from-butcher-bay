/* NV2A register combiner & texture shader -> Metal Shading Language (MSL 3.1)
 * fragment shader translator.
 *
 * Works in true RGBA throughout (matching Metal's native BGRA8Unorm &
 * RGBA16Float render targets and BC1/BC2/BC3 textures with zero swizzle hacks),
 * supports 16x anisotropic trilinear sampling with negative LOD bias, exact
 * DOT3/cube bump lighting, shader-side CLAMP_TO_BORDER, perspective W-depth
 * output, and optional distance-faded procedural micro-detail. */
#include "nv2a_combiner_msl.h"
#include "nv2a_vsh_msl.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char  *text;
    size_t used, cap;
    int    oom;
} MslBuf;

static void mb_emit(MslBuf *b, const char *fmt, ...)
{
    va_list ap;
    if (b->oom)
        return;
    for (;;) {
        size_t avail = b->cap > b->used ? b->cap - b->used : 0;
        va_start(ap, fmt);
        int n = vsnprintf(b->text ? b->text + b->used : NULL, avail, fmt, ap);
        va_end(ap);
        if (n < 0) {
            b->oom = 1;
            return;
        }
        if ((size_t)n < avail) {
            b->used += (size_t)n;
            return;
        }
        size_t next = b->cap ? b->cap * 2 : 16384;
        while (next <= b->used + (size_t)n)
            next *= 2;
        char *p = (char *)realloc(b->text, next);
        if (!p) {
            b->oom = 1;
            return;
        }
        b->text = p;
        b->cap = next;
    }
}

static const char *const rc_reg_names[16] = {
    "rZ", "rC0", "rC1", "rFOG", "rV0", "rV1", "r6", "r7",
    "rT0", "rT1", "rT2", "rT3", "rR0", "rR1", "rSUM", "rEF",
};

static void rc_map(MslBuf *b, uint32_t byte, const char *x, const char *zero)
{
    switch ((byte >> 5) & 7u) {
    case 0: mb_emit(b, "max(%s, %s)", x, zero); break;
    case 1: mb_emit(b, "(1.0f - clamp(%s, 0.0f, 1.0f))", x); break;
    case 2: mb_emit(b, "(2.0f * max(%s, %s) - 1.0f)", x, zero); break;
    case 3: mb_emit(b, "(-2.0f * max(%s, %s) + 1.0f)", x, zero); break;
    case 4: mb_emit(b, "(max(%s, %s) - 0.5f)", x, zero); break;
    case 5: mb_emit(b, "(-max(%s, %s) + 0.5f)", x, zero); break;
    case 6: mb_emit(b, "(%s)", x); break;
    default: mb_emit(b, "(-(%s))", x); break;
    }
}

static void rc_read_rgb(MslBuf *b, uint32_t byte)
{
    uint32_t reg = byte & 0xFu;
    char x[32];
    if (!reg || (byte & 0x10u)) {
        snprintf(x, sizeof x, "%s.a", reg ? rc_reg_names[reg] : "rZ");
        mb_emit(b, "float3(");
        rc_map(b, byte, x, "0.0f");
        mb_emit(b, ")");
        return;
    }
    snprintf(x, sizeof x, "%s.rgb", rc_reg_names[reg]);
    rc_map(b, byte, x, "float3(0.0f)");
}

static void rc_read_alpha(MslBuf *b, uint32_t byte)
{
    char x[32];
    snprintf(x, sizeof x, "%s.%c", rc_reg_names[byte & 0xFu], (byte & 0x10u) ? 'a' : 'b');
    rc_map(b, byte, x, "0.0f");
}

static void rc_map_out(MslBuf *b, uint32_t mapping, const char *x)
{
    switch (mapping) {
    case 0x08: mb_emit(b, "(%s - 0.5f)", x); break;
    case 0x10: mb_emit(b, "(%s * 2.0f)", x); break;
    case 0x18: mb_emit(b, "((%s - 0.5f) * 2.0f)", x); break;
    case 0x20: mb_emit(b, "(%s * 4.0f)", x); break;
    case 0x30: mb_emit(b, "(%s * 0.5f)", x); break;
    default: mb_emit(b, "(%s)", x); break;
    }
}

char *nv2a_psh_emit_msl(const Nv2aCombinerProgram *cp, int w_depth, int early_z)
{
    MslBuf b = {0};

    mb_emit(&b, "%s", nv2a_msl_common_header());

    /* Helpers: cube_coord matching xemu PR #2016 + DOT3 unpacking + procedural micro-detail. */
    mb_emit(&b,
            "static inline float3 cube_coord(float3 d) {\n"
            "    float3 a = fabs(d); float2 st; float major; float face;\n"
            "    if (a.x >= a.y && a.x >= a.z) {\n"
            "        major = a.x; face = d.x > 0.0f ? 0.0f : 1.0f;\n"
            "        st = float2(d.x > 0.0f ? -d.z : d.z, -d.y);\n"
            "    } else if (a.y >= a.z) {\n"
            "        major = a.y; face = d.y > 0.0f ? 2.0f : 3.0f;\n"
            "        st = float2(d.x, d.y > 0.0f ? d.z : -d.z);\n"
            "    } else {\n"
            "        major = a.z; face = d.z > 0.0f ? 4.0f : 5.0f;\n"
            "        st = float2(d.z > 0.0f ? d.x : -d.x, -d.y);\n"
            "    }\n"
            "    return float3((st / (major == 0.0f ? 1.0f : major) + 1.0f) * 0.5f, face);\n"
            "}\n"
            "static inline float3 _dm0(float4 c) { return c.rgb; }\n"
            "static inline float3 _dm1(float4 c) { return (c.rgb * 255.0f - 128.0f) / 127.0f; }\n"
            "static inline float3 _dm2(float4 c) {\n"
            "    float3 x = c.rgb * 255.0f;\n"
            "    return mix((x + 0.5f) / 127.5f, (x - 255.5f) / 127.5f, step(128.0f, x));\n"
            "}\n"
            "static inline float3 _dm3(float4 c) {\n"
            "    float3 x = c.rgb * 255.0f;\n"
            "    return mix(x / 127.0f, (x - 256.0f) / 127.0f, step(128.0f, x));\n"
            "}\n"
            "static inline float detail_hash(float2 p) {\n"
            "    float3 p3 = fract(float3(p.xyx) * 0.1031f);\n"
            "    p3 += dot(p3, p3.yzx + 33.33f);\n"
            "    return fract((p3.x + p3.y) * p3.z);\n"
            "}\n"
            "static inline float detail_noise(float2 p) {\n"
            "    float2 i = floor(p);\n"
            "    float2 f = fract(p);\n"
            "    float2 u = f * f * (3.0f - 2.0f * f);\n"
            "    float a = detail_hash(i);\n"
            "    float b = detail_hash(i + float2(1.0f, 0.0f));\n"
            "    float c = detail_hash(i + float2(0.0f, 1.0f));\n"
            "    float d = detail_hash(i + float2(1.0f, 1.0f));\n"
            "    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);\n"
            "}\n"
            "static inline float3 apply_procedural_detail(float3 col, float2 uv, float eye_z,\n"
            "                                             constant FragUniforms &u) {\n"
            "    if (u.detail_enable == 0 || u.is_scene_lit == 0) return col;\n"
            "    float lum = dot(col, float3(0.2126f, 0.7152f, 0.0722f));\n"
            "    if (lum < 0.02f) return col;\n"
            "    /* Smooth distance attenuation prevents distant shimmer and shadow washout. */\n"
            "    float dist_fade = 1.0f - smoothstep(u.detail_fade_near, u.detail_fade_far, eye_z);\n"
            "    float lum_mask = smoothstep(0.02f, 0.12f, lum) * (1.0f - smoothstep(0.85f, 1.0f, lum));\n"
            "    float2 p = uv * (64.0f * u.detail_scale);\n"
            "    float n = (detail_noise(p) * 0.65f + detail_noise(p * 2.13f + 7.31f) * 0.35f) - 0.5f;\n"
            "    float mod = 1.0f + n * (2.0f * u.detail_strength) * dist_fade * lum_mask;\n"
            "    return clamp(col * mod, 0.0f, 1.0f);\n"
            "}\n\n");

    if (w_depth) {
        mb_emit(&b,
                "struct FragOut {\n"
                "    float4 color [[color(0)]];\n"
                "    float  depth [[depth(any)]];\n"
                "};\n");
    } else {
        mb_emit(&b,
                "struct FragOut {\n"
                "    float4 color [[color(0)]];\n"
                "};\n");
    }

    if (early_z && !w_depth)
        mb_emit(&b, "[[early_fragment_tests]]\n");

    mb_emit(&b,
            "fragment FragOut psh_main(\n"
            "    FragIn in [[stage_in]],\n"
            "    constant FragUniforms &u [[buffer(0)]],\n"
            "    texture2d<float> tex0 [[texture(0)]],\n"
            "    texture2d<float> tex1 [[texture(1)]],\n"
            "    texture2d<float> tex2 [[texture(2)]],\n"
            "    texture2d<float> tex3 [[texture(3)]],\n"
            "    texture2d_array<float> cube_tex [[texture(4)]],\n"
            "    sampler samp0 [[sampler(0)]],\n"
            "    sampler samp1 [[sampler(1)]],\n"
            "    sampler samp2 [[sampler(2)]],\n"
            "    sampler samp3 [[sampler(3)]],\n"
            "    sampler cube_samp [[sampler(4)]]) {\n"
            "    FragOut out;\n");

    if (w_depth) {
        mb_emit(&b,
                "    float inv_w_slope = max(fabs(dfdx(in.pos.w)), fabs(dfdy(in.pos.w)));\n"
                "    float guest_depth = 3.402823e+38f;\n"
                "    if (in.pos.w > 0.0f) {\n"
                "        float guest_w = 1.0f / in.pos.w;\n"
                "        guest_depth = guest_w + u.w_depth_params.w;\n"
                "        if (u.w_depth_params.z != 0.0f)\n"
                "            guest_depth += u.w_depth_params.z * inv_w_slope * guest_w * guest_w;\n"
                "        if (isnan(guest_depth)) guest_depth = 3.402823e+38f;\n"
                "    }\n"
                "    if (u.w_depth_cull != 0 && (guest_depth < u.w_depth_params.x || guest_depth > u.w_depth_params.y))\n"
                "        discard_fragment();\n"
                "    guest_depth = clamp(guest_depth, u.w_depth_params.x, u.w_depth_params.y);\n"
                "    out.depth = clamp(guest_depth * (1.0f / 16777215.0f), 0.0f, 1.0f);\n");
    }

    if (cp) {
        const Nv2aCombiner *rc = &cp->rc;
        uint32_t n = rc->control & 0xFFu;
        uint32_t flags = rc->control >> 8;
        if (n > 8u)
            n = 8u;

        mb_emit(&b,
                "    float pw = (in.uvq.w != 0.0f) ? in.uvq.w : 1.0f;\n"
                "    float4 tc[4];\n"
                "    tc[0] = in.stq0 / pw; tc[1] = in.stq1 / pw;\n"
                "    tc[2] = in.stq2 / pw; tc[3] = in.stq3 / pw;\n"
                "    float4 rZ = float4(0.0f), r6 = float4(0.0f), r7 = float4(0.0f);\n"
                "    float4 rFOG = float4(u.rc_fog_color.rgb, in.fog_f);\n"
                "    float4 rV0 = in.diffuse_rgba, rV1 = in.d1_rgba;\n"
                "    float4 rC0 = float4(0.0f), rC1 = float4(0.0f);\n"
                "    float4 rT0, rT1, rT2, rT3;\n"
                "    float dot1 = 0.0f, dot2 = 0.0f, dot3 = 0.0f;\n"
                "    float2 detail_uv = float2(0.0f);\n");

        for (unsigned st = 0; st < 4; st++) {
            unsigned mode = cp->stage_mode[st];
            unsigned dmap = (st >= 1) ? ((rc->dot_rgbmapping >> ((st - 1) * 4)) & 3u) : 0u;
            unsigned in_st = (st == 2) ? ((rc->other_stage_input >> 16) & 3u) :
                             (st == 3) ? ((rc->other_stage_input >> 20) & 3u) : 0u;
            if (st > 0 && in_st >= st)
                in_st = 0;

            switch (mode) {
            case 0:
                mb_emit(&b, "    rT%u = float4(0.0f, 0.0f, 0.0f, 1.0f);\n", st);
                break;
            case 1:
            case 2: {
                unsigned bm = (cp->border_mask >> (st * 2u)) & 3u;
                mb_emit(&b,
                        "    {\n"
                        "        float q = (tc[%u].w != 0.0f) ? tc[%u].w : 1.0f;\n"
                        "        float2 _uv = tc[%u].xy / q * u.rc_tex_scale[%u];\n",
                        st, st, st, st);
                if (st == 0)
                    mb_emit(&b, "        detail_uv = _uv;\n");
                mb_emit(&b,
                        "        float4 _tx = tex%u.sample(samp%u, _uv, bias(u.lod_bias));\n",
                        st, st);
                if (bm) {
                    mb_emit(&b,
                            "        bool _oob = %s;\n"
                            "        rT%u = _oob ? u.rc_border_color[%u] : _tx;\n",
                            bm == 3 ? "(_uv.x < 0.0f || _uv.x > 1.0f || _uv.y < 0.0f || _uv.y > 1.0f)"
                            : bm == 1 ? "(_uv.x < 0.0f || _uv.x > 1.0f)"
                                      : "(_uv.y < 0.0f || _uv.y > 1.0f)",
                            st, st);
                } else {
                    mb_emit(&b, "        rT%u = _tx;\n", st);
                }
                mb_emit(&b, "    }\n");
                break;
            }
            case 3:
                mb_emit(&b,
                        "    { float3 _cc = cube_coord(in.stq%u.xyz);\n"
                        "      rT%u = cube_tex.sample(cube_samp, _cc.xy, uint(clamp(_cc.z + 0.5f, 0.0f, 5.0f))); }\n",
                        st, st);
                break;
            case 4:
                mb_emit(&b, "    rT%u = clamp(tc[%u], 0.0f, 1.0f);\n", st, st);
                break;
            case 5:
                for (unsigned j = 0; j < 4; j++) {
                    int ge = (cp->clip_plane_mode >> (st * 4 + j)) & 1;
                    mb_emit(&b, "    if (tc[%u].%c %s 0.0f) discard_fragment();\n",
                            st, "xyzw"[j], ge ? ">=" : "<");
                }
                mb_emit(&b, "    rT%u = float4(0.0f);\n", st);
                break;
            case 9: {
                /* PS_TEXTUREMODES_DOT_ST (DOT_PRODUCT_TEXTURE_2D_NV):
                 * dot2 = dot(tc[st].xyz, _dm(rT[in_st])), then sample 2D
                 * texture at (dot[st-1], dot[st]) * rc_tex_scale[st]. */
                if (st >= 2) {
                    unsigned bm = (cp->border_mask >> (st * 2u)) & 3u;
                    mb_emit(&b,
                            "    {\n"
                            "        dot%u = dot(tc[%u].xyz, _dm%u(rT%u));\n"
                            "        float2 _uv = float2(dot%u, dot%u) * u.rc_tex_scale[%u];\n"
                            "        float4 _tx = tex%u.sample(samp%u, _uv, bias(u.lod_bias));\n",
                            st, st, dmap, in_st, st - 1, st, st, st, st);
                    if (bm) {
                        mb_emit(&b,
                                "        bool _oob = %s;\n"
                                "        rT%u = _oob ? u.rc_border_color[%u] : _tx;\n",
                                bm == 3 ? "(_uv.x < 0.0f || _uv.x > 1.0f || _uv.y < 0.0f || _uv.y > 1.0f)"
                                : bm == 1 ? "(_uv.x < 0.0f || _uv.x > 1.0f)"
                                          : "(_uv.y < 0.0f || _uv.y > 1.0f)",
                                st, st);
                    } else {
                        mb_emit(&b, "        rT%u = _tx;\n", st);
                    }
                    mb_emit(&b, "    }\n");
                } else {
                    mb_emit(&b, "    rT%u = float4(0.0f);\n", st);
                }
                break;
            }
            case 14:
                if (st == 3) {
                    mb_emit(&b,
                            "    dot3 = dot(tc[3].xyz, _dm%u(rT%u));\n"
                            "    { float3 _cc = cube_coord(float3(dot1, dot2, dot3));\n"
                            "      rT3 = cube_tex.sample(cube_samp, _cc.xy, uint(clamp(_cc.z + 0.5f, 0.0f, 5.0f))); }\n",
                            dmap, in_st);
                } else {
                    mb_emit(&b, "    rT%u = float4(0.0f);\n", st);
                }
                break;
            case 17:
                if (st >= 1) {
                    mb_emit(&b,
                            "    dot%u = dot(tc[%u].xyz, _dm%u(rT%u));\n"
                            "    rT%u = float4(0.0f);\n",
                            st, st, dmap, in_st, st);
                } else {
                    mb_emit(&b, "    rT0 = float4(0.0f);\n");
                }
                break;
            case 32:
                mb_emit(&b, "    rT%u = float4(1.0f);\n", st);
                break;
            case 33: {
                unsigned bm = (cp->border_mask >> (st * 2u)) & 3u;
                mb_emit(&b,
                        "    {\n"
                        "        float2 _uv = tc[%u].xy * u.rc_tex_scale[%u];\n",
                        st, st);
                if (st == 0)
                    mb_emit(&b, "        detail_uv = _uv;\n");
                mb_emit(&b,
                        "        float4 _tx = tex%u.sample(samp%u, _uv, bias(u.lod_bias));\n",
                        st, st);
                if (bm) {
                    mb_emit(&b,
                            "        bool _oob = %s;\n"
                            "        rT%u = _oob ? u.rc_border_color[%u] : _tx;\n",
                            bm == 3 ? "(_uv.x < 0.0f || _uv.x > 1.0f || _uv.y < 0.0f || _uv.y > 1.0f)"
                            : bm == 1 ? "(_uv.x < 0.0f || _uv.x > 1.0f)"
                                      : "(_uv.y < 0.0f || _uv.y > 1.0f)",
                            st, st);
                } else {
                    mb_emit(&b, "        rT%u = _tx;\n", st);
                }
                mb_emit(&b, "    }\n");
                break;
            }
            case 34:
                if (st == 3) {
                    mb_emit(&b,
                            "    dot3 = dot(tc[3].xyz, _dm%u(rT%u));\n"
                            "    rT3 = tex3.sample(samp3, cube_coord(float3(dot1, dot2, dot3)).xy);\n",
                            dmap, in_st);
                } else {
                    mb_emit(&b, "    rT%u = float4(0.0f);\n", st);
                }
                break;
            default:
                mb_emit(&b, "    rT%u = float4(0.0f);\n", st);
                break;
            }
        }

        mb_emit(&b,
                "    float4 rR0 = float4(0.0f, 0.0f, 0.0f, %s), rR1 = float4(0.0f);\n"
                "    float4 rSUM = float4(0.0f), rEF = float4(0.0f);\n",
                (rc->stage_program & 0x1Fu) ? "rT0.a" : "1.0f");

        for (uint32_t st = 0; st < n; st++) {
            uint32_t icw = rc->color_icw[st], ocw = rc->color_ocw[st];
            uint32_t aicw = rc->alpha_icw[st], aocw = rc->alpha_ocw[st];
            uint32_t fl = ocw >> 12, afl = aocw >> 12;
            uint32_t ab_dest = (ocw >> 4) & 0xFu, cd_dest = ocw & 0xFu;
            uint32_t sum_dest = (ocw >> 8) & 0xFu;
            uint32_t aab_dest = (aocw >> 4) & 0xFu, acd_dest = aocw & 0xFu;
            uint32_t asum_dest = (aocw >> 8) & 0xFu;
            if (!(ab_dest || cd_dest || sum_dest || aab_dest || acd_dest || asum_dest))
                continue;
            mb_emit(&b, "    {\n    rC0 = u.rc_c0[%u]; rC1 = u.rc_c1[%u];\n",
                    (flags & 0x010u) ? st : 0u, (flags & 0x100u) ? st : 0u);
            mb_emit(&b, "    float3 ab = float3(0.0f), cd = float3(0.0f); float aab = 0.0f, acd = 0.0f;\n");
            int mux = (sum_dest && (fl & 4u)) || (asum_dest && (afl & 4u));
            if (mux)
                mb_emit(&b, "    bool mux_cd = %s;\n",
                        (flags & 1u) ? "rR0.a >= 0.5f" : "(int(rR0.a * 255.0f) & 1) != 0");
            for (unsigned half = 0; half < 2; half++) {
                uint32_t inputs = half ? icw : icw >> 16;
                int dot = half ? (int)(fl & 1u) : (int)(fl & 2u);
                if (!(half ? (cd_dest || sum_dest) : (ab_dest || sum_dest)))
                    continue;
                mb_emit(&b, "    %s = ", half ? "cd" : "ab");
                if (dot) {
                    mb_emit(&b, "float3(dot(");
                    rc_read_rgb(&b, inputs >> 8);
                    mb_emit(&b, ", ");
                    rc_read_rgb(&b, inputs);
                    mb_emit(&b, "));\n");
                } else {
                    rc_read_rgb(&b, inputs >> 8);
                    mb_emit(&b, " * ");
                    rc_read_rgb(&b, inputs);
                    mb_emit(&b, ";\n");
                }
            }
            if (aab_dest || asum_dest) {
                mb_emit(&b, "    aab = ");
                rc_read_alpha(&b, aicw >> 24);
                mb_emit(&b, " * ");
                rc_read_alpha(&b, aicw >> 16);
                mb_emit(&b, ";\n");
            }
            if (acd_dest || asum_dest) {
                mb_emit(&b, "    acd = ");
                rc_read_alpha(&b, aicw >> 8);
                mb_emit(&b, " * ");
                rc_read_alpha(&b, aicw);
                mb_emit(&b, ";\n");
            }
            static const char *const rgb_val[3] = {"ab", "cd", NULL};
            for (unsigned which = 0; which < 3; which++) {
                uint32_t dest = which == 0 ? ab_dest : which == 1 ? cd_dest : sum_dest;
                if (!dest)
                    continue;
                const char *val = rgb_val[which];
                char sum[64];
                if (which == 2) {
                    snprintf(sum, sizeof sum, "%s", (fl & 4u) ? "(mux_cd ? cd : ab)" : "(ab + cd)");
                    val = sum;
                }
                mb_emit(&b, "    %s.rgb = clamp(", rc_reg_names[dest]);
                rc_map_out(&b, fl & 0x38u, val);
                mb_emit(&b, ", -1.0f, 1.0f);\n");
                if ((which == 0 && (fl & 0x80u)) || (which == 1 && (fl & 0x40u)))
                    mb_emit(&b, "    %s.a = %s.b;\n", rc_reg_names[dest], rc_reg_names[dest]);
            }
            static const char *const a_val[3] = {"aab", "acd", NULL};
            for (unsigned which = 0; which < 3; which++) {
                uint32_t dest = which == 0 ? aab_dest : which == 1 ? acd_dest : asum_dest;
                if (!dest)
                    continue;
                const char *val = which == 2 ? ((afl & 4u) ? "(mux_cd ? acd : aab)" : "(aab + acd)")
                                             : a_val[which];
                mb_emit(&b, "    %s.a = clamp(", rc_reg_names[dest]);
                rc_map_out(&b, afl & 0x38u, val);
                mb_emit(&b, ", -1.0f, 1.0f);\n");
            }
            mb_emit(&b, "    rZ = float4(0.0f);\n    }\n");
        }

        mb_emit(&b, "    float4 shaded;\n");
        if (rc->final0 || rc->final1) {
            uint32_t f0 = rc->final0, f1 = rc->final1, fflags = f1 & 0xFFu;
            mb_emit(&b, "    rC0 = u.rc_final_c0; rC1 = u.rc_final_c1;\n");
            mb_emit(&b, "    rSUM = float4(%s + %s, 0.0f);\n",
                    (fflags & 0x40u) ? "(1.0f - rV1.rgb)" : "rV1.rgb",
                    (fflags & 0x20u) ? "(1.0f - rR0.rgb)" : "rR0.rgb");
            if (fflags & 0x80u)
                mb_emit(&b, "    rSUM.rgb = clamp(rSUM.rgb, 0.0f, 1.0f);\n");
            mb_emit(&b, "    { float3 e = ");
            rc_read_rgb(&b, f1 >> 24);
            mb_emit(&b, "; float3 f = ");
            rc_read_rgb(&b, f1 >> 16);
            mb_emit(&b, "; rEF = float4(e * f, 0.0f); }\n");
            mb_emit(&b, "    { float3 a = ");
            rc_read_rgb(&b, f0 >> 24);
            mb_emit(&b, "; float3 b = ");
            rc_read_rgb(&b, f0 >> 16);
            mb_emit(&b, "; float3 c = ");
            rc_read_rgb(&b, f0 >> 8);
            mb_emit(&b, "; float3 d = ");
            rc_read_rgb(&b, f0);
            mb_emit(&b, ";\n      shaded.rgb = d + c * (1.0f - a) + b * a;\n      shaded.a = ");
            rc_read_alpha(&b, f1 >> 8);
            mb_emit(&b, "; }\n");
        } else {
            mb_emit(&b, "    shaded = rR0;\n");
        }
        mb_emit(&b,
                "    shaded = clamp(shaded, 0.0f, 1.0f);\n"
                "    shaded.rgb = apply_procedural_detail(shaded.rgb, detail_uv, in.eye_z, u);\n");
    } else {
        /* Hardcoded fast-path modes (texture_count 0..5), in true RGBA. */
        mb_emit(&b,
                "    float4 shaded = in.pixel;\n"
                "    if (u.texture_count != 0) {\n"
                "        float divisor = (in.uvq.z != 0.0f) ? in.uvq.z : in.uvq.w;\n"
                "        float2 uv0 = in.uvq.xy / divisor;\n"
                "        float4 texel = tex0.sample(samp0, uv0, bias(u.lod_bias));\n"
                "        if (u.texture_count == 2) {\n"
                "            float divisor1 = (in.uvq1.z != 0.0f) ? in.uvq1.z : in.uvq.w;\n"
                "            float blue0 = texel.b;\n"
                "            float blue1 = tex1.sample(samp1, in.uvq1.xy / divisor1, bias(u.lod_bias)).b;\n"
                "            float inv = 1.0f - min(blue0 + blue1, 1.0f);\n"
                "            shaded = float4(inv * inv);\n"
                "        } else if (u.texture_count == 4 || u.texture_count == 5) {\n"
                "            float divisor1 = (in.uvq1.z != 0.0f) ? in.uvq1.z : in.uvq.w;\n"
                "            float2 uv1 = in.uvq1.xy / divisor1;\n"
                "            float3 raw_n = tex1.sample(samp1, uv1, bias(u.lod_bias)).rgb * 2.0f - 1.0f;\n"
                "            float n_len = length(raw_n);\n"
                "            float3 normal = (n_len > 1e-4f) ? (raw_n / n_len) : float3(0.0f);\n"
                "            float3 _cc = cube_coord(in.uvq2);\n"
                "            float3 cube = cube_tex.sample(cube_samp, _cc.xy, uint(clamp(_cc.z + 0.5f, 0.0f, 5.0f))).rgb;\n"
                "            float3 light_vec = cube * 2.0f - 1.0f;\n"
                "            float light = clamp(dot(light_vec, normal), 0.0f, 1.0f);\n"
                "            float3 base_col = clamp(2.0f * max(in.diffuse_rgba.rgb, 0.0f) * texel.rgb, 0.0f, 1.0f);\n"
                "            base_col = apply_procedural_detail(base_col, uv0, in.eye_z, u);\n"
                "            if (u.texture_count == 4) {\n"
                "                float divisor3 = (in.uvq3.z != 0.0f) ? in.uvq3.z : in.uvq.w;\n"
                "                float4 emissive = tex3.sample(samp3, in.uvq3.xy / divisor3);\n"
                "                shaded = float4(clamp(base_col * light * emissive.a + emissive.rgb, 0.0f, 1.0f),\n"
                "                                texel.a * emissive.a);\n"
                "            } else {\n"
                "                shaded = float4(base_col * light, texel.a);\n"
                "            }\n"
                "        } else {\n"
                "            shaded = clamp(texel * max(in.diffuse_rgba, 0.0f), 0.0f, 1.0f);\n"
                "            if (u.texture_count == 3) {\n"
                "                float divisor1 = (in.uvq1.z != 0.0f) ? in.uvq1.z : in.uvq.w;\n"
                "                float divisor2 = (in.uvq2.z != 0.0f) ? in.uvq2.z : in.uvq.w;\n"
                "                shaded *= tex1.sample(samp1, in.uvq1.xy / divisor1, bias(u.lod_bias));\n"
                "                shaded *= tex2.sample(samp2, in.uvq2.xy / divisor2, bias(u.lod_bias));\n"
                "            }\n"
                "        }\n"
                "    }\n");
    }

    mb_emit(&b,
            "    if (u.quantize_8bit != 0)\n"
            "        shaded = floor(shaded * 255.0f + 0.5f) / 255.0f;\n"
            "    int alpha = int(shaded.a * 255.0f + 0.5f);\n"
            "    if (u.alpha_func == 512 ||\n"
            "        (u.alpha_func == 513 && alpha >= u.alpha_ref) ||\n"
            "        (u.alpha_func == 514 && alpha != u.alpha_ref) ||\n"
            "        (u.alpha_func == 515 && alpha > u.alpha_ref) ||\n"
            "        (u.alpha_func == 516 && alpha <= u.alpha_ref) ||\n"
            "        (u.alpha_func == 517 && alpha == u.alpha_ref) ||\n"
            "        (u.alpha_func == 518 && alpha < u.alpha_ref))\n"
            "        discard_fragment();\n"
            "    out.color = shaded;\n"
            "    return out;\n"
            "}\n");

    if (b.oom) {
        free(b.text);
        return NULL;
    }
    return b.text;
}
