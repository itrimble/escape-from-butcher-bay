#include "nv2a_vsh_interp.h"
#include <stdio.h>
static void set(unsigned i,float a,float b,float c,float d){float v[4]={a,b,c,d};nv2a_vsh_set_constant(i,v);}
int main(void) {
 const unsigned words[][4] = {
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
 for(unsigned i=0;i<sizeof(words)/sizeof(words[0]);i++) nv2a_vsh_set_instruction(i,words[i]);
 nv2a_vsh_set_start_slot(0);
 set(8,0,1,0,1); set(44,1,1,1,1); set(45,0,0,0,0);
 set(70,1,0,0,0); set(71,0,1,0,0); set(72,0,0,1,0);
 set(73,1,0,0,4); set(74,0,1,0,8); set(75,0,0,1,0);
 set(0,100,0,0,0); set(1,0,100,0,0); set(2,0,0,1,0); set(3,0,0,1,0);
 set(190,2,-3,4,3355); set(191,320,240,0,0);
 float in[NV2A_VSH_INPUTS][4]={{0}}; Nv2aVshOutput out;
 in[0][0]=2; in[0][1]=3; in[0][2]=10; in[0][3]=1;
 in[4][0]=0.25f; in[4][1]=0.75f; in[5][0]=0; in[5][1]=3; in[5][2]=6;
 if(!nv2a_vsh_run(in,&out)) return 2;
 printf("screen=(%.6f, %.6f, %.6f) w=%.6f\n",out.pos[0],out.pos[1],out.pos[2],out.pos[3]);
 printf("unproject=(%.6f, %.6f, %.6f) expected=(5, 9, 10)\n",(out.pos[0]-320)*(out.pos[3]/3355)/200,(out.pos[1]-240)*(out.pos[3]/3355)/-300,out.pos[3]/3355);
 return 0;
}
