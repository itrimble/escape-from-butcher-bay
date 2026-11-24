/* Direct CAMetalLayer low-latency presenter (dedicated presenter thread +
 * late-latching + configurable 2- or 3-drawable swapchain) with
 * MTLFXSpatialScaler (4K), Contrast Adaptive Sharpening (CAS), GPU gamma lift,
 * and optional RT shadow mask compositing. */
#ifndef METAL_PRESENT_H
#define METAL_PRESENT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize the direct CAMetalLayer presenter on the host SDL window's layer.
 * Called on the main thread from fb_present_sdl.c's Metal host hook.
 * Returns 1 on success, 0 to fall back to SDL_Renderer. */
int  metal_present_attach_layer(void *ca_metal_layer, int drawable_w, int drawable_h,
                                float backing_scale, int vsync);

/* Called on window resize / backing scale change on the main thread. */
void metal_present_resize(int drawable_w, int drawable_h, float backing_scale);

/* Tear down layer association on window close. */
void metal_present_detach(void);

/* True when a live CAMetalLayer is attached and direct GPU presentation is active. */
int  metal_present_is_active(void);

/* Query presentation counters for the window title bar and FPS logger. */
void metal_present_get_stats(uint64_t *presented_out, uint64_t *fresh_out);

/* Called from main thread's event loop to present the newest published GPU
 * texture if one is ready (or on window expose/resize). Returns 1 if a frame
 * was presented. */
int  metal_present_tick(int force_redraw);

#ifdef __cplusplus
}
#endif

#ifdef __OBJC__
#import <Metal/Metal.h>

/* Share a single MTLDevice + MTLCommandQueue between nv2a_metal.mm and metal_present.mm
 * so scene rendering and MetalFX/CAS presentation serialize on one queue. */
void metal_present_get_shared_device_queue(id<MTLDevice> *dev_out, id<MTLCommandQueue> *queue_out);
void metal_present_set_shared_device_queue(id<MTLDevice> dev, id<MTLCommandQueue> queue);

/* Publish a completed scene texture (and optional resolved depth + RT shadow mask)
 * from the NV2A executor thread without blocking. The command buffer encoding the
 * scene work must already be committed (or scheduled) on the shared MTLCommandQueue. */
void metal_present_publish_texture(id<MTLDevice> device,
                                   id<MTLCommandQueue> queue,
                                   id<MTLTexture> color_tex,
                                   id<MTLTexture> rt_shadow_mask,
                                   uint32_t src_w, uint32_t src_h,
                                   int is_hdr);
#endif

#endif /* METAL_PRESENT_H */
