/* NV2A Kelvin vertex program -> Metal Shading Language (MSL 3.1) translator.
 *
 * Matches the Kelvin ISA semantics of nv2a_vsh_interp.c / nv2a_vsh_glsl.c
 * while targeting Metal's native [0.0, 1.0] NDC depth range, top-down Y-axis
 * viewport coordinates, Programmable Vertex Pulling (PVP), shadow-volume
 * near-plane cap protection, and linear eye-space depth output. */
#include "nv2a_vsh_msl.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char s_common_msl[] =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"\n"
"struct VshAttrDesc {\n"
"    uint offset;\n"
"    uint stride;\n"
"    uint type;\n"
"    uint size;\n"
"    float4 imm;\n"
"};\n"
"\n"
"struct VshUniforms {\n"
"    float4 c[192];\n"
"    float2 surface_size;\n"
"    float2 vsh_aa_scale;\n"
"    float  vsh_clip_z_offset;\n"
"    int    vsh_clip_near_z;\n"
"    int    vsh_fog_enable;\n"
"    int    vsh_fog_mode;\n"
"    float2 vsh_fog_param;\n"
"    int    vsh_cube_stage2;\n"
"    int    vsh_shadow_volume;\n"
"    float2 vsh_tex_scale[4];\n"
"    VshAttrDesc attrs[16];\n"
"    float4 ui_params;\n"
"};\n"
"\n"
"struct FlatVertexIn {\n"
"    float x, y, z, rhw;\n"
"    uint  diffuse;\n"
"    float u, v;\n"
"    float color[4];\n"
"    float inv_w;\n"
"    float uvq1[3];\n"
"    float uvq2[3];\n"
"    float uvq3[3];\n"
"    float d1[4];\n"
"    float fog;\n"
"    float stq[16];\n"
"};\n"
"\n"
"struct VertexOut {\n"
"    float4 pos [[position]];\n"
"    float  clip_dist [[clip_distance]][2];\n"
"    float4 pixel [[flat]];\n"
"    float  depth;\n"
"    float  eye_z;\n"
"    float4 diffuse_rgba;\n"
"    float4 uvq;\n"
"    float3 uvq1;\n"
"    float3 uvq2;\n"
"    float3 uvq3;\n"
"    float4 d1_rgba;\n"
"    float  fog_f;\n"
"    float4 stq0;\n"
"    float4 stq1;\n"
"    float4 stq2;\n"
"    float4 stq3;\n"
"};\n"
"\n"
"struct FragIn {\n"
"    float4 pos [[position]];\n"
"    float4 pixel [[flat]];\n"
"    float  depth;\n"
"    float  eye_z;\n"
"    float4 diffuse_rgba;\n"
"    float4 uvq;\n"
"    float3 uvq1;\n"
"    float3 uvq2;\n"
"    float3 uvq3;\n"
"    float4 d1_rgba;\n"
"    float  fog_f;\n"
"    float4 stq0;\n"
"    float4 stq1;\n"
"    float4 stq2;\n"
"    float4 stq3;\n"
"};\n"
"\n"
"struct FragUniforms {\n"
"    float4 rc_c0[8];\n"
"    float4 rc_c1[8];\n"
"    float4 rc_final_c0;\n"
"    float4 rc_final_c1;\n"
"    float4 rc_fog_color;\n"
"    float2 rc_tex_scale[4];\n"
"    float4 rc_border_color[4];\n"
"    float4 w_depth_params;\n"
"    int    w_depth_cull;\n"
"    int    alpha_func;\n"
"    int    alpha_ref;\n"
"    int    texture_count;\n"
"    float  lod_bias;\n"
"    int    quantize_8bit;\n"
"    int    detail_enable;\n"
"    float  detail_strength;\n"
"    float  detail_scale;\n"
"    float  detail_fade_near;\n"
"    float  detail_fade_far;\n"
"    int    is_scene_lit;\n"
"};\n"
"\n";

const char *nv2a_msl_common_header(void)
{
    return s_common_msl;
}

static const char s_flat_vsh_msl[] =
"vertex VertexOut flat_vsh_main(uint vid [[vertex_id]],\n"
"                               constant VshUniforms &u [[buffer(0)]],\n"
"                               device const FlatVertexIn *verts [[buffer(1)]]) {\n"
"    FlatVertexIn v = verts[vid];\n"
"    VertexOut o;\n"
"    float2 ndc_xy = float2(2.0f * v.x / u.surface_size.x - 1.0f,\n"
"                           1.0f - 2.0f * v.y / u.surface_size.y);\n"
"    ndc_xy.x *= u.ui_params.x;\n"
"    float ndc_z = v.z * (1.0f / 16777215.0f);\n"
"    o.pos = float4(ndc_xy, ndc_z, 1.0f);\n"
"    o.clip_dist[0] = 1.0f;\n"
"    o.clip_dist[1] = 1.0f;\n"
"    /* D3DCOLOR 0xAARRGGBB -> true RGBA */\n"
"    o.pixel = float4(float((v.diffuse >> 16) & 0xFFu) / 255.0f,\n"
"                     float((v.diffuse >>  8) & 0xFFu) / 255.0f,\n"
"                     float((v.diffuse      ) & 0xFFu) / 255.0f,\n"
"                     float((v.diffuse >> 24) & 0xFFu) / 255.0f);\n"
"    o.depth = v.z;\n"
"    o.eye_z = (v.inv_w > 1e-6f) ? (1.0f / v.inv_w) : 1.0f;\n"
"    o.diffuse_rgba = float4(v.color[0], v.color[1], v.color[2], v.color[3]);\n"
"    o.uvq  = float4(v.u, v.v, v.rhw, v.inv_w);\n"
"    o.uvq1 = float3(v.uvq1[0], v.uvq1[1], v.uvq1[2]);\n"
"    o.uvq2 = float3(v.uvq2[0], v.uvq2[1], v.uvq2[2]);\n"
"    o.uvq3 = float3(v.uvq3[0], v.uvq3[1], v.uvq3[2]);\n"
"    o.d1_rgba = float4(v.d1[0], v.d1[1], v.d1[2], v.d1[3]);\n"
"    o.fog_f = v.fog;\n"
"    o.stq0 = float4(v.stq[0],  v.stq[1],  v.stq[2],  v.stq[3]);\n"
"    o.stq1 = float4(v.stq[4],  v.stq[5],  v.stq[6],  v.stq[7]);\n"
"    o.stq2 = float4(v.stq[8],  v.stq[9],  v.stq[10], v.stq[11]);\n"
"    o.stq3 = float4(v.stq[12], v.stq[13], v.stq[14], v.stq[15]);\n"
"    return o;\n"
"}\n";

const char *nv2a_flat_vsh_msl_source(void)
{
    return s_flat_vsh_msl;
}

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

static uint32_t vsh_field(const uint32_t ins[4], unsigned word, unsigned shift, unsigned width)
{
    return (ins[word] >> shift) & ((1u << width) - 1u);
}

static uint8_t vsh_reads(uint32_t mac, uint32_t ilu)
{
    uint8_t r = 0;
    switch (mac) {
    case 1: case 13: r |= 1; break;
    case 2: case 5: case 6: case 7: case 8:
    case 9: case 10: case 11: case 12: r |= 3; break;
    case 3: r |= 5; break;
    case 4: r |= 7; break;
    default: break;
    }
    if (ilu >= 1 && ilu <= 7)
        r |= 4;
    return r;
}

static void emit_swizzle(MslBuf *b, uint32_t swz)
{
    static const char ch[4] = {'x', 'y', 'z', 'w'};
    if (swz == 0x1Bu)
        return;
    mb_emit(b, ".%c%c%c%c", ch[(swz >> 6) & 3], ch[(swz >> 4) & 3],
            ch[(swz >> 2) & 3], ch[swz & 3]);
}

static void emit_mask_suffix(MslBuf *b, uint32_t mask)
{
    static const char ch[4] = {'x', 'y', 'z', 'w'};
    if (mask == 0xFu)
        return;
    mb_emit(b, ".");
    for (int i = 0; i < 4; i++)
        if (mask & (8u >> i))
            mb_emit(b, "%c", ch[i]);
}

static void emit_src_expr(MslBuf *b, const uint32_t ins[4], unsigned slot)
{
    uint32_t neg, swz, mx, reg;
    if (slot == 0) {
        neg = vsh_field(ins, 1, 8, 1);
        swz = vsh_field(ins, 1, 0, 8);
        mx  = vsh_field(ins, 2, 26, 2);
        reg = vsh_field(ins, 2, 28, 4);
    } else if (slot == 1) {
        neg = vsh_field(ins, 2, 25, 1);
        swz = vsh_field(ins, 2, 17, 8);
        mx  = vsh_field(ins, 2, 11, 2);
        reg = vsh_field(ins, 2, 13, 4);
    } else {
        neg = vsh_field(ins, 2, 10, 1);
        swz = vsh_field(ins, 2, 2, 8);
        mx  = vsh_field(ins, 3, 28, 2);
        reg = (vsh_field(ins, 2, 0, 2) << 2) | vsh_field(ins, 3, 30, 2);
    }
    if (neg)
        mb_emit(b, "(-");
    if (mx == 1) {
        mb_emit(b, "R%u", reg <= 12 ? reg : 0u);
    } else if (mx == 2) {
        mb_emit(b, "v%u", vsh_field(ins, 1, 9, 4));
    } else {
        uint32_t cidx = vsh_field(ins, 1, 13, 8);
        uint32_t rel  = vsh_field(ins, 3, 1, 1);
        if (rel)
            mb_emit(b, "vsh_read_c(u, %u + a0)", cidx);
        else if (cidx < NV2A_VSH_CONSTANTS)
            mb_emit(b, "u.c[%u]", cidx);
        else
            mb_emit(b, "u.c[0]");
    }
    emit_swizzle(b, swz);
    if (neg)
        mb_emit(b, ")");
}

static void emit_out_assign(MslBuf *b, uint32_t oaddr, uint32_t mask, const char *src)
{
    const char *dst = NULL;
    switch (oaddr) {
    case 0:  dst = "R12"; break;
    case 3:  dst = "oD0"; break;
    case 4:  dst = "oD1"; break;
    case 5:  dst = "oFog"; break;
    case 6:  dst = "oPts"; break;
    case 7:  dst = "oB0"; break;
    case 8:  dst = "oB1"; break;
    case 9:  dst = "oT0"; break;
    case 10: dst = "oT1"; break;
    case 11: dst = "oT2"; break;
    case 12: dst = "oT3"; break;
    default: return;
    }
    if (mask == 0xFu) {
        mb_emit(b, "    %s = %s;\n", dst, src);
    } else {
        mb_emit(b, "    %s", dst);
        emit_mask_suffix(b, mask);
        mb_emit(b, " = %s", src);
        emit_mask_suffix(b, mask);
        mb_emit(b, ";\n");
    }
}

char *nv2a_vsh_emit_msl(const Nv2aVshProgramInfo *prog)
{
    MslBuf b = {0};

    if (!prog || !prog->count || prog->writes_const)
        return NULL;

    mb_emit(&b, "%s", s_common_msl);

    /* Kelvin math & Programmable Vertex Pulling helpers. */
    mb_emit(&b,
            "static inline float4 vsh_read_c(constant VshUniforms &u, int idx) {\n"
            "    return (idx >= 0 && idx < 192) ? u.c[idx] : u.c[0];\n"
            "}\n"
            "static inline float4 vsh_pull_attr(device const uint8_t *vbo,\n"
            "                                   VshAttrDesc a, uint vid) {\n"
            "    if (a.size == 0u || a.stride == 0u)\n"
            "        return a.imm;\n"
            "    device const uint8_t *p = vbo + a.offset + vid * a.stride;\n"
            "    switch (a.type) {\n"
            "    case 0u: { /* D3DCOLOR: BGRA bytes -> true RGBA */\n"
            "        return float4(float(p[2]), float(p[1]), float(p[0]), float(p[3])) * (1.0f / 255.0f);\n"
            "    }\n"
            "    case 1u: { /* S16N */\n"
            "        float4 r = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "        for (uint k = 0; k < a.size && k < 4u; k++) {\n"
            "            int16_t sv = int16_t(uint16_t(p[k*2]) | (uint16_t(p[k*2+1]) << 8));\n"
            "            r[k] = max(float(sv) * (1.0f / 32767.0f), -1.0f);\n"
            "        }\n"
            "        return r;\n"
            "    }\n"
            "    case 2u: { /* F32 */\n"
            "        float4 r = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "        for (uint k = 0; k < a.size && k < 4u; k++) {\n"
            "            uint bits = uint(p[k*4]) | (uint(p[k*4+1]) << 8) |\n"
            "                        (uint(p[k*4+2]) << 16) | (uint(p[k*4+3]) << 24);\n"
            "            r[k] = as_type<float>(bits);\n"
            "        }\n"
            "        return r;\n"
            "    }\n"
            "    case 4u: { /* U8N */\n"
            "        float4 r = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "        for (uint k = 0; k < a.size && k < 4u; k++)\n"
            "            r[k] = float(p[k]) * (1.0f / 255.0f);\n"
            "        return r;\n"
            "    }\n"
            "    case 5u: { /* S16 unnormalized */\n"
            "        float4 r = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "        for (uint k = 0; k < a.size && k < 4u; k++) {\n"
            "            int16_t sv = int16_t(uint16_t(p[k*2]) | (uint16_t(p[k*2+1]) << 8));\n"
            "            r[k] = float(sv);\n"
            "        }\n"
            "        return r;\n"
            "    }\n"
            "    case 6u: { /* 11:11:10 signed packed */\n"
            "        uint bits = uint(p[0]) | (uint(p[1]) << 8) | (uint(p[2]) << 16) | (uint(p[3]) << 24);\n"
            "        int x = extract_bits(int(bits), 0, 11);\n"
            "        int y = extract_bits(int(bits), 11, 11);\n"
            "        int z = extract_bits(int(bits), 22, 10);\n"
            "        return float4(float(x) * (1.0f / 1023.0f),\n"
            "                      float(y) * (1.0f / 1023.0f),\n"
            "                      float(z) * (1.0f / 511.0f), 1.0f);\n"
            "    }\n"
            "    default:\n"
            "        return a.imm;\n"
            "    }\n"
            "}\n"
            "static inline float4 vsh_rcp(float x) {\n"
            "    if (x == 0.0f) return float4(as_type<float>(0x7F800000u));\n"
            "    return float4(1.0f / x);\n"
            "}\n"
            "static inline float4 vsh_rcc(float x) {\n"
            "    if (x == 0.0f) {\n"
            "        bool neg = (as_type<uint>(x) & 0x80000000u) != 0u;\n"
            "        return float4(neg ? -1.884467e19f : 1.884467e19f);\n"
            "    }\n"
            "    float f = 1.0f / x;\n"
            "    float af = fabs(f);\n"
            "    if (af < 5.42101e-20f) f = (f < 0.0f) ? -5.42101e-20f : 5.42101e-20f;\n"
            "    if (af > 1.884467e19f) f = (f < 0.0f) ? -1.884467e19f : 1.884467e19f;\n"
            "    return float4(f);\n"
            "}\n"
            "static inline float4 vsh_rsq(float x) {\n"
            "    float ax = fabs(x);\n"
            "    if (ax == 0.0f) return float4(as_type<float>(0x7F800000u));\n"
            "    return float4(rsqrt(ax));\n"
            "}\n"
            "static inline float4 vsh_exp(float x) {\n"
            "    float fl = floor(x);\n"
            "    return float4(exp2(fl), x - fl, exp2(x), 1.0f);\n"
            "}\n"
            "static inline float4 vsh_log(float x) {\n"
            "    float ax = fabs(x);\n"
            "    if (ax == 0.0f) {\n"
            "        float ninf = -as_type<float>(0x7F800000u);\n"
            "        return float4(ninf, 1.0f, ninf, 1.0f);\n"
            "    }\n"
            "    float l = log2(ax);\n"
            "    float e = floor(l);\n"
            "    return float4(e, ax / exp2(e), l, 1.0f);\n"
            "}\n"
            "static inline float4 vsh_lit(float4 v) {\n"
            "    float nl = max(v.x, 0.0f);\n"
            "    float nh = max(v.y, 0.0f);\n"
            "    float p = clamp(v.w, -127.9961f, 127.9961f);\n"
            "    float sp = 0.0f;\n"
            "    if (v.x > 0.0f) {\n"
            "        if (nh == 0.0f) sp = (p == 0.0f) ? 1.0f : 0.0f;\n"
            "        else sp = pow(nh, p);\n"
            "    }\n"
            "    return float4(1.0f, nl, sp, 1.0f);\n"
            "}\n"
            "static inline float vsh_eval_fog(constant VshUniforms &u, float d) {\n"
            "    if (u.vsh_fog_enable == 0) return 1.0f;\n"
            "    float px = u.vsh_fog_param.x, py = u.vsh_fog_param.y;\n"
            "    float f;\n"
            "    if (u.vsh_fog_mode == 0x800 || u.vsh_fog_mode == 0x802)\n"
            "        f = px + exp2(d * py * 16.0f) - 1.5f;\n"
            "    else if (u.vsh_fog_mode == 0x801 || u.vsh_fog_mode == 0x803)\n"
            "        f = px + exp2(-d * d * py * py * 32.0f) - 1.5f;\n"
            "    else\n"
            "        f = px + d * py - 1.0f;\n"
            "    if (u.vsh_fog_mode == 0x802 || u.vsh_fog_mode == 0x803 || u.vsh_fog_mode == 0x804)\n"
            "        f = fabs(f);\n"
            "    if (isnan(f)) return 1.0f;\n"
            "    return clamp(f, 0.0f, 1.0f);\n"
            "}\n\n");

    mb_emit(&b,
            "vertex VertexOut vsh_main(uint vid [[vertex_id]],\n"
            "                          constant VshUniforms &u [[buffer(0)]],\n"
            "                          device const uint8_t *vbo [[buffer(1)]]) {\n");

    for (unsigned a = 0; a < 16; a++) {
        if (prog->input_mask & (1u << a))
            mb_emit(&b, "    float4 v%u = vsh_pull_attr(vbo, u.attrs[%u], vid);\n", a, a);
    }

    mb_emit(&b,
            "    float4 R0 = float4(0.0f), R1 = float4(0.0f), R2 = float4(0.0f), R3 = float4(0.0f);\n"
            "    float4 R4 = float4(0.0f), R5 = float4(0.0f), R6 = float4(0.0f), R7 = float4(0.0f);\n"
            "    float4 R8 = float4(0.0f), R9 = float4(0.0f), R10 = float4(0.0f), R11 = float4(0.0f);\n"
            "    float4 R12 = float4(0.0f);\n"
            "    float4 oD0 = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "    float4 oD1 = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "    float4 oFog = float4(0.0f), oPts = float4(0.0f), oB0 = float4(0.0f), oB1 = float4(0.0f);\n"
            "    float4 oT0 = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "    float4 oT1 = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "    float4 oT2 = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "    float4 oT3 = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "    int a0 = 0;\n");

    for (uint32_t i = 0; i < prog->count; i++) {
        const uint32_t *ins = prog->words[i];
        uint32_t mac = vsh_field(ins, 1, 21, 4);
        uint32_t ilu = vsh_field(ins, 1, 25, 3);
        uint32_t mac_mask = vsh_field(ins, 3, 24, 4);
        uint32_t ilu_mask = vsh_field(ins, 3, 16, 4);
        uint32_t tdst = vsh_field(ins, 3, 20, 4);
        uint32_t omask = vsh_field(ins, 3, 12, 4);
        uint32_t oaddr = vsh_field(ins, 3, 3, 8);
        uint32_t to_o = vsh_field(ins, 3, 11, 1);
        uint32_t from_ilu = vsh_field(ins, 3, 2, 1);
        uint32_t it = mac ? 1u : tdst;
        uint8_t reads = vsh_reads(mac, ilu);

        if (!mac || mac == 13)
            mac_mask = 0;
        if (!ilu)
            ilu_mask = 0;
        if (!mac && !ilu && !omask)
            continue;

        mb_emit(&b, "    {\n");
        if (reads & 1) {
            mb_emit(&b, "    float4 _a = ");
            emit_src_expr(&b, ins, 0);
            mb_emit(&b, ";\n");
        }
        if (reads & 2) {
            mb_emit(&b, "    float4 _b = ");
            emit_src_expr(&b, ins, 1);
            mb_emit(&b, ";\n");
        }
        if (reads & 4) {
            mb_emit(&b, "    float4 _c = ");
            emit_src_expr(&b, ins, 2);
            mb_emit(&b, ";\n");
        }

        int need_mres = (mac_mask && tdst <= 12) || (omask && to_o && !from_ilu);
        int need_ires = (ilu_mask && it <= 12) || (omask && to_o && from_ilu);

        if (mac == 13) {
            mb_emit(&b, "    a0 = int(floor(_a.x + 0.001f));\n");
            if (need_mres)
                mb_emit(&b, "    float4 _mres = _a;\n");
        } else if (need_mres) {
            mb_emit(&b, "    float4 _mres = ");
            switch (mac) {
            case 0:  mb_emit(&b, "float4(0.0f)"); break;
            case 1:  mb_emit(&b, "_a"); break;
            case 2:  mb_emit(&b, "(_a * _b)"); break;
            case 3:  mb_emit(&b, "(_a + _c)"); break;
            case 4:  mb_emit(&b, "(_a * _b + _c)"); break;
            case 5:  mb_emit(&b, "float4(dot(_a.xyz, _b.xyz))"); break;
            case 6:  mb_emit(&b, "float4(dot(_a.xyz, _b.xyz) + _b.w)"); break;
            case 7:  mb_emit(&b, "float4(dot(_a, _b))"); break;
            case 8:  mb_emit(&b, "float4(1.0f, _a.y * _b.y, _a.z, _b.w)"); break;
            case 9:  mb_emit(&b, "min(_a, _b)"); break;
            case 10: mb_emit(&b, "max(_a, _b)"); break;
            case 11: mb_emit(&b, "float4(_a < _b)"); break;
            case 12: mb_emit(&b, "float4(_a >= _b)"); break;
            default: mb_emit(&b, "_a"); break;
            }
            mb_emit(&b, ";\n");
        }

        if (need_ires) {
            mb_emit(&b, "    float4 _ires = ");
            switch (ilu) {
            case 0: mb_emit(&b, "float4(0.0f)"); break;
            case 1: mb_emit(&b, "_c"); break;
            case 2: mb_emit(&b, "vsh_rcp(_c.x)"); break;
            case 3: mb_emit(&b, "vsh_rcc(_c.x)"); break;
            case 4: mb_emit(&b, "vsh_rsq(_c.x)"); break;
            case 5: mb_emit(&b, "vsh_exp(_c.x)"); break;
            case 6: mb_emit(&b, "vsh_log(_c.x)"); break;
            case 7: mb_emit(&b, "vsh_lit(_c)"); break;
            default: mb_emit(&b, "_c"); break;
            }
            mb_emit(&b, ";\n");
        }

        if (mac_mask && tdst <= 12) {
            if (mac_mask == 0xFu)
                mb_emit(&b, "    R%u = _mres;\n", tdst);
            else {
                mb_emit(&b, "    R%u", tdst);
                emit_mask_suffix(&b, mac_mask);
                mb_emit(&b, " = _mres");
                emit_mask_suffix(&b, mac_mask);
                mb_emit(&b, ";\n");
            }
        }
        if (ilu_mask && it <= 12) {
            if (ilu_mask == 0xFu)
                mb_emit(&b, "    R%u = _ires;\n", it);
            else {
                mb_emit(&b, "    R%u", it);
                emit_mask_suffix(&b, ilu_mask);
                mb_emit(&b, " = _ires");
                emit_mask_suffix(&b, ilu_mask);
                mb_emit(&b, ";\n");
            }
        }
        if (omask && to_o)
            emit_out_assign(&b, oaddr, omask, from_ilu ? "_ires" : "_mres");
        mb_emit(&b, "    }\n");
    }

    mb_emit(&b,
            "    VertexOut o;\n"
            "    float4 _d0 = clamp(oD0, 0.0f, 1.0f);\n"
            "    float4 _d1 = clamp(oD1, 0.0f, 1.0f);\n"
            "    float _w = R12.w;\n"
            "    if (_w == 0.0f && (as_type<uint>(_w) & 0x80000000u) == 0u)\n"
            "        _w = 1.0f;\n"
            "    float2 _sp = R12.xy * u.vsh_aa_scale;\n"
            "    float _sz = R12.z;\n"
            "    bool _bad = any(isnan(R12)) || any(isinf(R12));\n"
            "    if (_bad) {\n"
            "        o.pos = float4(0.0f, 0.0f, 0.0f, 1.0f);\n"
            "        o.clip_dist[0] = -1.0f;\n"
            "        o.clip_dist[1] = -1.0f;\n"
            "    } else {\n"
            "        float2 _ndc_xy = float2(2.0f * _sp.x / u.surface_size.x - 1.0f,\n"
            "                                1.0f - 2.0f * _sp.y / u.surface_size.y);\n"
            "        _ndc_xy.x *= u.ui_params.x;\n"
            "        float _ndc_z = _sz * (1.0f / 16777215.0f);\n"
            "        o.pos = float4(_ndc_xy * _w, _ndc_z * _w, _w);\n"
            "        /* On shadow volumes with MTLDepthClipModeClamp, do NOT clip near-Z caps\n"
            "         * open via clip_distance[0]; hardware depth clamp seals the near cap. */\n"
            "        if (u.vsh_shadow_volume != 0) {\n"
            "            o.clip_dist[0] = 1.0f;\n"
            "            o.clip_dist[1] = 1.0f;\n"
            "        } else {\n"
            "            o.clip_dist[0] = (u.vsh_clip_near_z != 0) ? ((_sz - u.vsh_clip_z_offset) * _w) : 1.0f;\n"
            "            o.clip_dist[1] = _w - 1e-3f;\n"
            "        }\n"
            "    }\n"
            "    o.pixel = _d0;\n"
            "    o.depth = _sz;\n"
            "    o.eye_z = fabs(_w);\n"
            "    o.diffuse_rgba = _d0;\n"
            "    o.d1_rgba = _d1;\n"
            "    o.fog_f = vsh_eval_fog(u, oFog.x);\n"
            "    o.uvq  = float4(oT0.xy * u.vsh_tex_scale[0], oT0.w, 1.0f);\n"
            "    o.uvq1 = float3(oT1.xy * u.vsh_tex_scale[1], oT1.w);\n"
            "    o.uvq2 = (u.vsh_cube_stage2 != 0) ? oT2.xyz : float3(oT2.xy * u.vsh_tex_scale[2], oT2.w);\n"
            "    o.uvq3 = float3(oT3.xy * u.vsh_tex_scale[3], oT3.w);\n"
            "    o.stq0 = oT0;\n"
            "    o.stq1 = oT1;\n"
            "    o.stq2 = oT2;\n"
            "    o.stq3 = oT3;\n"
            "    return o;\n"
            "}\n");

    if (b.oom) {
        free(b.text);
        return NULL;
    }
    return b.text;
}
