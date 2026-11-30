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

#define METAL_MAX_UI_RECTS 32

typedef struct {
    float min_x, min_y, max_x, max_y; /* normalized [0..1] guest UV bounds */
} MetalUiRect;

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

/* Pop a crisp native-4K toast notification banner (auto-fades after ~2.5s)
 * and/or force a refresh of the F10 Live Settings & Controls HUD. */
void metal_present_show_toast(const char *msg);
void metal_present_notify_osd_dirty(void);

/* Toggle macOS XDR / EDR RGBA16Float Extended Linear sRGB output on the live
 * CAMetalLayer (must be called on the main thread). Returns 1 if HDR active. */
int  metal_present_set_hdr_display(int enabled);
int  metal_present_hdr_display_active(void);

/* Record hardware Metal scene GPU duration (microseconds) from nv2a_metal.mm's
 * command-buffer completion handler for RECOMP_PRESENT_FPS_LOG=1 diagnostics. */
void metal_present_record_scene_gpu_us(uint64_t us);

#ifdef __cplusplus
}
#endif

#ifdef __OBJC__
#import <Metal/Metal.h>

/* Share a single MTLDevice + MTLCommandQueue between nv2a_metal.mm and metal_present.mm
 * so scene rendering and MetalFX/CAS presentation serialize on one queue. */
void metal_present_get_shared_device_queue(id<MTLDevice> *dev_out, id<MTLCommandQueue> *queue_out);
void metal_present_set_shared_device_queue(id<MTLDevice> dev, id<MTLCommandQueue> queue);

/* Publish a completed scene texture (and optional RT shadow mask + 2D UI rect
 * protection list) from the NV2A executor thread without blocking. */
void metal_present_publish_texture(id<MTLDevice> device,
                                   id<MTLCommandQueue> queue,
                                   id<MTLTexture> color_tex,
                                   id<MTLTexture> rt_shadow_mask,
                                   id<MTLTexture> rt_reference_mask,
                                   id<MTLBuffer> color_marker,
                                   uint32_t src_w, uint32_t src_h,
                                   int is_hdr,
                                   const MetalUiRect *ui_rects,
                                   uint32_t ui_rect_count);
#endif

#endif /* METAL_PRESENT_H */
