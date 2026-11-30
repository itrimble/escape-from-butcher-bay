#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nv2a_vsh_msl.h"
#include "nv2a_rt_vsh_geometry.h"
struct alignas(16) Attr {uint32_t offset,stride,type,size;simd_float4 immediate;};
struct alignas(16) Uniforms {simd_float4 c[192];simd_float2 surface_size,aa_scale;float clip_z_offset;int32_t clip_near,fog_enable,fog_mode;simd_float2 fog_param;int32_t cube_stage2,shadow_volume;simd_float2 tex_scale[4];Attr attrs[16];};
static_assert(offsetof(Uniforms,attrs)==3152 && sizeof(Uniforms)==3664,"layout");
int main(){@autoreleasepool {
 const uint32_t code[][4]={{0x00000000u,0x00e0601bu,0x3c361000u,0x21b00000u},{0x00000000u,0x00e0001bu,0x0c361000u,0x28b00000u},{0x00000000u,0x06e0201bu,0x1c3613feu,0xd4b80000u},{0x00000000u,0x00e0401bu,0x2c361000u,0x22b00000u},{0x00000000u,0x02014000u,0x0800106eu,0xb0a0f81cu},{0x00000000u,0x0057c01bu,0xb437d800u,0x20b0f800u},{0x00000000u,0x0097e01au,0xc400286bu,0xf0b0e801u}};Nv2aVshProgramInfo program={};program.count=sizeof(code)/sizeof(code[0]);program.input_mask=1;memcpy(program.words,code,sizeof(code));
 char *emitted=nv2a_vsh_emit_msl(&program);if(!emitted)return 2;NSString *shader=[NSString stringWithUTF8String:emitted];free(emitted);
 NSString *sig=@"vertex VertexOut vsh_main(uint vid [[vertex_id]],\n                          constant VshUniforms &u [[buffer(0)]],\n                          device const uint8_t *vbo [[buffer(1)]])";
 if([shader rangeOfString:sig].location==NSNotFound)return 2;shader=[shader stringByReplacingOccurrencesOfString:sig withString:@"static inline VertexOut vsh_main(uint vid, constant VshUniforms &u, device const uint8_t *vbo)"];
 shader=[shader stringByAppendingString:@"\nkernel void probe(constant VshUniforms &u [[buffer(0)]], device const uint8_t *vbo [[buffer(1)]], device float4 *out [[buffer(2)]], uint vid [[thread_position_in_grid]]) { out[vid] = vsh_main(vid,u,vbo).pos; }\n"];
 id<MTLDevice> dev=MTLCreateSystemDefaultDevice();NSError *err=nil;id<MTLLibrary> lib=[dev newLibraryWithSource:shader options:nil error:&err];id<MTLComputePipelineState> pipe=lib?[dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"probe"] error:&err]:nil;if(!pipe){fprintf(stderr,"shader failure %s\n",err.localizedDescription.UTF8String);return 1;}
 Uniforms u={};u.surface_size=simd_make_float2(640,480);u.aa_scale=simd_make_float2(1,1);u.attrs[0].stride=6;u.attrs[0].type=5;u.attrs[0].size=3;
 u.c[0]=simd_make_float4(100,0,0,200);u.c[1]=simd_make_float4(0,100,0,-300);u.c[2]=simd_make_float4(0,0,1,4);u.c[3]=simd_make_float4(0,0,1,4);u.c[4]=simd_make_float4(1,0,0,2);u.c[5]=simd_make_float4(0,1,0,-3);u.c[6]=simd_make_float4(0,0,1,4);u.c[44]=simd_make_float4(.5f,.25f,.1f,1);u.c[45]=simd_make_float4(1,-2,3,0);u.c[190]=simd_make_float4(1,1,1,3355);u.c[191]=simd_make_float4(320,240,0,0);
 const int16_t packed[]={2,4,100,-4,8,80,6,-4,120};Nv2aRtVshInput attr={};attr.base=(const uint8_t*)packed;attr.length=sizeof(packed);attr.stride=6;attr.type=5;attr.size=3;float decoded[9];for(unsigned i=0;i<3;i++){float v[4];if(!nv2a_rt_vsh_pull(attr.base,attr.length,attr.offset,attr.stride,attr.type,attr.size,i,attr.immediate,v))return 1;memcpy(decoded+i*3,v,3*sizeof(float));}
 id<MTLCommandQueue> q=[dev newCommandQueue];id<MTLBuffer> in=[dev newBufferWithBytes:packed length:sizeof(packed) options:MTLResourceStorageModeShared];id<MTLBuffer> out=[dev newBufferWithLength:3*sizeof(simd_float4) options:MTLResourceStorageModeShared];id<MTLCommandBuffer> cmd=[q commandBuffer];id<MTLComputeCommandEncoder> ce=[cmd computeCommandEncoder];[ce setComputePipelineState:pipe];[ce setBytes:&u length:sizeof(u) atIndex:0];[ce setBuffer:in offset:0 atIndex:1];[ce setBuffer:out offset:0 atIndex:2];[ce dispatchThreads:MTLSizeMake(3,1,1) threadsPerThreadgroup:MTLSizeMake(3,1,1)];[ce endEncoding];[cmd commit];[cmd waitUntilCompleted];if(cmd.status!=MTLCommandBufferStatusCompleted)return 1;
 const simd_float4 *gpu=(const simd_float4*)out.contents;float scale[]={100,100},offset[]={320,240};for(unsigned i=0;i<3;i++){float screen[]={(gpu[i].x/gpu[i].w+1)*320,(1-gpu[i].y/gpu[i].w)*240,0,gpu[i].w};float got[3];if(!nv2a_rt_vsh_to_view(screen,3355,scale,offset,got))return 1;float expected[]={decoded[3*i]+2,decoded[3*i+1]-3,decoded[3*i+2]+4};for(unsigned j=0;j<3;j++)if(fabsf(got[j]-expected[j])>1e-3f){fprintf(stderr,"vertex %u component %u mismatch got %.5f expected %.5f\n",i,j,got[j],expected[j]);return 1;}}
 printf("3 direct signed-short vertices match generated Metal shader with translated camera\n");return 0;}}
