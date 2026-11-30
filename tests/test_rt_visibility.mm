#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Exercise the production shadow kernel with known geometry. The first
 * triangle is deliberately the farther occluder in the two-triangle case. */
struct Params {
    uint32_t mask_size[2], depth_size[2];
    float guest_size[2], proj_scale[2], proj_offset[2];
    float w_to_view_z, max_ray_dist, light_dir_meta[4], lights_view[4][4];
    uint32_t diag[4];
};
static_assert(sizeof(Params) == 144, "RT parameter layout changed");

static int run_case(id<MTLDevice> device, id<MTLComputePipelineState> pipeline,
                    bool near_occluder, bool far_occluder,
                    uint32_t instance_mask = 0xff, uint32_t ray_mask = 0,
                    uint32_t mode = 0, double depth_value = 0.1, float light_z = -1.0f,
                    bool translated_duplicate = false, bool same_slot = true,
                    bool local_light = false, bool double_origin_bias = false,
                    uint32_t stamp = 0, uint8_t *first_row = nullptr)
{
    /* A harmless off-axis triangle keeps the empty TLAS valid. */
    float vertices[18];
    unsigned triangles = 0;
    auto append = [&](float z, float x) {
        const float triangle[] = {x-100, -100, z, x+100, -100, z, x, 100, z};
        memcpy(vertices + triangles++ * 9, triangle, sizeof triangle);
    };
    if (far_occluder) append(0.5f, 0);
    if (near_occluder) append(5.5f, 0);
    if (!triangles) append(5.5f, 1000);

    id<MTLBuffer> vertex_buffer = [device newBufferWithBytes:vertices
        length:triangles * 9 * sizeof(float) options:MTLResourceStorageModeShared];
    MTLAccelerationStructureTriangleGeometryDescriptor *geo =
        [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    geo.vertexBuffer = vertex_buffer;
    geo.vertexStride = 3 * sizeof(float);
    geo.vertexFormat = MTLAttributeFormatFloat3;
    geo.triangleCount = triangles;
    geo.opaque = YES;
    MTLPrimitiveAccelerationStructureDescriptor *blas_desc =
        [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    blas_desc.geometryDescriptors = @[geo];
    MTLAccelerationStructureSizes bs = [device accelerationStructureSizesWithDescriptor:blas_desc];
    id<MTLAccelerationStructure> blas = [device newAccelerationStructureWithSize:bs.accelerationStructureSize];

    MTLAccelerationStructureInstanceDescriptor instance = {};
    instance.transformationMatrix.columns[0] = MTLPackedFloat3Make(1, 0, 0);
    instance.transformationMatrix.columns[1] = MTLPackedFloat3Make(0, 1, 0);
    instance.transformationMatrix.columns[2] = MTLPackedFloat3Make(0, 0, 1);
    instance.transformationMatrix.columns[3] = MTLPackedFloat3Make(0, 0, 0);
    instance.options = MTLAccelerationStructureInstanceOptionOpaque;
    instance.mask = instance_mask;
    MTLAccelerationStructureInstanceDescriptor descriptors[2] = {instance, instance};
    if (translated_duplicate)
        descriptors[1].transformationMatrix.columns[3] = MTLPackedFloat3Make(0, 0, 0.6f);
    unsigned instance_count = translated_duplicate ? 2 : 1;
    id<MTLBuffer> instances = [device newBufferWithBytes:descriptors length:sizeof(instance) * instance_count
                                                   options:MTLResourceStorageModeShared];
    MTLInstanceAccelerationStructureDescriptor *tlas_desc =
        [MTLInstanceAccelerationStructureDescriptor descriptor];
    tlas_desc.instancedAccelerationStructures = @[blas];
    tlas_desc.instanceCount = instance_count;
    tlas_desc.instanceDescriptorBuffer = instances;
    MTLAccelerationStructureSizes ts = [device accelerationStructureSizesWithDescriptor:tlas_desc];
    id<MTLAccelerationStructure> tlas = [device newAccelerationStructureWithSize:ts.accelerationStructureSize];
    size_t scratch_size = bs.buildScratchBufferSize > ts.buildScratchBufferSize ?
                          bs.buildScratchBufferSize : ts.buildScratchBufferSize;
    id<MTLBuffer> scratch = [device newBufferWithLength:scratch_size options:MTLResourceStorageModePrivate];

    MTLTextureDescriptor *depth_desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                         width:8 height:8 mipmapped:NO];
    depth_desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    depth_desc.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depth = [device newTextureWithDescriptor:depth_desc];
    MTLTextureDescriptor *mask_desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                        width:8 height:8 mipmapped:NO];
    mask_desc.usage = MTLTextureUsageShaderWrite;
    mask_desc.storageMode = MTLStorageModeShared;
    id<MTLTexture> mask = [device newTextureWithDescriptor:mask_desc];
    if (!vertex_buffer || !blas || !instances || !tlas || !scratch || !depth || !mask) return -1;

    Params params = {};
    params.mask_size[0] = params.mask_size[1] = 8;
    params.depth_size[0] = params.depth_size[1] = 8;
    params.guest_size[0] = params.guest_size[1] = 8;
    params.proj_scale[0] = params.proj_scale[1] = 8;
    params.proj_offset[0] = params.proj_offset[1] = 4;
    params.w_to_view_z = 100;
    params.max_ray_dist = 10;
    params.light_dir_meta[2] = light_z;
    if (local_light) {
        params.light_dir_meta[3] = 1;
        params.lights_view[0][2] = -2;
        params.lights_view[0][3] = 520;
    }
    params.diag[0] = mode;
    params.diag[1] = ray_mask;
    params.diag[2] = mode == 5 ? stamp : (double_origin_bias ? 1 : 0);
    params.diag[3] = instance_count;

    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLAccelerationStructureCommandEncoder> as = [cmd accelerationStructureCommandEncoder];
    [as buildAccelerationStructure:blas descriptor:blas_desc scratchBuffer:scratch scratchBufferOffset:0];
    [as buildAccelerationStructure:tlas descriptor:tlas_desc scratchBuffer:scratch scratchBufferOffset:0];
    [as endEncoding];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = depth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    pass.depthAttachment.clearDepth = depth_value;
    [[cmd renderCommandEncoderWithDescriptor:pass] endEncoding];
    id<MTLComputeCommandEncoder> compute = [cmd computeCommandEncoder];
    [compute setComputePipelineState:pipeline];
    [compute setBytes:&params length:sizeof params atIndex:0];
    [compute setAccelerationStructure:tlas atBufferIndex:1];
    uint32_t slots[] = {0, same_slot ? 0u : 1u};
    [compute setBytes:slots length:sizeof slots atIndex:2];
    [compute setTexture:depth atIndex:0];
    [compute setTexture:mask atIndex:1];
    [compute useResource:blas usage:MTLResourceUsageRead];
    [compute dispatchThreads:MTLSizeMake(8, 8, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    [compute endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) {
        fprintf(stderr, "Metal command failed: %s\n", cmd.error.localizedDescription.UTF8String);
        return -1;
    }
    uint8_t pixels[64] = {};
    [mask getBytes:pixels bytesPerRow:8 fromRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0];
    if (first_row)
        memcpy(first_row, pixels, 8);
    return pixels[4 * 8 + 4];
}

/* Feasibility test, independent of the game material path: a transparent
 * texel must let the ray reach the farther triangle, while an opaque texel
 * must stop it. The opaque override is a negative control. */
static bool test_alpha_query(id<MTLDevice> device)
{
    NSString *source = @R"(
        #include <metal_stdlib>
        #include <metal_raytracing>
        using namespace metal;
        using namespace metal::raytracing;
        kernel void alpha_probe(instance_acceleration_structure scene [[buffer(0)]],
                                device uint *out [[buffer(1)]],
                                device const float *material_alpha [[buffer(2)]],
                                texture2d<float, access::sample> alpha_tex [[texture(0)]],
                                uint i [[thread_position_in_grid]]) {
            constexpr sampler smp(coord::normalized, address::clamp_to_edge, filter::nearest);
            ray r;
            r.origin = float3(i == 11u ? 4.25f : ((i >= 4u || (i & 1u)) ? 0.25f : -0.25f), 0.0f, 0.0f);
            r.direction = float3(0.0f, 0.0f, 1.0f);
            r.min_distance = 0.1f;
            r.max_distance = 20.0f;
            intersection_params options;
            options.force_opacity((i < 2u || i >= 4u) ? forced_opacity::non_opaque : forced_opacity::opaque);
            intersection_query<triangle_data, instancing> query;
            query.reset(r, scene, 0xffu, options);
            while (query.next()) {
                if (query.get_candidate_intersection_type() != intersection_type::triangle) continue;
                uint prim = query.get_candidate_primitive_id();
                bool accept = true;
                if (prim == 0u) {
                    float2 b = query.get_candidate_triangle_barycentric_coord();
                    float w = 1.0f - b.x - b.y;
                    /* Interpolate undivided texture coordinates and q before
                     * dividing, as the fallback raster shader does. */
                    float3 uvq = float3(0.0f, 0.0f, 1.8f) * w +
                                 float3(2.0f, 0.0f, 2.0f) * b.x +
                                 float3(1.1f, 2.2f, 2.2f) * b.y;
                    out[12u + i] = as_type<uint>(uvq.x / uvq.z);
                    float diffuse = i == 4u ? 0.49f : i == 5u ? 0.5f :
                                    i == 6u ? 127.0f / 255.0f :
                                    i == 7u ? 128.0f / 255.0f :
                                    (i == 8u || i == 9u) ? b.x + b.y : 1.0f;
                    diffuse *= material_alpha[query.get_candidate_instance_id()];
                    float shaded_alpha = clamp(alpha_tex.sample(smp, uvq.xy / uvq.z, level(0)).r * diffuse, 0.0f, 1.0f);
                    int alpha = int(shaded_alpha * 255.0f + 0.5f);
                    int ref = i == 8u ? 223 : i == 9u ? 224 : 128;
                    accept = alpha >= ref;
                }
                if (accept) query.commit_triangle_intersection();
            }
            out[i] = query.get_committed_intersection_type() == intersection_type::triangle ?
                     query.get_committed_primitive_id() + 1u : 0u;
        }
    )";
    NSError *error = nil;
    MTLCompileOptions *options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion3_1;
    id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
    id<MTLComputePipelineState> pipeline = library ? [device newComputePipelineStateWithFunction:
        [library newFunctionWithName:@"alpha_probe"] error:&error] : nil;
    if (!pipeline) {
        fprintf(stderr, "alpha-query shader failed: %s\n", error.localizedDescription.UTF8String);
        return false;
    }
    const float vertices[] = {-1,-1,5, 1,-1,5, 0,1,5, -1,-1,10, 1,-1,10, 0,1,10};
    id<MTLBuffer> vb = [device newBufferWithBytes:vertices length:sizeof vertices
                                         options:MTLResourceStorageModeShared];
    MTLAccelerationStructureTriangleGeometryDescriptor *geo =
        [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    geo.vertexBuffer = vb;
    geo.vertexStride = 3 * sizeof(float);
    geo.vertexFormat = MTLAttributeFormatFloat3;
    geo.triangleCount = 2;
    geo.opaque = YES;
    MTLPrimitiveAccelerationStructureDescriptor *bd = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    bd.geometryDescriptors = @[geo];
    MTLAccelerationStructureSizes bs = [device accelerationStructureSizesWithDescriptor:bd];
    id<MTLAccelerationStructure> blas = [device newAccelerationStructureWithSize:bs.accelerationStructureSize];
    MTLAccelerationStructureInstanceDescriptor instances[2] = {};
    for (unsigned i = 0; i < 2; i++) {
        instances[i].transformationMatrix.columns[0] = MTLPackedFloat3Make(1, 0, 0);
        instances[i].transformationMatrix.columns[1] = MTLPackedFloat3Make(0, 1, 0);
        instances[i].transformationMatrix.columns[2] = MTLPackedFloat3Make(0, 0, 1);
        instances[i].transformationMatrix.columns[3] = MTLPackedFloat3Make(i ? 4 : 0, 0, 0);
        instances[i].mask = 0xff;
        instances[i].options = MTLAccelerationStructureInstanceOptionOpaque;
    }
    id<MTLBuffer> ib = [device newBufferWithBytes:instances length:sizeof instances
                                         options:MTLResourceStorageModeShared];
    if (!vb || !blas || !ib) return false;
    MTLInstanceAccelerationStructureDescriptor *td = [MTLInstanceAccelerationStructureDescriptor descriptor];
    td.instancedAccelerationStructures = @[blas];
    td.instanceCount = 2;
    td.instanceDescriptorBuffer = ib;
    MTLAccelerationStructureSizes ts = [device accelerationStructureSizesWithDescriptor:td];
    id<MTLAccelerationStructure> tlas = [device newAccelerationStructureWithSize:ts.accelerationStructureSize];
    size_t scratch_size = bs.buildScratchBufferSize > ts.buildScratchBufferSize ? bs.buildScratchBufferSize : ts.buildScratchBufferSize;
    if (scratch_size < 65536) scratch_size = 65536;
    id<MTLBuffer> scratch = [device newBufferWithLength:scratch_size options:MTLResourceStorageModePrivate];
    id<MTLBuffer> results = [device newBufferWithLength:24 * sizeof(uint32_t) options:MTLResourceStorageModeShared];
    const float material_alpha[] = {1.0f, 0.25f};
    id<MTLBuffer> materials = [device newBufferWithBytes:material_alpha length:sizeof material_alpha
                                                  options:MTLResourceStorageModeShared];
    MTLTextureDescriptor *tex_desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                       width:2 height:1 mipmapped:NO];
    tex_desc.storageMode = MTLStorageModeShared;
    tex_desc.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> texture = [device newTextureWithDescriptor:tex_desc];
    if (!vb || !blas || !ib || !tlas || !scratch || !results || !materials || !texture) return false;
    const uint8_t texels[] = {0, 255};
    [texture replaceRegion:MTLRegionMake2D(0, 0, 2, 1) mipmapLevel:0 withBytes:texels bytesPerRow:2];
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLAccelerationStructureCommandEncoder> as = [cmd accelerationStructureCommandEncoder];
    [as buildAccelerationStructure:blas descriptor:bd scratchBuffer:scratch scratchBufferOffset:0];
    [as buildAccelerationStructure:tlas descriptor:td scratchBuffer:scratch scratchBufferOffset:0];
    [as endEncoding];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    [enc setComputePipelineState:pipeline];
    [enc setAccelerationStructure:tlas atBufferIndex:0];
    [enc setBuffer:results offset:0 atIndex:1];
    [enc setBuffer:materials offset:0 atIndex:2];
    [enc setTexture:texture atIndex:0];
    [enc useResource:blas usage:MTLResourceUsageRead];
    [enc dispatchThreads:MTLSizeMake(12, 1, 1) threadsPerThreadgroup:MTLSizeMake(12, 1, 1)];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    const uint32_t *got = (const uint32_t *)results.contents;
    const uint32_t expected[] = {2, 1, 1, 1, 2, 1, 2, 1, 1, 2, 1, 2};
    for (unsigned i = 0; i < 12; i++)
        if (cmd.status != MTLCommandBufferStatusCompleted || got[i] != expected[i]) {
            fprintf(stderr, "alpha query mismatch case=%u got=%u expected=%u; %s\n",
                    i, got[i], expected[i], cmd.error.localizedDescription.UTF8String);
            return false;
        }
    for (unsigned i = 10; i < 12; i++) {
        float uv;
        memcpy(&uv, &got[12u + i], sizeof uv);
        if (!isfinite(uv) || fabsf(uv - (1.3f / 2.075f)) > 1e-5f) {
            fprintf(stderr, "alpha query projected UV mismatch instance case=%u uv=%g\n", i, uv);
            return false;
        }
    }
    return true;
}

int main(int argc, const char **argv)
{
    @autoreleasepool {
        if (argc != 2) return 2;
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device || !device.supportsRaytracing) {
            fprintf(stderr, "Metal ray tracing unavailable; skipping\n");
            return 77;
        }
        if (!test_alpha_query(device)) return 1;
        NSError *error = nil;
        NSString *file = [NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:&error];
        NSRange begin = [file rangeOfString:@"static NSString *const kRtShadowShaderSource = @R\"("];
        if (!file || begin.location == NSNotFound) return 2;
        NSUInteger start = NSMaxRange(begin);
        NSRange end = [file rangeOfString:@")\";" options:0 range:NSMakeRange(start, file.length - start)];
        if (end.location == NSNotFound) return 2;
        NSString *source = [file substringWithRange:NSMakeRange(start, end.location - start)];
        MTLCompileOptions *options = [MTLCompileOptions new];
        options.languageVersion = MTLLanguageVersion3_1;
        id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
        id<MTLComputePipelineState> pipeline = library ? [device newComputePipelineStateWithFunction:
            [library newFunctionWithName:@"rt_shadow_trace_cs"] error:&error] : nil;
        if (!pipeline) {
            fprintf(stderr, "Shader compilation failed: %s\n", error.localizedDescription.UTF8String);
            return 1;
        }
        int clear = run_case(device, pipeline, false, false);
        int far = run_case(device, pipeline, false, true);
        int near = run_case(device, pipeline, true, false);
        int both = run_case(device, pipeline, true, true);
        int no_direction = run_case(device, pipeline, true, false, 0xff, 0, 0, 0.1, 0);
        int no_direction_diag = run_case(device, pipeline, true, false, 0xff, 0, 6, 0.1, 0);
        int current_local = run_case(device, pipeline, true, false, 0xff, 0, 0, 0.1, 0, false, true, true);
        int dynamic_included = run_case(device, pipeline, true, false, 2, 3);
        int dynamic_excluded = run_case(device, pipeline, true, false, 2, 1);
        int packed_included = run_case(device, pipeline, true, false, 4, 0);
        int packed_excluded = run_case(device, pipeline, true, false, 4, 1);
        int small_included = run_case(device, pipeline, true, false, 8, 0);
        int small_excluded = run_case(device, pipeline, true, false, 8, 7);
        int alpha_included = run_case(device, pipeline, true, false, 16, 0xff);
        int alpha_excluded = run_case(device, pipeline, true, false, 16, 0xef);
        int alpha_ref_static = run_case(device, pipeline, true, false, 1, 0xef);
        int alpha_ref_view = run_case(device, pipeline, true, false, 2, 0xef);
        int alpha_ref_packed = run_case(device, pipeline, true, false, 4, 0xef);
        int alpha_ref_small = run_case(device, pipeline, true, false, 8, 0xef);
        int distance_near = run_case(device, pipeline, true, false, 0xff, 0, 6);
        int distance_far = run_case(device, pipeline, false, true, 0xff, 0, 6);
        int distance_both = run_case(device, pipeline, true, true, 0xff, 0, 6);
        int distance_miss = run_case(device, pipeline, false, false, 0xff, 0, 6);
        int distance_skipped = run_case(device, pipeline, false, false, 0xff, 0, 6, 1.0);
        int normal_distance_near = run_case(device, pipeline, true, false, 0xff, 0, 7);
        int normal_distance_backface = run_case(device, pipeline, false, false, 0xff, 0, 7, 0.1, 1);
        int relaxed_distance_backface = run_case(device, pipeline, false, false, 0xff, 0, 6, 0.1, 1);
        int normal_distance_far_depth = run_case(device, pipeline, false, false, 0xff, 0, 7, 0.995);
        int identity_same_triangle = run_case(device, pipeline, true, false, 0xff, 0, 8);
        int identity_camera_miss = run_case(device, pipeline, false, false, 0xff, 0, 8);
        int identity_depth_mismatch = run_case(device, pipeline, false, true, 0xff, 0, 8);
        int identity_backface = run_case(device, pipeline, true, false, 0xff, 0, 8, 0.1, 1);
        int identity_shared_blas = run_case(device, pipeline, true, false, 0xff, 0, 8, 0.1, -1, true, true);
        int identity_different_blas = run_case(device, pipeline, true, false, 0xff, 0, 8, 0.1, -1, true, false);
        int newly_dark_same = run_case(device, pipeline, true, false, 2, 0, 9);
        int unchanged_same = run_case(device, pipeline, true, false, 1, 0, 9);
        int newly_dark_miss = run_case(device, pipeline, false, false, 2, 0, 9);
        int doubled_bias = run_case(device, pipeline, true, false, 2, 0, 9, 0.1, -1, false, true, false, true);
        int non_diagnostic_bias = run_case(device, pipeline, true, false, 2, 0, 0, 0.1, -1, false, true, false, true);
        uint8_t stamped_row[8] = {};
        int stamped_center = run_case(device, pipeline, true, false, 0xff, 0, 5, 0.1, -1,
                                      false, true, false, false, 0x78563412u, stamped_row);
        int unstamped_center = run_case(device, pipeline, true, false, 0xff, 0, 5);
        const uint8_t expected_stamp[8] = {82, 84, 53, 1, 0x12, 0x34, 0x56, 0x78};
        if (memcmp(stamped_row, expected_stamp, sizeof expected_stamp) != 0 ||
            stamped_center != unstamped_center || stamped_center < 0) {
            fprintf(stderr, "mode-5 frame marker changed other pixels or failed to encode\n");
            return 1;
        }
        printf("visibility: clear=%d far=%d near=%d both=%d\n", clear, far, near, both);
        if (clear < 250 || far <= near + 10 || near < 0 || near > 10 || abs(both - near) > 2) {
            fprintf(stderr, "Nearest occluder or distance fade regression\n");
            return 1;
        }
        if (no_direction < 250 || no_direction_diag != 0 || current_local < 0 || current_local > 10) {
            fprintf(stderr, "missing light basis or current local light failed: none=%d diag=%d local=%d\n",
                    no_direction, no_direction_diag, current_local);
            return 1;
        }
        if (dynamic_included < 0 || dynamic_included > 10 || dynamic_excluded < 250) {
            fprintf(stderr, "instance mask isolation failed: included=%d excluded=%d\n",
                    dynamic_included, dynamic_excluded);
            return 1;
        }
        if (packed_included < 0 || packed_included > 10 || packed_excluded < 250) {
            fprintf(stderr, "packed instance mask isolation failed: included=%d excluded=%d\n",
                    packed_included, packed_excluded);
            return 1;
        }
        if (small_included < 0 || small_included > 10 || small_excluded < 250) {
            fprintf(stderr, "small-mesh mask isolation failed: included=%d excluded=%d\n",
                    small_included, small_excluded);
            return 1;
        }
        if (alpha_included < 0 || alpha_included > 10 || alpha_excluded < 250 ||
            alpha_ref_static < 0 || alpha_ref_static > 10 || alpha_ref_view < 0 || alpha_ref_view > 10 ||
            alpha_ref_packed < 0 || alpha_ref_packed > 10 || alpha_ref_small < 0 || alpha_ref_small > 10) {
            fprintf(stderr, "alpha mask isolation failed: included=%d excluded=%d retained=%d/%d/%d/%d\n",
                    alpha_included, alpha_excluded, alpha_ref_static, alpha_ref_view,
                    alpha_ref_packed, alpha_ref_small);
            return 1;
        }
        if (distance_near <= 0 || distance_far <= distance_near || distance_far >= 255 ||
            abs(distance_both - distance_near) > 1 || distance_miss != 255 || distance_skipped != 0) {
            fprintf(stderr, "distance diagnostic failed: near=%d far=%d both=%d miss=%d skip=%d\n",
                    distance_near, distance_far, distance_both, distance_miss, distance_skipped);
            return 1;
        }
        if (normal_distance_near != distance_near || normal_distance_backface != 0 ||
            relaxed_distance_backface != 255 || normal_distance_far_depth != 0) {
            fprintf(stderr, "normal-path distance diagnostic mismatch: near=%d back=%d relaxed=%d far=%d\n",
                    normal_distance_near, normal_distance_backface,
                    relaxed_distance_backface, normal_distance_far_depth);
            return 1;
        }
        if (identity_same_triangle != 224 || identity_camera_miss != 32 ||
            identity_depth_mismatch != 64 || identity_backface != 0 ||
            identity_shared_blas != 176 || identity_different_blas != 192) {
            fprintf(stderr, "camera/shadow identity diagnostic mismatch: same=%d miss=%d depth=%d back=%d shared=%d different=%d\n",
                    identity_same_triangle, identity_camera_miss, identity_depth_mismatch, identity_backface,
                    identity_shared_blas, identity_different_blas);
            return 1;
        }
        if (newly_dark_same != 224 || unchanged_same != 0 || newly_dark_miss != 32 ||
            doubled_bias != 0 || non_diagnostic_bias != near) {
            fprintf(stderr, "newly-dark identity diagnostic failed: new=%d unchanged=%d camera_miss=%d bias=%d normal=%d\n",
                    newly_dark_same, unchanged_same, newly_dark_miss, doubled_bias, non_diagnostic_bias);
            return 1;
        }
        return 0;
    }
}
