/* Include the implementation so this integration test can check its per-frame
 * cache state without adding test-only entry points to the renderer API. */
#include "../src/nv2a_metal_rt.mm"
extern "C" {
#include "nv2a_vsh_interp.h"
#include "nv2a_vsh_msl.h"
}
#include "../src/nv2a_rt_vsh_geometry.h"

@interface FailingASCommandBuffer : NSObject
@end
@implementation FailingASCommandBuffer
- (id<MTLAccelerationStructureCommandEncoder>)accelerationStructureCommandEncoder { return nil; }
@end

@interface SimulatedStatusCommandBuffer : NSObject
@property(nonatomic) MTLCommandBufferStatus status;
@end
@implementation SimulatedStatusCommandBuffer
@end

@interface FailingComputeCommandBuffer : NSObject
@property(nonatomic, strong) id<MTLCommandBuffer> underlying;
@end
@implementation FailingComputeCommandBuffer
- (id<MTLAccelerationStructureCommandEncoder>)accelerationStructureCommandEncoder
{
    return [self.underlying accelerationStructureCommandEncoder];
}
- (id<MTLComputeCommandEncoder>)computeCommandEncoder { return nil; }
- (MTLCommandBufferStatus)status { return self.underlying.status; }
- (void)waitUntilCompleted { [self.underlying waitUntilCompleted]; }
@end

@interface FailSecondTextureDevice : NSObject
@property(nonatomic, strong) id<MTLDevice> underlying;
@property(nonatomic) unsigned calls;
@end
@implementation FailSecondTextureDevice
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)descriptor
{
    self.calls++;
    return self.calls == 2 ? nil : [self.underlying newTextureWithDescriptor:descriptor];
}
@end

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
    simd_float4 ui_params;
};
static_assert(offsetof(TestUniforms, attrs) == 3152 &&
              offsetof(TestUniforms, ui_params) == 3664 && sizeof(TestUniforms) == 3680,
              "shader test uniform layout mismatch");

/* The eight instructions were observed on Diner alpha-test draw candidates.
 * Compare the interpreter's material varyings with the actual generated MSL,
 * without assuming that raw vertex attribute 6 is already a texture UV. */
static bool test_diner_alpha_varyings(id<MTLDevice> device, id<MTLCommandQueue> queue)
{
    const uint32_t words[8][4] = {
        {0,0x00e0601b,0x3c361000,0x21b00000}, {0,0x00e0001b,0x0c361000,0x28b00000},
        {0,0x06e0201b,0x1c3613fe,0xd4b80000}, {0,0x00e0401b,0x2c361000,0x22b00000},
        {0,0x02014000,0x0800106e,0xb0a0f81c}, {0,0x0057c01b,0xb437d800,0x20b0f800},
        {0,0x02000c00,0x0800106d,0xa0b0f84c}, {0,0x0097e01a,0xc400286b,0xf0b0e801}
    };
    for (unsigned i = 0; i < 8; i++) nv2a_vsh_set_instruction(i, words[i]);
    nv2a_vsh_set_start_slot(0);
    TestUniforms u = {};
    for (unsigned i = 0; i < 192; i++) {
        u.c[i] = simd_make_float4(0.01f * (i + 1), 0.02f * (i + 1),
                                  0.03f * (i + 1), 1.0f);
        nv2a_vsh_set_constant(i, (const float *)&u.c[i]);
    }
    u.surface_size = simd_make_float2(640, 480);
    u.aa_scale = simd_make_float2(1, 1);
    u.ui_params = simd_make_float4(1, 0, 0, 0);
    u.tex_scale[0] = simd_make_float2(0.25f, 0.125f);
    const float vertices[3][8] = {
        {1,2,3,1, 0.2f,0.4f,0.6f,1},
        {-2,4,6,1, 0.8f,0.1f,0.3f,0.5f},
        {3,-1,5,1, 0.0f,1.0f,0.9f,2}
    };
    Nv2aRtVshInput attrs[16] = {};
    for (unsigned i : {0u, 6u}) {
        attrs[i].base = (const uint8_t *)vertices;
        attrs[i].length = sizeof vertices;
        attrs[i].offset = i ? 4 * sizeof(float) : 0;
        attrs[i].stride = sizeof vertices[0]; attrs[i].type = 2; attrs[i].size = 4;
        u.attrs[i].offset = (uint32_t)attrs[i].offset;
        u.attrs[i].stride = attrs[i].stride; u.attrs[i].type = 2; u.attrs[i].size = 4;
    }
    const float scale[2] = {0.25f, 0.125f};
    Nv2aRtAlphaVarying values[3] = {};
    if (!nv2a_rt_vsh_alpha_varyings(attrs, 0x41, 3, scale, values, nv2a_vsh_run)) return false;
    attrs[6].length -= 1;
    if (nv2a_rt_vsh_alpha_varyings(attrs, 0x41, 3, scale, values, nv2a_vsh_run)) return false;
    attrs[6].length = sizeof vertices;
    if (!nv2a_rt_vsh_alpha_varyings(attrs, 0x41, 3, scale, values, nv2a_vsh_run)) return false;
    if (fabsf(values[0].s - 0.05f) > 1e-6f || fabsf(values[0].t - 0.05f) > 1e-6f ||
        fabsf(values[0].q - 1.0f) > 1e-6f || fabsf(values[1].s - 0.2f) > 1e-6f ||
        fabsf(values[1].t - 0.0125f) > 1e-6f || fabsf(values[1].q - 0.5f) > 1e-6f ||
        fabsf(values[1].diffuse_alpha - 1.0f) > 1e-6f) return false;
    const float invalid_scale[2] = {NAN, 1};
    if (nv2a_rt_vsh_alpha_varyings(attrs, 0x41, 3, invalid_scale, values, nv2a_vsh_run)) return false;
    Nv2aVshProgramInfo program;
    if (!nv2a_vsh_get_program(&program) || program.hash != 0xcacfe14ee2ceaf61ull) return false;
    char *emitted = nv2a_vsh_emit_msl(&program);
    if (!emitted) return false;
    NSString *shader = [NSString stringWithUTF8String:emitted];
    free(emitted);
    NSString *signature = @"vertex VertexOut vsh_main(uint vid [[vertex_id]],\n"
                           "                          constant VshUniforms &u [[buffer(0)]],\n"
                           "                          device const uint8_t *vbo [[buffer(1)]])";
    if ([shader rangeOfString:signature].location == NSNotFound) return false;
    shader = [shader stringByReplacingOccurrencesOfString:signature withString:
        @"static inline VertexOut vsh_main(uint vid, constant VshUniforms &u, device const uint8_t *vbo)"];
    shader = [shader stringByAppendingString:
        @"\nkernel void probe_alpha(constant VshUniforms &u [[buffer(0)]], device const uint8_t *vbo [[buffer(1)]], "
         "device float4 *out [[buffer(2)]], uint i [[thread_position_in_grid]]) { "
         "VertexOut v = vsh_main(i,u,vbo); out[i] = float4(v.uvq.xyz,v.diffuse_rgba.a); }\n"];
    NSError *error = nil;
    id<MTLLibrary> lib = [device newLibraryWithSource:shader options:nil error:&error];
    id<MTLComputePipelineState> pipeline = lib ? [device newComputePipelineStateWithFunction:
        [lib newFunctionWithName:@"probe_alpha"] error:&error] : nil;
    id<MTLBuffer> input = [device newBufferWithBytes:vertices length:sizeof vertices options:MTLResourceStorageModeShared];
    id<MTLBuffer> output = [device newBufferWithLength:3 * sizeof(simd_float4) options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    if (!pipeline || !input || !output || !cmd) {
        fprintf(stderr, "alpha varying probe setup failed: %s\n", error.localizedDescription.UTF8String);
        return false;
    }
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    [enc setComputePipelineState:pipeline]; [enc setBytes:&u length:sizeof u atIndex:0];
    [enc setBuffer:input offset:0 atIndex:1]; [enc setBuffer:output offset:0 atIndex:2];
    [enc dispatchThreads:MTLSizeMake(3,1,1) threadsPerThreadgroup:MTLSizeMake(3,1,1)];
    [enc endEncoding]; [cmd commit]; [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) return false;
    const simd_float4 *gpu = (const simd_float4 *)output.contents;
    for (unsigned i = 0; i < 3; i++) {
        const float cpu[] = {values[i].s, values[i].t, values[i].q, values[i].diffuse_alpha};
        for (unsigned j = 0; j < 4; j++)
            if (!isfinite(gpu[i][j]) || fabsf(cpu[j] - gpu[i][j]) > 1e-5f) {
                fprintf(stderr, "Diner alpha varying mismatch vertex=%u component=%u cpu=%g gpu=%g\n",
                        i, j, cpu[j], gpu[i][j]);
                return false;
            }
    }
    printf("Diner alpha varyings: first=(%g,%g,%g,%g), second=(%g,%g,%g,%g)\n",
           values[0].s, values[0].t, values[0].q, values[0].diffuse_alpha,
           values[1].s, values[1].t, values[1].q, values[1].diffuse_alpha);
    return true;
}

int main()
{
    @autoreleasepool {
        simd_float3 direction = simd_make_float3(9, 9, 9);
        float distance = 9;
        if (!rt_parse_diag_ray("0, -3, 4, 500", &direction, &distance) ||
            fabsf(direction.y + 0.6f) > 1e-6f || fabsf(direction.z - 0.8f) > 1e-6f ||
            distance != 500 || rt_parse_diag_ray("0,0,0,500", &direction, &distance) ||
            rt_parse_diag_ray("nan,1,0,500", &direction, &distance) ||
            rt_parse_diag_ray("0,1,0,500junk", &direction, &distance) ||
            rt_parse_diag_ray("0,1,0,4", &direction, &distance) ||
            rt_parse_diag_ray("0,1,0,12001", &direction, &distance) ||
            fabsf(direction.y + 0.6f) > 1e-6f || distance != 500) {
            fprintf(stderr, "invalid diagnostic ray parsing or output mutation\n");
            return 1;
        }
        if (rt_diag_primary_mask(4, "1") != 2 || rt_diag_primary_mask(3, "1") != 2 ||
            rt_diag_primary_mask(6, "1") != 2 || rt_diag_primary_mask(7, "1") != 2 ||
            rt_diag_primary_mask(8, "1") != 2 || rt_diag_primary_mask(9, "1") != 2 ||
            rt_diag_primary_mask(0, "1") != 0 || rt_diag_primary_mask(5, "1") != 0 ||
            rt_diag_primary_mask(4, "0") != 0 || rt_diag_primary_mask(4, NULL) != 0) {
            fprintf(stderr, "diagnostic-only geometry mask leaked into another mode\n");
            return 1;
        }
        if (!rt_parse_diag_range(" 1000 ", &distance) || distance != 1000 ||
            rt_parse_diag_range("nan", &distance) || rt_parse_diag_range("1000x", &distance) ||
            rt_parse_diag_range("4", &distance) || rt_parse_diag_range("12001", &distance) ||
            distance != 1000) {
            fprintf(stderr, "invalid diagnostic ray range or output mutation\n");
            return 1;
        }
        if (rt_diag_build_budget(NULL) != 32 || rt_diag_build_budget("64") != 64 ||
            rt_diag_build_budget("0") != 32 || rt_diag_build_budget("65") != 32 ||
            rt_diag_build_budget("32x") != 32) {
            fprintf(stderr, "invalid diagnostic build budget parsing\n");
            return 1;
        }
        bool had_small_meshes = getenv("RECOMP_RT_DIAG_SMALL_MESHES") != NULL;
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1);
        setenv("RECOMP_RT_TRACE_DIAG", "9", 1);
        if (nv2a_metal_rt_alpha_diag_enabled()) return 1;
        setenv("RECOMP_RT_TRACE_DIAG", "5", 1);
        if (!nv2a_metal_rt_alpha_diag_enabled()) return 1;
        setenv("RECOMP_RT_DIAG_SMALL_AB", "1", 1);
        setenv("RECOMP_RT_DIAG_SMALL_MESHES", "1", 1);
        if (nv2a_metal_rt_alpha_diag_enabled()) return 1;
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB");
        unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_SMALL_AB");
        unsetenv("RECOMP_RT_DIAG_SMALL_MESHES");
        if (had_small_meshes) setenv("RECOMP_RT_DIAG_SMALL_MESHES", "1", 1);
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device || !device.supportsRaytracing) return 77;
        setenv("RECOMP_RT_DIAG_ALPHA_SHADOW", "1", 1);
        if (!nv2a_metal_rt_init(device) || !s_alpha_shadow_pso) return 1;

        /* A partial allocation must not publish a pair, and must be retried. */
        FailSecondTextureDevice *texture_failure = [FailSecondTextureDevice new];
        texture_failure.underlying = device;
        s_rt_device = (id<MTLDevice>)(id)texture_failure;
        int allocated = nv2a_metal_prepare_mask_pair(s_rt_device, 8, 8, 0,
                                                      &s_raw_mask_ring[0], &s_out_mask_ring[0]);
        s_rt_device = device;
        if (allocated || s_raw_mask_ring[0] || s_out_mask_ring[0]) {
            fprintf(stderr, "failed to exercise a partial mask allocation\n");
            return 1;
        }
        if (!nv2a_metal_prepare_mask_pair(s_rt_device, 8, 8, 0,
                                           &s_raw_mask_ring[0], &s_out_mask_ring[0]) ||
            !s_raw_mask_ring[0] || !s_out_mask_ring[0]) {
            fprintf(stderr, "partial mask allocation was not retried\n");
            return 1;
        }
        id<MTLTexture> old_raw = s_raw_mask_ring[0], old_out = s_out_mask_ring[0];
        texture_failure.calls = 0;
        if (nv2a_metal_prepare_mask_pair((id<MTLDevice>)(id)texture_failure, 16, 16, 0,
                                          &s_raw_mask_ring[0], &s_out_mask_ring[0]) ||
            s_raw_mask_ring[0] != old_raw || s_out_mask_ring[0] != old_out) {
            fprintf(stderr, "failed resize changed a published mask pair\n");
            return 1;
        }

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

        constants[42 * 4 + 2] = 100;
        constants[191 * 4] = NAN;
        nv2a_metal_rt_record_light(constants, 42, 640, 480);
        constants[191 * 4] = 320;
        constants[191 * 4 + 1] = NAN;
        nv2a_metal_rt_record_light(constants, 42, 640, 480);
        constants[191 * 4 + 1] = 240;
        if (s_frame_light_count != 0) {
            fprintf(stderr, "non-finite viewport admitted a scene light\n");
            return 1;
        }
        nv2a_metal_rt_record_light(constants, 42, 640, 480);
        if (s_frame_light_count != 1) {
            fprintf(stderr, "valid scene light was rejected\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();

        if (getenv("RECOMP_RT_DIAG_SMALL_MESHES")) {
            for (unsigned i = 0; i < RT_DEFAULT_NEW_BLAS_PER_FRAME; i++)
                s_pending_builds[i].blas_slot = i + 1;
            s_pending_build_count = RT_DEFAULT_NEW_BLAS_PER_FRAME;
            uint64_t small_before = s_rt_small_build_drops;
            uint64_t large_before = s_rt_large_build_drops;
            if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 2, 0x2222,
                                           constants, 640, 480) ||
                s_rt_small_build_drops != small_before + 1 ||
                s_rt_large_build_drops != large_before) {
                fprintf(stderr, "small-mesh build-limit rejection was misclassified\n");
                return 1;
            }
            nv2a_metal_rt_reset_frame();
        }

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
        /* A unit-length row can still be sheared. It must not replace an
         * orthogonal basis chosen from an earlier mesh as the light basis. */
        uint16_t shear_indices[27];
        for (unsigned i = 0; i < 27; i++) shear_indices[i] = i % 3;
        id<MTLBuffer> shear_ibo = [device newBufferWithBytes:shear_indices length:sizeof shear_indices
                                                   options:MTLResourceStorageModeShared];
        if (!shear_ibo || !nv2a_metal_rt_record_draw(vbo, 0, 12, 3, shear_ibo, 0, 8,
                                                      0x2000, constants, 640, 480)) return 1;
        float shear_constants[192 * 4];
        memcpy(shear_constants, constants, sizeof shear_constants);
        shear_constants[5 * 4] = 0.6f; shear_constants[5 * 4 + 1] = 0.8f;
        shear_constants[1 * 4] = 60.0f; shear_constants[1 * 4 + 1] = 80.0f;
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, shear_ibo, 0, 9,
                                       0x2001, shear_constants, 640, 480) ||
            s_cam_best_tris != 8 || fabsf(s_cam_world_rot_row1.x) > 1e-6f ||
            fabsf(s_cam_world_rot_row1.y - 1.0f) > 1e-6f) {
            fprintf(stderr, "sheared unit-length rows replaced the light basis\n");
            return 1;
        }
        if (simd_length(rt_fallback_light_view()) < 0.99f) {
            fprintf(stderr, "current rigid basis did not produce a light direction\n");
            return 1;
        }
        unsigned fixture_slot0 = s_frame_insts[0].blas_slot;
        unsigned fixture_slot1 = s_frame_insts[1].blas_slot;
        nv2a_metal_rt_reset_frame();
        if (simd_length(rt_fallback_light_view()) != 0.0f) {
            fprintf(stderr, "previous frame's light basis leaked across reset\n");
            return 1;
        }
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, shear_ibo, 0, 9,
                                       0x2001, shear_constants, 640, 480) ||
            !s_has_camera || s_cam_best_tris || simd_length(rt_fallback_light_view()) != 0.0f) {
            fprintf(stderr, "non-rigid-only frame reused a previous light basis\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        /* These two pending builds are deliberately never submitted. Keep the
         * following build-budget fixture independent of their cache entries. */
        s_blas_cache[fixture_slot0].valid = 0;
        s_blas_cache[fixture_slot1].valid = 0;
        for (unsigned i = 0; i < RT_DEFAULT_NEW_BLAS_PER_FRAME; i++)
            s_pending_builds[i].blas_slot = i + 1;
        s_pending_build_count = RT_DEFAULT_NEW_BLAS_PER_FRAME;
        uint64_t drops_before = s_rt_build_limit_drops;
        uint64_t deform_drops_before = s_rt_deform_build_limit_drops;
        uint64_t large_drops_before = s_rt_large_build_drops;
        uint64_t small_drops_before = s_rt_small_build_drops;
        if (nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1111, constants, 640, 480) ||
            s_has_camera || s_frame_inst_count || s_rt_build_limit_drops != drops_before + 1 ||
            s_rt_large_build_drops != large_drops_before + 1 ||
            s_rt_small_build_drops != small_drops_before ||
            s_rt_deform_build_limit_drops != deform_drops_before) {
            fprintf(stderr, "a draw rejected by the build limit changed frame state\n");
            return 1;
        }
        if (nv2a_metal_rt_record_view_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1112, constants, 640, 480) ||
            s_rt_deform_build_limit_drops != deform_drops_before + 1) {
            fprintf(stderr, "deformed draw build-limit counter was incorrect\n");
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
        if (!nv2a_metal_rt_record_packed_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x100c,
                                              constants, 640, 480) ||
            s_frame_inst_count != 1 || s_frame_insts[0].ray_mask != 4u ||
            s_frame_insts[0].xform.columns[3].x != 2 ||
            s_frame_insts[0].xform.columns[3].y != -3 ||
            s_frame_insts[0].xform.columns[3].z != 4) {
            fprintf(stderr, "packed rigid instance mask or transform is wrong\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        constants[4 * 4 + 3] = constants[5 * 4 + 3] = constants[6 * 4 + 3] = 0;
        constants[0 * 4 + 3] = constants[1 * 4 + 3] = constants[3 * 4 + 3] = 0;

        uint64_t hits_before_pending = s_rt_blas_hits;
        uint64_t reuses_before_pending = s_rt_pending_reuses;
        for (unsigned i = 0; i < 40; i++)
            if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1234, constants, 640, 480)) {
                fprintf(stderr, "valid draw was not reported as recorded\n");
                return 1;
            }
        if (s_pending_build_count != 1 || s_frame_inst_count != 40 ||
            s_rt_blas_hits != hits_before_pending || s_rt_pending_reuses != reuses_before_pending + 39) {
            fprintf(stderr, "repeated mesh: builds=%u instances=%u cache_hits=%llu pending_reuses=%llu\n",
                    s_pending_build_count, s_frame_inst_count,
                    (unsigned long long)(s_rt_blas_hits - hits_before_pending),
                    (unsigned long long)(s_rt_pending_reuses - reuses_before_pending));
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
        Nv2aRtFrameStats frame_stats = {};
        nv2a_metal_rt_get_frame_stats(&frame_stats);
        if (!frame_stats.frame || frame_stats.instances != 41 || frame_stats.pending_builds != 2 ||
            frame_stats.deform_pending_builds != 0 ||
            frame_stats.build_drops || frame_stats.staging_drops || frame_stats.instance_drops ||
            frame_stats.deform_build_drops) {
            fprintf(stderr, "encoded-frame geometry counters were incorrect\n");
            return 1;
        }
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.status != MTLCommandBufferStatusCompleted || s_rt_blas_builds != 2) {
            fprintf(stderr, "shared BLAS GPU work failed or built %llu structures\n",
                    (unsigned long long)s_rt_blas_builds);
            return 1;
        }
        uint64_t hits_before_reuse = s_rt_blas_hits;
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1234, constants, 640, 480) ||
            s_pending_build_count != 0 || s_rt_blas_hits != hits_before_reuse + 1) {
            fprintf(stderr, "successfully built BLAS was not reused\n");
            return 1;
        }
        /* A GPU error discovered after submission must invalidate only the
         * resources built by that command, not a newer object in a reused slot. */
        unsigned first_slot = s_frame_insts[0].blas_slot;
        unsigned second_slot = RT_BLAS_CACHE_SLOTS;
        for (unsigned i = 0; i < RT_BLAS_CACHE_SLOTS; i++)
            if (i != first_slot && s_blas_cache[i].valid && s_blas_cache[i].blas) {
                second_slot = i;
                break;
            }
        if (second_slot == RT_BLAS_CACHE_SLOTS) return 1;
        id<MTLAccelerationStructure> first_object = s_blas_cache[first_slot].blas;
        id<MTLAccelerationStructure> second_object = s_blas_cache[second_slot].blas;
        unsigned fake_ring = (s_ring_idx + 1u) % RT_RING_SLOTS;
        if (s_ring_cmd[fake_ring] || s_ring_build_count[fake_ring]) return 1;
        SimulatedStatusCommandBuffer *status_cmd = [SimulatedStatusCommandBuffer new];
        status_cmd.status = MTLCommandBufferStatusScheduled;
        s_ring_cmd[fake_ring] = (id<MTLCommandBuffer>)(id)status_cmd;
        s_ring_build_count[fake_ring] = 2;
        s_ring_builds[fake_ring][0] = {first_slot, first_object};
        s_ring_builds[fake_ring][1] = {second_slot, second_object};
        s_blas_cache[second_slot].blas = first_object; /* newer replacement */
        rt_poll_build_results();
        if (!s_blas_cache[first_slot].valid || s_ring_build_count[fake_ring] != 2) {
            fprintf(stderr, "an unfinished GPU build was invalidated\n");
            return 1;
        }
        status_cmd.status = MTLCommandBufferStatusError;
        rt_poll_build_results();
        if (s_blas_cache[first_slot].valid || s_blas_cache[first_slot].blas ||
            !s_blas_cache[second_slot].valid || s_blas_cache[second_slot].blas != first_object ||
            s_frame_insts[0].blas_slot != RT_BLAS_CACHE_SLOTS || s_has_camera ||
            s_ring_build_count[fake_ring] != 0) {
            fprintf(stderr, "failed GPU build or newer cache replacement handled incorrectly\n");
            return 1;
        }
        s_blas_cache[second_slot].blas = second_object;
        /* A later valid draw may reuse the vacated slot. The earlier invalid
         * instance must be skipped rather than pointing at that new mesh. */
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x4321, constants, 640, 480))
            return 1;
        id<MTLCommandBuffer> after_error = [queue commandBuffer];
        if (!after_error || !nv2a_metal_rt_encode_shadows(after_error, depth, 8, 8)) {
            fprintf(stderr, "valid frame with an invalidated instance did not encode\n");
            return 1;
        }
        [after_error commit];
        [after_error waitUntilCompleted];
        if (after_error.status != MTLCommandBufferStatusCompleted) {
            fprintf(stderr, "frame with an invalidated instance failed on GPU\n");
            return 1;
        }
        unsigned saved_ring = s_ring_idx;
        int saved_ready = s_ring_ready;
        s_ring_idx = fake_ring;
        s_ring_ready = 0;
        status_cmd.status = MTLCommandBufferStatusNotEnqueued;
        if (ensure_ring_slot_free() || s_ring_cmd[fake_ring] != (id<MTLCommandBuffer>)(id)status_cmd) {
            fprintf(stderr, "uncommitted command buffer ring was reused\n");
            return 1;
        }
        s_ring_cmd[fake_ring] = nil;
        s_ring_idx = saved_ring;
        s_ring_ready = saved_ready;
        nv2a_metal_rt_reset_frame();
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x1234, constants, 640, 480) ||
            s_pending_build_count != 1) {
            fprintf(stderr, "failed GPU build was not rescheduled\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        /* Force the real encoder-creation failure after the pending BLAS has
         * been allocated, then verify the same mesh is queued again. */
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5679, constants, 640, 480) ||
            s_pending_build_count != 1) return 1;
        unsigned failed_slot = s_pending_builds[0].blas_slot;
        id<MTLCommandBuffer> failing_cmd = (id<MTLCommandBuffer>)(id)[FailingASCommandBuffer new];
        if (nv2a_metal_rt_encode_shadows(failing_cmd, depth, 8, 8) ||
            s_blas_cache[failed_slot].valid || s_blas_cache[failed_slot].blas || s_pending_build_count) {
            fprintf(stderr, "encoder-creation failure retained an unbuilt BLAS\n");
            return 1;
        }
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5679, constants, 640, 480) ||
            s_pending_build_count != 1) {
            fprintf(stderr, "mesh was not rescheduled after encoder failure\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        /* A compute-encoder failure follows encoded AS work. It must publish
         * no mask, discard the cache entry, and retain its ring until done. */
        if (!nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5680, constants, 640, 480) ||
            s_pending_build_count != 1) return 1;
        unsigned compute_failed_slot = s_pending_builds[0].blas_slot;
        unsigned failed_ring = s_ring_idx;
        id<MTLCommandBuffer> underlying = [queue commandBuffer];
        FailingComputeCommandBuffer *proxy = [FailingComputeCommandBuffer new];
        proxy.underlying = underlying;
        if (!underlying || nv2a_metal_rt_encode_shadows((id<MTLCommandBuffer>)(id)proxy, depth, 8, 8) ||
            s_blas_cache[compute_failed_slot].valid || s_blas_cache[compute_failed_slot].blas ||
            s_ring_cmd[failed_ring] != (id<MTLCommandBuffer>)(id)proxy ||
            s_ring_idx != (failed_ring + 1u) % RT_RING_SLOTS) {
            fprintf(stderr, "compute-encoder failure published or retained invalid state\n");
            return 1;
        }
        [underlying commit];
        [underlying waitUntilCompleted];
        if (underlying.status != MTLCommandBufferStatusCompleted) {
            fprintf(stderr, "retained acceleration-structure work failed\n");
            return 1;
        }
        /* A discarded frame never submitted its build. The next frame must
         * schedule that still-unbuilt mesh again. */
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5678, constants, 640, 480);
        if (s_pending_build_count != 1) return 1;
        unsigned abandoned_slot = s_pending_builds[0].blas_slot;
        id<MTLAccelerationStructure> allocated_sentinel = nil;
        for (unsigned i = 0; i < RT_BLAS_CACHE_SLOTS; i++)
            if (i != abandoned_slot && s_blas_cache[i].blas) {
                allocated_sentinel = s_blas_cache[i].blas;
                break;
            }
        if (!allocated_sentinel) return 1;
        /* Model an allocation followed by an early encode failure. The
         * allocated object must never be mistaken for a completed build. */
        s_blas_cache[abandoned_slot].blas = allocated_sentinel;
        nv2a_metal_rt_reset_frame();
        if (s_blas_cache[abandoned_slot].blas || s_blas_cache[abandoned_slot].valid) {
            fprintf(stderr, "discarded allocated BLAS remained in cache\n");
            return 1;
        }
        nv2a_metal_rt_record_draw(vbo, 0, 12, 3, ibo, 0, 8, 0x5678, constants, 640, 480);
        if (s_pending_build_count != 1 || s_frame_inst_count != 1) {
            fprintf(stderr, "discarded build was not rescheduled\n");
            return 1;
        }
        nv2a_metal_rt_reset_frame();
        /* Synthetic deformation and the Xbox viewport epilogue. This exercises
         * the same pull/interpreter/unprojection helper used by the opt-in path. */
        uint32_t ins[4][4] = {};
        ins[0][1] = 1u << 21; source(ins[0], 0, 2, 0, 0x1b);
        ins[0][3] |= (15u << 12) | (1u << 11);
        ins[1][1] = (3u << 21) | (4u << 9);
        source(ins[1], 0, 1, 12, 0x1b); source(ins[1], 2, 2, 0, 0x1b);
        ins[1][3] |= (15u << 12) | (1u << 11);
        ins[2][1] = (3u << 25) | (2u << 21) | (190u << 13);
        source(ins[2], 0, 1, 12, 0x1b); source(ins[2], 1, 3, 0, 0x1b);
        source(ins[2], 2, 1, 12, 0xff);
        ins[2][3] |= (8u << 16) | (15u << 12) | (1u << 11);
        ins[3][1] = (4u << 21) | (191u << 13);
        source(ins[3], 0, 1, 12, 0x1b); source(ins[3], 1, 1, 1, 0);
        source(ins[3], 2, 3, 0, 0x1b);
        ins[3][3] |= (14u << 12) | (1u << 11) | 1u;
        for (unsigned i = 0; i < 4; i++) nv2a_vsh_set_instruction(i, ins[i]);
        nv2a_vsh_set_start_slot(0);
        constants[190 * 4 + 0] = 2;
        constants[190 * 4 + 1] = -3;
        constants[190 * 4 + 2] = 4;
        nv2a_vsh_set_constant(190, constants + 190 * 4);
        nv2a_vsh_set_constant(191, constants + 191 * 4);
        const float clip_vertices[] = {200,300,10,10, 300,300,10,10, 200,400,10,10};
        Nv2aRtVshInput attrs[16] = {};
        attrs[0].base = (const uint8_t *)clip_vertices;
        attrs[0].length = sizeof clip_vertices;
        attrs[0].stride = 16; attrs[0].size = 4; attrs[0].type = 2;
        attrs[4].immediate[0] = 300; attrs[4].immediate[1] = 600;
        float deformed[9] = {};
        attrs[0].length = sizeof clip_vertices - 4;
        if (nv2a_rt_vsh_deform(attrs, 0x11, 3, constants, deformed, nv2a_vsh_run)) {
            fprintf(stderr, "truncated deformed-vertex stream was accepted\n");
            return 1;
        }
        attrs[0].length = sizeof clip_vertices;
        constants[190 * 4 + 3] = 0;
        if (nv2a_rt_vsh_deform(attrs, 0x11, 3, constants, deformed, nv2a_vsh_run)) {
            fprintf(stderr, "invalid viewport was accepted\n");
            return 1;
        }
        constants[190 * 4 + 3] = 3355;
        if (!nv2a_rt_vsh_deform(attrs, 0x11, 3, constants, deformed, nv2a_vsh_run) ||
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
        uniforms.ui_params = simd_make_float4(1, 0, 0, 0);
        uniforms.attrs[0].stride = 16; uniforms.attrs[0].size = 4; uniforms.attrs[0].type = 2;
        uniforms.attrs[4].immediate = simd_make_float4(300, 600, 0, 0);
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
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1);
        if (!view_cmd || !nv2a_metal_rt_encode_shadows(view_cmd, depth, 8, 8)) return 1;
        Nv2aRtFrameStats view_stats = {};
        nv2a_metal_rt_get_frame_stats(&view_stats);
        if (view_stats.pending_builds != 1 || view_stats.deform_pending_builds != 1) {
            fprintf(stderr, "view-space build was not counted in frame statistics\n");
            return 1;
        }
        if (!nv2a_metal_rt_reference_mask()) {
            fprintf(stderr, "same-frame static reference mask missing\n");
            return 1;
        }
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB");
        NSString *ray_source = @"#include <metal_stdlib>\n#include <metal_raytracing>\n"
            "using namespace metal; using namespace metal::raytracing;\n"
            "kernel void check(instance_acceleration_structure scene [[buffer(0)]], "
            "device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]]) { "
            "ray r; r.origin = i < 2 ? float3(5.2,9.2,0) : float3(105.2,9.2,0); "
            "r.direction = float3(0,0,1); r.min_distance = 0.1; r.max_distance = 20; "
            "intersector<triangle_data,instancing> is; "
            "is.assume_geometry_type(geometry_type::triangle); "
            "is.force_opacity(forced_opacity::opaque); "
            "uint mask = i == 1 ? 1u : 0xffu; "
            "out[i] = is.intersect(r,scene,mask).type == intersection_type::none ? 0 : 1; }";
        MTLCompileOptions *ray_options = [MTLCompileOptions new];
        ray_options.languageVersion = MTLLanguageVersion3_1;
        NSError *ray_error = nil;
        id<MTLLibrary> ray_lib = [device newLibraryWithSource:ray_source options:ray_options error:&ray_error];
        id<MTLComputePipelineState> ray_pipeline = ray_lib ?
            [device newComputePipelineStateWithFunction:[ray_lib newFunctionWithName:@"check"] error:&ray_error] : nil;
        id<MTLBuffer> ray_results = [device newBufferWithLength:3 * sizeof(uint32_t)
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
        [ray_encoder dispatchThreads:MTLSizeMake(3, 1, 1) threadsPerThreadgroup:MTLSizeMake(3, 1, 1)];
        [ray_encoder endEncoding];
        [view_cmd commit];
        [view_cmd waitUntilCompleted];
        if (view_cmd.status != MTLCommandBufferStatusCompleted) {
            fprintf(stderr, "view-space geometry GPU work failed\n");
            return 1;
        }
        const uint32_t *hits = (const uint32_t *)ray_results.contents;
        if (hits[0] != 1 || hits[1] != 0 || hits[2] != 0) {
            fprintf(stderr, "deformed geometry ray mismatch: expected hit/masked miss/spatial miss, got %u/%u/%u\n",
                    hits[0], hits[1], hits[2]);
            return 1;
        }
        printf("deformed geometry GPU rays: hit=%u masked_miss=%u spatial_miss=%u\n", hits[0], hits[1], hits[2]);
        /* Animate the same guest mesh identity into a different position.
         * The content-based BLAS cache must rebuild, and GPU rays must see
         * the new position rather than the previous frame's geometry. */
        float *moved = (float *)deformed_vbo.contents;
        for (unsigned i = 0; i < 3; i++)
            moved[i * 3] += 100.0f;
        if (!nv2a_metal_rt_record_view_draw(deformed_vbo, 0, 12, 3, ibo, 0, 8, 0x7777,
                                            constants, 640, 480) || s_pending_build_count != 1) {
            fprintf(stderr, "animated geometry did not schedule a new BLAS\n");
            return 1;
        }
        unsigned moved_ring = s_ring_idx;
        id<MTLCommandBuffer> moved_cmd = [queue commandBuffer];
        if (!moved_cmd || !nv2a_metal_rt_encode_shadows(moved_cmd, depth, 8, 8) || !s_tlas_ring[moved_ring])
            return 1;
        id<MTLComputeCommandEncoder> moved_encoder = [moved_cmd computeCommandEncoder];
        [moved_encoder setComputePipelineState:ray_pipeline];
        [moved_encoder setAccelerationStructure:s_tlas_ring[moved_ring] atBufferIndex:0];
        [moved_encoder setBuffer:ray_results offset:0 atIndex:1];
        for (id<MTLAccelerationStructure> blas in s_ring_retained_blas[moved_ring])
            [moved_encoder useResource:blas usage:MTLResourceUsageRead];
        [moved_encoder dispatchThreads:MTLSizeMake(3, 1, 1) threadsPerThreadgroup:MTLSizeMake(3, 1, 1)];
        [moved_encoder endEncoding];
        [moved_cmd commit];
        [moved_cmd waitUntilCompleted];
        if (moved_cmd.status != MTLCommandBufferStatusCompleted || hits[0] != 0 || hits[1] != 0 || hits[2] != 1) {
            fprintf(stderr, "animated geometry stayed stale: old=%u masked=%u moved=%u\n",
                    hits[0], hits[1], hits[2]);
            return 1;
        }
        /* Same-frame alpha reference must exclude the tagged view-space
         * instance while the full camera ray sees it at the raster depth. */
        const float wide_triangle[] = {-20,-20,10, 20,-20,10, 0,20,10};
        id<MTLBuffer> wide_vbo = [device newBufferWithBytes:wide_triangle length:sizeof wide_triangle
                                                    options:MTLResourceStorageModeShared];
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1);
        setenv("RECOMP_RT_TRACE_DIAG", "5", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1);
        setenv("RECOMP_RT_DIAG_ALPHA_TRACE", "1", 1);
        /* An unrelated instance precedes both alpha instances; its zero mask
         * keeps the existing image assertion independent of this fixture. */
        if (!wide_vbo || !nv2a_metal_rt_record_view_draw(wide_vbo, 0, 12, 3, ibo, 0, 8,
                                                         0x9997, constants, 640, 480)) return 1;
        s_frame_insts[s_frame_inst_count - 1].ray_mask = 0;
        s_frame_insts[s_frame_inst_count] = RecordedInstance{};
        s_frame_insts[s_frame_inst_count++].blas_slot = RT_BLAS_CACHE_SLOTS;
        if (!nv2a_metal_rt_alpha_diag_enabled() || !wide_vbo ||
            !nv2a_metal_rt_record_alpha_draw(wide_vbo, 0, 12, 3, ibo, 0, 8, 0x9999,
                                             constants, 640, 480, 1)) return 1;
        Nv2aRtAlphaVarying alpha_values[3] = {{0.1f,0.2f,1,1}, {0.3f,0.4f,2,0.5f}, {0.5f,0.6f,3,0.75f}};
        id<MTLBuffer> alpha_indices = [device newBufferWithBytes:indices length:sizeof indices
                                                         options:MTLResourceStorageModeShared];
        id<MTLSamplerState> alpha_sampler = [device newSamplerStateWithDescriptor:[MTLSamplerDescriptor new]];
        MTLTextureDescriptor *alpha_tex_desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                                width:1 height:1 mipmapped:NO];
        alpha_tex_desc.storageMode = MTLStorageModeShared;
        alpha_tex_desc.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> alpha_texture = [device newTextureWithDescriptor:alpha_tex_desc];
        const uint8_t transparent[4] = {255,255,255,0};
        [alpha_texture replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:transparent bytesPerRow:4];
        if (!alpha_indices || !alpha_sampler || !alpha_texture || !s_alpha_camera_pso || !s_alpha_argument_encoder ||
            nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 256) ||
            !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 128)) {
            fprintf(stderr, "alpha material snapshot validation failed\n");
            return 1;
        }
        id<MTLBuffer> alpha_snapshot = s_frame_insts[s_frame_inst_count - 1].alpha_data;
        alpha_values[0].s = 9;
        ((uint16_t *)alpha_indices.contents)[0] = 2;
        float snap_s;
        uint16_t snap_index;
        memcpy(&snap_s, alpha_snapshot.contents, sizeof snap_s);
        memcpy(&snap_index, (const uint8_t *)alpha_snapshot.contents + sizeof alpha_values, sizeof snap_index);
        if (fabsf(snap_s - 0.1f) > 1e-6f || snap_index != 0 ||
            nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 128)) {
            fprintf(stderr, "alpha snapshot aliases input or accepts duplicate attachment\n");
            return 1;
        }
        unsigned first_alpha = s_frame_inst_count - 1;
        if (!nv2a_metal_rt_record_alpha_draw(wide_vbo, 0, 12, 3, ibo, 0, 8, 0x9999,
                                              constants, 640, 480, 1) ||
            nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 64)) {
            fprintf(stderr, "mismatched alpha indices were accepted\n");
            return 1;
        }
        ((uint16_t *)alpha_indices.contents)[0] = 0;
        if (!nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 64) ||
            s_frame_insts[first_alpha].blas_slot != s_frame_insts[s_frame_inst_count - 1].blas_slot ||
            s_frame_insts[first_alpha].alpha_data == s_frame_insts[s_frame_inst_count - 1].alpha_data ||
            s_frame_insts[first_alpha].alpha_ref != 128 || s_frame_insts[s_frame_inst_count - 1].alpha_ref != 64) {
            fprintf(stderr, "shared geometry did not retain independent alpha materials\n");
            return 1;
        }
        s_frame_insts[s_frame_inst_count - 1].xform.columns[3].x = 100;
        id<MTLCommandBuffer> ab_cmd = [queue commandBuffer];
        MTLRenderPassDescriptor *ab_pass = [MTLRenderPassDescriptor renderPassDescriptor];
        ab_pass.depthAttachment.texture = depth;
        ab_pass.depthAttachment.loadAction = MTLLoadActionClear;
        ab_pass.depthAttachment.storeAction = MTLStoreActionStore;
        ab_pass.depthAttachment.clearDepth = 10.0 * 3355.0 / 16777215.0;
        [[ab_cmd renderCommandEncoderWithDescriptor:ab_pass] endEncoding];
        unsigned alpha_ring = s_ring_idx;
        id<MTLTexture> full_mask = nv2a_metal_rt_encode_shadows(ab_cmd, depth, 8, 8);
        const RtAlphaInstance *material_map = (const RtAlphaInstance *)s_inst_alpha_buf[alpha_ring].contents;
        if (s_ring_retained_alpha[alpha_ring].count != 6 ||
            s_ring_retained_alpha[alpha_ring][0] != alpha_snapshot || !material_map ||
            material_map[0].resource_index != UINT32_MAX ||
            material_map[1].resource_index != 0 || material_map[1].alpha_ref != 128 ||
            material_map[2].resource_index != 1 || material_map[2].alpha_ref != 64 ||
            material_map[1].vertex_count != 3 || material_map[2].triangle_count != 8) {
            fprintf(stderr, "alpha resources or TLAS instance mapping did not survive frame reset\n");
            return 1;
        }
        id<MTLTexture> static_mask = nv2a_metal_rt_reference_mask();
        Nv2aRtFrameStats alpha_stats = {};
        nv2a_metal_rt_get_frame_stats(&alpha_stats);
        if (alpha_stats.alpha_tagged_instances != 2 || alpha_stats.alpha_snapshots != 2 || !alpha_stats.alpha_trace) {
            fprintf(stderr, "alpha instances or material snapshots were not counted\n");
            return 1;
        }
        unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB");
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB");
        unsetenv("RECOMP_RT_DIAG_ALPHA_TRACE");
        id<MTLBuffer> masks = [device newBufferWithLength:2048 options:MTLResourceStorageModeShared];
        if (!full_mask || !static_mask || !masks) return 1;
        NSError *map_error = nil;
        id<MTLLibrary> map_lib = [device newLibraryWithSource:
            @"#include <metal_stdlib>\nusing namespace metal;\n"
             "kernel void read_map(device const uint4 *map [[buffer(0)]], device uint4 *out [[buffer(1)]], "
             "uint i [[thread_position_in_grid]]) { out[i] = map[i]; }"
                                                      options:nil error:&map_error];
        id<MTLComputePipelineState> map_pipeline = map_lib ? [device newComputePipelineStateWithFunction:
            [map_lib newFunctionWithName:@"read_map"] error:&map_error] : nil;
        id<MTLBuffer> map_result = [device newBufferWithLength:3 * sizeof(RtAlphaInstance)
                                                       options:MTLResourceStorageModeShared];
        if (!map_pipeline || !map_result) return 1;
        id<MTLComputeCommandEncoder> map_encoder = [ab_cmd computeCommandEncoder];
        [map_encoder setComputePipelineState:map_pipeline];
        [map_encoder setBuffer:s_inst_alpha_buf[alpha_ring] offset:0 atIndex:0];
        [map_encoder setBuffer:map_result offset:0 atIndex:1];
        [map_encoder dispatchThreads:MTLSizeMake(3,1,1) threadsPerThreadgroup:MTLSizeMake(3,1,1)];
        [map_encoder endEncoding];
        id<MTLBlitCommandEncoder> mask_copy = [ab_cmd blitCommandEncoder];
        [mask_copy copyFromTexture:full_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                        sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
             destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [mask_copy copyFromTexture:static_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                        sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:1024
             destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [mask_copy endEncoding];
        [ab_cmd commit];
        [ab_cmd waitUntilCompleted];
        if (ab_cmd.status != MTLCommandBufferStatusCompleted) return 1;
        const RtAlphaInstance *gpu_map = (const RtAlphaInstance *)map_result.contents;
        if (gpu_map[0].resource_index != UINT32_MAX || gpu_map[1].resource_index != 0 ||
            gpu_map[2].resource_index != 1 || gpu_map[1].alpha_ref != 128 || gpu_map[2].alpha_ref != 64) {
            fprintf(stderr, "GPU saw incorrect alpha instance mapping\n");
            return 1;
        }
        const uint8_t *mask_bytes = (const uint8_t *)masks.contents;
        unsigned full_sample = mask_bytes[256 + 1], static_sample = mask_bytes[1024 + 256 + 1];
        if (full_sample != 128 || static_sample != 223) {
            fprintf(stderr, "alpha/opaque masks expected transparent miss/opaque hit, got %u/%u\n", full_sample, static_sample);
            return 1;
        }
        const uint8_t opaque[4] = {255,255,255,255};
        [alpha_texture replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:opaque bytesPerRow:4];
        for (unsigned i = 0; i < 3; i++) alpha_values[i].diffuse_alpha = 1;
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1);
        setenv("RECOMP_RT_TRACE_DIAG", "5", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1);
        setenv("RECOMP_RT_DIAG_ALPHA_TRACE", "1", 1);
        if (!nv2a_metal_rt_record_alpha_draw(wide_vbo, 0, 12, 3, ibo, 0, 8, 0x9999,
                                             constants, 640, 480, 1) ||
            !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 128)) return 1;
        id<MTLCommandBuffer> opaque_cmd = [queue commandBuffer];
        id<MTLTexture> opaque_mask = nv2a_metal_rt_encode_shadows(opaque_cmd, depth, 8, 8);
        if (!opaque_mask) return 1;
        id<MTLBlitCommandEncoder> opaque_copy = [opaque_cmd blitCommandEncoder];
        [opaque_copy copyFromTexture:opaque_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                         sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
              destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [opaque_copy endEncoding]; [opaque_cmd commit]; [opaque_cmd waitUntilCompleted];
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB"); unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB"); unsetenv("RECOMP_RT_DIAG_ALPHA_TRACE");
        if (opaque_cmd.status != MTLCommandBufferStatusCompleted || mask_bytes[256 + 1] != 223) {
            fprintf(stderr, "alpha camera rejected an opaque texel: %u\n", mask_bytes[256 + 1]);
            return 1;
        }
        [alpha_texture replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:transparent bytesPerRow:4];
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1); setenv("RECOMP_RT_TRACE_DIAG", "4", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1);
        if (!nv2a_metal_rt_alpha_diag_enabled() ||
            !nv2a_metal_rt_record_alpha_draw(wide_vbo, 0, 12, 3, ibo, 0, 8, 0x9999,
                                             constants, 640, 480, 1) ||
            !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 128)) return 1;
        id<MTLCommandBuffer> shadow_cmd = [queue commandBuffer];
        id<MTLTexture> alpha_shadow_mask = nv2a_metal_rt_encode_shadows(shadow_cmd, depth, 8, 8);
        id<MTLTexture> opaque_shadow_mask = nv2a_metal_rt_reference_mask();
        Nv2aRtFrameStats shadow_stats = {};
        nv2a_metal_rt_get_frame_stats(&shadow_stats);
        if (!alpha_shadow_mask || !opaque_shadow_mask || !shadow_stats.alpha_trace) return 1;
        id<MTLBlitCommandEncoder> shadow_copy = [shadow_cmd blitCommandEncoder];
        [shadow_copy copyFromTexture:alpha_shadow_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                          sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
               destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [shadow_copy copyFromTexture:opaque_shadow_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                          sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:1024
               destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [shadow_copy endEncoding]; [shadow_cmd commit]; [shadow_cmd waitUntilCompleted];
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB"); unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB"); unsetenv("RECOMP_RT_DIAG_ALPHA_SHADOW");
        if (shadow_cmd.status != MTLCommandBufferStatusCompleted ||
            mask_bytes[256 + 1] != 191 || mask_bytes[1024 + 256 + 1] != 223) {
            fprintf(stderr, "alpha shadow expected transparent miss/opaque hit, got %u/%u\n",
                    mask_bytes[256 + 1], mask_bytes[1024 + 256 + 1]);
            return 1;
        }
        [alpha_texture replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:opaque bytesPerRow:4];
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1); setenv("RECOMP_RT_TRACE_DIAG", "4", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1); setenv("RECOMP_RT_DIAG_ALPHA_SHADOW", "1", 1);
        if (!nv2a_metal_rt_record_alpha_draw(wide_vbo, 0, 12, 3, ibo, 0, 8, 0x9999,
                                             constants, 640, 480, 1) ||
            !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 128)) return 1;
        id<MTLCommandBuffer> opaque_shadow_cmd = [queue commandBuffer];
        id<MTLTexture> opaque_alpha_shadow = nv2a_metal_rt_encode_shadows(opaque_shadow_cmd, depth, 8, 8);
        if (!opaque_alpha_shadow) return 1;
        id<MTLBlitCommandEncoder> opaque_shadow_copy = [opaque_shadow_cmd blitCommandEncoder];
        [opaque_shadow_copy copyFromTexture:opaque_alpha_shadow sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                                sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
                     destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [opaque_shadow_copy endEncoding]; [opaque_shadow_cmd commit]; [opaque_shadow_cmd waitUntilCompleted];
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB"); unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB"); unsetenv("RECOMP_RT_DIAG_ALPHA_SHADOW");
        if (opaque_shadow_cmd.status != MTLCommandBufferStatusCompleted || mask_bytes[256 + 1] != 223) {
            fprintf(stderr, "alpha shadow rejected an opaque texel: %u\n", mask_bytes[256 + 1]);
            return 1;
        }
        /* Exercise the opt-in filtered path using a transparent occluder
         * between the depth surface and a front-facing local light. */
        const float foreground[] = {-20,-20,5, 20,-20,5, 0,20,5};
        id<MTLBuffer> foreground_vbo = [device newBufferWithBytes:foreground length:sizeof foreground
                                                          options:MTLResourceStorageModeShared];
        [alpha_texture replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:transparent bytesPerRow:4];
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1); setenv("RECOMP_RT_TRACE_DIAG", "0", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1); setenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW", "1", 1);
        if (!foreground_vbo || !nv2a_metal_rt_alpha_diag_enabled() ||
            !nv2a_metal_rt_record_alpha_draw(foreground_vbo, 0, 12, 3, ibo, 0, 8, 0x9988,
                                             constants, 640, 480, 1) ||
            !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8, alpha_texture, alpha_sampler, 128)) return 1;
        s_frame_lights[0].pos_view = simd_make_float3(0, 0, -10);
        s_frame_lights[0].hits = 1; s_frame_light_count = 1;
        id<MTLCommandBuffer> filtered_cmd = [queue commandBuffer];
        id<MTLTexture> filtered_alpha = nv2a_metal_rt_encode_shadows(filtered_cmd, depth, 8, 8);
        id<MTLTexture> filtered_opaque = nv2a_metal_rt_reference_mask();
        Nv2aRtFrameStats filtered_stats = {};
        nv2a_metal_rt_get_frame_stats(&filtered_stats);
        if (!filtered_alpha || !filtered_opaque || !filtered_stats.alpha_trace) return 1;
        id<MTLBlitCommandEncoder> filtered_copy = [filtered_cmd blitCommandEncoder];
        [filtered_copy copyFromTexture:filtered_alpha sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                           sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
                destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [filtered_copy copyFromTexture:filtered_opaque sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                           sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:1024
                destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [filtered_copy endEncoding]; [filtered_cmd commit]; [filtered_cmd waitUntilCompleted];
        if (filtered_cmd.status != MTLCommandBufferStatusCompleted || mask_bytes[256 + 1] < 250 ||
            mask_bytes[1024 + 256 + 1] >= mask_bytes[256 + 1]) {
            fprintf(stderr, "filtered alpha/opaque shadows expected lighter primary, got %u/%u\n",
                    mask_bytes[256 + 1], mask_bytes[1024 + 256 + 1]);
            return 1;
        }

        /* A full alpha argument table must not disable the earlier materials.
         * Move the first 32 transparent instances away; the 33rd is left in
         * the ray path and must fall back to opaque when no slot is available. */
        for (unsigned i = 0; i < 33; i++) {
            if (!nv2a_metal_rt_record_alpha_draw(foreground_vbo, 0, 12, 3, ibo, 0, 8, 0x9988,
                                                  constants, 640, 480, 1) ||
                !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8,
                                                      alpha_texture, alpha_sampler, 128)) return 1;
            if (i < 32)
                s_frame_insts[s_frame_inst_count - 1].xform.columns[3].x = 1000;
        }
        s_frame_lights[0].pos_view = simd_make_float3(0, 0, -10);
        s_frame_lights[0].hits = 1; s_frame_light_count = 1;
        id<MTLCommandBuffer> overflow_cmd = [queue commandBuffer];
        unsigned overflow_ring = s_ring_idx;
        id<MTLTexture> overflow_mask = nv2a_metal_rt_encode_shadows(overflow_cmd, depth, 8, 8);
        Nv2aRtFrameStats overflow_stats = {};
        nv2a_metal_rt_get_frame_stats(&overflow_stats);
        const RtAlphaInstance *overflow_map = (const RtAlphaInstance *)s_inst_alpha_buf[overflow_ring].contents;
        if (!overflow_mask || !overflow_stats.alpha_trace || overflow_stats.alpha_snapshots != 32 ||
            overflow_stats.alpha_overflow != 1 || !overflow_map ||
            overflow_map[31].resource_index != 31 || overflow_map[32].resource_index != UINT32_MAX) {
            fprintf(stderr, "alpha overflow did not preserve the supported table and opaque fallback\n");
            return 1;
        }
        id<MTLBlitCommandEncoder> overflow_copy = [overflow_cmd blitCommandEncoder];
        [overflow_copy copyFromTexture:overflow_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                             sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
                  destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [overflow_copy endEncoding]; [overflow_cmd commit]; [overflow_cmd waitUntilCompleted];
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB"); unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB"); unsetenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW");
        if (overflow_cmd.status != MTLCommandBufferStatusCompleted || mask_bytes[256 + 1] >= 250) {
            fprintf(stderr, "overflow alpha material did not use opaque fallback\n");
            return 1;
        }

        /* With the overflow instance moved away, the first supported
         * transparent material must still be sampled in that same frame. */
        setenv("RECOMP_RT_DIAG_ALPHA_AB", "1", 1); setenv("RECOMP_RT_TRACE_DIAG", "0", 1);
        setenv("RECOMP_RT_DIAG_GEOMETRY_AB", "1", 1); setenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW", "1", 1);
        for (unsigned i = 0; i < 33; i++) {
            if (!nv2a_metal_rt_record_alpha_draw(foreground_vbo, 0, 12, 3, ibo, 0, 8, 0x9988,
                                                  constants, 640, 480, 1) ||
                !nv2a_metal_rt_attach_alpha_material(alpha_values, 3, alpha_indices, 0, 8,
                                                      alpha_texture, alpha_sampler, 128)) return 1;
            if (i != 0)
                s_frame_insts[s_frame_inst_count - 1].xform.columns[3].x = 1000;
        }
        s_frame_lights[0].pos_view = simd_make_float3(0, 0, -10);
        s_frame_lights[0].hits = 1; s_frame_light_count = 1;
        id<MTLCommandBuffer> supported_cmd = [queue commandBuffer];
        id<MTLTexture> supported_mask = nv2a_metal_rt_encode_shadows(supported_cmd, depth, 8, 8);
        Nv2aRtFrameStats supported_stats = {};
        nv2a_metal_rt_get_frame_stats(&supported_stats);
        if (!supported_mask || !supported_stats.alpha_trace || supported_stats.alpha_overflow != 1) return 1;
        id<MTLBlitCommandEncoder> supported_copy = [supported_cmd blitCommandEncoder];
        [supported_copy copyFromTexture:supported_mask sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                              sourceSize:MTLSizeMake(4,4,1) toBuffer:masks destinationOffset:0
                   destinationBytesPerRow:256 destinationBytesPerImage:1024];
        [supported_copy endEncoding]; [supported_cmd commit]; [supported_cmd waitUntilCompleted];
        unsetenv("RECOMP_RT_DIAG_ALPHA_AB"); unsetenv("RECOMP_RT_TRACE_DIAG");
        unsetenv("RECOMP_RT_DIAG_GEOMETRY_AB"); unsetenv("RECOMP_RT_EXPERIMENTAL_ALPHA_SHADOW");
        if (supported_cmd.status != MTLCommandBufferStatusCompleted || mask_bytes[256 + 1] < 250) {
            fprintf(stderr, "supported alpha material stopped tracing when the table overflowed\n");
            return 1;
        }
        printf("same-frame geometry masks: full=%u static=%u\n", full_sample, static_sample);
        if (!test_diner_alpha_varyings(device, queue)) return 1;
        printf("40 repeated instances share a BLAS; a distinct mesh builds; discarded work is rescheduled\n");
        return 0;
    }
}
