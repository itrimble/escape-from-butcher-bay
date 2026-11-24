/*
 * NV2A render back-end interface.
 *
 * The pushbuffer executor (nv2a_pb_exec.c) decodes what a title asks the GPU
 * to do. By default it carries that out itself, on the CPU, into guest memory.
 * A game project can instead register a back end -- a D3D11 renderer, say --
 * and the executor hands it the work in already-decoded form:
 *
 *   surface state + clears, triangles (transformed to surface pixels, with
 *   per-vertex colour and texel-space UVs), the texture each batch samples,
 *   and the flip that ends a frame.
 *
 * Everything is called on the NV2A poll thread, one call at a time, so a back
 * end may create its window and device lazily on the first call and pump its
 * window messages from flip().
 *
 * Fixed-function, pre-transformed and vertex-program batches all arrive the
 * same way: the executor transforms fixed-function vertices itself, runs
 * vertex programs on the CPU (nv2a_vsh_interp.c) and clips at the near plane,
 * so a back end only ever sees surface pixels. Blend, depth, alpha, cull and
 * stencil state arrive in Nv2aRenderState.
 *
 * ponytail: register-combiner state and texture stages 1-3 are not passed on:
 * a back end sees stage 0 and the diffuse colour. Extend Nv2aBatch when that
 * matters rather than adding callbacks.
 */
#ifndef NV2A_BACKEND_H
#define NV2A_BACKEND_H

#include <stdint.h>
#include "nv2a_combiner.h"

/* The colour surface being drawn into, in real (anti-aliased) pixels.
 * aa_sx/aa_sy give the anti-aliasing factor, so width/aa_sx is the logical
 * size the title thinks it renders at (e.g. 640x480). */
typedef struct {
    uint32_t color_va;          /* guest address of pixel (0,0) */
    uint32_t width, height;     /* clip rectangle size, real pixels */
    uint32_t pitch;             /* bytes per row */
    uint32_t bytes_per_pixel;   /* 2 or 4 */
    uint32_t aa_sx, aa_sy;      /* 1 or 2 each */
} Nv2aSurface;

/* A texture as the title programmed it. uv in Nv2aVertex are in texels. */
typedef struct {
    uint32_t offset;            /* guest address of texel (0,0) */
    uint32_t width, height;
    uint32_t pitch;             /* linear formats only */
    uint32_t color;             /* NV097 colour-format code */
    uint32_t addr_u, addr_v;    /* NV097 wrap mode per axis (1 wrap, 3 clamp) */
    /* Mip levels stored after level 0 (the format word's MIPMAP_LEVELS; 1 for
     * a linear texture) and the raw SET_TEXTURE_FILTER word (MIN in bits
     * 16-23). A back end that ignores them samples level 0. */
    uint32_t levels, filter;
    uint32_t palette, face_stride; /* optional guest CLUT and cubemap face spacing */
} Nv2aTexture;

typedef struct {
    float    x, y, z;           /* surface pixels; z as the title produced it */
    float    rhw;               /* 1/w, 1 for pre-transformed batches */
    uint32_t diffuse;           /* 0xAARRGGBB */
    float    u, v;              /* texels */
} Nv2aVertex;

/* Render state as the title set it, in NV2A's own (OpenGL) enum values:
 * blend factors GL_ZERO/GL_ONE/0x300..0x308/0x8001..0x8004, equations
 * GL_FUNC_ADD 0x8006 etc., compare functions GL_NEVER 0x200 .. GL_ALWAYS 0x207.
 * color_mask uses NV2A's bytes: A 0x01000000, R 0x00010000, G 0x100, B 0x1. */
typedef struct {
    uint32_t blend_enable, blend_src, blend_dst, blend_eq, blend_color;
    uint32_t alpha_test_enable, alpha_func, alpha_ref;   /* ref 0..255 */
    uint32_t depth_test_enable, depth_func, depth_write;
    uint32_t depth_perspective;                          /* SET_CONTROL0 bit 16 */
    uint32_t depth_float, depth_zeta_format, depth_clip_cull, depth_offset_fill;
    float    depth_offset_factor, depth_offset_bias;
    uint32_t color_mask;
    uint32_t cull_enable, cull_face, front_face;
    uint32_t zeta_va;                                    /* 0: no depth surface */
    float    depth_min, depth_max;                       /* SET_CLIP_MIN/MAX */
    /* SET_STENCIL_*: compare function as above; ops GL_KEEP 0x1E00, GL_ZERO 0,
     * GL_REPLACE 0x1E01, GL_INCR 0x1E02, GL_DECR 0x1E03, GL_INVERT 0x150A,
     * GL_INCR_WRAP 0x8507, GL_DECR_WRAP 0x8508. Reset values GL_ALWAYS, masks
     * 0xFF, GL_KEEP. A title can confine a pass to the pixels an earlier pass
     * marked (a full-screen quad that only marked pixels pass); a back end
     * that ignores these draws that pass over the whole surface. */
    uint32_t stencil_enable, stencil_func, stencil_ref, stencil_func_mask;
    uint32_t stencil_write_mask, stencil_fail, stencil_zfail, stencil_zpass;
    uint8_t *stencil_pixels;         /* borrowed CPU storage for acceleration */
    uint32_t stencil_stride;
    int stencil_writes;
    /* Accelerated draws: the full register-combiner program, or NULL when
     * the texture count selects one of the fixed programs. */
    const struct Nv2aCombinerProgram *combiner;
    /* Accelerated draws: the surface clip origin. Pixels left of or above
     * it are outside the clip; Nv2aSurface width/height include it. */
    uint32_t clip_x, clip_y;
    /* Accelerated draws: the host stencil bytes of the current zeta buffer
     * (stride NV_ZBUF_W), whether or not this draw tests stencil. */
    uint8_t *zeta_stencil;
} Nv2aRenderState;

/* Optional: clear on the accelerated renderer's resident copies instead of
 * in guest memory. flags are CLEAR_SURFACE's (Z 0x1, stencil 0x2, colour
 * R 0x10 G 0x20 B 0x40 A 0x80); the rectangle is in surface pixels,
 * [left, right) x [bottom, top). depth is in the host depth buffer's units.
 * Returns the flags it handled; the executor clears the rest itself. */
typedef unsigned (*Nv2aAccelClear)(const Nv2aSurface *surface, unsigned flags,
                                   uint32_t argb, float depth, unsigned stencil,
                                   unsigned left, unsigned bottom,
                                   unsigned right, unsigned top,
                                   float *zbuf, uint8_t *stencil_buf);
void nv2a_backend_register_accel_clear(Nv2aAccelClear clear);

/* A register-combiner program as an accelerated draw needs it. */
typedef struct Nv2aCombinerProgram {
    Nv2aCombiner rc;
    uint8_t stage_mode[4];       /* SHADER_STAGE_PROGRAM per stage; 32 reads 1 */
    uint8_t border_mask;         /* per stage: bit st*2 = U border, st*2+1 = V border */
    uint32_t clip_plane_mode;    /* per stage, per component: >= 0 kills */
    float fog_color[4];          /* r, g, b, a */
    float tex_scale[4][2];       /* projected s, t to normalised coordinates */
    float border_color[4][4];    /* r, g, b, a per stage when border_mask bit is set */
} Nv2aCombinerProgram;

typedef struct {
    const Nv2aVertex  *vertices;    /* triangle list: count is a multiple of 3 */
    uint32_t           count;
    const Nv2aTexture *texture;     /* NULL: untextured */
    const Nv2aRenderState *state;
} Nv2aBatch;

typedef struct {
    /* flags: CLEAR_SURFACE bits (Z 0x1, stencil 0x2, colour 0xF0).
     * zstencil: SET_ZSTENCIL_CLEAR_VALUE (depth in the top 24 bits for Z24S8). */
    void (*clear)(const Nv2aSurface *s, const Nv2aRenderState *rs,
                  uint32_t flags, uint32_t argb, uint32_t zstencil);
    void (*draw)(const Nv2aSurface *s, const Nv2aBatch *b);
    void (*flip)(void);
} Nv2aBackend;

/* Register (or, with NULL, remove) the back end. Call before the title starts
 * submitting work; the executor must also be enabled (RECOMP_PB_EXEC). */
void nv2a_backend_register(const Nv2aBackend *backend);

typedef struct {
    Nv2aVertex base;             /* u, v and rhw hold projected u, v and q */
    float color[4];              /* unquantized RGBA for texture modulation */
    float inv_w;
    float uvq1[3];               /* projected coordinates for stage 1 */
    float uvq2[3];               /* projected coordinates for stage 2 */
    float uvq3[3];               /* projected coordinates for stage 3 */
    /* Register-combiner draws: specular colour and fog factor (affine), and
     * each stage's s, t, r, q multiplied by inv_w. */
    float d1[4];
    float fog;
    float stq[4][4];
} Nv2aAccelVertex;

typedef struct {
    Nv2aTexture texture;
    int linear_filter;
} Nv2aAccelTexture;

/* Optional acceleration for transformed batches. A supplied texture
 * selects projected texture-times-diffuse modulation. Two textures select
 * the squared inverse sum of their blue channels. Three select successive
 * texture-times-diffuse modulation. Four select the cubemap lighting
 * combiner. Return
 * zero to rasterise on the CPU. On success the guest surface must already
 * contain the output, including any changes to depth. When passed_pixels is supplied, write the number of
 * fragments surviving the batch's tests. The callback runs on the executor thread. */
typedef int (*Nv2aFlatDraw)(const Nv2aSurface *surface,
                             const Nv2aAccelVertex *vertices, uint32_t count,
                            const Nv2aAccelTexture *textures, unsigned texture_count,
                            const Nv2aRenderState *state, float *depth,
                            uint32_t depth_stride, uint32_t *passed_pixels);
void nv2a_backend_register_flat_draw(Nv2aFlatDraw draw);

/* Optional GPU vertex-program draw: runs the active Kelvin vertex program on
 * the host GPU directly from guest vertex/index arrays, bypassing the CPU
 * vertex interpreter and CPU near-plane clipper. Return 0 to fall back cleanly
 * to the CPU vertex interpreter + flat-draw path. */
typedef struct {
    uint32_t offset;
    uint32_t type;    /* NV097 type: 0=D3DCOLOR, 1=S16N, 2=F32, 4=U8N, 5=S16, 6=11:11:10 */
    uint32_t size;    /* components 0..4; 0 = disabled (use imm_attr) */
    uint32_t stride;  /* bytes between elements */
} Nv2aVshAttr;

typedef struct {
    uint32_t prim;              /* NV_PRIM_* (5..10) */
    const uint32_t *indices;
    uint32_t index_count;
    int      inline_active;
    const uint32_t *inline_buf;
    uint32_t inline_count;      /* dwords */
    Nv2aVshAttr attr[16];
    float    imm_attr[16][4];
    float    aa_sx, aa_sy;
    float    clip_near_z;       /* c[59].z */
    int      clip_near_z_enable;
    int      strip_alt_winding;
    int      fog_enable;
    uint32_t fog_mode;
    float    fog_param[2];
    float    tex_u_scale[4];
    float    tex_v_scale[4];
} Nv2aGpuVshBatch;

typedef int (*Nv2aGpuVshDraw)(const Nv2aSurface *surface,
                              const Nv2aGpuVshBatch *batch,
                              const Nv2aAccelTexture *textures,
                              unsigned texture_count,
                              const Nv2aRenderState *state,
                              float *depth, uint32_t depth_stride,
                              uint32_t *passed_pixels);
void nv2a_backend_register_vsh_draw(Nv2aGpuVshDraw draw);
/* Optional visibility counts held by the accelerated renderer. Discard clears
 * pending counts. A read consumes them and returns their sum. */
void nv2a_backend_register_visibility_read(uint32_t (*read_counts)(int discard));
/* Optional asynchronous GET_REPORT submission and non-blocking poll. When
 * registered, submit_report enqueues GPU occlusion queries without stalling
 * the pushbuffer thread and writes {stamp, count, 0} to guest RAM once ready. */
void nv2a_backend_register_visibility_report(
    int (*submit_report)(uint32_t guest_va, uint64_t stamp, uint32_t cpu_count),
    void (*poll_reports)(int wait_all));
void nv2a_pb_poll_visibility(int wait_all);
/* Flush deferred renderer writes intersecting a guest range, or all writes
 * when bytes is zero. Called on the NV2A executor thread. */
enum { NV2A_SYNC_COLOR = 1, NV2A_SYNC_DEPTH = 2, NV2A_SYNC_STENCIL = 4,
       NV2A_SYNC_ALL = NV2A_SYNC_COLOR | NV2A_SYNC_DEPTH | NV2A_SYNC_STENCIL };
/* Bits 8-15 of an attachments word name why a deferred surface is flushed.
 * Back ends that only test the NV2A_SYNC_* bits ignore them. Reason 0 is an
 * untagged caller. The flush itself is unchanged; the tag is a counter. */
enum {
    NV2A_FLUSH_UNSPECIFIED = 0,
    NV2A_FLUSH_RT_SWITCH,
    NV2A_FLUSH_TEXTURE,
    NV2A_FLUSH_TEXTURE_UNKNOWN,
    NV2A_FLUSH_TEXTURE_PALETTE,
    NV2A_FLUSH_VERTEX,
    NV2A_FLUSH_SOFTWARE,
    NV2A_FLUSH_CLEAR,
    NV2A_FLUSH_ZETA_SLOT,
    NV2A_FLUSH_SCANOUT,
    NV2A_FLUSH_PRESENT_CB,
    NV2A_FLUSH_SUBCH,
    NV2A_FLUSH_SEMAPHORE,
    NV2A_FLUSH_REPORT,
    NV2A_FLUSH_FLIP,
    NV2A_FLUSH_CPU_RASTER,
    NV2A_FLUSH_DMA_KICK,
    NV2A_FLUSH_DEPTH_SIZE,
    NV2A_FLUSH_DEPTH_BREAK,
    NV2A_FLUSH_DEPTH_COVER,
    NV2A_FLUSH_NOT_DEFERRED,
    NV2A_FLUSH_STENCIL_BREAK,
    NV2A_FLUSH_REASONS
};
#define NV2A_FLUSH_REASON_SHIFT 8u
#define NV2A_SYNC_REASON(attachments) \
    ((unsigned)(attachments) >> NV2A_FLUSH_REASON_SHIFT)
#define NV2A_SYNC_TAG(attachments, reason) \
    (((unsigned)(attachments) & (unsigned)NV2A_SYNC_ALL) | \
     ((unsigned)(reason) << NV2A_FLUSH_REASON_SHIFT))
void nv2a_backend_register_surface_sync(void (*sync)(uint32_t address, uint64_t bytes,
                                                    unsigned attachments));
void nv2a_pb_sync_accel(void);
void nv2a_pb_sync_accel_color(void);
void nv2a_pb_sync_for(unsigned attachments, unsigned reason);
/* The CPU batch about to run. A software flush uses these to avoid copying
 * a deferred depth or stencil buffer the batch does not read. */
void nv2a_pb_set_software_targets(const void *depth, const void *stencil);
void nv2a_pb_clear_software_targets(void);
int nv2a_pb_software_targets(const void **depth, const void **stencil);

/* Register a back end that must synchronize a surface into guest memory
 * before the flip's window snapshot or framebuffer dump. present_sync runs
 * synchronously on the executor thread and must complete pending GPU work and
 * readback before returning; it must not present a window. flip still runs
 * after the snapshot and dump. A NULL present_sync disables synchronization;
 * a NULL backend removes both registrations. A later nv2a_backend_register
 * call replaces both registrations. */
void nv2a_backend_register_with_present_sync(const Nv2aBackend *backend,
                                             void (*present_sync)(void));

/* Decode a whole texture to 0xAARRGGBB, row-major, width*height entries.
 * Handles every format the executor can sample (swizzled, linear, DXT).
 * Returns 0 if the format is not supported. */
int nv2a_backend_decode_texture(const Nv2aTexture *tex, uint32_t *argb_out);

/* Where BACK_END_WRITE_SEMAPHORE_RELEASE (0x1D70) values land: the guest VA
 * of the semaphore the title reads GPU progress from (for XDK D3D, the
 * pointer at device+0x30). The executor writes each release there once it
 * has executed everything before it -- which is
 * what lets D3D's fence waits and ring-space checks see real progress.
 *
 * ponytail: the title supplies the address instead of the executor resolving
 * the semaphore context DMA object through RAMIN. */
void nv2a_pb_set_semaphore_target(uint32_t guest_va);
void nv2a_pb_set_present_callback(uint32_t address, uint32_t slots);

/* Guest-memory write epoch (see nv2a_pb_exec.c). Changes whenever guest
 * memory a texture could live in may have been written. */
uint32_t nv2a_pb_write_epoch(void);
void nv2a_pb_bump_write_epoch(void);
/* Optional: told of each range the executor itself writes into guest memory
 * (clears, CPU raster batches, 2D blits). Addresses are resolved guest VAs. */
void nv2a_backend_register_write_hook(void (*hook)(uint32_t address, uint64_t bytes));
/* Optional: told on the executor thread when the guest frees contiguous RAM so
 * a deferred render-target cache can discard stale surfaces instead of reading
 * them back over new allocations. */
void nv2a_backend_register_discard_hook(void (*hook)(uint32_t address, uint64_t bytes));
void nv2a_pb_note_contig_free(uint32_t address, uint64_t bytes);
void nv2a_pb_drain_contig_frees(void);

#endif /* NV2A_BACKEND_H */
