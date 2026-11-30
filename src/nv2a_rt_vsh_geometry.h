#ifndef NV2A_RT_VSH_GEOMETRY_H
#define NV2A_RT_VSH_GEOMETRY_H

/* CPU-side equivalents of the Metal vertex puller and the perspective
 * viewport reconstruction, for preparing deformed RT geometry. */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "nv2a_vsh_interp.h"

static inline int nv2a_rt_vsh_pull(const uint8_t *base, size_t length,
                                   size_t offset, uint32_t stride,
                                   uint32_t type, uint32_t size, uint32_t vertex,
                                   const float immediate[4], float out[4])
{
    if (!out || !immediate || size > 4u)
        return 0;
    if (!size || !stride) {
        memcpy(out, immediate, 4u * sizeof(float));
        return 1;
    }
    size_t bytes;
    switch (type) {
    case 0: case 6: bytes = 4u; break;
    case 1: case 5: bytes = 2u * size; break;
    case 2: bytes = 4u * size; break;
    case 4: bytes = size; break;
    default: return 0;
    }
    if (!base || offset > length || bytes > length - offset ||
        (size_t)vertex > (length - offset - bytes) / stride)
        return 0;
    const uint8_t *p = base + offset + (size_t)vertex * stride;
    float value[4] = {0, 0, 0, 1};
    if (type == 0) {
        value[0] = p[2] / 255.0f; value[1] = p[1] / 255.0f;
        value[2] = p[0] / 255.0f; value[3] = p[3] / 255.0f;
    } else if (type == 6) {
        uint32_t bits = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        int32_t x = (int32_t)(bits & 2047u), y = (int32_t)((bits >> 11) & 2047u);
        int32_t z = (int32_t)(bits >> 22);
        if (x & 1024) x -= 2048;
        if (y & 1024) y -= 2048;
        if (z & 512) z -= 1024;
        value[0] = x / 1023.0f; value[1] = y / 1023.0f; value[2] = z / 511.0f;
    } else {
        for (uint32_t k = 0; k < size; k++) {
            if (type == 2) {
                uint32_t bits = (uint32_t)p[k*4] | ((uint32_t)p[k*4+1] << 8) |
                                ((uint32_t)p[k*4+2] << 16) | ((uint32_t)p[k*4+3] << 24);
                memcpy(&value[k], &bits, sizeof bits);
            } else if (type == 4) {
                value[k] = p[k] / 255.0f;
            } else {
                int32_t v = (int32_t)((uint32_t)p[k*2] | ((uint32_t)p[k*2+1] << 8));
                if (v & 32768) v -= 65536;
                value[k] = type == 1 ? fmaxf(v / 32767.0f, -1.0f) : (float)v;
            }
        }
    }
    memcpy(out, value, sizeof value);
    return 1;
}

/* Only valid for the verified perspective/viewport convention: output.w is
 * clip-w multiplied by viewport w-scale; projection scales include viewport. */
static inline int nv2a_rt_vsh_to_view(const float screen[4], float w_scale,
                                      const float scale[2], const float offset[2],
                                      float view[3])
{
    if (!screen || !scale || !offset || !view || !isfinite(w_scale) ||
        fabsf(w_scale) < 1e-12f || !isfinite(scale[0]) || !isfinite(scale[1]) ||
        fabsf(scale[0]) < 1e-12f || fabsf(scale[1]) < 1e-12f ||
        !isfinite(offset[0]) || !isfinite(offset[1]) ||
        !isfinite(screen[0]) || !isfinite(screen[1]) || !isfinite(screen[3]))
        return 0;
    float z = screen[3] / w_scale;
    if (!isfinite(z) || fabsf(z) < 1e-12f)
        return 0;
    float x = ((screen[0] - offset[0]) / scale[0]) * z;
    float y = ((screen[1] - offset[1]) / scale[1]) * z;
    if (!isfinite(x) || !isfinite(y))
        return 0;
    view[0] = x; view[1] = y; view[2] = z;
    return 1;
}

typedef struct {
    const uint8_t *base;
    size_t length, offset;
    uint32_t stride, type, size;
    float immediate[4];
} Nv2aRtVshInput;

/* The one-texture fallback fragment shader uses interpolated oT0.xy scaled
 * by the VSH texture scale, oT0.w as the projective divisor, and clamped
 * oD0.a. Retain the undivided values: division must happen after interpolation.
 * This prepares data for experiments; it does not enable alpha ray tracing. */
typedef struct {
    float s, t, q, diffuse_alpha;
} Nv2aRtAlphaVarying;

static inline int nv2a_rt_vsh_alpha_varyings(const Nv2aRtVshInput attrs[16],
                                              uint16_t input_mask, uint32_t count,
                                              const float tex_scale[2],
                                              Nv2aRtAlphaVarying *out,
                                              int (*run)(const float in[16][4], Nv2aVshOutput *output))
{
    if (!attrs || !count || !tex_scale || !out || !run ||
        !isfinite(tex_scale[0]) || !isfinite(tex_scale[1]))
        return 0;
    for (uint32_t v = 0; v < count; v++) {
        float input[16][4];
        for (unsigned a = 0; a < 16; a++) {
            memcpy(input[a], attrs[a].immediate, sizeof input[a]);
            if ((input_mask & (1u << a)) &&
                !nv2a_rt_vsh_pull(attrs[a].base, attrs[a].length, attrs[a].offset,
                                  attrs[a].stride, attrs[a].type, attrs[a].size, v,
                                  attrs[a].immediate, input[a]))
                return 0;
        }
        Nv2aVshOutput vertex;
        if (!run((const float (*)[4])input, &vertex))
            return 0;
        Nv2aRtAlphaVarying value = {vertex.tex[0][0] * tex_scale[0],
                                    vertex.tex[0][1] * tex_scale[1],
                                    vertex.tex[0][3], vertex.d0[3]};
        if (!isfinite(value.s) || !isfinite(value.t) || !isfinite(value.q) ||
            !isfinite(value.diffuse_alpha))
            return 0;
        out[v] = value;
    }
    return 1;
}

/* Match the raster puller's VshUniformsHost setup for an unbound attribute.
 * A declared attribute with zero stride uses the default, while an absent
 * attribute uses the guest's immediate value. */
static inline void nv2a_rt_vsh_fallback_value(uint32_t size,
                                               const float immediate[4],
                                               float out[4])
{
    if (!size) {
        memcpy(out, immediate, 4u * sizeof(float));
    } else {
        out[0] = 0.0f; out[1] = 0.0f; out[2] = 0.0f; out[3] = 1.0f;
    }
}

/* The affine RT instance transform supplies an implicit position w=1.
 * Float4 vertex positions are usable only when every pulled w agrees. */
static inline int nv2a_rt_vsh_f32_has_unit_w(const Nv2aRtVshInput *attr,
                                            uint32_t count)
{
    if (!attr || attr->type != 2u || attr->size != 4u || !attr->stride || !count)
        return 0;
    for (uint32_t v = 0; v < count; v++) {
        float input[4];
        if (!nv2a_rt_vsh_pull(attr->base, attr->length, attr->offset, attr->stride,
                              attr->type, attr->size, v, attr->immediate, input) ||
            input[3] != 1.0f)
            return 0;
    }
    return 1;
}

/* Decode the validated v0 * c44 + c45 position convention before applying
 * an object-to-view matrix. The implicit input w is 1; a non-unit decoded w
 * cannot be represented by the recorder's affine float3 instance transform. */
static inline int nv2a_rt_vsh_decode_scaled_s16(const Nv2aRtVshInput *attr,
                                                 uint32_t count, const float *constants,
                                                 float *out)
{
    if (!attr || !constants || !out || attr->type != 5u || attr->size != 3u || attr->stride < 6u)
        return 0;
    const float *scale = constants + 44u * 4u;
    const float *offset = constants + 45u * 4u;
    for (unsigned k = 0; k < 4; k++)
        if (!isfinite(scale[k]) || !isfinite(offset[k]))
            return 0;
    float w = scale[3] + offset[3];
    if (!isfinite(w) || fabsf(w - 1.0f) > 1e-6f)
        return 0;
    for (uint32_t v = 0; v < count; v++) {
        float input[4];
        if (!nv2a_rt_vsh_pull(attr->base, attr->length, attr->offset, attr->stride,
                              attr->type, attr->size, v, attr->immediate, input))
            return 0;
        for (unsigned k = 0; k < 3; k++) {
            float value = input[k] * scale[k] + offset[k];
            if (!isfinite(value))
                return 0;
            out[(size_t)v * 3u + k] = value;
        }
    }
    return 1;
}

/* The caller supplies the currently bound interpreter and retains its program
 * and constant state until this finishes. Reject the complete draw if any
 * input or reconstructed position is invalid. */
static inline int nv2a_rt_vsh_deform(const Nv2aRtVshInput attrs[16], uint16_t input_mask,
                                     uint32_t count, const float *constants, float *out,
                                     int (*run)(const float in[16][4], Nv2aVshOutput *output))
{
    if (!attrs || !constants || !out || !run)
        return 0;
    const float *c0 = constants, *c1 = constants + 4;
    const float *c4 = constants + 16, *c5 = constants + 20;
    const float *c190 = constants + 190 * 4, *c191 = constants + 191 * 4;
    float l4 = c4[0]*c4[0] + c4[1]*c4[1] + c4[2]*c4[2];
    float l5 = c5[0]*c5[0] + c5[1]*c5[1] + c5[2]*c5[2];
    if (!isfinite(l4) || !isfinite(l5) || l4 <= 1e-4f || l5 <= 1e-4f)
        return 0;
    float scale[2] = {
        (c0[0]*c4[0] + c0[1]*c4[1] + c0[2]*c4[2]) / l4 * c190[0],
        (c1[0]*c5[0] + c1[1]*c5[1] + c1[2]*c5[2]) / l5 * c190[1]
    };
    const float offset[2] = {c191[0], c191[1]};
    for (uint32_t v = 0; v < count; v++) {
        float input[16][4];
        for (unsigned a = 0; a < 16; a++) {
            memcpy(input[a], attrs[a].immediate, sizeof input[a]);
            if ((input_mask & (1u << a)) &&
                !nv2a_rt_vsh_pull(attrs[a].base, attrs[a].length, attrs[a].offset,
                                  attrs[a].stride, attrs[a].type, attrs[a].size, v,
                                  attrs[a].immediate, input[a]))
                return 0;
        }
        Nv2aVshOutput output;
        if (!run((const float (*)[4])input, &output) ||
            !nv2a_rt_vsh_to_view(output.pos, c190[3], scale, offset, out + (size_t)v * 3u))
            return 0;
    }
    return 1;
}

#endif
