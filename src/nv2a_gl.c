/* Offscreen renderer. The executor owns the context on its thread.
 * Linux: surfaceless desktop GL 4.5 core (RECOMP_NV2A_GL_API=es for GLES 3).
 * macOS: CGL OpenGL 4.1, no EGL. */
#ifdef __APPLE__
#include <OpenGL/OpenGL.h>
#include <epoxy/gl.h>
#else
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#endif
#include "nv2a_render_config.h"
#ifndef GL_DEPTH_CLAMP
#define GL_DEPTH_CLAMP 0x864F
#endif

#include <limits.h>
#include <stdarg.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nv2a_backend.h"
#include "nv2a_vsh_glsl.h"
#include "../d3d/d3d8_swizzle.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);
void nv2a_gl_guest_write(uint32_t address, uint64_t bytes);
void nv2a_gl_discard_range(uint32_t address, uint64_t bytes);

static GLuint framebuffer, color_texture, vertex_buffer, vertex_array, counter_buffer;
static GLuint pack_buffer;
static size_t pack_capacity;
enum { VISIBILITY_SLOTS = 256 };
static GLuint visibility_buffer;
static unsigned visibility_used;
static unsigned visibility_submitted, visibility_collections;
static uint64_t color_flush_ns, depth_flush_ns, visibility_map_ns;
static int timing_enabled;
/* Per-phase draw cost for RECOMP_PB_TIMING. A frame is dominated by whichever
 * of these is largest, so the report names them instead of guessing. */
enum { PHASE_UPLOAD, PHASE_COLOR_UPLOAD, PHASE_IMPORT, PHASE_STAMP, PHASE_RASTER,
       PHASE_DEPTH_READ, PHASE_COLOR_READ, PHASE_COPY, PHASE_COUNT };
static const char *const phase_names[PHASE_COUNT] = {
    "upload", "colup", "import", "stamp", "raster", "depthread", "colorread", "copy"
};
static uint64_t draw_phase_ns[PHASE_COUNT];
static unsigned draw_phase_hits[PHASE_COUNT];
static uint64_t draw_phase_mark;
static unsigned draw_phase_draws;
/* Whole-draw time and frame boundaries, so a report can say whether the
 * renderer or the executor owns the frame. */
static uint64_t renderer_ns;
static unsigned renderer_draws;
/* Why a batch stayed on the CPU rasterizer, reported with RECOMP_PB_TIMING. */
enum { REJECT_VALIDATION, REJECT_NAN, REJECT_NO_CONTEXT, REJECT_NO_COUNTER,
       REJECT_ORDERED_STENCIL, REJECT_TEXTURE, REJECT_IMPORT, REJECT_PROGRAM,
       REJECT_COUNT };
static unsigned reject_reasons[REJECT_COUNT];
static const char *const reject_names[REJECT_COUNT] = {
    "validation", "nan", "nocontext", "nocounter",
    "ordered", "texture", "import", "program"
};

static int decline_batch(unsigned why)
{
    if (why < REJECT_COUNT)
        reject_reasons[why]++;
    return 0;
}
static uint8_t visibility_valid[VISIBILITY_SLOTS];
static uint32_t visibility_accumulated;
/* Per-stage streaming textures, three deep. A texture that is still being
 * read by an in-flight command buffer cannot be written from the CPU
 * without a wait (Apple GL: GLDShareGroupRec::waitUsage), and a video
 * frame is uploaded every frame. Rotating breaks that dependency. */
enum { SOURCE_TEX_RING = 3 };
static GLuint depth_texture, depth_read_framebuffer, source_textures[4][SOURCE_TEX_RING], cube_source;
static unsigned source_tex_rot[4];
static int stream_tex_ring(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_NO_STREAM_RING") == NULL;
    return on;
}
static GLuint stencil_texture;
static unsigned stencil_width, stencil_height;
static GLuint stencil_image, stencil_framebuffer;
static unsigned stencil_image_width, stencil_image_height;
static uint32_t *stencil_transfer;
static size_t stencil_capacity;
static GLuint fixed_depth_texture, depth_import_program, depth_export_program;
static int read_fixed_depth_directly;
static int upload_fixed_depth_directly;
/* Linux only: 1 when the EGL context is desktop GL rather than GLES. */
static int s_desktop_gl;
static int fixed_depth_packed;
static int packed_stencil_failed;
static int pending_stencil_packed;
static uint32_t *packed_transfer;
static size_t packed_transfer_capacity;
static uint32_t *packed_depth_transfer;
static size_t packed_depth_capacity;
static unsigned fixed_depth_width, fixed_depth_height;
static int fixed_depth_fbo_ok;

/* glGetError finishes the command stream. The profile wall binds a cached
 * texture and checks the depth framebuffer on every draw, and each check
 * held that scene around 9 fps on the Apple GPU. RECOMP_NV2A_GL_DEBUG
 * turns the checks back on. */
static int gl_debug_errors(void)
{
    static int enabled = -1;

    if (enabled < 0)
        enabled = getenv("RECOMP_NV2A_GL_DEBUG") != NULL;
    return enabled;
}

/* glMemoryBarrier is OpenGL 4.2. macOS stops at 4.1. The resident path does
 * not use image load/store, and a later glReadPixels finishes the stream. */
static void nv2a_memory_barrier(GLbitfield barriers)
{
#ifndef __APPLE__
    glMemoryBarrier(barriers);
#else
    (void)barriers;
#endif
}

#ifndef __APPLE__
static int clip_control_available(void)
{
    if (s_desktop_gl)
        return epoxy_gl_version() >= 45 ||
               epoxy_has_gl_extension("GL_ARB_clip_control");
    return epoxy_has_gl_extension("GL_EXT_clip_control");
}
#endif

static void set_clip_zero_to_one(void)
{
#ifndef __APPLE__
    if (s_desktop_gl)
        glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    else
        glClipControlEXT(GL_LOWER_LEFT_EXT, GL_ZERO_TO_ONE_EXT);
#endif
}

static void set_clip_neg_one_to_one(void)
{
#ifndef __APPLE__
    if (s_desktop_gl)
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    else
        glClipControlEXT(GL_LOWER_LEFT_EXT, GL_NEGATIVE_ONE_TO_ONE_EXT);
#endif
}

static void clear_depth_unit(float d)
{
#ifdef __APPLE__
    glClearDepth((GLclampd)d);
#else
    glClearDepthf(d);
#endif
}
static struct {
    const float *surface;
    float *pixels;
    size_t capacity;
    unsigned x, y, width, height, stride;
} fixed_depth_cache;
enum { DRAW_TEXTURES, DRAW_DEPTH_FUNC, DRAW_DEPTH_WRITE, DRAW_COUNT,
       DRAW_ALPHA_FUNC, DRAW_ALPHA_REF, DRAW_STENCIL_FUNC, DRAW_STENCIL_REF,
       DRAW_STENCIL_MASK, DRAW_STENCIL_WRITE_MASK, DRAW_STENCIL_FAIL,
       DRAW_STENCIL_ZFAIL, DRAW_STENCIL_ZPASS, DRAW_STENCIL_RESIDENT, DRAW_UNIFORMS };
static struct DrawProgram {
    GLuint id;
    GLint surface_size, ui_x, locations[DRAW_UNIFORMS], values[DRAW_UNIFORMS];
    unsigned width, height;
} programs[5];
static GLuint active_program;
static uint32_t active_color_mask = 0x01010101u;
static GLenum active_blend_src = GL_ONE, active_blend_dst = GL_ZERO;
static GLenum active_blend_src_a = GL_ONE, active_blend_dst_a = GL_ZERO;
static int blend_enabled;
static unsigned texture_width, texture_height;
static unsigned depth_width, depth_height;
static int depth_read_ready;
static uint8_t *readback;
static size_t readback_size;
static struct {
    unsigned draws, flushes;
} pending_color;
static struct {
    float *surface;
    unsigned width, height, stride;
    unsigned left, right, bottom, top;
    unsigned draws, flushes;
} pending_depth;
static int defer_color;
static int depth_clamp;
static int vertex_ring_valid;  /* the old path re-specifies the buffer */
static void sync_depth(unsigned reason);
static void sync_stencil(unsigned reason);
static unsigned color_flush_reason[NV2A_FLUSH_REASONS];
static unsigned depth_flush_reason[NV2A_FLUSH_REASONS];
static unsigned stencil_flush_reason[NV2A_FLUSH_REASONS];

static const char *flush_reason_name(unsigned reason)
{
    static const char *const names[NV2A_FLUSH_REASONS] = {
        "unspecified", "rt", "tex", "tex0", "palette", "vertex", "software",
        "clear", "zeta", "scanout", "present", "subch", "semaphore", "report",
        "flip", "raster", "dma", "depth-size", "depth-break", "depth-cover",
        "nodefer", "stencil"
    };

    if (reason >= NV2A_FLUSH_REASONS)
        return "bad";
    return names[reason];
}

/* Cumulative copies, logged on the same cadence as the draw/readback line.
 * `n` is the flush index before it is incremented. */
static void count_flush(unsigned *counts, unsigned reason, unsigned n,
                         const char *kind)
{
    unsigned i;

    if (reason >= NV2A_FLUSH_REASONS)
        reason = NV2A_FLUSH_UNSPECIFIED;
    counts[reason]++;
    if (n % 256 != 0)
        return;
    fprintf(stderr, "[NV2A GL] %s readback reasons", kind);
    for (i = 0; i < NV2A_FLUSH_REASONS; i++)
        if (counts[i])
            fprintf(stderr, " %s=%u", flush_reason_name(i), counts[i]);
    fputc('\n', stderr);
}

static uint64_t timing_now(void)
{
    struct timespec t;
    if (!timing_enabled || clock_gettime(CLOCK_MONOTONIC, &t) != 0)
        return 0;
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* Mark the boundary between two draw phases. The mark is set at the start of
 * the draw, so each call books the span that just ended. */
static void phase_lap(unsigned phase)
{
    uint64_t now;

    if (!timing_enabled || !draw_phase_mark)
        return;
    now = timing_now();
    draw_phase_ns[phase] += now - draw_phase_mark;
    draw_phase_hits[phase]++;
    draw_phase_mark = now;
}

static int gl_stats_verbose(void)
{
    static int on = -1;
    if (on < 0)
        on = timing_enabled || getenv("RECOMP_NV2A_DIAG") != NULL;
    return on;
}

static void use_program(GLuint id)
{
    if (active_program != id) {
        glUseProgram(id);
        active_program = id;
    }
}

static unsigned scissor_box[4];
static int scissor_on;

/* The surface clip box inside a full-target viewport. Keeping glViewport and
 * surface_size fixed at (tex_w, tex_h) ensures multi-pass GL_EQUAL draws with
 * different SET_SURFACE_CLIP_* boxes (e.g. 640x480 prepass vs 639x479 lighting)
 * clip and rasterize triangles identically. */
static void set_scissor_clip(unsigned x, unsigned y, unsigned right, unsigned top,
                             unsigned vp_w, unsigned vp_h)
{
    if (!x && !y && right >= vp_w && top >= vp_h) {
        if (scissor_on) {
            glDisable(GL_SCISSOR_TEST);
            scissor_on = 0;
        }
        return;
    }
    if (!scissor_on) {
        glEnable(GL_SCISSOR_TEST);
        scissor_on = 1;
    }
    if (scissor_box[0] != x || scissor_box[1] != y ||
        scissor_box[2] != right || scissor_box[3] != top) {
        glScissor((GLint)x, (GLint)y, (GLsizei)(right - x), (GLsizei)(top - y));
        scissor_box[0] = x; scissor_box[1] = y;
        scissor_box[2] = right; scissor_box[3] = top;
    }
}

/* The surface clip origin. Draws cover the whole attachment otherwise. */
static void set_scissor(unsigned x, unsigned y, unsigned right, unsigned top)
{
    set_scissor_clip(x, y, right, top, right, top);
}

static void set_color_mask(uint32_t mask)
{
    if (active_color_mask == mask)
        return;
    /* The color attachment stores guest bytes in B,G,R,A order. */
    glColorMask(!!(mask & 0x00000001u), !!(mask & 0x00000100u),
                !!(mask & 0x00010000u), !!(mask & 0x01000000u));
    active_color_mask = mask;
}

static void set_blend_sep(int enable, GLenum src_rgb, GLenum dst_rgb,
                          GLenum src_a, GLenum dst_a)
{
    if (blend_enabled != enable) {
        if (enable)
            glEnable(GL_BLEND);
        else
            glDisable(GL_BLEND);
        blend_enabled = enable;
    }
    if (enable && (src_rgb != active_blend_src || dst_rgb != active_blend_dst ||
                   src_a != active_blend_src_a || dst_a != active_blend_dst_a)) {
        glBlendFuncSeparate(src_rgb, dst_rgb, src_a, dst_a);
        active_blend_src = src_rgb;
        active_blend_dst = dst_rgb;
        active_blend_src_a = src_a;
        active_blend_dst_a = dst_a;
    }
}

static void set_blend(int enable, GLenum src, GLenum dst)
{
    set_blend_sep(enable, src, dst, src, dst);
}

typedef struct { unsigned left, bottom, right, top; } Rect;

/* Render targets resident on the GPU, one texture each. `valid` is where the
 * texture holds what guest RAM holds (or newer); `dirty` is where it is newer
 * and must be read back before the guest or the CPU rasteriser sees RAM.
 * Reading back leaves the texture valid, so the next draw uploads nothing,
 * and switching targets reads nothing back. */
typedef struct {
    Nv2aSurface surface;
    GLuint tex;
    unsigned tex_w, tex_h;
    Rect valid, dirty, dirty_probe;
    int has_valid, has_dirty;
    int needs_barrier;
    uint64_t guest_hash;
    uint64_t dirty_guest_hash;
    uint32_t hash_epoch;
    unsigned serial;
    uint64_t last_used;
} ColorTarget;
enum { COLOR_TARGETS = 8 };
static ColorTarget color_targets[COLOR_TARGETS];
static ColorTarget *bound_target;
static GLuint bound_samplers[8];
static GLuint bound_tex_2d[10];
static GLuint bound_tex_array[10];
static int    used_self_rt;
static GLuint readback_framebuffer;
static uint64_t target_clock;
enum { DEPTH_TARGETS = 4, ZBUF_W = 1280, ZBUF_H = 1024 };
typedef struct {
    float *zbuf;
    uint8_t *stencil;
    GLuint tex;
    Rect valid, dirty;
    int has_valid, has_dirty;
    uint64_t last_used;
} DepthTarget;
static DepthTarget depth_targets[DEPTH_TARGETS];
static DepthTarget *bound_depth;
static void release_depth_for(const float *zbuf, const uint8_t *stencil);

static struct {
    uint8_t *surface;
    unsigned width, height, stride;
    Rect bounds;
    unsigned draws, flushes;
} pending_stencil;

/* Keep the union initialized: readback includes the space between draws. */
static unsigned missing_rectangles(Rect draw, const Rect *previous, Rect out[4])
{
    if (!previous) {
        out[0] = draw;
        return 1;
    }
    Rect bounds = *previous;
    if (draw.left < bounds.left) bounds.left = draw.left;
    if (draw.bottom < bounds.bottom) bounds.bottom = draw.bottom;
    if (draw.right > bounds.right) bounds.right = draw.right;
    if (draw.top > bounds.top) bounds.top = draw.top;
    unsigned count = 0;
    if (bounds.bottom < previous->bottom)
        out[count++] = (Rect){bounds.left, bounds.bottom, bounds.right, previous->bottom};
    if (bounds.top > previous->top)
        out[count++] = (Rect){bounds.left, previous->top, bounds.right, bounds.top};
    if (bounds.left < previous->left)
        out[count++] = (Rect){bounds.left, previous->bottom, previous->left, previous->top};
    if (bounds.right > previous->right)
        out[count++] = (Rect){previous->right, previous->bottom, bounds.right, previous->top};
    return count;
}
static float *depth_readback;
static size_t depth_readback_size;
static uint32_t *decoded_texture;
static size_t decoded_pixels;
static int initialized;

/* Guest texture cache.
 *
 * Keyed by the full descriptor and filter, open-addressed. An entry records a
 * 64-bit hash of the guest bytes (and palette) it was built from and the
 * guest-write epoch it was last checked in; within one epoch a hit skips the
 * hash. Formats decode in bulk (swizzle tables, per-format lookup tables) or
 * upload as-is: linear 32-bit straight from guest RAM and DXT1/3/5 as
 * compressed S3TC. The renderer works in the guest's BGRA byte order, so a
 * DXT texture, which the GPU decodes as true RGB, swaps red and blue in its
 * texture swizzle. */
enum { TEXTURE_CACHE_SLOTS = 2048, TEXTURE_CACHE_LIVE = 1536 };
typedef struct {
    Nv2aTexture descriptor;
    GLuint id;
    GLenum target;
    uint64_t hash;
    uint64_t last_used;
    size_t bytes;
    uint32_t epoch;
    int linear_filter, valid;
} TextureEntry;
static TextureEntry texture_cache[TEXTURE_CACHE_SLOTS];
static unsigned texture_cache_live;
static uint32_t texture_local_epoch;
static uint64_t texture_clock, texture_hits, texture_uploads, texture_requests;
static uint64_t texture_hashed_bytes, texture_decode_ns, texture_lookup_ns;

static const char vertex_source[] =
    "layout(location=0) in vec3 position;\n"
    "layout(location=1) in vec4 color;\n"
    "layout(location=2) in vec4 diffuse;\n"
    "layout(location=3) in vec2 uv;\n"
    "layout(location=4) in float q;\n"
    "layout(location=5) in float inv_w;\n"
    "layout(location=6) in vec3 second_uvq;\n"
    "layout(location=7) in vec3 third_uvq;\n"
    "layout(location=8) in vec3 fourth_uvq;\n"
    "layout(location=9) in vec4 specular;\n"
    "layout(location=10) in float fog_factor;\n"
    "layout(location=11) in vec4 stq0_in;\n"
    "layout(location=12) in vec4 stq1_in;\n"
    "layout(location=13) in vec4 stq2_in;\n"
    "layout(location=14) in vec4 stq3_in;\n"
    "uniform vec2 surface_size;\n"
    "uniform float ui_x;\n"
    "flat out vec4 pixel;\n"
    "out highp float depth;\n"
    "out highp vec4 diffuse_rgba;\n"
    "out highp vec4 uvq;\n"
    "out highp vec3 uvq1;\n"
    "out highp vec3 uvq2;\n"
    "out highp vec3 uvq3;\n"
    "out highp vec4 d1_rgba;\n"
    "out highp float fog_f;\n"
    "out highp vec4 stq0, stq1, stq2, stq3;\n"
    "void main() {\n"
    "  gl_Position = vec4(2.0 * position.xy / surface_size - 1.0, 0.0, 1.0);\n"
    "  gl_Position.x *= ui_x;\n"
    "#if defined(RESIDENT)\n"
    "#if defined(ZERO_TO_ONE)\n"
    "  gl_Position.z = position.z * (1.0 / 16777215.0);\n"
    "#else\n"
    "  gl_Position.z = position.z * (2.0 / 16777215.0) - 1.0;\n"
    "#endif\n"
    "#elif defined(FIXED_DEPTH)\n"
    "#if defined(ZERO_TO_ONE)\n"
    "  gl_Position.z = position.z * (1.0 / 16777216.0);\n"
    "#else\n"
    "  gl_Position.z = position.z * (2.0 / 16777216.0) - 1.0;\n"
    "#endif\n"
    "#endif\n"
    "  pixel = color;\n"
    "  depth = position.z;\n"
    "  diffuse_rgba = diffuse;\n"
    "  uvq = vec4(uv, q, inv_w);\n"
    "  uvq1 = second_uvq;\n"
    "  uvq2 = third_uvq;\n"
    "  uvq3 = fourth_uvq;\n"
    "  d1_rgba = specular;\n"
    "  fog_f = fog_factor;\n"
    "  stq0 = stq0_in; stq1 = stq1_in; stq2 = stq2_in; stq3 = stq3_in;\n"
    "}\n";

static const char fragment_source[] =
    "flat in vec4 pixel;\n"
    "in highp float depth;\n"
    "in highp vec4 diffuse_rgba;\n"
    "in highp vec4 uvq;\n"
    "in highp vec3 uvq1;\n"
    "in highp vec3 uvq2;\n"
    "in highp vec3 uvq3;\n"
    "in highp vec4 d1_rgba;\n"
    "in highp float fog_f;\n"
    "in highp vec4 stq0, stq1, stq2, stq3;\n"
    "uniform int alpha_func;\n"
    "uniform int alpha_ref;\n"
    "#ifndef RESIDENT\n"
    "uniform int depth_func;\n"
    "uniform highp sampler2D depth_values;\n"
    "uniform highp usampler2D stencil_values;\n"
    "uniform int stencil_func;\n"
    "uniform int stencil_ref;\n"
    "uniform int stencil_mask;\n"
    "uniform int stencil_write_mask;\n"
    "#endif\n"
    "uniform highp sampler2D source_texels;\n"
    "uniform highp sampler2D second_texels;\n"
    "uniform highp sampler2D third_texels;\n"
    "uniform highp sampler2D fourth_texels;\n"
    "uniform highp sampler2DArray cube_texels;\n"
    "#ifdef VSH_W_DEPTH_EXPERIMENT\n"
    "uniform vec4 w_depth_params;\n"
    "uniform int w_depth_cull;\n"
    "#endif\n"
    "uniform int texture_count;\n"
    "#ifdef IMAGE_WRITES\n"
    "layout(binding=0, offset=0) uniform highp atomic_uint passed_pixels;\n"
    "uniform bool count_fragments;\n"
    "#ifndef RESIDENT\n"
    "layout(r32f, binding=0) coherent uniform highp image2D depth_image;\n"
    "layout(r32ui, binding=1) coherent uniform highp uimage2D writable_stencil;\n"
    "uniform int stencil_fail;\n"
    "uniform int stencil_zfail;\n"
    "uniform int stencil_zpass;\n"
    "uniform bool stencil_resident;\n"
    "uniform bool write_depth;\n"
    "#endif\n"
    "#endif\n"
    "#if defined(EARLY_FRAGMENT) || defined(EARLY_TESTS)\n"
    "layout(early_fragment_tests) in;\n"
    "#endif\n"
    "out vec4 frag;\n"
    "vec3 cube_coord(vec3 d) {\n"
    "  vec3 a = abs(d); vec2 st; float major; float face;\n"
    "  if (a.x >= a.y && a.x >= a.z) {\n"
    "    major = a.x; face = d.x > 0.0 ? 0.0 : 1.0;\n"
    "    st = vec2(d.x > 0.0 ? -d.z : d.z, -d.y);\n"
    "  } else if (a.y >= a.z) {\n"
    "    major = a.y; face = d.y > 0.0 ? 2.0 : 3.0;\n"
    "    st = vec2(d.x, d.y > 0.0 ? d.z : -d.z);\n"
    "  } else {\n"
    "    major = a.z; face = d.z > 0.0 ? 4.0 : 5.0;\n"
    "    st = vec2(d.z > 0.0 ? d.x : -d.x, -d.y);\n"
    "  }\n"
    "  return vec3((st / (major == 0.0 ? 1.0 : major) + 1.0) * 0.5, face);\n"
    "}\n"
    "#ifdef GENERIC\n"
    "uniform vec4 rc_c0[8];\n"
    "uniform vec4 rc_c1[8];\n"
    "uniform vec4 rc_final_c0, rc_final_c1, rc_fog_color;\n"
    "uniform vec2 rc_tex_scale[4];\n"
    "uniform vec4 rc_border_color[4];\n"
    "vec4 generic_combiner();\n"
    "#endif\n"
    "void main() {\n"
    "#if defined(VSH_W_DEPTH_EXPERIMENT) && defined(RESIDENT) && !defined(EARLY_TESTS)\n"
    "  float inv_w_slope = max(abs(dFdx(gl_FragCoord.w)), abs(dFdy(gl_FragCoord.w)));\n"
    "  float guest_depth = 3.402823e+38;\n"
    "  if (gl_FragCoord.w > 0.0) {\n"
    "    float guest_w = 1.0 / gl_FragCoord.w;\n"
    "    guest_depth = guest_w + w_depth_params.w;\n"
    "    if (w_depth_params.z != 0.0) guest_depth += w_depth_params.z * inv_w_slope * guest_w * guest_w;\n"
    "    if (isnan(guest_depth)) guest_depth = 3.402823e+38;\n"
    "  }\n"
    "  if (w_depth_cull != 0 && (guest_depth < w_depth_params.x || guest_depth > w_depth_params.y)) discard;\n"
    "  guest_depth = clamp(guest_depth, w_depth_params.x, w_depth_params.y);\n"
    "#endif\n"
    "#ifndef RESIDENT\n"
    "  ivec2 location = ivec2(gl_FragCoord.xy);\n"
    "  int old_stencil = 0;\n"
    "  bool stencil_failed = false, depth_failed = false;\n"
    "  if ((stencil_func >= 512 && stencil_func <= 519) || stencil_write_mask != 0) {\n"
    "#ifdef IMAGE_WRITES\n"
    "    old_stencil = int(stencil_resident ? imageLoad(writable_stencil, location).r\n"
    "                                              : texelFetch(stencil_values, location, 0).r);\n"
    "#else\n"
    "    old_stencil = int(texelFetch(stencil_values, location, 0).r);\n"
    "#endif\n"
    "    int stored = old_stencil & stencil_mask;\n"
    "    int ref = stencil_ref & stencil_mask;\n"
    "    stencil_failed = stencil_func == 512 ||\n"
    "        (stencil_func == 513 && ref >= stored) ||\n"
    "        (stencil_func == 514 && ref != stored) ||\n"
    "        (stencil_func == 515 && ref > stored) ||\n"
    "        (stencil_func == 516 && ref <= stored) ||\n"
    "        (stencil_func == 517 && ref == stored) ||\n"
    "        (stencil_func == 518 && ref < stored);\n"
    "  }\n"
    "  if (depth_func >= 512 && depth_func <= 518) {\n"
    "#ifdef IMAGE_WRITES\n"
    "    float stored = write_depth ? imageLoad(depth_image, location).r\n"
    "                               : texelFetch(depth_values, location, 0).r;\n"
    "#else\n"
    "    float stored = texelFetch(depth_values, location, 0).r;\n"
    "#endif\n"
    "    depth_failed = depth_func == 512 ||\n"
    "        (depth_func == 513 && !(depth < stored)) ||\n"
    "        (depth_func == 514 && depth != stored) ||\n"
    "        (depth_func == 515 && !(depth <= stored)) ||\n"
    "        (depth_func == 516 && !(depth > stored)) ||\n"
    "        (depth_func == 517 && depth == stored) ||\n"
    "        (depth_func == 518 && !(depth >= stored));\n"
    "  }\n"
    "  if (stencil_write_mask == 0 && (stencil_failed || depth_failed)) discard;\n"
    "#endif\n"
    "  vec4 shaded = pixel;\n"
    "#ifdef VARYING_COLOR\n"
    "  shaded = clamp(diffuse_rgba, 0.0, 1.0);\n"
    "  shaded = floor(shaded * 255.0 + 0.5) / 255.0;\n"
    "#elif defined(GENERIC)\n"
    "  shaded = generic_combiner();\n"
    "  shaded = floor(shaded * 255.0 + 0.5) / 255.0;\n"
    "#else\n"
    "  if (texture_count != 0) {\n"
    "    float divisor = uvq.z != 0.0 ? uvq.z : uvq.w;\n"
    "    vec4 texel = texture(source_texels, uvq.xy / divisor);\n"
    "    if (texture_count == 2) {\n"
    "      float divisor1 = uvq1.z != 0.0 ? uvq1.z : uvq.w;\n"
    "      float blue1 = texture(second_texels, uvq1.xy / divisor1).r;\n"
    "      float inv = 1.0 - min(texel.r + blue1, 1.0);\n"
    "      shaded = vec4(inv * inv);\n"
    "    } else if (texture_count == 4) {\n"
    "      float divisor1 = uvq1.z != 0.0 ? uvq1.z : uvq.w;\n"
    "      float divisor3 = uvq3.z != 0.0 ? uvq3.z : uvq.w;\n"
    "      vec3 normal = texture(second_texels, uvq1.xy / divisor1).rgb;\n"
    "      vec3 cube = texture(cube_texels, cube_coord(uvq2)).rgb;\n"
    "      vec4 emissive = texture(fourth_texels, uvq3.xy / divisor3);\n"
    "      float light = clamp(2.0 * dot(cube - 0.5, 2.0 * normal - 1.0), 0.0, 1.0);\n"
    "      vec3 color = clamp(2.0 * max(diffuse_rgba.bgr, 0.0) * texel.rgb, 0.0, 1.0);\n"
    "      shaded = vec4(clamp(color * light * emissive.a + emissive.rgb, 0.0, 1.0),\n"
    "                    texel.a * emissive.a);\n"
    "    } else if (texture_count == 5) {\n"
    "      float divisor1 = uvq1.z != 0.0 ? uvq1.z : uvq.w;\n"
    "      vec3 normal = texture(second_texels, uvq1.xy / divisor1).rgb;\n"
    "      vec3 cube = texture(cube_texels, cube_coord(uvq2)).rgb;\n"
    "      float light = clamp(2.0 * dot(cube - 0.5, 2.0 * normal - 1.0), 0.0, 1.0);\n"
    "      vec3 color = clamp(2.0 * max(diffuse_rgba.bgr, 0.0) * texel.rgb, 0.0, 1.0);\n"
    "      shaded = vec4(color * light, texel.a);\n"
    "    } else {\n"
    "      shaded = clamp(texel * max(diffuse_rgba.bgra, 0.0), 0.0, 1.0);\n"
    "      if (texture_count == 3) {\n"
    "        float divisor1 = uvq1.z != 0.0 ? uvq1.z : uvq.w;\n"
    "        float divisor2 = uvq2.z != 0.0 ? uvq2.z : uvq.w;\n"
    "        shaded *= texture(second_texels, uvq1.xy / divisor1);\n"
    "        shaded *= texture(third_texels, uvq2.xy / divisor2);\n"
    "      }\n"
    "    }\n"
    "    shaded = floor(shaded * 255.0 + 0.5) / 255.0;\n"
    "  }\n"
    "#endif\n"
    "  int alpha = int(shaded.a * 255.0 + 0.5);\n"
    "  if (alpha_func == 512 ||\n"
    "      (alpha_func == 513 && alpha >= alpha_ref) ||\n"
    "      (alpha_func == 514 && alpha != alpha_ref) ||\n"
    "      (alpha_func == 515 && alpha > alpha_ref) ||\n"
    "      (alpha_func == 516 && alpha <= alpha_ref) ||\n"
    "      (alpha_func == 517 && alpha == alpha_ref) ||\n"
    "      (alpha_func == 518 && alpha < alpha_ref)) discard;\n"
    "#ifdef IMAGE_WRITES\n"
    "#ifndef RESIDENT\n"
    "  if (stencil_write_mask != 0) {\n"
    "    int op = stencil_failed ? stencil_fail : (depth_failed ? stencil_zfail : stencil_zpass);\n"
    "    int next = old_stencil;\n"
    "    if (op == 0) next = 0;\n"
    "    else if (op == 7681) next = stencil_ref;\n"
    "    else if (op == 7682) next = min(255, old_stencil + 1);\n"
    "    else if (op == 7683) next = max(0, old_stencil - 1);\n"
    "    else if (op == 5386) next = old_stencil ^ 255;\n"
    "    else if (op == 34055) next = (old_stencil + 1) & 255;\n"
    "    else if (op == 34056) next = (old_stencil - 1) & 255;\n"
    "    next = (next & stencil_write_mask) | (old_stencil & ~stencil_write_mask);\n"
    "    if (next != old_stencil) imageStore(writable_stencil, location, uvec4(uint(next)));\n"
    "  }\n"
    "  if (stencil_failed || depth_failed) discard;\n"
    "  if (write_depth) imageStore(depth_image, ivec2(gl_FragCoord.xy), vec4(depth));\n"
    "#endif\n"
    "  if (count_fragments) atomicCounterIncrement(passed_pixels);\n"
    "#endif\n"
    "#if defined(VSH_W_DEPTH_EXPERIMENT) && defined(RESIDENT) && !defined(EARLY_TESTS)\n"
    "#ifdef VSH_W_DEPTH_QUANTIZE\n"
    "  gl_FragDepth = uintBitsToFloat(floatBitsToUint(floor(clamp(guest_depth, 0.0, 16777215.0)) / 16777216.0) + 1u);\n"
    "#else\n"
    "  gl_FragDepth = clamp(guest_depth * (1.0 / 16777215.0), 0.0, 1.0);\n"
    "#endif\n"
    "#endif\n"
    "  frag = shaded;\n"
    "}\n";

static GLuint compile_shader_parts(GLenum type, const char *source, const char *prefix,
                                   const char *suffix)
{
    GLuint shader = glCreateShader(type);
    GLint ok = 0;
    /* Desktop GLSL rejects a precision statement. GLES fragment shaders
     * require one, and have no default. */
    const char *precision = "";
#ifndef __APPLE__
    if (!s_desktop_gl && type == GL_FRAGMENT_SHADER)
        precision = "precision highp float;\n";
#endif
    const char *parts[] = {prefix, precision, source, suffix ? suffix : ""};
    glShaderSource(shader, 4, parts, NULL);
    glCompileShader(shader);
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLchar log[512] = {0};
        glGetShaderInfoLog(shader, sizeof log, NULL, log);
        fprintf(stderr, "[NV2A GL] shader compilation failed: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint compile_shader(GLenum type, const char *source, const char *prefix)
{
    return compile_shader_parts(type, source, prefix, NULL);
}

static GLuint link_program_suffix(const char *vertex_source, const char *fragment_source,
                                  const char *prefix, const char *fragment_suffix)
{
    GLuint vertex = compile_shader(GL_VERTEX_SHADER, vertex_source, prefix);
    GLuint fragment = compile_shader_parts(GL_FRAGMENT_SHADER, fragment_source, prefix,
                                           fragment_suffix);
    GLuint id = 0;
    GLint linked = 0;
    if (vertex && fragment) {
        id = glCreateProgram();
        glAttachShader(id, vertex);
        glAttachShader(id, fragment);
        glLinkProgram(id);
        glGetProgramiv(id, GL_LINK_STATUS, &linked);
    }
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    if (!linked) {
        if (id) {
            GLchar log[512] = {0};
            glGetProgramInfoLog(id, sizeof log, NULL, log);
            fprintf(stderr, "[NV2A GL] program link failed: %s\n", log);
        }
        glDeleteProgram(id);
        return 0;
    }
    return id;
}

static GLuint link_program(const char *vertex_source, const char *fragment_source,
                           const char *prefix)
{
    return link_program_suffix(vertex_source, fragment_source, prefix, NULL);
}

static const char *variant_prefix[5];

static float gl_ui_pillarbox_scale(void)
{
    float aspect = nv2a_render_config_ws_aspect();
    return aspect > 0.0f ? (4.0f / 3.0f) / aspect : 1.0f;
}

static int setup_program(struct DrawProgram *program, GLuint id)
{
    program->id = id;
    program->width = program->height = 0;
    program->surface_size = glGetUniformLocation(id, "surface_size");
    program->ui_x = glGetUniformLocation(id, "ui_x");
    static const char *const names[] = {
        [DRAW_TEXTURES] = "texture_count", [DRAW_DEPTH_FUNC] = "depth_func",
        [DRAW_DEPTH_WRITE] = "write_depth", [DRAW_COUNT] = "count_fragments",
        [DRAW_ALPHA_FUNC] = "alpha_func", [DRAW_ALPHA_REF] = "alpha_ref",
        [DRAW_STENCIL_FUNC] = "stencil_func", [DRAW_STENCIL_REF] = "stencil_ref",
        [DRAW_STENCIL_MASK] = "stencil_mask",
        [DRAW_STENCIL_WRITE_MASK] = "stencil_write_mask", [DRAW_STENCIL_FAIL] = "stencil_fail",
        [DRAW_STENCIL_ZFAIL] = "stencil_zfail", [DRAW_STENCIL_ZPASS] = "stencil_zpass",
        [DRAW_STENCIL_RESIDENT] = "stencil_resident",
    };
    for (unsigned i = 0; i < DRAW_UNIFORMS; i++) {
        program->locations[i] = glGetUniformLocation(id, names[i]);
        program->values[i] = 0;
    }
    use_program(id);
    glUniform1i(glGetUniformLocation(id, "depth_values"), 1);
    glUniform1i(glGetUniformLocation(id, "source_texels"), 2);
    glUniform1i(glGetUniformLocation(id, "second_texels"), 3);
    glUniform1i(glGetUniformLocation(id, "third_texels"), 5);
    glUniform1i(glGetUniformLocation(id, "fourth_texels"), 6);
    glUniform1i(glGetUniformLocation(id, "cube_texels"), 7);
    glUniform1i(glGetUniformLocation(id, "stencil_values"), 8);
    return 1;
}

static int create_program(int index, const char *prefix)
{
    GLuint id = link_program(vertex_source, fragment_source, prefix);
    if (!id)
        return 0;
    variant_prefix[index] = prefix;
    return setup_program(&programs[index], id);
}

/* One line per failed gate, with the GL error it left behind, so a driver
 * that cannot build the resident path says which piece it refused. */
static void resident_setup_skip(const char *why)
{
    fprintf(stderr, "[NV2A GL] resident setup skipped: %s (gl error 0x%04X)\n",
            why, (unsigned)glGetError());
}

static void prepare_fixed_depth(void)
{
    static const char triangle[] =
        "void main() {\n"
        "  vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0,\n"
        "                gl_VertexID == 2 ? 3.0 : -1.0);\n"
        "  gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n";
    static const char import[] =
        "uniform highp sampler2D values;\n"
        "void main() {\n"
        "  float z = texelFetch(values, ivec2(gl_FragCoord.xy), 0).r;\n"
        "  gl_FragDepth = isnan(z) ? 0.0 : clamp(z * (1.0 / 16777216.0), 0.0, 1.0);\n"
        "}\n";
    static const char export[] =
        "uniform highp sampler2D values; out float result;\n"
        "void main() { result = texelFetch(values, ivec2(gl_FragCoord.xy), 0).r; }\n";

#ifdef __APPLE__
    /* No clip control and no image load/store. Window z is the default
     * [-1, 1] mapping, and depth/stencil are the hardware tests.
     * The prefix has to be a string literal: a char array does not
     * concatenate with the following literal. */
    if (!getenv("RECOMP_NV2A_FIXED_DEPTH")) {
        resident_setup_skip("RECOMP_NV2A_FIXED_DEPTH is unset");
        return;
    }
    if (!create_program(2, "#version 410 core\n#define highp\n#define mediump\n"
                           "#define lowp\n#define FIXED_DEPTH\n")) {
        resident_setup_skip("fixed-depth program 2 did not link");
        return;
    }
    create_program(3, "#version 410 core\n#define highp\n#define mediump\n"
                      "#define lowp\n#define FIXED_DEPTH\n#define RESIDENT\n");
    depth_import_program = link_program(triangle, import,
        "#version 410 core\n#define highp\n#define mediump\n#define lowp\n");
    depth_export_program = link_program(triangle, export,
        "#version 410 core\n#define highp\n#define mediump\n#define lowp\n");
#else
    if (s_desktop_gl) {
        /* The GLES programs in desktop GLSL 4.20: image load/store, atomic
         * counters and early_fragment_tests are all core there. */
        static const char header[] =
            "#version 420 core\n#define highp\n#define mediump\n#define lowp\n";
        if (!getenv("RECOMP_NV2A_FIXED_DEPTH")) {
            resident_setup_skip("RECOMP_NV2A_FIXED_DEPTH is unset");
            return;
        }
        if (!counter_buffer) {
            resident_setup_skip("atomic counter buffer was not created "
                                "(IMAGE_WRITES program 1 failed)");
            return;
        }
        if (!clip_control_available()) {
            resident_setup_skip("GL_ARB_clip_control is missing");
            return;
        }
        if (!create_program(2, "#version 420 core\n#define highp\n#define mediump\n"
                               "#define lowp\n#define IMAGE_WRITES\n#define FIXED_DEPTH\n"
                               "#define EARLY_FRAGMENT\n#define ZERO_TO_ONE\n")) {
            resident_setup_skip("fixed-depth program 2 did not link");
            return;
        }
        create_program(3, "#version 420 core\n#define highp\n#define mediump\n#define lowp\n"
                          "#define IMAGE_WRITES\n#define FIXED_DEPTH\n"
                          "#define RESIDENT\n#define ZERO_TO_ONE\n");
        create_program(4, "#version 420 core\n#define highp\n#define mediump\n#define lowp\n"
                          "#define IMAGE_WRITES\n#define FIXED_DEPTH\n"
                          "#define RESIDENT\n#define EARLY_TESTS\n#define ZERO_TO_ONE\n");
        depth_import_program = link_program(triangle, import, header);
        depth_export_program = link_program(triangle, export, header);
    } else {
        if (!getenv("RECOMP_NV2A_FIXED_DEPTH")) {
            resident_setup_skip("RECOMP_NV2A_FIXED_DEPTH is unset");
            return;
        }
        if (!counter_buffer) {
            resident_setup_skip("atomic counter buffer was not created "
                                "(IMAGE_WRITES program 1 failed)");
            return;
        }
        if (!epoxy_has_gl_extension("GL_EXT_clip_control")) {
            resident_setup_skip("GL_EXT_clip_control is missing");
            return;
        }
        if (!create_program(2, "#version 310 es\n#define IMAGE_WRITES\n#define FIXED_DEPTH\n"
                               "#define EARLY_FRAGMENT\n#define ZERO_TO_ONE\n")) {
            resident_setup_skip("fixed-depth program 2 did not link");
            return;
        }
        /* Resident depth-stencil: hardware tests, no early tests unless the
         * draw counts fragments. */
        create_program(3, "#version 310 es\n#define IMAGE_WRITES\n#define FIXED_DEPTH\n"
                          "#define RESIDENT\n#define ZERO_TO_ONE\n");
        create_program(4, "#version 310 es\n#define IMAGE_WRITES\n#define FIXED_DEPTH\n"
                          "#define RESIDENT\n#define EARLY_TESTS\n#define ZERO_TO_ONE\n");
        depth_import_program = link_program(triangle, import, "#version 300 es\n");
        depth_export_program = link_program(triangle, export, "#version 300 es\n");
    }
#endif
    if (!depth_import_program || !depth_export_program)
        return;
    use_program(depth_import_program);
    glUniform1i(glGetUniformLocation(depth_import_program, "values"), 1);
    use_program(depth_export_program);
    glUniform1i(glGetUniformLocation(depth_export_program, "values"), 4);
    glGenTextures(1, &fixed_depth_texture);
    /* Desktop GL reads the depth buffer in core; GLES needs GL_NV_read_depth. */
    read_fixed_depth_directly = s_desktop_gl ||
                                epoxy_has_gl_extension("GL_NV_read_depth");
    upload_fixed_depth_directly = getenv("RECOMP_NV2A_DIRECT_DEPTH_UPLOAD") != NULL;
}

#ifndef __APPLE__
static EGLDisplay s_egl_display = EGL_NO_DISPLAY;
static EGLContext s_egl_context = EGL_NO_CONTEXT;
static EGLSurface s_egl_surface = EGL_NO_SURFACE;
#endif
static int diag_finish_state(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_FINISH_STATE") != NULL;
    return v;
}
static int diag_match_zsize(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_MATCH_ZSIZE") != NULL;
    return v;
}
static int diag_no_vis(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_NO_VIS") != NULL;
    return v;
}
static int diag_no_unsync(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_NO_UNSYNC") != NULL;
    return v;
}
static int diag_finish_639(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_FINISH_639") != NULL;
    return v;
}
static int diag_finish_phase(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_FINISH_PHASE") != NULL;
    return v;
}
static int diag_finish_stencil(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_FINISH_STENCIL") != NULL;
    return v;
}
static int diag_no_stencil(void)
{
    static int v = -1;
    if (v < 0) v = getenv("RECOMP_NV2A_DIAG_NO_STENCIL") != NULL;
    return v;
}
#ifdef __APPLE__
static CGLContextObj s_cgl;
enum { VIS_QUERY_POOL = 256, VIS_REPORT_RING = 128 };
typedef struct {
    uint32_t guest_va;
    uint64_t stamp;
    uint32_t cpu_count;
    uint32_t clear_gen;
    unsigned q_first;
    unsigned q_count;
} PendingVisReport;
static GLuint vis_pool[VIS_QUERY_POOL];
static int visibility_query_ready;
static int vis_query_open;
static unsigned vis_q_head, vis_q_tail;
static unsigned vis_cur_first, vis_cur_count;
static PendingVisReport vis_reports[VIS_REPORT_RING];
static unsigned vis_rep_head, vis_rep_tail, vis_flushed_tail;
static uint32_t vis_clear_gen = 1, vis_resolved_gen = 0, vis_resolved_sum = 0;
static unsigned vis_async_submitted, vis_async_resolved;
static int need_tex_barrier;
static unsigned barrier_targets_mask;
static int tex_barrier_ok = -1;
static int finish_sync_mode = -1;
static int want_finish_sync(void)
{
    if (finish_sync_mode < 0)
        finish_sync_mode = getenv("RECOMP_NV2A_FINISH_SYNC") != NULL;
    return finish_sync_mode;
}
static int cur_vao_is_vsh;
void nv2a_gl_poll_visibility(int wait_all);
static int cur_clip_dist_on;
#endif

/* The GL VSH path shares a few pieces of resident state with the macOS flat
 * path.  On Linux the same state is simple: the VSH path owns the VAO and the
 * clip-distance flag, the flat path does not need a texture barrier, and the
 * visibility queries are optional.  Keep the names and semantics identical so
 * the shader code can be compiled unchanged. */
#ifndef __APPLE__
static int need_tex_barrier;
static unsigned barrier_targets_mask;
static int cur_vao_is_vsh;
static int cur_clip_dist_on;
static int finish_sync_mode = -1;
static int want_finish_sync(void)
{
    if (finish_sync_mode < 0)
        finish_sync_mode = getenv("RECOMP_NV2A_FINISH_SYNC") != NULL;
    return finish_sync_mode;
}
static void vis_query_pause(void) {}
static void vis_query_begin(void) {}
#endif

static void gl_context_shutdown(void)
{
#ifdef __APPLE__
    if (s_cgl) {
        CGLSetCurrentContext(NULL);
        CGLReleaseContext(s_cgl);
        s_cgl = NULL;
    }
#else
    if (s_egl_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(s_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (s_egl_context != EGL_NO_CONTEXT)
            eglDestroyContext(s_egl_display, s_egl_context);
        if (s_egl_surface != EGL_NO_SURFACE)
            eglDestroySurface(s_egl_display, s_egl_surface);
        eglTerminate(s_egl_display);
    }
    s_egl_display = EGL_NO_DISPLAY;
    s_egl_context = EGL_NO_CONTEXT;
    s_egl_surface = EGL_NO_SURFACE;
#endif
}

static int gl_context_init(void)
{
#ifdef __APPLE__
    CGLPixelFormatAttribute attrs[] = {
        kCGLPFAAccelerated,
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
        kCGLPFAColorSize, (CGLPixelFormatAttribute)24,
        kCGLPFAAlphaSize, (CGLPixelFormatAttribute)8,
        kCGLPFADepthSize, (CGLPixelFormatAttribute)24,
        kCGLPFAStencilSize, (CGLPixelFormatAttribute)8,
        0
    };
    CGLPixelFormatObj pix = NULL;
    GLint npix = 0;

    if (CGLChoosePixelFormat(attrs, &pix, &npix) != kCGLNoError || !pix)
        return 0;
    if (CGLCreateContext(pix, NULL, &s_cgl) != kCGLNoError || !s_cgl) {
        CGLReleasePixelFormat(pix);
        return 0;
    }
    CGLReleasePixelFormat(pix);
    if (CGLSetCurrentContext(s_cgl) != kCGLNoError)
        return 0;
    return 1;
#else
    /* Desktop GL 4.5 core, not GLES 3.x: depth and depth-stencil glReadPixels
     * are core there, where GLES needs GL_NV_read_depth_stencil, which
     * radeonsi does not expose. RECOMP_NV2A_GL_API=es keeps the GLES context. */
    const char *api = getenv("RECOMP_NV2A_GL_API");
    int want_desktop = !(api && strcmp(api, "es") == 0);
    const EGLint es_config_attributes[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE
    };
    const EGLint gl_config_attributes[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE
    };
    const EGLint pbuffer_attributes[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    const EGLint es_context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    const EGLint gl_context_attributes[] = {
        EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
    };
    EGLConfig config;
    EGLint count;

    if (epoxy_has_egl_extension(EGL_NO_DISPLAY, "EGL_EXT_platform_base") &&
        epoxy_has_egl_extension(EGL_NO_DISPLAY, "EGL_MESA_platform_surfaceless"))
        s_egl_display = eglGetPlatformDisplayEXT(EGL_PLATFORM_SURFACELESS_MESA,
                                                 EGL_DEFAULT_DISPLAY, NULL);
    if (s_egl_display == EGL_NO_DISPLAY || !eglInitialize(s_egl_display, NULL, NULL)) {
        s_egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (s_egl_display == EGL_NO_DISPLAY || !eglInitialize(s_egl_display, NULL, NULL))
            return 0;
    }
    s_desktop_gl = 0;
    if (want_desktop && eglBindAPI(EGL_OPENGL_API) &&
        eglChooseConfig(s_egl_display, gl_config_attributes, &config, 1, &count) && count) {
        s_egl_surface = eglCreatePbufferSurface(s_egl_display, config, pbuffer_attributes);
        s_egl_context = eglCreateContext(s_egl_display, config, EGL_NO_CONTEXT,
                                         gl_context_attributes);
        if (s_egl_surface != EGL_NO_SURFACE && s_egl_context != EGL_NO_CONTEXT &&
            eglMakeCurrent(s_egl_display, s_egl_surface, s_egl_surface, s_egl_context)) {
            s_desktop_gl = 1;
            return 1;
        }
        /* Fall back to GLES rather than leaving the renderer off. */
        if (s_egl_context != EGL_NO_CONTEXT)
            eglDestroyContext(s_egl_display, s_egl_context);
        if (s_egl_surface != EGL_NO_SURFACE)
            eglDestroySurface(s_egl_display, s_egl_surface);
        s_egl_context = EGL_NO_CONTEXT;
        s_egl_surface = EGL_NO_SURFACE;
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglChooseConfig(s_egl_display, es_config_attributes, &config, 1, &count) || !count)
        return 0;
    s_egl_surface = eglCreatePbufferSurface(s_egl_display, config, pbuffer_attributes);
    s_egl_context = eglCreateContext(s_egl_display, config, EGL_NO_CONTEXT,
                                     es_context_attributes);
    if (s_egl_surface == EGL_NO_SURFACE || s_egl_context == EGL_NO_CONTEXT ||
        !eglMakeCurrent(s_egl_display, s_egl_surface, s_egl_surface, s_egl_context))
        return 0;
    return 1;
#endif
}

static int initialize(void)
{
    if (!gl_context_init())
        goto fail;
#ifdef __APPLE__
    if (!create_program(0, "#version 410 core\n#define highp\n#define mediump\n#define lowp\n"))
        goto fail;
#else
    if (s_desktop_gl) {
        if (!create_program(0, "#version 420 core\n#define highp\n#define mediump\n"
                                "#define lowp\n"))
            goto fail;
        if (create_program(1, "#version 420 core\n#define highp\n#define mediump\n"
                               "#define lowp\n#define IMAGE_WRITES\n")) {
            const uint32_t zero = 0;
            glGenBuffers(1, &counter_buffer);
            glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, counter_buffer);
            glBufferData(GL_ATOMIC_COUNTER_BUFFER, sizeof zero, &zero, GL_STREAM_READ);
        }
    } else {
        if (!create_program(0, "#version 300 es\n"))
            goto fail;
        if (epoxy_gl_version() >= 31 &&
            create_program(1, "#version 310 es\n#define IMAGE_WRITES\n")) {
            const uint32_t zero = 0;
            glGenBuffers(1, &counter_buffer);
            glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, counter_buffer);
            glBufferData(GL_ATOMIC_COUNTER_BUFFER, sizeof zero, &zero, GL_STREAM_READ);
        }
    }
#endif
    prepare_fixed_depth();
    if (getenv("RECOMP_NV2A_PBO"))
        glGenBuffers(1, &pack_buffer);
    {
        /* Desktop GL submits every draw from the CPU, so publishing each
         * surface inside the draw loop is what caps it near 2 fps. Deferred
         * publication is the default there; `=0` restores the old behavior. */
        const char *defer = getenv("RECOMP_NV2A_DEFER_COLOR");
        defer_color = defer ? defer[0] != '0' : s_desktop_gl != 0;
    }
    timing_enabled = getenv("RECOMP_PB_TIMING") != NULL;
#ifdef __APPLE__
    /* Occlusion queries stand in for the atomic counter. A non-zero id is
     * the "counting is available" flag the draw path already tests. */
    if (getenv("RECOMP_NV2A_DEFER_VISIBILITY"))
        visibility_buffer = 1;
#else
    {
        /* Deferring the occlusion result is what lets a counting draw stay in
         * the deferred path; without it nearly every draw publishes at once. */
        const char *vis = getenv("RECOMP_NV2A_DEFER_VISIBILITY");
        if (counter_buffer && (vis ? vis[0] != '0' : s_desktop_gl != 0))
            glGenBuffers(1, &visibility_buffer);
    }
#endif

    glGenFramebuffers(1, &framebuffer);
    glGenFramebuffers(1, &readback_framebuffer);
    glGenFramebuffers(1, &depth_read_framebuffer);
    glGenTextures(1, &color_texture);
    glGenTextures(1, &depth_texture);
    glGenTextures(1, &stencil_texture);
    glGenFramebuffers(1, &stencil_framebuffer);
    /* D3D/NV2A flat shading takes the triangle's first vertex; desktop GL
     * defaults to the last. This title never sends SET_SHADE_MODE (no 0x1D78
     * in the method histogram), so it draws smooth and nothing here changes
     * today -- but a title that does use flat shading would otherwise take
     * every per-triangle colour from the wrong corner. */
    if (epoxy_has_gl_extension("GL_ARB_provoking_vertex") ||
        epoxy_has_gl_extension("GL_VERSION_3_2"))
        glProvokingVertex(GL_FIRST_VERTEX_CONVENTION);
    glGenTextures(4 * SOURCE_TEX_RING, &source_textures[0][0]);
    glGenTextures(1, &cube_source);
    glGenVertexArrays(1, &vertex_array);
    glGenBuffers(1, &vertex_buffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, color_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, depth_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    {
        const float zero_f = 0.0f;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, 1, 1, 0, GL_RED, GL_FLOAT, &zero_f);
    }
    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, stencil_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    {
        const uint8_t zero = 0;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, 1, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, &zero);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(vertex_array);
    glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, base.x));
    /* Little-endian guest ARGB is stored as B,G,R,A bytes. Keep that byte
     * order throughout upload, shading and readback. */
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, base.diffuse));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, color));
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, base.u));
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, base.rhw));
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, inv_w));
    glVertexAttribPointer(6, 3, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, uvq1));
    glVertexAttribPointer(7, 3, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, uvq2));
    glVertexAttribPointer(8, 3, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, uvq3));
    glVertexAttribPointer(9, 4, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, d1));
    glVertexAttribPointer(10, 1, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                          (const void *)offsetof(Nv2aAccelVertex, fog));
    for (GLuint stage = 0; stage < 4; stage++)
        glVertexAttribPointer(11 + stage, 4, GL_FLOAT, GL_FALSE, sizeof(Nv2aAccelVertex),
                              (const void *)(offsetof(Nv2aAccelVertex, stq) +
                                             stage * 4 * sizeof(float)));
    for (GLuint attribute = 0; attribute < 15; attribute++)
        glEnableVertexAttribArray(attribute);
    glDisable(GL_DITHER);
#ifdef __APPLE__
    if (!getenv("RECOMP_NV2A_NO_DEPTH_CLAMP")) {
        glEnable(GL_DEPTH_CLAMP);
        if (glGetError() == GL_NO_ERROR)
            depth_clamp = 1;
    }
#else
    if (!getenv("RECOMP_NV2A_NO_DEPTH_CLAMP") &&
        (s_desktop_gl || epoxy_has_gl_extension("GL_EXT_depth_clamp"))) {
        /* Core in desktop GL 3.2; GLES needs the extension. */
        glEnable(s_desktop_gl ? GL_DEPTH_CLAMP : GL_DEPTH_CLAMP_EXT);
        depth_clamp = 1;
    }
#endif
    if (glGetError() != GL_NO_ERROR)
        goto fail;
    fprintf(stderr, "[NV2A GL] offscreen renderer: %s\n", glGetString(GL_RENDERER));
#ifndef __APPLE__
    fprintf(stderr, "[NV2A GL] context: %s %s\n",
            s_desktop_gl ? "desktop GL" : "OpenGL ES", glGetString(GL_VERSION));
#endif
    return 1;

fail:
    gl_context_shutdown();
    return 0;
}

int nv2a_gl_probe(void)
{
    if (initialize())
        return 0;
    fprintf(stderr, "[NV2A GL] context initialization failed\n");
    return 1;
}

static int supported_blend_factor(uint32_t factor)
{
    return factor == GL_ZERO || factor == GL_ONE ||
           (factor >= GL_SRC_COLOR && factor <= GL_ONE_MINUS_DST_COLOR);
}

static GLenum texture_wrap(uint32_t mode)
{
    if (mode == 1)
        return GL_REPEAT;
    if (mode == 2)
        return GL_MIRRORED_REPEAT;
    return GL_CLAMP_TO_EDGE;
}

/* Contiguous base-level formats that need no external palette. Other formats
 * can still upload through the decoder without entering the cache. */
static size_t texture_source_bytes(const Nv2aTexture *t)
{
    size_t row;
    switch (t->color) {
    case 0x0C: case 0x0E: case 0x0F:
        return ((t->width + 3) / 4) * ((t->height + 3) / 4) *
               (t->color == 0x0C ? 8u : 16u);
    case 0x00: case 0x0B: case 0x19: /* Swizzled L8, P8, A8 */
    case 0x02: case 0x03: case 0x04: case 0x05: /* Swizzled 16-bit */
    case 0x06: case 0x07: /* Swizzled A8R8G8B8, X8R8G8B8 */
        if ((t->width & (t->width - 1)) || (t->height & (t->height - 1)))
            return 0;
        return (size_t)t->width * t->height *
               (t->color == 0x06 || t->color == 0x07 ? 4u :
                (t->color >= 0x02 && t->color <= 0x05 ? 2u : 1u));
    case 0x12: case 0x1E: /* Linear ARGB, XRGB */
        row = (size_t)t->width * 4;
        break;
    case 0x10: case 0x11: case 0x1C: case 0x1D: /* Linear 16-bit */
        row = (size_t)t->width * 2;
        break;
    case 0x24: case 0x25: /* Linear YUV 4:2:2 (YUY2, UYVY) */
        row = ((size_t)(t->width + 1u) & ~(size_t)1u) * 2u;
        break;
    case 0x13: case 0x1F: /* Linear L8, A8 */
        row = t->width;
        break;
    default:
        return 0;
    }
    if (t->pitch < row)
        return 0;
    return (size_t)(t->height - 1) * t->pitch + row;
}

static void invalidate_textures(uint32_t address, uint64_t bytes);
static void set_texture_swizzle(GLenum target, int swap_rb, int opaque);
static uint64_t hash_bytes(const uint8_t *p, size_t n, uint64_t seed);

static void rect_union(Rect *a, Rect b)
{
    if (b.left < a->left) a->left = b.left;
    if (b.bottom < a->bottom) a->bottom = b.bottom;
    if (b.right > a->right) a->right = b.right;
    if (b.top > a->top) a->top = b.top;
}

/* Guest bytes spanned by rows [bottom, top) of a target. */
static int target_rows_overlap(const ColorTarget *t, Rect r, uint32_t address, uint64_t bytes)
{
    const Nv2aSurface *surface = &t->surface;
    uint32_t at = address & 0x03FFFFFFu;
    uint32_t base = surface->color_va & 0x03FFFFFFu;
    if (!bytes)
        return 1;
    uint64_t lo = (uint64_t)base + (uint64_t)r.bottom * surface->pitch + (uint64_t)r.left * 4u;
    uint64_t hi = (uint64_t)base + (uint64_t)(r.top ? r.top - 1 : 0) * surface->pitch +
                  (uint64_t)r.right * 4u;
    if ((uint64_t)at + bytes <= lo || at >= hi)
        return 0;
    unsigned row_bytes = (r.right - r.left) * 4u;
    for (unsigned y = r.bottom; y < r.top; y++) {
        uint64_t row = (uint64_t)base + (uint64_t)y * surface->pitch + (uint64_t)r.left * 4u;
        if (row < (uint64_t)at + bytes && row + row_bytes > at)
            return 1;
    }
    return 0;
}

static uint64_t target_guest_hash(const ColorTarget *t)
{
    const Nv2aSurface *surface = &t->surface;
    const uint8_t *rows = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                            surface->color_va) +
                          (size_t)t->valid.bottom * surface->pitch;
    return hash_bytes(rows, (size_t)(t->valid.top - t->valid.bottom) * surface->pitch,
                      t->valid.left | (uint64_t)t->valid.right << 16);
}

/* Fast guest-RAM fingerprint sampled when a ColorTarget first becomes dirty.
 * While color writes stay deferred on the GPU, untouched guest RAM keeps this
 * exact fingerprint; if the guest CPU repurposes the buffer (e.g. via an
 * internal sub-allocator that does not call MmFreeContiguousMemory), the
 * fingerprint changes and non-scanout flushes discard instead of overwriting
 * the newly uploaded guest data. */
static uint64_t target_dirty_probe_hash(const ColorTarget *t)
{
    const Nv2aSurface *surface = &t->surface;
    Rect r = t->dirty_probe;
    if (r.right <= r.left || r.top <= r.bottom || !surface->pitch)
        return 0;
    const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                            surface->color_va);
    size_t row_bytes = (size_t)(r.right - r.left) * 4u;
    size_t span = row_bytes < 64u ? row_bytes : 64u;
    unsigned rows[3];
    rows[0] = r.bottom;
    rows[1] = r.bottom + (r.top - r.bottom) / 2u;
    rows[2] = r.top - 1u;
    uint64_t h = ((uint64_t)r.left << 32) | ((uint64_t)r.bottom << 16) | r.top;
    for (unsigned i = 0; i < 3; i++) {
        const uint8_t *p = base + (size_t)rows[i] * surface->pitch + (size_t)r.left * 4u;
        h = hash_bytes(p, span, h);
    }
    return h;
}

static void mark_target_dirty(ColorTarget *t, Rect r)
{
    if (t->has_dirty) {
        rect_union(&t->dirty, r);
        return;
    }
    t->dirty = r;
    t->dirty_probe = r;
    t->dirty_guest_hash = target_dirty_probe_hash(t);
    t->has_dirty = 1;
}

static void discard_target(ColorTarget *t)
{
    t->has_dirty = 0;
    t->has_valid = 0;
    t->needs_barrier = 0;
    t->serial++;
}

static int target_guest_repurposed(const ColorTarget *t)
{
    return t->has_dirty && target_dirty_probe_hash(t) != t->dirty_guest_hash;
}

void nv2a_gl_discard_range(uint32_t address, uint64_t bytes)
{
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        ColorTarget *t = &color_targets[k];
        if (!t->tex)
            continue;
        if (!bytes) {
            if (t != bound_target)
                discard_target(t);
            continue;
        }
        if ((t->has_dirty && target_rows_overlap(t, t->dirty, address, bytes)) ||
            (t->has_valid && target_rows_overlap(t, t->valid, address, bytes)))
            discard_target(t);
    }
    invalidate_textures(address, bytes);
}

static void bind_read_target(const ColorTarget *t)
{
    if (t == bound_target) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        return;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, readback_framebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           t->tex, 0);
}

/* Diagnostic: when RECOMP_NV2A_SCANOUT_TRACE is set, every SCANOUT flush
 * logs the guest surface address and the dirty rect it wrote back, so a
 * dumped frame can be paired with the region the GPU actually delivered. */
static int s_trace_scanout;

static int scanout_trace_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_SCANOUT_TRACE") != NULL;
    return on;
}

static void sync_target(ColorTarget *t)
{
    if (!t->has_dirty)
        return;
    const Nv2aSurface *surface = &t->surface;
    Rect d = t->dirty;
    if (s_trace_scanout) {
        static unsigned trace_n;
        fprintf(stderr, "[SCANOUT] flush#%u va=%08X rect=%u,%u-%u,%u h=%u\n",
                trace_n++, surface->color_va, d.left, d.bottom, d.right, d.top,
                surface->height);
    }
    unsigned width = d.right - d.left, height = d.top - d.bottom;
    uint8_t *guest = (uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + surface->color_va) +
                     (size_t)d.bottom * surface->pitch + (size_t)d.left * 4;
    uint64_t start = timing_now();
#ifdef __APPLE__
    if (want_finish_sync())
        glFinish();
#endif
    bind_read_target(t);
    glPixelStorei(GL_PACK_ROW_LENGTH, surface->pitch / 4);
    glReadPixels(d.left, d.bottom, width, height, GL_RGBA, GL_UNSIGNED_BYTE, guest);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    if (gl_debug_errors() && glGetError() != GL_NO_ERROR) {
        fprintf(stderr, "[NV2A GL] deferred color readback failed\n");
        defer_color = 0;
    }
    t->has_dirty = 0;
    invalidate_textures(surface->color_va + (uint32_t)d.bottom * surface->pitch,
                        (uint64_t)(d.top - d.bottom) * surface->pitch);
    t->guest_hash = target_guest_hash(t);
    t->hash_epoch = nv2a_pb_write_epoch();
    if (start)
        color_flush_ns += timing_now() - start;
}

static void sync_color(uint32_t address, uint64_t bytes, unsigned reason)
{
    unsigned n, synced = 0;
    int check_repurposed = (reason == NV2A_FLUSH_TEXTURE ||
                            reason == NV2A_FLUSH_TEXTURE_UNKNOWN ||
                            reason == NV2A_FLUSH_TEXTURE_PALETTE ||
                            reason == NV2A_FLUSH_VERTEX ||
                            reason == NV2A_FLUSH_RT_SWITCH);

    nv2a_pb_drain_contig_frees();
    s_trace_scanout = (reason == NV2A_FLUSH_SCANOUT) && scanout_trace_on();
    for (unsigned i = 0; i < COLOR_TARGETS; i++) {
        ColorTarget *t = &color_targets[i];
        if (!t->tex || !t->has_dirty)
            continue;
        if (bytes && !target_rows_overlap(t, t->dirty, address, bytes))
            continue;
        if (check_repurposed && target_guest_repurposed(t)) {
            static unsigned repurposed_logs;
            if (repurposed_logs++ < 8)
                fprintf(stderr, "[NV2A GL] discarded repurposed ColorTarget va=%08X %ux%u (reason=%u)\n",
                        t->surface.color_va, t->surface.width, t->surface.height, reason);
            discard_target(t);
            continue;
        }
        sync_target(t);
        synced++;
    }
    s_trace_scanout = 0;
    if (!synced) {
        /* A scanout that matches no target leaves the window showing guest
         * memory the renderer no longer writes. Say which target missed. */
        static unsigned misses;
        if (reason == NV2A_FLUSH_SCANOUT && scanout_trace_on() && misses++ < 12) {
            fprintf(stderr, "[SCANOUT] miss va=%08X bytes=%llu targets:", address,
                    (unsigned long long)bytes);
            for (unsigned i = 0; i < COLOR_TARGETS; i++) {
                const ColorTarget *t = &color_targets[i];
                if (t->tex)
                    fprintf(stderr, " %08X/%u/%ux%u%s", t->surface.color_va,
                            t->surface.pitch, t->surface.width, t->surface.height,
                            t->has_dirty ? " dirty" : "");
            }
            fputc('\n', stderr);
        }
        return;
    }
    n = pending_color.flushes++;
    count_flush(color_flush_reason, reason, n, "color");
    if (n % 256 == 0)
        fprintf(stderr, "[NV2A GL] deferred color draws=%u readbacks=%u\n",
                pending_color.draws, pending_color.flushes);
}

enum { TARGET_HEIGHT = 1024 };

/* A target aliases another when their guest bytes overlap. */
static int targets_alias(const Nv2aSurface *a, const Nv2aSurface *b)
{
    uint64_t a0 = a->color_va & 0x03FFFFFFu, b0 = b->color_va & 0x03FFFFFFu;
    uint64_t a1 = a0 + (uint64_t)a->pitch * a->height, b1 = b0 + (uint64_t)b->pitch * b->height;
    return a0 < b1 && b0 < a1;
}

/* The resident target for `surface`, created or recycled on demand, and
 * attached to the draw framebuffer. */
static ColorTarget *use_target(const Nv2aSurface *surface)
{
    ColorTarget *found = NULL, *slot = NULL;
    nv2a_pb_drain_contig_frees();
    /* Keyed by memory, not by the clip: two clips of one surface share the
     * texture, which is allocated at the surface's full pitch and the
     * largest height the executor allows. */
    for (unsigned i = 0; i < COLOR_TARGETS; i++) {
        ColorTarget *t = &color_targets[i];
        if (t->tex && t->surface.color_va == surface->color_va &&
            t->surface.pitch == surface->pitch &&
            t->surface.bytes_per_pixel == surface->bytes_per_pixel) {
            found = t;
            if (surface->height > t->tex_h) {
                if (t->has_dirty)
                    sync_target(t);
                glBindTexture(GL_TEXTURE_2D, t->tex);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, surface->pitch / 4u, surface->height, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, NULL);
                t->tex_w = surface->pitch / 4u;
                t->tex_h = surface->height;
                t->has_valid = 0;
                t->has_dirty = 0;
                t->serial++;
                if (bound_target == t)
                    bound_target = NULL;
            }
            if (t->surface.width < surface->width)
                t->surface.width = surface->width;
            if (t->surface.height < surface->height)
                t->surface.height = surface->height;
            break;
        }
    }
    if (!found) {
        /* Another view of the same memory: publish it and forget it. */
        for (unsigned i = 0; i < COLOR_TARGETS; i++) {
            ColorTarget *t = &color_targets[i];
            if (t->tex && targets_alias(&t->surface, surface)) {
                if (t->has_dirty) {
                    if (target_guest_repurposed(t)) {
                        discard_target(t);
                    } else {
                        sync_target(t);
                        count_flush(color_flush_reason, NV2A_FLUSH_RT_SWITCH,
                                    pending_color.flushes++, "color");
                    }
                }
                t->has_valid = 0;
            }
        }
        for (unsigned i = 0; i < COLOR_TARGETS && !slot; i++)
            if (!color_targets[i].tex)
                slot = &color_targets[i];
        if (!slot) {
            slot = &color_targets[0];
            for (unsigned i = 1; i < COLOR_TARGETS; i++)
                if (color_targets[i].last_used < slot->last_used)
                    slot = &color_targets[i];
            if (slot->has_dirty) {
                if (target_guest_repurposed(slot)) {
                    discard_target(slot);
                } else {
                    sync_target(slot);
                    count_flush(color_flush_reason, NV2A_FLUSH_RT_SWITCH,
                                pending_color.flushes++, "color");
                }
            }
        }
        if (!slot->tex) {
            glGenTextures(1, &slot->tex);
            glBindTexture(GL_TEXTURE_2D, slot->tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        } else {
            glBindTexture(GL_TEXTURE_2D, slot->tex);
        }
        if (bound_target == slot)
            bound_target = NULL;
        unsigned alloc_w = surface->pitch / 4u;
        unsigned alloc_h = surface->height ? surface->height : 1u;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)alloc_w, (GLsizei)alloc_h, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        GLuint tex = slot->tex;
        memset(slot, 0, sizeof *slot);
        slot->tex = tex;
        slot->tex_w = alloc_w;
        slot->tex_h = alloc_h;
        slot->surface = *surface;
        found = slot;
    }
    found->last_used = ++target_clock;
    if (bound_target != found) {
#ifdef __APPLE__
        if (want_finish_sync())
            glFinish();
#endif
        /* Detach found->tex from any sampler unit before attaching as render
         * target so Apple Metal never observes a simultaneous RT/sampler bind. */
        for (unsigned u = 2; u <= 7; u++) {
            if (bound_tex_2d[u] == found->tex) {
                glActiveTexture(GL_TEXTURE0 + u);
                glBindTexture(GL_TEXTURE_2D, 0);
                bound_tex_2d[u] = 0;
            }
        }
        glActiveTexture(GL_TEXTURE0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               found->tex, 0);
        glViewport(0, 0, (GLsizei)found->tex_w, (GLsizei)found->tex_h);
        bound_target = found;
    }
    /* Guest RAM under a clean target may have changed since it was read
     * back; check once per guest-write epoch. */
    if (found->has_valid && !found->has_dirty &&
        found->hash_epoch != nv2a_pb_write_epoch()) {
        found->hash_epoch = nv2a_pb_write_epoch();
        if (target_guest_hash(found) != found->guest_hash)
            found->has_valid = 0;
    }
    return found;
}

void nv2a_gl_sync_surfaces(uint32_t address, uint64_t bytes, unsigned attachments)
{
    unsigned reason = NV2A_SYNC_REASON(attachments);

    if (reason >= NV2A_FLUSH_REASONS)
        reason = NV2A_FLUSH_UNSPECIFIED;
    if (timing_enabled && reason == NV2A_FLUSH_SCANOUT) {
        /* One line per presented frame: how many draws the renderer saw and
         * how much wall time passed since the previous flip. */
        static uint64_t last_ns;
        static unsigned last_draws;
        uint64_t now = timing_now();
        if (last_ns)
            fprintf(stderr, "[NV2A GL] frame draws=%u wall=%.1f ms\n",
                    renderer_draws - last_draws, (now - last_ns) / 1e6);
        last_ns = now;
        last_draws = renderer_draws;
    }
    /* Resident depth-stencil goes back to the host buffers only when the CPU
     * is about to use them. */
    if (attachments & (NV2A_SYNC_DEPTH | NV2A_SYNC_STENCIL)) {
        if (reason == NV2A_FLUSH_SOFTWARE && nv2a_pb_software_targets(NULL, NULL)) {
            const void *zd = NULL, *zs = NULL;
            nv2a_pb_software_targets(&zd, &zs);
            release_depth_for((const float *)zd, (const uint8_t *)zs);
        } else {
            release_depth_for(NULL, NULL);
        }
    }
    /* A clear overwrites the host depth and stencil after this returns.
     * Reading the GPU copy back first only to replace it stalled the name
     * wall once per frame. Drop the GPU copy; the next draw uploads the
     * cleared host values. */
    if (reason == NV2A_FLUSH_CLEAR) {
        if (attachments & NV2A_SYNC_DEPTH) {
            pending_depth.surface = NULL;
            fixed_depth_cache.surface = NULL;
        }
        if (attachments & NV2A_SYNC_STENCIL) {
            pending_stencil.surface = NULL;
            pending_stencil_packed = 0;
        }
        if (attachments & NV2A_SYNC_COLOR)
            sync_color(address, bytes, reason);
        return;
    }
    if (reason == NV2A_FLUSH_SOFTWARE && nv2a_pb_software_targets(NULL, NULL)) {
        const void *depth = NULL, *stencil = NULL;
        nv2a_pb_software_targets(&depth, &stencil);
        /* Leave a deferred buffer resident when this batch reads another one. */
        if ((attachments & NV2A_SYNC_DEPTH) && depth == pending_depth.surface)
            sync_depth(reason);
        if ((attachments & NV2A_SYNC_STENCIL) && stencil == pending_stencil.surface)
            sync_stencil(reason);
    } else {
        if (attachments & NV2A_SYNC_DEPTH)
            sync_depth(reason);
        if (attachments & NV2A_SYNC_STENCIL)
            sync_stencil(reason);
    }
    if (attachments & NV2A_SYNC_COLOR) {
#ifdef __APPLE__
        if (reason == NV2A_FLUSH_SCANOUT)
            nv2a_gl_poll_visibility(1);
#endif
        sync_color(address, bytes, reason);
    }
}

static void copy_stencil_to_guest(uint8_t *surface, unsigned stride, Rect r)
{
    unsigned w = r.right - r.left;
    for (unsigned row = r.bottom; row < r.top; row++) {
        uint8_t *dst = surface + (size_t)row * stride + r.left;
        const uint32_t *src = stencil_transfer + (size_t)(row - r.bottom) * w;
        for (unsigned col = 0; col < w; col++)
            dst[col] = (uint8_t)src[col];
    }
}

static int stencil_op_supported(uint32_t op)
{
    return op == 0 || op == 0x1E00 || op == 0x1E01 || op == 0x1E02 ||
           op == 0x1E03 || op == 0x150A || op == 0x8507 || op == 0x8508;
}

/* Copy guest stencil into the packed depth attachment without changing depth.
 * Rectangles already stamped stay on the GPU, so a later stencil write is not
 * replaced by the stale guest byte. */
static int stamp_packed_stencil(Rect draw, const uint8_t *stencil, unsigned stride)
{
    Rect missing[4];
    const Rect *previous = NULL;
    unsigned count, i;

    if (!stencil || !stride)
        return 0;
    if (pending_stencil_packed && pending_stencil.surface == stencil &&
        pending_stencil.stride == stride &&
        pending_stencil.width == fixed_depth_width &&
        pending_stencil.height == fixed_depth_height)
        previous = &pending_stencil.bounds;
    if (previous && draw.left >= previous->left && draw.bottom >= previous->bottom &&
        draw.right <= previous->right && draw.top <= previous->top)
        return 1;
    count = missing_rectangles(draw, previous, missing);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, depth_read_framebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, fixed_depth_texture, 0);
    for (i = 0; i < count; i++) {
        Rect r = missing[i];
        unsigned w = r.right - r.left, h = r.top - r.bottom;
        size_t n = (size_t)w * h;
        unsigned row, col;
        if (packed_transfer_capacity < n) {
            uint32_t *buffer = realloc(packed_transfer, n * sizeof *buffer);
            if (!buffer)
                return 0;
            packed_transfer = buffer;
            packed_transfer_capacity = n;
        }
        glReadPixels(r.left, r.bottom, w, h, GL_DEPTH_STENCIL,
                     GL_UNSIGNED_INT_24_8, packed_transfer);
        if (glGetError() != GL_NO_ERROR)
            return 0;
        for (row = 0; row < h; row++) {
            const uint8_t *src = stencil + (size_t)(r.bottom + row) * stride + r.left;
            uint32_t *dst = packed_transfer + (size_t)row * w;
            for (col = 0; col < w; col++)
                dst[col] = (dst[col] & 0xFFFFFF00u) | src[col];
        }
        /* Uploading while the texture is attached is a feedback loop. */
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, 0, 0);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, fixed_depth_texture);
        /* packed_transfer holds tight rows; any stride left from a guest
         * upload makes this read past the end of it inside Mesa. */
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom, w, h,
                        GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, packed_transfer);
        glActiveTexture(GL_TEXTURE0);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, fixed_depth_texture, 0);
        if (glGetError() != GL_NO_ERROR)
            return 0;
    }
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, fixed_depth_texture, 0);
    if (!pending_stencil_packed || pending_stencil.surface != stencil) {
        pending_stencil.surface = (uint8_t *)stencil;
        pending_stencil.stride = stride;
        pending_stencil.width = fixed_depth_width;
        pending_stencil.height = fixed_depth_height;
        pending_stencil.bounds = draw;
    } else {
        Rect *r = &pending_stencil.bounds;
        if (draw.left < r->left) r->left = draw.left;
        if (draw.bottom < r->bottom) r->bottom = draw.bottom;
        if (draw.right > r->right) r->right = draw.right;
        if (draw.top > r->top) r->top = draw.top;
    }
    pending_stencil_packed = 1;
    {
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        GLenum error = glGetError();
        if (status != GL_FRAMEBUFFER_COMPLETE || error != GL_NO_ERROR) {
            static int once;
            if (!once++)
                fprintf(stderr, "[NV2A GL] resident framebuffer incomplete: "
                                "status=0x%04X gl_error=0x%04X\n",
                        (unsigned)status, (unsigned)error);
            return 0;
        }
    }
    return 1;
}

static void sync_stencil(unsigned reason)
{
    unsigned n;

    if (!pending_stencil.surface)
        return;
    Rect r = pending_stencil.bounds;
    if (pending_stencil_packed) {
        if (r.right > fixed_depth_width) r.right = fixed_depth_width;
        if (r.top > fixed_depth_height) r.top = fixed_depth_height;
        if (r.left > r.right) r.left = r.right;
        if (r.bottom > r.top) r.bottom = r.top;
        unsigned w = r.right - r.left, h = r.top - r.bottom;
        size_t pixels = (size_t)w * h;
        unsigned row, col;
        if (packed_transfer_capacity < pixels) {
            uint32_t *buffer = realloc(packed_transfer, pixels * sizeof *buffer);
            if (!buffer)
                return;
            packed_transfer = buffer;
            packed_transfer_capacity = pixels;
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, depth_read_framebuffer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, fixed_depth_texture, 0);
        glReadPixels(r.left, r.bottom, w, h, GL_DEPTH_STENCIL,
                     GL_UNSIGNED_INT_24_8, packed_transfer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        if (glGetError() == GL_NO_ERROR) {
            for (row = 0; row < h; row++) {
                uint8_t *dst = pending_stencil.surface +
                               (size_t)(r.bottom + row) * pending_stencil.stride + r.left;
                const uint32_t *src = packed_transfer + (size_t)row * w;
                for (col = 0; col < w; col++)
                    dst[col] = (uint8_t)src[col];
            }
        } else {
            fprintf(stderr, "[NV2A GL] packed stencil readback failed\n");
            packed_stencil_failed = 1;
            defer_color = 0;
        }
        pending_stencil.surface = NULL;
        pending_stencil_packed = 0;
        n = pending_stencil.flushes++;
        count_flush(stencil_flush_reason, reason, n, "stencil");
        if (n % 128 == 0)
            fprintf(stderr, "[NV2A GL] deferred stencil draws=%u readbacks=%u\n",
                    pending_stencil.draws, pending_stencil.flushes);
        return;
    }
    nv2a_memory_barrier(GL_FRAMEBUFFER_BARRIER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, stencil_framebuffer);
    glReadPixels(r.left, r.bottom, r.right - r.left, r.top - r.bottom,
                 GL_RED_INTEGER, GL_UNSIGNED_INT, stencil_transfer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    if (glGetError() == GL_NO_ERROR) {
        copy_stencil_to_guest(pending_stencil.surface, pending_stencil.stride, r);
    } else {
        fprintf(stderr, "[NV2A GL] deferred stencil readback failed\n");
        defer_color = 0;
    }
    pending_stencil.surface = NULL;
    n = pending_stencil.flushes++;
    count_flush(stencil_flush_reason, reason, n, "stencil");
    if (n % 128 == 0)
        fprintf(stderr, "[NV2A GL] deferred stencil draws=%u readbacks=%u\n",
                pending_stencil.draws, pending_stencil.flushes);
}

/* True when [address, address+bytes) covers a pixel the deferred color
 * surface has not published. bytes == 0 means the size is unknown. */
static int color_range_hits_pending(uint32_t address, uint64_t bytes)
{
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        const ColorTarget *t = &color_targets[k];
        if (t->tex && t->has_dirty && (!bytes || t->surface.bytes_per_pixel != 4 ||
                                       target_rows_overlap(t, t->dirty, address, bytes)))
            return 1;
    }
    return 0;
}

static void bind_tex_cached(GLenum unit, GLenum target, GLuint id)
{
    unsigned idx = (unsigned)(unit - GL_TEXTURE0);
    if (idx >= 2 && idx <= 7) {
        GLuint *slot = (target == GL_TEXTURE_2D_ARRAY) ? &bound_tex_array[idx] : &bound_tex_2d[idx];
        if (*slot == id)
            return;
        *slot = id;
    }
    glActiveTexture(unit);
    glBindTexture(target, id);
    glActiveTexture(GL_TEXTURE0);
}

static void invalidate_tex_bindings(void)
{
    memset(bound_tex_2d, 0, sizeof bound_tex_2d);
    memset(bound_tex_array, 0, sizeof bound_tex_array);
}

static void bind_sampler(GLenum unit, GLuint sampler)
{
    unsigned index = (unsigned)(unit - GL_TEXTURE0);
    if (bound_samplers[index] != sampler) {
        glBindSampler(index, sampler);
        bound_samplers[index] = sampler;
    }
}

static void bind_sampled_color(GLuint tex, GLenum unit, unsigned stage,
                               GLenum filter, const Nv2aTexture *texture)
{
    static GLuint samplers[4];
    static GLenum filters[4], wraps_s[4], wraps_t[4];
    GLenum wrap_s = texture_wrap(texture->addr_u);
    GLenum wrap_t = texture_wrap(texture->addr_v);

    if (!samplers[0])
        glGenSamplers(4, samplers);
    GLuint sampler = samplers[stage];
    if (filters[stage] != filter) {
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, filter);
        glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, filter);
        filters[stage] = filter;
    }
    if (wraps_s[stage] != wrap_s) {
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrap_s);
        wraps_s[stage] = wrap_s;
    }
    if (wraps_t[stage] != wrap_t) {
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrap_t);
        wraps_t[stage] = wrap_t;
    }
    bind_sampler(unit, sampler);
    bind_tex_cached(unit, GL_TEXTURE_2D, tex);
}

/* Sample a render target's newer-than-RAM pixels directly from the GPU: the
 * view is seeded from guest RAM outside the target's dirty rectangle and the
 * dirty part is copied from the target. A per-stage snapshot is reused while
 * the target has not been drawn to since. */
static int copy_deferred_color_view(const Nv2aTexture *texture, GLuint dest,
                                    GLenum unit, GLenum filter, unsigned stage,
                                    const Nv2aSurface *draw_surface, int draw_writes_color)
{
    static struct {
        const ColorTarget *target;
        unsigned serial, x, y, w, h;
        uint32_t offset;
        GLuint tex;
        int valid;
    } snapshots[4];
    static unsigned copies, snap_hits, same_rt, other_rt, no_write;
    static unsigned direct_other, direct_barrier;
    static uint64_t copied_pixels;
    ColorTarget *target = NULL;
    uint32_t at, base, delta, x = 0, y = 0;
    size_t bytes;

    if (stage >= 4 || texture->face_stride || texture->palette || texture->color != 0x12)
        return 0;
    bytes = texture_source_bytes(texture);
    if (!bytes || texture->pitch % 4u)
        return 0;
    at = texture->offset & 0x03FFFFFFu;
    if (bytes > 0x04000000u - at)
        return 0;
    for (unsigned k = 0; k < COLOR_TARGETS && !target; k++) {
        ColorTarget *t = &color_targets[k];
        const Nv2aSurface *surface = &t->surface;
        if (!t->tex || !t->has_dirty || surface->bytes_per_pixel != 4 ||
            !target_rows_overlap(t, t->dirty, texture->offset, bytes))
            continue;
        if (target_guest_repurposed(t)) {
            discard_target(t);
            continue;
        }
        base = surface->color_va & 0x03FFFFFFu;
        if (!surface->pitch || surface->pitch % 4u || at < base ||
            (texture->height > 1 && texture->pitch != surface->pitch) ||
            (texture->offset & 0xFC000000u) != (surface->color_va & 0xFC000000u))
            return 0;
        delta = at - base;
        if (delta % 4u || (delta % surface->pitch) + texture->width * 4u > surface->pitch)
            return 0;
        x = (delta % surface->pitch) / 4u;
        y = delta / surface->pitch;
        if (x >= surface->width || y >= surface->height)
            return 0;
        target = t;
    }
    if (!target)
        return 0;

    int is_same_rt = draw_surface &&
        (target->surface.color_va & 0x03FFFFFFu) == (draw_surface->color_va & 0x03FFFFFFu);
    int exact_tex = (x == 0 && y == 0 &&
                     texture->width == target->tex_w && texture->height == target->tex_h);

    /* Fast zero-copy path: bind target->tex directly when its dimensions match
     * the sampled view. For non-self or read-only draws no barrier is needed;
     * for self-sampling on Apple GL 4.1, GL_NV_texture_barrier eliminates
     * glCopyTexSubImage2D and the extra Metal render pass. */
    if (exact_tex) {
        static int no_direct_color = -1;
        if (no_direct_color < 0)
            no_direct_color = getenv("RECOMP_NV2A_NO_DIRECT_COLOR") != NULL;
        int can_direct = !no_direct_color && (!is_same_rt || !draw_writes_color);
#ifdef __APPLE__
        if (!no_direct_color && !can_direct) {
            if (tex_barrier_ok < 0)
                tex_barrier_ok = !getenv("RECOMP_NV2A_NO_TEX_BARRIER") &&
                                 epoxy_has_gl_extension("GL_NV_texture_barrier");
            if (tex_barrier_ok)
                can_direct = 1;
        }
#endif
        if (can_direct) {
            Rect view_in_target = {0, 0, target->tex_w, target->tex_h};
            Rect uploads[4];
            unsigned nu = missing_rectangles(view_in_target,
                                             target->has_valid ? &target->valid : NULL, uploads);
            static int force_stage_copy = -1;
            static int stage_copy_fix = -1;
            if (force_stage_copy < 0)
                force_stage_copy = getenv("RECOMP_NV2A_FORCE_STAGE_COPY") != NULL;
            if (stage_copy_fix < 0)
                stage_copy_fix = getenv("RECOMP_NV2A_STAGE_COPY_FIX") != NULL;
            if ((nu || force_stage_copy) && stream_tex_ring()) {
                /* Upload the guest's new texels into the staged texture and
                 * sample that. Writing them into target->tex instead means a
                 * glTexSubImage2D into a texture an in-flight command buffer
                 * is still reading, and Apple's driver waits for the GPU
                 * (GLDShareGroupRec::waitUsage) on every video frame. */
                const uint8_t *src_base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                                            target->surface.color_va);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, dest);
                /* The staging texture starts with no storage, so every texel
                 * the view covers has to come from guest memory -- not just
                 * the rects the target was missing. Filling only the missing
                 * ones leaves the rest undefined, which shows up as dark
                 * rectangular patches over the picture. */
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, view_in_target.right,
                             view_in_target.top, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, target->surface.pitch / 4);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, view_in_target.right,
                                view_in_target.top, GL_RGBA, GL_UNSIGNED_BYTE, src_base);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                /* The CPU image can be stale inside the resident region.
                 * Preserve newer GPU-rendered pixels after filling the rest
                 * from guest memory, just as the snapshot path below does. */
                if ((stage_copy_fix || force_stage_copy) && target->has_valid) {
                    Rect valid = target->valid;
                    if (valid.right > view_in_target.right) valid.right = view_in_target.right;
                    if (valid.top > view_in_target.top) valid.top = view_in_target.top;
                    if (valid.left < valid.right && valid.bottom < valid.top) {
                        bind_read_target(target);
                        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, valid.left, valid.bottom,
                                            valid.left, valid.bottom,
                                            valid.right - valid.left, valid.top - valid.bottom);
                        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
                        static int stage_copy_trace = -1;
                        static unsigned stage_copy_reports;
                        if (stage_copy_trace < 0)
                            stage_copy_trace = getenv("RECOMP_NV2A_STAGE_COPY_TRACE") != NULL;
                        if (stage_copy_trace && stage_copy_reports++ < 16)
                            fprintf(stderr, "[STAGECOPY] target=%08x valid=%u,%u-%u,%u "
                                            "view=%ux%u\n", target->surface.color_va,
                                    valid.left, valid.bottom, valid.right, valid.top,
                                    view_in_target.right, view_in_target.top);
                    }
                }
                bind_sampled_color(dest, unit, stage, filter, texture);
                direct_other++;
                return 1;
            }
            if (nu) {
                const uint8_t *src_base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                                            target->surface.color_va);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, target->tex);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, target->surface.pitch / 4);
                for (unsigned i = 0; i < nu; i++) {
                    Rect u = uploads[i];
                    glTexSubImage2D(GL_TEXTURE_2D, 0, u.left, u.bottom, u.right - u.left,
                                    u.top - u.bottom, GL_RGBA, GL_UNSIGNED_BYTE,
                                    src_base + (size_t)u.bottom * target->surface.pitch +
                                    (size_t)u.left * 4);
                }
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                if (target->has_valid)
                    rect_union(&target->valid, view_in_target);
                else
                    target->valid = view_in_target;
                target->has_valid = 1;
            }
            if (is_same_rt && draw_writes_color) {
                used_self_rt = 1;
#ifdef __APPLE__
                static int strict_barrier = -1;
                if (strict_barrier < 0)
                    strict_barrier = getenv("RECOMP_NV2A_STRICT_BARRIER") != NULL;
                if (strict_barrier || target->needs_barrier) {
                    need_tex_barrier = 1;
                    barrier_targets_mask |= 1u << (unsigned)(target - color_targets);
                }
#endif
                direct_barrier++;
            } else {
#ifdef __APPLE__
                if (target->needs_barrier) {
                    need_tex_barrier = 1;
                    barrier_targets_mask |= 1u << (unsigned)(target - color_targets);
                }
#endif
                direct_other++;
            }
            if (((direct_other + direct_barrier) & 8191u) == 0)
                fprintf(stderr,
                        "[NV2A GL] deferred color direct other=%u barrier=%u copies=%u\n",
                        direct_other, direct_barrier, copies);
            bind_sampled_color(target->tex, unit, stage, filter, texture);
            return 1;
        }
    }

    if (snapshots[stage].valid && snapshots[stage].target == target &&
        snapshots[stage].serial == target->serial && snapshots[stage].x == x &&
        snapshots[stage].y == y && snapshots[stage].w == texture->width &&
        snapshots[stage].h == texture->height && snapshots[stage].offset == texture->offset) {
        snap_hits++;
        bind_sampled_color(snapshots[stage].tex, unit, stage, filter, texture);
        return 1;
    }
    /* Texels the target does not hold yet are uploaded into the target once
     * (it then holds them valid), so every snapshot is a GPU copy. */
    {
        Rect view_in_target = {x, y, x + texture->width, y + texture->height};
        if (view_in_target.right > target->tex_w)
            view_in_target.right = target->tex_w;
        if (view_in_target.top > target->tex_h)
            view_in_target.top = target->tex_h;
        Rect uploads[4];
        unsigned n = missing_rectangles(view_in_target,
                                        target->has_valid ? &target->valid : NULL, uploads);
        if (n) {
            const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                                   target->surface.color_va);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, target->tex);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, target->surface.pitch / 4);
            for (unsigned i = 0; i < n; i++) {
                Rect u = uploads[i];
                glTexSubImage2D(GL_TEXTURE_2D, 0, u.left, u.bottom, u.right - u.left,
                                u.top - u.bottom, GL_RGBA, GL_UNSIGNED_BYTE,
                                base + (size_t)u.bottom * target->surface.pitch +
                                (size_t)u.left * 4);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            if (target->has_valid)
                rect_union(&target->valid, view_in_target);
            else
                target->valid = view_in_target;
            target->has_valid = 1;
        }
    }
    Rect d = target->valid;
    unsigned left = d.left > x ? d.left : x;
    unsigned bottom = d.bottom > y ? d.bottom : y;
    unsigned right = d.right < x + texture->width ? d.right : x + texture->width;
    unsigned top = d.top < y + texture->height ? d.top : y + texture->height;
    int intersects = left < right && bottom < top;
    /* A fresh texture per snapshot from a small ring: respecifying one a
     * queued draw still samples would wait for that draw. */
    {
        enum { RING = 6 };
        static GLuint ring[4][RING];
        static unsigned ring_w[4][RING], ring_h[4][RING], next[4];
        unsigned k = next[stage]++ % RING;
        if (!ring[stage][k])
            glGenTextures(1, &ring[stage][k]);
        if (ring_w[stage][k] != texture->width || ring_h[stage][k] != texture->height) {
            glDeleteTextures(1, &ring[stage][k]);
            invalidate_tex_bindings();
            glGenTextures(1, &ring[stage][k]);
            glActiveTexture(unit);
            glBindTexture(GL_TEXTURE_2D, ring[stage][k]);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, texture->width, texture->height);
            ring_w[stage][k] = texture->width;
            ring_h[stage][k] = texture->height;
        }
        dest = ring[stage][k];
    }
    invalidate_tex_bindings();
    glActiveTexture(unit);
    glBindTexture(GL_TEXTURE_2D, dest);
    set_texture_swizzle(GL_TEXTURE_2D, 0, 0);
    {
        Rect view = {0, 0, texture->width, texture->height}, resident, uploads[4];
        if (intersects)
            resident = (Rect){left - x, bottom - y, right - x, top - y};
        unsigned count = missing_rectangles(view, intersects ? &resident : NULL, uploads);
        const uint8_t *source = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                                  texture->offset);
        if (count) {
            glPixelStorei(GL_UNPACK_ROW_LENGTH, texture->pitch / 4);
            for (unsigned i = 0; i < count; i++) {
                Rect r = uploads[i];
                glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom,
                                r.right - r.left, r.top - r.bottom,
                                GL_RGBA, GL_UNSIGNED_BYTE,
                                source + (size_t)r.bottom * texture->pitch +
                                (size_t)r.left * 4);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        }
    }
    if (intersects) {
        bind_read_target(target);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, left - x, bottom - y, left, bottom,
                            right - left, top - bottom);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        copied_pixels += (uint64_t)(right - left) * (top - bottom);
        if (draw_surface &&
            (target->surface.color_va & 0x03FFFFFFu) == (draw_surface->color_va & 0x03FFFFFFu))
            same_rt++;
        else
            other_rt++;
        if (!draw_writes_color)
            no_write++;
        if (++copies % 256 == 0)
            fprintf(stderr,
                    "[NV2A GL] deferred color sampled as texture copies=%u pixels=%llu "
                    "snap_hits=%u same_rt=%u other_rt=%u no_write=%u\n",
                    copies, (unsigned long long)copied_pixels,
                    snap_hits, same_rt, other_rt, no_write);
    }
    glActiveTexture(GL_TEXTURE0);
    snapshots[stage].valid = 1;
    snapshots[stage].target = target;
    snapshots[stage].serial = target->serial;
    snapshots[stage].x = x;
    snapshots[stage].y = y;
    snapshots[stage].w = texture->width;
    snapshots[stage].h = texture->height;
    snapshots[stage].offset = texture->offset;
    snapshots[stage].tex = dest;
    bind_sampled_color(dest, unit, stage, filter, texture);
    return 1;
}

static uint64_t hash_bytes(const uint8_t *p, size_t n, uint64_t seed)
{
    const uint64_t k = 0x9E3779B97F4A7C15ull;
    uint64_t a = seed ^ k, b = seed + n, c = ~seed, d = seed * k;
    size_t i = 0;
    for (; i + 32 <= n; i += 32) {
        uint64_t w0, w1, w2, w3;
        memcpy(&w0, p + i, 8); memcpy(&w1, p + i + 8, 8);
        memcpy(&w2, p + i + 16, 8); memcpy(&w3, p + i + 24, 8);
        a = (a ^ w0) * k; a ^= a >> 29;
        b = (b ^ w1) * k; b ^= b >> 29;
        c = (c ^ w2) * k; c ^= c >> 29;
        d = (d ^ w3) * k; d ^= d >> 29;
    }
    uint64_t h = a ^ (b << 1) ^ (c << 2) ^ (d << 3) ^ n;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, p + i, 8);
        h = (h ^ w) * k; h ^= h >> 31;
    }
    for (; i < n; i++)
        h = (h ^ p[i]) * k;
    h ^= h >> 33; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33;
    return h;
}

static uint64_t descriptor_hash(const Nv2aTexture *t, int linear_filter, GLenum target)
{
    return hash_bytes((const uint8_t *)t, sizeof *t, (uint64_t)linear_filter * 31u + target);
}

/* Invalidate cached textures overlapping a written guest range. RAM aliases
 * share the low 26 address bits. */
void nv2a_gl_guest_write(uint32_t address, uint64_t bytes)
{
    /* The executor wrote guest RAM under a clean target: its texture no
     * longer matches. (A dirty target was published before the write.) */
    for (unsigned k = 0; k < COLOR_TARGETS; k++) {
        ColorTarget *t = &color_targets[k];
        if (t->tex && t->has_valid && !t->has_dirty &&
            target_rows_overlap(t, t->valid, address, bytes ? bytes : 0x04000000u))
            t->has_valid = 0;
    }
    invalidate_textures(address, bytes);
}

static uint32_t tex_cache_min_addr = 0xFFFFFFFFu;
static uint32_t tex_cache_max_addr = 0u;
typedef struct {
    uint32_t base;
    uint32_t end;
    uint32_t pal;
    uint16_t slot;
    uint16_t pad;
} TexRangeEntry;
static TexRangeEntry tex_ranges[TEXTURE_CACHE_SLOTS];
static unsigned tex_range_count;

static void tex_cache_note_range(uint32_t addr, size_t span)
{
    uint32_t base = addr & 0x03FFFFFFu;
    uint32_t end = base + (uint32_t)(span ? span : 1u);
    if (base < tex_cache_min_addr)
        tex_cache_min_addr = base;
    if (end > tex_cache_max_addr)
        tex_cache_max_addr = end;
}

static void tex_cache_add_range(unsigned slot, uint32_t addr, size_t span, uint32_t palette)
{
    tex_cache_note_range(addr, span);
    if (palette)
        tex_cache_note_range(palette, 1024);
    if (tex_range_count < TEXTURE_CACHE_SLOTS) {
        uint32_t base = addr & 0x03FFFFFFu;
        TexRangeEntry *r = &tex_ranges[tex_range_count++];
        r->base = base;
        r->end = base + (uint32_t)(span ? span : 1u);
        r->pal = palette ? (palette & 0x03FFFFFFu) : 0u;
        r->slot = (uint16_t)slot;
        r->pad = 0;
    }
}

static void invalidate_textures(uint32_t address, uint64_t bytes)
{
    if (!tex_range_count)
        return;
    uint32_t at = address & 0x03FFFFFFu;
    uint64_t end64 = (uint64_t)at + (bytes ? bytes : 0x04000000u);
    if (end64 <= (uint64_t)tex_cache_min_addr || (uint64_t)at >= (uint64_t)tex_cache_max_addr)
        return;
    uint32_t end = end64 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)end64;
    for (unsigned k = 0; k < tex_range_count; k++) {
        const TexRangeEntry *r = &tex_ranges[k];
        if (r->base < end && r->end > at) {
            texture_cache[r->slot].epoch = 0;
        } else if (r->pal && r->pal < end && r->pal + 1024u > at) {
            texture_cache[r->slot].epoch = 0;
        }
    }
}

static uint32_t current_texture_epoch(void)
{
    return nv2a_pb_write_epoch() + texture_local_epoch;
}

static uint32_t *ensure_decoded(size_t pixels)
{
    if (pixels > decoded_pixels) {
        uint32_t *buffer = realloc(decoded_texture, pixels * sizeof *buffer);
        if (!buffer)
            return NULL;
        decoded_texture = buffer;
        decoded_pixels = pixels;
    }
    return decoded_texture;
}

/* Per-axis Morton offsets: texel (x, y) of a swizzled image lives at
 * xoff[x] | yoff[y]. */
static uint32_t *swizzle_x, *swizzle_y;
static unsigned swizzle_w, swizzle_h;

static int swizzle_tables(unsigned w, unsigned h)
{
    if (w == swizzle_w && h == swizzle_h)
        return 1;
    uint32_t *xs = realloc(swizzle_x, w * sizeof *xs), *ys;
    if (!xs)
        return 0;
    swizzle_x = xs;
    ys = realloc(swizzle_y, h * sizeof *ys);
    if (!ys)
        return 0;
    swizzle_y = ys;
    uint32_t mask_x, mask_y;
    xbox_swizzle_masks(w, h, &mask_x, &mask_y);
    for (unsigned x = 0; x < w; x++)
        swizzle_x[x] = swizzle_deposit(x, mask_x);
    for (unsigned y = 0; y < h; y++)
        swizzle_y[y] = swizzle_deposit(y, mask_y);
    swizzle_w = w;
    swizzle_h = h;
    return 1;
}

/* 16-bit texel to ARGB, one table per format. */
static uint32_t *lut16[4];

static const uint32_t *lut16_for(uint32_t fmt)
{
    unsigned which;
    switch (fmt) {
    case 0x02: case 0x10: which = 0; break;   /* A1R5G5B5 */
    case 0x03: case 0x1C: which = 1; break;   /* X1R5G5B5 */
    case 0x04: case 0x1D: which = 2; break;   /* A4R4G4B4 */
    case 0x05: case 0x11: which = 3; break;   /* R5G6B5 */
    default: return NULL;
    }
    if (!lut16[which]) {
        uint32_t *t = malloc(65536 * sizeof *t);
        if (!t)
            return NULL;
        for (uint32_t v = 0; v < 65536; v++) {
            uint32_t a, r, g, b;
            switch (which) {
            case 0: case 1:
                a = which == 1 || (v & 0x8000u) ? 255u : 0u;
                r = d3d8_expand_channel((v >> 10) & 31u, 5);
                g = d3d8_expand_channel((v >> 5) & 31u, 5);
                b = d3d8_expand_channel(v & 31u, 5);
                break;
            case 2:
                a = d3d8_expand_channel((v >> 12) & 15u, 4);
                r = d3d8_expand_channel((v >> 8) & 15u, 4);
                g = d3d8_expand_channel((v >> 4) & 15u, 4);
                b = d3d8_expand_channel(v & 15u, 4);
                break;
            default:
                a = 255u;
                r = d3d8_expand_channel((v >> 11) & 31u, 5);
                g = d3d8_expand_channel((v >> 5) & 63u, 6);
                b = d3d8_expand_channel(v & 31u, 5);
                break;
            }
            t[v] = (a << 24) | (r << 16) | (g << 8) | b;
        }
        lut16[which] = t;
    }
    return lut16[which];
}

static inline uint32_t yuv_to_argb(int y, int cu, int cv)
{
    int c = y - 16;
    int r = (298 * c + 409 * cv + 128) >> 8;
    int g = (298 * c - 100 * cu - 208 * cv + 128) >> 8;
    int b = (298 * c + 516 * cu + 128) >> 8;
    r = r < 0 ? 0 : (r > 255 ? 255 : r);
    g = g < 0 ? 0 : (g > 255 ? 255 : g);
    b = b < 0 ? 0 : (b > 255 ? 255 : b);
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* Decode one face into ARGB words, row-major. Returns 0 for a format this
 * does not handle; the caller then uses the executor's sampler. */
static int fast_decode(const Nv2aTexture *t, const uint8_t *src, const uint8_t *palette,
                       uint32_t *out)
{
    unsigned w = t->width, h = t->height;
    uint32_t fmt = t->color;
    int swizzled = d3d8_format_is_swizzled(fmt);

    if (swizzled && !swizzle_tables(w, h))
        return 0;
    switch (fmt) {
    case 0x06: case 0x07: case 0x12: case 0x1E: {
        uint32_t or_mask = (fmt == 0x07 || fmt == 0x1E) ? 0xFF000000u : 0;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            if (swizzled) {
                const uint32_t *s = (const uint32_t *)src;
                uint32_t yo = swizzle_y[y];
                for (unsigned x = 0; x < w; x++)
                    row[x] = s[swizzle_x[x] | yo] | or_mask;
            } else {
                const uint32_t *s = (const uint32_t *)(src + (size_t)y * t->pitch);
                for (unsigned x = 0; x < w; x++)
                    row[x] = s[x] | or_mask;
            }
        }
        return 1;
    }
    case 0x0B:
        if (!palette)
            return 0;
        /* fall through */
    case 0x00: case 0x13: case 0x19: case 0x1F: {
        const uint32_t *pal = (const uint32_t *)palette;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            const uint8_t *s = swizzled ? src : src + (size_t)y * t->pitch;
            uint32_t yo = swizzled ? swizzle_y[y] : 0;
            for (unsigned x = 0; x < w; x++) {
                uint32_t v = s[swizzled ? (swizzle_x[x] | yo) : x];
                if (fmt == 0x0B)
                    row[x] = pal[v];
                else if (fmt == 0x00 || fmt == 0x13)
                    row[x] = 0xFF000000u | v * 0x010101u;
                else
                    row[x] = (v << 24) | 0x00FFFFFFu;
            }
        }
        return 1;
    }
    case 0x02: case 0x03: case 0x04: case 0x05:
    case 0x10: case 0x11: case 0x1C: case 0x1D: {
        const uint32_t *lut = lut16_for(fmt);
        if (!lut)
            return 0;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            if (swizzled) {
                const uint16_t *s = (const uint16_t *)src;
                uint32_t yo = swizzle_y[y];
                for (unsigned x = 0; x < w; x++)
                    row[x] = lut[s[swizzle_x[x] | yo]];
            } else {
                const uint16_t *s = (const uint16_t *)(src + (size_t)y * t->pitch);
                for (unsigned x = 0; x < w; x++)
                    row[x] = lut[s[x]];
            }
        }
        return 1;
    }
    case 0x24: case 0x25: {
        unsigned yoff = fmt == 0x24 ? 0u : 1u;
        for (unsigned y = 0; y < h; y++) {
            uint32_t *row = out + (size_t)y * w;
            const uint8_t *s = src + (size_t)y * t->pitch;
            for (unsigned x = 0; x + 1 < w; x += 2) {
                const uint8_t *g = s + (size_t)x * 2;
                int cu = (int)g[1 - yoff] - 128, cv = (int)g[3 - yoff] - 128;
                row[x] = yuv_to_argb(g[yoff], cu, cv);
                row[x + 1] = yuv_to_argb(g[2 + yoff], cu, cv);
            }
            if (w & 1) {
                const uint8_t *g = s + (size_t)(w - 1) * 2;
                row[w - 1] = yuv_to_argb(g[yoff], (int)g[1 - yoff] - 128,
                                         (int)g[3 - yoff] - 128);
            }
        }
        return 1;
    }
    default:
        return 0;
    }
}

static GLenum s3tc_format(uint32_t fmt)
{
    switch (fmt) {
    case 0x0C: return GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
    case 0x0E: return GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
    case 0x0F: return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
    default: return 0;
    }
}

static void set_texture_swizzle(GLenum target, int swap_rb, int opaque)
{
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_R, swap_rb ? GL_BLUE : GL_RED);
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_G, GL_GREEN);
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_B, swap_rb ? GL_RED : GL_BLUE);
    glTexParameteri(target, GL_TEXTURE_SWIZZLE_A, opaque ? GL_ONE : GL_ALPHA);
}

static void evict_textures(void)
{
    /* Drop the least recently used quarter. Rebuilding the probe chains is
     * simplest done by reinserting the survivors. */
    uint64_t cutoff;
    {
        uint64_t oldest = texture_clock, newest = 0;
        for (unsigned i = 0; i < TEXTURE_CACHE_SLOTS; i++)
            if (texture_cache[i].valid) {
                if (texture_cache[i].last_used < oldest) oldest = texture_cache[i].last_used;
                if (texture_cache[i].last_used > newest) newest = texture_cache[i].last_used;
            }
        cutoff = oldest + (newest - oldest) / 4;
    }
    static TextureEntry survivors[TEXTURE_CACHE_SLOTS];
    unsigned kept = 0;
    for (unsigned i = 0; i < TEXTURE_CACHE_SLOTS; i++) {
        TextureEntry *e = &texture_cache[i];
        if (!e->valid)
            continue;
        if (e->last_used <= cutoff)
            glDeleteTextures(1, &e->id);
        else
            survivors[kept++] = *e;
    }
    memset(texture_cache, 0, sizeof texture_cache);
    texture_cache_live = 0;
    tex_cache_min_addr = 0xFFFFFFFFu;
    tex_cache_max_addr = 0u;
    tex_range_count = 0;
    invalidate_tex_bindings();
    for (unsigned k = 0; k < kept; k++) {
        TextureEntry *e = &survivors[k];
        unsigned i = (unsigned)descriptor_hash(&e->descriptor, e->linear_filter, e->target) &
                     (TEXTURE_CACHE_SLOTS - 1);
        while (texture_cache[i].valid)
            i = (i + 1) & (TEXTURE_CACHE_SLOTS - 1);
        texture_cache[i] = *e;
        tex_cache_add_range(i, e->descriptor.offset, e->bytes, e->descriptor.palette);
        texture_cache_live++;
    }
}

static int tex_alpha_diag(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_TEX_ALPHA_DIAG") != NULL;
    return on;
}

static int upload_source_texture(const Nv2aAccelTexture *input, unsigned stage,
                                 const Nv2aSurface *draw_surface, int draw_writes_color)
{
    const Nv2aTexture *texture = &input->texture;
    int linear_filter = input->linear_filter;
    size_t pixels, bytes, palette_bytes = texture->palette ? 1024 : 0;
    unsigned faces = texture->face_stride ? 6 : 1;
    const uint8_t *source, *palette = NULL;
    GLenum target = faces == 6 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
    GLenum unit = faces == 6 ? GL_TEXTURE7 : (stage >= 2 ? GL_TEXTURE3 + stage :
                                                          GL_TEXTURE2 + stage);
    GLenum filter = linear_filter ? GL_LINEAR : GL_NEAREST;
    uint64_t start = timing_now();

    if (!texture->width || !texture->height ||
        texture->width > 2048 || texture->height > 2048)
        return 0;
    pixels = (size_t)texture->width * texture->height;
    bytes = texture_source_bytes(texture);
    size_t face_bytes = bytes;
    if (faces == 6) {
        if (!bytes || bytes > texture->face_stride || texture->face_stride > 0x04000000u ||
            (uint64_t)texture->offset + 5ull * texture->face_stride + bytes > (1ull << 32))
            return 0;
        bytes += 5u * (size_t)texture->face_stride;
    }
    nv2a_pb_drain_contig_frees();
    unsigned rot = stream_tex_ring() ? source_tex_rot[stage]++ % SOURCE_TEX_RING : 0;
    GLuint dest = source_textures[stage][rot];
    if (faces == 1 &&
        copy_deferred_color_view(texture, dest, unit, filter, stage,
                                 draw_surface, draw_writes_color))
        return 1;
    bind_sampler(unit, 0);
    {
        /* NV2A cannot render into S3TC, palettized, YUV, or cubemap textures.
         * Any overlapping dirty ColorTarget is stale memory repurposed by the
         * guest CPU or its internal sub-allocator; discard it instead of
         * reading old render-target pixels back over the new texture data. */
        int non_renderable = (faces == 6) ||
                             texture->color == 0x0B || texture->color == 0x0C ||
                             texture->color == 0x0E || texture->color == 0x0F ||
                             texture->color == 0x24 || texture->color == 0x25;
        if (non_renderable && bytes && color_range_hits_pending(texture->offset, bytes))
            nv2a_gl_discard_range(texture->offset, bytes);
    }
    if (!bytes || color_range_hits_pending(texture->offset, bytes)) {
        sync_color(texture->offset, bytes,
                   bytes ? NV2A_FLUSH_TEXTURE : NV2A_FLUSH_TEXTURE_UNKNOWN);
    }
    source = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + texture->offset);
    if (palette_bytes) {
        sync_color(texture->palette, palette_bytes, NV2A_FLUSH_TEXTURE_PALETTE);
        palette = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + texture->palette);
    }
    uint32_t window = texture->offset & 0xFC000000u;
    /* Only guest RAM (and its contiguous alias) is read; anything else is
     * declined rather than dereferenced. */
    if (!bytes || (window && window != 0x80000000u) ||
        bytes > 0x04000000u - (texture->offset & 0x03FFFFFFu))
        return 0;
    if (palette_bytes && (((texture->palette & 0xFC000000u) &&
                           (texture->palette & 0xFC000000u) != 0x80000000u) ||
                          (texture->palette & 0x03FFFFFFu) > 0x04000000u - 1024u))
        return 0;
    if (texture_requests++ && (texture_requests - 1) % 4096 == 0 && gl_stats_verbose())
        fprintf(stderr, "[NV2A GL] texture cache hits=%llu uploads=%llu live=%u "
                        "hashed=%llu MB lookup=%.1f ms decode=%.1f ms\n",
                (unsigned long long)texture_hits, (unsigned long long)texture_uploads,
                texture_cache_live, (unsigned long long)(texture_hashed_bytes >> 20),
                texture_lookup_ns / 1e6, texture_decode_ns / 1e6);

    TextureEntry *entry = NULL;
    uint64_t content = 0;
    uint32_t epoch = current_texture_epoch();
    if (bytes) {
        unsigned i = (unsigned)descriptor_hash(texture, linear_filter, target) &
                     (TEXTURE_CACHE_SLOTS - 1);
        while (texture_cache[i].valid) {
            TextureEntry *e = &texture_cache[i];
            if (e->target == target && e->linear_filter == linear_filter &&
                !memcmp(&e->descriptor, texture, sizeof *texture)) {
                entry = e;
                break;
            }
            i = (i + 1) & (TEXTURE_CACHE_SLOTS - 1);
        }
        /* Immutable level assets (S3TC compressed, swizzled, and 6-face
         * cubemaps) are not rewritten by the CPU every frame; skip periodic
         * re-hashing unless nv2a_gl_guest_write invalidated entry->epoch (= 0)
         * or 240 epochs elapsed. Keep per-epoch hashing for linear 2D textures
         * (e.g. XMV video frames). Set RECOMP_NV2A_HASH_ALL=1 to hash all. */
        static int hash_all = -1;
        if (hash_all < 0)
            hash_all = getenv("RECOMP_NV2A_HASH_ALL") != NULL;
        int is_linear_2d = (faces == 1) &&
                           (texture->color == 0x10 || texture->color == 0x11 ||
                            texture->color == 0x12 || texture->color == 0x13 ||
                            texture->color == 0x1C || texture->color == 0x1E ||
                            texture->color == 0x1D || texture->color == 0x1F ||
                            texture->color == 0x24 || texture->color == 0x25 ||
                            texture->color == 0x2E || texture->color == 0x2F ||
                            texture->color == 0x3F || texture->color == 0x40);
        int static_fresh = !hash_all && entry && entry->epoch != 0 &&
                           !is_linear_2d &&
                           (uint32_t)(epoch - entry->epoch) < 240u;
        if (entry && (entry->epoch == epoch || static_fresh)) {
            entry->last_used = ++texture_clock;
            texture_hits++;
            bind_tex_cached(unit, target, entry->id);
            if (start)
                texture_lookup_ns += timing_now() - start;
            return 1;
        }
        content = hash_bytes(source, bytes, 0);
        if (palette_bytes)
            content = hash_bytes(palette, palette_bytes, content);
        texture_hashed_bytes += bytes + palette_bytes;
        if (entry && entry->hash == content) {
            entry->epoch = epoch;
            entry->last_used = ++texture_clock;
            texture_hits++;
            bind_tex_cached(unit, target, entry->id);
            if (start)
                texture_lookup_ns += timing_now() - start;
            return 1;
        }
        if (!entry) {
            if (texture_cache_live >= TEXTURE_CACHE_LIVE) {
                evict_textures();
                i = (unsigned)descriptor_hash(texture, linear_filter, target) &
                    (TEXTURE_CACHE_SLOTS - 1);
            }
            while (texture_cache[i].valid)
                i = (i + 1) & (TEXTURE_CACHE_SLOTS - 1);
            entry = &texture_cache[i];
            memset(entry, 0, sizeof *entry);
            entry->descriptor = *texture;
            entry->linear_filter = linear_filter;
            entry->target = target;
            glGenTextures(1, &entry->id);
            entry->valid = 1;
            tex_cache_add_range(i, texture->offset, bytes, texture->palette);
            texture_cache_live++;
        }
    }
    if (start)
        texture_lookup_ns += timing_now() - start;
    uint64_t decode_start = timing_now();
    GLuint upload = entry ? entry->id : (faces == 6 ? cube_source : dest);
    GLenum compressed = faces == 1 ? s3tc_format(texture->color) : 0;
    {
        unsigned idx = (unsigned)(unit - GL_TEXTURE0);
        if (idx >= 2 && idx <= 7) {
            if (target == GL_TEXTURE_2D_ARRAY)
                bound_tex_array[idx] = upload;
            else
                bound_tex_2d[idx] = upload;
        }
    }
    glActiveTexture(unit);
    glBindTexture(target, upload);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, texture_wrap(texture->addr_u));
    glTexParameteri(target, GL_TEXTURE_WRAP_T, texture_wrap(texture->addr_v));
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    int ok = 1;
    if (compressed) {
        set_texture_swizzle(target, 1, 0);
        GLsizei size = (GLsizei)(((texture->width + 3) / 4) * ((texture->height + 3) / 4) *
                                 (texture->color == 0x0C ? 8 : 16));
        glCompressedTexImage2D(target, 0, compressed, texture->width, texture->height, 0,
                               size, source);
    } else if (faces == 1 && (texture->color == 0x12 || texture->color == 0x1E) &&
               texture->pitch % 4 == 0) {
        if (tex_alpha_diag()) {
            size_t zero = 0, total = (size_t)texture->width * texture->height;
            for (size_t i = 0; i < total; i++)
                if (source[i * 4 + 3] == 0)
                    zero++;
            fprintf(stderr, "[TEXALPHA] raw color=0x%02X %ux%u zero-alpha %zu/%zu\n",
                    texture->color, texture->width, texture->height, zero, total);
        }
        set_texture_swizzle(target, 0, texture->color == 0x1E);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, texture->pitch / 4);
        glTexImage2D(target, 0, GL_RGBA8, texture->width, texture->height, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, source);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    } else {
        uint32_t *out = ensure_decoded(pixels * faces);
        if (!out)
            return 0;
        for (unsigned face = 0; face < faces && ok; face++) {
            Nv2aTexture one = *texture;
            one.offset += face * texture->face_stride;
            const uint8_t *face_source = source + (size_t)face * texture->face_stride;
            if (!fast_decode(&one, face_source, palette, out + (size_t)face * pixels))
                ok = nv2a_backend_decode_texture(&one, out + (size_t)face * pixels);
        }
        if (ok) {
            if (tex_alpha_diag()) {
                size_t zero = 0, total = (size_t)texture->width * texture->height;
                uint64_t rsum = 0, gsum = 0, bsum = 0;
                for (size_t i = 0; i < total; i++) {
                    uint32_t v = out[i];
                    if ((v >> 24) == 0)
                        zero++;
                    rsum += (v >> 16) & 0xFFu;
                    gsum += (v >> 8) & 0xFFu;
                    bsum += v & 0xFFu;
                }
                fprintf(stderr, "[TEXALPHA] decoded color=0x%02X %ux%u zero-alpha %zu/%zu"
                        " mean rgb %.0f/%.0f/%.0f\n",
                        texture->color, texture->width, texture->height, zero, total,
                        total ? (double)rsum / total : 0.0,
                        total ? (double)gsum / total : 0.0,
                        total ? (double)bsum / total : 0.0);
            }
            set_texture_swizzle(target, 0, 0);
            if (faces == 6)
                glTexImage3D(target, 0, GL_RGBA8, texture->width, texture->height, faces, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, out);
            else
                glTexImage2D(target, 0, GL_RGBA8, texture->width, texture->height, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, out);
        }
    }
    (void)face_bytes;
    glActiveTexture(GL_TEXTURE0);
    if (decode_start)
        texture_decode_ns += timing_now() - decode_start;
    if (!ok || (gl_debug_errors() && glGetError() != GL_NO_ERROR)) {
        if (entry)
            entry->epoch = 0, entry->hash = ~content;
        return 0;
    }
    texture_uploads++;
    if (entry) {
        entry->hash = content;
        entry->epoch = epoch;
        entry->bytes = bytes;
        entry->last_used = ++texture_clock;
    }
    return 1;
}

/* Assign each triangle a pass later than the last pass touching any of its
 * tiles. Disjoint triangles can share a pass even when separated by other
 * draws in submission order. Each tile still observes the original order. */
static void draw_ordered_triangles(const Nv2aAccelVertex *vertices, uint32_t count,
                                 unsigned width, unsigned height)
{
    enum { MAX_TILES = 256, MAX_TRIANGLES = 2048 };
    const unsigned tile = 16;
    unsigned triangles = count / 3;
    unsigned groups = 0;
    unsigned previous_group = 0;
    int needs_reorder = 0;
    unsigned tile_width = (width + tile - 1) / tile;
    unsigned tile_height = (height + tile - 1) / tile;
    static uint16_t last_pass[MAX_TILES * MAX_TILES];
    static uint16_t occupied[MAX_TILES * MAX_TILES];
    static uint16_t pass[MAX_TRIANGLES];
    static unsigned lengths[MAX_TRIANGLES], cursor[MAX_TRIANGLES];
    static Nv2aAccelVertex ordered[MAX_TRIANGLES * 3];
    static unsigned batches, total_triangles, total_groups;

    if (triangles > MAX_TRIANGLES) {
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)count * sizeof *vertices,
                     vertices, GL_STREAM_DRAW);
        vertex_ring_valid = 0;
        for (uint32_t i = 0; i < count; i += 3) {
            glDrawArrays(GL_TRIANGLES, i, 3);
            nv2a_memory_barrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        }
        return;
    }
    memset(last_pass, 0, tile_width * tile_height * sizeof *last_pass);
    memset(lengths, 0, triangles * sizeof *lengths);
    for (unsigned triangle = 0; triangle < triangles; triangle++) {
        const Nv2aVertex *a = &vertices[triangle * 3].base;
        const Nv2aVertex *b = &vertices[triangle * 3 + 1].base;
        const Nv2aVertex *c = &vertices[triangle * 3 + 2].base;
        /* Include a pixel of margin for rasterizer coordinate rounding. */
        float x0 = fmaxf(0, fminf(a->x, fminf(b->x, c->x)) - 1.0f);
        float x1 = fminf(width, fmaxf(a->x, fmaxf(b->x, c->x)) + 1.0f);
        float y0 = fmaxf(0, fminf(a->y, fminf(b->y, c->y)) - 1.0f);
        float y1 = fminf(height, fmaxf(a->y, fmaxf(b->y, c->y)) + 1.0f);
        unsigned group = 0;
        if (x0 < x1 && y0 < y1) {
            unsigned left = (unsigned)(x0 / tile), right = (unsigned)ceilf(x1 / tile);
            unsigned bottom = (unsigned)(y0 / tile), top = (unsigned)ceilf(y1 / tile);
            const Nv2aVertex *points[] = {a, b, c};
            double edge_x[3], edge_y[3], limit[3];
            double area = ((double)b->x - a->x) * ((double)c->y - a->y) -
                          ((double)b->y - a->y) * ((double)c->x - a->x);
            int check_edges = fabs(area) > 1.0;
            unsigned used = 0;
            for (unsigned i = 0; i < 3; i++) {
                const Nv2aVertex *p = points[i], *q = points[(i + 1) % 3];
                double sign = area < 0 ? -1.0 : 1.0;
                edge_x[i] = ((double)p->y - q->y) * sign;
                edge_y[i] = ((double)q->x - p->x) * sign;
                /* A separating edge must exclude the whole expanded tile. */
                limit[i] = edge_x[i] * p->x + edge_y[i] * p->y -
                           (tile * 0.5 + 2.0) * (fabs(edge_x[i]) + fabs(edge_y[i]));
                if (fabsf(p->x) > 32768.0f || fabsf(p->y) > 32768.0f)
                    check_edges = 0;
            }
            for (unsigned y = bottom; y < top; y++) {
                double cy = tile * (y + 0.5);
                for (unsigned x = left; x < right; x++) {
                    double cx = tile * (x + 0.5);
                    if (check_edges &&
                        (edge_x[0] * cx + edge_y[0] * cy < limit[0] ||
                         edge_x[1] * cx + edge_y[1] * cy < limit[1] ||
                         edge_x[2] * cx + edge_y[2] * cy < limit[2]))
                        continue;
                    unsigned index = y * tile_width + x;
                    occupied[used++] = (uint16_t)index;
                    unsigned previous = last_pass[index];
                    if (previous > group)
                        group = previous;
                }
            }
            for (unsigned i = 0; i < used; i++)
                last_pass[occupied[i]] = (uint16_t)(group + 1);
        }
        pass[triangle] = (uint16_t)group;
        needs_reorder |= group < previous_group;
        previous_group = group;
        lengths[group]++;
        if (group >= groups)
            groups = group + 1;
    }
    if (needs_reorder) {
        unsigned first = 0;
        for (unsigned group = 0; group < groups; group++) {
            cursor[group] = first;
            first += lengths[group];
        }
        for (unsigned triangle = 0; triangle < triangles; triangle++)
            memcpy(&ordered[3 * cursor[pass[triangle]]++], &vertices[3 * triangle],
                   3 * sizeof *vertices);
        vertices = ordered;
    }
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)count * sizeof *vertices,
                 vertices, GL_STREAM_DRAW);
        vertex_ring_valid = 0;
    unsigned first = 0;
    for (unsigned group = 0; group < groups; group++) {
        if (group)
            nv2a_memory_barrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        glDrawArrays(GL_TRIANGLES, first * 3, lengths[group] * 3);
        first += lengths[group];
    }
    total_triangles += triangles;
    total_groups += groups;
    if (++batches % 256 == 0)
        fprintf(stderr, "[NV2A GL] depth draws batches=%u triangles=%u passes=%u\n",
                batches, total_triangles, total_groups);
}

static int import_fixed_depth(unsigned width, unsigned height,
                              const Rect *seeds, unsigned seed_count,
                              GLenum compare, int write,
                              const float *direct_source, unsigned stride)
{
    if ((fixed_depth_width != width || fixed_depth_height != height) &&
        pending_stencil_packed && pending_stencil.surface)
        /* The attachment is about to be reallocated: publish its stencil
         * while the old storage still holds it. */
        sync_stencil(NV2A_FLUSH_DEPTH_SIZE);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, fixed_depth_texture);
    if (fixed_depth_width != width || fixed_depth_height != height) {
        if (fixed_depth_packed)
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, width, height, 0,
                         GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
        else
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, width, height, 0,
                         GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        fixed_depth_width = width;
        fixed_depth_height = height;
        fixed_depth_fbo_ok = 0;
    }
    if (direct_source && !fixed_depth_packed) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        for (unsigned i = 0; i < seed_count; i++) {
            Rect r = seeds[i];
            unsigned w = r.right - r.left, h = r.top - r.bottom;
            for (unsigned row = 0; row < h; row++) {
                const float *src = direct_source + (size_t)(r.bottom + row) * stride + r.left;
                float *dst = depth_readback + (size_t)row * w;
                for (unsigned column = 0; column < w; column++) {
                    float z = src[column] * (1.0f / 16777216.0f);
                    dst[column] = z > 0.0f ? (z < 1.0f ? z : 1.0f) : 0.0f;
                }
            }
            glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom, w, h,
                            GL_DEPTH_COMPONENT, GL_FLOAT, depth_readback);
        }
        seed_count = 0;
    }
    glActiveTexture(GL_TEXTURE0);
    bound_depth = NULL;
    GLenum depth_attachment = fixed_depth_packed ? GL_DEPTH_STENCIL_ATTACHMENT
                                                : GL_DEPTH_ATTACHMENT;
    glFramebufferTexture2D(GL_FRAMEBUFFER, depth_attachment, GL_TEXTURE_2D,
                           fixed_depth_texture, 0);
    /* Completeness does not change while the same texture stays attached.
     * Asking every depth draw stalls the Apple GPU for the whole frame. */
    if (!fixed_depth_fbo_ok) {
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (glGetError() != GL_NO_ERROR || status != GL_FRAMEBUFFER_COMPLETE) {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                   GL_TEXTURE_2D, 0, 0);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                   GL_TEXTURE_2D, 0, 0);
            if (fixed_depth_packed) {
                fprintf(stderr, "[NV2A GL] packed depth-stencil framebuffer incomplete\n");
                packed_stencil_failed = 1;
                fixed_depth_packed = 0;
            }
            fixed_depth_width = fixed_depth_height = 0;
            fixed_depth_fbo_ok = 0;
            return 0;
        }
        fixed_depth_fbo_ok = 1;
    }
    set_clip_zero_to_one();
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    if (fixed_depth_packed) {
        /* Depth seeding must not wipe stencil already stored in the attachment. */
        glDisable(GL_STENCIL_TEST);
        glStencilMask(0);
    }
    if (seed_count) {
        use_program(depth_import_program);
        glEnable(GL_SCISSOR_TEST);
        set_color_mask(0);
        glDepthFunc(GL_ALWAYS);
        for (unsigned i = 0; i < seed_count; i++) {
            Rect r = seeds[i];
            glScissor(r.left, r.bottom, r.right - r.left, r.top - r.bottom);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_SCISSOR_TEST);
    }
    glDepthFunc(compare);
    glDepthMask(write);
    return 1;
}

static int fixed_depth_matches(const float *depth, unsigned stride,
                               unsigned x, unsigned y, unsigned w, unsigned h)
{
    if (depth != fixed_depth_cache.surface || stride != fixed_depth_cache.stride ||
        x < fixed_depth_cache.x || y < fixed_depth_cache.y ||
        x + w > fixed_depth_cache.x + fixed_depth_cache.width ||
        y + h > fixed_depth_cache.y + fixed_depth_cache.height)
        return 0;
    const float *cached = fixed_depth_cache.pixels +
                          (size_t)(y - fixed_depth_cache.y) * fixed_depth_cache.width +
                          (x - fixed_depth_cache.x);
    for (unsigned row = 0; row < h; row++)
        if (memcmp(depth + (size_t)(y + row) * stride + x,
                   cached + (size_t)row * fixed_depth_cache.width,
                   (size_t)w * sizeof *depth))
            return 0;
    return 1;
}

static void end_fixed_depth(void)
{
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    set_clip_neg_one_to_one();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
}

static void export_fixed_depth(unsigned x, unsigned y, unsigned rw, unsigned rh,
                              void *destination)
{
#ifndef __APPLE__
    if (fixed_depth_packed) {
        /* The packed texture is a depth/stencil attachment. Read it directly
         * instead of rendering it through a color attachment, and detach it
         * from the draw FBO first so the read and draw sides do not reference
         * the same image.
         *
         * The read is in the texture's own GL_DEPTH_STENCIL/UNSIGNED_INT_24_8
         * layout and the depth is unpacked below. GLES rejects this read with
         * GL_INVALID_OPERATION without GL_NV_read_depth_stencil, so on a GLES
         * context only the removable path below is reachable. */
        size_t pixels = (size_t)rw * rh, i;
        if (packed_depth_capacity < pixels) {
            uint32_t *buffer = realloc(packed_depth_transfer,
                                       pixels * sizeof *buffer);
            if (!buffer)
                return;
            packed_depth_transfer = buffer;
            packed_depth_capacity = pixels;
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, depth_read_framebuffer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, fixed_depth_texture, 0);
        glReadPixels(x, y, rw, rh, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8,
                     packed_depth_transfer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                               GL_TEXTURE_2D, fixed_depth_texture, 0);
        /* A failed read leaves its GL error for sync_depth() to see, so this
         * unpack only matters when the caller's check passes. */
        for (i = 0; i < pixels; i++)
            ((float *)destination)[i] =
                (float)(packed_depth_transfer[i] >> 8) * (1.0f / 16777216.0f);
        return;
    }
#endif
    if (read_fixed_depth_directly && !fixed_depth_packed) {
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                               fixed_depth_texture, 0);
        glReadPixels(x, y, rw, rh, GL_DEPTH_COMPONENT, GL_FLOAT, destination);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, depth_read_framebuffer);
    use_program(depth_export_program);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, rw, rh);
    set_blend(0, GL_ONE, GL_ZERO);
    set_color_mask(0x01010101u);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(x, y, rw, rh, GL_RED, GL_FLOAT, destination);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
}

static void sync_depth(unsigned reason)
{
    unsigned n;

    if (!pending_depth.surface)
        return;
    unsigned x = pending_depth.left, y = pending_depth.bottom;
    unsigned w = pending_depth.right - x, h = pending_depth.top - y;
    /* The pending rectangle is a union of draws, so it can be bigger than the
     * rectangle that last sized this buffer, and a stencil-only batch sets one
     * without allocating here at all. Size for this export before writing. */
    size_t bytes = (size_t)w * h * sizeof *depth_readback;
    if (bytes > depth_readback_size) {
        float *buffer = realloc(depth_readback, bytes);
        if (!buffer) {
            fprintf(stderr, "[NV2A GL] depth readback buffer allocation failed\n");
            pending_depth.surface = NULL;
            defer_color = 0;
            return;
        }
        depth_readback = buffer;
        depth_readback_size = bytes;
    }
    uint64_t start = timing_now();
    export_fixed_depth(x, y, w, h, depth_readback);
    if (glGetError() == GL_NO_ERROR) {
        for (unsigned row = 0; row < h; row++) {
            float *dst = pending_depth.surface + (size_t)(y + row) * pending_depth.stride + x;
            const float *src = depth_readback + (size_t)row * w;
            for (unsigned column = 0; column < w; column++)
                if (src[column] > 0.0f && src[column] < 1.0f)
                    dst[column] = src[column] * 16777216.0f;
        }
    } else {
        fprintf(stderr, "[NV2A GL] deferred depth readback failed\n");
        defer_color = 0;
    }
    pending_depth.surface = NULL;
    if (start)
        depth_flush_ns += timing_now() - start;
    n = pending_depth.flushes++;
    count_flush(depth_flush_reason, reason, n, "depth");
    if (n % 256 == 0)
        fprintf(stderr, "[NV2A GL] deferred depth draws=%u readbacks=%u\n",
                pending_depth.draws, pending_depth.flushes);
}

#ifdef __APPLE__
static void collect_visibility(void);
void nv2a_gl_poll_visibility(int wait_all);

static void vis_reclaim_head(void)
{
    unsigned oldest = (vis_rep_head != vis_rep_tail)
                      ? vis_reports[vis_rep_head & (VIS_REPORT_RING - 1)].q_first
                      : vis_cur_first;
    vis_q_head = oldest;
}

static void vis_query_pause(void)
{
    if (!vis_query_open)
        return;
    glEndQuery(GL_SAMPLES_PASSED);
    vis_cur_count++;
    vis_query_open = 0;
}

static void vis_query_begin(void)
{
    if (diag_no_vis())
        return;
    if (vis_query_open)
        return;
    if (!visibility_query_ready) {
        glGenQueries(VIS_QUERY_POOL, vis_pool);
        visibility_query_ready = 1;
    }
    vis_reclaim_head();
    if ((vis_q_tail - vis_q_head) >= VIS_QUERY_POOL) {
        if (vis_rep_head != vis_rep_tail)
            nv2a_gl_poll_visibility(1);
        else
            collect_visibility();
        vis_reclaim_head();
    }
    if ((vis_q_tail - vis_q_head) >= VIS_QUERY_POOL)
        collect_visibility();
    unsigned slot = vis_q_tail++ & (VIS_QUERY_POOL - 1);
    glBeginQuery(GL_SAMPLES_PASSED, vis_pool[slot]);
    vis_query_open = 1;
}

static void vis_write_guest_report(uint32_t guest_va, uint64_t stamp, uint32_t total)
{
    uint8_t *mem = (uint8_t *)xbox_GetMemoryOffset();
    memcpy(mem + guest_va, &stamp, 8);
    memcpy(mem + guest_va + 8, &total, 4);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memset(mem + guest_va + 12, 0, 4);
}

void nv2a_gl_poll_visibility(int wait_all)
{
    if (vis_rep_head == vis_rep_tail)
        return;
    while (vis_rep_head != vis_rep_tail) {
        PendingVisReport *r = &vis_reports[vis_rep_head & (VIS_REPORT_RING - 1)];
        if (!wait_all && r->q_count > 0) {
            GLuint avail = 0;
            unsigned last_q = (r->q_first + r->q_count - 1u) & (VIS_QUERY_POOL - 1);
            glGetQueryObjectuiv(vis_pool[last_q], GL_QUERY_RESULT_AVAILABLE, &avail);
            if (!avail) {
                if (vis_flushed_tail != vis_rep_tail) {
                    glFlush();
                    vis_flushed_tail = vis_rep_tail;
                }
                break;
            }
        }
        uint32_t delta = 0;
        for (unsigned k = 0; k < r->q_count; k++) {
            GLuint passed = 0;
            unsigned q = (r->q_first + k) & (VIS_QUERY_POOL - 1);
            glGetQueryObjectuiv(vis_pool[q], GL_QUERY_RESULT, &passed);
            delta += passed;
        }
        if (r->clear_gen != vis_resolved_gen) {
            vis_resolved_gen = r->clear_gen;
            vis_resolved_sum = 0;
        }
        vis_resolved_sum += delta;
        vis_write_guest_report(r->guest_va, r->stamp, r->cpu_count + vis_resolved_sum);
        vis_rep_head++;
        vis_async_resolved++;
        visibility_collections++;
    }
    vis_reclaim_head();
}

int nv2a_gl_submit_visibility_report(uint32_t guest_va, uint64_t stamp, uint32_t cpu_count)
{
    vis_query_pause();
    if (!vis_cur_count && vis_rep_head == vis_rep_tail) {
        if (vis_clear_gen != vis_resolved_gen) {
            vis_resolved_gen = vis_clear_gen;
            vis_resolved_sum = 0;
        }
        vis_write_guest_report(guest_va, stamp, cpu_count + vis_resolved_sum);
        return 1;
    }
    if ((vis_rep_tail - vis_rep_head) >= VIS_REPORT_RING)
        nv2a_gl_poll_visibility(1);
    PendingVisReport *r = &vis_reports[vis_rep_tail & (VIS_REPORT_RING - 1)];
    r->guest_va = guest_va;
    r->stamp = stamp;
    r->cpu_count = cpu_count;
    r->clear_gen = vis_clear_gen;
    r->q_first = vis_cur_first;
    r->q_count = vis_cur_count;
    vis_rep_tail++;
    vis_cur_first = vis_q_tail;
    vis_cur_count = 0;
    vis_async_submitted++;
    return 1;
}
#else
void nv2a_gl_poll_visibility(int wait_all) { (void)wait_all; }
int nv2a_gl_submit_visibility_report(uint32_t guest_va, uint64_t stamp, uint32_t cpu_count)
{
    (void)guest_va; (void)stamp; (void)cpu_count;
    return 0;
}
#endif

static void collect_visibility(void)
{
#ifdef __APPLE__
    vis_query_pause();
    if (!vis_cur_count)
        return;
    uint64_t start = timing_now();
    visibility_collections++;
    uint32_t count = 0;
    for (unsigned k = 0; k < vis_cur_count; k++) {
        GLuint passed = 0;
        unsigned q = (vis_cur_first + k) & (VIS_QUERY_POOL - 1);
        glGetQueryObjectuiv(vis_pool[q], GL_QUERY_RESULT, &passed);
        count += passed;
    }
    visibility_accumulated += count;
    vis_cur_first = vis_q_tail;
    vis_cur_count = 0;
    vis_reclaim_head();
    if (start)
        visibility_map_ns += timing_now() - start;
#else
    if (!visibility_used)
        return;
    uint64_t start = timing_now();
    visibility_collections++;
    nv2a_memory_barrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, visibility_buffer);
    const uint32_t *mapped = glMapBufferRange(GL_ATOMIC_COUNTER_BUFFER, 0,
                                               visibility_used * sizeof *mapped,
                                               GL_MAP_READ_BIT);
    if (mapped) {
        uint32_t count = 0;
        for (unsigned slot = 0; slot < visibility_used; slot++)
            if (visibility_valid[slot])
                count += mapped[slot];
        if (glUnmapBuffer(GL_ATOMIC_COUNTER_BUFFER))
            visibility_accumulated += count;
    }
    visibility_used = 0;
    if (start)
        visibility_map_ns += timing_now() - start;
#endif
}

uint32_t nv2a_gl_read_visibility(int discard)
{
#ifdef __APPLE__
    vis_query_pause();
    if (discard) {
        vis_clear_gen++;
        vis_cur_first = vis_q_tail;
        vis_cur_count = 0;
        visibility_accumulated = 0;
        vis_reclaim_head();
        return 0;
    }
    nv2a_gl_poll_visibility(1);
    collect_visibility();
    uint32_t result = visibility_accumulated;
    visibility_accumulated = 0;
    return result;
#else
    if (!discard)
        collect_visibility();
    uint32_t result = discard ? 0 : visibility_accumulated;
    visibility_used = 0;
    visibility_accumulated = 0;
    return result;
#endif
}

/* ── Register combiners as GLSL ─────────────────────────────────────────
 *
 * The same rules as nv2a_rc_eval (nv2a_combiner.c), emitted as source once per
 * distinct program. Constants are uniforms, so a program that only changes
 * its factors reuses the compiled shader. The function works in true RGBA
 * and returns the guest's BGRA byte order the renderer keeps throughout. */
typedef struct {
    char *text;
    size_t used, size;
} Source;

static void emit(Source *out, const char *format, ...)
{
    va_list args;
    for (;;) {
        va_start(args, format);
        int n = vsnprintf(out->text + out->used, out->size - out->used, format, args);
        va_end(args);
        if (n >= 0 && out->used + (size_t)n < out->size) {
            out->used += (size_t)n;
            return;
        }
        size_t grow = out->size ? out->size * 2 : 8192;
        while (grow < out->used + (size_t)(n > 0 ? n : 0) + 1)
            grow *= 2;
        char *text = realloc(out->text, grow);
        if (!text)
            return;
        out->text = text;
        out->size = grow;
    }
}

static const char *const rc_register_names[16] = {
    "rZ", "rC0", "rC1", "rFOG", "rV0", "rV1", "r6", "r7",
    "rT0", "rT1", "rT2", "rT3", "rR0", "rR1", "rSUM", "rEF",
};

/* PS_INPUTMAPPING applied to scalar or vector expression x. */
static void rc_map(Source *out, uint32_t byte, const char *x, const char *zero)
{
    switch ((byte >> 5) & 7) {
    case 0: emit(out, "max(%s, %s)", x, zero); break;
    case 1: emit(out, "(1.0 - clamp(%s, 0.0, 1.0))", x); break;
    case 2: emit(out, "(2.0 * max(%s, %s) - 1.0)", x, zero); break;
    case 3: emit(out, "(-2.0 * max(%s, %s) + 1.0)", x, zero); break;
    case 4: emit(out, "(max(%s, %s) - 0.5)", x, zero); break;
    case 5: emit(out, "(-max(%s, %s) + 0.5)", x, zero); break;
    case 6: emit(out, "(%s)", x); break;
    default: emit(out, "(-(%s))", x); break;
    }
}

static int tex_nobgra_diag(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_TEX_NOBGRA") != NULL;
    return on;
}

static int debug_chan_diag(void)
{
    static int chan = -1;
    if (chan < 0) {
        const char *e = getenv("RECOMP_NV2A_DEBUG_CHAN");
        chan = e ? atoi(e) : 0;
    }
    return chan;
}

static int no_dotmap_diag(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_NO_DOTMAP") != NULL;
    return on;
}

static int white_diffuse_diag(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_WHITE_DIFFUSE") != NULL;
    return on;
}

static int tex_opaque_diag(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_TEX_OPAQUE") != NULL;
    return on;
}

static int no_bgra_diag(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_NV2A_NO_BGRA") != NULL;
    return on;
}

static void rc_read_rgb(Source *out, uint32_t byte)
{
    uint32_t reg = byte & 0xF;
    char x[32];
    if (!reg || (byte & 0x10)) {
        snprintf(x, sizeof x, "%s", reg ? rc_register_names[reg] : "rZ");
        snprintf(x, sizeof x, "%s.a", reg ? rc_register_names[reg] : "rZ");
        emit(out, "vec3(");
        rc_map(out, byte, x, "0.0");
        emit(out, ")");
        return;
    }
    snprintf(x, sizeof x, "%s.rgb", rc_register_names[reg]);
    rc_map(out, byte, x, "vec3(0.0)");
}

static void rc_read_alpha(Source *out, uint32_t byte)
{
    char x[32];
    snprintf(x, sizeof x, "%s.%c", rc_register_names[byte & 0xF], (byte & 0x10) ? 'a' : 'b');
    rc_map(out, byte, x, "0.0");
}

static void rc_map_out(Source *out, uint32_t mapping, const char *x)
{
    switch (mapping) {
    case 0x08: emit(out, "(%s - 0.5)", x); break;
    case 0x10: emit(out, "(%s * 2.0)", x); break;
    case 0x18: emit(out, "((%s - 0.5) * 2.0)", x); break;
    case 0x20: emit(out, "(%s * 4.0)", x); break;
    case 0x30: emit(out, "(%s * 0.5)", x); break;
    default: emit(out, "(%s)", x); break;
    }
}

static const char *const stage_samplers[4] = {
    "source_texels", "second_texels", "third_texels", "fourth_texels",
};

/* The function's text for program `cp`, or NULL. */
static char *generate_combiner(const Nv2aCombinerProgram *cp)
{
    const Nv2aCombiner *rc = &cp->rc;
    uint32_t n = rc->control & 0xFF, flags = rc->control >> 8;
    Source out = {0};
    int has_dot = 0;

    if (n > 8)
        n = 8;
    for (unsigned st = 0; st < 4; st++) {
        unsigned m = cp->stage_mode[st];
        if (m == 9 || m == 14 || m == 17 || m == 34)
            has_dot = 1;
    }
    if (has_dot) {
        emit(&out, "vec3 _dm0(vec4 c) { return c.rgb; }\n"
                   "vec3 _dm1(vec4 c) { return (c.rgb * 255.0 - 128.0) / 127.0; }\n"
                   "vec3 _dm2(vec4 c) { vec3 x = c.rgb * 255.0; "
                   "return mix((x + 0.5) / 127.5, (x - 255.5) / 127.5, step(128.0, x)); }\n"
                   "vec3 _dm3(vec4 c) { vec3 x = c.rgb * 255.0; "
                   "return mix(x / 127.0, (x - 256.0) / 127.0, step(128.0, x)); }\n");
    }
    emit(&out, "vec4 generic_combiner() {\n"
               "  float pw = uvq.w != 0.0 ? uvq.w : 1.0;\n"
               "  vec4 tc[4];\n"
               "  tc[0] = stq0 / pw; tc[1] = stq1 / pw; tc[2] = stq2 / pw; tc[3] = stq3 / pw;\n"
               "  vec4 rZ = vec4(0.0), r6 = vec4(0.0), r7 = vec4(0.0);\n"
               "  vec4 rFOG = vec4(rc_fog_color.rgb, fog_f);\n"
               "  vec4 rV0 = %s, rV1 = d1_rgba;\n"
               "  vec4 rC0 = vec4(0.0), rC1 = vec4(0.0);\n"
               "  vec4 rT0, rT1, rT2, rT3;\n",
         white_diffuse_diag() ? "vec4(1.0)" : "diffuse_rgba");
    /* Always declared: the debug channels reference them, and a shader that
     * fails to compile declines the draw silently. */
    emit(&out, "  float dot1 = 0.0, dot2 = 0.0, dot3 = 0.0;\n");
    for (unsigned st = 0; st < 4; st++) {
        unsigned mode = cp->stage_mode[st];
        unsigned dmap = (st >= 1) ? ((rc->dot_rgbmapping >> ((st - 1) * 4)) & 3u) : 0u;
        if (no_dotmap_diag())
            dmap = 0;
        unsigned in_st = (st == 2) ? ((rc->other_stage_input >> 16) & 3u) :
                         (st == 3) ? ((rc->other_stage_input >> 20) & 3u) : 0u;
        if (st > 0 && in_st >= st)
            in_st = 0;
        switch (mode) {
        case 0:
            emit(&out, "  rT%u = vec4(0.0, 0.0, 0.0, 1.0);\n", st);
            break;
        case 1: case 2: {
            unsigned bm = (cp->border_mask >> (st * 2u)) & 3u;
            const char *swz = tex_nobgra_diag() ? "rgba" : "bgra";
            if (bm) {
                emit(&out, "  { float q = tc[%u].w != 0.0 ? tc[%u].w : 1.0;\n"
                           "    vec2 _uv = tc[%u].xy / q * rc_tex_scale[%u];\n"
                           "    vec4 _tx = texture(%s, _uv).%s;\n"
                           "    bool _oob = %s;\n"
                           "    rT%u = _oob ? rc_border_color[%u] : _tx; }\n",
                     st, st, st, st, stage_samplers[st], swz,
                     bm == 3 ? "(_uv.x < 0.0 || _uv.x > 1.0 || _uv.y < 0.0 || _uv.y > 1.0)"
                     : bm == 1 ? "(_uv.x < 0.0 || _uv.x > 1.0)"
                               : "(_uv.y < 0.0 || _uv.y > 1.0)",
                     st, st);
            } else {
                emit(&out, "  { float q = tc[%u].w != 0.0 ? tc[%u].w : 1.0;\n"
                           "    rT%u = texture(%s, tc[%u].xy / q * rc_tex_scale[%u]).%s; }\n",
                     st, st, st, stage_samplers[st], st, st, swz);
            }
            if (tex_opaque_diag())
                emit(&out, "  rT%u.a = 1.0;\n", st);
            break;
        }
        case 3:
            /* The hardware ignores the fourth texture-coordinate component for
             * cubemaps, and Riddick sets it to zero: dividing by w here samples
             * the wrong cube face and darkens exactly the models that use it.
             * xemu PR #2016, which fixed this title's lighting. */
            emit(&out, "  rT%u = texture(cube_texels, cube_coord(stq%u.xyz)).bgra;\n", st, st);
            break;
        case 4:
            emit(&out, "  rT%u = clamp(tc[%u], 0.0, 1.0);\n", st, st);
            break;
        case 5:
            for (unsigned j = 0; j < 4; j++) {
                int ge = (cp->clip_plane_mode >> (st * 4 + j)) & 1;
                emit(&out, "  if (tc[%u].%c %s 0.0) discard;\n", st, "xyzw"[j],
                     ge ? ">=" : "<");
            }
            emit(&out, "  rT%u = vec4(0.0);\n", st);
            break;
        case 9:
            if (st >= 2) {
                unsigned bm = (cp->border_mask >> (st * 2u)) & 3u;
                const char *swz = tex_nobgra_diag() ? "rgba" : "bgra";
                emit(&out, "  { dot%u = dot(tc[%u].xyz, _dm%u(rT%u));\n"
                           "    vec2 _uv = vec2(dot%u, dot%u) * rc_tex_scale[%u];\n"
                           "    vec4 _tx = texture(%s, _uv).%s;\n",
                     st, st, dmap, in_st, st - 1, st, st, stage_samplers[st], swz);
                if (bm) {
                    emit(&out, "    bool _oob = %s;\n"
                               "    rT%u = _oob ? rc_border_color[%u] : _tx; }\n",
                         bm == 3 ? "(_uv.x < 0.0 || _uv.x > 1.0 || _uv.y < 0.0 || _uv.y > 1.0)"
                         : bm == 1 ? "(_uv.x < 0.0 || _uv.x > 1.0)"
                                   : "(_uv.y < 0.0 || _uv.y > 1.0)",
                         st, st);
                } else {
                    emit(&out, "    rT%u = _tx; }\n", st);
                }
            } else {
                emit(&out, "  rT%u = vec4(0.0);\n", st);
            }
            break;
        case 14:
            if (st == 3) {
                emit(&out, "  dot3 = dot(tc[3].xyz, _dm%u(rT%u));\n"
                           "  rT3 = texture(cube_texels, cube_coord(vec3(dot1, dot2, dot3))).bgra;\n",
                     dmap, in_st);
            } else {
                emit(&out, "  rT%u = vec4(0.0);\n", st);
            }
            break;
        case 17:
            if (st >= 1) {
                emit(&out, "  dot%u = dot(tc[%u].xyz, _dm%u(rT%u));\n"
                           "  rT%u = vec4(0.0);\n",
                     st, st, dmap, in_st, st);
            } else {
                emit(&out, "  rT0 = vec4(0.0);\n");
            }
            break;
        case 32:
            emit(&out, "  rT%u = vec4(1.0);\n", st);
            break;
        case 33: {
            unsigned bm = (cp->border_mask >> (st * 2u)) & 3u;
            if (bm) {
                emit(&out, "  { vec2 _uv = tc[%u].xy * rc_tex_scale[%u];\n"
                           "    vec4 _tx = texture(%s, _uv).bgra;\n"
                           "    bool _oob = %s;\n"
                           "    rT%u = _oob ? rc_border_color[%u] : _tx; }\n",
                     st, st, stage_samplers[st],
                     bm == 3 ? "(_uv.x < 0.0 || _uv.x > 1.0 || _uv.y < 0.0 || _uv.y > 1.0)"
                     : bm == 1 ? "(_uv.x < 0.0 || _uv.x > 1.0)"
                               : "(_uv.y < 0.0 || _uv.y > 1.0)",
                     st, st);
            } else {
                emit(&out, "  rT%u = texture(%s, tc[%u].xy * rc_tex_scale[%u]).bgra;\n",
                     st, stage_samplers[st], st, st);
            }
            break;
        }
        case 34:
            if (st == 3) {
                emit(&out, "  dot3 = dot(tc[3].xyz, _dm%u(rT%u));\n"
                           "  rT3 = texture(fourth_texels, cube_coord(vec3(dot1, dot2, dot3)).xy).bgra;\n",
                     dmap, in_st);
            } else {
                emit(&out, "  rT%u = vec4(0.0);\n", st);
            }
            break;
        default:
            emit(&out, "  rT%u = vec4(0.0);\n", st);
            break;
        }
    }
    emit(&out, "  vec4 rR0 = vec4(0.0, 0.0, 0.0, %s), rR1 = vec4(0.0);\n"
               "  vec4 rSUM = vec4(0.0), rEF = vec4(0.0);\n",
         (rc->stage_program & 0x1F) ? "rT0.a" : "1.0");

    for (uint32_t st = 0; st < n; st++) {
        uint32_t icw = rc->color_icw[st], ocw = rc->color_ocw[st];
        uint32_t aicw = rc->alpha_icw[st], aocw = rc->alpha_ocw[st];
        uint32_t fl = ocw >> 12, afl = aocw >> 12;
        uint32_t ab_dest = (ocw >> 4) & 0xF, cd_dest = ocw & 0xF;
        uint32_t sum_dest = (ocw >> 8) & 0xF;
        uint32_t aab_dest = (aocw >> 4) & 0xF, acd_dest = aocw & 0xF;
        uint32_t asum_dest = (aocw >> 8) & 0xF;
        if (!(ab_dest || cd_dest || sum_dest || aab_dest || acd_dest || asum_dest))
            continue;
        emit(&out, "  {\n    rC0 = rc_c0[%u]; rC1 = rc_c1[%u];\n",
             (flags & 0x010) ? st : 0, (flags & 0x100) ? st : 0);
        emit(&out, "    vec3 ab = vec3(0.0), cd = vec3(0.0); float aab = 0.0, acd = 0.0;\n");
        int mux = (sum_dest && (fl & 4)) || (asum_dest && (afl & 4));
        if (mux)
            emit(&out, "    bool mux_cd = %s;\n", (flags & 1) ? "rR0.a >= 0.5"
                                                           : "(int(rR0.a * 255.0) & 1) != 0");
        for (unsigned half = 0; half < 2; half++) {
            uint32_t inputs = half ? icw : icw >> 16;
            int dot = half ? (fl & 1) : (fl & 2);
            if (!(half ? (cd_dest || sum_dest) : (ab_dest || sum_dest)))
                continue;
            emit(&out, "    %s = ", half ? "cd" : "ab");
            if (dot) {
                emit(&out, "vec3(dot(");
                rc_read_rgb(&out, inputs >> 8);
                emit(&out, ", ");
                rc_read_rgb(&out, inputs);
                emit(&out, "));\n");
            } else {
                rc_read_rgb(&out, inputs >> 8);
                emit(&out, " * ");
                rc_read_rgb(&out, inputs);
                emit(&out, ";\n");
            }
        }
        if (aab_dest || asum_dest) {
            emit(&out, "    aab = ");
            rc_read_alpha(&out, aicw >> 24);
            emit(&out, " * ");
            rc_read_alpha(&out, aicw >> 16);
            emit(&out, ";\n");
        }
        if (acd_dest || asum_dest) {
            emit(&out, "    acd = ");
            rc_read_alpha(&out, aicw >> 8);
            emit(&out, " * ");
            rc_read_alpha(&out, aicw);
            emit(&out, ";\n");
        }
        static const char *const rgb_value[3] = {"ab", "cd", NULL};
        for (unsigned which = 0; which < 3; which++) {
            uint32_t dest = which == 0 ? ab_dest : which == 1 ? cd_dest : sum_dest;
            if (!dest)
                continue;
            const char *value = rgb_value[which];
            char sum[64];
            if (which == 2) {
                snprintf(sum, sizeof sum, "%s", (fl & 4) ? "(mux_cd ? cd : ab)" : "(ab + cd)");
                value = sum;
            }
            if (dest == 0)
                continue;
            emit(&out, "    %s.rgb = clamp(", rc_register_names[dest]);
            rc_map_out(&out, fl & 0x38, value);
            emit(&out, ", -1.0, 1.0);\n");
            if ((which == 0 && (fl & 0x80)) || (which == 1 && (fl & 0x40)))
                emit(&out, "    %s.a = %s.b;\n", rc_register_names[dest], rc_register_names[dest]);
        }
        static const char *const alpha_value[3] = {"aab", "acd", NULL};
        for (unsigned which = 0; which < 3; which++) {
            uint32_t dest = which == 0 ? aab_dest : which == 1 ? acd_dest : asum_dest;
            if (!dest)
                continue;
            const char *value = which == 2 ? ((afl & 4) ? "(mux_cd ? acd : aab)" : "(aab + acd)")
                                           : alpha_value[which];
            emit(&out, "    %s.a = clamp(", rc_register_names[dest]);
            rc_map_out(&out, afl & 0x38, value);
            emit(&out, ", -1.0, 1.0);\n");
        }
        emit(&out, "    rZ = vec4(0.0);\n  }\n");
    }

    emit(&out, "  vec4 result;\n");
    if (rc->final0 || rc->final1) {
        uint32_t f0 = rc->final0, f1 = rc->final1, fflags = f1 & 0xFF;
        emit(&out, "  rC0 = rc_final_c0; rC1 = rc_final_c1;\n");
        emit(&out, "  rSUM = vec4(%s + %s, 0.0);\n",
             (fflags & 0x40) ? "(1.0 - rV1.rgb)" : "rV1.rgb",
             (fflags & 0x20) ? "(1.0 - rR0.rgb)" : "rR0.rgb");
        if (fflags & 0x80)
            emit(&out, "  rSUM.rgb = clamp(rSUM.rgb, 0.0, 1.0);\n");
        emit(&out, "  { vec3 e = ");
        rc_read_rgb(&out, f1 >> 24);
        emit(&out, "; vec3 f = ");
        rc_read_rgb(&out, f1 >> 16);
        emit(&out, "; rEF = vec4(e * f, 0.0); }\n");
        emit(&out, "  { vec3 a = ");
        rc_read_rgb(&out, f0 >> 24);
        emit(&out, "; vec3 b = ");
        rc_read_rgb(&out, f0 >> 16);
        emit(&out, "; vec3 c = ");
        rc_read_rgb(&out, f0 >> 8);
        emit(&out, "; vec3 d = ");
        rc_read_rgb(&out, f0);
        emit(&out, ";\n    result.rgb = d + c * (1.0 - a) + b * a;\n    result.a = ");
        rc_read_alpha(&out, f1 >> 8);
        emit(&out, "; }\n");
    } else {
        emit(&out, "  result = rR0;\n");
    }
    /* RECOMP_NV2A_DEBUG_CHAN shows one intermediate instead of the picture:
     * 1 stage-0 texture, 2 vertex diffuse, 3 stage output, 4 final. Comparing
     * it with the CPU rasteriser's own values says which input differs. */
    switch (debug_chan_diag()) {
    case 1: emit(&out, "  return vec4(rT0.rgb, 1.0);\n}\n"); break;
    case 2: emit(&out, "  return vec4(rV0.rgb, 1.0);\n}\n"); break;
    case 3: emit(&out, "  return vec4(rR0.rgb, 1.0);\n}\n"); break;
    case 4: emit(&out, "  return vec4(result.rgb, 1.0);\n}\n"); break;
    case 5:
        /* Keep unrelated draws intact so the dot-product geometry remains
         * identifiable in a captured scene. */
        if (has_dot)
            emit(&out, "  return vec4(dot1 * 0.5 + 0.5, dot2 * 0.5 + 0.5, dot3 * 0.5 + 0.5, 1.0);\n}\n");
        else
            emit(&out, "  return clamp(result, 0.0, 1.0)%s;\n}\n",
                 no_bgra_diag() ? "" : ".bgra");
        break;
    /* Flat green from the generated combiner. Whatever is NOT green is being
     * drawn by one of the four hardcoded fast-path shaders, which have no
     * debug output -- that settles which program paints a given pixel. */
    case 6: emit(&out, "  return vec4(0.0, 1.0, 0.0, 1.0);\n}\n"); break;
    case 7: emit(&out, "  return vec4(rT3.rgb, 1.0);\n}\n"); break;
    case 9:
        /* Show the dot-dependent stage's sampled color only on programs that
         * use a dot stage, preserving scene context. */
        if (has_dot)
            emit(&out, "  return vec4(rT3.rgb, 1.0);\n}\n");
        else
            emit(&out, "  return clamp(result, 0.0, 1.0)%s;\n}\n",
                 no_bgra_diag() ? "" : ".bgra");
        break;
    default:
        emit(&out, "  return clamp(result, 0.0, 1.0)%s;\n}\n",
             no_bgra_diag() ? "" : ".bgra");
        break;
    }
    return out.text;
}

/* Compiled combiner programs, per depth/stencil variant. */
typedef struct {
    int valid, variant;
    Nv2aCombiner key;            /* factors zeroed: they are uniforms */
    uint8_t stage_mode[4];
    uint8_t border_mask;
    uint32_t clip_plane_mode;
    struct DrawProgram draw;
    GLint c0, c1, final_c0, final_c1, fog_color, tex_scale, border_color;
    float last_c0[8][4], last_c1[8][4], last_final[2][4], last_fog[4], last_scale[4][2];
    float last_border[4][4];
    int uniforms_set;
    uint64_t last_used;
} GenericProgram;
enum { GENERIC_PROGRAMS = 256 };
static GenericProgram generic_programs[GENERIC_PROGRAMS];
static uint64_t generic_clock;
static unsigned generic_compiled, generic_failed;

static void generic_key(const Nv2aCombinerProgram *cp, Nv2aCombiner *key, uint32_t *clip)
{
    *key = cp->rc;
    memset(key->factor0, 0, sizeof key->factor0);
    memset(key->factor1, 0, sizeof key->factor1);
    key->final_c0 = key->final_c1 = 0;
    /* Unused stages do not change the program. */
    uint32_t n = key->control & 0xFF;
    for (uint32_t st = n > 8 ? 8 : n; st < 8; st++) {
        key->color_icw[st] = key->alpha_icw[st] = 0;
        key->color_ocw[st] = key->alpha_ocw[st] = 0;
    }
    *clip = 0;
    int has_dot = 0;
    for (unsigned st = 0; st < 4; st++) {
        if (cp->stage_mode[st] == 5)
            *clip |= cp->clip_plane_mode & (0xFu << (st * 4));
        if (cp->stage_mode[st] == 9 || cp->stage_mode[st] == 14 ||
            cp->stage_mode[st] == 17 || cp->stage_mode[st] == 34)
            has_dot = 1;
    }
    if (!has_dot) {
        key->dot_rgbmapping = 0;
        key->other_stage_input = 0;
    }
}

static void unpack_rgba(uint32_t argb, float out[4])
{
    out[0] = (float)((argb >> 16) & 0xFF) / 255.0f;
    out[1] = (float)((argb >> 8) & 0xFF) / 255.0f;
    out[2] = (float)(argb & 0xFF) / 255.0f;
    out[3] = (float)(argb >> 24) / 255.0f;
}

static struct DrawProgram *generic_program(int variant, const Nv2aCombinerProgram *cp)
{
    Nv2aCombiner key;
    uint32_t clip;
    GenericProgram *slot = NULL, *oldest = &generic_programs[0];

    if (!variant_prefix[variant])
        return NULL;
    generic_key(cp, &key, &clip);
    for (unsigned i = 0; i < GENERIC_PROGRAMS; i++) {
        GenericProgram *g = &generic_programs[i];
        if (!g->valid) {
            if (!slot)
                slot = g;
            continue;
        }
        if (g->variant == variant && g->clip_plane_mode == clip &&
            g->border_mask == cp->border_mask &&
            !memcmp(g->stage_mode, cp->stage_mode, 4) && !memcmp(&g->key, &key, sizeof key)) {
            slot = g;
            break;
        }
        if (g->last_used < oldest->last_used)
            oldest = g;
    }
    if (!slot)
        slot = oldest;
    if (!slot->valid || slot->variant != variant || slot->clip_plane_mode != clip ||
        slot->border_mask != cp->border_mask ||
        memcmp(slot->stage_mode, cp->stage_mode, 4) || memcmp(&slot->key, &key, sizeof key)) {
        if (slot->valid) {
            if (active_program == slot->draw.id)
                active_program = 0;
            glDeleteProgram(slot->draw.id);
            slot->valid = 0;
        }
        char *function = generate_combiner(cp);
        /* The desktop GL variant prefix is 155 bytes before GENERIC. */
        char prefix[256];
        snprintf(prefix, sizeof prefix, "%s#define GENERIC\n", variant_prefix[variant]);
        GLuint id = function ? link_program_suffix(vertex_source, fragment_source, prefix,
                                                   function) : 0;
        if (!id && generic_failed++ < 4 && function)
            fprintf(stderr, "[NV2A GL] combiner program failed:\n%s\n", function);
        free(function);
        if (!id) {
            memset(slot, 0, sizeof *slot);
            slot->valid = 1;
            slot->variant = variant;
            slot->key = key;
            slot->clip_plane_mode = clip;
            slot->border_mask = cp->border_mask;
            memcpy(slot->stage_mode, cp->stage_mode, 4);
            slot->last_used = ++generic_clock;
            return NULL;
        }
        memset(slot, 0, sizeof *slot);
        if (!setup_program(&slot->draw, id)) {
            glDeleteProgram(id);
            return NULL;
        }
        slot->valid = 1;
        slot->variant = variant;
        slot->key = key;
        slot->clip_plane_mode = clip;
        slot->border_mask = cp->border_mask;
        memcpy(slot->stage_mode, cp->stage_mode, 4);
        slot->c0 = glGetUniformLocation(id, "rc_c0");
        slot->c1 = glGetUniformLocation(id, "rc_c1");
        slot->final_c0 = glGetUniformLocation(id, "rc_final_c0");
        slot->final_c1 = glGetUniformLocation(id, "rc_final_c1");
        slot->fog_color = glGetUniformLocation(id, "rc_fog_color");
        slot->tex_scale = glGetUniformLocation(id, "rc_tex_scale");
        slot->border_color = glGetUniformLocation(id, "rc_border_color");
        if (++generic_compiled <= 4 || generic_compiled % 32 == 0)
            fprintf(stderr, "[NV2A GL] combiner programs compiled=%u\n", generic_compiled);
    }
    slot->last_used = ++generic_clock;
    if (!slot->draw.id)
        return NULL;
    use_program(slot->draw.id);
    float c0[8][4], c1[8][4], fin[2][4];
    for (unsigned i = 0; i < 8; i++) {
        unpack_rgba(cp->rc.factor0[i], c0[i]);
        unpack_rgba(cp->rc.factor1[i], c1[i]);
    }
    unpack_rgba(cp->rc.final_c0, fin[0]);
    unpack_rgba(cp->rc.final_c1, fin[1]);
    if (!slot->uniforms_set || memcmp(c0, slot->last_c0, sizeof c0)) {
        glUniform4fv(slot->c0, 8, &c0[0][0]);
        memcpy(slot->last_c0, c0, sizeof c0);
    }
    if (!slot->uniforms_set || memcmp(c1, slot->last_c1, sizeof c1)) {
        glUniform4fv(slot->c1, 8, &c1[0][0]);
        memcpy(slot->last_c1, c1, sizeof c1);
    }
    if (!slot->uniforms_set || memcmp(fin, slot->last_final, sizeof fin)) {
        glUniform4fv(slot->final_c0, 1, fin[0]);
        glUniform4fv(slot->final_c1, 1, fin[1]);
        memcpy(slot->last_final, fin, sizeof fin);
    }
    if (!slot->uniforms_set || memcmp(cp->fog_color, slot->last_fog, sizeof slot->last_fog)) {
        glUniform4fv(slot->fog_color, 1, cp->fog_color);
        memcpy(slot->last_fog, cp->fog_color, sizeof slot->last_fog);
    }
    if (!slot->uniforms_set || memcmp(cp->tex_scale, slot->last_scale, sizeof slot->last_scale)) {
        glUniform2fv(slot->tex_scale, 4, &cp->tex_scale[0][0]);
        memcpy(slot->last_scale, cp->tex_scale, sizeof slot->last_scale);
    }
    if (cp->border_mask && slot->border_color >= 0 &&
        (!slot->uniforms_set || memcmp(cp->border_color, slot->last_border, sizeof slot->last_border))) {
        glUniform4fv(slot->border_color, 4, &cp->border_color[0][0]);
        memcpy(slot->last_border, cp->border_color, sizeof slot->last_border);
    }
    slot->uniforms_set = 1;
    return &slot->draw;
}

/* ── Resident depth-stencil and the resident draw ───────────────────────
 *
 * The GPU copy of a zeta buffer is authoritative: one DEPTH24_STENCIL8
 * texture per host depth buffer, at the executor's fixed buffer size, so a
 * render-target change never reallocates it. Draws use the hardware depth
 * and stencil tests for every function; the host float buffer and stencil
 * bytes are only brought up to date when the CPU rasteriser needs them.
 * Depth is stored in the executor's own units (z / (2^24 - 1)), so any
 * value the CPU holds round-trips exactly. Clears happen on the GPU too. */

static uint32_t *ds_transfer;
static size_t ds_transfer_capacity;
static GLuint ds_read_framebuffer;
static int resident_enabled = -1;
static int resident_state;            /* depth/stencil/clip state left set */
static uint64_t depth_clock;
static unsigned resident_draws, resident_declined, depth_exports, depth_seeds;

static int ensure_ds_transfer(size_t pixels)
{
    if (pixels <= ds_transfer_capacity)
        return 1;
    uint32_t *buffer = realloc(ds_transfer, pixels * sizeof *buffer);
    if (!buffer)
        return 0;
    ds_transfer = buffer;
    ds_transfer_capacity = pixels;
    return 1;
}

static void export_depth_target(DepthTarget *dt)
{
    if (!dt->has_dirty)
        return;
    Rect r = dt->dirty;
    unsigned w = r.right - r.left, h = r.top - r.bottom;
    dt->has_dirty = 0;
    if (!w || !h || !ensure_ds_transfer((size_t)w * h))
        return;
    uint64_t start = timing_now();
    if (!ds_read_framebuffer)
        glGenFramebuffers(1, &ds_read_framebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, ds_read_framebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, dt->tex, 0);
    glReadPixels(r.left, r.bottom, w, h, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, ds_transfer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    for (unsigned row = 0; row < h; row++) {
        const uint32_t *src = ds_transfer + (size_t)row * w;
        float *z = dt->zbuf + (size_t)(r.bottom + row) * ZBUF_W + r.left;
        uint8_t *s = dt->stencil ? dt->stencil + (size_t)(r.bottom + row) * ZBUF_W + r.left
                                 : NULL;
        for (unsigned col = 0; col < w; col++) {
            z[col] = (float)(src[col] >> 8);
            if (s)
                s[col] = (uint8_t)src[col];
        }
    }
    depth_exports++;
    if (start)
        depth_flush_ns += timing_now() - start;
}

/* Bring the host copy up to date and stop trusting the GPU copy: the CPU is
 * about to use (and may change) it. */
static void release_depth_target(DepthTarget *dt)
{
    export_depth_target(dt);
    dt->has_valid = 0;
}

static void release_depth_for(const float *zbuf, const uint8_t *stencil)
{
    for (unsigned i = 0; i < DEPTH_TARGETS; i++) {
        DepthTarget *dt = &depth_targets[i];
        if (dt->tex && (!zbuf || dt->zbuf == zbuf || (stencil && dt->stencil == stencil)))
            release_depth_target(dt);
    }
}

static void seed_depth_rect(DepthTarget *dt, Rect r)
{
    unsigned w = r.right - r.left, h = r.top - r.bottom;
    if (!w || !h || !ensure_ds_transfer((size_t)w * h))
        return;
    for (unsigned row = 0; row < h; row++) {
        uint32_t *dst = ds_transfer + (size_t)row * w;
        const float *z = dt->zbuf + (size_t)(r.bottom + row) * ZBUF_W + r.left;
        const uint8_t *s = dt->stencil ? dt->stencil + (size_t)(r.bottom + row) * ZBUF_W + r.left
                                       : NULL;
        for (unsigned col = 0; col < w; col++) {
            float v = z[col];
            uint32_t d = !(v > 0.0f) ? 0u : (v >= 16777215.0f ? 0xFFFFFFu : (uint32_t)(v + 0.5f));
            dst[col] = (d << 8) | (s ? s[col] : 0u);
        }
    }
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, dt->tex);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom, w, h, GL_DEPTH_STENCIL,
                    GL_UNSIGNED_INT_24_8, ds_transfer);
    glActiveTexture(GL_TEXTURE0);
    depth_seeds++;
}

/* Make `need` resident: upload what the GPU does not hold yet. */
static void cover_depth(DepthTarget *dt, Rect need)
{
    Rect uploads[4];
    unsigned count = missing_rectangles(need, dt->has_valid ? &dt->valid : NULL, uploads);
    for (unsigned i = 0; i < count; i++)
        seed_depth_rect(dt, uploads[i]);
    if (dt->has_valid)
        rect_union(&dt->valid, need);
    else
        dt->valid = need;
    dt->has_valid = 1;
}

static DepthTarget *use_depth_target(float *zbuf, uint8_t *stencil)
{
    DepthTarget *dt = NULL;
    for (unsigned i = 0; i < DEPTH_TARGETS && !dt; i++)
        if (depth_targets[i].tex && depth_targets[i].zbuf == zbuf)
            dt = &depth_targets[i];
    if (!dt) {
        for (unsigned i = 0; i < DEPTH_TARGETS && !dt; i++)
            if (!depth_targets[i].tex)
                dt = &depth_targets[i];
        if (!dt) {
            dt = &depth_targets[0];
            for (unsigned i = 1; i < DEPTH_TARGETS; i++)
                if (depth_targets[i].last_used < dt->last_used)
                    dt = &depth_targets[i];
            release_depth_target(dt);
        }
        if (!dt->tex) {
            unsigned zw = ZBUF_W, zh = ZBUF_H;
#ifdef __APPLE__
            if (diag_match_zsize()) {
                zw = 640;
                zh = 480;
            }
#endif
            glGenTextures(1, &dt->tex);
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, dt->tex);
            glGetError();
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH24_STENCIL8, (GLsizei)zw, (GLsizei)zh);
            /* glTexStorage2D is 4.2. Apple's 4.1 exposes it as an extension;
             * if that entry is missing, allocate the same image the old way. */
            if (glGetError() != GL_NO_ERROR)
                glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, (GLsizei)zw, (GLsizei)zh,
                             0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glActiveTexture(GL_TEXTURE0);
        }
        if (bound_depth == dt)
            bound_depth = NULL;
        dt->zbuf = zbuf;
        dt->stencil = stencil;
        dt->has_valid = dt->has_dirty = 0;
    }
    if (stencil && dt->stencil != stencil) {
        /* The stencil bytes arrived after the depth: reload both. */
        export_depth_target(dt);
        dt->stencil = stencil;
        dt->has_valid = 0;
    }
    dt->last_used = ++depth_clock;
    if (bound_depth != dt) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
                               dt->tex, 0);
        bound_depth = dt;
    }
    return dt;
}

/* Direct scissor for clears; forgets set_scissor's cached box. */
static void scissor_raw(Rect r)
{
    glEnable(GL_SCISSOR_TEST);
    glScissor((GLint)r.left, (GLint)r.bottom, (GLsizei)(r.right - r.left),
              (GLsizei)(r.top - r.bottom));
    memset(scissor_box, 0xFF, sizeof scissor_box);
    scissor_on = 1;
}

static void scissor_off(void)
{
    glDisable(GL_SCISSOR_TEST);
    scissor_on = 0;
}

static void dirty_depth(DepthTarget *dt, Rect r)
{
    if (dt->has_dirty)
        rect_union(&dt->dirty, r);
    else
        dt->dirty = r;
    dt->has_dirty = 1;
}

/* Depth, stencil and clip state for resident draws. The other path assumes
 * these off, so it calls leave_resident_state first. */
static void enter_resident_state(void)
{
    if (!resident_state) {
        set_clip_zero_to_one();
        resident_state = 1;
    }
}

static int ds_state_valid;
static int ds_depth_en, ds_depth_mask, ds_stencil_en;
static GLenum ds_depth_func, ds_sfunc, ds_sfail, ds_szfail, ds_szpass;
static GLint ds_sref;
static GLuint ds_smask, ds_swmask;

static void apply_resident_ds_state(int depth_on, int stencil_on, const Nv2aRenderState *state)
{
    if (depth_on || stencil_on) {
        GLenum dfunc = state->depth_test_enable ? state->depth_func : GL_ALWAYS;
        static int diag_depth_always = -1;
        static int diag_equal_lequal = -1;
        if (diag_depth_always < 0)
            diag_depth_always = getenv("RECOMP_NV2A_DIAG_DEPTH_ALWAYS") != NULL;
        if (diag_equal_lequal < 0)
            diag_equal_lequal = getenv("RECOMP_NV2A_DIAG_EQUAL_LEQUAL") != NULL;
        if (diag_depth_always)
            dfunc = GL_ALWAYS;
        else if (diag_equal_lequal && dfunc == GL_EQUAL)
            dfunc = GL_LEQUAL;
        int dmask = state->depth_write ? 1 : 0;
        if (!ds_state_valid || !ds_depth_en) {
            glEnable(GL_DEPTH_TEST);
            ds_depth_en = 1;
        }
        if (!ds_state_valid || ds_depth_func != dfunc) {
            glDepthFunc(dfunc);
            ds_depth_func = dfunc;
        }
        if (!ds_state_valid || ds_depth_mask != dmask) {
            glDepthMask(dmask ? GL_TRUE : GL_FALSE);
            ds_depth_mask = dmask;
        }
        if (stencil_on) {
            GLenum sf = state->stencil_func;
            GLint sref = (GLint)(state->stencil_ref & 255);
            GLuint smask = state->stencil_func_mask & 255;
            GLuint swmask = state->stencil_write_mask & 255;
            if (!ds_state_valid || !ds_stencil_en) {
                glEnable(GL_STENCIL_TEST);
                ds_stencil_en = 1;
            }
            if (!ds_state_valid || ds_sfunc != sf || ds_sref != sref || ds_smask != smask) {
                glStencilFunc(sf, sref, smask);
                ds_sfunc = sf; ds_sref = sref; ds_smask = smask;
            }
            if (!ds_state_valid || ds_sfail != state->stencil_fail ||
                ds_szfail != state->stencil_zfail || ds_szpass != state->stencil_zpass) {
                glStencilOp(state->stencil_fail, state->stencil_zfail, state->stencil_zpass);
                ds_sfail = state->stencil_fail;
                ds_szfail = state->stencil_zfail;
                ds_szpass = state->stencil_zpass;
            }
            if (!ds_state_valid || ds_swmask != swmask) {
                glStencilMask(swmask);
                ds_swmask = swmask;
            }
        } else if (!ds_state_valid || ds_stencil_en) {
            glDisable(GL_STENCIL_TEST);
            ds_stencil_en = 0;
        }
    } else {
        if (!ds_state_valid || ds_depth_en) {
            glDisable(GL_DEPTH_TEST);
            ds_depth_en = 0;
        }
        if (!ds_state_valid || ds_stencil_en) {
            glDisable(GL_STENCIL_TEST);
            ds_stencil_en = 0;
        }
    }
    ds_state_valid = 1;
}

static int cull_state_valid, cull_enabled;
static GLenum cull_mode, cull_front;

static void apply_resident_cull_state(const Nv2aRenderState *state)
{
    static int no_cull = -1;
    if (no_cull < 0)
        no_cull = getenv("RECOMP_NV2A_NO_CULL") != NULL;
    int want_cull = !no_cull && state->cull_enable != 0 &&
                    (state->cull_face == GL_FRONT || state->cull_face == GL_BACK ||
                     state->cull_face == GL_FRONT_AND_BACK) &&
                    (state->front_face == GL_CW || state->front_face == GL_CCW);
    if (want_cull) {
        /* Surface Y is mapped [0..h] -> [-1..+1] (top-down guest into GL
         * bottom-up NDC), inverting triangle winding in GL window coords. */
        GLenum gl_front = (state->front_face == GL_CW) ? GL_CCW : GL_CW;
        if (!cull_state_valid || !cull_enabled) {
            glEnable(GL_CULL_FACE);
            cull_enabled = 1;
        }
        if (!cull_state_valid || cull_mode != state->cull_face) {
            glCullFace(state->cull_face);
            cull_mode = state->cull_face;
        }
        if (!cull_state_valid || cull_front != gl_front) {
            glFrontFace(gl_front);
            cull_front = gl_front;
        }
    } else if (!cull_state_valid || cull_enabled) {
        glDisable(GL_CULL_FACE);
        cull_enabled = 0;
    }
    cull_state_valid = 1;
}

static void leave_resident_state(void)
{
    if (!resident_state)
        return;
#ifdef __APPLE__
    vis_query_pause();
    if (cur_clip_dist_on) {
        glDisable(GL_CLIP_DISTANCE0);
        glDisable(GL_CLIP_DISTANCE1);
        cur_clip_dist_on = 0;
    }
    if (cur_vao_is_vsh) {
        glBindVertexArray(vertex_array);
        glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
        cur_vao_is_vsh = 0;
    }
#endif
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    ds_state_valid = 0;
    cull_state_valid = 0;
    cull_enabled = 0;
    set_clip_neg_one_to_one();
    if (bound_depth) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        bound_depth = NULL;
    }
    resident_state = 0;
}

static int resident_on(void)
{
    if (resident_enabled < 0) {
        const char *e = getenv("RECOMP_NV2A_RESIDENT");
#ifdef __APPLE__
        /* No clip control, no packed depth readback, no early-test program.
         * Hardware depth and stencil on program 3 are the whole path. */
        resident_enabled = !(e && e[0] == '0') && defer_color &&
                           depth_clamp && programs[3].id;
        if (!resident_enabled)
            fprintf(stderr, "[NV2A GL] resident depth-stencil off: "
                            "disabled=%d fixed_depth=%d defer_color=%d "
                            "depth_clamp=%d program3=%u (gl error 0x%04X)\n",
                    e && e[0] == '0',
                    getenv("RECOMP_NV2A_FIXED_DEPTH") != NULL, defer_color,
                    depth_clamp, (unsigned)programs[3].id,
                    (unsigned)glGetError());
#else
        {
            int fixed_depth = getenv("RECOMP_NV2A_FIXED_DEPTH") != NULL;
            int clip_ok = clip_control_available();
            int read_depth = s_desktop_gl ||
                             epoxy_has_gl_extension("GL_NV_read_depth_stencil");

            resident_enabled = !(e && e[0] == '0') && defer_color && clip_ok &&
                               read_depth && depth_clamp &&
                               programs[3].id && programs[4].id;
            if (!resident_enabled)
                fprintf(stderr, "[NV2A GL] resident depth-stencil off: "
                                "disabled=%d fixed_depth=%d defer_color=%d "
                                "clip_control=%d read_depth_stencil=%d "
                                "depth_clamp=%d program3=%u program4=%u "
                                "(gl error 0x%04X)\n",
                        e && e[0] == '0', fixed_depth, defer_color, clip_ok,
                        read_depth, depth_clamp, (unsigned)programs[3].id,
                        (unsigned)programs[4].id, (unsigned)glGetError());
        }
#endif
        fprintf(stderr, "[NV2A GL] resident depth-stencil %s\n",
                resident_enabled ? "on" : "off");
    }
    return resident_enabled;
}

/* Old-path state that refers to the same host buffers must be published
 * before the resident path takes them over. */
static void take_over_from_old_path(const float *zbuf, const uint8_t *stencil)
{
    if (pending_depth.surface && pending_depth.surface == zbuf)
        sync_depth(NV2A_FLUSH_DEPTH_BREAK);
    if (pending_stencil.surface && (pending_stencil.surface == stencil ||
                                    pending_stencil_packed))
        sync_stencil(NV2A_FLUSH_STENCIL_BREAK);
    fixed_depth_cache.surface = NULL;
}

unsigned nv2a_gl_clear(const Nv2aSurface *surface, unsigned flags, uint32_t argb,
                       float depth, unsigned stencil, unsigned left, unsigned bottom,
                       unsigned right, unsigned top, float *zbuf, uint8_t *stencil_buf)
{
    unsigned handled = 0;
    if (!initialized) {
        initialized = initialize() ? 1 : -1;
        if (initialized < 0)
            fprintf(stderr, "[NV2A GL] EGL setup failed, using CPU rasterizer\n");
    }
    if (initialized < 0 || !resident_on())
        return 0;
    if (right > surface->width) right = surface->width;
    if (top > surface->height) top = surface->height;
    if (left >= right || bottom >= top)
        return 0;
    Rect r = {left, bottom, right, top};
    if ((flags & 0xF0u) && surface->bytes_per_pixel == 4 && surface->pitch % 4 == 0 &&
        surface->pitch / 4 <= 4096 && surface->height <= 1024) {
        ColorTarget *target = use_target(surface);
        Rect uploads[4];
        unsigned count = missing_rectangles(r, target->has_valid ? &target->valid : NULL,
                                            uploads);
        const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                               surface->color_va);
        glBindTexture(GL_TEXTURE_2D, target->tex);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, surface->pitch / 4);
        for (unsigned i = 0; i < count; i++) {
            Rect u = uploads[i];
            /* What the clear overwrites need not come from RAM. */
            if (u.left >= r.left && u.right <= r.right && u.bottom >= r.bottom && u.top <= r.top)
                continue;
            glTexSubImage2D(GL_TEXTURE_2D, 0, u.left, u.bottom, u.right - u.left,
                            u.top - u.bottom, GL_RGBA, GL_UNSIGNED_BYTE,
                            base + (size_t)u.bottom * surface->pitch + (size_t)u.left * 4);
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        if (target->has_valid)
            rect_union(&target->valid, r);
        else
            target->valid = r;
        target->has_valid = 1;
        /* The renderer keeps guest byte order: GL red holds blue. */
        glColorMask((flags & 0x40u) != 0, (flags & 0x20u) != 0, (flags & 0x10u) != 0,
                    (flags & 0x80u) != 0);
        active_color_mask = 0xFFFFFFFFu;
        glClearColor((float)(argb & 0xFF) / 255.0f, (float)((argb >> 8) & 0xFF) / 255.0f,
                     (float)((argb >> 16) & 0xFF) / 255.0f, (float)(argb >> 24) / 255.0f);
        scissor_raw(r);
        glClear(GL_COLOR_BUFFER_BIT);
        scissor_off();
        mark_target_dirty(target, r);
        target->needs_barrier = 1;
        target->serial++;
        handled |= flags & 0xF0u;
    }
    if ((flags & 3u) && zbuf && right <= ZBUF_W && top <= ZBUF_H) {
        take_over_from_old_path(zbuf, stencil_buf);
        DepthTarget *dt = use_depth_target(zbuf, stencil_buf);
        Rect need = r;
        /* A clear of only one of depth and stencil keeps the other. */
        if ((flags & 3u) != 3u)
            cover_depth(dt, need);
        else {
            Rect uploads[4];
            unsigned count = missing_rectangles(need, dt->has_valid ? &dt->valid : NULL,
                                                uploads);
            for (unsigned i = 0; i < count; i++) {
                Rect u = uploads[i];
                if (!(u.left >= r.left && u.right <= r.right &&
                      u.bottom >= r.bottom && u.top <= r.top))
                    seed_depth_rect(dt, u);
            }
            if (dt->has_valid)
                rect_union(&dt->valid, need);
            else
                dt->valid = need;
            dt->has_valid = 1;
        }
        GLbitfield bits = 0;
        if (flags & 1u) {
            float d = depth > 16777215.0f ? 1.0f : (depth > 0.0f ? depth / 16777215.0f : 0.0f);
            glDepthMask(GL_TRUE);
            clear_depth_unit(d);
            bits |= GL_DEPTH_BUFFER_BIT;
        }
        if (flags & 2u) {
            glStencilMask(0xFF);
            glClearStencil((GLint)stencil);
            bits |= GL_STENCIL_BUFFER_BIT;
        }
        scissor_raw(r);
        glClear(bits);
        scissor_off();
#ifdef __APPLE__
        if (want_finish_sync())
            glFinish();
#endif
        ds_state_valid = 0;
        dirty_depth(dt, r);
        handled |= flags & 3u;
    }
    return handled;
}

/* The resident draw. Returns 1 drawn, 0 declined (the caller falls back). */
static int draw_resident(const Nv2aSurface *surface, const Nv2aAccelVertex *vertices,
                         uint32_t count, const Nv2aAccelTexture *textures,
                         unsigned texture_count, const Nv2aRenderState *state,
                         float *depth, uint32_t depth_stride, uint32_t *passed_pixels,
                         unsigned x, unsigned y, unsigned draw_width, unsigned draw_height)
{
    const Nv2aCombinerProgram *combiner = state->combiner;
    unsigned width = surface->width, height = surface->height;
    int count_pixels = passed_pixels != NULL;
    int write_color = state->color_mask != 0;
    int stencil_on = diag_no_stencil() ? 0 : (state->stencil_enable != 0);
    int depth_on = state->depth_test_enable || state->depth_write;
    int clip_stage = 0;

    if (combiner)
        for (unsigned st = 0; st < 4; st++)
            clip_stage |= combiner->stage_mode[st] == 5;
#ifdef __APPLE__
    /* No early fragment tests, so a shader discard is counted by the
     * occlusion query. Alpha test and combiner clip kills stay on the GPU. */
    if (count_pixels && !visibility_buffer)
        return 0;
#else
    if (count_pixels && (!visibility_buffer || state->alpha_test_enable || clip_stage))
        return 0;
#endif
    if ((depth_on || stencil_on) && (!depth || depth_stride != ZBUF_W ||
                                     width > ZBUF_W || height > ZBUF_H))
        return 0;
    if (stencil_on && (!stencil_op_supported(state->stencil_fail) ||
                       !stencil_op_supported(state->stencil_zfail) ||
                       !stencil_op_supported(state->stencil_zpass) ||
                       state->stencil_func < 0x200 || state->stencil_func > 0x207))
        return 0;
    if (state->depth_test_enable && (state->depth_func < 0x200 || state->depth_func > 0x207))
        return 0;
    if (surface->height > 1024 || surface->pitch / 4 > 4096)
        return 0;
    uint8_t *stencil = state->zeta_stencil ? state->zeta_stencil : state->stencil_pixels;

#ifdef __APPLE__
    if (cur_clip_dist_on) {
        glDisable(GL_CLIP_DISTANCE0);
        glDisable(GL_CLIP_DISTANCE1);
        cur_clip_dist_on = 0;
    }
    if (cur_vao_is_vsh) {
        glBindVertexArray(vertex_array);
        glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
        cur_vao_is_vsh = 0;
    }
    need_tex_barrier = 0;
    barrier_targets_mask = 0;
#endif
    used_self_rt = 0;
    draw_phase_mark = timing_now();
    for (unsigned stage = 0; stage < texture_count; stage++) {
        if (combiner && (combiner->stage_mode[stage] < 1 || combiner->stage_mode[stage] > 3) &&
            combiner->stage_mode[stage] != 9 && combiner->stage_mode[stage] != 14 &&
            combiner->stage_mode[stage] != 33 && combiner->stage_mode[stage] != 34)
            continue;
        if (!upload_source_texture(&textures[stage], stage, surface, write_color))
            return decline_batch(REJECT_TEXTURE);
    }
    phase_lap(PHASE_UPLOAD);
    int variant = (count_pixels && programs[4].id) ? 4 : 3;
    struct DrawProgram *program = combiner ? generic_program(variant, combiner)
                                           : &programs[variant];
    if (!program || !program->id)
        return decline_batch(REJECT_PROGRAM);

    Rect draw = {x, y, x + draw_width, y + draw_height};
    ColorTarget *target = use_target(surface);
    if (write_color) {
        Rect uploads[4];
        unsigned n = missing_rectangles(draw, target->has_valid ? &target->valid : NULL,
                                        uploads);
        const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                               surface->color_va);
        if (n) {
            glBindTexture(GL_TEXTURE_2D, target->tex);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, surface->pitch / 4);
            for (unsigned i = 0; i < n; i++) {
                Rect u = uploads[i];
                glTexSubImage2D(GL_TEXTURE_2D, 0, u.left, u.bottom, u.right - u.left,
                                u.top - u.bottom, GL_RGBA, GL_UNSIGNED_BYTE,
                                base + (size_t)u.bottom * surface->pitch + (size_t)u.left * 4);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        }
        if (target->has_valid)
            rect_union(&target->valid, draw);
        else
            target->valid = draw;
        target->has_valid = 1;
    }
    phase_lap(PHASE_COLOR_UPLOAD);
    enter_resident_state();
    DepthTarget *dt = NULL;
    if (depth_on || stencil_on) {
        take_over_from_old_path(depth, stencil);
        dt = use_depth_target(depth, stencil);
        cover_depth(dt, draw);
    }
    apply_resident_ds_state(depth_on, stencil_on, state);
    apply_resident_cull_state(state);
    phase_lap(PHASE_IMPORT);

    const GLint values[DRAW_UNIFORMS] = {
        [DRAW_TEXTURES] = texture_count, [DRAW_DEPTH_FUNC] = 0,
        [DRAW_DEPTH_WRITE] = 0, [DRAW_COUNT] = count_pixels,
        [DRAW_ALPHA_FUNC] = state->alpha_test_enable && state->alpha_func <= 0x207
                            ? (GLint)state->alpha_func : 0,
        [DRAW_ALPHA_REF] = state->alpha_ref & 255,
        [DRAW_STENCIL_FUNC] = 0, [DRAW_STENCIL_REF] = 0, [DRAW_STENCIL_MASK] = 0,
        [DRAW_STENCIL_WRITE_MASK] = 0, [DRAW_STENCIL_FAIL] = 0,
        [DRAW_STENCIL_ZFAIL] = 0, [DRAW_STENCIL_ZPASS] = 0, [DRAW_STENCIL_RESIDENT] = 0,
    };
    unsigned vp_w = target->tex_w, vp_h = target->tex_h;
    use_program(program->id);
    if (program->width != vp_w || program->height != vp_h) {
        glUniform2f(program->surface_size, (float)vp_w, (float)vp_h);
        glUniform1f(program->ui_x, 1.0f);
        program->width = vp_w;
        program->height = vp_h;
    }
    for (unsigned i = 0; i < DRAW_UNIFORMS; i++)
        if (program->locations[i] >= 0 && program->values[i] != values[i]) {
            glUniform1i(program->locations[i], values[i]);
            program->values[i] = values[i];
        }
    set_color_mask(state->color_mask);
    set_blend(write_color && state->blend_enable, state->blend_src, state->blend_dst);
    unsigned visibility_slot = 0;
#ifdef __APPLE__
    if (count_pixels)
        vis_query_begin();
    else
        vis_query_pause();
    if (need_tex_barrier) {
        glTextureBarrierNV();
        for (unsigned k = 0; k < COLOR_TARGETS; k++)
            if (barrier_targets_mask & (1u << k))
                color_targets[k].needs_barrier = 0;
        target->needs_barrier = 0;
        barrier_targets_mask = 0;
        need_tex_barrier = 0;
    }
#else
    if (count_pixels) {
        if (visibility_used == VISIBILITY_SLOTS)
            collect_visibility();
        static const uint32_t empty[VISIBILITY_SLOTS];
        if (!visibility_used) {
            glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, visibility_buffer);
            glBufferData(GL_ATOMIC_COUNTER_BUFFER, sizeof empty, empty, GL_STREAM_READ);
        }
        visibility_slot = visibility_used++;
        visibility_valid[visibility_slot] = 0;
        glBindBufferRange(GL_ATOMIC_COUNTER_BUFFER, 0, visibility_buffer,
                          (GLintptr)(visibility_slot * sizeof(uint32_t)), sizeof(uint32_t));
    }
#endif
    set_scissor_clip(state->clip_x, state->clip_y, width, height, vp_w, vp_h);
    {
        /* Append to a streaming buffer; orphan it when full. */
        enum { RING_BYTES = 64 << 20 };
        static size_t ring_used = RING_BYTES;
        if (!vertex_ring_valid) {
            ring_used = RING_BYTES;
            vertex_ring_valid = 1;
        }
        size_t stride = sizeof *vertices, bytes = (size_t)count * stride;
        size_t at = (ring_used + stride - 1) / stride * stride;
        if (bytes > RING_BYTES) {
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, vertices, GL_STREAM_DRAW);
            ring_used = RING_BYTES;
            glDrawArrays(GL_TRIANGLES, 0, count);
        } else {
            if (at + bytes > RING_BYTES) {
                glBufferData(GL_ARRAY_BUFFER, RING_BYTES, NULL, GL_STREAM_DRAW);
                at = 0;
            }
            void *map = glMapBufferRange(GL_ARRAY_BUFFER, (GLintptr)at, (GLsizeiptr)bytes,
                                         GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT |
                                         GL_MAP_INVALIDATE_RANGE_BIT);
            if (map) {
                memcpy(map, vertices, bytes);
                glUnmapBuffer(GL_ARRAY_BUFFER);
                ring_used = at + bytes;
                glDrawArrays(GL_TRIANGLES, (GLint)(at / stride), count);
            } else {
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, vertices, GL_STREAM_DRAW);
                ring_used = RING_BYTES;
                glDrawArrays(GL_TRIANGLES, 0, count);
            }
        }
    }
    phase_lap(PHASE_RASTER);
    if (count_pixels) {
#ifndef __APPLE__
        visibility_valid[visibility_slot] = 1;
#else
        (void)visibility_slot;
#endif
        if (++visibility_submitted % 1024 == 0 && gl_stats_verbose())
            fprintf(stderr, "[NV2A GL] visibility batches=%u maps=%u\n",
                    visibility_submitted, visibility_collections);
        *passed_pixels = 0;
    }
    if (write_color) {
        mark_target_dirty(target, draw);
        target->serial++;
        pending_color.draws++;
    }
    if (dt && (state->depth_write || (stencil_on && (state->stencil_write_mask & 255))))
        dirty_depth(dt, draw);
    phase_lap(PHASE_COPY);
    if (++resident_draws % 8192 == 0 && gl_stats_verbose())
        fprintf(stderr, "[NV2A GL] resident draws=%u declined=%u depth exports=%u seeds=%u\n",
                resident_draws, resident_declined, depth_exports, depth_seeds);
    if (timing_enabled && resident_draws % 8192 == 0) {
        fprintf(stderr, "[NV2A GL] rejects");
        for (unsigned r = 0; r < REJECT_COUNT; r++)
            if (reject_reasons[r])
                fprintf(stderr, " %s=%u", reject_names[r], reject_reasons[r]);
        fputc('\n', stderr);
    }
    if (timing_enabled && ++draw_phase_draws % 256 == 0) {
        fprintf(stderr, "[NV2A GL] resident draw us");
        for (unsigned p = 0; p < PHASE_COUNT; p++)
            fprintf(stderr, " %s=%.1f", phase_names[p],
                    draw_phase_ns[p] / 1000.0 / 256.0);
        fprintf(stderr, " sync depth=%.1f color=%.1f visibility=%.1f\n",
                depth_flush_ns / 1000.0 / 256.0, color_flush_ns / 1000.0 / 256.0,
                visibility_map_ns / 1000.0 / 256.0);
        memset(draw_phase_ns, 0, sizeof draw_phase_ns);
        memset(draw_phase_hits, 0, sizeof draw_phase_hits);
        depth_flush_ns = color_flush_ns = visibility_map_ns = 0;
        draw_phase_draws = 0;
    }
    return 1;
}

int nv2a_gl_draw_flat(const Nv2aSurface *surface, const Nv2aAccelVertex *vertices,
                     uint32_t count, const Nv2aAccelTexture *textures, unsigned texture_count,
                     const Nv2aRenderState *state,
                     float *depth, uint32_t depth_stride, uint32_t *passed_pixels)
{
    unsigned width = surface->width, height = surface->height;
    unsigned x, y, draw_width, draw_height;
    float left = width, bottom = height, right = 0, top = 0;
    int count_pixels = passed_pixels != NULL;
    int write_depth = state->depth_write && depth;
    int stencil_test = state->stencil_enable && state->stencil_pixels;
    int write_stencil = stencil_test && state->stencil_writes;
    int program_index = count_pixels || write_depth || write_stencil;
    GLenum depth_compare = state->depth_test_enable ? state->depth_func : GL_ALWAYS;
    /* Depth-writing stencil can share the fixed-function attachment once it is
     * DEPTH24_STENCIL8. Alpha test stays off that path: early tests would
     * update depth before the shader discards the fragment. Stencil writes
     * that do not write depth use the same attachment. The image path splits
     * those into one memory barrier per overlapping triangle, which held the
     * profile wall near 10 fps. */
    int stencil_ops_ok = stencil_test && !state->alpha_test_enable &&
                         state->stencil_func >= 0x200 && state->stencil_func <= 0x207 &&
                         stencil_op_supported(state->stencil_fail) &&
                         stencil_op_supported(state->stencil_zfail) &&
                         stencil_op_supported(state->stencil_zpass);
    int stencil_hw_ok = write_depth && stencil_ops_ok;
    int compare_fixed = depth_compare == GL_LEQUAL || depth_compare == GL_EQUAL ||
                        (write_depth && depth_compare == GL_ALWAYS) ||
                        (!write_depth && stencil_ops_ok &&
                         depth_compare >= GL_NEVER && depth_compare <= GL_ALWAYS);
    int can_fixed_depth = depth && compare_fixed &&
                          (stencil_ops_ok || !write_stencil) &&
                          (!write_depth || stencil_hw_ok ||
                           (!state->alpha_test_enable && !stencil_test));
    int write_color = state->color_mask != 0;
    int depth_func = state->depth_test_enable && depth && state->depth_func <= 0x206
                   ? (int)state->depth_func : 0;
    uint32_t samples = 0;
    uint8_t *guest;
    size_t row_size, bytes;
    static int logged;
    static unsigned fixed_batches, reused_depth_batches;
    static unsigned resident_tests;
    static uint64_t uploaded_color_pixels, full_color_pixels;
    static uint64_t uploaded_depth_pixels, full_depth_pixels;
    unsigned visibility_slot = 0;

    const Nv2aCombinerProgram *combiner = state->combiner;
    if (!vertices || !count || count % 3 || count > INT_MAX || texture_count > 4 ||
        (texture_count && !textures) ||
        (!combiner && texture_count == 4 && !textures[2].texture.face_stride) ||
        state->clip_x >= width || state->clip_y >= height ||
        !width || !height || width > 4096 || height > 4096 ||
        surface->pitch % 4 || surface->pitch < width * 4 || height > 1024 ||
        surface->pitch / 4 > 4096 ||
        surface->bytes_per_pixel != 4 ||
        ((depth_func || write_depth) && depth_stride < width) ||
        (stencil_test && state->stencil_stride < width) ||
        (write_color && state->blend_enable &&
         ((state->blend_eq != 0 && state->blend_eq != GL_FUNC_ADD) ||
          !supported_blend_factor(state->blend_src) ||
          !supported_blend_factor(state->blend_dst))))
        return decline_batch(REJECT_VALIDATION);
    for (uint32_t i = 0; i < count; i++) {
        const Nv2aVertex *v = &vertices[i].base;
        /* With depth clamping, z past the far plane (shadow volumes extruded
         * to infinity) compares as the far plane instead of being clipped. */
        can_fixed_depth &= depth_clamp ? isfinite(v->z) && v->z >= 0.0f
                                       : v->z > 0.0f && v->z < 16777216.0f;
        if (combiner) {
            const Nv2aAccelVertex *a = &vertices[i];
            int bad = !isfinite(v->x) || !isfinite(v->y) ||
                      ((depth_func || write_depth) && !isfinite(v->z)) ||
                      !isfinite(a->inv_w) || a->inv_w <= 0.0f || !isfinite(a->fog);
            for (unsigned k = 0; k < 4 && !bad; k++)
                bad = !isfinite(a->color[k]) || !isfinite(a->d1[k]);
            for (unsigned st = 0; st < 4 && !bad; st++)
                if (combiner->stage_mode[st] >= 1 && combiner->stage_mode[st] <= 5)
                    for (unsigned k = 0; k < 4; k++)
                        bad |= !isfinite(a->stq[st][k]);
            if (bad)
                return decline_batch(REJECT_NAN);
        } else
        if (!isfinite(v->x) || !isfinite(v->y) ||
            ((depth_func || write_depth) && !isfinite(v->z)) ||
            (texture_count && (!isfinite(v->u) || !isfinite(v->v) || !isfinite(v->rhw) ||
                               !isfinite(vertices[i].inv_w) || vertices[i].inv_w <= 0.0f)) ||
            (texture_count >= 2 && (!isfinite(vertices[i].uvq1[0]) ||
                                    !isfinite(vertices[i].uvq1[1]) ||
                                    !isfinite(vertices[i].uvq1[2]))) ||
            (texture_count >= 3 && (!isfinite(vertices[i].uvq2[0]) ||
                                    !isfinite(vertices[i].uvq2[1]) ||
                                    !isfinite(vertices[i].uvq2[2]))) ||
            (texture_count == 4 && (!isfinite(vertices[i].uvq3[0]) ||
                                    !isfinite(vertices[i].uvq3[1]) ||
                                    !isfinite(vertices[i].uvq3[2]))))
            return decline_batch(REJECT_NAN);
        left = fminf(left, v->x);
        bottom = fminf(bottom, v->y);
        right = fmaxf(right, v->x);
        top = fmaxf(top, v->y);
    }
    x = (unsigned)floorf(fmaxf(left, (float)state->clip_x));
    y = (unsigned)floorf(fmaxf(bottom, (float)state->clip_y));
    if ((float)x >= fminf(right, width) || (float)y >= fminf(top, height)) {
        if (passed_pixels)
            *passed_pixels = 0;
        return 1;
    }
    draw_width = (unsigned)ceilf(fminf(right, width)) - x;
    draw_height = (unsigned)ceilf(fminf(top, height)) - y;
    if (!draw_width || !draw_height) {
        if (passed_pixels)
            *passed_pixels = 0;
        return 1;
    }
    if (!initialized) {
        initialized = initialize() ? 1 : -1;
        if (initialized < 0)
            fprintf(stderr, "[NV2A GL] EGL setup failed, using CPU rasterizer\n");
    }
    if (initialized < 0)
        return decline_batch(REJECT_NO_CONTEXT);
    renderer_draws++;
    if (resident_on()) {
        if (draw_resident(surface, vertices, count, textures, texture_count, state,
                          depth, depth_stride, passed_pixels, x, y, draw_width, draw_height))
            return 1;
        if (resident_declined++ < 16)
            fprintf(stderr, "[NV2A GL] resident declined: count=%d alpha=%d stencil=%d "
                            "sfunc=%03x ops=%04x/%04x/%04x dfunc=%03x depth=%p\n",
                    passed_pixels != NULL, state->alpha_test_enable, state->stencil_enable,
                    state->stencil_func, state->stencil_fail, state->stencil_zfail,
                    state->stencil_zpass, state->depth_func, (void *)depth);
    }
    leave_resident_state();
#ifdef __APPLE__
    /* Image load/store and atomic counters are not in this Mac's GL 4.1.
     * Depth, stencil and occlusion stay on the CPU when residency declines.
     * visibility_buffer is a sentinel here, not a buffer name. */
    if (program_index || stencil_test)
        return 0;
#else
    if (program_index && !counter_buffer)
        return decline_batch(REJECT_NO_COUNTER);
#endif
    if (depth_func || write_depth || stencil_test)
        release_depth_for(depth, state->stencil_pixels);
    can_fixed_depth &= fixed_depth_texture != 0;
    int fixed_depth = can_fixed_depth && write_depth && depth_compare != GL_EQUAL;
    int stencil_hw = stencil_hw_ok && fixed_depth && !packed_stencil_failed;
    /* Tests that do not write still have to stay on this attachment. Sending
     * them back through the shader reads the whole stencil buffer back first,
     * and that readback put the name-entry wall at about 11 fps. */
    int stencil_only_hw = !stencil_hw && stencil_test && !write_depth &&
                          stencil_ops_ok && can_fixed_depth && !packed_stencil_failed;
    if (stencil_only_hw)
        stencil_hw = 1;
    /* Depth-writing stencil used to rasterize on the CPU. Decline rather than
     * taking the ordered image path, which stalls on a barrier per pass.
     * Unsupported stencil ops and out-of-range depth take that CPU path too. */
    if (write_depth && stencil_test && !state->alpha_test_enable && !stencil_hw)
        return decline_batch(REJECT_ORDERED_STENCIL);
    if (stencil_hw && !fixed_depth_packed) {
        static int logged_packed;
        if (pending_depth.surface)
            sync_depth(NV2A_FLUSH_DEPTH_BREAK);
        if (pending_stencil.surface)
            sync_stencil(NV2A_FLUSH_STENCIL_BREAK);
        fixed_depth_packed = 1;
        fixed_depth_width = fixed_depth_height = 0;
        if (!logged_packed) {
            fprintf(stderr, "[NV2A GL] packed depth-stencil for %s\n",
                    write_depth ? "depth-writing stencil" : "stencil write");
            logged_packed = 1;
        }
    }
    int test_resident = can_fixed_depth && !write_depth && pending_depth.surface == depth &&
                        pending_depth.stride == depth_stride &&
                        pending_depth.width == width && pending_depth.height == height;
    int defer_depth = defer_color && fixed_depth && (!count_pixels || visibility_buffer);
    int defer_stencil = defer_color && write_stencil && (!write_depth || stencil_hw) &&
                        (!count_pixels || visibility_buffer);
    int defer_write = defer_color && write_color && (!write_stencil || defer_stencil) &&
                      (!write_depth || defer_depth) &&
                      (!count_pixels || visibility_buffer);
    ColorTarget *target = use_target(surface);
    if (target->has_dirty && !defer_write) {
        sync_target(target);
        count_flush(color_flush_reason, NV2A_FLUSH_NOT_DEFERRED,
                    pending_color.flushes++, "color");
    }
    if (pending_depth.surface &&
        (pending_depth.width != width || pending_depth.height != height))
        sync_depth(NV2A_FLUSH_DEPTH_SIZE);
    else if (pending_depth.surface &&
             (write_depth || depth_func) &&
             !test_resident &&
             (!defer_depth || pending_depth.surface != depth ||
              pending_depth.stride != depth_stride))
        sync_depth(NV2A_FLUSH_DEPTH_BREAK);
#ifdef __APPLE__
    if (cur_clip_dist_on) {
        glDisable(GL_CLIP_DISTANCE0);
        glDisable(GL_CLIP_DISTANCE1);
        cur_clip_dist_on = 0;
    }
    if (cur_vao_is_vsh) {
        glBindVertexArray(vertex_array);
        glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
        cur_vao_is_vsh = 0;
    }
    need_tex_barrier = 0;
    barrier_targets_mask = 0;
#endif
    used_self_rt = 0;
    draw_phase_mark = timing_now();
    for (unsigned stage = 0; stage < texture_count; stage++) {
        if (combiner && (combiner->stage_mode[stage] < 1 || combiner->stage_mode[stage] > 3) &&
            combiner->stage_mode[stage] != 9 && combiner->stage_mode[stage] != 14 &&
            combiner->stage_mode[stage] != 33 && combiner->stage_mode[stage] != 34)
            continue;
        if (!upload_source_texture(&textures[stage], stage, surface, write_color))
            return decline_batch(REJECT_TEXTURE);
    }
    phase_lap(PHASE_UPLOAD);
    if (!defer_color && pending_depth.surface)
        sync_depth(NV2A_FLUSH_NOT_DEFERRED);
    defer_write &= defer_color;
    defer_depth &= defer_color;
    defer_stencil &= defer_color;
    test_resident &= pending_depth.surface != NULL;
    int resident_depth = defer_depth && pending_depth.surface;
    int reuse_depth = !defer_depth && fixed_depth && fixed_depth_width == width &&
                      fixed_depth_height == height &&
                      fixed_depth_matches(depth, depth_stride, x, y, draw_width, draw_height);
    Rect draw_rect = {x, y, x + draw_width, y + draw_height};
    if (!stencil_hw && pending_stencil.surface && stencil_test &&
        (pending_stencil.surface != state->stencil_pixels ||
         pending_stencil.stride != state->stencil_stride ||
         pending_stencil.width != width || pending_stencil.height != height ||
         (write_stencil ? !defer_stencil :
          (draw_rect.left < pending_stencil.bounds.left ||
           draw_rect.bottom < pending_stencil.bounds.bottom ||
           draw_rect.right > pending_stencil.bounds.right ||
           draw_rect.top > pending_stencil.bounds.top))))
        sync_stencil(NV2A_FLUSH_STENCIL_BREAK);
    /* Image stencil and the packed attachment are different copies. Publish
     * the image before a packed draw samples the guest bytes. */
    if (stencil_hw && pending_stencil.surface && !pending_stencil_packed)
        sync_stencil(NV2A_FLUSH_STENCIL_BREAK);
    if (!stencil_hw && pending_stencil_packed &&
        (write_stencil || (stencil_test && !fixed_depth)))
        sync_stencil(NV2A_FLUSH_STENCIL_BREAK);
    defer_stencil &= defer_color;
    defer_write &= defer_color;
    int stencil_resident = stencil_test && pending_stencil.surface != NULL;
    if (stencil_resident && !fixed_depth && !test_resident)
        program_index = 1;
    Rect seeds[4] = {draw_rect};
    unsigned seed_count = !reuse_depth;
    int direct_depth_upload = fixed_depth && upload_fixed_depth_directly;
    if (defer_depth) {
        Rect previous = {pending_depth.left, pending_depth.bottom,
                         pending_depth.right, pending_depth.top};
        seed_count = missing_rectangles(draw_rect, resident_depth ? &previous : NULL, seeds);
        if (!resident_depth)
            full_depth_pixels += (uint64_t)width * height;
    } else if (test_resident) {
        /* The fixed-function attachment contains only the dirty rectangle. */
        if (x < pending_depth.left || y < pending_depth.bottom ||
            x + draw_width > pending_depth.right || y + draw_height > pending_depth.top) {
            /* The attachment already has the resident rectangle. Upload only
             * the gap from the host buffer instead of reading the GPU copy
             * back and seeding the whole draw again. */
            Rect previous = {pending_depth.left, pending_depth.bottom,
                             pending_depth.right, pending_depth.top};
            seed_count = missing_rectangles(draw_rect, &previous, seeds);
            if (x < pending_depth.left) pending_depth.left = x;
            if (y < pending_depth.bottom) pending_depth.bottom = y;
            if (x + draw_width > pending_depth.right) pending_depth.right = x + draw_width;
            if (y + draw_height > pending_depth.top) pending_depth.top = y + draw_height;
        } else {
            seed_count = 0;
        }
    }

    row_size = (size_t)draw_width * 4;
    bytes = row_size * draw_height;
    if (write_color && !defer_write && bytes > readback_size) {
        uint8_t *buffer = realloc(readback, bytes);
        if (!buffer)
            return 0;
        readback = buffer;
        readback_size = bytes;
    }
    size_t depth_bytes = defer_depth ? (size_t)width * height * sizeof(float) : bytes;
    if (write_depth && depth_bytes > depth_readback_size) {
        float *buffer = realloc(depth_readback, depth_bytes);
        if (!buffer)
            return 0;
        depth_readback = buffer;
        depth_readback_size = depth_bytes;
    }
    size_t stencil_bytes = defer_stencil ? (size_t)width * height * 4 : bytes;
    if (write_stencil && stencil_capacity < stencil_bytes) {
        uint32_t *buffer = realloc(stencil_transfer, stencil_bytes);
        if (!buffer)
            return 0;
        stencil_transfer = buffer;
        stencil_capacity = stencil_bytes;
    }
    guest = (uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + surface->color_va)
          + (size_t)y * surface->pitch + (size_t)x * 4;
    if ((depth_func || write_depth) && !test_resident) {
        glActiveTexture(GL_TEXTURE1);
        if (depth_width != width || depth_height != height) {
            depth_read_ready = 0;
            glDeleteTextures(1, &depth_texture);
            glGenTextures(1, &depth_texture);
            glBindTexture(GL_TEXTURE_2D, depth_texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, width, height);
            if (glGetError() != GL_NO_ERROR) {
                glActiveTexture(GL_TEXTURE0);
                depth_width = depth_height = 0;
                return 0;
            }
            depth_width = width;
            depth_height = height;
        }
        if (seed_count && !direct_depth_upload) {
            glPixelStorei(GL_UNPACK_ROW_LENGTH, depth_stride);
            for (unsigned i = 0; i < seed_count; i++) {
                Rect r = seeds[i];
                unsigned w = r.right - r.left, h = r.top - r.bottom;
                glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom, w, h,
                                GL_RED, GL_FLOAT, depth + (size_t)r.bottom * depth_stride +
                                r.left);
                if (defer_depth)
                    uploaded_depth_pixels += (uint64_t)w * h;
            }
            /* Row length is global state: a tight upload after this one would
             * read past its buffer by (stride - width) per row. */
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        }
        glActiveTexture(GL_TEXTURE0);
    }
    if (write_depth && !depth_read_ready) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, depth_read_framebuffer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, depth_texture, 0);
        GLenum status = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        if (status != GL_FRAMEBUFFER_COMPLETE)
            return decline_batch(REJECT_IMPORT);
        depth_read_ready = 1;
    }
    if (write_depth) {
        if (fixed_depth) {
            fixed_depth_cache.surface = NULL;
            fixed_depth = import_fixed_depth(width, height, seeds, seed_count, depth_compare, 1,
                                             direct_depth_upload ? depth : NULL, depth_stride);
            if (stencil_hw && !fixed_depth)
                return decline_batch(REJECT_IMPORT);
            if (!fixed_depth && (reuse_depth || defer_depth || direct_depth_upload))
                return decline_batch(REJECT_IMPORT);
            if (defer_depth && direct_depth_upload)
                for (unsigned i = 0; i < seed_count; i++)
                    uploaded_depth_pixels += (uint64_t)(seeds[i].right - seeds[i].left) *
                                             (seeds[i].top - seeds[i].bottom);
        }
        if (!fixed_depth)
            glBindImageTexture(0, depth_texture, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F);
    }
    if (test_resident && !stencil_only_hw) {
        if (seed_count && depth_texture) {
            unsigned i;
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, depth_texture);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, depth_stride);
            for (i = 0; i < seed_count; i++) {
                Rect r = seeds[i];
                glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom,
                                r.right - r.left, r.top - r.bottom,
                                GL_RED, GL_FLOAT,
                                depth + (size_t)r.bottom * depth_stride + r.left);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glActiveTexture(GL_TEXTURE0);
        }
        fixed_depth = import_fixed_depth(width, height, seeds, seed_count,
                                         state->depth_func, 0, NULL, 0);
        if (!fixed_depth)
            return decline_batch(REJECT_IMPORT);
    }
    /* Stencil-only writes used to take draw_ordered_triangles. Bind the packed
     * attachment and let the stencil unit update it in one draw. Seed depth
     * only when this rectangle is not already resident, so a later stencil
     * draw does not read the guest copy back over the GPU depth. */
    if (stencil_only_hw && !fixed_depth) {
        Rect one = draw_rect;
        int covered = test_resident && seed_count == 0;
        unsigned n = 0;
        if (!covered && state->depth_test_enable && depth_compare != GL_ALWAYS) {
            n = 1;
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, depth_texture);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, depth_stride);
            glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, draw_width, draw_height,
                            GL_RED, GL_FLOAT,
                            depth + (size_t)y * depth_stride + x);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glActiveTexture(GL_TEXTURE0);
        }
        if (!import_fixed_depth(width, height, &one, n, depth_compare, 0, NULL, 0))
            return decline_batch(REJECT_IMPORT);
        fixed_depth = 1;
        if (n) {
            pending_depth.surface = depth;
            pending_depth.width = width;
            pending_depth.height = height;
            pending_depth.stride = depth_stride;
            pending_depth.left = x;
            pending_depth.bottom = y;
            pending_depth.right = x + draw_width;
            pending_depth.top = y + draw_height;
        }
    }
    phase_lap(PHASE_IMPORT);
    if (write_stencil && !stencil_hw) {
        glActiveTexture(GL_TEXTURE8);
        if (stencil_image_width != width || stencil_image_height != height) {
            glDeleteTextures(1, &stencil_image);
            glGenTextures(1, &stencil_image);
            glBindTexture(GL_TEXTURE_2D, stencil_image);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32UI, width, height);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            stencil_image_width = width;
            stencil_image_height = height;
        } else {
            glBindTexture(GL_TEXTURE_2D, stencil_image);
        }
        Rect uploads[4];
        unsigned upload_count = missing_rectangles(draw_rect,
            stencil_resident ? &pending_stencil.bounds : NULL, uploads);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        for (unsigned i = 0; i < upload_count; i++) {
            Rect r = uploads[i];
            unsigned w = r.right - r.left;
            for (unsigned row = r.bottom; row < r.top; row++) {
                const uint8_t *src = state->stencil_pixels + (size_t)row *
                                     state->stencil_stride + r.left;
                for (unsigned col = 0; col < w; col++)
                    stencil_transfer[(size_t)(row - r.bottom) * w + col] = src[col];
            }
            glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom, w, r.top - r.bottom,
                            GL_RED_INTEGER, GL_UNSIGNED_INT, stencil_transfer);
        }
        glActiveTexture(GL_TEXTURE0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, stencil_framebuffer);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, stencil_image, 0);
        GLenum status = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        if (glGetError() != GL_NO_ERROR || status != GL_FRAMEBUFFER_COMPLETE) {
            stencil_image_width = stencil_image_height = 0;
            if (write_depth)
                glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F);
            return decline_batch(REJECT_TEXTURE);
        }
        glBindImageTexture(1, stencil_image, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
    } else if (stencil_resident) {
        glBindImageTexture(1, stencil_image, 0, GL_FALSE, 0, GL_READ_ONLY, GL_R32UI);
    } else if (stencil_test) {
        glActiveTexture(GL_TEXTURE8);
        glBindTexture(GL_TEXTURE_2D, stencil_texture);
        if (stencil_width != width || stencil_height != height) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, width, height, 0,
                         GL_RED_INTEGER, GL_UNSIGNED_BYTE, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            stencil_width = width;
            stencil_height = height;
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, state->stencil_stride);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, draw_width, draw_height, GL_RED_INTEGER,
                        GL_UNSIGNED_BYTE, state->stencil_pixels +
                        (size_t)y * state->stencil_stride + x);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glActiveTexture(GL_TEXTURE0);
        if (glGetError() != GL_NO_ERROR) {
            stencil_width = stencil_height = 0;
            if (fixed_depth)
                end_fixed_depth();
            else if (write_depth)
                glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F);
            return decline_batch(REJECT_TEXTURE);
        }
    }
    if (fixed_depth)
        program_index = 2;
    struct DrawProgram *program = &programs[program_index];
    if (combiner) {
        program = generic_program(program_index, combiner);
        if (!program) {
            if (fixed_depth)
                end_fixed_depth();
            else if (write_depth)
                glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F);
            return decline_batch(REJECT_PROGRAM);
        }
    }
    const GLint values[DRAW_UNIFORMS] = {
        [DRAW_TEXTURES] = texture_count, [DRAW_DEPTH_FUNC] = fixed_depth ? 0 : depth_func,
        [DRAW_DEPTH_WRITE] = write_depth && !fixed_depth, [DRAW_COUNT] = count_pixels,
        [DRAW_ALPHA_FUNC] = state->alpha_test_enable && state->alpha_func <= 0x207
                            ? (GLint)state->alpha_func : 0,
        [DRAW_ALPHA_REF] = state->alpha_ref & 255,
        [DRAW_STENCIL_FUNC] = !stencil_hw && stencil_test && state->stencil_func <= 0x207
                             ? (GLint)state->stencil_func : 0,
        [DRAW_STENCIL_REF] = state->stencil_ref & 255,
        [DRAW_STENCIL_MASK] = state->stencil_func_mask & 255,
        [DRAW_STENCIL_WRITE_MASK] = !stencil_hw && write_stencil
                                   ? state->stencil_write_mask & 255 : 0,
        [DRAW_STENCIL_FAIL] = state->stencil_fail,
        [DRAW_STENCIL_ZFAIL] = state->stencil_zfail,
        [DRAW_STENCIL_ZPASS] = state->stencil_zpass,
        [DRAW_STENCIL_RESIDENT] = write_stencil || stencil_resident,
    };
    unsigned vp_w = target->tex_w, vp_h = target->tex_h;
    use_program(program->id);
    if (program->width != vp_w || program->height != vp_h) {
        glUniform2f(program->surface_size, (float)vp_w, (float)vp_h);
        glUniform1f(program->ui_x, gl_ui_pillarbox_scale());
        program->width = vp_w;
        program->height = vp_h;
    }
    for (unsigned i = 0; i < DRAW_UNIFORMS; i++) {
        if (program->locations[i] >= 0 && program->values[i] != values[i]) {
            glUniform1i(program->locations[i], values[i]);
            program->values[i] = values[i];
        }
    }
    if (defer_write) {
        Rect draw = {x, y, x + draw_width, y + draw_height}, uploads[4];
        unsigned count = missing_rectangles(draw, target->has_valid ? &target->valid : NULL,
                                            uploads);
        const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                               surface->color_va);
        if (!target->has_valid)
            full_color_pixels += (uint64_t)width * height;
        if (target->has_valid)
            rect_union(&target->valid, draw);
        else
            target->valid = draw;
        target->has_valid = 1;
        glBindTexture(GL_TEXTURE_2D, target->tex);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, surface->pitch / 4);
        for (unsigned i = 0; i < count; i++) {
            Rect r = uploads[i];
            unsigned w = r.right - r.left, h = r.top - r.bottom;
            glTexSubImage2D(GL_TEXTURE_2D, 0, r.left, r.bottom, w, h, GL_RGBA,
                            GL_UNSIGNED_BYTE, base + (size_t)r.bottom * surface->pitch +
                            (size_t)r.left * 4);
            uploaded_color_pixels += (uint64_t)w * h;
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    } else if (write_color && !defer_write) {
        glBindTexture(GL_TEXTURE_2D, target->tex);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, surface->pitch / 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, draw_width, draw_height, GL_RGBA,
                        GL_UNSIGNED_BYTE, guest);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    phase_lap(PHASE_COLOR_UPLOAD);
    set_color_mask(state->color_mask);
    set_blend(write_color && state->blend_enable, state->blend_src, state->blend_dst);
    int deferred = count_pixels && visibility_buffer;
    if (deferred) {
#ifdef __APPLE__
        return 0;
#else
        static const uint32_t empty[VISIBILITY_SLOTS];
        if (visibility_used == VISIBILITY_SLOTS)
            collect_visibility();
        if (!visibility_used) {
            glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, visibility_buffer);
            glBufferData(GL_ATOMIC_COUNTER_BUFFER, sizeof empty, empty, GL_STREAM_READ);
        }
        visibility_slot = visibility_used++;
        visibility_valid[visibility_slot] = 0;
        glBindBufferRange(GL_ATOMIC_COUNTER_BUFFER, 0, visibility_buffer,
                          (GLintptr)(visibility_slot * sizeof samples), sizeof samples);
#endif
    } else if (program_index) {
#ifdef __APPLE__
        return 0;
#else
        glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, counter_buffer);
        if (count_pixels)
            glBufferData(GL_ATOMIC_COUNTER_BUFFER, sizeof samples, &samples, GL_STREAM_READ);
#endif
    }
    int immediate_count = count_pixels && !deferred;
    int read_color = write_color && !defer_write;
    int read_depth = write_depth && !defer_depth;
    if (gl_debug_errors() &&
        (defer_write || defer_depth || defer_stencil) && glGetError() != GL_NO_ERROR) {
        if (fixed_depth)
            end_fixed_depth();
        if (write_stencil || stencil_resident)
            glBindImageTexture(1, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
        return 0;
    }
    int packed = !write_stencil && pack_buffer &&
                 read_depth + read_color + immediate_count > 1;
    int pack_error = 0;
    size_t color_offset = read_depth ? bytes : 0;
    size_t samples_offset = color_offset + (read_color ? bytes : 0);
    size_t pack_size = samples_offset + (immediate_count ? sizeof samples : 0);
    if (packed) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack_buffer);
        if (pack_size > pack_capacity) {
            glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)pack_size, NULL, GL_STREAM_READ);
            if (glGetError() == GL_NO_ERROR) {
                pack_capacity = pack_size;
            } else {
                glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                packed = 0;
                pack_error = 1;
            }
        }
    }
    void *depth_dest = packed ? NULL : depth_readback;
    void *color_dest = packed ? (void *)(uintptr_t)color_offset : readback;
    if (stencil_hw) {
        if (!stamp_packed_stencil(draw_rect, state->stencil_pixels, state->stencil_stride)) {
            if (pending_depth.surface)
                sync_depth(NV2A_FLUSH_DEPTH_BREAK);
            if (pending_stencil.surface)
                sync_stencil(NV2A_FLUSH_STENCIL_BREAK);
            packed_stencil_failed = 1;
            fixed_depth_packed = 0;
            fixed_depth_width = fixed_depth_height = 0;
            end_fixed_depth();
            fprintf(stderr, "[NV2A GL] packed stencil stamp failed\n");
            return 0;
        }
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(state->stencil_func, (GLint)(state->stencil_ref & 255),
                      state->stencil_func_mask & 255);
        glStencilOp(state->stencil_fail, state->stencil_zfail, state->stencil_zpass);
        glStencilMask(write_stencil ? (state->stencil_write_mask & 255) : 0);
    }
    phase_lap(PHASE_STAMP);
    set_scissor_clip(state->clip_x, state->clip_y, width, height, vp_w, vp_h);
    if ((write_depth && !fixed_depth) || (write_stencil && !stencil_hw)) {
        /* Why a draw took the ordered image path: it is the slow one. */
        static unsigned logged, ordered;
        static int zrange_logged;
        int z_ok = 1;
        for (uint32_t i = 0; i < count && z_ok; i++)
            z_ok = vertices[i].base.z > 0.0f && vertices[i].base.z < 16777216.0f;
        ordered++;
        if (logged < 24) {
            logged++;
            fprintf(stderr, "[NV2A GL] ordered path #%u: wdepth=%d fixed=%d wstencil=%d "
                            "stencil_hw=%d alpha=%d dfunc=%03x dtest=%d sfunc=%03x "
                            "ops=%04x/%04x/%04x z_ok=%d can_fixed=%d tris=%u\n",
                    ordered, write_depth, fixed_depth, write_stencil, stencil_hw,
                    state->alpha_test_enable, state->depth_func, state->depth_test_enable,
                    state->stencil_func, state->stencil_fail, state->stencil_zfail,
                    state->stencil_zpass, z_ok, can_fixed_depth, count / 3);
        } else if (!z_ok && !zrange_logged) {
            zrange_logged = 1;
        }
        if (ordered % 4096 == 0)
            fprintf(stderr, "[NV2A GL] ordered path draws=%u\n", ordered);
        draw_ordered_triangles(vertices, count, width, height);
        nv2a_memory_barrier(GL_FRAMEBUFFER_BARRIER_BIT |
                        (defer_stencil ? GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                                         GL_TEXTURE_UPDATE_BARRIER_BIT : 0));
    } else {
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)count * sizeof *vertices,
                     vertices, GL_STREAM_DRAW);
        vertex_ring_valid = 0;
        glDrawArrays(GL_TRIANGLES, 0, count);
    }
    phase_lap(PHASE_RASTER);
    set_scissor(0, 0, width, height);
    if (write_depth && !fixed_depth) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, depth_read_framebuffer);
        glReadPixels(x, y, draw_width, draw_height, GL_RED, GL_FLOAT, depth_dest);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F);
    }
    if (write_stencil && !defer_stencil && !stencil_hw) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, stencil_framebuffer);
        glReadPixels(x, y, draw_width, draw_height, GL_RED_INTEGER, GL_UNSIGNED_INT,
                     stencil_transfer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    }
    if (write_stencil || stencil_resident)
        glBindImageTexture(1, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
    if (fixed_depth) {
        end_fixed_depth();
        if (read_depth)
            export_fixed_depth(x, y, draw_width, draw_height, depth_dest);
    }
    phase_lap(PHASE_DEPTH_READ);
    if (read_color)
        glReadPixels(x, y, draw_width, draw_height, GL_RGBA, GL_UNSIGNED_BYTE,
                     color_dest);
    if (packed) {
        if (immediate_count) {
            nv2a_memory_barrier(GL_BUFFER_UPDATE_BARRIER_BIT);
            glBindBuffer(GL_COPY_READ_BUFFER, counter_buffer);
            glBindBuffer(GL_COPY_WRITE_BUFFER, pack_buffer);
            glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER,
                                0, (GLintptr)samples_offset, sizeof samples);
            glBindBuffer(GL_COPY_READ_BUFFER, 0);
            glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
        }
        const uint8_t *mapped = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
                                                 pack_size, GL_MAP_READ_BIT);
        int valid = mapped != NULL;
        if (mapped) {
            if (read_depth)
                memcpy(depth_readback, mapped, bytes);
            if (read_color)
                memcpy(readback, mapped + color_offset, bytes);
            if (immediate_count)
                memcpy(&samples, mapped + samples_offset, sizeof samples);
            valid = glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        if (!valid)
            return 0;
    } else if (immediate_count) {
#ifdef __APPLE__
        samples = 0;
#else
        const void *mapped;
        nv2a_memory_barrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        mapped = glMapBufferRange(GL_ATOMIC_COUNTER_BUFFER, 0, sizeof samples,
                                  GL_MAP_READ_BIT);
        if (!mapped)
            return 0;
        memcpy(&samples, mapped, sizeof samples);
        if (!glUnmapBuffer(GL_ATOMIC_COUNTER_BUFFER))
            return 0;
#endif
    }
    if ((gl_debug_errors() && glGetError() != GL_NO_ERROR) || pack_error)
        return 0;
    phase_lap(PHASE_COLOR_READ);
    if (defer_stencil && stencil_hw) {
        pending_stencil.draws++;
    } else if (stencil_hw && write_stencil) {
        sync_stencil(NV2A_FLUSH_NOT_DEFERRED);
    } else if (defer_stencil) {
        if (!stencil_resident) {
            pending_stencil.surface = state->stencil_pixels;
            pending_stencil.stride = state->stencil_stride;
            pending_stencil.width = width;
            pending_stencil.height = height;
            pending_stencil.bounds = draw_rect;
        } else {
            Rect *r = &pending_stencil.bounds;
            if (draw_rect.left < r->left) r->left = draw_rect.left;
            if (draw_rect.bottom < r->bottom) r->bottom = draw_rect.bottom;
            if (draw_rect.right > r->right) r->right = draw_rect.right;
            if (draw_rect.top > r->top) r->top = draw_rect.top;
        }
        pending_stencil.draws++;
    } else if (write_stencil) {
        copy_stencil_to_guest(state->stencil_pixels, state->stencil_stride, draw_rect);
    }
    if (deferred) {
        visibility_valid[visibility_slot] = 1;
        if (++visibility_submitted % 1024 == 0)
            fprintf(stderr, "[NV2A GL] visibility batches=%u maps=%u\n",
                    visibility_submitted, visibility_collections);
    }
    if (passed_pixels)
        *passed_pixels = samples;
    if (fixed_depth && read_depth && fixed_depth_cache.capacity < bytes) {
        float *buffer = realloc(fixed_depth_cache.pixels, bytes);
        if (buffer) {
            fixed_depth_cache.pixels = buffer;
            fixed_depth_cache.capacity = bytes;
        }
    }
    int cache_depth = fixed_depth && read_depth && fixed_depth_cache.capacity >= bytes;
    if (read_depth)
        for (unsigned row = 0; row < draw_height; row++) {
            float *dst = depth + (size_t)(y + row) * depth_stride + x;
            const float *src = depth_readback + (size_t)row * draw_width;
            if (fixed_depth) {
                for (unsigned column = 0; column < draw_width; column++)
                    if (src[column] > 0.0f && src[column] < 1.0f)
                        dst[column] = src[column] * 16777216.0f;
                if (cache_depth) {
                    size_t offset = reuse_depth
                        ? (size_t)(y + row - fixed_depth_cache.y) *
                          fixed_depth_cache.width + x - fixed_depth_cache.x
                        : (size_t)row * draw_width;
                    memcpy(fixed_depth_cache.pixels + offset, dst, row_size);
                }
            } else {
                memcpy(dst, src, row_size);
            }
        }
    if (cache_depth) {
        fixed_depth_cache.surface = depth;
        fixed_depth_cache.stride = depth_stride;
        if (!reuse_depth) {
            fixed_depth_cache.x = x;
            fixed_depth_cache.y = y;
            fixed_depth_cache.width = draw_width;
            fixed_depth_cache.height = draw_height;
        }
    }
    if (read_color)
        for (unsigned row = 0; row < draw_height; row++)
            memcpy(guest + (size_t)row * surface->pitch,
                   readback + row * row_size, row_size);
    phase_lap(PHASE_COPY);
    if (defer_write) {
        Rect draw = {x, y, x + draw_width, y + draw_height};
        mark_target_dirty(target, draw);
        target->serial++;
        if (++pending_color.draws % 1024 == 0) {
            fprintf(stderr, "[NV2A GL] color upload pixels=%llu full-surface=%llu\n",
                    (unsigned long long)uploaded_color_pixels,
                    (unsigned long long)full_color_pixels);
            if (timing_enabled)
                fprintf(stderr, "[NV2A GL] sync since last report color=%.2f ms "
                                "depth=%.2f ms visibility=%.2f ms\n",
                        color_flush_ns / 1e6, depth_flush_ns / 1e6, visibility_map_ns / 1e6);
            color_flush_ns = depth_flush_ns = visibility_map_ns = 0;
        }
    }
    if (defer_depth) {
        if (!resident_depth) {
            pending_depth.surface = depth;
            pending_depth.width = width;
            pending_depth.height = height;
            pending_depth.stride = depth_stride;
            pending_depth.left = x;
            pending_depth.bottom = y;
            pending_depth.right = x + draw_width;
            pending_depth.top = y + draw_height;
        } else {
            if (x < pending_depth.left) pending_depth.left = x;
            if (y < pending_depth.bottom) pending_depth.bottom = y;
            if (x + draw_width > pending_depth.right) pending_depth.right = x + draw_width;
            if (y + draw_height > pending_depth.top) pending_depth.top = y + draw_height;
        }
        if (++pending_depth.draws % 1024 == 0)
            fprintf(stderr, "[NV2A GL] depth upload pixels=%llu full-surface=%llu\n",
                    (unsigned long long)uploaded_depth_pixels,
                    (unsigned long long)full_depth_pixels);
    }
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[NV2A GL] first accelerated batch: %u triangles\n", count / 3);
    }
    if (fixed_depth) {
        reused_depth_batches += reuse_depth || resident_depth;
        if (fixed_batches++ % 256 == 0)
            fprintf(stderr, "[NV2A GL] fixed-function depth batches=%u reused=%u "
                            "resident_tests=%u\n",
                    fixed_batches, reused_depth_batches, resident_tests);
        resident_tests += test_resident;
    }
    if (timing_enabled && ++draw_phase_draws % 256 == 0) {
        fprintf(stderr, "[NV2A GL] draw us");
        for (unsigned p = 0; p < PHASE_COUNT; p++)
            fprintf(stderr, " %s=%.1f", phase_names[p],
                    draw_phase_ns[p] / 1000.0 / 256.0);
        fprintf(stderr, " sync depth=%.1f color=%.1f visibility=%.1f\n",
                depth_flush_ns / 1000.0 / 256.0, color_flush_ns / 1000.0 / 256.0,
                visibility_map_ns / 1000.0 / 256.0);
        memset(draw_phase_ns, 0, sizeof draw_phase_ns);
        memset(draw_phase_hits, 0, sizeof draw_phase_hits);
        depth_flush_ns = color_flush_ns = visibility_map_ns = 0;
        draw_phase_draws = 0;
    }
    return 1;
}

/* ── GPU Vertex Programs (Phase 2: DecIns -> GLSL + Transform Feedback Oracle) ── */

#if defined(__APPLE__) || defined(__linux__)

enum {
    VSH_CACHE_SLOTS = 128,
    PSH_CACHE_SLOTS = 256,
    VSH_PROG_SLOTS  = 512,
    VSH_VBO_POOL    = 3,
    VSH_EBO_POOL    = 4,
    VSH_UBO_POOL    = 4,
    VSH_VBO_RING    = 32 << 20,
    VSH_EBO_RING    = 4 << 20,
    VSH_UBO_RING    = 4 << 20,
    VSH_MAX_SLICE   = 8192
};

typedef struct {
    int      valid;
    uint32_t id;
    uint64_t hash;
    uint16_t packed11_mask;
    uint16_t input_mask;
    GLuint   draw_vs;
    int      verified;       /* 0=untested, 1=verified pass, -1=failed */
    uint64_t last_used;
} VshShaderEntry;

typedef struct {
    int          valid;
    uint32_t     id;
    int          variant;
    int          has_combiner;
    int          w_depth;
    Nv2aCombiner key;
    uint8_t      stage_mode[4];
    uint8_t      border_mask;
    uint32_t     clip_plane_mode;
    GLuint       fs;
    uint64_t     last_used;
} PshShaderEntry;

typedef struct {
    int                valid;
    uint32_t           vsh_id;
    uint32_t           psh_id;
    struct DrawProgram draw;
    GLint c0, c1, final_c0, final_c1, fog_color, tex_scale, border_color;
    GLint aa_scale, clip_z_offset, clip_near_z;
    GLint fog_enable, fog_mode, fog_param;
    GLint vsh_tex_scale, cube_stage2;
    GLint w_depth_params, w_depth_cull;
    float last_c0[8][4], last_c1[8][4], last_final[2][4], last_fog[4], last_scale[4][2];
    float last_border[4][4];
    int   uniforms_set;
    float last_aa[2], last_clip_z, last_fog_param[2], last_vsh_scale[4][2];
    int   last_clip_en, last_fog_en, last_cube2, vsh_uniforms_set;
    float last_w_depth_params[4];
    int   last_w_depth_cull, w_depth_uniforms_set;
    GLint last_fog_mode;
    uint64_t last_used;
} VshLinkedProgram;

static VshShaderEntry   vsh_shaders[VSH_CACHE_SLOTS];
static PshShaderEntry   psh_shaders[PSH_CACHE_SLOTS];
static VshLinkedProgram vsh_programs[VSH_PROG_SLOTS];
enum { PSH_HINT_SLOTS = 256, VSH_PROG_HINT_SLOTS = 1024,
       VSH_VBO_CACHE_SLOTS = 4096, VSH_VBO_CACHE_MAX_BYTES = 1 << 20 };
static VshShaderEntry   *vsh_shader_mru;
static PshShaderEntry   *psh_hint[PSH_HINT_SLOTS];
static VshLinkedProgram *vsh_prog_hint[VSH_PROG_HINT_SLOTS];
typedef struct {
    uint32_t addr;
    uint32_t bytes;
    uint32_t ring_gen;
    uint32_t pad;
    uint64_t hash;
    size_t   vbo_off;
} VshVboCacheEntry;
static VshVboCacheEntry vsh_vbo_cache[VSH_VBO_CACHE_SLOTS];
static uint32_t vsh_vbo_gen = 1;
static unsigned vsh_vbo_victim;
static uint64_t vsh_vbo_hits, vsh_vbo_misses;
typedef struct {
    size_t   off;
    uint32_t stride;
    uint32_t vbo_gen;
    uint8_t  type;
    uint8_t  size;
    uint8_t  valid;
} VshAttribState;
static VshAttribState vsh_attr_state[16];
static uint32_t vsh_next_id = 1, psh_next_id = 1;
static uint64_t vsh_clock, psh_clock, vsh_prog_clock;
static unsigned vsh_verified_ok, vsh_verified_fail, vsh_draws_ok;
static unsigned vsh_skip_sparse, vsh_skip_bad_attr, vsh_skip_prog;

static int    vsh_gl_ready;
static GLuint vsh_vao;
static GLuint vsh_vbo[VSH_VBO_POOL], vsh_ebo[VSH_EBO_POOL], vsh_ubo[VSH_UBO_POOL];
static GLsync vsh_vbo_fence[VSH_VBO_POOL], vsh_ebo_fence[VSH_EBO_POOL], vsh_ubo_fence[VSH_UBO_POOL];
static unsigned vsh_vbo_idx, vsh_ebo_idx, vsh_ubo_idx;
static GLuint vsh_tf_fbo, vsh_tf_tex, vsh_tf_buf, vsh_tf_ebo;
static size_t vsh_vbo_used;
static size_t vsh_ebo_used;
static size_t vsh_ubo_used;
static int    vsh_ubo_bound;
static GLint  vsh_ubo_align = 256;
static uint32_t vsh_last_const_rev = 0xFFFFFFFFu;
static uint16_t vsh_enabled_attribs;

static void vsh_gl_init(void)
{
    if (vsh_gl_ready)
        return;
    glGenVertexArrays(1, &vsh_vao);
    glGenBuffers(VSH_VBO_POOL, vsh_vbo);
    glGenBuffers(VSH_EBO_POOL, vsh_ebo);
    glGenBuffers(VSH_UBO_POOL, vsh_ubo);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &vsh_ubo_align);
    if (vsh_ubo_align < 16)
        vsh_ubo_align = 16;

    /* Pre-allocate multi-buffered pools once and rotate with GLsync fences
     * instead of calling glBufferData(..., NULL, GL_STREAM_DRAW) mid-frame:
     * Apple's OpenGL-on-Metal driver can discard/corrupt earlier in-flight
     * draws in the same render pass when a bound UBO/VBO/EBO is re-orphaned. */
    glBindVertexArray(vsh_vao);
    for (unsigned i = 0; i < VSH_VBO_POOL; i++) {
        glBindBuffer(GL_ARRAY_BUFFER, vsh_vbo[i]);
        glBufferData(GL_ARRAY_BUFFER, VSH_VBO_RING, NULL, GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, vsh_vbo[0]);
    for (unsigned i = 0; i < VSH_EBO_POOL; i++) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vsh_ebo[i]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, VSH_EBO_RING, NULL, GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vsh_ebo[0]);
    for (unsigned i = 0; i < VSH_UBO_POOL; i++) {
        glBindBuffer(GL_UNIFORM_BUFFER, vsh_ubo[i]);
        glBufferData(GL_UNIFORM_BUFFER, VSH_UBO_RING, NULL, GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_UNIFORM_BUFFER, vsh_ubo[0]);
    glBindVertexArray(vertex_array);
    glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
    vsh_vbo_idx = vsh_ebo_idx = vsh_ubo_idx = 0;
    vsh_vbo_used = vsh_ebo_used = vsh_ubo_used = 0;
    vsh_ubo_bound = 0;

    /* Dedicated complete 1x1 FBO for Transform Feedback verification:
     * surfaceless CGL default FBO 0 returns 0x506 under GL_RASTERIZER_DISCARD. */
    glGenFramebuffers(1, &vsh_tf_fbo);
    glGenTextures(1, &vsh_tf_tex);
    glBindTexture(GL_TEXTURE_2D, vsh_tf_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, vsh_tf_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, vsh_tf_tex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);

    glGenBuffers(1, &vsh_tf_buf);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, vsh_tf_buf);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, 8 * (GLsizeiptr)sizeof(Nv2aVshOutput),
                 NULL, GL_STREAM_READ);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, 0);

    glGenBuffers(1, &vsh_tf_ebo);
    vsh_gl_ready = 1;
}

static uint32_t vsh_attr_elem_bytes(const Nv2aVshAttr *a)
{
    uint32_t n = a->size < 4 ? a->size : 4;
    switch (a->type) {
    case 0: case 6: return 4;
    case 1: case 5: return 2u * n;
    case 4:         return n;
    case 2:         return 4u * n;
    default:        return 0;
    }
}

static void vsh_fetch_attr_cpu(const Nv2aGpuVshBatch *batch, unsigned a,
                               uint32_t index, float out[4])
{
    const Nv2aVshAttr *at = &batch->attr[a];
    const uint8_t *p;

    if (!at->size) {
        memcpy(out, batch->imm_attr[a], 4 * sizeof(float));
        return;
    }
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    if (!at->stride)
        return;
    if (batch->inline_active) {
        size_t off = (size_t)at->offset + (size_t)index * at->stride;
        if (off + 4 > (size_t)batch->inline_count * 4)
            return;
        p = (const uint8_t *)batch->inline_buf + off;
    } else {
        uint64_t off = (uint64_t)at->offset + (uint64_t)index * at->stride;
        p = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() + (uintptr_t)off);
    }
    switch (at->type) {
    case 0:
        out[0] = (float)p[2] / 255.0f;
        out[1] = (float)p[1] / 255.0f;
        out[2] = (float)p[0] / 255.0f;
        out[3] = (float)p[3] / 255.0f;
        break;
    case 1:
        for (uint32_t i = 0; i < at->size && i < 4; i++)
            out[i] = (float)((const int16_t *)p)[i] / 32767.0f;
        break;
    case 2:
        for (uint32_t i = 0; i < at->size && i < 4; i++)
            out[i] = ((const float *)p)[i];
        break;
    case 4:
        for (uint32_t i = 0; i < at->size && i < 4; i++)
            out[i] = (float)p[i] / 255.0f;
        break;
    case 5:
        for (uint32_t i = 0; i < at->size && i < 4; i++)
            out[i] = (float)((const int16_t *)p)[i];
        break;
    case 6: {
        uint32_t v;
        memcpy(&v, p, 4);
        out[0] = (float)((int32_t)(v << 21) >> 21) / 1023.0f;
        out[1] = (float)((int32_t)(v << 10) >> 21) / 1023.0f;
        out[2] = (float)((int32_t)v >> 22) / 511.0f;
        break;
    }
    default:
        break;
    }
}

static int vsh_float_close(float gpu, float cpu, float abs_tol, float rel_tol)
{
    if (isnan(gpu) && isnan(cpu))
        return 1;
    if (isinf(gpu) && isinf(cpu))
        return signbit(gpu) == signbit(cpu);
    if (!isfinite(gpu) || !isfinite(cpu))
        return 0;
    float diff = fabsf(gpu - cpu);
    float lim = fmaxf(abs_tol, rel_tol * fabsf(cpu));
    return diff <= lim;
}

static void vsh_upload_constants(void)
{
    uint32_t rev = nv2a_vsh_const_revision();
    const size_t bytes = NV2A_VSH_CONSTANTS * 4 * sizeof(float);
    size_t step = (bytes + (size_t)vsh_ubo_align - 1u) & ~((size_t)vsh_ubo_align - 1u);

    if (rev == vsh_last_const_rev && vsh_ubo_bound)
        return;
    if (vsh_ubo_used + step > VSH_UBO_RING) {
        if (vsh_ubo_fence[vsh_ubo_idx])
            glDeleteSync(vsh_ubo_fence[vsh_ubo_idx]);
        vsh_ubo_fence[vsh_ubo_idx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        vsh_ubo_idx = (vsh_ubo_idx + 1u) % VSH_UBO_POOL;
        if (vsh_ubo_fence[vsh_ubo_idx]) {
            glClientWaitSync(vsh_ubo_fence[vsh_ubo_idx], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ULL);
            glDeleteSync(vsh_ubo_fence[vsh_ubo_idx]);
            vsh_ubo_fence[vsh_ubo_idx] = NULL;
        }
        vsh_ubo_used = 0;
    }
    GLuint ubo = vsh_ubo[vsh_ubo_idx];
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    if (diag_no_unsync()) {
        glBufferSubData(GL_UNIFORM_BUFFER, (GLintptr)vsh_ubo_used, (GLsizeiptr)bytes,
                        nv2a_vsh_constants_ptr());
    } else {
        void *map = glMapBufferRange(GL_UNIFORM_BUFFER, (GLintptr)vsh_ubo_used, (GLsizeiptr)bytes,
                                     GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
        if (map) {
            memcpy(map, nv2a_vsh_constants_ptr(), bytes);
            glUnmapBuffer(GL_UNIFORM_BUFFER);
        } else {
            glBufferSubData(GL_UNIFORM_BUFFER, (GLintptr)vsh_ubo_used, (GLsizeiptr)bytes,
                            nv2a_vsh_constants_ptr());
        }
    }
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, ubo, (GLintptr)vsh_ubo_used, (GLsizeiptr)bytes);
    vsh_ubo_used += step;
    vsh_ubo_bound = 1;
    vsh_last_const_rev = rev;
}

static VshShaderEntry *vsh_get_shader(const Nv2aVshProgramInfo *prog, uint16_t packed11_mask)
{
    if (vsh_shader_mru && vsh_shader_mru->valid &&
        vsh_shader_mru->hash == prog->hash &&
        vsh_shader_mru->packed11_mask == packed11_mask) {
        vsh_shader_mru->last_used = ++vsh_clock;
        return vsh_shader_mru;
    }
    VshShaderEntry *slot = NULL, *oldest = &vsh_shaders[0];
    for (unsigned i = 0; i < VSH_CACHE_SLOTS; i++) {
        VshShaderEntry *e = &vsh_shaders[i];
        if (!e->valid) {
            if (!slot)
                slot = e;
            continue;
        }
        if (e->hash == prog->hash && e->packed11_mask == packed11_mask) {
            e->last_used = ++vsh_clock;
            vsh_shader_mru = e;
            return e;
        }
        if (e->last_used < oldest->last_used)
            oldest = e;
    }
    if (!slot)
        slot = oldest;
    if (vsh_shader_mru == slot)
        vsh_shader_mru = NULL;
    if (slot->valid && slot->draw_vs)
        glDeleteShader(slot->draw_vs);
    memset(slot, 0, sizeof *slot);
    slot->valid = 1;
    slot->id = vsh_next_id++;
    slot->hash = prog->hash;
    slot->packed11_mask = packed11_mask;
    slot->input_mask = prog->input_mask;
    slot->last_used = ++vsh_clock;

    Nv2aVshGlslOpts opts = {.vulkan = 0, .zero_to_one = 0, .tf_verify = 0};
    char *src = nv2a_vsh_emit_glsl(prog, packed11_mask, &opts);
    if (!src) {
        slot->verified = -1;
        return slot;
    }
    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    const char *parts[1] = {src};
    GLint ok = 0;
    glShaderSource(vs, 1, parts, NULL);
    glCompileShader(vs);
    glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLchar log[512] = {0};
        glGetShaderInfoLog(vs, sizeof log, NULL, log);
        fprintf(stderr, "[NV2A VSH] compile failed hash=%016llx: %s\n",
                (unsigned long long)prog->hash, log);
        glDeleteShader(vs);
        free(src);
        slot->verified = -1;
        return slot;
    }
    free(src);
    slot->draw_vs = vs;
    slot->verified = 0;
    vsh_shader_mru = slot;
    return slot;
}

static int vsh_verify_entry(VshShaderEntry *entry, const Nv2aVshProgramInfo *prog,
                            const Nv2aGpuVshBatch *batch, uint32_t base_vertex)
{
    static const char *const tf_varyings[8] = {
        "tf_pos", "tf_d0", "tf_d1", "tf_fog",
        "tf_t0", "tf_t1", "tf_t2", "tf_t3"
    };
    Nv2aVshGlslOpts opts = {.vulkan = 0, .zero_to_one = 0, .tf_verify = 1};
    char *src = nv2a_vsh_emit_glsl(prog, entry->packed11_mask, &opts);
    if (!src) {
        entry->verified = -1;
        vsh_verified_fail++;
        return 0;
    }

    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    const char *parts[1] = {src};
    GLint ok = 0;
    glShaderSource(vs, 1, parts, NULL);
    glCompileShader(vs);
    glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
    free(src);
    if (!ok) {
        GLchar log[512] = {0};
        glGetShaderInfoLog(vs, sizeof log, NULL, log);
        fprintf(stderr, "[NV2A VSH] TF compile failed hash=%016llx: %s\n",
                (unsigned long long)prog->hash, log);
        glDeleteShader(vs);
        entry->verified = -1;
        vsh_verified_fail++;
        return 0;
    }

    GLuint tf_prog = glCreateProgram();
    glAttachShader(tf_prog, vs);
    glTransformFeedbackVaryings(tf_prog, 8, tf_varyings, GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(tf_prog);
    glDeleteShader(vs);
    glGetProgramiv(tf_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLchar log[512] = {0};
        glGetProgramInfoLog(tf_prog, sizeof log, NULL, log);
        fprintf(stderr, "[NV2A VSH] TF link failed hash=%016llx: %s\n",
                (unsigned long long)prog->hash, log);
        glDeleteProgram(tf_prog);
        entry->verified = -1;
        vsh_verified_fail++;
        return 0;
    }

    GLuint blk = glGetUniformBlockIndex(tf_prog, "VshConstants");
    if (blk != GL_INVALID_INDEX)
        glUniformBlockBinding(tf_prog, blk, 0);

    /* Collect up to 8 unique vertex indices from the live batch. */
    uint32_t sample_raw[8];
    uint16_t sample_biased[8];
    unsigned sample_n = 0;
    for (uint32_t i = 0; i < batch->index_count && sample_n < 8; i++) {
        uint32_t idx = batch->indices[i];
        int dup = 0;
        for (unsigned j = 0; j < sample_n; j++)
            if (sample_raw[j] == idx) {
                dup = 1;
                break;
            }
        if (!dup) {
            sample_raw[sample_n] = idx;
            sample_biased[sample_n] = (uint16_t)(idx - base_vertex);
            sample_n++;
        }
    }

    vis_query_pause();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vsh_tf_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(sample_n * sizeof(uint16_t)),
                 sample_biased, GL_STREAM_DRAW);

    glGetError();
    glBindFramebuffer(GL_FRAMEBUFFER, vsh_tf_fbo);
    use_program(tf_prog);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, vsh_tf_buf);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawElements(GL_POINTS, (GLsizei)sample_n, GL_UNSIGNED_SHORT, 0);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);

    Nv2aVshOutput gpu_out[8];
    memset(gpu_out, 0, sizeof gpu_out);
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0,
                       (GLsizeiptr)(sample_n * sizeof(Nv2aVshOutput)), gpu_out);
    GLenum err = glGetError();

    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vsh_ebo[vsh_ebo_idx]);
    if (active_program == tf_prog)
        active_program = 0;
    glDeleteProgram(tf_prog);

    if (err != GL_NO_ERROR) {
        fprintf(stderr, "[NV2A VSH] TF oracle GL error 0x%x hash=%016llx\n",
                (unsigned)err, (unsigned long long)prog->hash);
        entry->verified = -1;
        vsh_verified_fail++;
        return 0;
    }

    for (unsigned k = 0; k < sample_n; k++) {
        float cpu_in[NV2A_VSH_INPUTS][4];
        Nv2aVshOutput cpu_out;
        memset(cpu_in, 0, sizeof cpu_in);
        for (unsigned a = 0; a < NV2A_VSH_INPUTS; a++)
            vsh_fetch_attr_cpu(batch, a, sample_raw[k], cpu_in[a]);
        if (!nv2a_vsh_run((const float (*)[4])cpu_in, &cpu_out)) {
            entry->verified = -1;
            vsh_verified_fail++;
            return 0;
        }
        int mismatch = 0;
        const char *which = NULL;
        float gv = 0.0f, cv = 0.0f;
        for (int c = 0; c < 4 && !mismatch; c++) {
            float atol = (c == 2) ? 2.0f : 2e-2f;
            if (!vsh_float_close(gpu_out[k].pos[c], cpu_out.pos[c], atol, 5e-4f)) {
                mismatch = 1; which = "pos"; gv = gpu_out[k].pos[c]; cv = cpu_out.pos[c];
            }
        }
        for (int c = 0; c < 4 && !mismatch; c++) {
            if (!vsh_float_close(gpu_out[k].d0[c], cpu_out.d0[c], 5e-3f, 1e-3f)) {
                mismatch = 1; which = "d0"; gv = gpu_out[k].d0[c]; cv = cpu_out.d0[c];
            } else if (!vsh_float_close(gpu_out[k].d1[c], cpu_out.d1[c], 5e-3f, 1e-3f)) {
                mismatch = 1; which = "d1"; gv = gpu_out[k].d1[c]; cv = cpu_out.d1[c];
            }
        }
        if (!mismatch && !vsh_float_close(gpu_out[k].fog[0], cpu_out.fog[0], 5e-3f, 1e-3f)) {
            mismatch = 1; which = "fog"; gv = gpu_out[k].fog[0]; cv = cpu_out.fog[0];
        }
        for (int st = 0; st < 4 && !mismatch; st++) {
            for (int c = 0; c < 4 && !mismatch; c++) {
                if (!vsh_float_close(gpu_out[k].tex[st][c], cpu_out.tex[st][c], 5e-3f, 1e-3f)) {
                    mismatch = 1; which = "tex"; gv = gpu_out[k].tex[st][c]; cv = cpu_out.tex[st][c];
                }
            }
        }
        if (mismatch) {
            fprintf(stderr,
                    "[NV2A VSH] ORACLE MISMATCH hash=%016llx ins=%u vtx=%u field=%s gpu=%g cpu=%g\n",
                    (unsigned long long)prog->hash, prog->count, sample_raw[k], which, gv, cv);
            entry->verified = -1;
            vsh_verified_fail++;
            return 0;
        }
    }

    entry->verified = 1;
    vsh_verified_ok++;
    if (vsh_verified_ok <= 16 || vsh_verified_ok % 16 == 0)
        fprintf(stderr, "[NV2A VSH] verified hash=%016llx ins=%u in=0x%04x p11=0x%04x (%u ok, %u fail)\n",
                (unsigned long long)prog->hash, prog->count,
                prog->input_mask, entry->packed11_mask, vsh_verified_ok, vsh_verified_fail);
    return 1;
}

static PshShaderEntry *vsh_get_psh(int variant, const Nv2aCombinerProgram *cp, int w_depth)
{
    Nv2aCombiner key;
    uint32_t clip = 0, m4 = 0;
    uint8_t modes[4] = {0, 0, 0, 0};
    uint8_t bmask = cp ? cp->border_mask : 0u;
    int has_cp = cp != NULL;
    PshShaderEntry *slot = NULL, *oldest = &psh_shaders[0];

    if (!variant_prefix[variant])
        return NULL;
    memset(&key, 0, sizeof key);
    if (has_cp) {
        generic_key(cp, &key, &clip);
        memcpy(modes, cp->stage_mode, 4);
    }
    memcpy(&m4, modes, 4);
    unsigned hidx = (((unsigned)variant * 131u) ^ ((unsigned)has_cp << 6) ^
                     ((unsigned)w_depth << 7) ^ ((unsigned)bmask * 53u) ^
                     (clip * 17u) ^ (m4 * 2654435761u) ^
                     (key.control * 31u) ^ (key.final0 * 13u) ^ key.final1 ^
                     key.color_icw[0] ^ key.color_ocw[0]) & (PSH_HINT_SLOTS - 1u);
    PshShaderEntry *hint = psh_hint[hidx];
    if (hint && hint->valid && hint->variant == variant &&
        hint->has_combiner == has_cp && hint->w_depth == w_depth &&
        hint->border_mask == bmask &&
        hint->clip_plane_mode == clip && !memcmp(hint->stage_mode, modes, 4) &&
        !memcmp(&hint->key, &key, sizeof key)) {
        hint->last_used = ++psh_clock;
        return hint;
    }
    for (unsigned i = 0; i < PSH_CACHE_SLOTS; i++) {
        PshShaderEntry *e = &psh_shaders[i];
        if (!e->valid) {
            if (!slot)
                slot = e;
            continue;
        }
        if (e->variant == variant && e->has_combiner == has_cp && e->w_depth == w_depth &&
            e->border_mask == bmask &&
            e->clip_plane_mode == clip && !memcmp(e->stage_mode, modes, 4) &&
            !memcmp(&e->key, &key, sizeof key)) {
            e->last_used = ++psh_clock;
            psh_hint[hidx] = e;
            return e;
        }
        if (e->last_used < oldest->last_used)
            oldest = e;
    }
    if (!slot)
        slot = oldest;
    if (slot->valid && slot->fs)
        glDeleteShader(slot->fs);
    memset(slot, 0, sizeof *slot);
    slot->valid = 1;
    slot->id = psh_next_id++;
    slot->variant = variant;
    slot->has_combiner = has_cp;
    slot->w_depth = w_depth;
    slot->border_mask = bmask;
    slot->key = key;
    slot->clip_plane_mode = clip;
    memcpy(slot->stage_mode, modes, 4);
    slot->last_used = ++psh_clock;

    char *func = has_cp ? generate_combiner(cp) : NULL;
    if (has_cp && !func)
        return slot;
    char prefix[256];
    /* Perspective W-buffering for 24-bit fixed-point zeta surfaces; unsupported
     * depth formats stay on the standard Z path. */
    snprintf(prefix, sizeof prefix, "%s%s%s%s", variant_prefix[variant],
             has_cp ? "#define GENERIC\n" : "",
             w_depth ? "#define VSH_W_DEPTH_EXPERIMENT\n" : "",
             w_depth && getenv("RECOMP_NV2A_W_DEPTH_QUANTIZE") ?
                 "#define VSH_W_DEPTH_QUANTIZE\n" : "");
    slot->fs = compile_shader_parts(GL_FRAGMENT_SHADER, fragment_source, prefix, func);
    free(func);
    psh_hint[hidx] = slot;
    return slot;
}

static VshLinkedProgram *vsh_get_linked_program(const VshShaderEntry *vs,
                                                const PshShaderEntry *ps)
{
    VshLinkedProgram *slot = NULL, *oldest = &vsh_programs[0];
    if (!vs || !vs->draw_vs || !ps || !ps->fs)
        return NULL;
    unsigned hidx = ((vs->id * 2654435761u) ^ (ps->id * 40503u)) &
                    (VSH_PROG_HINT_SLOTS - 1u);
    VshLinkedProgram *hint = vsh_prog_hint[hidx];
    if (hint && hint->valid && hint->vsh_id == vs->id && hint->psh_id == ps->id) {
        hint->last_used = ++vsh_prog_clock;
        return hint;
    }
    for (unsigned i = 0; i < VSH_PROG_SLOTS; i++) {
        VshLinkedProgram *e = &vsh_programs[i];
        if (!e->valid) {
            if (!slot)
                slot = e;
            continue;
        }
        if (e->vsh_id == vs->id && e->psh_id == ps->id) {
            e->last_used = ++vsh_prog_clock;
            vsh_prog_hint[hidx] = e;
            return e;
        }
        if (e->last_used < oldest->last_used)
            oldest = e;
    }
    if (!slot)
        slot = oldest;
    if (slot->valid) {
        unsigned old_hidx = ((slot->vsh_id * 2654435761u) ^ (slot->psh_id * 40503u)) &
                            (VSH_PROG_HINT_SLOTS - 1u);
        if (vsh_prog_hint[old_hidx] == slot)
            vsh_prog_hint[old_hidx] = NULL;
    }
    if (slot->valid && slot->draw.id) {
        if (active_program == slot->draw.id)
            active_program = 0;
        glDeleteProgram(slot->draw.id);
    }
    memset(slot, 0, sizeof *slot);
    slot->valid = 1;
    slot->vsh_id = vs->id;
    slot->psh_id = ps->id;
    slot->last_used = ++vsh_prog_clock;

    GLuint id = glCreateProgram();
    GLint linked = 0;
    glAttachShader(id, vs->draw_vs);
    glAttachShader(id, ps->fs);
    glLinkProgram(id);
    glGetProgramiv(id, GL_LINK_STATUS, &linked);
    if (!linked) {
        GLchar log[512] = {0};
        glGetProgramInfoLog(id, sizeof log, NULL, log);
        fprintf(stderr, "[NV2A VSH] program link failed: %s\n", log);
        glDeleteProgram(id);
        slot->valid = 0;
        return NULL;
    }
    setup_program(&slot->draw, id);
    GLuint blk = glGetUniformBlockIndex(id, "VshConstants");
    if (blk != GL_INVALID_INDEX)
        glUniformBlockBinding(id, blk, 0);
    slot->c0 = glGetUniformLocation(id, "rc_c0");
    slot->c1 = glGetUniformLocation(id, "rc_c1");
    slot->final_c0 = glGetUniformLocation(id, "rc_final_c0");
    slot->final_c1 = glGetUniformLocation(id, "rc_final_c1");
    slot->fog_color = glGetUniformLocation(id, "rc_fog_color");
    slot->tex_scale = glGetUniformLocation(id, "rc_tex_scale");
    slot->border_color = glGetUniformLocation(id, "rc_border_color");
    slot->aa_scale = glGetUniformLocation(id, "vsh_aa_scale");
    slot->clip_z_offset = glGetUniformLocation(id, "vsh_clip_z_offset");
    slot->clip_near_z = glGetUniformLocation(id, "vsh_clip_near_z");
    slot->fog_enable = glGetUniformLocation(id, "vsh_fog_enable");
    slot->fog_mode = glGetUniformLocation(id, "vsh_fog_mode");
    slot->fog_param = glGetUniformLocation(id, "vsh_fog_param");
    slot->vsh_tex_scale = glGetUniformLocation(id, "vsh_tex_scale");
    slot->cube_stage2 = glGetUniformLocation(id, "vsh_cube_stage2");
    slot->w_depth_params = glGetUniformLocation(id, "w_depth_params");
    slot->w_depth_cull = glGetUniformLocation(id, "w_depth_cull");
    vsh_prog_hint[hidx] = slot;
    return slot;
}

static void vsh_vbo_orphan(void)
{
    if (vsh_vbo_fence[vsh_vbo_idx])
        glDeleteSync(vsh_vbo_fence[vsh_vbo_idx]);
    vsh_vbo_fence[vsh_vbo_idx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    vsh_vbo_idx = (vsh_vbo_idx + 1u) % VSH_VBO_POOL;
    if (vsh_vbo_fence[vsh_vbo_idx]) {
        glClientWaitSync(vsh_vbo_fence[vsh_vbo_idx], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ULL);
        glDeleteSync(vsh_vbo_fence[vsh_vbo_idx]);
        vsh_vbo_fence[vsh_vbo_idx] = NULL;
    }
    glBindBuffer(GL_ARRAY_BUFFER, vsh_vbo[vsh_vbo_idx]);
    vsh_vbo_used = 0;
    if (++vsh_vbo_gen == 0) {
        memset(vsh_vbo_cache, 0, sizeof vsh_vbo_cache);
        memset(vsh_attr_state, 0, sizeof vsh_attr_state);
        vsh_vbo_gen = 1;
    }
}

static size_t vsh_vbo_alloc_in_ring(size_t bytes, const void *src)
{
    size_t off = (vsh_vbo_used + 15u) & ~(size_t)15u;
    if (diag_no_unsync()) {
        glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)off, (GLsizeiptr)bytes, src);
        vsh_vbo_used = off + bytes;
        return off;
    }
    void *map = glMapBufferRange(GL_ARRAY_BUFFER, (GLintptr)off, (GLsizeiptr)bytes,
                                 GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (!map) {
        glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)off, (GLsizeiptr)bytes, src);
    } else {
        memcpy(map, src, bytes);
        glUnmapBuffer(GL_ARRAY_BUFFER);
    }
    vsh_vbo_used = off + bytes;
    return off;
}

static size_t vsh_vbo_alloc(size_t bytes, const void *src)
{
    size_t off = (vsh_vbo_used + 15u) & ~(size_t)15u;
    if (bytes > VSH_VBO_RING)
        return (size_t)-1;
    if (off + bytes > VSH_VBO_RING)
        vsh_vbo_orphan();
    return vsh_vbo_alloc_in_ring(bytes, src);
}

int nv2a_gl_draw_vsh(const Nv2aSurface *surface, const Nv2aGpuVshBatch *batch,
                     const Nv2aAccelTexture *textures, unsigned texture_count,
                     const Nv2aRenderState *state,
                     float *depth, uint32_t depth_stride, uint32_t *passed_pixels)
{
    Nv2aVshProgramInfo prog;
    const Nv2aCombinerProgram *combiner = state->combiner;
    unsigned width = surface->width, height = surface->height;
    int count_pixels = passed_pixels != NULL;
    int write_color = state->color_mask != 0;
    int stencil_on = diag_no_stencil() ? 0 : (state->stencil_enable != 0);
    int depth_on = state->depth_test_enable || state->depth_write;
    static unsigned vsh_calls;
    static int vsh_trace = -1;

    if (vsh_trace < 0)
        vsh_trace = getenv("RECOMP_VSH_TRACE") != NULL;
    vsh_calls++;
    if (vsh_trace && (vsh_calls & 0x3FF) == 0)
        fprintf(stderr, "[NV2A GL] vsh calls=%u draws=%u verified=%u fail=%u "
                        "prog=%u sparse=%u attr=%u\n",
                vsh_calls, vsh_draws_ok, vsh_verified_ok, vsh_verified_fail,
                vsh_skip_prog, vsh_skip_sparse, vsh_skip_bad_attr);

    if (!batch || batch->index_count < 3 || texture_count > 4 ||
        (texture_count && !textures) ||
        (!combiner && texture_count == 4 && !textures[2].texture.face_stride) ||
        state->clip_x >= width || state->clip_y >= height ||
        !width || !height || width > 4096 || height > 1024 ||
        surface->pitch % 4 || surface->pitch < width * 4 ||
        surface->pitch / 4 > 4096 || surface->bytes_per_pixel != 4 ||
        (write_color && state->blend_enable &&
         ((state->blend_eq != 0 && state->blend_eq != GL_FUNC_ADD) ||
          !supported_blend_factor(state->blend_src) ||
          !supported_blend_factor(state->blend_dst))))
        return 0;

    if (count_pixels && !visibility_buffer)
        return 0;
    if ((depth_on || stencil_on) && (!depth || depth_stride != ZBUF_W ||
                                     width > ZBUF_W || height > ZBUF_H))
        return 0;
    if (stencil_on && (!stencil_op_supported(state->stencil_fail) ||
                       !stencil_op_supported(state->stencil_zfail) ||
                       !stencil_op_supported(state->stencil_zpass) ||
                       state->stencil_func < 0x200 || state->stencil_func > 0x207))
        return 0;
    if (state->depth_test_enable && (state->depth_func < 0x200 || state->depth_func > 0x207))
        return 0;

    if (!nv2a_vsh_get_program(&prog) || prog.writes_const) {
        vsh_skip_prog++;
        return 0;
    }

    if (!initialized) {
        initialized = initialize() ? 1 : -1;
        if (initialized < 0)
            fprintf(stderr, "[NV2A GL] CGL setup failed, using CPU rasterizer\n");
    }
    if (initialized < 0 || !resident_on())
        return 0;
    vsh_gl_init();

    /* Compute index range [lo, hi] and triangle count. */
    uint32_t n = batch->index_count, lo = 0xFFFFFFFFu, hi = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = batch->indices[i];
        if (idx < lo) lo = idx;
        if (idx > hi) hi = idx;
    }
    uint32_t base_vertex = batch->inline_active ? 0u : lo;
    uint32_t span = batch->inline_active ? (hi + 1u) : (hi - lo + 1u);
    if (span == 0 || span > VSH_MAX_SLICE) {
        vsh_skip_sparse++;
        return 0;
    }

    uint32_t tri_count = 0;
    switch (batch->prim) {
    case 5: tri_count = n / 3; break;                        /* TRIANGLES */
    case 6: tri_count = n >= 3 ? n - 2 : 0; break;           /* TRIANGLE_STRIP */
    case 7: case 10: tri_count = n >= 3 ? n - 2 : 0; break;  /* FAN / POLYGON */
    case 8: tri_count = (n / 4) * 2; break;                  /* QUADS */
    case 9: tri_count = n >= 4 ? ((n - 2) / 2) * 2 : 0; break; /* QUAD_STRIP */
    default: return 0;
    }
    if (!tri_count)
        return 1;

    /* Validate active vertex attributes & build packed11 mask + coalesced streams. */
    typedef struct {
        uint32_t stride;
        uint32_t min_off;
        uint32_t max_end;
        size_t   vbo_off;
    } StreamGroup;
    StreamGroup groups[16];
    unsigned ngroups = 0;
    int attr_group[16];
    uint16_t packed11_mask = 0;

    for (unsigned a = 0; a < 16; a++) {
        attr_group[a] = -1;
        if (!(prog.input_mask & (1u << a)))
            continue;
        const Nv2aVshAttr *at = &batch->attr[a];
        if (!at->size || !at->stride)
            continue;
        uint32_t eb = vsh_attr_elem_bytes(at);
        if (!eb || at->size > 4) {
            vsh_skip_bad_attr++;
            return 0;
        }
        if (at->type == 6)
            packed11_mask |= (uint16_t)(1u << a);

        if (batch->inline_active) {
            uint64_t end = (uint64_t)at->offset + (uint64_t)hi * at->stride + eb;
            if (end > (uint64_t)batch->inline_count * 4u) {
                vsh_skip_bad_attr++;
                return 0;
            }
        } else {
            uint32_t win = at->offset & 0xFC000000u;
            uint32_t rel = at->offset & 0x03FFFFFFu;
            uint64_t end = (uint64_t)rel + (uint64_t)hi * at->stride + eb;
            if (!at->offset || (win && win != 0x80000000u) || end > 0x04000000u) {
                vsh_skip_bad_attr++;
                return 0;
            }
            /* Coalesce interleaved attributes sharing stride within one vertex record. */
            int found = -1;
            for (unsigned g = 0; g < ngroups; g++) {
                if (groups[g].stride != at->stride)
                    continue;
                uint32_t mn = at->offset < groups[g].min_off ? at->offset : groups[g].min_off;
                uint32_t mx = (at->offset + eb) > groups[g].max_end ? (at->offset + eb) : groups[g].max_end;
                if (mx - mn <= at->stride) {
                    groups[g].min_off = mn;
                    groups[g].max_end = mx;
                    found = (int)g;
                    break;
                }
            }
            if (found < 0) {
                found = (int)ngroups++;
                groups[found].stride = at->stride;
                groups[found].min_off = at->offset;
                groups[found].max_end = at->offset + eb;
                groups[found].vbo_off = 0;
            }
            attr_group[a] = found;
        }
    }

    VshShaderEntry *vs = vsh_get_shader(&prog, packed11_mask);
    if (!vs || vs->verified < 0 || !vs->draw_vs)
        return 0;

    /* Upload vertex streams and bind VAO before oracle verification (if needed) or draw. */
    if (!cur_vao_is_vsh) {
        glBindVertexArray(vsh_vao);
        glBindBuffer(GL_ARRAY_BUFFER, vsh_vbo[vsh_vbo_idx]);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vsh_ebo[vsh_ebo_idx]);
        cur_vao_is_vsh = 1;
    }
    size_t inline_vbo_off = 0;
    if (batch->inline_active) {
        size_t ibytes = (size_t)batch->inline_count * 4u;
        inline_vbo_off = vsh_vbo_alloc(ibytes, batch->inline_buf);
        if (inline_vbo_off == (size_t)-1)
            return 0;
    } else {
        const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
        size_t g_bytes[16], miss_bytes = 0, total_bytes = 0;
        uint32_t g_phys[16];
        uint64_t g_hash[16];
        const uint8_t *g_src[16];
        int g_hit[16];

        for (unsigned g = 0; g < ngroups; g++) {
            size_t bytes = (size_t)(hi - lo) * groups[g].stride +
                           (size_t)(groups[g].max_end - groups[g].min_off);
            if (bytes > VSH_VBO_RING)
                return 0;
            uint32_t phys = (groups[g].min_off + lo * groups[g].stride) & 0x03FFFFFFu;
            const uint8_t *src = mem + (size_t)groups[g].min_off + (size_t)lo * groups[g].stride;
            g_bytes[g] = bytes;
            g_phys[g] = phys;
            g_src[g] = src;
            g_hit[g] = 0;
            total_bytes += (bytes + 15u) & ~(size_t)15u;
            if (bytes <= VSH_VBO_CACHE_MAX_BYTES) {
                uint64_t h = hash_bytes(src, bytes, 0);
                unsigned slot = ((phys * 2654435761u) ^ ((uint32_t)bytes * 40503u)) &
                                (VSH_VBO_CACHE_SLOTS - 1u);
                VshVboCacheEntry *c0 = &vsh_vbo_cache[slot];
                VshVboCacheEntry *c1 = &vsh_vbo_cache[slot ^ 1u];
                g_hash[g] = h;
                if (c0->ring_gen == vsh_vbo_gen && c0->addr == phys &&
                    c0->bytes == bytes && c0->hash == h) {
                    groups[g].vbo_off = c0->vbo_off;
                    g_hit[g] = 1;
                    vsh_vbo_hits++;
                } else if (c1->ring_gen == vsh_vbo_gen && c1->addr == phys &&
                           c1->bytes == bytes && c1->hash == h) {
                    groups[g].vbo_off = c1->vbo_off;
                    g_hit[g] = 1;
                    vsh_vbo_hits++;
                }
            }
            if (!g_hit[g])
                miss_bytes += (bytes + 15u) & ~(size_t)15u;
        }
        if (total_bytes > VSH_VBO_RING)
            return 0;
        if (miss_bytes > 0) {
            size_t aligned = (vsh_vbo_used + 15u) & ~(size_t)15u;
            if (aligned + miss_bytes > VSH_VBO_RING) {
                vsh_vbo_orphan();
                for (unsigned g = 0; g < ngroups; g++)
                    g_hit[g] = 0;
            }
            for (unsigned g = 0; g < ngroups; g++) {
                if (g_hit[g])
                    continue;
                size_t vbo_off = vsh_vbo_alloc_in_ring(g_bytes[g], g_src[g]);
                groups[g].vbo_off = vbo_off;
                vsh_vbo_misses++;
                if (g_bytes[g] <= VSH_VBO_CACHE_MAX_BYTES) {
                    unsigned slot = ((g_phys[g] * 2654435761u) ^ ((uint32_t)g_bytes[g] * 40503u)) &
                                    (VSH_VBO_CACHE_SLOTS - 1u);
                    VshVboCacheEntry *c0 = &vsh_vbo_cache[slot];
                    VshVboCacheEntry *c1 = &vsh_vbo_cache[slot ^ 1u];
                    VshVboCacheEntry *dst = (c0->ring_gen != vsh_vbo_gen) ? c0 :
                                            (c1->ring_gen != vsh_vbo_gen) ? c1 :
                                            ((vsh_vbo_victim++ & 1u) ? c1 : c0);
                    dst->addr = g_phys[g];
                    dst->bytes = (uint32_t)g_bytes[g];
                    dst->ring_gen = vsh_vbo_gen;
                    dst->hash = g_hash[g];
                    dst->vbo_off = vbo_off;
                }
            }
        }
    }

    for (unsigned a = 0; a < 16; a++) {
        uint16_t bit = (uint16_t)(1u << a);
        const Nv2aVshAttr *at = &batch->attr[a];
        int active = (prog.input_mask & bit) && at->size && at->stride;
        if (active) {
            if (!(vsh_enabled_attribs & bit)) {
                glEnableVertexAttribArray(a);
                vsh_enabled_attribs |= bit;
            }
            size_t off = batch->inline_active
                         ? (inline_vbo_off + at->offset)
                         : (groups[attr_group[a]].vbo_off + (at->offset - groups[attr_group[a]].min_off));
            VshAttribState *st = &vsh_attr_state[a];
            if (!st->valid || st->vbo_gen != vsh_vbo_gen || st->off != off ||
                st->stride != at->stride || st->type != at->type || st->size != at->size) {
                switch (at->type) {
                case 0:
                    glVertexAttribPointer(a, GL_BGRA, GL_UNSIGNED_BYTE, GL_TRUE,
                                          (GLsizei)at->stride, (const void *)(uintptr_t)off);
                    break;
                case 1:
                    glVertexAttribPointer(a, (GLint)at->size, GL_SHORT, GL_TRUE,
                                          (GLsizei)at->stride, (const void *)(uintptr_t)off);
                    break;
                case 2:
                    glVertexAttribPointer(a, (GLint)at->size, GL_FLOAT, GL_FALSE,
                                          (GLsizei)at->stride, (const void *)(uintptr_t)off);
                    break;
                case 4:
                    glVertexAttribPointer(a, (GLint)at->size, GL_UNSIGNED_BYTE, GL_TRUE,
                                          (GLsizei)at->stride, (const void *)(uintptr_t)off);
                    break;
                case 5:
                    glVertexAttribPointer(a, (GLint)at->size, GL_SHORT, GL_FALSE,
                                          (GLsizei)at->stride, (const void *)(uintptr_t)off);
                    break;
                case 6:
                    glVertexAttribIPointer(a, 1, GL_UNSIGNED_INT,
                                           (GLsizei)at->stride, (const void *)(uintptr_t)off);
                    break;
                default:
                    break;
                }
                st->off = off;
                st->stride = at->stride;
                st->vbo_gen = vsh_vbo_gen;
                st->type = (uint8_t)at->type;
                st->size = (uint8_t)at->size;
                st->valid = 1;
            }
        } else {
            if (vsh_enabled_attribs & bit) {
                glDisableVertexAttribArray(a);
                vsh_enabled_attribs &= (uint16_t)~bit;
            }
            if (prog.input_mask & bit) {
                if (!at->size)
                    glVertexAttrib4fv(a, batch->imm_attr[a]);
                else
                    glVertexAttrib4f(a, 0.0f, 0.0f, 0.0f, 1.0f);
            }
        }
    }

    vsh_upload_constants();

    /* First-time hardware verification oracle against vsh_run_decoded. */
    if (vs->verified == 0) {
        if (!vsh_verify_entry(vs, &prog, batch, base_vertex))
            return 0;
    }

    /* Detect Riddick's RC_EVAL_CUBE_LIGHT self-sampling pass: stage 3 is the
     * current color render target (blend=0, alpha_test=0) doing programmable
     * framebuffer blending: out.rgb = color*light*dst.a + dst.rgb,
     * out.a = texel.a*dst.a. Replacing that self-read with native hardware
     * glBlendFuncSeparate(GL_DST_ALPHA, GL_ONE, GL_ZERO, GL_SRC_ALPHA) removes
     * >97% of glTextureBarrierNV() Metal command-buffer flushes with exact math. */
    static int no_cube_blend = -1;
    static unsigned cube_blend_draws;
    if (no_cube_blend < 0)
        no_cube_blend = getenv("RECOMP_NV2A_NO_CUBE_BLEND") != NULL;
    int cube_blend = !no_cube_blend && !combiner && texture_count == 4 &&
                     write_color && !state->blend_enable && !state->alpha_test_enable &&
                     !textures[3].texture.face_stride && !textures[3].texture.palette &&
                     (textures[3].texture.color == 0x12 || textures[3].texture.color == 0x1E) &&
                     textures[3].texture.pitch == surface->pitch &&
                     (textures[3].texture.offset & 0x03FFFFFFu) == (surface->color_va & 0x03FFFFFFu);

    /* Bind the draw target before binding sampled render-target textures so
     * the previous RT is detached from COLOR_ATTACHMENT0 before it is bound as
     * a sampler texture on GL_TEXTURE2..5. */
    ColorTarget *target = use_target(surface);

    /* Upload textures and link (vsh, psh) program. */
    need_tex_barrier = 0;
    barrier_targets_mask = 0;
    used_self_rt = 0;
    unsigned upload_count = cube_blend ? 3u : texture_count;
    for (unsigned stage = 0; stage < upload_count; stage++) {
        if (combiner && (combiner->stage_mode[stage] < 1 || combiner->stage_mode[stage] > 3) &&
            combiner->stage_mode[stage] != 9 && combiner->stage_mode[stage] != 14 &&
            combiner->stage_mode[stage] != 33 && combiner->stage_mode[stage] != 34)
            continue;
        if (!upload_source_texture(&textures[stage], stage, surface, write_color))
            return 0;
    }

    int variant = (count_pixels && programs[4].id) ? 4 : 3;
    static int w_depth_enabled = -1;
    if (w_depth_enabled < 0) {
        const char *e = getenv("RECOMP_NV2A_W_DEPTH");
        if (!e)
            e = getenv("RECOMP_NV2A_W_DEPTH_EXPERIMENT");
        w_depth_enabled = !(e && e[0] == '0');
    }
    int w_depth = depth_on && state->depth_perspective && w_depth_enabled &&
                  !state->depth_float && state->depth_zeta_format == 2;
    PshShaderEntry *ps = vsh_get_psh(variant, combiner, w_depth);
    VshLinkedProgram *lp = vsh_get_linked_program(vs, ps);
    if (!lp || !lp->draw.id)
        return 0;

    /* Upload expanded triangle indices into EBO pool. */
    uint32_t tri_indices = tri_count * 3u;
    size_t ebo_bytes = (size_t)tri_indices * sizeof(uint16_t);
    if (ebo_bytes > VSH_EBO_RING)
        return 0;
    size_t ebo_off = (vsh_ebo_used + 3u) & ~(size_t)3u;
    if (ebo_off + ebo_bytes > VSH_EBO_RING) {
        if (vsh_ebo_fence[vsh_ebo_idx])
            glDeleteSync(vsh_ebo_fence[vsh_ebo_idx]);
        vsh_ebo_fence[vsh_ebo_idx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        vsh_ebo_idx = (vsh_ebo_idx + 1u) % VSH_EBO_POOL;
        if (vsh_ebo_fence[vsh_ebo_idx]) {
            glClientWaitSync(vsh_ebo_fence[vsh_ebo_idx], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ULL);
            glDeleteSync(vsh_ebo_fence[vsh_ebo_idx]);
            vsh_ebo_fence[vsh_ebo_idx] = NULL;
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, vsh_ebo[vsh_ebo_idx]);
        ebo_off = 0;
    }
    uint16_t *ib = diag_no_unsync() ? NULL :
                   (uint16_t *)glMapBufferRange(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)ebo_off,
                                                (GLsizeiptr)ebo_bytes,
                                                GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    static uint16_t *ib_tmp;
    static size_t ib_tmp_cap;
    uint16_t *dst_ib = ib;
    if (!dst_ib) {
        if (tri_indices > ib_tmp_cap) {
            uint16_t *nb = (uint16_t *)realloc(ib_tmp, ebo_bytes);
            if (!nb)
                return 0;
            ib_tmp = nb;
            ib_tmp_cap = tri_indices;
        }
        dst_ib = ib_tmp;
    }
    {
        uint32_t o = 0;
        const uint32_t *idx = batch->indices;
        switch (batch->prim) {
        case 5:
            for (uint32_t i = 0; i + 2 < n; i += 3) {
                dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
            }
            break;
        case 6:
            /* NV2A hardware triangle strips always alternate winding on odd
             * triangles so front/back face culling keeps the whole strip. */
            for (uint32_t i = 0; i + 2 < n; i++) {
                if (i & 1u) {
                    dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                } else {
                    dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                    dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                }
            }
            break;
        case 7: case 10:
            for (uint32_t i = 1; i + 1 < n; i++) {
                dst_ib[o++] = (uint16_t)(idx[0] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
            }
            break;
        case 8:
            for (uint32_t i = 0; i + 3 < n; i += 4) {
                dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 3] - base_vertex);
            }
            break;
        case 9:
            for (uint32_t i = 0; i + 3 < n; i += 2) {
                dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 1] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 3] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 3] - base_vertex);
                dst_ib[o++] = (uint16_t)(idx[i + 2] - base_vertex);
            }
            break;
        }
    }
    if (ib)
        glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER);
    else
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)ebo_off, (GLsizeiptr)ebo_bytes, dst_ib);
    vsh_ebo_used = ebo_off + ebo_bytes;

    /* Seed/validate draw color & depth/stencil targets (identical to draw_resident). */
    Rect draw = {state->clip_x, state->clip_y, width, height};
    if (write_color) {
        Rect uploads[4];
        unsigned nu = missing_rectangles(draw, target->has_valid ? &target->valid : NULL, uploads);
        if (nu) {
            const uint8_t *base = (const uint8_t *)((uintptr_t)xbox_GetMemoryOffset() +
                                                    surface->color_va);
            glBindTexture(GL_TEXTURE_2D, target->tex);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, surface->pitch / 4);
            for (unsigned i = 0; i < nu; i++) {
                Rect u = uploads[i];
                glTexSubImage2D(GL_TEXTURE_2D, 0, u.left, u.bottom, u.right - u.left,
                                u.top - u.bottom, GL_RGBA, GL_UNSIGNED_BYTE,
                                base + (size_t)u.bottom * surface->pitch + (size_t)u.left * 4);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        }
        if (target->has_valid)
            rect_union(&target->valid, draw);
        else
            target->valid = draw;
        target->has_valid = 1;
    }
    enter_resident_state();
    uint8_t *stencil = state->zeta_stencil ? state->zeta_stencil : state->stencil_pixels;
    DepthTarget *dt = NULL;
    if (depth_on || stencil_on) {
        take_over_from_old_path(depth, stencil);
        dt = use_depth_target(depth, stencil);
        cover_depth(dt, draw);
    }
    apply_resident_ds_state(depth_on, stencil_on, state);
    apply_resident_cull_state(state);

    /* Program uniforms. Keep surface_size at the target's full viewport so
     * multi-pass GL_EQUAL draws with narrower clip rects clip identically. */
    unsigned vp_w = target->tex_w, vp_h = target->tex_h;
    struct DrawProgram *program = &lp->draw;
    use_program(program->id);
    if (program->width != vp_w || program->height != vp_h) {
        glUniform2f(program->surface_size, (float)vp_w, (float)vp_h);
        glUniform1f(program->ui_x, 1.0f);
        program->width = vp_w;
        program->height = vp_h;
    }
    const GLint values[DRAW_UNIFORMS] = {
        [DRAW_TEXTURES] = cube_blend ? 5 : (GLint)texture_count, [DRAW_DEPTH_FUNC] = 0,
        [DRAW_DEPTH_WRITE] = 0, [DRAW_COUNT] = count_pixels,
        [DRAW_ALPHA_FUNC] = state->alpha_test_enable && state->alpha_func <= 0x207
                            ? (GLint)state->alpha_func : 0,
        [DRAW_ALPHA_REF] = (GLint)(state->alpha_ref & 255),
        [DRAW_STENCIL_FUNC] = 0, [DRAW_STENCIL_REF] = 0, [DRAW_STENCIL_MASK] = 0,
        [DRAW_STENCIL_WRITE_MASK] = 0, [DRAW_STENCIL_FAIL] = 0,
        [DRAW_STENCIL_ZFAIL] = 0, [DRAW_STENCIL_ZPASS] = 0, [DRAW_STENCIL_RESIDENT] = 0,
    };
    for (unsigned i = 0; i < DRAW_UNIFORMS; i++) {
        if (program->locations[i] >= 0 && program->values[i] != values[i]) {
            glUniform1i(program->locations[i], values[i]);
            program->values[i] = values[i];
        }
    }
    if (combiner) {
        float c0[8][4], c1[8][4], fin[2][4];
        for (unsigned i = 0; i < 8; i++) {
            unpack_rgba(combiner->rc.factor0[i], c0[i]);
            unpack_rgba(combiner->rc.factor1[i], c1[i]);
        }
        unpack_rgba(combiner->rc.final_c0, fin[0]);
        unpack_rgba(combiner->rc.final_c1, fin[1]);
        if (!lp->uniforms_set || memcmp(c0, lp->last_c0, sizeof c0)) {
            if (lp->c0 >= 0) glUniform4fv(lp->c0, 8, &c0[0][0]);
            memcpy(lp->last_c0, c0, sizeof c0);
        }
        if (!lp->uniforms_set || memcmp(c1, lp->last_c1, sizeof c1)) {
            if (lp->c1 >= 0) glUniform4fv(lp->c1, 8, &c1[0][0]);
            memcpy(lp->last_c1, c1, sizeof c1);
        }
        if (!lp->uniforms_set || memcmp(fin, lp->last_final, sizeof fin)) {
            if (lp->final_c0 >= 0) glUniform4fv(lp->final_c0, 1, fin[0]);
            if (lp->final_c1 >= 0) glUniform4fv(lp->final_c1, 1, fin[1]);
            memcpy(lp->last_final, fin, sizeof fin);
        }
        if (!lp->uniforms_set || memcmp(combiner->fog_color, lp->last_fog, sizeof lp->last_fog)) {
            if (lp->fog_color >= 0) glUniform4fv(lp->fog_color, 1, combiner->fog_color);
            memcpy(lp->last_fog, combiner->fog_color, sizeof lp->last_fog);
        }
        if (!lp->uniforms_set || memcmp(combiner->tex_scale, lp->last_scale, sizeof lp->last_scale)) {
            if (lp->tex_scale >= 0) glUniform2fv(lp->tex_scale, 4, &combiner->tex_scale[0][0]);
            memcpy(lp->last_scale, combiner->tex_scale, sizeof lp->last_scale);
        }
        if (combiner->border_mask && lp->border_color >= 0 &&
            (!lp->uniforms_set || memcmp(combiner->border_color, lp->last_border, sizeof lp->last_border))) {
            glUniform4fv(lp->border_color, 4, &combiner->border_color[0][0]);
            memcpy(lp->last_border, combiner->border_color, sizeof lp->last_border);
        }
        lp->uniforms_set = 1;
    }

    {
        float aa[2] = {batch->aa_sx, batch->aa_sy};
        float ts[4][2];
        int cube2 = (!combiner && texture_count == 4) ? 1 : 0;
        for (unsigned st = 0; st < 4; st++) {
            ts[st][0] = batch->tex_u_scale[st];
            ts[st][1] = batch->tex_v_scale[st];
        }
        if (lp->aa_scale >= 0 &&
            (!lp->vsh_uniforms_set || aa[0] != lp->last_aa[0] || aa[1] != lp->last_aa[1])) {
            glUniform2f(lp->aa_scale, aa[0], aa[1]);
            lp->last_aa[0] = aa[0]; lp->last_aa[1] = aa[1];
        }
        if (lp->clip_z_offset >= 0 &&
            (!lp->vsh_uniforms_set || batch->clip_near_z != lp->last_clip_z)) {
            glUniform1f(lp->clip_z_offset, batch->clip_near_z);
            lp->last_clip_z = batch->clip_near_z;
        }
        if (lp->clip_near_z >= 0 &&
            (!lp->vsh_uniforms_set || batch->clip_near_z_enable != lp->last_clip_en)) {
            glUniform1i(lp->clip_near_z, batch->clip_near_z_enable);
            lp->last_clip_en = batch->clip_near_z_enable;
        }
        if (lp->fog_enable >= 0 &&
            (!lp->vsh_uniforms_set || batch->fog_enable != lp->last_fog_en)) {
            glUniform1i(lp->fog_enable, batch->fog_enable);
            lp->last_fog_en = batch->fog_enable;
        }
        if (lp->fog_mode >= 0 &&
            (!lp->vsh_uniforms_set || (GLint)batch->fog_mode != lp->last_fog_mode)) {
            glUniform1i(lp->fog_mode, (GLint)batch->fog_mode);
            lp->last_fog_mode = (GLint)batch->fog_mode;
        }
        if (lp->fog_param >= 0 &&
            (!lp->vsh_uniforms_set ||
             batch->fog_param[0] != lp->last_fog_param[0] ||
             batch->fog_param[1] != lp->last_fog_param[1])) {
            glUniform2f(lp->fog_param, batch->fog_param[0], batch->fog_param[1]);
            lp->last_fog_param[0] = batch->fog_param[0];
            lp->last_fog_param[1] = batch->fog_param[1];
        }
        if (lp->vsh_tex_scale >= 0 &&
            (!lp->vsh_uniforms_set || memcmp(ts, lp->last_vsh_scale, sizeof ts))) {
            glUniform2fv(lp->vsh_tex_scale, 4, &ts[0][0]);
            memcpy(lp->last_vsh_scale, ts, sizeof ts);
        }
        if (lp->cube_stage2 >= 0 &&
            (!lp->vsh_uniforms_set || cube2 != lp->last_cube2)) {
            glUniform1i(lp->cube_stage2, cube2);
            lp->last_cube2 = cube2;
        }
        lp->vsh_uniforms_set = 1;
    }

    if (w_depth && lp->w_depth_params >= 0) {
        float params[4] = {state->depth_min, state->depth_max,
                           state->depth_offset_fill ? state->depth_offset_factor : 0.0f,
                           state->depth_offset_fill ? state->depth_offset_bias : 0.0f};
        if (!lp->w_depth_uniforms_set || memcmp(params, lp->last_w_depth_params, sizeof params)) {
            glUniform4fv(lp->w_depth_params, 1, params);
            memcpy(lp->last_w_depth_params, params, sizeof params);
        }
        if (lp->w_depth_cull >= 0 &&
            (!lp->w_depth_uniforms_set || (int)state->depth_clip_cull != lp->last_w_depth_cull)) {
            glUniform1i(lp->w_depth_cull, state->depth_clip_cull != 0);
            lp->last_w_depth_cull = state->depth_clip_cull != 0;
        }
        lp->w_depth_uniforms_set = 1;
    }
    set_color_mask(state->color_mask);
    if (cube_blend) {
        set_blend_sep(1, GL_DST_ALPHA, GL_ONE, GL_ZERO, GL_SRC_ALPHA);
        cube_blend_draws++;
    } else {
        set_blend(write_color && state->blend_enable, state->blend_src, state->blend_dst);
    }

    if (count_pixels)
        vis_query_begin();
    else
        vis_query_pause();

    set_scissor_clip(state->clip_x, state->clip_y, width, height, vp_w, vp_h);

    if (!cur_clip_dist_on) {
        glEnable(GL_CLIP_DISTANCE0);
        glEnable(GL_CLIP_DISTANCE1);
        cur_clip_dist_on = 1;
    }
    if (need_tex_barrier) {
        static int barrier_diag = -1;
        static unsigned barrier_logged;
        if (barrier_diag < 0)
            barrier_diag = getenv("RECOMP_NV2A_BARRIER_DIAG") != NULL;
        if (barrier_diag && resident_draws > 200000 && barrier_logged < 40) {
            barrier_logged++;
            fprintf(stderr,
                    "[BARRIER #%u] draw=%u surf=%08X %ux%u tc=%u gen=%d blend=%u(%X,%X) "
                    "mask=%08X z=%u/%X/w%u s=%u/%X/wm%02X st0..3=%08X,%08X,%08X,%08X "
                    "modes=%u,%u,%u,%u\n",
                    barrier_logged, resident_draws, surface->color_va, width, height,
                    texture_count, combiner != NULL, state->blend_enable,
                    state->blend_src, state->blend_dst, state->color_mask,
                    state->depth_test_enable, state->depth_func, state->depth_write,
                    state->stencil_enable, state->stencil_func, state->stencil_write_mask & 255,
                    texture_count > 0 ? textures[0].texture.offset : 0u,
                    texture_count > 1 ? textures[1].texture.offset : 0u,
                    texture_count > 2 ? textures[2].texture.offset : 0u,
                    texture_count > 3 ? textures[3].texture.offset : 0u,
                    combiner ? combiner->stage_mode[0] : 0u,
                    combiner ? combiner->stage_mode[1] : 0u,
                    combiner ? combiner->stage_mode[2] : 0u,
                    combiner ? combiner->stage_mode[3] : 0u);
        }
        if (want_finish_sync())
            glFinish();
        glTextureBarrierNV();
        for (unsigned k = 0; k < COLOR_TARGETS; k++)
            if (barrier_targets_mask & (1u << k))
                color_targets[k].needs_barrier = 0;
        target->needs_barrier = 0;
        barrier_targets_mask = 0;
        need_tex_barrier = 0;
    }
    if (diag_finish_phase()) {
        static int last_phase = -1;
        int phase = (state->color_mask == 0) ? 0 :
                    ((state->color_mask & 0x00FFFFFFu) == 0 ? 1 : 2);
        if (last_phase >= 0 && phase != last_phase)
            glFinish();
        last_phase = phase;
    } else if (diag_finish_stencil()) {
        static int last_sw = 0;
        int sw = stencil_on && (state->stencil_write_mask & 255u) != 0;
        if (last_sw && !sw)
            glFinish();
        last_sw = sw;
    } else if (diag_finish_state()) {
        static uint32_t last_cm = 0xFFFFFFFFu, last_swm = 0xFFFFFFFFu;
        static int last_sen = -1;
        uint32_t swm = stencil_on ? (state->stencil_write_mask & 255u) : 0u;
        if (last_cm != state->color_mask || last_swm != swm || last_sen != stencil_on) {
            glFinish();
            last_cm = state->color_mask;
            last_swm = swm;
            last_sen = stencil_on;
        }
    }
    glDrawElements(GL_TRIANGLES, (GLsizei)tri_indices, GL_UNSIGNED_SHORT, (const void *)(uintptr_t)ebo_off);
    if (diag_finish_639() && width == 639 && height == 479)
        glFinish();

    if (count_pixels) {
        if (++visibility_submitted % 1024 == 0 && gl_stats_verbose())
            fprintf(stderr, "[NV2A GL] visibility batches=%u maps=%u\n",
                    visibility_submitted, visibility_collections);
        *passed_pixels = 0;
    }
    if (write_color) {
        mark_target_dirty(target, draw);
        if (!used_self_rt)
            target->needs_barrier = 1;
        target->serial++;
        pending_color.draws++;
    }
    if (dt && (state->depth_write || (stencil_on && (state->stencil_write_mask & 255))))
        dirty_depth(dt, draw);
    vsh_draws_ok++;
    if (++resident_draws % 8192 == 0 && gl_stats_verbose())
        fprintf(stderr, "[NV2A GL] resident draws=%u vsh=%u cube_blend=%u declined=%u depth exports=%u seeds=%u "
                        "(vsh ok=%u fail=%u prog=%u sparse=%u attr=%u vbo=%llu/%llu)\n",
                resident_draws, vsh_draws_ok, cube_blend_draws, resident_declined, depth_exports, depth_seeds,
                vsh_verified_ok, vsh_verified_fail, vsh_skip_prog, vsh_skip_sparse, vsh_skip_bad_attr,
                (unsigned long long)vsh_vbo_hits, (unsigned long long)(vsh_vbo_hits + vsh_vbo_misses));
    return 1;
}

#else

int nv2a_gl_draw_vsh(const Nv2aSurface *surface, const Nv2aGpuVshBatch *batch,
                     const Nv2aAccelTexture *textures, unsigned texture_count,
                     const Nv2aRenderState *state,
                     float *depth, uint32_t depth_stride, uint32_t *passed_pixels)
{
    (void)surface; (void)batch; (void)textures; (void)texture_count;
    (void)state; (void)depth; (void)depth_stride; (void)passed_pixels;
    return 0;
}

#endif
