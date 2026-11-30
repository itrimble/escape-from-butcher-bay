#ifndef NV2A_METAL_MASK_OUTPUT_H
#define NV2A_METAL_MASK_OUTPUT_H

#import <Metal/Metal.h>
#include <stdint.h>

/* The published member is new for every frame. A presenter can hold it while
 * the producer reuses its own ring slot; Metal retains textures used by an
 * in-flight command buffer. The other member is producer-only scratch and
 * may be reused after that slot's producer command completes. */
static inline int nv2a_metal_prepare_mask_pair(id<MTLDevice> device, uint32_t width,
                                                uint32_t height, int raw_is_output,
                                                id<MTLTexture> __strong *raw,
                                                id<MTLTexture> __strong *filtered)
{
    if (!device || !width || !height || !raw || !filtered) return 0;
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                   width:width height:height mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    id<MTLTexture> next_raw = *raw;
    id<MTLTexture> next_filtered = *filtered;
    if (raw_is_output || !next_raw || next_raw.width != width || next_raw.height != height)
        next_raw = [device newTextureWithDescriptor:desc];
    if (!raw_is_output || !next_filtered || next_filtered.width != width || next_filtered.height != height)
        next_filtered = [device newTextureWithDescriptor:desc];
    if (!next_raw || !next_filtered) return 0;
    *raw = next_raw;
    *filtered = next_filtered;
    return 1;
}

#endif
