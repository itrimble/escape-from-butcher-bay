#ifndef NV2A_METAL_SEED_H
#define NV2A_METAL_SEED_H

#import <Metal/Metal.h>

/* Each queued draw needs an immutable snapshot. Reusing one shared texture
 * lets later CPU uploads change data before earlier GPU draws consume it. */
static inline id<MTLTexture> nv2a_metal_seed_texture(id<MTLDevice> device,
                                                     MTLPixelFormat format,
                                                     NSUInteger width, NSUInteger height,
                                                     const void *pixels, NSUInteger row_bytes)
{
    if (!device || !pixels || !width || !height) return nil;
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:width
                                                                                   height:height
                                                                                mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModeShared;
    id<MTLTexture> texture = [device newTextureWithDescriptor:desc];
    if (texture)
        [texture replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0
                     withBytes:pixels bytesPerRow:row_bytes];
    return texture;
}

#endif
