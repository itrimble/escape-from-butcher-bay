/* Procedural HD PlayStation & Computer (PC) button glyphs, Controls screen
 * diagrams (GUI_Controller01), and Native-4K CoreGraphics OSD/Toast renderer
 * for Escape from Butcher Bay (macOS Metal backend). */
#ifndef NV2A_GLYPHS_H
#define NV2A_GLYPHS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Match XBOX_GLYPH_* constants in xinput_xbox.h without pulling Win32 compat
 * headers (BOOL/GetCurrentThread) into Cocoa Objective-C++ translation units. */
#ifndef XBOX_GLYPH_XBOX
#define XBOX_GLYPH_XBOX 0
#define XBOX_GLYPH_PS   1
#define XBOX_GLYPH_PC   2
#endif

typedef enum {
    NV2A_GLYPH_NONE         = 0,
    NV2A_GLYPH_BTN_A        = 1, /* GUI_Button_A_32 (32x32 BC3) */
    NV2A_GLYPH_BTN_B        = 2, /* GUI_Button_B_32 (32x32 BC3) */
    NV2A_GLYPH_BTN_X        = 3, /* GUI_Button_X_32 (32x32 BC3) */
    NV2A_GLYPH_BTN_Y        = 4, /* GUI_Button_Y_32 (32x32 BC3) */
    NV2A_GLYPH_CONTROLLER01 = 5, /* GUI_Controller01 (1024x512 BC3) */
    NV2A_GLYPH_COUNT        = 6
} Nv2aGlyphId;

/* Match an NV2A guest texture by its mip-0 FNV-1a content hash & metadata. */
Nv2aGlyphId nv2a_glyphs_match(uint64_t content_hash, uint32_t width,
                              uint32_t height, uint32_t color_fmt);

/* Resolve active glyph family (XBOX_GLYPH_XBOX / XBOX_GLYPH_PS / XBOX_GLYPH_PC),
 * honoring manual override (F12 / RECOMP_GLYPHS) or automatic live detection. */
int nv2a_glyphs_resolved_style(void);

/* Human-readable name for a glyph style (0=Xbox, 1=PlayStation, 2=Computer). */
const char *nv2a_glyphs_style_name(int style);

/* Dump all rendered PlayStation and Computer glyphs + GUI_Controller01 diagrams
 * as PNG files into `out_dir` for offline visual verification (--dump-glyphs). */
int nv2a_glyphs_dump_pngs(const char *out_dir);

#ifdef __cplusplus
}
#endif

#ifdef __OBJC__
#import <Metal/Metal.h>
#include "warp_hotkeys.h"

/* Return a cached, mipmapped HD Metal texture replacing the guest glyph for
 * `style` (XBOX_GLYPH_PS or XBOX_GLYPH_PC), or nil for XBOX_GLYPH_XBOX. */
id<MTLTexture> nv2a_glyphs_get_texture(id<MTLDevice> device,
                                       id<MTLCommandQueue> queue,
                                       Nv2aGlyphId glyph_id,
                                       int style);

/* Render (or update) the Native-4K CoreGraphics OSD + Level Select + Toast Banner
 * overlay texture. Pass `toast_text` (or NULL/empty), `show_panel` (F10 panel),
 * and `warp_ui` (F2 interactive Level Select state). */
id<MTLTexture> nv2a_glyphs_render_osd(id<MTLDevice> device,
                                      uint32_t tex_w, uint32_t tex_h,
                                      int show_panel,
                                      const EfbbWarpUiSnapshot *warp_ui,
                                      const char *toast_text,
                                      float toast_alpha,
                                      int active_glyph_style,
                                      int mkb_captured,
                                      const char *controller_name,
                                      double present_fps);
#endif

#endif /* NV2A_GLYPHS_H */
