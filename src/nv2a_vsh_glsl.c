/*
 * NV2A Kelvin vertex program -> GLSL translator.
 *
 * Matches xboxrecomp/src/kernel/nv2a_vsh_interp.c instruction-for-instruction:
 *  - Paired MAC + ILU read all operands BEFORE either writes any temp, a0, or
 *    output register (guaranteeing concurrency including R12/oPos).
 *  - Paired ILU always targets R1; standalone ILU targets temp_dest.
 *  - ARL uses int(floor(a.x + 0.001)); RCC clamps to [5.42101e-20, 1.884467e19];
 *    EXP writes (exp2(floor(x)), x - floor(x), exp2(x), 1.0); LOG/LIT match
 *    vsh_run_decoded including safe pow(0, 0) = 1.0.
 *  - Screen-space oPos is converted to clip space via (ndc * w, w) with
 *    gl_ClipDistance[0] (near z) and gl_ClipDistance[1] (w >= 1e-3), pairing
 *    with GL_DEPTH_CLAMP so extruded shadow volumes clamp cleanly to far Z.
 */
#include "nv2a_vsh_glsl.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *text;
    size_t used;
    size_t cap;
    int oom;
} VshBuf;

static void buf_emit(VshBuf *b, const char *fmt, ...)
{
    va_list ap;
    if (b->oom)
        return;
    for (;;) {
        va_start(ap, fmt);
        int n = vsnprintf(b->text ? b->text + b->used : NULL,
                          b->cap > b->used ? b->cap - b->used : 0, fmt, ap);
        va_end(ap);
        if (n < 0) {
            b->oom = 1;
            return;
        }
        if (b->text && b->used + (size_t)n < b->cap) {
            b->used += (size_t)n;
            return;
        }
        size_t grow = b->cap ? b->cap * 2 : 16384;
        while (grow <= b->used + (size_t)n)
            grow *= 2;
        char *next = (char *)realloc(b->text, grow);
        if (!next) {
            b->oom = 1;
            return;
        }
        b->text = next;
        b->cap = grow;
    }
}

static uint32_t vsh_field(const uint32_t *ins, int dw, int lo, int width)
{
    return (ins[dw] >> lo) & ((1u << width) - 1u);
}

static uint8_t vsh_reads(uint32_t mac, uint32_t ilu)
{
    uint8_t r = 0;
    if (mac)
        r |= 1;
    if (mac == 2 || (mac >= 4 && mac <= 12))
        r |= 2;
    if (mac == 3 || mac == 4 || ilu)
        r |= 4;
    return r;
}

static void emit_mask_suffix(VshBuf *b, uint32_t mask)
{
    buf_emit(b, ".");
    if (mask & 8) buf_emit(b, "x");
    if (mask & 4) buf_emit(b, "y");
    if (mask & 2) buf_emit(b, "z");
    if (mask & 1) buf_emit(b, "w");
}

static void emit_src_expr(VshBuf *b, const uint32_t *ins, int which)
{
    static const char swch[] = "xyzw";
    uint32_t neg, swz, mux, reg;

    if (which == 0) {
        neg = vsh_field(ins, 1, 8, 1);
        swz = vsh_field(ins, 1, 0, 8);
        mux = vsh_field(ins, 2, 26, 2);
        reg = vsh_field(ins, 2, 28, 4);
    } else if (which == 1) {
        neg = vsh_field(ins, 2, 25, 1);
        swz = vsh_field(ins, 2, 17, 8);
        mux = vsh_field(ins, 2, 11, 2);
        reg = vsh_field(ins, 2, 13, 4);
    } else {
        neg = vsh_field(ins, 2, 10, 1);
        swz = vsh_field(ins, 2, 2, 8);
        mux = vsh_field(ins, 3, 28, 2);
        reg = (vsh_field(ins, 2, 0, 2) << 2) | vsh_field(ins, 3, 30, 2);
    }

    if (neg)
        buf_emit(b, "(-");

    if (mux == 1) {
        uint32_t r = (reg <= 12) ? reg : 0;
        buf_emit(b, "R%u", r);
    } else if (mux == 2) {
        uint32_t in_idx = vsh_field(ins, 1, 9, 4);
        buf_emit(b, "v%u", in_idx);
    } else {
        uint32_t ci = vsh_field(ins, 1, 13, 8);
        uint32_t rel = vsh_field(ins, 3, 1, 1);
        if (rel)
            buf_emit(b, "read_c(%u + a0)", ci);
        else
            buf_emit(b, "c[%u]", ci < NV2A_VSH_CONSTANTS ? ci : 0u);
    }

    if (swz != 0x1Bu) {
        buf_emit(b, ".%c%c%c%c",
                 swch[(swz >> 6) & 3], swch[(swz >> 4) & 3],
                 swch[(swz >> 2) & 3], swch[swz & 3]);
    }
    if (neg)
        buf_emit(b, ")");
}

static void emit_out_assign(VshBuf *b, uint32_t oaddr, uint32_t mask, const char *src)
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
        buf_emit(b, "    %s = %s;\n", dst, src);
    } else {
        buf_emit(b, "    %s", dst);
        emit_mask_suffix(b, mask);
        buf_emit(b, " = %s", src);
        emit_mask_suffix(b, mask);
        buf_emit(b, ";\n");
    }
}

char *nv2a_vsh_emit_glsl(const Nv2aVshProgramInfo *prog, uint16_t packed11_mask,
                         const Nv2aVshGlslOpts *opts)
{
    VshBuf b = {0};
    int vulkan = opts && opts->vulkan;
    int z01 = opts && opts->zero_to_one;
    int tf = opts && opts->tf_verify;

    if (!prog || !prog->count || prog->writes_const)
        return NULL;

    if (vulkan) {
        buf_emit(&b, "#version 450\n");
        buf_emit(&b, "layout(std140, binding = 0) uniform VshConstants {\n"
                     "  vec4 c[192];\n"
                     "};\n");
    } else {
        buf_emit(&b, "#version 410 core\n"
                     "#define highp\n#define mediump\n#define lowp\n");
        buf_emit(&b, "layout(std140) uniform VshConstants {\n"
                     "  vec4 c[192];\n"
                     "};\n");
    }

    for (unsigned a = 0; a < 16; a++) {
        if (!(prog->input_mask & (1u << a)))
            continue;
        if (packed11_mask & (1u << a))
            buf_emit(&b, "layout(location = %u) in uint in_raw_%u;\n", a, a);
        else
            buf_emit(&b, "layout(location = %u) in vec4 in_attr_%u;\n", a, a);
    }

    if (tf) {
        buf_emit(&b,
                 "out vec4 tf_pos;\n"
                 "out vec4 tf_d0;\n"
                 "out vec4 tf_d1;\n"
                 "out vec4 tf_fog;\n"
                 "out vec4 tf_t0;\n"
                 "out vec4 tf_t1;\n"
                 "out vec4 tf_t2;\n"
                 "out vec4 tf_t3;\n");
    } else {
        buf_emit(&b,
                 "uniform vec2 surface_size;\n"
                 "uniform vec2 vsh_aa_scale;\n"
                 "uniform float vsh_clip_z_offset;\n"
                 "uniform int vsh_clip_near_z;\n"
                 "uniform int vsh_fog_enable;\n"
                 "uniform int vsh_fog_mode;\n"
                 "uniform vec2 vsh_fog_param;\n"
                 "uniform vec2 vsh_tex_scale[4];\n"
                 "uniform int vsh_cube_stage2;\n"
                 "invariant gl_Position;\n"
                 "out float gl_ClipDistance[2];\n"
                 "flat out vec4 pixel;\n"
                 "out highp float depth;\n"
                 "out highp vec4 diffuse_rgba;\n"
                 "out highp vec4 uvq;\n"
                 "out highp vec3 uvq1;\n"
                 "out highp vec3 uvq2;\n"
                 "out highp vec3 uvq3;\n"
                 "out highp vec4 d1_rgba;\n"
                 "out highp float fog_f;\n"
                 "out highp vec4 stq0, stq1, stq2, stq3;\n");
    }

    /* Helper functions matching nv2a_vsh_interp.c */
    buf_emit(&b,
             "vec4 read_c(int idx) {\n"
             "  return (idx >= 0 && idx < 192) ? c[idx] : c[0];\n"
             "}\n"
             "vec4 unpack_11_11_10(uint v) {\n"
             "  return vec4(\n"
             "    float(bitfieldExtract(int(v), 0, 11)) * (1.0 / 1023.0),\n"
             "    float(bitfieldExtract(int(v), 11, 11)) * (1.0 / 1023.0),\n"
             "    float(bitfieldExtract(int(v), 22, 10)) * (1.0 / 511.0),\n"
             "    1.0);\n"
             "}\n"
             "vec4 vsh_rcp(float x) {\n"
             "  if (x == 0.0) return vec4(uintBitsToFloat(0x7F800000u));\n"
             "  return vec4(1.0 / x);\n"
             "}\n"
             "vec4 vsh_rcc(float x) {\n"
             "  if (x == 0.0) {\n"
             "    bool neg = (floatBitsToUint(x) & 0x80000000u) != 0u;\n"
             "    return vec4(neg ? -1.884467e19 : 1.884467e19);\n"
             "  }\n"
             "  float f = 1.0 / x;\n"
             "  float af = abs(f);\n"
             "  if (af < 5.42101e-20) f = (f < 0.0) ? -5.42101e-20 : 5.42101e-20;\n"
             "  if (af > 1.884467e19) f = (f < 0.0) ? -1.884467e19 : 1.884467e19;\n"
             "  return vec4(f);\n"
             "}\n"
             "vec4 vsh_rsq(float x) {\n"
             "  float ax = abs(x);\n"
             "  if (ax == 0.0) return vec4(uintBitsToFloat(0x7F800000u));\n"
             "  return vec4(inversesqrt(ax));\n"
             "}\n"
             "vec4 vsh_exp(float x) {\n"
             "  float fl = floor(x);\n"
             "  return vec4(exp2(fl), x - fl, exp2(x), 1.0);\n"
             "}\n"
             "vec4 vsh_log(float x) {\n"
             "  float ax = abs(x);\n"
             "  if (ax == 0.0) {\n"
             "    float ninf = -uintBitsToFloat(0x7F800000u);\n"
             "    return vec4(ninf, 1.0, ninf, 1.0);\n"
             "  }\n"
             "  float l = log2(ax);\n"
             "  float e = floor(l);\n"
             "  return vec4(e, ax / exp2(e), l, 1.0);\n"
             "}\n"
             "vec4 vsh_lit(vec4 v) {\n"
             "  float nl = max(v.x, 0.0);\n"
             "  float nh = max(v.y, 0.0);\n"
             "  float p = clamp(v.w, -127.9961, 127.9961);\n"
             "  float sp = 0.0;\n"
             "  if (v.x > 0.0) {\n"
             "    if (nh == 0.0) sp = (p == 0.0) ? 1.0 : 0.0;\n"
             "    else sp = pow(nh, p);\n"
             "  }\n"
             "  return vec4(1.0, nl, sp, 1.0);\n"
             "}\n");

    if (!tf) {
        buf_emit(&b,
                 "float vsh_eval_fog(float d) {\n"
                 "  if (vsh_fog_enable == 0) return 1.0;\n"
                 "  float px = vsh_fog_param.x, py = vsh_fog_param.y;\n"
                 "  float f;\n"
                 "  if (vsh_fog_mode == 0x800 || vsh_fog_mode == 0x802)\n"
                 "    f = px + exp2(d * py * 16.0) - 1.5;\n"
                 "  else if (vsh_fog_mode == 0x801 || vsh_fog_mode == 0x803)\n"
                 "    f = px + exp2(-d * d * py * py * 32.0) - 1.5;\n"
                 "  else\n"
                 "    f = px + d * py - 1.0;\n"
                 "  if (vsh_fog_mode == 0x802 || vsh_fog_mode == 0x803 || vsh_fog_mode == 0x804)\n"
                 "    f = abs(f);\n"
                 "  if (isnan(f)) return 1.0;\n"
                 "  return clamp(f, 0.0, 1.0);\n"
                 "}\n");
    }

    buf_emit(&b, "void main() {\n");
    for (unsigned a = 0; a < 16; a++) {
        if (!(prog->input_mask & (1u << a)))
            continue;
        if (packed11_mask & (1u << a))
            buf_emit(&b, "  vec4 v%u = unpack_11_11_10(in_raw_%u);\n", a, a);
        else
            buf_emit(&b, "  vec4 v%u = in_attr_%u;\n", a, a);
    }

    buf_emit(&b,
             "  vec4 R0 = vec4(0.0), R1 = vec4(0.0), R2 = vec4(0.0), R3 = vec4(0.0);\n"
             "  vec4 R4 = vec4(0.0), R5 = vec4(0.0), R6 = vec4(0.0), R7 = vec4(0.0);\n"
             "  vec4 R8 = vec4(0.0), R9 = vec4(0.0), R10 = vec4(0.0), R11 = vec4(0.0);\n"
             "  vec4 R12 = vec4(0.0);\n"
             "  vec4 oD0 = vec4(0.0, 0.0, 0.0, 1.0);\n"
             "  vec4 oD1 = vec4(0.0, 0.0, 0.0, 1.0);\n"
             "  vec4 oFog = vec4(0.0), oPts = vec4(0.0), oB0 = vec4(0.0), oB1 = vec4(0.0);\n"
             "  vec4 oT0 = vec4(0.0, 0.0, 0.0, 1.0);\n"
             "  vec4 oT1 = vec4(0.0, 0.0, 0.0, 1.0);\n"
             "  vec4 oT2 = vec4(0.0, 0.0, 0.0, 1.0);\n"
             "  vec4 oT3 = vec4(0.0, 0.0, 0.0, 1.0);\n"
             "  int a0 = 0;\n");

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

        buf_emit(&b, "  {\n");
        if (reads & 1) {
            buf_emit(&b, "    vec4 _a = ");
            emit_src_expr(&b, ins, 0);
            buf_emit(&b, ";\n");
        }
        if (reads & 2) {
            buf_emit(&b, "    vec4 _b = ");
            emit_src_expr(&b, ins, 1);
            buf_emit(&b, ";\n");
        }
        if (reads & 4) {
            buf_emit(&b, "    vec4 _c = ");
            emit_src_expr(&b, ins, 2);
            buf_emit(&b, ";\n");
        }

        int need_mres = (mac_mask && tdst <= 12) || (omask && to_o && !from_ilu);
        int need_ires = (ilu_mask && it <= 12) || (omask && to_o && from_ilu);

        if (mac == 13) {
            buf_emit(&b, "    a0 = int(floor(_a.x + 0.001));\n");
            if (need_mres)
                buf_emit(&b, "    vec4 _mres = _a;\n");
        } else if (need_mres) {
            buf_emit(&b, "    vec4 _mres = ");
            switch (mac) {
            case 0:  buf_emit(&b, "vec4(0.0)"); break;
            case 1:  buf_emit(&b, "_a"); break;
            case 2:  buf_emit(&b, "(_a * _b)"); break;
            case 3:  buf_emit(&b, "(_a + _c)"); break;
            case 4:  buf_emit(&b, "(_a * _b + _c)"); break;
            case 5:  buf_emit(&b, "vec4(dot(_a.xyz, _b.xyz))"); break;
            case 6:  buf_emit(&b, "vec4(dot(_a.xyz, _b.xyz) + _b.w)"); break;
            case 7:  buf_emit(&b, "vec4(dot(_a, _b))"); break;
            case 8:  buf_emit(&b, "vec4(1.0, _a.y * _b.y, _a.z, _b.w)"); break;
            case 9:  buf_emit(&b, "min(_a, _b)"); break;
            case 10: buf_emit(&b, "max(_a, _b)"); break;
            case 11: buf_emit(&b, "vec4(lessThan(_a, _b))"); break;
            case 12: buf_emit(&b, "vec4(greaterThanEqual(_a, _b))"); break;
            default: buf_emit(&b, "_a"); break;
            }
            buf_emit(&b, ";\n");
        }

        if (need_ires) {
            buf_emit(&b, "    vec4 _ires = ");
            switch (ilu) {
            case 0: buf_emit(&b, "vec4(0.0)"); break;
            case 1: buf_emit(&b, "_c"); break;
            case 2: buf_emit(&b, "vsh_rcp(_c.x)"); break;
            case 3: buf_emit(&b, "vsh_rcc(_c.x)"); break;
            case 4: buf_emit(&b, "vsh_rsq(_c.x)"); break;
            case 5: buf_emit(&b, "vsh_exp(_c.x)"); break;
            case 6: buf_emit(&b, "vsh_log(_c.x)"); break;
            case 7: buf_emit(&b, "vsh_lit(_c)"); break;
            default: buf_emit(&b, "_c"); break;
            }
            buf_emit(&b, ";\n");
        }

        if (mac_mask && tdst <= 12) {
            if (mac_mask == 0xFu)
                buf_emit(&b, "    R%u = _mres;\n", tdst);
            else {
                buf_emit(&b, "    R%u", tdst);
                emit_mask_suffix(&b, mac_mask);
                buf_emit(&b, " = _mres");
                emit_mask_suffix(&b, mac_mask);
                buf_emit(&b, ";\n");
            }
        }
        if (ilu_mask && it <= 12) {
            if (ilu_mask == 0xFu)
                buf_emit(&b, "    R%u = _ires;\n", it);
            else {
                buf_emit(&b, "    R%u", it);
                emit_mask_suffix(&b, ilu_mask);
                buf_emit(&b, " = _ires");
                emit_mask_suffix(&b, ilu_mask);
                buf_emit(&b, ";\n");
            }
        }
        if (omask && to_o) {
            emit_out_assign(&b, oaddr, omask, from_ilu ? "_ires" : "_mres");
        }
        buf_emit(&b, "  }\n");
    }

    if (tf) {
        buf_emit(&b,
                 "  tf_pos = R12;\n"
                 "  tf_d0 = clamp(oD0, 0.0, 1.0);\n"
                 "  tf_d1 = clamp(oD1, 0.0, 1.0);\n"
                 "  tf_fog = oFog;\n"
                 "  tf_t0 = oT0;\n"
                 "  tf_t1 = oT1;\n"
                 "  tf_t2 = oT2;\n"
                 "  tf_t3 = oT3;\n"
                 "  gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
                 "}\n");
    } else {
        buf_emit(&b,
                 "  vec4 _d0 = clamp(oD0, 0.0, 1.0);\n"
                 "  vec4 _d1 = clamp(oD1, 0.0, 1.0);\n"
                 "  float _w = R12.w;\n"
                 "  if (_w == 0.0 && (floatBitsToUint(_w) & 0x80000000u) == 0u)\n"
                 "    _w = 1.0;\n"
                 "  vec2 _sp = R12.xy * vsh_aa_scale;\n"
                 "  float _sz = R12.z;\n"
                 "  bool _bad = any(isnan(R12)) || any(isinf(R12));\n"
                 "  if (_bad) {\n"
                 "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
                 "    gl_ClipDistance[0] = -1.0;\n"
                 "    gl_ClipDistance[1] = -1.0;\n"
                 "  } else {\n"
                 "    vec2 _ndc_xy = 2.0 * _sp / surface_size - 1.0;\n");
        if (z01) {
            buf_emit(&b, "    float _ndc_z = _sz * (1.0 / 16777215.0);\n");
        } else {
            buf_emit(&b, "    float _ndc_z = _sz * (2.0 / 16777215.0) - 1.0;\n");
        }
        buf_emit(&b,
                 "    gl_Position = vec4(_ndc_xy * _w, _ndc_z * _w, _w);\n"
                 "    gl_ClipDistance[0] = (vsh_clip_near_z != 0) ? ((_sz - vsh_clip_z_offset) * _w) : 1.0;\n"
                 "    gl_ClipDistance[1] = _w - 1e-3;\n"
                 "  }\n"
                 "  pixel = floor(_d0.bgra * 255.0 + 0.5) / 255.0;\n"
                 "  depth = _sz;\n"
                 "  diffuse_rgba = _d0;\n"
                 "  d1_rgba = _d1;\n"
                 "  fog_f = vsh_eval_fog(oFog.x);\n"
                 "  uvq = vec4(oT0.xy * vsh_tex_scale[0], oT0.w, 1.0);\n"
                 "  uvq1 = vec3(oT1.xy * vsh_tex_scale[1], oT1.w);\n"
                 "  uvq2 = (vsh_cube_stage2 != 0) ? oT2.xyz : vec3(oT2.xy * vsh_tex_scale[2], oT2.w);\n"
                 "  uvq3 = vec3(oT3.xy * vsh_tex_scale[3], oT3.w);\n"
                 "  stq0 = oT0;\n"
                 "  stq1 = oT1;\n"
                 "  stq2 = oT2;\n"
                 "  stq3 = oT3;\n"
                 "}\n");
    }

    if (b.oom) {
        free(b.text);
        return NULL;
    }
    return b.text;
}
