#pragma once

/* A saved depth image belongs to one particular depth target and texture. */
struct Nv2aRtDepthSnapshotGuard {
    bool saved = false;
    const void *source = nullptr;
    id<MTLTexture> texture = nil;
};

static inline void nv2a_rt_depth_snapshot_reset(Nv2aRtDepthSnapshotGuard *guard)
{
    guard->saved = false;
    guard->source = nullptr;
    guard->texture = nil;
}

static inline void nv2a_rt_depth_snapshot_save(Nv2aRtDepthSnapshotGuard *guard,
                                                const void *source, id<MTLTexture> texture)
{
    guard->saved = true;
    guard->source = source;
    guard->texture = texture;
}

static inline void nv2a_rt_depth_snapshot_invalidate(Nv2aRtDepthSnapshotGuard *guard,
                                                      const void *source)
{
    if (guard->saved && guard->source == source)
        nv2a_rt_depth_snapshot_reset(guard);
}

static inline bool nv2a_rt_depth_snapshot_matches(const Nv2aRtDepthSnapshotGuard *guard,
                                                   const void *source, id<MTLTexture> texture)
{
    return guard->saved && guard->source == source && guard->texture == texture;
}

/* Copy the resolved, single-sample depth attachment before a later pass uses
 * it. The caller must end the render encoder first and retain both textures
 * until the command buffer has completed. */
static inline bool nv2a_metal_copy_resolved_depth(id<MTLCommandBuffer> cmd,
                                                   id<MTLTexture> source,
                                                   id<MTLTexture> destination)
{
    if (!cmd || !source || !destination || source == destination ||
        source.textureType != MTLTextureType2D || destination.textureType != MTLTextureType2D ||
        source.sampleCount != 1 || destination.sampleCount != 1 ||
        source.pixelFormat != destination.pixelFormat ||
        source.width != destination.width || source.height != destination.height)
        return false;
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    if (!blit)
        return false;
    [blit copyFromTexture:source sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(source.width, source.height, 1) toTexture:destination
         destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
    return true;
}
