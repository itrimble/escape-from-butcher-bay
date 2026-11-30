#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/nv2a_metal_depth_copy.h"
#include "../src/nv2a_metal_frame_marker.h"
#include "../src/nv2a_metal_mask_output.h"
#include "../src/nv2a_metal_present_copy.h"
#include "../src/nv2a_rt_depth_provenance.h"

static int test_present_copy_lifetime(id<MTLDevice> device)
{
    NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void write_color(texture2d<float, access::write> t [[texture(0)]], constant float &v [[buffer(0)]]) { t.write(float4(v), uint2(0)); }\n"
        "kernel void read_color(texture2d<float, access::read> a [[texture(0)]], texture2d<float, access::read> b [[texture(1)]], device float *o [[buffer(0)]]) { o[0]=a.read(uint2(0)).r; o[1]=b.read(uint2(0)).r; }";
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
    id<MTLComputePipelineState> writer = library ? [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"write_color"] error:&error] : nil;
    id<MTLComputePipelineState> reader = library ? [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"read_color"] error:&error] : nil;
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLBuffer> result = [device newBufferWithLength:2 * sizeof(float) options:MTLResourceStorageModeShared];
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                    width:8 height:8 mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    desc.storageMode = MTLStorageModePrivate;
    id<MTLTexture> target = [device newTextureWithDescriptor:desc];
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    if (!writer || !reader || !queue || !result || !target || !cmd ||
        nv2a_metal_new_present_copy(device, cmd, nil)) return 1;
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    float value = 0.25f;
    [enc setComputePipelineState:writer]; [enc setTexture:target atIndex:0];
    [enc setBytes:&value length:sizeof value atIndex:0];
    [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [enc endEncoding];
    id<MTLTexture> first = nv2a_metal_new_present_copy(device, cmd, target);
    id<MTLTexture> second = nil;
    /* Four publications exceed the former three-slot color ring before the
     * presenter reads the first snapshot. */
    for (unsigned i = 1; i < 4; i++) {
        enc = [cmd computeCommandEncoder]; value = i == 3 ? 0.75f : 0.5f;
        [enc setComputePipelineState:writer]; [enc setTexture:target atIndex:0];
        [enc setBytes:&value length:sizeof value atIndex:0];
        [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [enc endEncoding];
        second = nv2a_metal_new_present_copy(device, cmd, target);
        if (!second) return 1;
    }
    if (!first || !second || first == second) return 1;
    [cmd commit];
    cmd = [queue commandBuffer]; enc = [cmd computeCommandEncoder];
    [enc setComputePipelineState:reader]; [enc setTexture:first atIndex:0];
    [enc setTexture:second atIndex:1]; [enc setBuffer:result offset:0 atIndex:0];
    [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [enc endEncoding]; [cmd commit]; [cmd waitUntilCompleted];
    const float *pixels = (const float *)result.contents;
    return cmd.status != MTLCommandBufferStatusCompleted || fabsf(pixels[0] - 0.25f) > 0.01f ||
           fabsf(pixels[1] - 0.75f) > 0.01f;
}

static int test_mask_output_lifetime(id<MTLDevice> device, int raw_is_output)
{
    NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void write_mask(texture2d<float, access::write> t [[texture(0)]], constant float &v [[buffer(0)]]) { t.write(float4(v), uint2(0)); }\n"
        "kernel void read_mask(texture2d<float, access::read> a [[texture(0)]], texture2d<float, access::read> b [[texture(1)]], device float *o [[buffer(0)]]) { o[0]=a.read(uint2(0)).r; o[1]=b.read(uint2(0)).r; }";
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
    id<MTLComputePipelineState> writer = library ? [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"write_mask"] error:&error] : nil;
    id<MTLComputePipelineState> reader = library ? [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"read_mask"] error:&error] : nil;
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLBuffer> result = [device newBufferWithLength:2 * sizeof(float) options:MTLResourceStorageModeShared];
    id<MTLTexture> raw = nil, filtered = nil;
    if (!writer || !reader || !queue || !result ||
        !nv2a_metal_prepare_mask_pair(device, 8, 8, raw_is_output, &raw, &filtered)) return 1;
    id<MTLTexture> first = raw_is_output ? raw : filtered;
    id<MTLTexture> scratch = raw_is_output ? filtered : raw;
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    float value = 0.25f;
    [enc setComputePipelineState:writer]; [enc setTexture:first atIndex:0];
    [enc setBytes:&value length:sizeof value atIndex:0];
    [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [enc endEncoding]; [cmd commit];

    id<MTLTexture> second = nil;
    for (unsigned i = 1; i < 4; i++) {
        if (!nv2a_metal_prepare_mask_pair(device, 8, 8, raw_is_output, &raw, &filtered)) return 1;
        second = raw_is_output ? raw : filtered;
        if (first == second || scratch != (raw_is_output ? filtered : raw)) return 1;
        cmd = [queue commandBuffer]; enc = [cmd computeCommandEncoder]; value = i == 3 ? 0.75f : 0.5f;
        [enc setComputePipelineState:writer]; [enc setTexture:second atIndex:0];
        [enc setBytes:&value length:sizeof value atIndex:0];
        [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [enc endEncoding]; [cmd commit];
    }

    /* The presenter reads the older output only after the producer has
     * allocated and written three replacements. */
    cmd = [queue commandBuffer]; enc = [cmd computeCommandEncoder];
    [enc setComputePipelineState:reader]; [enc setTexture:first atIndex:0];
    [enc setTexture:second atIndex:1]; [enc setBuffer:result offset:0 atIndex:0];
    [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [enc endEncoding]; [cmd commit]; [cmd waitUntilCompleted];
    const float *pixels = (const float *)result.contents;
    return cmd.status != MTLCommandBufferStatusCompleted || fabsf(pixels[0] - 0.25f) > 0.01f ||
           fabsf(pixels[1] - 0.75f) > 0.01f;
}

static int test_depth_provenance(void)
{
    int depth_a, depth_b, texture_a, texture_b, color_a, color_b;
    Nv2aRtDepthSelection selection = {};
    if (nv2a_rt_depth_selection_matches(&selection, &depth_a, &texture_a)) return 1;
    nv2a_rt_depth_selection_note(&selection, &depth_a, &texture_a);
    if (!nv2a_rt_depth_selection_matches(&selection, &depth_a, &texture_a) ||
        nv2a_rt_depth_selection_matches(&selection, &depth_a, &texture_b) ||
        nv2a_rt_depth_selection_matches(&selection, &depth_b, &texture_a)) return 1;
    nv2a_rt_depth_selection_invalidate(&selection, &depth_b);
    if (!nv2a_rt_depth_selection_matches(&selection, &depth_a, &texture_a)) return 1;
    nv2a_rt_depth_selection_invalidate(&selection, &depth_a);
    if (nv2a_rt_depth_selection_matches(&selection, &depth_a, &texture_a)) return 1;
    Nv2aRtDepthProvenance p = {};
    if (nv2a_rt_depth_provenance_matches_depth(&p, &depth_a, &texture_a)) return 1;
    nv2a_rt_depth_provenance_note(&p, &depth_a, &texture_a, &color_a);
    Nv2aRtDepthProvenance saved = p;
    nv2a_rt_depth_provenance_note(&p, &depth_b, &texture_b, &color_b);
    if (p.writes != 2 || nv2a_rt_depth_provenance_matches_depth(&p, &depth_a, &texture_a) ||
        !nv2a_rt_depth_provenance_matches_depth(&saved, &depth_a, &texture_a) ||
        saved.color_target != &color_a ||
        nv2a_rt_depth_provenance_matches_depth(&saved, &depth_a, &texture_b)) return 1;
    nv2a_rt_depth_provenance_reset(&p);
    if (p.writes || nv2a_rt_depth_provenance_matches_depth(&p, &depth_b, &texture_b)) return 1;
    return 0;
}

static int test_frame_marker(id<MTLDevice> device)
{
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLBuffer> ring = [device newBufferWithLength:8 options:MTLResourceStorageModeShared];
    id<MTLBuffer> captured = [device newBufferWithLength:8 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> first = [queue commandBuffer];
    if (!ring || !captured || !first || nv2a_metal_encode_frame_marker(first, ring, 0) ||
        !nv2a_metal_encode_frame_marker(first, ring, 0x78563412u)) return 1;
    [first commit];
    id<MTLCommandBuffer> read = [queue commandBuffer];
    id<MTLBlitCommandEncoder> copy = [read blitCommandEncoder];
    [copy copyFromBuffer:ring sourceOffset:0 toBuffer:captured destinationOffset:0 size:8];
    [copy endEncoding]; [read commit]; [read waitUntilCompleted];
    const uint8_t expected[] = {82,84,53,1,0x12,0x34,0x56,0x78};
    if (read.status != MTLCommandBufferStatusCompleted || memcmp(captured.contents, expected, 8)) return 1;
    id<MTLCommandBuffer> overwrite = [queue commandBuffer];
    if (!nv2a_metal_encode_frame_marker(overwrite, ring, 0x78563413u)) return 1;
    [overwrite commit];
    id<MTLCommandBuffer> later = [queue commandBuffer];
    copy = [later blitCommandEncoder];
    [copy copyFromBuffer:ring sourceOffset:0 toBuffer:captured destinationOffset:0 size:8];
    [copy endEncoding]; [later commit]; [later waitUntilCompleted];
    const uint8_t *p = (const uint8_t *)captured.contents;
    if (later.status != MTLCommandBufferStatusCompleted || p[4] != 0x13 || p[5] != 0x34) return 1;
    return 0;
}

static int run_case(id<MTLDevice> device, id<MTLComputePipelineState> pipeline, NSUInteger samples)
{
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:
        MTLPixelFormatDepth32Float_Stencil8 width:8 height:8 mipmapped:NO];
    desc.storageMode = MTLStorageModePrivate;
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    id<MTLTexture> resolved = [device newTextureWithDescriptor:desc];
    id<MTLTexture> snapshot = [device newTextureWithDescriptor:desc];
    desc.width = 4;
    id<MTLTexture> wrong_size = [device newTextureWithDescriptor:desc];
    desc.width = 8;
    id<MTLTexture> msaa = nil;
    if (samples > 1) {
        desc.textureType = MTLTextureType2DMultisample;
        desc.sampleCount = samples;
        desc.usage = MTLTextureUsageRenderTarget;
        msaa = [device newTextureWithDescriptor:desc];
    }
    id<MTLBuffer> result = [device newBufferWithLength:2 * sizeof(float) options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    if (!resolved || !snapshot || !wrong_size || (samples > 1 && !msaa) || !result || !cmd) return 1;

    /* A depth copy must survive writes to an unrelated target, but become
     * unusable after its own target changes or its texture is replaced. */
    int scene_target = 0, other_target = 0;
    Nv2aRtDepthSnapshotGuard guard;
    nv2a_rt_depth_snapshot_save(&guard, &scene_target, resolved);
    nv2a_rt_depth_snapshot_invalidate(&guard, &other_target);
    if (!nv2a_rt_depth_snapshot_matches(&guard, &scene_target, resolved) ||
        nv2a_rt_depth_snapshot_matches(&guard, &scene_target, snapshot)) {
        fprintf(stderr, "depth snapshot lost target or texture identity\n");
        return 1;
    }
    nv2a_rt_depth_snapshot_invalidate(&guard, &scene_target);
    if (nv2a_rt_depth_snapshot_matches(&guard, &scene_target, resolved)) {
        fprintf(stderr, "depth snapshot remained valid after a scene write\n");
        return 1;
    }

    auto clear_depth = [&](double depth) {
        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = msaa ?: resolved;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.clearDepth = depth;
        if (msaa) {
            pass.depthAttachment.resolveTexture = resolved;
            pass.depthAttachment.depthResolveFilter = MTLMultisampleDepthResolveFilterMin;
            pass.depthAttachment.storeAction = MTLStoreActionStoreAndMultisampleResolve;
        } else {
            pass.depthAttachment.storeAction = MTLStoreActionStore;
        }
        id<MTLRenderCommandEncoder> encoder = [cmd renderCommandEncoderWithDescriptor:pass];
        if (!encoder) return false;
        [encoder endEncoding];
        return true;
    };
    if (!clear_depth(0.25) || !nv2a_metal_copy_resolved_depth(cmd, resolved, snapshot) ||
        !clear_depth(0.9)) return 1;
    if (nv2a_metal_copy_resolved_depth(cmd, resolved, resolved) ||
        nv2a_metal_copy_resolved_depth(cmd, resolved, wrong_size) ||
        (msaa && nv2a_metal_copy_resolved_depth(cmd, msaa, snapshot))) return 1;
    id<MTLComputeCommandEncoder> compute = [cmd computeCommandEncoder];
    [compute setComputePipelineState:pipeline];
    [compute setTexture:snapshot atIndex:0];
    [compute setTexture:resolved atIndex:1];
    [compute setBuffer:result offset:0 atIndex:0];
    [compute dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [compute endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) {
        fprintf(stderr, "depth copy command failed: %s\n", cmd.error.localizedDescription.UTF8String);
        return 1;
    }
    const float *values = (const float *)result.contents;
    printf("depth copy %lux: snapshot=%f current=%f\n", (unsigned long)samples, values[0], values[1]);
    return fabsf(values[0] - 0.25f) > 0.001f || fabsf(values[1] - 0.9f) > 0.001f;
}

int main(void)
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) return 77;
        if (test_frame_marker(device) || test_depth_provenance() ||
            test_mask_output_lifetime(device, 0) || test_mask_output_lifetime(device, 1) ||
            test_present_copy_lifetime(device)) return 1;
        NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
            "kernel void read_depth(depth2d<float, access::read> a [[texture(0)]], "
            "depth2d<float, access::read> b [[texture(1)]], device float *out [[buffer(0)]]) "
            "{ out[0] = a.read(uint2(4,4)); out[1] = b.read(uint2(4,4)); }";
        NSError *error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
        id<MTLComputePipelineState> pipeline = library ? [device newComputePipelineStateWithFunction:
            [library newFunctionWithName:@"read_depth"] error:&error] : nil;
        if (!pipeline) {
            fprintf(stderr, "depth test shader failed: %s\n", error.localizedDescription.UTF8String);
            return 1;
        }
        if (run_case(device, pipeline, 1)) return 1;
        if ([device supportsTextureSampleCount:4] && run_case(device, pipeline, 4)) return 1;
        return 0;
    }
}
