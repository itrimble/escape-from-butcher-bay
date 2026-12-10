/* Procedural HD PlayStation & Computer (PC) button glyphs, Controls screen
 * diagrams (GUI_Controller01), and Native-4K CoreGraphics OSD/Toast renderer.
 *
 * Uses macOS CoreGraphics + CoreText to generate razor-sharp, mipmapped HD
 * textures styled to match Starbreeze's Butcher Bay industrial UI aesthetic:
 *   - 128x128 HD button prompts replacing 32x32 Xbox GUI_Button_{A,B,X,Y}_32
 *   - 1024x512 DualShock / PlayStation controller diagram & Computer Keyboard +
 *     Mouse diagram replacing GUI_Controller01, aligned pixel-perfect to all 15
 *     CubeWnd.xcr localized action label boxes.
 *   - Crisp Native-4K CoreGraphics Toast Banner & F10 Settings/Controls HUD. */
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#import <Metal/Metal.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "nv2a_glyphs.h"
#include "nv2a_render_config.h"
#include "mod_manager.h"
#include "mod_manager_draw.h"

extern "C" int xbox_InputActiveGlyphStyle(void);

/* Bit-exact mip-0 FNV-1a hashes from game_files/Content/GUI.xtc
 * matching hash_bytes(source, bytes, 0) in src/nv2a_metal.mm. */
static const uint64_t kHashBtnA         = 0x84e36b39eca09b5full; /* GUI_Button_A_32 */
static const uint64_t kHashBtnB         = 0x019d7efa3e89e12bull; /* GUI_Button_B_32 */
static const uint64_t kHashBtnX         = 0x50b8192c76a58c9bull; /* GUI_Button_X_32 */
static const uint64_t kHashBtnY         = 0x86531afa3f9db02cull; /* GUI_Button_Y_32 */
static const uint64_t kHashController01 = 0x175b20c98aa894ffull; /* GUI_Controller01 */

Nv2aGlyphId nv2a_glyphs_match(uint64_t content_hash, uint32_t width,
                              uint32_t height, uint32_t color_fmt)
{
    if (color_fmt != 0x0Fu)
        return NV2A_GLYPH_NONE;
    if (width == 32u && height == 32u) {
        if (content_hash == kHashBtnA) return NV2A_GLYPH_BTN_A;
        if (content_hash == kHashBtnB) return NV2A_GLYPH_BTN_B;
        if (content_hash == kHashBtnX) return NV2A_GLYPH_BTN_X;
        if (content_hash == kHashBtnY) return NV2A_GLYPH_BTN_Y;
    } else if (width == 1024u && height == 512u && content_hash == kHashController01) {
        return NV2A_GLYPH_CONTROLLER01;
    }
    return NV2A_GLYPH_NONE;
}

int nv2a_glyphs_resolved_style(void)
{
    const Nv2aRenderConfig *cfg = nv2a_render_config_get();
    if (cfg->glyph_style >= 0 && cfg->glyph_style <= 2)
        return cfg->glyph_style;
    return xbox_InputActiveGlyphStyle();
}

const char *nv2a_glyphs_style_name(int style)
{
    switch (style) {
    case XBOX_GLYPH_PS:   return "PlayStation";
    case XBOX_GLYPH_PC:   return "Computer (PC)";
    case XBOX_GLYPH_XBOX: return "Xbox";
    default:              return "Auto";
    }
}

/* ── CoreGraphics Drawing Helpers (Top-Down Coordinate System) ── */

static CGContextRef create_bgra_context(uint32_t w, uint32_t h, uint8_t **pixels_out)
{
    size_t row_bytes = (size_t)w * 4u;
    uint8_t *buf = (uint8_t *)calloc(1, row_bytes * h);
    if (!buf)
        return NULL;
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGBitmapInfo info = (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little;
    CGContextRef ctx = CGBitmapContextCreate(buf, w, h, 8, row_bytes, cs, info);
    CGColorSpaceRelease(cs);
    if (!ctx) {
        free(buf);
        return NULL;
    }
    CGContextSetAllowsAntialiasing(ctx, true);
    CGContextSetShouldAntialias(ctx, true);
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    /* Flip Y so (0, 0) is top-left matching NV2A/Metal texture UV coordinates. */
    CGContextTranslateCTM(ctx, 0.0, (CGFloat)h);
    CGContextScaleCTM(ctx, 1.0, -1.0);
    *pixels_out = buf;
    return ctx;
}

static void add_rounded_rect(CGContextRef ctx, CGRect r, CGFloat rad)
{
    if (rad > r.size.width * 0.5) rad = r.size.width * 0.5;
    if (rad > r.size.height * 0.5) rad = r.size.height * 0.5;
    CGFloat x0 = r.origin.x, y0 = r.origin.y;
    CGFloat x1 = x0 + r.size.width, y1 = y0 + r.size.height;
    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, x0 + rad, y0);
    CGContextAddLineToPoint(ctx, x1 - rad, y0);
    CGContextAddArcToPoint(ctx, x1, y0, x1, y0 + rad, rad);
    CGContextAddLineToPoint(ctx, x1, y1 - rad);
    CGContextAddArcToPoint(ctx, x1, y1, x1 - rad, y1, rad);
    CGContextAddLineToPoint(ctx, x0 + rad, y1);
    CGContextAddArcToPoint(ctx, x0, y1, x0, y1 - rad, rad);
    CGContextAddLineToPoint(ctx, x0, y0 + rad);
    CGContextAddArcToPoint(ctx, x0, y0, x0 + rad, y0, rad);
    CGContextClosePath(ctx);
}

/* Draw UTF-8 text centered or left-aligned inside a top-down box using CoreText. */
static void draw_ct_text(CGContextRef ctx, const char *utf8, CGFloat x, CGFloat y,
                         CGFloat w, CGFloat h, CGFloat font_size, int bold,
                         int center_x, CGFloat r, CGFloat g, CGFloat b, CGFloat a)
{
    if (!utf8 || !*utf8)
        return;
    @autoreleasepool {
        NSString *str = [NSString stringWithUTF8String:utf8];
        if (!str)
            return;
        NSFont *nsfont = bold
            ? [NSFont systemFontOfSize:font_size weight:NSFontWeightBold]
            : [NSFont systemFontOfSize:font_size weight:NSFontWeightMedium];
        CGColorRef col = CGColorCreateGenericRGB(r, g, b, a);
        NSDictionary *attrs = @{
            (id)kCTFontAttributeName: nsfont,
            (id)kCTForegroundColorAttributeName: (__bridge id)col,
        };
        NSAttributedString *attrStr = [[NSAttributedString alloc] initWithString:str attributes:attrs];
        CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attrStr);
        CGFloat ascent = 0, descent = 0, leading = 0;
        double tw = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);

        CGFloat draw_x = center_x ? (x + (w - (CGFloat)tw) * 0.5) : x;
        /* Baseline in flipped top-down coordinates: vertical center + half cap height. */
        CGFloat baseline_y = y + h * 0.5 + (ascent - descent) * 0.42;

        CGContextSaveGState(ctx);
        CGContextTranslateCTM(ctx, draw_x, baseline_y);
        CGContextScaleCTM(ctx, 1.0, -1.0); /* Unflip for CoreText */
        CGContextSetTextPosition(ctx, 0.0, 0.0);
        CTLineDraw(line, ctx);
        CGContextRestoreGState(ctx);

        CFRelease(line);
        CGColorRelease(col);
    }
}

/* Draw a crisp PlayStation face symbol (Cross / Circle / Square / Triangle) centered at (cx, cy). */
static void draw_ps_symbol(CGContextRef ctx, int which_btn, CGFloat cx, CGFloat cy,
                           CGFloat rad, CGFloat stroke_w)
{
    CGContextSaveGState(ctx);
    CGContextSetLineCap(ctx, kCGLineCapRound);
    CGContextSetLineJoin(ctx, kCGLineJoinRound);
    CGContextSetLineWidth(ctx, stroke_w);

    if (which_btn == NV2A_GLYPH_BTN_A) {
        /* PlayStation Cross (Blue #5CB3FF) */
        CGContextSetRGBStrokeColor(ctx, 0.38, 0.72, 1.00, 1.0);
        CGFloat d = rad * 0.72;
        CGContextBeginPath(ctx);
        CGContextMoveToPoint(ctx, cx - d, cy - d);
        CGContextAddLineToPoint(ctx, cx + d, cy + d);
        CGContextMoveToPoint(ctx, cx + d, cy - d);
        CGContextAddLineToPoint(ctx, cx - d, cy + d);
        CGContextStrokePath(ctx);
    } else if (which_btn == NV2A_GLYPH_BTN_B) {
        /* PlayStation Circle (Coral Red #FF6666) */
        CGContextSetRGBStrokeColor(ctx, 1.00, 0.40, 0.40, 1.0);
        CGFloat r = rad * 0.78;
        CGContextStrokeEllipseInRect(ctx, CGRectMake(cx - r, cy - r, r * 2.0, r * 2.0));
    } else if (which_btn == NV2A_GLYPH_BTN_X) {
        /* PlayStation Square (Rose Pink #F285C8) */
        CGContextSetRGBStrokeColor(ctx, 0.95, 0.52, 0.80, 1.0);
        CGFloat s = rad * 0.72;
        add_rounded_rect(ctx, CGRectMake(cx - s, cy - s, s * 2.0, s * 2.0), stroke_w * 0.35);
        CGContextStrokePath(ctx);
    } else if (which_btn == NV2A_GLYPH_BTN_Y) {
        /* PlayStation Triangle (Emerald Teal #42E3A8) */
        CGContextSetRGBStrokeColor(ctx, 0.27, 0.90, 0.67, 1.0);
        CGFloat top_y = cy - rad * 0.80;
        CGFloat bot_y = cy + rad * 0.66;
        CGFloat half_w = rad * 0.84;
        CGContextBeginPath(ctx);
        CGContextMoveToPoint(ctx, cx, top_y);
        CGContextAddLineToPoint(ctx, cx + half_w, bot_y);
        CGContextAddLineToPoint(ctx, cx - half_w, bot_y);
        CGContextClosePath(ctx);
        CGContextStrokePath(ctx);
    }
    CGContextRestoreGState(ctx);
}

/* ── 128x128 HD Button Prompts (PlayStation & Computer PC) ── */

static void render_ps_button(CGContextRef ctx, int which_btn, uint32_t size)
{
    CGFloat s = (CGFloat)size;
    CGFloat cx = s * 0.5, cy = s * 0.5;
    CGFloat outer_r = s * 0.44;

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();

    /* Subtle drop shadow */
    CGContextSaveGState(ctx);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.55);
    CGContextFillEllipseInRect(ctx, CGRectMake(cx - outer_r - 1.0, cy - outer_r + 3.0,
                                               outer_r * 2.0 + 2.0, outer_r * 2.0 + 2.0));
    CGContextRestoreGState(ctx);

    /* Metallic outer bezel */
    CGContextSaveGState(ctx);
    CGContextAddEllipseInRect(ctx, CGRectMake(cx - outer_r, cy - outer_r, outer_r * 2.0, outer_r * 2.0));
    CGContextClip(ctx);
    CGFloat rim_cols[] = {
        0.52, 0.58, 0.64, 1.0,
        0.16, 0.19, 0.23, 1.0,
        0.07, 0.08, 0.10, 1.0
    };
    CGFloat rim_locs[] = { 0.0, 0.55, 1.0 };
    CGGradientRef rim_g = CGGradientCreateWithColorComponents(cs, rim_cols, rim_locs, 3);
    CGContextDrawLinearGradient(ctx, rim_g, CGPointMake(cx, cy - outer_r), CGPointMake(cx, cy + outer_r), 0);
    CGGradientRelease(rim_g);
    CGContextRestoreGState(ctx);

    /* Dark obsidian concave dome */
    CGFloat inner_r = outer_r * 0.87;
    CGContextSaveGState(ctx);
    CGContextAddEllipseInRect(ctx, CGRectMake(cx - inner_r, cy - inner_r, inner_r * 2.0, inner_r * 2.0));
    CGContextClip(ctx);
    CGFloat dome_cols[] = {
        0.24, 0.27, 0.32, 1.0,
        0.10, 0.12, 0.15, 1.0,
        0.04, 0.05, 0.07, 1.0
    };
    CGFloat dome_locs[] = { 0.0, 0.55, 1.0 };
    CGGradientRef dome_g = CGGradientCreateWithColorComponents(cs, dome_cols, dome_locs, 3);
    CGContextDrawRadialGradient(ctx, dome_g,
                                CGPointMake(cx - inner_r * 0.22, cy - inner_r * 0.28), inner_r * 0.06,
                                CGPointMake(cx, cy), inner_r * 1.08,
                                kCGGradientDrawsAfterEndLocation);
    CGGradientRelease(dome_g);
    CGContextRestoreGState(ctx);

    /* Thin specular rim stroke */
    CGContextSetRGBStrokeColor(ctx, 0.62, 0.70, 0.78, 0.45);
    CGContextSetLineWidth(ctx, s * 0.018);
    CGContextStrokeEllipseInRect(ctx, CGRectMake(cx - inner_r, cy - inner_r, inner_r * 2.0, inner_r * 2.0));

    /* Luminous PlayStation geometry with soft outer glow */
    CGContextSaveGState(ctx);
    CGColorRef glow_col = CGColorCreateGenericRGB(0.25, 0.55, 0.85, 0.45);
    CGContextSetShadowWithColor(ctx, CGSizeMake(0, 0), s * 0.06, glow_col);
    draw_ps_symbol(ctx, which_btn, cx, cy, inner_r * 0.64, s * 0.078);
    CGColorRelease(glow_col);
    CGContextRestoreGState(ctx);
    draw_ps_symbol(ctx, which_btn, cx, cy, inner_r * 0.64, s * 0.072);

    CGColorSpaceRelease(cs);
}

static void render_pc_button(CGContextRef ctx, int which_btn, uint32_t size)
{
    CGFloat s = (CGFloat)size;
    CGFloat pad = s * 0.08;
    CGRect outer = CGRectMake(pad, pad, s - pad * 2.0, s - pad * 2.0);
    CGRect top = CGRectMake(pad + s * 0.075, pad + s * 0.055,
                            s - (pad + s * 0.075) * 2.0, s - pad * 2.0 - s * 0.16);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();

    /* Accent bar tint per Xbox slot so PC prompts retain visual color cues too */
    CGFloat ar = 0.40, ag = 0.85, ab = 0.55;
    const char *label = "SPC";
    CGFloat fsize = s * 0.30;
    switch (which_btn) {
    case NV2A_GLYPH_BTN_A: label = "SPC"; fsize = s * 0.27; ar = 0.38; ag = 0.86; ab = 0.52; break;
    case NV2A_GLYPH_BTN_B: label = "R";   fsize = s * 0.48; ar = 0.94; ag = 0.36; ab = 0.36; break;
    case NV2A_GLYPH_BTN_X: label = "E";   fsize = s * 0.48; ar = 0.38; ag = 0.72; ab = 0.98; break;
    case NV2A_GLYPH_BTN_Y: label = "Q";   fsize = s * 0.48; ar = 0.96; ag = 0.78; ab = 0.28; break;
    default: break;
    }

    /* Drop shadow */
    CGContextSaveGState(ctx);
    add_rounded_rect(ctx, CGRectOffset(outer, 0, s * 0.03), s * 0.16);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.60);
    CGContextFillPath(ctx);
    CGContextRestoreGState(ctx);

    /* Keycap skirt / base */
    CGContextSaveGState(ctx);
    add_rounded_rect(ctx, outer, s * 0.15);
    CGContextClip(ctx);
    CGFloat base_cols[] = { 0.22, 0.26, 0.31, 1.0, 0.08, 0.10, 0.12, 1.0 };
    CGGradientRef bg = CGGradientCreateWithColorComponents(cs, base_cols, NULL, 2);
    CGContextDrawLinearGradient(ctx, bg, CGPointMake(0, outer.origin.y),
                                CGPointMake(0, CGRectGetMaxY(outer)), 0);
    CGGradientRelease(bg);
    CGContextRestoreGState(ctx);

    /* Keycap sculpted top face */
    CGContextSaveGState(ctx);
    add_rounded_rect(ctx, top, s * 0.10);
    CGContextClip(ctx);
    CGFloat top_cols[] = { 0.30, 0.36, 0.42, 1.0, 0.16, 0.20, 0.24, 1.0 };
    CGGradientRef tg = CGGradientCreateWithColorComponents(cs, top_cols, NULL, 2);
    CGContextDrawLinearGradient(ctx, tg, CGPointMake(0, top.origin.y),
                                CGPointMake(0, CGRectGetMaxY(top)), 0);
    CGGradientRelease(tg);
    CGContextRestoreGState(ctx);

    /* Outer steel edge & inner specular highlight */
    add_rounded_rect(ctx, outer, s * 0.15);
    CGContextSetRGBStrokeColor(ctx, 0.56, 0.66, 0.74, 0.78);
    CGContextSetLineWidth(ctx, s * 0.025);
    CGContextStrokePath(ctx);

    add_rounded_rect(ctx, top, s * 0.10);
    CGContextSetRGBStrokeColor(ctx, 0.76, 0.85, 0.92, 0.45);
    CGContextSetLineWidth(ctx, s * 0.016);
    CGContextStrokePath(ctx);

    /* Subtle bottom LED accent bar inside keycap skirt */
    CGRect led = CGRectMake(outer.origin.x + outer.size.width * 0.24,
                            CGRectGetMaxY(outer) - s * 0.075,
                            outer.size.width * 0.52, s * 0.038);
    add_rounded_rect(ctx, led, s * 0.02);
    CGContextSetRGBFillColor(ctx, ar, ag, ab, 0.92);
    CGContextFillPath(ctx);

    /* Crisp bold white keycap legend */
    draw_ct_text(ctx, label, top.origin.x, top.origin.y + s * 0.02,
                 top.size.width, top.size.height, fsize, 1, 1,
                 0.95, 0.97, 1.00, 1.0);

    CGColorSpaceRelease(cs);
}

/* ── 1024x512 GUI_Controller01 Diagrams (PlayStation & Computer PC) ── */

typedef struct {
    CGFloat x0, y0, w, h;
    int     chamfer_right; /* 1 = top-right notch like original GUI_Controller01 */
    CGFloat anchor_x, anchor_y; /* where callout line exits box */
    CGFloat elbow_x, elbow_y;   /* bend point */
    CGFloat target_x, target_y; /* dot on controller/keyboard/mouse */
    const char *badge;
    int     ps_symbol;          /* optional NV2A_GLYPH_BTN_* icon inside badge */
} CtrlCallout;

/* Draw Starbreeze Butcher Bay chamfered slate-grey label box + right-aligned input badge. */
static void draw_butcher_bay_box(CGContextRef ctx, const CtrlCallout *c, int is_ps)
{
    CGFloat x0 = c->x0, y0 = c->y0, x1 = c->x0 + c->w, y1 = c->y0 + c->h;
    CGFloat notch_w = 14.0, notch_h = 8.0;

    /* Chamfered polygon matching Starbreeze's CubeMenu_Controller silhouette */
    CGContextSaveGState(ctx);
    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, x0, y0);
    if (c->chamfer_right) {
        CGContextAddLineToPoint(ctx, x1 - notch_w - 6.0, y0);
        CGContextAddLineToPoint(ctx, x1 - notch_w, y0 + notch_h);
        CGContextAddLineToPoint(ctx, x1, y0 + notch_h);
    } else {
        CGContextAddLineToPoint(ctx, x1, y0);
    }
    CGContextAddLineToPoint(ctx, x1, y1);
    CGContextAddLineToPoint(ctx, x0, y1);
    CGContextClosePath(ctx);

    /* Butcher Bay industrial slate fill + crisp thin metallic border */
    CGContextSetRGBFillColor(ctx, 0.44, 0.50, 0.54, 0.90);
    CGContextFillPath(ctx);

    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, x0 + 0.5, y0 + 0.5);
    if (c->chamfer_right) {
        CGContextAddLineToPoint(ctx, x1 - notch_w - 6.0, y0 + 0.5);
        CGContextAddLineToPoint(ctx, x1 - notch_w, y0 + notch_h + 0.5);
        CGContextAddLineToPoint(ctx, x1 - 0.5, y0 + notch_h + 0.5);
    } else {
        CGContextAddLineToPoint(ctx, x1 - 0.5, y0 + 0.5);
    }
    CGContextAddLineToPoint(ctx, x1 - 0.5, y1 - 0.5);
    CGContextAddLineToPoint(ctx, x0 + 0.5, y1 - 0.5);
    CGContextClosePath(ctx);
    CGContextSetRGBStrokeColor(ctx, 0.20, 0.25, 0.29, 0.95);
    CGContextSetLineWidth(ctx, 1.5);
    CGContextStrokePath(ctx);
    CGContextRestoreGState(ctx);

    /* Right-edge badge pill so the game's left-aligned English action label never overlaps it */
    CGFloat bw = is_ps ? (c->ps_symbol ? 32.0 : (strlen(c->badge) >= 5 ? 58.0 : 42.0))
                       : (strlen(c->badge) >= 6 ? 72.0 : (strlen(c->badge) >= 4 ? 56.0 : 38.0));
    CGFloat bh = 24.0;
    CGRect br = CGRectMake(x1 - bw - 6.0, y1 - bh - 5.0, bw, bh);

    add_rounded_rect(ctx, br, 5.0);
    CGContextSetRGBFillColor(ctx, 0.09, 0.11, 0.14, 0.92);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, br, 5.0);
    CGContextSetRGBStrokeColor(ctx, 0.68, 0.78, 0.86, 0.72);
    CGContextSetLineWidth(ctx, 1.2);
    CGContextStrokePath(ctx);

    if (is_ps && c->ps_symbol != NV2A_GLYPH_NONE) {
        draw_ps_symbol(ctx, c->ps_symbol, CGRectGetMidX(br), CGRectGetMidY(br), 9.0, 2.4);
    } else if (c->badge && *c->badge) {
        CGFloat fs = strlen(c->badge) >= 6 ? 11.0 : (strlen(c->badge) >= 4 ? 12.0 : 13.5);
        draw_ct_text(ctx, c->badge, br.origin.x, br.origin.y + 1.0,
                     br.size.width, br.size.height, fs, 1, 1,
                     0.92, 0.96, 1.00, 1.0);
    }
}

static void draw_polyline_callout(CGContextRef ctx, const CGPoint *pts, size_t count)
{
    if (!pts || count < 2)
        return;
    CGContextSaveGState(ctx);
    CGContextSetLineCap(ctx, kCGLineCapRound);
    CGContextSetLineJoin(ctx, kCGLineJoinRound);

    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, pts[0].x, pts[0].y);
    for (size_t i = 1; i < count; i++)
        CGContextAddLineToPoint(ctx, pts[i].x, pts[i].y);
    CGContextSetRGBStrokeColor(ctx, 0.04, 0.06, 0.08, 0.92);
    CGContextSetLineWidth(ctx, 4.4);
    CGContextStrokePath(ctx);

    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, pts[0].x, pts[0].y);
    for (size_t i = 1; i < count; i++)
        CGContextAddLineToPoint(ctx, pts[i].x, pts[i].y);
    CGContextSetRGBStrokeColor(ctx, 0.80, 0.88, 0.95, 0.96);
    CGContextSetLineWidth(ctx, 1.9);
    CGContextStrokePath(ctx);

    CGPoint end = pts[count - 1];
    CGContextSetRGBFillColor(ctx, 0.05, 0.08, 0.11, 0.95);
    CGContextFillEllipseInRect(ctx, CGRectMake(end.x - 5.2, end.y - 5.2, 10.4, 10.4));
    CGContextSetRGBFillColor(ctx, 0.92, 0.97, 1.00, 1.0);
    CGContextFillEllipseInRect(ctx, CGRectMake(end.x - 3.0, end.y - 3.0, 6.0, 6.0));
    CGContextRestoreGState(ctx);
}

static void draw_callout_line(CGContextRef ctx, const CtrlCallout *c)
{
    CGPoint pts[3] = {
        CGPointMake(c->anchor_x, c->anchor_y),
        CGPointMake(c->elbow_x, c->elbow_y),
        CGPointMake(c->target_x, c->target_y),
    };
    draw_polyline_callout(ctx, pts, 3);
}

static void draw_ps_controller_art(CGContextRef ctx)
{
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGFloat cx = 512.0;

    /* Triggers L2 / R2 peeking above top shoulders */
    CGRect l2 = CGRectMake(322, 82, 74, 26);
    CGRect r2 = CGRectMake(628, 82, 74, 26);
    add_rounded_rect(ctx, l2, 10);
    CGContextSetRGBFillColor(ctx, 0.14, 0.17, 0.21, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, l2, 10);
    CGContextSetRGBStrokeColor(ctx, 0.50, 0.60, 0.68, 0.85);
    CGContextSetLineWidth(ctx, 1.8);
    CGContextStrokePath(ctx);
    draw_ct_text(ctx, "L2", l2.origin.x, l2.origin.y, l2.size.width, l2.size.height, 13, 1, 1, 0.82, 0.90, 0.96, 1);

    add_rounded_rect(ctx, r2, 10);
    CGContextSetRGBFillColor(ctx, 0.14, 0.17, 0.21, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, r2, 10);
    CGContextSetRGBStrokeColor(ctx, 0.50, 0.60, 0.68, 0.85);
    CGContextSetLineWidth(ctx, 1.8);
    CGContextStrokePath(ctx);
    draw_ct_text(ctx, "R2", r2.origin.x, r2.origin.y, r2.size.width, r2.size.height, 13, 1, 1, 0.82, 0.90, 0.96, 1);

    /* Bumpers L1 / R1 */
    CGRect l1 = CGRectMake(314, 106, 86, 22);
    CGRect r1 = CGRectMake(624, 106, 86, 22);
    add_rounded_rect(ctx, l1, 8);
    CGContextSetRGBFillColor(ctx, 0.22, 0.26, 0.31, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, l1, 8);
    CGContextSetRGBStrokeColor(ctx, 0.60, 0.70, 0.78, 0.85);
    CGContextSetLineWidth(ctx, 1.5);
    CGContextStrokePath(ctx);
    draw_ct_text(ctx, "L1", l1.origin.x, l1.origin.y, l1.size.width, l1.size.height, 12, 1, 1, 0.90, 0.95, 1.0, 1);

    add_rounded_rect(ctx, r1, 8);
    CGContextSetRGBFillColor(ctx, 0.22, 0.26, 0.31, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, r1, 8);
    CGContextSetRGBStrokeColor(ctx, 0.60, 0.70, 0.78, 0.85);
    CGContextSetLineWidth(ctx, 1.5);
    CGContextStrokePath(ctx);
    draw_ct_text(ctx, "R1", r1.origin.x, r1.origin.y, r1.size.width, r1.size.height, 12, 1, 1, 0.90, 0.95, 1.0, 1);

    /* DualShock 4 / DualSense sculpted body path */
    CGMutablePathRef body = CGPathCreateMutable();
    CGPathMoveToPoint(body, NULL, 344, 124);
    CGPathAddLineToPoint(body, NULL, 680, 124);
    CGPathAddCurveToPoint(body, NULL, 738, 124, 760, 178, 766, 248);
    CGPathAddCurveToPoint(body, NULL, 774, 326, 768, 412, 722, 418);
    CGPathAddCurveToPoint(body, NULL, 676, 424, 650, 356, 616, 336);
    CGPathAddCurveToPoint(body, NULL, 578, 318, 446, 318, 408, 336);
    CGPathAddCurveToPoint(body, NULL, 374, 356, 348, 424, 302, 418);
    CGPathAddCurveToPoint(body, NULL, 256, 412, 250, 326, 258, 248);
    CGPathAddCurveToPoint(body, NULL, 264, 178, 286, 124, 344, 124);
    CGPathCloseSubpath(body);

    /* Drop shadow under controller body */
    CGContextSaveGState(ctx);
    CGContextTranslateCTM(ctx, 0, 8);
    CGContextAddPath(ctx, body);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.55);
    CGContextFillPath(ctx);
    CGContextRestoreGState(ctx);

    /* Dark brushed gunmetal body gradient */
    CGContextSaveGState(ctx);
    CGContextAddPath(ctx, body);
    CGContextClip(ctx);
    CGFloat bcols[] = {
        0.26, 0.30, 0.35, 1.0,
        0.13, 0.16, 0.20, 1.0,
        0.07, 0.09, 0.11, 1.0
    };
    CGFloat blocs[] = { 0.0, 0.52, 1.0 };
    CGGradientRef bg = CGGradientCreateWithColorComponents(cs, bcols, blocs, 3);
    CGContextDrawLinearGradient(ctx, bg, CGPointMake(cx, 120), CGPointMake(cx, 425), 0);
    CGGradientRelease(bg);
    CGContextRestoreGState(ctx);

    /* Metallic rim stroke */
    CGContextAddPath(ctx, body);
    CGContextSetRGBStrokeColor(ctx, 0.54, 0.64, 0.72, 0.85);
    CGContextSetLineWidth(ctx, 2.6);
    CGContextStrokePath(ctx);
    CGPathRelease(body);

    /* Central Touchpad with glowing Sony blue top lightbar */
    CGRect tpad = CGRectMake(434, 134, 156, 92);
    add_rounded_rect(ctx, tpad, 10);
    CGContextSetRGBFillColor(ctx, 0.09, 0.11, 0.14, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, tpad, 10);
    CGContextSetRGBStrokeColor(ctx, 0.36, 0.44, 0.52, 0.90);
    CGContextSetLineWidth(ctx, 1.8);
    CGContextStrokePath(ctx);
    /* Glowing lightbar strip */
    CGRect lbar = CGRectMake(452, 138, 120, 5);
    add_rounded_rect(ctx, lbar, 2.5);
    CGContextSetRGBFillColor(ctx, 0.28, 0.68, 1.00, 0.95);
    CGContextFillPath(ctx);

    /* SHARE & OPTIONS pill buttons flanking the touchpad */
    CGRect share_r = CGRectMake(402, 146, 16, 30);
    CGRect opt_r   = CGRectMake(606, 146, 16, 30);
    add_rounded_rect(ctx, share_r, 7);
    CGContextSetRGBFillColor(ctx, 0.25, 0.30, 0.36, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, share_r, 7);
    CGContextSetRGBStrokeColor(ctx, 0.64, 0.74, 0.82, 0.80);
    CGContextSetLineWidth(ctx, 1.3);
    CGContextStrokePath(ctx);

    add_rounded_rect(ctx, opt_r, 7);
    CGContextSetRGBFillColor(ctx, 0.25, 0.30, 0.36, 1.0);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, opt_r, 7);
    CGContextSetRGBStrokeColor(ctx, 0.64, 0.74, 0.82, 0.80);
    CGContextSetLineWidth(ctx, 1.3);
    CGContextStrokePath(ctx);

    /* Center PS emblem button + speaker dots */
    CGContextSetRGBFillColor(ctx, 0.14, 0.17, 0.21, 1.0);
    CGContextFillEllipseInRect(ctx, CGRectMake(cx - 15, 274, 30, 30));
    CGContextSetRGBStrokeColor(ctx, 0.50, 0.58, 0.66, 0.80);
    CGContextSetLineWidth(ctx, 1.4);
    CGContextStrokeEllipseInRect(ctx, CGRectMake(cx - 15, 274, 30, 30));
    draw_ct_text(ctx, "PS", cx - 15, 275, 30, 28, 11.5, 1, 1, 0.75, 0.84, 0.92, 0.90);

    /* Left Upper D-Pad (centered at 342, 214) */
    CGFloat dcx = 342.0, dcy = 214.0;
    CGContextSetRGBFillColor(ctx, 0.08, 0.10, 0.13, 0.85);
    CGContextFillEllipseInRect(ctx, CGRectMake(dcx - 48, dcy - 48, 96, 96));
    CGRect dpad_arms[4] = {
        CGRectMake(dcx - 13, dcy - 40, 26, 30), /* Up */
        CGRectMake(dcx - 13, dcy + 10, 26, 30), /* Down */
        CGRectMake(dcx - 40, dcy - 13, 30, 26), /* Left */
        CGRectMake(dcx + 10, dcy - 13, 30, 26), /* Right */
    };
    for (int i = 0; i < 4; i++) {
        add_rounded_rect(ctx, dpad_arms[i], 5);
        CGContextSetRGBFillColor(ctx, 0.20, 0.24, 0.29, 1.0);
        CGContextFillPath(ctx);
        add_rounded_rect(ctx, dpad_arms[i], 5);
        CGContextSetRGBStrokeColor(ctx, 0.55, 0.64, 0.72, 0.75);
        CGContextSetLineWidth(ctx, 1.4);
        CGContextStrokePath(ctx);
    }

    /* Right Upper PlayStation Face Buttons (centered around 682, 214) */
    CGFloat fcx = 682.0, fcy = 214.0;
    CGContextSetRGBFillColor(ctx, 0.08, 0.10, 0.13, 0.85);
    CGContextFillEllipseInRect(ctx, CGRectMake(fcx - 52, fcy - 52, 104, 104));
    struct { CGFloat x, y; int btn; } fbtns[4] = {
        { fcx,        fcy - 31.0, NV2A_GLYPH_BTN_Y }, /* Triangle */
        { fcx + 31.0, fcy,        NV2A_GLYPH_BTN_B }, /* Circle */
        { fcx,        fcy + 31.0, NV2A_GLYPH_BTN_A }, /* Cross */
        { fcx - 31.0, fcy,        NV2A_GLYPH_BTN_X }, /* Square */
    };
    for (int i = 0; i < 4; i++) {
        CGFloat r = 17.0;
        CGContextSetRGBFillColor(ctx, 0.11, 0.13, 0.16, 1.0);
        CGContextFillEllipseInRect(ctx, CGRectMake(fbtns[i].x - r, fbtns[i].y - r, r * 2, r * 2));
        CGContextSetRGBStrokeColor(ctx, 0.56, 0.65, 0.74, 0.82);
        CGContextSetLineWidth(ctx, 1.5);
        CGContextStrokeEllipseInRect(ctx, CGRectMake(fbtns[i].x - r, fbtns[i].y - r, r * 2, r * 2));
        draw_ps_symbol(ctx, fbtns[i].btn, fbtns[i].x, fbtns[i].y, 11.0, 2.7);
    }

    /* Symmetrical DualShock Analog Sticks (L at 432,286; R at 592,286) */
    CGFloat sticks[2][2] = { { 432.0, 286.0 }, { 592.0, 286.0 } };
    const char *slabels[2] = { "L3", "R3" };
    for (int i = 0; i < 2; i++) {
        CGFloat sx = sticks[i][0], sy = sticks[i][1];
        CGContextSetRGBFillColor(ctx, 0.06, 0.08, 0.10, 1.0);
        CGContextFillEllipseInRect(ctx, CGRectMake(sx - 35, sy - 35, 70, 70));
        CGContextSetRGBStrokeColor(ctx, 0.42, 0.50, 0.58, 0.85);
        CGContextSetLineWidth(ctx, 2.0);
        CGContextStrokeEllipseInRect(ctx, CGRectMake(sx - 35, sy - 35, 70, 70));

        CGContextSetRGBFillColor(ctx, 0.18, 0.21, 0.26, 1.0);
        CGContextFillEllipseInRect(ctx, CGRectMake(sx - 25, sy - 25, 50, 50));
        CGContextSetRGBStrokeColor(ctx, 0.62, 0.70, 0.78, 0.75);
        CGContextSetLineWidth(ctx, 1.6);
        CGContextStrokeEllipseInRect(ctx, CGRectMake(sx - 25, sy - 25, 50, 50));

        draw_ct_text(ctx, slabels[i], sx - 20, sy - 10, 40, 20, 12.5, 1, 1, 0.72, 0.82, 0.90, 0.85);
    }

    CGColorSpaceRelease(cs);
}

static void render_ps_controller01(CGContextRef ctx)
{
    draw_ps_controller_art(ctx);

    /* Exact 15 Butcher Bay CubeWnd.xcr boxes + accurate non-crossing PlayStation callouts */
    static const CtrlCallout kPsCallouts[15] = {
        /* 0: LTRIGGER -> Secondary fire / Block (L2) */
        {   6,  14, 324, 40, 1, 330,  46, 378,  46, 378,  86, "L2",    NV2A_GLYPH_NONE },
        /* 1: X -> Use / Interact (Square) */
        { 422,  14, 160, 40, 1, 582,  46, 616,  46, 651, 200, "",      NV2A_GLYPH_BTN_X },
        /* 2: RTRIGGER -> Primary fire / Punch (R2) */
        { 694,  14, 324, 40, 1, 694,  46, 646,  46, 646,  86, "R2",    NV2A_GLYPH_NONE },
        /* 3: LANALOGUE -> Move (L-Stick) */
        {  58, 118, 160, 40, 1, 218, 148, 396, 148, 418, 270, "L-STK", NV2A_GLYPH_NONE },
        /* 4: LANALOGUEBUT -> Crouch / Stealth (L3) */
        {  58, 162, 160, 40, 0, 218, 192, 384, 192, 418, 302, "L3",    NV2A_GLYPH_NONE },
        /* 5: BACK -> Objectives / Journal (SHARE) */
        {   6, 240, 212, 40, 1, 218, 260, 394, 260, 410, 162, "SHARE", NV2A_GLYPH_NONE },
        /* 6: START -> Pause-menu (OPTIONS) */
        {  58, 302, 160, 40, 1, 218, 328, 494, 328, 614, 162, "OPT",   NV2A_GLYPH_NONE },
        /* 7: DPAD -> D-Pad */
        {   6, 414, 212, 40, 1, 218, 434, 282, 434, 342, 224, "D-PAD", NV2A_GLYPH_NONE },
        /* 8: RANALOGUE -> Look / Aim (R-Stick) */
        { 422, 414, 160, 40, 1, 582, 432, 592, 432, 592, 308, "R-STK", NV2A_GLYPH_NONE },
        /* 9: RANALOGUEBUT -> Nightvision / Eyeshine (R3) */
        { 422, 458, 160, 40, 0, 582, 478, 612, 478, 612, 300, "R3",    NV2A_GLYPH_NONE },
        /* 10: Y -> Next weapon (Triangle) */
        { 806, 118, 212, 40, 1, 806, 148, 728, 148, 682, 174, "",      NV2A_GLYPH_BTN_Y },
        /* 11: B -> Reload (Circle) */
        { 806, 180, 160, 40, 1, 806, 206, 742, 206, 722, 214, "",      NV2A_GLYPH_BTN_B },
        /* 12: A -> Jump (Cross) */
        { 806, 240, 160, 40, 1, 806, 264, 726, 264, 682, 256, "",      NV2A_GLYPH_BTN_A },
        /* 13: BLACK -> Zoom (L1) */
        { 806, 302, 160, 40, 1, 806, 322, 790, 322, 330, 117, "L1",    NV2A_GLYPH_NONE },
        /* 14: WHITE -> Flashlight (R1) */
        { 806, 414, 160, 40, 1, 806, 434, 778, 434, 698, 117, "R1",    NV2A_GLYPH_NONE },
    };

    for (int i = 0; i < 15; i++) {
        if (i == 13) {
            /* Route L1 cleanly around outside right & top to L1 bumper */
            CGPoint pts[] = {
                {806, 322}, {790, 322}, {790, 68}, {328, 68}, {328, 117}
            };
            draw_polyline_callout(ctx, pts, 5);
        } else if (i == 14) {
            /* Route R1 cleanly up outside right grip to R1 bumper (zero face-button overlap) */
            CGPoint pts[] = {
                {806, 434}, {778, 434}, {778, 117}, {698, 117}
            };
            draw_polyline_callout(ctx, pts, 4);
        } else {
            draw_callout_line(ctx, &kPsCallouts[i]);
        }
    }
    for (int i = 0; i < 15; i++)
        draw_butcher_bay_box(ctx, &kPsCallouts[i], 1);
}

/* Draw one keycap on the PC keyboard diagram. */
static void draw_kbd_key(CGContextRef ctx, CGFloat x, CGFloat y, CGFloat w, CGFloat h,
                         const char *label, int highlight)
{
    CGRect r = CGRectMake(x, y, w, h);
    add_rounded_rect(ctx, r, 4.0);
    if (highlight == 2)
        CGContextSetRGBFillColor(ctx, 0.19, 0.34, 0.44, 1.0); /* primary WASD/Mouse accent */
    else if (highlight == 1)
        CGContextSetRGBFillColor(ctx, 0.24, 0.30, 0.36, 1.0); /* active bound key */
    else
        CGContextSetRGBFillColor(ctx, 0.11, 0.13, 0.16, 1.0); /* background key */
    CGContextFillPath(ctx);

    add_rounded_rect(ctx, r, 4.0);
    if (highlight == 2)
        CGContextSetRGBStrokeColor(ctx, 0.44, 0.82, 1.00, 0.95);
    else if (highlight == 1)
        CGContextSetRGBStrokeColor(ctx, 0.66, 0.78, 0.86, 0.88);
    else
        CGContextSetRGBStrokeColor(ctx, 0.24, 0.28, 0.33, 0.75);
    CGContextSetLineWidth(ctx, highlight ? 1.5 : 1.0);
    CGContextStrokePath(ctx);

    if (label && *label) {
        CGFloat fs = (strlen(label) >= 4) ? 8.5 : (strlen(label) >= 2 ? 9.5 : 11.5);
        draw_ct_text(ctx, label, x, y + 1.0, w, h, fs, 1, 1,
                     highlight ? 0.96 : 0.48, highlight ? 0.98 : 0.54, highlight ? 1.00 : 0.60, 1.0);
    }
}

static void draw_pc_hardware_art(CGContextRef ctx)
{
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();

    /* Compact Industrial Keyboard Chassis (x=236..610, y=144..326, tightly wraps 5 key rows) */
    CGRect kbd = CGRectMake(236, 144, 374, 182);
    CGContextSaveGState(ctx);
    add_rounded_rect(ctx, CGRectOffset(kbd, 0, 6), 12);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.55);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, kbd, 12);
    CGContextClip(ctx);
    CGFloat kcols[] = { 0.21, 0.25, 0.30, 1.0, 0.08, 0.10, 0.13, 1.0 };
    CGGradientRef kg = CGGradientCreateWithColorComponents(cs, kcols, NULL, 2);
    CGContextDrawLinearGradient(ctx, kg, CGPointMake(0, kbd.origin.y),
                                CGPointMake(0, CGRectGetMaxY(kbd)), 0);
    CGGradientRelease(kg);
    CGContextRestoreGState(ctx);
    add_rounded_rect(ctx, kbd, 12);
    CGContextSetRGBStrokeColor(ctx, 0.50, 0.60, 0.68, 0.85);
    CGContextSetLineWidth(ctx, 2.2);
    CGContextStrokePath(ctx);

    /* Keyboard key layout (unit pitch = 32px, kh = 27px, centered vertically in y=144..326) */
    CGFloat ox = 248.0, oy = 156.0, u = 29.0, g = 3.0, kh = 27.0;

    /* Row 0 (y=156..183, mid=169.5): ESC + Function bar + BKSP */
    draw_kbd_key(ctx, ox, oy, 34, kh, "ESC", 1);
    for (int i = 0; i < 6; i++)
        draw_kbd_key(ctx, ox + 46 + i * (u + g), oy, u, kh, NULL, 0);
    draw_kbd_key(ctx, ox + 252, oy, 98, kh, "BKSP", 1);

    /* Row 1 (y=194..221, mid=207.5): TAB Q W E R T Y U I O */
    CGFloat r1 = oy + 38;
    draw_kbd_key(ctx, ox, r1, 44, kh, "TAB", 1);
    const char *r1k[] = { "Q", "W", "E", "R", "T", "Y", "U", "I", "O" };
    int r1h[]         = {  1,   2,   1,   1,   0,   0,   0,   0,   0  };
    for (int i = 0; i < 9; i++)
        draw_kbd_key(ctx, ox + 48 + i * (u + g), r1, u, kh, r1k[i], r1h[i]);

    /* Row 2 (y=225..252, mid=238.5): CAPS A S D F G H J ENTER */
    CGFloat r2 = r1 + 31;
    draw_kbd_key(ctx, ox, r2, 52, kh, "CAPS", 0);
    const char *r2k[] = { "A", "S", "D", "F", "G", "H", "J" };
    int r2h[]         = {  2,   2,   2,   1,   0,   0,   0  };
    for (int i = 0; i < 7; i++)
        draw_kbd_key(ctx, ox + 56 + i * (u + g), r2, u, kh, r2k[i], r2h[i]);
    draw_kbd_key(ctx, ox + 280, r2, 70, kh, "ENTER", 1);

    /* Row 3 (y=256..283, mid=269.5): SHIFT Z X C V B N + UP */
    CGFloat r3 = r2 + 31;
    draw_kbd_key(ctx, ox, r3, 64, kh, "SHF", 1);
    const char *r3k[] = { "Z", "X", "C", "V", "B", "N" };
    int r3h[]         = {  1,   0,   1,   1,   0,   0  };
    for (int i = 0; i < 6; i++)
        draw_kbd_key(ctx, ox + 68 + i * (u + g), r3, u, kh, r3k[i], r3h[i]);
    draw_kbd_key(ctx, ox + 292, r3, 27, kh, "↑", 1);

    /* Row 4 (y=287..314, mid=300.5): CTRL OPT SPACE + LEFT DOWN RIGHT */
    CGFloat r4 = r3 + 31;
    draw_kbd_key(ctx, ox, r4, 42, kh, "CTRL", 1);
    draw_kbd_key(ctx, ox + 46, r4, 34, kh, "OPT", 0);
    draw_kbd_key(ctx, ox + 84, r4, 152, kh, "SPACE", 2);
    draw_kbd_key(ctx, ox + 262, r4, 27, kh, "←", 1);
    draw_kbd_key(ctx, ox + 292, r4, 27, kh, "↓", 1);
    draw_kbd_key(ctx, ox + 322, r4, 27, kh, "→", 1);

    /* Gaming Mouse (x=644..766, y=144..336) */
    CGRect mbody = CGRectMake(644, 144, 122, 192);
    CGContextSaveGState(ctx);
    add_rounded_rect(ctx, CGRectOffset(mbody, 0, 6), 54);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.55);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, mbody, 54);
    CGContextClip(ctx);
    CGFloat mcols[] = { 0.25, 0.30, 0.36, 1.0, 0.09, 0.11, 0.14, 1.0 };
    CGGradientRef mg = CGGradientCreateWithColorComponents(cs, mcols, NULL, 2);
    CGContextDrawLinearGradient(ctx, mg, CGPointMake(0, mbody.origin.y),
                                CGPointMake(0, CGRectGetMaxY(mbody)), 0);
    CGGradientRelease(mg);

    /* Left & Right click button highlight zones */
    CGContextSetRGBFillColor(ctx, 0.20, 0.34, 0.44, 0.72);
    CGContextFillRect(ctx, CGRectMake(644, 144, 59, 82));
    CGContextSetRGBFillColor(ctx, 0.18, 0.28, 0.36, 0.72);
    CGContextFillRect(ctx, CGRectMake(707, 144, 59, 82));
    CGContextRestoreGState(ctx);

    /* Mouse border & button split seams */
    add_rounded_rect(ctx, mbody, 54);
    CGContextSetRGBStrokeColor(ctx, 0.54, 0.65, 0.74, 0.90);
    CGContextSetLineWidth(ctx, 2.2);
    CGContextStrokePath(ctx);

    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, 646, 226);
    CGContextAddLineToPoint(ctx, 764, 226);
    CGContextMoveToPoint(ctx, 705, 145);
    CGContextAddLineToPoint(ctx, 705, 226);
    CGContextSetRGBStrokeColor(ctx, 0.45, 0.56, 0.65, 0.85);
    CGContextSetLineWidth(ctx, 1.6);
    CGContextStrokePath(ctx);

    /* Scroll Wheel / MMB */
    CGRect wheel = CGRectMake(697, 166, 16, 44);
    add_rounded_rect(ctx, wheel, 7);
    CGContextSetRGBFillColor(ctx, 0.36, 0.74, 0.96, 0.95);
    CGContextFillPath(ctx);
    add_rounded_rect(ctx, wheel, 7);
    CGContextSetRGBStrokeColor(ctx, 0.08, 0.12, 0.16, 0.95);
    CGContextSetLineWidth(ctx, 1.5);
    CGContextStrokePath(ctx);

    draw_ct_text(ctx, "LMB", 650, 178, 46, 24, 12.5, 1, 1, 0.94, 0.98, 1.0, 1);
    draw_ct_text(ctx, "RMB", 714, 178, 46, 24, 12.5, 1, 1, 0.94, 0.98, 1.0, 1);
    draw_ct_text(ctx, "AIM", 664, 260, 82, 24, 13.0, 1, 1, 0.72, 0.86, 0.96, 0.95);
    draw_ct_text(ctx, "F9 LOCK", 660, 286, 90, 20, 10.0, 1, 1, 0.56, 0.70, 0.82, 0.85);

    CGColorSpaceRelease(cs);
}

static void render_pc_controller01(CGContextRef ctx)
{
    draw_pc_hardware_art(ctx);

    /* Exact 15 Butcher Bay CubeWnd.xcr boxes + clean non-overlapping PC callouts */
    static const CtrlCallout kPcCallouts[15] = {
        {   6,  14, 324, 40, 1, 330,  46, 738,  46, 738, 162, "RMB",      NV2A_GLYPH_NONE },
        { 422,  14, 160, 40, 1, 460,  54, 460,  96, 374, 207, "E",        NV2A_GLYPH_NONE },
        { 694,  14, 324, 40, 1, 694,  46, 674,  46, 674, 162, "LMB",      NV2A_GLYPH_NONE },
        {  58, 118, 160, 40, 1, 218, 138, 342, 138, 342, 224, "WASD",     NV2A_GLYPH_NONE },
        {  58, 162, 160, 40, 0, 218, 192, 224, 300, 269, 300, "C / CTRL", NV2A_GLYPH_NONE },
        {   6, 240, 212, 40, 1, 218, 260, 228, 207, 270, 207, "TAB",      NV2A_GLYPH_NONE },
        {  58, 302, 160, 40, 1, 218, 322, 228, 169, 265, 169, "ESC",      NV2A_GLYPH_NONE },
        {   6, 414, 212, 40, 1, 218, 434, 553, 434, 553, 304, "ARROWS",   NV2A_GLYPH_NONE },
        { 422, 414, 160, 40, 1, 582, 434, 705, 434, 705, 314, "MOUSE",    NV2A_GLYPH_NONE },
        { 422, 458, 160, 40, 0, 422, 478, 402, 478, 426, 270, "V / SHF",  NV2A_GLYPH_NONE },
        { 806, 118, 212, 40, 1, 806, 144, 705, 118, 705, 174, "Q / WHL",  NV2A_GLYPH_NONE },
        { 806, 180, 160, 40, 1, 806, 200, 784, 200, 406, 207, "R / BKSP", NV2A_GLYPH_NONE },
        { 806, 240, 160, 40, 1, 806, 260, 784, 260, 456, 300, "SPACE",    NV2A_GLYPH_NONE },
        { 806, 302, 160, 40, 1, 806, 322, 774, 322, 705, 200, "Z / MMB",  NV2A_GLYPH_NONE },
        { 806, 414, 160, 40, 1, 806, 434, 622, 434, 414, 239, "F",        NV2A_GLYPH_NONE },
    };

    /* Hand-routed clean orthogonal/angled callout paths avoiding all boxes & mouse body */
    {
        /* 0: RMB -> route below top-center box (y=68) straight to RMB */
        CGPoint p0[] = {{330, 46}, {350, 46}, {350, 68}, {738, 68}, {738, 160}};
        draw_polyline_callout(ctx, p0, 5);
        /* 1: E -> down into E key */
        CGPoint p1[] = {{460, 54}, {460, 92}, {374, 92}, {374, 207}};
        draw_polyline_callout(ctx, p1, 4);
        /* 2: LMB -> cleanly down to LMB */
        CGPoint p2[] = {{694, 46}, {674, 46}, {674, 160}};
        draw_polyline_callout(ctx, p2, 3);
        /* 3: WASD -> top of keyboard into W/S */
        CGPoint p3[] = {{218, 134}, {342, 134}, {342, 224}};
        draw_polyline_callout(ctx, p3, 3);
        /* 4: C / CTRL -> down left bezel into CTRL */
        CGPoint p4[] = {{218, 192}, {228, 192}, {228, 300}, {269, 300}};
        draw_polyline_callout(ctx, p4, 4);
        /* 5: TAB -> left bezel into TAB */
        CGPoint p5[] = {{218, 256}, {224, 256}, {224, 207}, {270, 207}};
        draw_polyline_callout(ctx, p5, 4);
        /* 6: ESC -> left bezel up to ESC */
        CGPoint p6[] = {{218, 322}, {220, 322}, {220, 169}, {265, 169}};
        draw_polyline_callout(ctx, p6, 4);
        /* 7: ARROWS -> clean channel at y=354 above MOUSE box to arrow cluster */
        CGPoint p7[] = {{218, 434}, {228, 434}, {228, 354}, {553, 354}, {553, 304}};
        draw_polyline_callout(ctx, p7, 5);
        /* 8: MOUSE -> right to mouse palm */
        CGPoint p8[] = {{582, 434}, {705, 434}, {705, 314}};
        draw_polyline_callout(ctx, p8, 3);
        /* 9: V / SHF -> route left of MOUSE box (x=402) cleanly up to V key */
        CGPoint p9[] = {{422, 478}, {400, 478}, {400, 344}, {426, 344}, {426, 274}};
        draw_polyline_callout(ctx, p9, 5);
        /* 10: Q / WHL -> top of scroll wheel */
        CGPoint p10[] = {{806, 138}, {705, 138}, {705, 174}};
        draw_polyline_callout(ctx, p10, 3);
        /* 11: R / BKSP -> route cleanly ABOVE mouse & keyboard (y=108) to R key */
        CGPoint p11[] = {{806, 198}, {784, 198}, {784, 108}, {406, 108}, {406, 207}};
        draw_polyline_callout(ctx, p11, 5);
        /* 12: SPACE -> route cleanly BELOW mouse (y=368) to SPACE bar */
        CGPoint p12[] = {{806, 260}, {788, 260}, {788, 368}, {468, 368}, {468, 300}};
        draw_polyline_callout(ctx, p12, 5);
        /* 13: Z / MMB -> into MMB scroll wheel bottom */
        CGPoint p13[] = {{806, 322}, {776, 322}, {776, 202}, {705, 202}};
        draw_polyline_callout(ctx, p13, 4);
        /* 14: F -> route cleanly around right of MOUSE box to F key */
        CGPoint p14[] = {{806, 434}, {622, 434}, {622, 340}, {414, 340}, {414, 240}};
        draw_polyline_callout(ctx, p14, 5);
    }
    for (int i = 0; i < 15; i++)
        draw_butcher_bay_box(ctx, &kPcCallouts[i], 0);
}

/* ── Metal Texture Cache for Glyphs ── */

static pthread_mutex_t s_glyph_lock = PTHREAD_MUTEX_INITIALIZER;
static id<MTLTexture> s_glyph_tex[3][NV2A_GLYPH_COUNT]; /* [style][glyph_id] */

static uint8_t *render_glyph_bitmap(Nv2aGlyphId id, int style, uint32_t *w_out, uint32_t *h_out)
{
    uint32_t w = (id == NV2A_GLYPH_CONTROLLER01) ? 1024u : 128u;
    uint32_t h = (id == NV2A_GLYPH_CONTROLLER01) ? 512u  : 128u;
    uint8_t *px = NULL;
    CGContextRef ctx = create_bgra_context(w, h, &px);
    if (!ctx)
        return NULL;

    if (id == NV2A_GLYPH_CONTROLLER01) {
        if (style == XBOX_GLYPH_PS)
            render_ps_controller01(ctx);
        else
            render_pc_controller01(ctx);
    } else {
        if (style == XBOX_GLYPH_PS)
            render_ps_button(ctx, id, w);
        else
            render_pc_button(ctx, id, w);
    }

    CGContextRelease(ctx);
    *w_out = w;
    *h_out = h;
    return px;
}

id<MTLTexture> nv2a_glyphs_get_texture(id<MTLDevice> device,
                                       id<MTLCommandQueue> queue,
                                       Nv2aGlyphId glyph_id,
                                       int style)
{
    if (!device || glyph_id <= NV2A_GLYPH_NONE || glyph_id >= NV2A_GLYPH_COUNT)
        return nil;
    if (style != XBOX_GLYPH_PS && style != XBOX_GLYPH_PC)
        return nil;

    pthread_mutex_lock(&s_glyph_lock);
    id<MTLTexture> cached = s_glyph_tex[style][glyph_id];
    pthread_mutex_unlock(&s_glyph_lock);
    if (cached)
        return cached;

    @autoreleasepool {
        uint32_t w = 0, h = 0;
        uint8_t *px = render_glyph_bitmap(glyph_id, style, &w, &h);
        if (!px)
            return nil;

        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:w
                                                                                     height:h
                                                                                  mipmapped:YES];
        td.usage = MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        id<MTLTexture> tex = [device newTextureWithDescriptor:td];
        if (tex) {
            [tex replaceRegion:MTLRegionMake2D(0, 0, w, h)
                   mipmapLevel:0
                     withBytes:px
                   bytesPerRow:(size_t)w * 4u];
            if (queue && tex.mipmapLevelCount > 1) {
                id<MTLCommandBuffer> cmd = [queue commandBuffer];
                id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
                [blit generateMipmapsForTexture:tex];
                [blit endEncoding];
                [cmd commit];
            }
            pthread_mutex_lock(&s_glyph_lock);
            s_glyph_tex[style][glyph_id] = tex;
            pthread_mutex_unlock(&s_glyph_lock);
        }
        free(px);
        return tex;
    }
}

/* ── Offline PNG Dumper (--dump-glyphs <dir>) ── */

static int write_bgra_png(const char *path, const uint8_t *bgra, uint32_t w, uint32_t h)
{
    @autoreleasepool {
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGBitmapInfo info = (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little;
        CGDataProviderRef prov = CGDataProviderCreateWithData(NULL, bgra, (size_t)w * h * 4u, NULL);
        CGImageRef img = CGImageCreate(w, h, 8, 32, (size_t)w * 4u, cs, info, prov, NULL, false,
                                       kCGRenderingIntentDefault);
        CGDataProviderRelease(prov);
        CGColorSpaceRelease(cs);
        if (!img)
            return 0;

        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:img];
        CGImageRelease(img);
        NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        BOOL ok = [png writeToFile:[NSString stringWithUTF8String:path] atomically:YES];
        return ok ? 1 : 0;
    }
}

int nv2a_glyphs_dump_pngs(const char *out_dir)
{
    if (!out_dir || !*out_dir)
        return 1;
    mkdir(out_dir, 0755);

    struct { Nv2aGlyphId id; const char *name; } items[] = {
        { NV2A_GLYPH_BTN_A,        "btn_A" },
        { NV2A_GLYPH_BTN_B,        "btn_B" },
        { NV2A_GLYPH_BTN_X,        "btn_X" },
        { NV2A_GLYPH_BTN_Y,        "btn_Y" },
        { NV2A_GLYPH_CONTROLLER01, "GUI_Controller01" },
    };
    struct { int style; const char *prefix; } styles[] = {
        { XBOX_GLYPH_PS, "ps" },
        { XBOX_GLYPH_PC, "pc" },
    };

    for (unsigned s = 0; s < 2; s++) {
        for (unsigned i = 0; i < 5; i++) {
            uint32_t w = 0, h = 0;
            uint8_t *px = render_glyph_bitmap(items[i].id, styles[s].style, &w, &h);
            if (!px)
                return 1;
            char path[512];
            snprintf(path, sizeof path, "%s/%s_%s.png", out_dir, styles[s].prefix, items[i].name);
            int ok = write_bgra_png(path, px, w, h);
            free(px);
            if (!ok) {
                fprintf(stderr, "[GLYPHS] failed to write %s\n", path);
                return 1;
            }
            fprintf(stderr, "[GLYPHS] dumped %ux%u -> %s\n", w, h, path);
        }
    }
    return 0;
}

/* ── Native-4K CoreGraphics OSD Panel, Level Select & Toast Banner ── */

static void draw_level_select_overlay(CGContextRef ctx, CGFloat W, CGFloat H,
                                      const EfbbWarpUiSnapshot *ui)
{
    CGFloat sc = H / 1080.0;
    CGFloat pw = fmin(840.0 * sc, W * 0.92);
    CGFloat ph = fmin(696.0 * sc, H * 0.92);
    CGFloat px = (W - pw) * 0.5;
    CGFloat py = (H - ph) * 0.5;
    CGRect box = CGRectMake(px, py, pw, ph);

    /* Subtle full-screen vignette dim behind the drawer for readability */
    CGContextSetRGBFillColor(ctx, 0.02, 0.03, 0.05, 0.48);
    CGContextFillRect(ctx, CGRectMake(0, 0, W, H));

    /* Outer drop shadow */
    add_rounded_rect(ctx, CGRectOffset(box, 0, 8.0 * sc), 14.0 * sc);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.58);
    CGContextFillPath(ctx);

    /* Panel body */
    add_rounded_rect(ctx, box, 12.0 * sc);
    CGContextSetRGBFillColor(ctx, 0.055, 0.075, 0.105, 0.93);
    CGContextFillPath(ctx);

    add_rounded_rect(ctx, box, 12.0 * sc);
    CGContextSetRGBStrokeColor(ctx, 0.44, 0.72, 0.88, 0.88);
    CGContextSetLineWidth(ctx, 2.0 * sc);
    CGContextStrokePath(ctx);

    /* Header strip */
    CGRect hdr = CGRectMake(px + 2.0 * sc, py + 2.0 * sc, pw - 4.0 * sc, 42.0 * sc);
    add_rounded_rect(ctx, hdr, 10.0 * sc);
    CGContextSetRGBFillColor(ctx, 0.11, 0.17, 0.23, 0.96);
    CGContextFillPath(ctx);

    draw_ct_text(ctx, "BUTCHER BAY  //  LEVEL SELECT",
                 hdr.origin.x + 18.0 * sc, hdr.origin.y + 1.0 * sc,
                 hdr.size.width * 0.5, hdr.size.height,
                 15.0 * sc, 1, 0, 0.76, 0.92, 1.00, 1.0);

    /* Right-side active map readout in header */
    char cur_buf[96];
    if (ui->current_index >= 0 && ui->current_index < ui->level_count) {
        snprintf(cur_buf, sizeof cur_buf, "ACTIVE: %s  [%d/%d]",
                 ui->levels[ui->current_index].title,
                 ui->current_index + 1, ui->level_count);
    } else if (ui->current_raw[0]) {
        snprintf(cur_buf, sizeof cur_buf, "ACTIVE: %s", ui->current_raw);
    } else {
        snprintf(cur_buf, sizeof cur_buf, "ACTIVE: Main Menu");
    }
    draw_ct_text(ctx, cur_buf,
                 hdr.origin.x + hdr.size.width * 0.44, hdr.origin.y + 1.0 * sc,
                 hdr.size.width * 0.53, hdr.size.height,
                 12.5 * sc, 0, 0, 0.56, 0.88, 0.76, 0.95);

    /* Chapter Tabs (y = py + 52*sc .. py + 88*sc) */
    CGFloat tabs_x = px + 18.0 * sc;
    CGFloat tabs_y = py + 52.0 * sc;
    CGFloat tabs_w = pw - 36.0 * sc;
    CGFloat tabs_h = 36.0 * sc;
    int nch = ui->chapter_count > 0 ? ui->chapter_count : 1;
    CGFloat gap = 8.0 * sc;
    CGFloat tab_w = (tabs_w - gap * (nch - 1)) / (CGFloat)nch;

    for (int c = 0; c < nch; c++) {
        int active_tab = (c == ui->chapter);
        CGRect tr = CGRectMake(tabs_x + c * (tab_w + gap), tabs_y, tab_w, tabs_h);
        add_rounded_rect(ctx, tr, 7.0 * sc);
        if (active_tab) {
            CGContextSetRGBFillColor(ctx, 0.16, 0.30, 0.42, 0.96);
            CGContextFillPath(ctx);
            add_rounded_rect(ctx, tr, 7.0 * sc);
            CGContextSetRGBStrokeColor(ctx, 0.44, 0.84, 1.00, 0.95);
            CGContextSetLineWidth(ctx, 1.6 * sc);
            CGContextStrokePath(ctx);
        } else {
            CGContextSetRGBFillColor(ctx, 0.09, 0.12, 0.16, 0.88);
            CGContextFillPath(ctx);
            add_rounded_rect(ctx, tr, 7.0 * sc);
            CGContextSetRGBStrokeColor(ctx, 0.30, 0.40, 0.48, 0.55);
            CGContextSetLineWidth(ctx, 1.0 * sc);
            CGContextStrokePath(ctx);
        }
        char tlabel[64];
        snprintf(tlabel, sizeof tlabel, "[%d] %s (%d)",
                 c + 1, ui->chapter_names[c] ? ui->chapter_names[c] : "",
                 ui->chapter_counts[c]);
        draw_ct_text(ctx, tlabel, tr.origin.x + 6.0 * sc, tr.origin.y + 1.0 * sc,
                     tr.size.width - 12.0 * sc, tr.size.height,
                     12.0 * sc, active_tab ? 1 : 0, 1,
                     active_tab ? 0.96 : 0.72,
                     active_tab ? 0.99 : 0.80,
                     active_tab ? 1.00 : 0.88,
                     active_tab ? 1.00 : 0.90);
    }

    /* Level Rows (y = py + 102*sc, row_h = 28.0*sc; all 19 Act-3 levels fit cleanly) */
    CGFloat list_x = px + 18.0 * sc;
    CGFloat list_y = py + 102.0 * sc;
    CGFloat list_w = pw - 36.0 * sc;
    CGFloat row_h  = 28.0 * sc;
    int ch = ui->chapter;
    if (ch < 0 || ch >= ui->chapter_count)
        ch = 0;
    int count = ui->chapter_counts[ch];

    for (int r = 0; r < count; r++) {
        int gidx = ui->chapter_rows[ch][r];
        if (gidx < 0 || gidx >= ui->level_count)
            continue;
        const EfbbLevelInfo *lv = &ui->levels[gidx];
        int is_sel = (r == ui->selected_in_chapter);
        int is_cur = (gidx == ui->current_index);

        CGRect rr = CGRectMake(list_x, list_y + r * row_h, list_w, row_h - 2.0 * sc);
        if (is_sel) {
            add_rounded_rect(ctx, rr, 6.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.16, 0.34, 0.48, 0.92);
            CGContextFillPath(ctx);
            add_rounded_rect(ctx, rr, 6.0 * sc);
            CGContextSetRGBStrokeColor(ctx, 0.45, 0.85, 1.00, 0.95);
            CGContextSetLineWidth(ctx, 1.4 * sc);
            CGContextStrokePath(ctx);

            CGRect bar = CGRectMake(rr.origin.x + 4.0 * sc, rr.origin.y + 4.0 * sc,
                                    3.5 * sc, rr.size.height - 8.0 * sc);
            add_rounded_rect(ctx, bar, 1.8 * sc);
            CGContextSetRGBFillColor(ctx, 0.40, 0.88, 1.00, 1.0);
            CGContextFillPath(ctx);
        } else if (r & 1) {
            add_rounded_rect(ctx, rr, 5.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.08, 0.11, 0.15, 0.55);
            CGContextFillPath(ctx);
        }

        /* Global 1-based level number */
        char num_buf[12];
        snprintf(num_buf, sizeof num_buf, "%02d", gidx + 1);
        draw_ct_text(ctx, num_buf,
                     rr.origin.x + 14.0 * sc, rr.origin.y,
                     32.0 * sc, rr.size.height,
                     12.0 * sc, 1, 0,
                     is_sel ? 0.55 : 0.45,
                     is_sel ? 0.90 : 0.60,
                     is_sel ? 1.00 : 0.72, 0.95);

        /* Human-readable level title */
        draw_ct_text(ctx, lv->title,
                     rr.origin.x + 50.0 * sc, rr.origin.y,
                     rr.size.width * 0.54, rr.size.height,
                     13.5 * sc, is_sel ? 1 : 0, 0,
                     is_sel ? 0.98 : (lv->is_cutscene ? 0.68 : 0.88),
                     is_sel ? 0.99 : (lv->is_cutscene ? 0.74 : 0.92),
                     is_sel ? 1.00 : (lv->is_cutscene ? 0.82 : 0.96), 0.98);

        /* Active level badge or cutscene tag */
        if (is_cur) {
            CGRect pill = CGRectMake(rr.origin.x + rr.size.width - 252.0 * sc,
                                     rr.origin.y + 4.0 * sc,
                                     68.0 * sc, rr.size.height - 8.0 * sc);
            add_rounded_rect(ctx, pill, 4.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.14, 0.46, 0.34, 0.92);
            CGContextFillPath(ctx);
            draw_ct_text(ctx, "ACTIVE", pill.origin.x, pill.origin.y,
                         pill.size.width, pill.size.height,
                         10.0 * sc, 1, 1, 0.78, 1.00, 0.88, 1.0);
        }

        /* Internal XDF map identifier on the right */
        draw_ct_text(ctx, lv->id,
                     rr.origin.x + rr.size.width - 176.0 * sc, rr.origin.y,
                     164.0 * sc, rr.size.height,
                     11.5 * sc, 0, 0,
                     is_sel ? 0.76 : 0.50,
                     is_sel ? 0.92 : 0.64,
                     is_sel ? 1.00 : 0.74, 0.92);
    }

    /* Footer controls bar */
    CGRect ftr = CGRectMake(px + 2.0 * sc, py + ph - 40.0 * sc, pw - 4.0 * sc, 38.0 * sc);
    add_rounded_rect(ctx, ftr, 10.0 * sc);
    CGContextSetRGBFillColor(ctx, 0.08, 0.12, 0.17, 0.95);
    CGContextFillPath(ctx);

    draw_ct_text(ctx,
                 "[Up/Down] Select   [Left/Right / 1-4 / Tab] Chapter   [Enter / Click / A] Load   [F3/F4] Prev/Next   [Esc / F2 / B] Close",
                 ftr.origin.x + 12.0 * sc, ftr.origin.y + 1.0 * sc,
                 ftr.size.width - 24.0 * sc, ftr.size.height,
                 11.2 * sc, 0, 1, 0.72, 0.84, 0.94, 0.95);
}

id<MTLTexture> nv2a_glyphs_render_osd(id<MTLDevice> device,
                                      uint32_t tex_w, uint32_t tex_h,
                                      int show_panel,
                                      const EfbbWarpUiSnapshot *warp_ui,
                                      const char *toast_text,
                                      float toast_alpha,
                                      int active_glyph_style,
                                      int mkb_captured,
                                      const char *controller_name,
                                      double present_fps)
{
    int show_warp = (warp_ui && warp_ui->open) ? 1 : 0;
    int show_mods = efbb_mod_manager_is_open();
    if (!device || !tex_w || !tex_h)
        return nil;
    if (!show_panel && !show_warp && !show_mods
        && (!toast_text || !*toast_text || toast_alpha <= 0.01f))
        return nil;

    @autoreleasepool {
        uint8_t *px = NULL;
        CGContextRef ctx = create_bgra_context(tex_w, tex_h, &px);
        if (!ctx)
            return nil;

        CGFloat W = (CGFloat)tex_w;
        CGFloat H = (CGFloat)tex_h;
        CGFloat sc = H / 1080.0; /* Scale cleanly across 1080p / 1440p / 2160p */
        if (sc < 0.75) sc = 0.75;

        /* 1. F1 mod desk, or the F2 level list when the desk is closed. */
        if (show_mods) {
            ModManagerView mods_view;
            efbb_mod_manager_view(&mods_view);
            mod_manager_draw(ctx, (double)W, (double)H, &mods_view);
        } else if (show_warp)
            draw_level_select_overlay(ctx, W, H, warp_ui);

        /* 2. Top-Center Toast Notification Pill */
        if (toast_text && *toast_text && toast_alpha > 0.01f) {
            CGFloat pw = fmin(W * 0.65, (CGFloat)(strlen(toast_text) * 11.0 + 72.0) * sc);
            if (pw < 260.0 * sc) pw = 260.0 * sc;
            CGFloat ph = 42.0 * sc;
            CGRect pill = CGRectMake((W - pw) * 0.5, 24.0 * sc, pw, ph);

            add_rounded_rect(ctx, pill, 10.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.07, 0.09, 0.12, 0.88 * toast_alpha);
            CGContextFillPath(ctx);

            add_rounded_rect(ctx, pill, 10.0 * sc);
            CGContextSetRGBStrokeColor(ctx, 0.42, 0.76, 0.96, 0.92 * toast_alpha);
            CGContextSetLineWidth(ctx, 1.8 * sc);
            CGContextStrokePath(ctx);

            /* Left Butcher Bay indicator bar */
            CGRect bar = CGRectMake(pill.origin.x + 8.0 * sc, pill.origin.y + 8.0 * sc,
                                    4.0 * sc, ph - 16.0 * sc);
            add_rounded_rect(ctx, bar, 2.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.36, 0.80, 1.00, 0.95 * toast_alpha);
            CGContextFillPath(ctx);

            draw_ct_text(ctx, toast_text, pill.origin.x + 18.0 * sc, pill.origin.y + 1.0 * sc,
                         pill.size.width - 26.0 * sc, ph, 17.0 * sc, 1, 1,
                         0.94, 0.97, 1.00, toast_alpha);
        }

        /* 3. F10 Live Settings & Controls Overlay Panel (Top-Left) */
        if (show_panel && !show_warp && !show_mods) {
            const Nv2aRenderConfig *cfg = nv2a_render_config_get();
            CGFloat panel_w = 488.0 * sc;
            CGFloat panel_h = 540.0 * sc;
            CGRect box = CGRectMake(26.0 * sc, 26.0 * sc, panel_w, panel_h);

            add_rounded_rect(ctx, box, 12.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.06, 0.08, 0.11, 0.88);
            CGContextFillPath(ctx);

            add_rounded_rect(ctx, box, 12.0 * sc);
            CGContextSetRGBStrokeColor(ctx, 0.48, 0.64, 0.74, 0.85);
            CGContextSetLineWidth(ctx, 1.8 * sc);
            CGContextStrokePath(ctx);

            /* Header strip */
            CGRect hdr = CGRectMake(box.origin.x + 1.5 * sc, box.origin.y + 1.5 * sc,
                                    panel_w - 3.0 * sc, 38.0 * sc);
            add_rounded_rect(ctx, hdr, 10.0 * sc);
            CGContextSetRGBFillColor(ctx, 0.13, 0.19, 0.25, 0.95);
            CGContextFillPath(ctx);

            draw_ct_text(ctx, "BUTCHER BAY METAL  //  LIVE CONTROLS & GRAPHICS",
                         hdr.origin.x + 14.0 * sc, hdr.origin.y + 2.0 * sc,
                         hdr.size.width - 28.0 * sc, hdr.size.height,
                         13.5 * sc, 1, 0, 0.74, 0.90, 1.00, 1.0);

            char lines[20][128];
            char lv_label[96];
            int n = 0;
            const char *gmode = (cfg->glyph_style < 0) ? "Auto" : nv2a_glyphs_style_name(cfg->glyph_style);
            efbb_warp_current_label(lv_label, sizeof lv_label);
            snprintf(lines[n++], sizeof lines[0], "Frame Rate: %.1f FPS  |  Aspect: %s  |  4x MSAA + 16x AF",
                     present_fps, cfg->widescreen ? "16:9 Hor+" : "4:3");
            snprintf(lines[n++], sizeof lines[0], "Level: %s", lv_label);
            snprintf(lines[n++], sizeof lines[0], "Input: %s  |  Glyphs: %s (%s)",
                     controller_name ? controller_name : "Unknown",
                     nv2a_glyphs_style_name(active_glyph_style), gmode);
            snprintf(lines[n++], sizeof lines[0], "Stick: DZ %.0f%% Sens %.2fx  |  Mouse: %.2fx (%s)",
                     cfg->stick_deadzone * 100.0f, cfg->stick_sensitivity, cfg->mkb_sensitivity,
                     mkb_captured ? "LOCKED" : "Free");
            snprintf(lines[n++], sizeof lines[0], "---------------------------------------------------------------");
            snprintf(lines[n++], sizeof lines[0], "[F1]  Mod Manager          |  Pad: Share or Touchpad");
            snprintf(lines[n++], sizeof lines[0], "[F2]  Level Select Menu   |  [F3/F4] Prev/Next Level (Shift: Act)");
            snprintf(lines[n++], sizeof lines[0], "[F5]  Hybrid RT Shadows:  %s  |  [Shift+F5] XDR HDR: %s",
                     cfg->enable_hybrid_rt_shadows ? "ON " : "OFF",
                     cfg->enable_hdr_display ? "ON " : "OFF");
            snprintf(lines[n++], sizeof lines[0], "[F6]  MetalFX 4K Spatial: %s",
                     cfg->enable_metalfx_spatial ? "ON " : "OFF");
            snprintf(lines[n++], sizeof lines[0], "[F7]  CAS Sharpening:     %s (%.2f)  |  [Shift+F7/F8] Sens -/+",
                     cfg->enable_cas ? "ON " : "OFF", cfg->cas_sharpness);
            snprintf(lines[n++], sizeof lines[0], "[F8]  Procedural Detail:  %s  (all toggles saved to settings.ini)",
                     cfg->enable_procedural_detail ? "ON " : "OFF");
            snprintf(lines[n++], sizeof lines[0], "[F9]  Mouse+KB FPS Lock   |  [F10] Toggle This Overlay");
            snprintf(lines[n++], sizeof lines[0], "[F11 / Cmd+F] Fullscreen  |  [F12] Glyphs  [Shift+F12] Aspect");
            snprintf(lines[n++], sizeof lines[0], "---------------------------------------------------------------");
            snprintf(lines[n++], sizeof lines[0], "PS4/PS5:  [X] Jump   [O] Reload   [Sq] Use   [Tri] Next Wpn");
            snprintf(lines[n++], sizeof lines[0], "          [L2/R2] Block/Fire  [L1/R1] Zoom/Light  [L3/R3] Crouch/Eye");
            snprintf(lines[n++], sizeof lines[0], "PC MKB:   [WASD] Move  [Mouse] Look  [LMB/RMB] Fire/Block");
            snprintf(lines[n++], sizeof lines[0], "          [Space] Jump  [E] Use  [R] Reload  [Q/Whl] Wpn  [F] Light");
            snprintf(lines[n++], sizeof lines[0], "          [C/Ctrl] Crouch  [V/Shf] Eyeshine  [Z/MMB] Zoom  [Tab] Obj");
            snprintf(lines[n++], sizeof lines[0], "Tip: Turning on a PS4/Xbox pad auto-switches glyphs immediately.");

            CGFloat row_y = box.origin.y + 48.0 * sc;
            CGFloat row_h = 23.6 * sc;
            for (int i = 0; i < n; i++) {
                int is_sep = (lines[i][0] == '-');
                int is_hdr = (i < 4);
                draw_ct_text(ctx, lines[i],
                             box.origin.x + 16.0 * sc, row_y + i * row_h,
                             panel_w - 32.0 * sc, row_h,
                             (is_sep ? 10.0 : 12.2) * sc,
                             is_hdr ? 1 : 0, 0,
                             is_sep ? 0.38 : (is_hdr ? 0.92 : 0.84),
                             is_sep ? 0.48 : (is_hdr ? 0.96 : 0.90),
                             is_sep ? 0.56 : 1.00,
                             is_sep ? 0.60 : 0.96);
            }
        }

        CGContextRelease(ctx);

        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:tex_w
                                                                                     height:tex_h
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        id<MTLTexture> tex = [device newTextureWithDescriptor:td];
        if (tex) {
            [tex replaceRegion:MTLRegionMake2D(0, 0, tex_w, tex_h)
                   mipmapLevel:0
                     withBytes:px
                   bytesPerRow:(size_t)tex_w * 4u];
        }
        free(px);
        return tex;
    }
}
