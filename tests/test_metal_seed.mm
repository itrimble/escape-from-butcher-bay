#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <math.h>
#include <stdio.h>
#include "../src/nv2a_metal_seed.h"

int main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) return 77;
        /* Two 2x2 rectangles in padded CPU rows, uploaded before GPU execution. */
        float first[] = {11, 12, -1, -1, 21, 22, -1, -1};
        float second[] = {31, 32, -1, -1, 41, 42, -1, -1};
        id<MTLTexture> a = nv2a_metal_seed_texture(device, MTLPixelFormatR32Float,
                                                    2, 2, first, 4 * sizeof(float));
        id<MTLTexture> b = nv2a_metal_seed_texture(device, MTLPixelFormatR32Float,
                                                    2, 2, second, 4 * sizeof(float));
        const uint8_t colors[] = {0, 0, 0, 255, 0, 0, 0, 255, 99, 99, 99, 99,
                                  0, 0, 0, 255, 7, 23, 128, 255, 99, 99, 99, 99};
        id<MTLTexture> color = nv2a_metal_seed_texture(device, MTLPixelFormatBGRA8Unorm,
                                                        2, 2, colors, 12);
        if (!a || !b || !color || a == b || a.width != 2 || a.height != 2) {
            fprintf(stderr, "seed textures must be separate and match the uploaded rectangle\n");
            return 1;
        }
        first[0] = second[0] = 99; /* uploads must not alias source memory */
        NSString *source = @"#include <metal_stdlib>\n"
            "using namespace metal;\n"
            "kernel void check(texture2d<float> a [[texture(0)]], "
            "texture2d<float> b [[texture(1)]], texture2d<float> color [[texture(2)]], "
            "device float *out [[buffer(0)]]) {\n"
            "constexpr sampler s(coord::normalized, address::clamp_to_edge, filter::nearest);\n"
            "out[0]=a.sample(s,float2(.25,.25)).r; out[1]=a.sample(s,float2(.75,.75)).r;\n"
            "out[2]=b.sample(s,float2(.25,.25)).r; out[3]=b.sample(s,float2(.75,.75)).r;\n"
            "out[4]=color.read(uint2(1,1)).r; }\n";
        NSError *error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
        id<MTLComputePipelineState> pso = library ? [device newComputePipelineStateWithFunction:
            [library newFunctionWithName:@"check"] error:&error] : nil;
        if (!pso) {
            fprintf(stderr, "seed test shader failed: %s\n", error.localizedDescription.UTF8String);
            return 1;
        }
        id<MTLBuffer> result = [device newBufferWithLength:5 * sizeof(float) options:MTLResourceStorageModeShared];
        id<MTLCommandQueue> queue = [device newCommandQueue];
        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [cmd computeCommandEncoder];
        if (!result || !queue || !cmd || !encoder) return 1;
        [encoder setComputePipelineState:pso];
        [encoder setTexture:a atIndex:0];
        [encoder setTexture:b atIndex:1];
        [encoder setTexture:color atIndex:2];
        [encoder setBuffer:result offset:0 atIndex:0];
        [encoder dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [encoder endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.status != MTLCommandBufferStatusCompleted) return 1;
        const float *values = (const float *)result.contents;
        const float expected[] = {11, 22, 31, 42, 128.0f / 255.0f};
        for (unsigned i = 0; i < 5; i++) {
            if (fabsf(values[i] - expected[i]) > 0.001f) {
                fprintf(stderr, "seed[%u]: expected %.1f, got %.1f\n", i, expected[i], values[i]);
                return 1;
            }
        }
        printf("queued seed textures retain independent padded-row uploads\n");
        return 0;
    }
}
