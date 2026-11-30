#ifndef NV2A_METAL_PRESENT_COPY_H
#define NV2A_METAL_PRESENT_COPY_H

#import <Metal/Metal.h>

/* Return a unique GPU snapshot for this publication. Its owner and any Metal
 * command buffers using it retain it independently of the producer target. */
static inline id<MTLTexture> nv2a_metal_new_present_copy(id<MTLDevice> device,
                                                          id<MTLCommandBuffer> cmd,
                                                          id<MTLTexture> source)
{
    if (!device || !cmd || !source || !source.width || !source.height ||
        source.textureType != MTLTextureType2D || source.sampleCount != 1)
        return nil;
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:source.pixelFormat
                                                                                   width:source.width height:source.height mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModePrivate;
    id<MTLTexture> copy = [device newTextureWithDescriptor:desc];
    if (!copy) return nil;
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    if (!blit) return nil;
    [blit copyFromTexture:source sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(source.width, source.height, 1)
                toTexture:copy destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
    return copy;
}

#endif
