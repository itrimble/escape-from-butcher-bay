/* Include the implementation so this integration test can check its per-frame
 * cache state without adding test-only entry points to the renderer API. */
#include "/Users/ian/projects/escape-from-butcher-bay/src/nv2a_metal_rt.mm"
extern "C" {
#include "nv2a_vsh_interp.h"
#include "nv2a_vsh_msl.h"
}
#include "/Users/ian/projects/escape-from-butcher-bay/src/nv2a_rt_vsh_geometry.h"

static void source(uint32_t w[4], unsigned which, uint32_t mux, uint32_t reg, uint32_t swizzle)
{
    if (which == 0) { w[1] |= swizzle; w[2] |= (mux << 26) | (reg << 28); }
    else if (which == 1) { w[2] |= (swizzle << 17) | (mux << 11) | (reg << 13); }
    else { w[2] |= (swizzle << 2) | (reg >> 2); w[3] |= (mux << 28) | ((reg & 3) << 30); }
}

struct alignas(16) TestAttr {
    uint32_t offset, stride, type, size;
    simd_float4 immediate;
};
struct alignas(16) TestUniforms {
    simd_float4 c[192];
    simd_float2 surface_size, aa_scale;
    float clip_z_offset;
    int32_t clip_near, fog_enable, fog_mode;
    simd_float2 fog_param;
    int32_t cube_stage2, shadow_volume;
    simd_float2 tex_scale[4];
    TestAttr attrs[16];
};
static_assert(offsetof(TestUniforms, attrs) == 3152 && sizeof(TestUniforms) == 3664,
              "shader test uniform layout mismatch");

int main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device || !device.supportsRaytracing) return 77;
        if (!nv2a_metal_rt_init(device)) return 1;

        const float vertices[] = {-1, -1, 10, 1, -1, 10, 0, 1, 10};
        uint16_t indices[24];
        for (unsigned i = 0; i < 24; i++) indices[i] = i % 3;
        id<MTLBuffer> vbo = [device newBufferWithBytes:vertices length:sizeof vertices
                                               options:MTLResourceStorageModeShared];
        id<MTLBuffer> ibo = [device newBufferWithBytes:indices length:sizeof indices
                                               options:MTLResourceStorageModeShared];
        if (!vbo || !ibo) return 1;
        float constants[192 * 4] = {};
        constants[0 * 4 + 0] = 100;
        constants[1 * 4 + 1] = 100;
        constants[3 * 4 + 2] = 1;
        constants[4 * 4 + 0] = 1;
        constants[5 * 4 + 1] = 1;
        constants[6 * 4 + 2] = 1;
        constants[190 * 4 + 0] = 1;
        constants[190 * 4 + 1] = 1;
        constants[190 * 4 + 3] = 3355;
        constants[191 * 4 + 0] = 320;
        constants[191 * 4 + 1] = 240;

        /* Invalid CPU buffer ranges and GPU indices must not enter the frame
         * or select a camera, even when the shader constants are otherwise valid. */
        if (nv2a_metal_rt_record_draw(vbo, 1, 12, 3, ibo, 0, 8, 0x1000, constants, 640, 480)) {
            fprintf(stderr, "invalid draw reported as recorded\n");
            return 1;
        }
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 2, 8, 0x1001, constants, 640, 480);
        nv2a_metal_rt_record_draw(vbo, SIZE_MAX, 12, 3, ibo, 0, 8, 0x1002, constants, 640, 480);
        uint16_t bad_indices[24];
        memcpy(bad_indices, indices, sizeof indices);
        bad_indices[23] = 3;
        id<MTLBuffer> bad_ibo = [device newBufferWithBytes:bad_indices length:sizeof bad_indices
                                                    options:MTLResourceStorageModeShared];
        if (!bad_ibo) return 1;
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, bad_ibo, 0, 8, 0x1003, constants, 640, 480);
        constants[191 * 4] = NAN;
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1004, constants, 640, 480);
        constants[191 * 4] = 320;
        constants[190 * 4] = 0;
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1005, constants, 640, 480);
        constants[190 * 4] = 1;
        constants[4 * 4 + 3] = NAN;
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1006, constants, 640, 480);
        constants[4 * 4 + 3] = 0;
        constants[3 * 4 + 3] = 10;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1009, constants, 640, 480)) {
            fprintf(stderr, "inconsistent perspective translation entered the RT frame\n");
            return 1;
        }
        constants[3 * 4 + 3] = 0;
        constants[0 * 4 + 3] = 10;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x100a, constants, 640, 480)) {
            fprintf(stderr, "inconsistent horizontal translation entered the RT frame\n");
            return 1;
        }
        constants[0 * 4 + 3] = 0;
        constants[1 * 4 + 3] = NAN;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x100b, constants, 640, 480)) {
            fprintf(stderr, "non-finite projection translation entered the RT frame\n");
            return 1;
        }
        constants[1 * 4 + 3] = 0;
        float *mutable_vertices = (float *)vbo.contents;
        mutable_vertices[4] = NAN;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1007, constants, 640, 480)) {
            fprintf(stderr, "NaN vertex entered the RT frame\n");
            return 1;
        }
        mutable_vertices[4] = -1;
        mutable_vertices[8] = INFINITY;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1008, constants, 640, 480)) {
            fprintf(stderr, "infinite vertex entered the RT frame\n");
            return 1;
        }
        mutable_vertices[8] = 10;
        if (s_frame_inst_count || s_pending_build_count || s_has_camera) {
            fprintf(stderr, "invalid buffer range or index entered the RT frame\n");
            return 1;
        }
        for (unsigned i = 0; i < RT_MAX_NEW_BLAS_PER_FRAME; i++)
            s_pending_builds[i].blas_slot = i + 1;
        s_pending_build_count = RT_MAX_NEW_BLAS_PER_FRAME;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1111, constants, 640, 480) ||
            s_has_camera || s_frame_inst_count) {
            fprintf(stderr, "a draw rejected by the build limit changed frame state\n");
            return 1;
        }
        s_pending_build_count = 0;

        /* Nonzero translations are valid when projection and view agree. */
        constants[4 * 4 + 3] = 2;
        constants[5 * 4 + 3] = -3;
        constants[6 * 4 + 3] = 4;
        constants[0 * 4 + 3] = 200;
        constants[1 * 4 + 3] = -300;
        constants[3 * 4 + 3] = 4;
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x100c, constants, 640, 480)) {
            fprintf(stderr, "consistent translated matrix was rejected\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        constants[4 * 4 + 3] = constants[5 * 4 + 3] = constants[6 * 4 + 3] = 0;
        constants[0 * 4 + 3] = constants[1 * 4 + 3] = constants[3 * 4 + 3] = 0;

        for (unsigned i = 0; i < 40; i++)
            if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1234, constants, 640, 480)) {
                fprintf(stderr, "valid draw was not reported as recorded\n");
                return 1;
            }
        if (s_pending_build_count != 1 || s_frame_inst_count != 40) {
            fprintf(stderr, "repeated mesh: expected 1 build and 40 instances; got %u and %u\n",
                    s_pending_build_count, s_frame_inst_count);
            return 1;
        }
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x4321, constants, 640, 480);
        if (s_pending_build_count != 2 || s_frame_inst_count != 41) {
            fprintf(stderr, "a later distinct mesh was dropped or shared the wrong build\n");
            return 1;
        }
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                         width:8 height:8 mipmapped:NO];
        desc.storageMode = MTLStorageModePrivate;
        desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        id<MTLTexture> depth = [device newTextureWithDescriptor:desc];
        id<MTLCommandQueue> queue = [device newCommandQueue];
        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        if (!depth || !queue || !cmd) return 1;
        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = depth;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 0.1;
        [[cmd renderCommandEncoderWithDescriptor:pass] endEncoding];
        if (!nv2a_metal_rt_encode_shadows(cmd, depth, 8, 8)) {
            fprintf(stderr, "failed to encode the shared BLAS and its instances\n");
            return 1;
        }
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.status != MTLCommandBufferStatusCompleted || s_rt_blas_builds != 2) {
            fprintf(stderr, "shared BLAS GPU work failed or built %llu structures\n",
                    (unsigned long long)s_rt_blas_builds);
            return 1;
        }
        /* A discarded frame never submitted its build. The next frame must
         * schedule that still-unbuilt mesh again. */
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5678, constants, 640, 480);
        nv2a_metal_rt_reset_frame();
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5678, constants, 640, 480);
        if (s_pending_build_count != 1 || s_frame_inst_count != 1) {
            fprintf(stderr, "discarded build was not rescheduled\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        /* Synthetic deformation and the Xbox viewport epilogue. This exercises
         * the same pull/interpreter/unprojection helper used by the opt-in path. */
        const uint32_t captured[][4] = {
            {0x00000000u,0x0048c800u,0x4836d800u,0x2f000002u},
            {0x00000000u,0x0048e800u,0x4836f800u,0x2fb00002u},
            {0x00000000u,0x00490800u,0x48371800u,0x2f200002u},
            {0x00000000u,0x01a00055u,0x34001000u,0x20000000u},
            {0x00000000u,0x00210054u,0x8c001000u,0x24801858u},
            {0x00000000u,0x0088c855u,0x4836d86cu,0x1f000002u},
            {0x00000000u,0x0088e855u,0x4836f86eu,0xdfb00002u},
            {0x00000000u,0x00410a1au,0x59ff1800u,0x2e300000u},
            {0x00000000u,0x0045801bu,0x08379800u,0x2f400000u},
            {0x00000000u,0x03a14000u,0x3400106eu,0xb000f81cu},
            {0x00000000u,0x0065a01bu,0x4400106fu,0x7f400000u},
            {0x00000000u,0x0048c800u,0x4836d800u,0x2f000002u},
            {0x00000000u,0x0048e800u,0x4836f800u,0x2fb00002u},
            {0x00000000u,0x00490800u,0x48371800u,0x2f200002u},
            {0x00000000u,0x01a00055u,0x34001000u,0x20000000u},
            {0x00000000u,0x00210055u,0x8c001000u,0x24800000u},
            {0x00000000u,0x0088c855u,0x4836d86cu,0x1f000002u},
            {0x00000000u,0x0088e855u,0x4836f86eu,0xdfb00002u},
            {0x00000000u,0x00890855u,0x4837186cu,0x9f200002u},
            {0x00000000u,0x01a000aau,0x34001000u,0x20000000u},
            {0x00000000u,0x0088c8aau,0x4836d86cu,0x1f000002u},
            {0x00000000u,0x0088e8aau,0x4836f86eu,0xdfb00002u},
            {0x00000000u,0x008908aau,0x4837186cu,0x9f200002u},
            {0x00000000u,0x00e0001bu,0x04368800u,0x28800000u},
            {0x00000000u,0x00e0001bu,0xb4368800u,0x22800000u},
            {0x00000000u,0x00e0001bu,0x24368800u,0x21800000u},
            {0x00000000u,0x00e0601bu,0x3c5b0800u,0x21b00000u},
            {0x00000000u,0x00e0001bu,0x0c5b0800u,0x28b00000u},
            {0x00000000u,0x00e0201bu,0x1c5b0800u,0x24b00000u},
            {0x00000000u,0x06e0401bu,0x2c5b0bfeu,0xd2b80000u},
            {0x00000000u,0x0057c01bu,0xb437d800u,0x20b0f800u},
            {0x00000000u,0x0097e01au,0xc400286bu,0xf0b0e801u},
        };
        for (unsigned i = 0; i < 32; i++) nv2a_vsh_set_instruction(i, captured[i]);
        nv2a_vsh_set_start_slot(0);
        constants[190 * 4 + 0] = 2;
        constants[190 * 4 + 1] = -3;
        constants[190 * 4 + 2] = 4;
        constants[8*4+1]=1; constants[8*4+3]=1;
        for (unsigned j=0;j<4;j++) constants[44*4+j]=1;
        constants[70*4+0]=1; constants[71*4+1]=1; constants[72*4+2]=1;
        constants[73*4+0]=1; constants[73*4+3]=4;
        constants[74*4+1]=1; constants[74*4+3]=8; constants[75*4+2]=1;
        constants[2*4+2]=1;
        for (unsigned j=0;j<192;j++) nv2a_vsh_set_constant(j,constants+j*4);
        nv2a_vsh_set_constant(190, constants + 190 * 4);
        nv2a_vsh_set_constant(191, constants + 191 * 4);
        const float clip_vertices[] = {2,3,10,1, 3,3,10,1, 2,4,10,1};
        Nv2aRtVshInput attrs[16] = {};
        attrs[0].base = (const uint8_t *)clip_vertices;
        attrs[0].length = sizeof clip_vertices;
        attrs[0].stride = 16; attrs[0].size = 4; attrs[0].type = 2;
        attrs[4].immediate[0] = 0.25f; attrs[4].immediate[1] = 0.75f; attrs[5].immediate[1] = 3; attrs[5].immediate[2] = 6;
        float deformed[9] = {};
        attrs[0].length = sizeof clip_vertices - 4;
        if (nv2a_rt_vsh_deform(attrs, 0x31, 3, constants, deformed, nv2a_vsh_run)) {
            fprintf(stderr, "truncated deformed-vertex stream was accepted\n");
            return 1;
        }
        attrs[0].length = sizeof clip_vertices;
        constants[190 * 4 + 3] = 0;
        if (nv2a_rt_vsh_deform(attrs, 0x31, 3, constants, deformed, nv2a_vsh_run)) {
            fprintf(stderr, "invalid viewport was accepted\n");
            return 1;
        }
        constants[190 * 4 + 3] = 3355;
        if (!nv2a_rt_vsh_deform(attrs, 0x31, 3, constants, deformed, nv2a_vsh_run) ||
            fabsf(deformed[0] - 5) > 1e-4f || fabsf(deformed[1] - 9) > 1e-4f ||
            fabsf(deformed[2] - 10) > 1e-4f || fabsf(deformed[3] - 6) > 1e-4f ||
            fabsf(deformed[7] - 10) > 1e-4f) {
            fprintf(stderr, "synthetic deformation or reconstruction failed\n");
            return 1;
        }
        /* Execute the production-generated Metal VSH in a compute wrapper and
         * compare its clip coordinates with the CPU reconstructed vertices. */
        Nv2aVshProgramInfo program;
        if (!nv2a_vsh_get_program(&program)) return 1;
        char *emitted = nv2a_vsh_emit_msl(&program);
        if (!emitted) return 1;
        NSString *shader = [NSString stringWithUTF8String:emitted];
        free(emitted);
        NSString *signature = @"vertex VertexOut vsh_main(uint vid [[vertex_id]],\n"
                               "                          constant VshUniforms &u [[buffer(0)]],\n"
                               "                          device const uint8_t *vbo [[buffer(1)]])";
        if ([shader rangeOfString:signature].location == NSNotFound) {
            fprintf(stderr, "generated vertex entry point changed\n");
            return 1;
        }
        shader = [shader stringByReplacingOccurrencesOfString:signature withString:
            @"static inline VertexOut vsh_main(uint vid, constant VshUniforms &u, device const uint8_t *vbo)"];
        shader = [shader stringByAppendingString:
            @"\nkernel void probe(constant VshUniforms &u [[buffer(0)]], "
             "device const uint8_t *vbo [[buffer(1)]], device float4 *out [[buffer(2)]], "
             "uint vid [[thread_position_in_grid]]) { out[vid] = vsh_main(vid,u,vbo).pos; }\n"];
        NSError *shader_error = nil;
        id<MTLLibrary> shader_lib = [device newLibraryWithSource:shader options:nil error:&shader_error];
        id<MTLComputePipelineState> probe_pipeline = shader_lib ?
            [device newComputePipelineStateWithFunction:[shader_lib newFunctionWithName:@"probe"] error:&shader_error] : nil;
        if (!probe_pipeline) {
            fprintf(stderr, "generated GPU shader probe failed: %s\n", shader_error.localizedDescription.UTF8String);
            return 1;
        }
        TestUniforms uniforms = {};
        memcpy(uniforms.c, constants, sizeof uniforms.c);
        uniforms.surface_size = simd_make_float2(640, 480);
        uniforms.aa_scale = simd_make_float2(1, 1);
        uniforms.attrs[0].stride = 16; uniforms.attrs[0].size = 4; uniforms.attrs[0].type = 2;
        uniforms.attrs[4].immediate = simd_make_float4(0.25f, 0.75f, 0, 0); uniforms.attrs[5].immediate = simd_make_float4(0, 3, 6, 0);
        id<MTLBuffer> probe_input = [device newBufferWithBytes:clip_vertices length:sizeof clip_vertices
                                                        options:MTLResourceStorageModeShared];
        id<MTLBuffer> probe_output = [device newBufferWithLength:3 * sizeof(simd_float4)
                                                          options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> probe_cmd = [queue commandBuffer];
        if (!probe_input || !probe_output || !probe_cmd) return 1;
        id<MTLComputeCommandEncoder> probe_encoder = [probe_cmd computeCommandEncoder];
        [probe_encoder setComputePipelineState:probe_pipeline];
        [probe_encoder setBytes:&uniforms length:sizeof uniforms atIndex:0];
        [probe_encoder setBuffer:probe_input offset:0 atIndex:1];
        [probe_encoder setBuffer:probe_output offset:0 atIndex:2];
        [probe_encoder dispatchThreads:MTLSizeMake(3, 1, 1) threadsPerThreadgroup:MTLSizeMake(3, 1, 1)];
        [probe_encoder endEncoding];
        [probe_cmd commit];
        [probe_cmd waitUntilCompleted];
        if (probe_cmd.status != MTLCommandBufferStatusCompleted) return 1;
        const simd_float4 *gpu = (const simd_float4 *)probe_output.contents;
        const float projection_scale[] = {200, -300}, projection_offset[] = {320, 240};
        for (unsigned i = 0; i < 3; i++) {
            float screen[] = {(gpu[i].x / gpu[i].w + 1) * 320,
                              (1 - gpu[i].y / gpu[i].w) * 240, 0, gpu[i].w};
            float gpu_view[3];
            if (!nv2a_rt_vsh_to_view(screen, 3355, projection_scale, projection_offset, gpu_view) ||
                fabsf(gpu_view[0] - deformed[i*3]) > 1e-3f ||
                fabsf(gpu_view[1] - deformed[i*3+1]) > 1e-3f ||
                fabsf(gpu_view[2] - deformed[i*3+2]) > 1e-3f) {
                fprintf(stderr, "GPU and CPU vertex positions differ for vertex %u\n", i);
                return 1;
            }
        }
        id<MTLBuffer> deformed_vbo = [device newBufferWithBytes:deformed length:sizeof deformed
                                                         options:MTLResourceStorageModeShared];
        constants[4 * 4 + 3] = 2;
        constants[0 * 4 + 3] = 200;
        if (!deformed_vbo || !nv2a_metal_rt_record_view_draw(deformed_vbo, 0, 12, 3, ibo, 0, 8, 0x7777, constants, 640, 480)) {
            fprintf(stderr, "view-space geometry was rejected\n");
            return 1;
        }
        const auto &matrix = s_frame_insts[0].xform;
        if (matrix.columns[0].x != 1 || matrix.columns[1].y != 1 || matrix.columns[2].z != 1 ||
            matrix.columns[3].x != 0 || matrix.columns[3].y != 0 || matrix.columns[3].z != 0) {
            fprintf(stderr, "view-space geometry was transformed a second time\n");
            return 1;
        }
        id<MTLCommandBuffer> view_cmd = [queue commandBuffer];
        unsigned view_ring = s_ring_idx;
        if (!view_cmd || !nv2a_metal_rt_encode_shadows(view_cmd, depth, 8, 8)) return 1;
        NSString *ray_source = @"#include <metal_stdlib>\n#include <metal_raytracing>\n"
            "using namespace metal; using namespace metal::raytracing;\n"
            "kernel void check(instance_acceleration_structure scene [[buffer(0)]], "
            "device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]]) { "
            "ray r; r.origin = i == 0 ? float3(5.2,9.2,0) : float3(0,0,0); "
            "r.direction = float3(0,0,1); r.min_distance = 0.1; r.max_distance = 20; "
            "intersector<triangle_data,instancing> is; "
            "is.assume_geometry_type(geometry_type::triangle); "
            "is.force_opacity(forced_opacity::opaque); "
            "out[i] = is.intersect(r,scene,0xff).type == intersection_type::none ? 0 : 1; }";
        MTLCompileOptions *ray_options = [MTLCompileOptions new];
        ray_options.languageVersion = MTLLanguageVersion3_1;
        NSError *ray_error = nil;
        id<MTLLibrary> ray_lib = [device newLibraryWithSource:ray_source options:ray_options error:&ray_error];
        id<MTLComputePipelineState> ray_pipeline = ray_lib ?
            [device newComputePipelineStateWithFunction:[ray_lib newFunctionWithName:@"check"] error:&ray_error] : nil;
        id<MTLBuffer> ray_results = [device newBufferWithLength:2 * sizeof(uint32_t)
                                                       options:MTLResourceStorageModeShared];
        if (!ray_pipeline || !ray_results || !s_tlas_ring[view_ring]) {
            fprintf(stderr, "deformed-geometry ray test setup failed: %s\n", ray_error.localizedDescription.UTF8String);
            return 1;
        }
        id<MTLComputeCommandEncoder> ray_encoder = [view_cmd computeCommandEncoder];
        [ray_encoder setComputePipelineState:ray_pipeline];
        [ray_encoder setAccelerationStructure:s_tlas_ring[view_ring] atBufferIndex:0];
        [ray_encoder setBuffer:ray_results offset:0 atIndex:1];
        for (id<MTLAccelerationStructure> blas in s_ring_retained_blas[view_ring])
            [ray_encoder useResource:blas usage:MTLResourceUsageRead];
        [ray_encoder dispatchThreads:MTLSizeMake(2, 1, 1) threadsPerThreadgroup:MTLSizeMake(2, 1, 1)];
        [ray_encoder endEncoding];
        [view_cmd commit];
        [view_cmd waitUntilCompleted];
        if (view_cmd.status != MTLCommandBufferStatusCompleted) {
            fprintf(stderr, "view-space geometry GPU work failed\n");
            return 1;
        }
        const uint32_t *hits = (const uint32_t *)ray_results.contents;
        if (hits[0] != 1 || hits[1] != 0) {
            fprintf(stderr, "deformed geometry ray mismatch: expected hit/miss, got %u/%u\n", hits[0], hits[1]);
            return 1;
        }
        printf("deformed geometry GPU rays: hit=%u miss=%u\n", hits[0], hits[1]);
        printf("40 repeated instances share a BLAS; a distinct mesh builds; discarded work is rescheduled\n");
        return 0;
    }
}
