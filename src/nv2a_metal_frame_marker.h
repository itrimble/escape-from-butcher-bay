#ifndef NV2A_METAL_FRAME_MARKER_H
#define NV2A_METAL_FRAME_MARKER_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The 8-byte GPU marker below stays on the color snapshot's command buffer.
 * It names the producer frame. It does not name the level.
 *
 * Scene identity is a separate 72-byte host record, sampled from guest memory
 * on the guest thread and copied by the presenter when it writes a snapshot.
 * Layout, little-endian:
 *   0  magic "SCID"
 *   4  version u8 = 1
 *   5  ready u8
 *   6  valid u8
 *   7  reserved u8 = 0
 *   8  load_refcount u32
 *  12  request_id u32
 *  16  post_ready_frames u32
 *  20  guest_frame u64
 *  28  level[40], NUL-terminated
 *  68  pad to 72
 * A name that does not fit in the field is not truncated into a false match:
 * the record is written invalid, with an empty level. */

#define EFBB_SCENE_STAMP_BYTES 72u
#define EFBB_SCENE_STAMP_VERSION 1u
#define EFBB_SCENE_STAMP_NAME_CAP 40u

typedef struct EfbbSceneStampFields {
    uint8_t  ready;
    uint8_t  valid;
    uint32_t load_refcount;
    uint32_t request_id;
    uint32_t post_ready_frames;
    uint64_t guest_frame;
    char     level[EFBB_SCENE_STAMP_NAME_CAP];
} EfbbSceneStampFields;

static inline void efbb_scene_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline void efbb_scene_put_u64(uint8_t *p, uint64_t v)
{
    efbb_scene_put_u32(p, (uint32_t)v);
    efbb_scene_put_u32(p + 4, (uint32_t)(v >> 32));
}

static inline uint32_t efbb_scene_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t efbb_scene_get_u64(const uint8_t *p)
{
    return (uint64_t)efbb_scene_get_u32(p) |
           ((uint64_t)efbb_scene_get_u32(p + 4) << 32);
}

/* 1 when `level` fits in the 40-byte field, including the NUL. */
static inline int efbb_scene_name_fits(const char *level, size_t *out_n)
{
    size_t n = 0;

    if (out_n)
        *out_n = 0;
    if (!level)
        return 1;
    while (n < EFBB_SCENE_STAMP_NAME_CAP && level[n] != '\0')
        n++;
    if (n == EFBB_SCENE_STAMP_NAME_CAP)
        return 0;
    if (out_n)
        *out_n = n;
    return 1;
}

/* Encode `in` into 72 bytes. Returns 0 only when `out` is missing.
 * A name that does not fit is stored as an invalid record with an empty level. */
static inline int efbb_scene_stamp_encode(uint8_t *out, const EfbbSceneStampFields *in)
{
    size_t n = 0;
    int fits = 1;

    if (!out)
        return 0;
    memset(out, 0, EFBB_SCENE_STAMP_BYTES);
    out[0] = 'S';
    out[1] = 'C';
    out[2] = 'I';
    out[3] = 'D';
    out[4] = EFBB_SCENE_STAMP_VERSION;
    if (!in)
        return 1;
    fits = efbb_scene_name_fits(in->level, &n);
    if (fits) {
        out[5] = in->ready ? 1 : 0;
        out[6] = in->valid ? 1 : 0;
        if (n)
            memcpy(out + 28, in->level, n);
        efbb_scene_put_u32(out + 16, in->post_ready_frames);
    }
    efbb_scene_put_u32(out + 8, in->load_refcount);
    efbb_scene_put_u32(out + 12, in->request_id);
    efbb_scene_put_u64(out + 20, in->guest_frame);
    return 1;
}

/* Decode a 72-byte record. Returns 0 when the magic, version, or level
 * terminator is wrong. A 0 return is not a level; callers fail closed. */
static inline int efbb_scene_stamp_decode(const uint8_t *in, size_t len,
                                          EfbbSceneStampFields *out)
{
    size_t n;

    if (!in || !out || len < EFBB_SCENE_STAMP_BYTES)
        return 0;
    if (in[0] != 'S' || in[1] != 'C' || in[2] != 'I' || in[3] != 'D')
        return 0;
    if (in[4] != EFBB_SCENE_STAMP_VERSION)
        return 0;
    memset(out, 0, sizeof *out);
    for (n = 0; n < EFBB_SCENE_STAMP_NAME_CAP; n++) {
        if (in[28 + n] == 0)
            break;
    }
    if (n == EFBB_SCENE_STAMP_NAME_CAP)
        return 0;
    out->ready = in[5] ? 1 : 0;
    out->valid = in[6] ? 1 : 0;
    out->load_refcount = efbb_scene_get_u32(in + 8);
    out->request_id = efbb_scene_get_u32(in + 12);
    out->post_ready_frames = efbb_scene_get_u32(in + 16);
    out->guest_frame = efbb_scene_get_u64(in + 20);
    if (n)
        memcpy(out->level, in + 28, n);
    out->level[n] = '\0';
    return 1;
}

#ifdef __OBJC__
#import <Metal/Metal.h>

/* Encode on the same GPU command buffer that writes a color snapshot.
 * A later GPU copy can identify that snapshot's producer. The marker does
 * not prove that independently selected color and depth describe the same scene. */
static inline int nv2a_metal_encode_frame_marker(id<MTLCommandBuffer> cmd,
                                                 id<MTLBuffer> marker, uint32_t frame)
{
    if (!cmd || !marker || marker.length < 8 || !frame) return 0;
    id<MTLBlitCommandEncoder> enc = [cmd blitCommandEncoder];
    if (!enc) return 0;
    const uint8_t bytes[8] = {82, 84, 53, 1, (uint8_t)frame, (uint8_t)(frame >> 8),
                              (uint8_t)(frame >> 16), (uint8_t)(frame >> 24)};
    for (unsigned i = 0; i < 8; i++)
        [enc fillBuffer:marker range:NSMakeRange(i, 1) value:bytes[i]];
    [enc endEncoding];
    return 1;
}
#endif

#endif
