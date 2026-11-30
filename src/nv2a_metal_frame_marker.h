#ifndef NV2A_METAL_FRAME_MARKER_H
#define NV2A_METAL_FRAME_MARKER_H

#import <Metal/Metal.h>
#include <stdint.h>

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
