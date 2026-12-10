/* Metal mod desk, drawn to match the in-game manager plate: a header, the
 * load order on the left, the selected mod on the right. Numbers on the
 * plate come from the mod files, not from a mock caption.
 */
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "mod_manager_draw.h"
#include "awesome_fx_grade.h"

static CGContextRef create_bgra(int w, int h, uint8_t **pixels_out)
{
    size_t row_bytes = (size_t)w * 4u;
    uint8_t *buf = (uint8_t *)calloc(1, row_bytes * (size_t)h);
    CGColorSpaceRef cs;
    CGBitmapInfo info;
    CGContextRef ctx;

    if (buf == NULL)
        return NULL;
    cs = CGColorSpaceCreateDeviceRGB();
    info = (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little;
    ctx = CGBitmapContextCreate(buf, (size_t)w, (size_t)h, 8, row_bytes, cs, info);
    CGColorSpaceRelease(cs);
    if (ctx == NULL) {
        free(buf);
        return NULL;
    }
    CGContextSetAllowsAntialiasing(ctx, true);
    CGContextSetShouldAntialias(ctx, true);
    CGContextTranslateCTM(ctx, 0.0, (CGFloat)h);
    CGContextScaleCTM(ctx, 1.0, -1.0);
    *pixels_out = buf;
    return ctx;
}

static void add_round(CGContextRef ctx, CGRect r, CGFloat rad)
{
    CGFloat x0, y0, x1, y1;

    if (rad > r.size.width * 0.5)
        rad = r.size.width * 0.5;
    if (rad > r.size.height * 0.5)
        rad = r.size.height * 0.5;
    x0 = r.origin.x;
    y0 = r.origin.y;
    x1 = x0 + r.size.width;
    y1 = y0 + r.size.height;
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

static void fill_round(CGContextRef ctx, CGRect r, CGFloat rad,
                       CGFloat cr, CGFloat cg, CGFloat cb, CGFloat ca)
{
    add_round(ctx, r, rad);
    CGContextSetRGBFillColor(ctx, cr, cg, cb, ca);
    CGContextFillPath(ctx);
}

static void stroke_round(CGContextRef ctx, CGRect r, CGFloat rad, CGFloat width,
                         CGFloat cr, CGFloat cg, CGFloat cb, CGFloat ca)
{
    add_round(ctx, r, rad);
    CGContextSetRGBStrokeColor(ctx, cr, cg, cb, ca);
    CGContextSetLineWidth(ctx, width);
    CGContextStrokePath(ctx);
}

static NSFont *ui_font(CGFloat size, int weight)
{
    NSFont *font = nil;

    if (weight >= 2)
        font = [NSFont fontWithName:@"AvenirNextCondensed-Bold" size:size];
    else if (weight == 1)
        font = [NSFont fontWithName:@"AvenirNextCondensed-DemiBold" size:size];
    else
        font = [NSFont fontWithName:@"AvenirNextCondensed-Medium" size:size];
    if (font == nil)
        font = [NSFont systemFontOfSize:size
                                  weight:(weight ? NSFontWeightBold : NSFontWeightMedium)];
    return font;
}

static void draw_line(CGContextRef ctx, const char *utf8, CGFloat x, CGFloat y,
                      CGFloat w, CGFloat h, CGFloat size, int weight, int center,
                      int mono, CGFloat kern, CGFloat cr, CGFloat cg, CGFloat cb, CGFloat ca)
{
    if (utf8 == NULL || utf8[0] == '\0')
        return;
    @autoreleasepool {
        NSString *str = [NSString stringWithUTF8String:utf8];
        NSFont *font;
        CGColorRef col;
        NSDictionary *attrs;
        NSAttributedString *attr;
        CTLineRef line;
        CGFloat ascent = 0, descent = 0, leading = 0;
        double tw;
        CGFloat draw_x, baseline;

        if (str == nil)
            return;
        font = mono ? [NSFont fontWithName:@"Menlo-Bold" size:size] : ui_font(size, weight);
        if (font == nil)
            font = [NSFont monospacedSystemFontOfSize:size weight:NSFontWeightMedium];
        col = CGColorCreateGenericRGB(cr, cg, cb, ca);
        attrs = @{
            (id)kCTFontAttributeName: font,
            (id)kCTForegroundColorAttributeName: (__bridge id)col,
            (id)kCTKernAttributeName: @(kern),
        };
        attr = [[NSAttributedString alloc] initWithString:str attributes:attrs];
        line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attr);
        tw = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);
        if (center == 2)
            draw_x = x + w - (CGFloat)tw;
        else if (center == 1)
            draw_x = x + (w - (CGFloat)tw) * 0.5;
        else
            draw_x = x;
        baseline = y + h * 0.5 + (ascent - descent) * 0.42;
        CGContextSaveGState(ctx);
        CGContextTranslateCTM(ctx, draw_x, baseline);
        CGContextScaleCTM(ctx, 1.0, -1.0);
        CGContextSetTextPosition(ctx, 0.0, 0.0);
        CTLineDraw(line, ctx);
        CGContextRestoreGState(ctx);
        CFRelease(line);
        CGColorRelease(col);
    }
}

static void draw_wrapped(CGContextRef ctx, const char *utf8, CGRect box,
                         CGFloat size, CGFloat cr, CGFloat cg, CGFloat cb, CGFloat ca)
{
    if (utf8 == NULL || utf8[0] == '\0')
        return;
    @autoreleasepool {
        NSString *str = [NSString stringWithUTF8String:utf8];
        NSFont *font = ui_font(size, 0);
        CGColorRef col;
        NSDictionary *attrs;
        NSAttributedString *attr;
        CTFramesetterRef setter;
        CGMutablePathRef path;
        CTFrameRef frame;

        if (str == nil)
            return;
        col = CGColorCreateGenericRGB(cr, cg, cb, ca);
        attrs = @{
            (id)kCTFontAttributeName: font,
            (id)kCTForegroundColorAttributeName: (__bridge id)col,
        };
        attr = [[NSAttributedString alloc] initWithString:str attributes:attrs];
        setter = CTFramesetterCreateWithAttributedString((__bridge CFAttributedStringRef)attr);
        CGContextSaveGState(ctx);
        CGContextTranslateCTM(ctx, box.origin.x, box.origin.y + box.size.height);
        CGContextScaleCTM(ctx, 1.0, -1.0);
        path = CGPathCreateMutable();
        CGPathAddRect(path, NULL, CGRectMake(0, 0, box.size.width, box.size.height));
        frame = CTFramesetterCreateFrame(setter, CFRangeMake(0, 0), path, NULL);
        CTFrameDraw(frame, ctx);
        CGContextRestoreGState(ctx);
        CFRelease(frame);
        CGPathRelease(path);
        CFRelease(setter);
        CGColorRelease(col);
    }
}

static void upper_copy(char *dst, size_t n, const char *src)
{
    size_t i;

    if (n == 0)
        return;
    for (i = 0; i + 1 < n && src != NULL && src[i] != '\0'; i++) {
        char c = src[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        dst[i] = c;
    }
    dst[i] = '\0';
}

static void draw_grid(CGContextRef ctx, CGRect r, CGFloat step, CGFloat ca)
{
    CGFloat x, y;

    CGContextSaveGState(ctx);
    CGContextClipToRect(ctx, r);
    CGContextSetRGBStrokeColor(ctx, 0.35, 0.55, 0.62, ca);
    CGContextSetLineWidth(ctx, 1.0);
    for (x = r.origin.x; x < CGRectGetMaxX(r); x += step) {
        CGContextMoveToPoint(ctx, x, r.origin.y);
        CGContextAddLineToPoint(ctx, x, CGRectGetMaxY(r));
    }
    for (y = r.origin.y; y < CGRectGetMaxY(r); y += step) {
        CGContextMoveToPoint(ctx, r.origin.x, y);
        CGContextAddLineToPoint(ctx, CGRectGetMaxX(r), y);
    }
    CGContextStrokePath(ctx);
    CGContextRestoreGState(ctx);
}

static void draw_bolts(CGContextRef ctx, CGRect r, CGFloat s)
{
    CGFloat inset = 10.0 * s;
    CGFloat rad = 3.2 * s;
    CGPoint pts[4];
    int i;

    pts[0] = CGPointMake(r.origin.x + inset, r.origin.y + inset);
    pts[1] = CGPointMake(CGRectGetMaxX(r) - inset, r.origin.y + inset);
    pts[2] = CGPointMake(r.origin.x + inset, CGRectGetMaxY(r) - inset);
    pts[3] = CGPointMake(CGRectGetMaxX(r) - inset, CGRectGetMaxY(r) - inset);
    for (i = 0; i < 4; i++) {
        CGRect dot = CGRectMake(pts[i].x - rad, pts[i].y - rad, rad * 2.0, rad * 2.0);
        CGContextSetRGBFillColor(ctx, 0.16, 0.18, 0.20, 1);
        CGContextFillEllipseInRect(ctx, dot);
        CGContextSetRGBStrokeColor(ctx, 0.45, 0.50, 0.54, 0.9);
        CGContextSetLineWidth(ctx, 1.0);
        CGContextStrokeEllipseInRect(ctx, dot);
    }
}

static void draw_bay_background(CGContextRef ctx, CGFloat W, CGFloat H, CGFloat s)
{
    CGFloat y;
    int i;

    CGContextSetRGBFillColor(ctx, 0.035, 0.046, 0.056, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, W, H));

    for (i = 0; i < 3; i++) {
        CGFloat yy = 2.0 * s + (CGFloat)i * 7.0 * s;
        fill_round(ctx, CGRectMake(-10.0 * s, yy, W + 20.0 * s, 5.5 * s), 2.0 * s,
                   0.10 + i * 0.015, 0.13, 0.15, 1);
        CGContextSetRGBStrokeColor(ctx, 0.45, 0.55, 0.60, 0.35);
        CGContextSetLineWidth(ctx, 1.0);
        CGContextMoveToPoint(ctx, 0, yy + 1.2 * s);
        CGContextAddLineToPoint(ctx, W, yy + 1.2 * s);
        CGContextStrokePath(ctx);
    }

    CGContextSetRGBStrokeColor(ctx, 0.14, 0.18, 0.22, 0.9);
    CGContextSetLineWidth(ctx, 10.0 * s);
    for (y = 0; y < H; y += 70.0 * s) {
        CGContextMoveToPoint(ctx, 14.0 * s, y);
        CGContextAddLineToPoint(ctx, 14.0 * s, y + 48.0 * s);
        CGContextMoveToPoint(ctx, W - 14.0 * s, y + 16.0 * s);
        CGContextAddLineToPoint(ctx, W - 14.0 * s, y + 64.0 * s);
    }
    CGContextStrokePath(ctx);

    for (i = 0; i < 7; i++) {
        CGFloat yy = H - 92.0 * s + (CGFloat)i * 12.0 * s;
        CGContextSetRGBFillColor(ctx, 0.06, 0.075, 0.09, 1);
        CGContextFillRect(ctx, CGRectMake(0, yy, W, 7.0 * s));
        CGContextSetRGBStrokeColor(ctx, 0.22, 0.28, 0.32, 0.45);
        CGContextSetLineWidth(ctx, 1.0);
        CGContextMoveToPoint(ctx, 0, yy);
        CGContextAddLineToPoint(ctx, W, yy);
        CGContextStrokePath(ctx);
    }
}

static void fill_metal(CGContextRef ctx, CGRect r, CGFloat rad)
{
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGFloat comps[] = {
        0.20, 0.24, 0.28, 0.98,
        0.10, 0.13, 0.16, 0.98,
        0.14, 0.17, 0.20, 0.98,
    };
    CGFloat locs[] = { 0.0, 0.42, 1.0 };
    CGGradientRef g = CGGradientCreateWithColorComponents(cs, comps, locs, 3);
    CGFloat y;

    CGContextSaveGState(ctx);
    add_round(ctx, r, rad);
    CGContextClip(ctx);
    CGContextDrawLinearGradient(ctx, g,
                                CGPointMake(r.origin.x, r.origin.y),
                                CGPointMake(r.origin.x, CGRectGetMaxY(r)), 0);
    CGContextSetLineWidth(ctx, 1.0);
    for (y = r.origin.y; y < CGRectGetMaxY(r); y += 3.0) {
        CGContextSetRGBStrokeColor(ctx, 0.75, 0.82, 0.88, (((int)y) & 2) ? 0.035 : 0.012);
        CGContextMoveToPoint(ctx, r.origin.x, y);
        CGContextAddLineToPoint(ctx, CGRectGetMaxX(r), y);
    }
    CGContextStrokePath(ctx);
    CGContextRestoreGState(ctx);
    CGGradientRelease(g);
    CGColorSpaceRelease(cs);
}

static void draw_corners(CGContextRef ctx, CGRect r, CGFloat s)
{
    CGFloat arm = 22.0 * s;
    CGFloat thick = 2.4 * s;
    CGFloat inset = 8.0 * s;
    CGPoint origin[4];
    int dx[4] = { 1, -1, 1, -1 };
    int dy[4] = { 1, 1, -1, -1 };
    int i;

    origin[0] = CGPointMake(r.origin.x + inset, r.origin.y + inset);
    origin[1] = CGPointMake(CGRectGetMaxX(r) - inset, r.origin.y + inset);
    origin[2] = CGPointMake(r.origin.x + inset, CGRectGetMaxY(r) - inset);
    origin[3] = CGPointMake(CGRectGetMaxX(r) - inset, CGRectGetMaxY(r) - inset);
    CGContextSetRGBStrokeColor(ctx, 0.62, 0.72, 0.78, 0.85);
    CGContextSetLineWidth(ctx, thick);
    CGContextSetLineCap(ctx, kCGLineCapSquare);
    for (i = 0; i < 4; i++) {
        CGContextMoveToPoint(ctx, origin[i].x + arm * dx[i], origin[i].y);
        CGContextAddLineToPoint(ctx, origin[i].x, origin[i].y);
        CGContextAddLineToPoint(ctx, origin[i].x, origin[i].y + arm * dy[i]);
    }
    CGContextStrokePath(ctx);
}

static void draw_plate(CGContextRef ctx, CGRect r, CGFloat rad, CGFloat s)
{
    fill_round(ctx, CGRectOffset(r, 0, 6.0 * s), rad, 0.0, 0.0, 0.0, 0.50);
    fill_metal(ctx, r, rad);
    fill_round(ctx, CGRectMake(r.origin.x + rad, r.origin.y + 1.5 * s,
                               r.size.width - rad * 2.0, 2.0 * s),
               1.0, 0.55, 0.65, 0.72, 0.28);
    stroke_round(ctx, r, rad, 1.8 * s, 0.48, 0.56, 0.62, 0.95);
    stroke_round(ctx, CGRectInset(r, 5.0 * s, 5.0 * s), rad * 0.55, 1.0,
                 0.16, 0.20, 0.24, 0.9);
    draw_corners(ctx, r, s);
    draw_bolts(ctx, r, s);
}

static void draw_tri(CGContextRef ctx, CGFloat cx, CGFloat cy, CGFloat s, int up, int hot)
{
    CGFloat h = 5.5 * s;
    CGFloat w = 7.0 * s;

    CGContextBeginPath(ctx);
    if (up) {
        CGContextMoveToPoint(ctx, cx, cy - h);
        CGContextAddLineToPoint(ctx, cx + w, cy + h * 0.6);
        CGContextAddLineToPoint(ctx, cx - w, cy + h * 0.6);
    } else {
        CGContextMoveToPoint(ctx, cx, cy + h);
        CGContextAddLineToPoint(ctx, cx + w, cy - h * 0.6);
        CGContextAddLineToPoint(ctx, cx - w, cy - h * 0.6);
    }
    CGContextClosePath(ctx);
    if (hot)
        CGContextSetRGBFillColor(ctx, 0.45, 0.90, 1.0, 1);
    else
        CGContextSetRGBFillColor(ctx, 0.45, 0.55, 0.62, 0.85);
    CGContextFillPath(ctx);
}

static void draw_pill(CGContextRef ctx, CGRect r, int on, CGFloat s)
{
    CGFloat knob = r.size.height - 6.0 * s;
    CGFloat kx = on ? CGRectGetMaxX(r) - knob - 3.0 * s : r.origin.x + 3.0 * s;

    if (on)
        fill_round(ctx, r, r.size.height * 0.5, 0.05, 0.45, 0.55, 1);
    else
        fill_round(ctx, r, r.size.height * 0.5, 0.16, 0.18, 0.20, 1);
    stroke_round(ctx, r, r.size.height * 0.5, 1.4 * s,
                 on ? 0.35 : 0.35, on ? 0.85 : 0.42, on ? 0.95 : 0.46, 1);
    CGContextSetRGBFillColor(ctx, on ? 0.75 : 0.55, on ? 0.95 : 0.60, on ? 1.0 : 0.64, 1);
    CGContextFillEllipseInRect(ctx, CGRectMake(kx, r.origin.y + 3.0 * s, knob, knob));
    draw_line(ctx, on ? "ON" : "OFF",
              on ? r.origin.x + 8.0 * s : r.origin.x + knob + 2.0 * s,
              r.origin.y, on ? r.size.width * 0.48 : r.size.width * 0.55, r.size.height,
              12.0 * s, 2, 0, 0, 0.6,
              on ? 0.85 : 0.62, on ? 0.96 : 0.68, on ? 1.0 : 0.72, 1);
}

static int name_has(const char *name, const char *word)
{
    return name != NULL && word != NULL && strcasestr(name, word) != NULL;
}

static int row_is(const ModCatalogRow *row, const char *word)
{
    return name_has(row->name, word) || name_has(row->folder, word);
}

static const char *schematic_caption(const ModCatalogRow *row)
{
    if (row_is(row, "Awesome") || row_is(row, "awesome-fx"))
        return "SCHEMATIC:  BEFORE  |  AFTER    SAT -0.20  CURVE 0.15";
    if (row_is(row, "Ultrawide") || row_is(row, "ultrawide"))
        return "SCHEMATIC:  4:3  |  2.35 HOR+";
    if (row_is(row, "Widescreen") || name_has(row->folder, "widescreen"))
        return "SCHEMATIC:  16:10 HOR+    ·    4:3 HUD SAFE";
    if (name_has(row->name, "Zoom"))
        return "SCHEMATIC:  NARROWER FIELD OF VIEW";
    if (name_has(row->name, "Dutch"))
        return "SCHEMATIC:  ROLLED CAMERA";
    if (name_has(row->name, "Shoulder"))
        return "SCHEMATIC:  CAMERA OFFSET";
    return "SCHEMATIC:  HOOK TARGET";
}

static CGRect aspect_frame(CGRect well, CGFloat aspect, CGFloat s)
{
    CGRect inner = CGRectInset(well, 16.0 * s, 14.0 * s);
    CGFloat fw = inner.size.width;
    CGFloat fh = fw / aspect;

    if (fh > inner.size.height) {
        fh = inner.size.height;
        fw = fh * aspect;
    }
    return CGRectMake(CGRectGetMidX(inner) - fw * 0.5,
                      CGRectGetMidY(inner) - fh * 0.5, fw, fh);
}

static void draw_grade_split(CGContextRef ctx, CGRect well, CGFloat s)
{
    static const uint8_t swatch[5][3] = {
        { 40, 28, 18 },
        { 180, 140, 70 },
        { 80, 120, 190 },
        { 210, 230, 255 },
        { 40, 40, 220 }
    };
    CGRect inner = CGRectInset(well, 10.0 * s, 8.0 * s);
    CGFloat mid = CGRectGetMidX(inner);
    CGFloat label_h = 16.0 * s;
    int rows = 5;
    int i;
    CGFloat bar_h;
    CGFloat gap = 3.0 * s;

    draw_line(ctx, "BEFORE", inner.origin.x, inner.origin.y,
              mid - inner.origin.x - 4.0 * s, label_h,
              11.0 * s, 0, 0, 0, 0.3, 0.55, 0.64, 0.70, 1);
    draw_line(ctx, "AFTER", mid + 4.0 * s, inner.origin.y,
              CGRectGetMaxX(inner) - mid - 4.0 * s, label_h,
              11.0 * s, 0, 0, 0, 0.3, 0.98, 0.74, 0.28, 1);
    bar_h = (inner.size.height - label_h - gap * (CGFloat)rows) / (CGFloat)rows;
    if (bar_h < 4.0 * s)
        bar_h = 4.0 * s;
    for (i = 0; i < rows; i++) {
        uint8_t ob, og, orr;
        CGFloat by = inner.origin.y + label_h + (CGFloat)i * (bar_h + gap);
        CGRect left = CGRectMake(inner.origin.x, by, mid - inner.origin.x - 6.0 * s, bar_h);
        CGRect right = CGRectMake(mid + 6.0 * s, by,
                                  CGRectGetMaxX(inner) - mid - 6.0 * s, bar_h);

        CGContextSetRGBFillColor(ctx,
                                 swatch[i][2] / 255.0,
                                 swatch[i][1] / 255.0,
                                 swatch[i][0] / 255.0, 1);
        CGContextFillRect(ctx, left);
        efbb_awesome_fx_color(swatch[i][0], swatch[i][1], swatch[i][2], &ob, &og, &orr);
        CGContextSetRGBFillColor(ctx, orr / 255.0, og / 255.0, ob / 255.0, 1);
        CGContextFillRect(ctx, right);
    }
    CGContextSetRGBStrokeColor(ctx, 0.98, 0.74, 0.28, 1);
    CGContextSetLineWidth(ctx, 1.0 * s);
    CGContextMoveToPoint(ctx, mid, inner.origin.y);
    CGContextAddLineToPoint(ctx, mid, CGRectGetMaxY(inner));
    CGContextStrokePath(ctx);
}

static void draw_ultrawide_split(CGContextRef ctx, CGRect well, CGFloat s)
{
    CGRect inner = CGRectInset(well, 10.0 * s, 8.0 * s);
    CGFloat mid = CGRectGetMidX(inner);
    CGFloat label_h = 16.0 * s;
    CGRect left_box, right_box, wide, safe;
    CGFloat dash[] = { 4.0 * s, 3.0 * s };
    CGFloat safe_w;

    draw_line(ctx, "4:3", inner.origin.x, inner.origin.y,
              mid - inner.origin.x - 4.0 * s, label_h,
              11.0 * s, 0, 0, 0, 0.3, 0.55, 0.64, 0.70, 1);
    draw_line(ctx, "2.35", mid + 4.0 * s, inner.origin.y,
              CGRectGetMaxX(inner) - mid - 4.0 * s, label_h,
              11.0 * s, 0, 0, 0, 0.3, 0.98, 0.74, 0.28, 1);
    left_box = CGRectMake(inner.origin.x, inner.origin.y + label_h,
                          mid - inner.origin.x - 6.0 * s,
                          inner.size.height - label_h);
    right_box = CGRectMake(mid + 6.0 * s, inner.origin.y + label_h,
                           CGRectGetMaxX(inner) - mid - 6.0 * s,
                           inner.size.height - label_h);
    {
        CGRect fitted = aspect_frame(left_box, 4.0 / 3.0, 1.0);
        CGContextSetRGBStrokeColor(ctx, 0.45, 0.90, 1.0, 0.95);
        CGContextSetLineWidth(ctx, 1.5 * s);
        CGContextStrokeRect(ctx, fitted);
    }
    wide = aspect_frame(right_box, 2.35, 1.0);
    CGContextSetRGBStrokeColor(ctx, 0.45, 0.90, 1.0, 0.95);
    CGContextSetLineWidth(ctx, 1.5 * s);
    CGContextStrokeRect(ctx, wide);
    safe_w = wide.size.height * (4.0 / 3.0);
    if (safe_w > wide.size.width * 0.92)
        safe_w = wide.size.width * 0.92;
    safe = CGRectMake(CGRectGetMidX(wide) - safe_w * 0.5, wide.origin.y,
                      safe_w, wide.size.height);
    CGContextSetRGBStrokeColor(ctx, 0.98, 0.74, 0.28, 1);
    CGContextSetLineWidth(ctx, 1.2 * s);
    CGContextSetLineDash(ctx, 0, dash, 2);
    CGContextStrokeRect(ctx, CGRectInset(safe, 2.0 * s, 2.0 * s));
    CGContextSetLineDash(ctx, 0, NULL, 0);
}

static void draw_schematic(CGContextRef ctx, CGRect well, const ModCatalogRow *row, CGFloat s)
{
    int awesome = row_is(row, "Awesome") || row_is(row, "awesome-fx");
    int ultrawide = row_is(row, "Ultrawide") || row_is(row, "ultrawide");
    int widescreen = row_is(row, "Widescreen") || name_has(row->folder, "widescreen");
    int zoom = name_has(row->name, "Zoom");
    int dutch = name_has(row->name, "Dutch");
    int shoulder = name_has(row->name, "Shoulder");
    CGFloat aspect = widescreen ? (16.0 / 10.0) : (4.0 / 3.0);
    CGRect frame;
    int i;

    fill_round(ctx, well, 6.0 * s, 0.025, 0.04, 0.055, 1);
    draw_grid(ctx, CGRectInset(well, 6.0 * s, 6.0 * s), 18.0 * s, 0.13);
    stroke_round(ctx, well, 6.0 * s, 1.4 * s, 0.38, 0.58, 0.66, 0.95);
    stroke_round(ctx, CGRectInset(well, 4.0 * s, 4.0 * s), 4.0 * s, 1.0,
                 0.15, 0.22, 0.26, 0.8);
    if (awesome) {
        draw_grade_split(ctx, well, s);
        return;
    }
    if (ultrawide) {
        draw_ultrawide_split(ctx, well, s);
        return;
    }

    frame = aspect_frame(well, aspect, s);
    if (zoom)
        frame = CGRectInset(frame, frame.size.width * 0.16, frame.size.height * 0.16);

    CGContextSaveGState(ctx);
    if (dutch) {
        CGContextTranslateCTM(ctx, CGRectGetMidX(frame), CGRectGetMidY(frame));
        CGContextRotateCTM(ctx, -14.0 * 3.14159265 / 180.0);
        CGContextTranslateCTM(ctx, -CGRectGetMidX(frame), -CGRectGetMidY(frame));
    }
    CGContextSetRGBStrokeColor(ctx, 0.45, 0.90, 1.0, 0.95);
    CGContextSetLineWidth(ctx, 1.6 * s);
    CGContextStrokeRect(ctx, frame);
    CGContextSetLineWidth(ctx, 1.0 * s);
    CGContextSetRGBStrokeColor(ctx, 0.35, 0.75, 0.88, 0.55);
    for (i = 1; i <= 3; i++) {
        CGFloat t = (CGFloat)i / 4.5;
        CGContextStrokeRect(ctx, CGRectInset(frame, frame.size.width * t * 0.45,
                                             frame.size.height * t * 0.45));
    }
    CGContextSetRGBStrokeColor(ctx, 0.55, 0.70, 0.78, 0.35);
    CGContextMoveToPoint(ctx, frame.origin.x, CGRectGetMidY(frame));
    CGContextAddLineToPoint(ctx, CGRectGetMaxX(frame), CGRectGetMidY(frame));
    CGContextMoveToPoint(ctx, CGRectGetMidX(frame), frame.origin.y);
    CGContextAddLineToPoint(ctx, CGRectGetMidX(frame), CGRectGetMaxY(frame));
    CGContextStrokePath(ctx);
    if (widescreen) {
        CGFloat safe_w = frame.size.height * (4.0 / 3.0);
        CGRect safe;
        CGFloat dash[] = { 4.0 * s, 3.0 * s };
        if (safe_w > frame.size.width * 0.92)
            safe_w = frame.size.width * 0.92;
        safe = CGRectMake(CGRectGetMidX(frame) - safe_w * 0.5, frame.origin.y,
                          safe_w, frame.size.height);
        CGContextSetRGBStrokeColor(ctx, 0.98, 0.74, 0.28, 1);
        CGContextSetLineWidth(ctx, 1.5 * s);
        CGContextSetLineDash(ctx, 0, dash, 2);
        CGContextStrokeRect(ctx, CGRectInset(safe, 3.0 * s, 3.0 * s));
        CGContextSetLineDash(ctx, 0, NULL, 0);
    }
    if (shoulder) {
        CGFloat cx = CGRectGetMidX(frame) + frame.size.width * 0.22;
        CGFloat cy = CGRectGetMidY(frame) - frame.size.height * 0.12;
        CGContextSetRGBFillColor(ctx, 0.98, 0.74, 0.28, 1);
        CGContextFillEllipseInRect(ctx, CGRectMake(cx - 5.0 * s, cy - 5.0 * s, 10.0 * s, 10.0 * s));
    }
    CGContextRestoreGState(ctx);
}

static void plugin_facts(const ModCatalogRow *row, char *shown, size_t shown_n,
                         char *size_text, size_t size_n)
{
    const char *ext =
#if defined(__APPLE__)
        ".dylib";
#else
        ".so";
#endif
    char path[1200];
    struct stat st;

    if (row->plugin[0] == '\0') {
        snprintf(shown, shown_n, "mods/%s/", row->folder);
        snprintf(size_text, size_n, "NO PLUGIN");
        return;
    }
    snprintf(shown, shown_n, "mods/%s/%s%s", row->folder, row->plugin, ext);
    snprintf(path, sizeof path, "%s/%s%s", row->root, row->plugin, ext);
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
        long long kb = ((long long)st.st_size + 512) / 1024;
        if (st.st_size < 1024)
            snprintf(size_text, size_n, "%lld B", (long long)st.st_size);
        else
            snprintf(size_text, size_n, "%lld KB", kb);
    } else {
        snprintf(size_text, size_n, "NOT BUILT");
    }
}

static void draw_button(CGContextRef ctx, CGRect r, const char *label, int orange, CGFloat s)
{
    if (orange) {
        fill_round(ctx, r, 4.0 * s, 0.78, 0.42, 0.06, 1);
        stroke_round(ctx, r, 4.0 * s, 1.6 * s, 1.0, 0.78, 0.28, 1);
        draw_line(ctx, label, r.origin.x, r.origin.y, r.size.width, r.size.height,
                  15.0 * s, 2, 1, 0, 0.3, 0.12, 0.07, 0.02, 1);
    } else {
        fill_round(ctx, r, 4.0 * s, 0.12, 0.15, 0.18, 1);
        stroke_round(ctx, r, 4.0 * s, 1.4 * s, 0.40, 0.50, 0.58, 1);
        draw_line(ctx, label, r.origin.x, r.origin.y, r.size.width, r.size.height,
                  15.0 * s, 1, 1, 0, 0.4, 0.82, 0.90, 0.94, 1);
    }
}

void mod_manager_draw(void *cg_context, double w, double h, const ModManagerView *view)
{
    CGContextRef ctx = (CGContextRef)cg_context;
    CGFloat W = (CGFloat)w;
    CGFloat H = (CGFloat)h;
    CGFloat sx = W / 1920.0;
    CGFloat sy = H / 1080.0;
    CGFloat s = sy < sx ? sy : sx;
    CGFloat margin = 32.0 * sx;
    CGRect header, left, right;
    CGFloat gap = 18.0 * sx;
    int active = 0;
    int missing = 0;
    int i;
    char status[180];
    char name_up[160];
    const ModCatalogRow *sel = NULL;

    if (ctx == NULL || view == NULL || W < 32 || H < 32)
        return;
    if (s < 0.45)
        s = 0.45;

    for (i = 0; i < view->count; i++) {
        char shown[256], sz[32];
        if (view->rows[i].enabled)
            active++;
        plugin_facts(&view->rows[i], shown, sizeof shown, sz, sizeof sz);
        if (view->rows[i].enabled && strcmp(sz, "NOT BUILT") == 0)
            missing++;
    }
    if (view->banner[0] != '\0')
        snprintf(status, sizeof status, "%s", view->banner);
    else if (missing > 0)
        snprintf(status, sizeof status, "STATUS: %d ACTIVE / %d FOUND  //  %d PLUGIN FILES MISSING",
                 active, view->count, missing);
    else
        snprintf(status, sizeof status, "STATUS: %d ACTIVE / %d FOUND  //  PLUGINS PRESENT",
                 active, view->count);

    draw_bay_background(ctx, W, H, s);

    header = CGRectMake(margin, 22.0 * sy, W - margin * 2.0, 118.0 * sy);
    draw_plate(ctx, header, 6.0 * s, s);
    draw_line(ctx, "ESCAPE FROM BUTCHER BAY",
              header.origin.x + 28.0 * sx, header.origin.y + 10.0 * sy,
              header.size.width * 0.62, 52.0 * sy,
              40.0 * s, 2, 0, 0, 1.6,
              0.78, 0.84, 0.88, 1);
    draw_line(ctx, "MOD MANAGER   —   EFBBMODAPI V1",
              header.origin.x + 28.0 * sx, header.origin.y + 62.0 * sy,
              header.size.width * 0.5, 32.0 * sy,
              16.0 * s, 1, 0, 0, 1.1,
              0.40, 0.82, 0.95, 1);
    draw_line(ctx, status,
              header.origin.x + header.size.width * 0.34, header.origin.y + 64.0 * sy,
              header.size.width * 0.62 - 18.0 * sx, 28.0 * sy,
              13.0 * s, 1, 2, 0, 0.6,
              0.95, 0.70, 0.28, 1);

    {
        CGFloat y = header.origin.y + header.size.height - 14.0 * sy;
        CGContextSetRGBStrokeColor(ctx, 0.25, 0.75, 0.90, 1);
        CGContextSetLineWidth(ctx, 3.0 * s);
        CGContextMoveToPoint(ctx, header.origin.x + 22.0 * sx, y);
        CGContextAddLineToPoint(ctx, header.origin.x + header.size.width * 0.72, y);
        CGContextStrokePath(ctx);
        CGContextSetRGBStrokeColor(ctx, 0.95, 0.62, 0.18, 1);
        CGContextMoveToPoint(ctx, header.origin.x + header.size.width * 0.72, y);
        CGContextAddLineToPoint(ctx, CGRectGetMaxX(header) - 22.0 * sx, y);
        CGContextStrokePath(ctx);
    }

    left = CGRectMake(margin, 156.0 * sy, (W - margin * 2.0 - gap) * 0.48, 760.0 * sy);
    right = CGRectMake(CGRectGetMaxX(left) + gap, left.origin.y,
                       W - margin - (CGRectGetMaxX(left) + gap), left.size.height);
    draw_plate(ctx, left, 8.0 * s, s);
    draw_plate(ctx, right, 8.0 * s, s);
    draw_grid(ctx, CGRectInset(left, 12.0 * s, 12.0 * s), 28.0 * s, 0.07);
    draw_grid(ctx, CGRectInset(right, 12.0 * s, 12.0 * s), 28.0 * s, 0.07);

    draw_line(ctx, "LOAD ORDER  /  ACTIVE MODS",
              left.origin.x + 22.0 * sx, left.origin.y + 14.0 * sy,
              left.size.width - 44.0 * sx, 32.0 * sy,
              18.0 * s, 2, 0, 0, 0.8, 0.82, 0.88, 0.92, 1);
    draw_line(ctx, "PRIORITY",
              left.origin.x + 28.0 * sx, left.origin.y + 48.0 * sy,
              90.0 * sx, 18.0 * sy,
              11.0 * s, 1, 0, 0, 0.8, 0.55, 0.66, 0.74, 0.95);
    draw_line(ctx, "[  MOD NAME  ]",
              left.origin.x + 130.0 * sx, left.origin.y + 48.0 * sy,
              220.0 * sx, 18.0 * sy,
              11.0 * s, 1, 0, 0, 0.8, 0.55, 0.66, 0.74, 0.95);
    draw_line(ctx, "[  STATUS  ]",
              left.origin.x + left.size.width - 250.0 * sx, left.origin.y + 48.0 * sy,
              210.0 * sx, 18.0 * sy,
              11.0 * s, 1, 2, 0, 0.8, 0.55, 0.66, 0.74, 0.95);

    {
        CGFloat row_y = left.origin.y + 78.0 * sy;
        CGFloat row_h = 78.0 * sy;
        int shown = view->count;

        if (shown > 8)
            shown = 8;
        for (i = 0; i < shown; i++) {
            const ModCatalogRow *row = &view->rows[i];
            CGRect rr = CGRectMake(left.origin.x + 16.0 * sx, row_y,
                                   left.size.width - 32.0 * sx, row_h - 8.0 * sy);
            int hot = (i == view->selected);
            char idx[8];
            char label[32];

            snprintf(idx, sizeof idx, "%02d", i + 1);
            upper_copy(name_up, sizeof name_up, row->name);
            if (hot) {
                fill_round(ctx, rr, 4.0 * s, 0.05, 0.12, 0.16, 0.95);
                stroke_round(ctx, CGRectInset(rr, -2.0 * s, -2.0 * s), 6.0 * s, 5.0 * s,
                             0.20, 0.70, 0.85, 0.25);
                stroke_round(ctx, rr, 4.0 * s, 1.8 * s, 0.35, 0.86, 1.0, 1);
            } else {
                fill_round(ctx, rr, 4.0 * s, 0.08, 0.10, 0.12, 0.92);
                stroke_round(ctx, rr, 4.0 * s, 1.0 * s, 0.28, 0.34, 0.40, 0.9);
            }
            draw_line(ctx, idx, rr.origin.x + 12.0 * sx, rr.origin.y,
                      42.0 * sx, rr.size.height, 18.0 * s, 2, 0, 0, 0.4,
                      hot ? 0.45 : 0.55, hot ? 0.90 : 0.70, 1.0, 1);
            draw_tri(ctx, rr.origin.x + 62.0 * sx, rr.origin.y + rr.size.height * 0.36, s, 1, hot);
            draw_tri(ctx, rr.origin.x + 62.0 * sx, rr.origin.y + rr.size.height * 0.68, s, 0, hot);
            draw_line(ctx, name_up, rr.origin.x + 84.0 * sx, rr.origin.y,
                      rr.size.width - 250.0 * sx, rr.size.height,
                      18.0 * s, hot ? 2 : 1, 0, 0, 0.5,
                      hot ? 0.75 : 0.72, hot ? 0.92 : 0.80, hot ? 0.98 : 0.86, 1);
            {
                CGRect pill = CGRectMake(CGRectGetMaxX(rr) - 210.0 * sx,
                                         rr.origin.y + (rr.size.height - 30.0 * s) * 0.5,
                                         86.0 * s, 30.0 * s);
                draw_pill(ctx, pill, row->enabled, s);
            }
            snprintf(label, sizeof label, "·  %s", row->enabled ? "ACTIVE" : "INACTIVE");
            draw_line(ctx, label, CGRectGetMaxX(rr) - 112.0 * sx, rr.origin.y,
                      100.0 * sx, rr.size.height, 12.0 * s, 1, 0, 0, 0.4,
                      row->enabled ? 0.55 : 0.45, row->enabled ? 0.85 : 0.55,
                      row->enabled ? 0.95 : 0.62, 1);
            row_y += row_h;
        }
        if (view->count == 0) {
            draw_line(ctx, "NO MOD FOLDERS IN THIS DIRECTORY",
                      left.origin.x + 24.0 * sx, left.origin.y + 140.0 * sy,
                      left.size.width - 48.0 * sx, 32.0 * sy,
                      16.0 * s, 1, 1, 0, 0.4, 0.65, 0.74, 0.80, 1);
        }
    }

    draw_line(ctx, "PAD   DPAD / STICK MOVES     X TOGGLE     SQUARE APPLY     TRIANGLE REFRESH     CIRCLE BACK",
              left.origin.x + 16.0 * sx, CGRectGetMaxY(left) - 64.0 * sy,
              left.size.width - 32.0 * sx, 22.0 * sy,
              11.0 * s, 1, 1, 0, 0.3, 0.55, 0.82, 0.90, 0.95);
    draw_line(ctx, "KEYS  ARROWS MOVE     SPACE TOGGLE     ENTER APPLY     R REFRESH     ESC BACK",
              left.origin.x + 16.0 * sx, CGRectGetMaxY(left) - 40.0 * sy,
              left.size.width - 32.0 * sx, 22.0 * sy,
              11.0 * s, 1, 1, 0, 0.3, 0.62, 0.74, 0.82, 0.95);

    draw_line(ctx, "MOD DETAILS  —  SELECTED",
              right.origin.x + 22.0 * sx, right.origin.y + 14.0 * sy,
              right.size.width - 44.0 * sx, 32.0 * sy,
              18.0 * s, 2, 0, 0, 0.8, 0.82, 0.88, 0.92, 1);

    if (view->selected >= 0 && view->selected < view->count)
        sel = &view->rows[view->selected];
    if (sel != NULL) {
        char title[192];
        char chip[96];
        char hook_line[192];
        char va_line[128];
        char file_line[256];
        char size_line[128];
        char shown[256];
        char sz[32];
        CGRect chip_r;
        CGRect well;
        CGFloat text_top;

        snprintf(title, sizeof title, "%02d   ", view->selected + 1);
        upper_copy(name_up, sizeof name_up, sel->name);
        strncat(title, name_up, sizeof title - strlen(title) - 1);
        draw_line(ctx, title, right.origin.x + 24.0 * sx, right.origin.y + 52.0 * sy,
                  right.size.width - 48.0 * sx, 40.0 * sy,
                  26.0 * s, 2, 0, 0, 0.8, 0.40, 0.86, 0.98, 1);

        snprintf(chip, sizeof chip, "STATUS:  %s    ·    %s",
                 sel->enabled ? "ACTIVE" : "INACTIVE",
                 sel->plugin[0] ? "CODE PLUGIN" : "NO PLUGIN");
        chip_r = CGRectMake(right.origin.x + 24.0 * sx, right.origin.y + 100.0 * sy,
                            430.0 * sx, 32.0 * sy);
        fill_round(ctx, chip_r, 3.0 * s, 0.10, 0.08, 0.04, 1);
        stroke_round(ctx, chip_r, 3.0 * s, 1.3 * s, 0.85, 0.55, 0.16, 1);
        draw_line(ctx, chip, chip_r.origin.x + 10.0 * sx, chip_r.origin.y,
                  chip_r.size.width - 16.0 * sx, chip_r.size.height,
                  13.0 * s, 1, 0, 0, 0.4, 0.95, 0.78, 0.40, 1);

        if (sel->hook_name[0])
            snprintf(hook_line, sizeof hook_line, "HOOK TARGET:  %s", sel->hook_name);
        else
            snprintf(hook_line, sizeof hook_line, "HOOK TARGET:  NONE DECLARED");
        if (sel->hook_va[0] && sel->via[0])
            snprintf(va_line, sizeof va_line, "RESOLVED VA:  %s    //    TYPE:  %s",
                     sel->hook_va, sel->via);
        else if (sel->hook_va[0])
            snprintf(va_line, sizeof va_line, "RESOLVED VA:  %s", sel->hook_va);
        else
            snprintf(va_line, sizeof va_line, "RESOLVED VA:  —");
        draw_line(ctx, hook_line, right.origin.x + 24.0 * sx, right.origin.y + 142.0 * sy,
                  right.size.width - 48.0 * sx, 22.0 * sy,
                  13.0 * s, 0, 0, 1, 0, 0.82, 0.88, 0.90, 1);
        draw_line(ctx, va_line, right.origin.x + 24.0 * sx, right.origin.y + 164.0 * sy,
                  right.size.width - 48.0 * sx, 22.0 * sy,
                  13.0 * s, 0, 0, 1, 0, 0.82, 0.88, 0.90, 1);

        {
            CGFloat well_h = 236.0 * sy;
            CGFloat well_w = well_h * (16.0 / 10.0);
            if (well_w > right.size.width * 0.78) {
                well_w = right.size.width * 0.78;
                well_h = well_w * (10.0 / 16.0);
            }
            well = CGRectMake(right.origin.x + (right.size.width - well_w) * 0.5,
                              right.origin.y + 196.0 * sy, well_w, well_h);
        }
        draw_schematic(ctx, well, sel, s);
        draw_line(ctx, schematic_caption(sel),
                  right.origin.x + 24.0 * sx, CGRectGetMaxY(well) + 4.0 * sy,
                  right.size.width - 48.0 * sx, 20.0 * sy,
                  12.0 * s, 1, 1, 0, 0.7, 0.62, 0.76, 0.84, 0.95);
        text_top = CGRectGetMaxY(well) + 26.0 * sy;
        draw_wrapped(ctx, sel->note,
                     CGRectMake(right.origin.x + 24.0 * sx, text_top,
                                right.size.width - 48.0 * sx,
                                CGRectGetMaxY(right) - text_top - 78.0 * sy),
                     15.0 * s, 0.90, 0.93, 0.95, 1);

        plugin_facts(sel, shown, sizeof shown, sz, sizeof sz);
        snprintf(file_line, sizeof file_line, "FILE:  %s", shown);
        if (sel->version[0])
            snprintf(size_line, sizeof size_line, "SIZE:  %s    //    VERSION:  %s",
                     sz, sel->version);
        else
            snprintf(size_line, sizeof size_line, "SIZE:  %s", sz);
        draw_line(ctx, file_line, right.origin.x + 24.0 * sx, CGRectGetMaxY(right) - 62.0 * sy,
                  right.size.width - 48.0 * sx, 22.0 * sy,
                  12.5 * s, 0, 0, 1, 0, 0.78, 0.86, 0.90, 1);
        draw_line(ctx, size_line, right.origin.x + 24.0 * sx, CGRectGetMaxY(right) - 40.0 * sy,
                  right.size.width - 48.0 * sx, 22.0 * sy,
                  12.5 * s, 0, 0, 1, 0, 0.78, 0.86, 0.90, 1);
    }

    {
        CGFloat by = CGRectGetMaxY(left) + 16.0 * sy;
        CGFloat bh = 48.0 * sy;
        CGFloat bw = 360.0 * sx;
        draw_button(ctx, CGRectMake(margin, by, bw, bh), "[ ENTER / SQUARE ]  APPLY & RELOAD", 1, s);
        draw_button(ctx, CGRectMake(margin + bw + 14.0 * sx, by, 280.0 * sx, bh),
                    "[ O ]  OPEN MODS FOLDER", 0, s);
        draw_button(ctx, CGRectMake(margin + bw + 280.0 * sx + 28.0 * sx, by, 230.0 * sx, bh),
                    "[ ESC / CIRCLE ]  BACK", 0, s);
        draw_line(ctx, "EFBBMODAPI V1    //    NATIVE x64 RECOMPILATION",
                  W - margin - 520.0 * sx, by, 500.0 * sx, bh,
                  13.0 * s, 1, 2, 0, 0.6, 0.62, 0.72, 0.78, 1);
    }
}

int mod_manager_write_png(const char *path, int w, int h, const ModManagerView *view)
{
    uint8_t *px = NULL;
    CGContextRef ctx;
    CGImageRef image;
    CGImageDestinationRef dest;
    NSURL *url;
    int ok = 0;

    if (path == NULL || w < 16 || h < 16 || view == NULL)
        return -1;
    ctx = create_bgra(w, h, &px);
    if (ctx == NULL)
        return -1;
    @autoreleasepool {
        mod_manager_draw(ctx, (double)w, (double)h, view);
        image = CGBitmapContextCreateImage(ctx);
        url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, NULL);
        if (image != NULL && dest != NULL) {
            CGImageDestinationAddImage(dest, image, NULL);
            ok = CGImageDestinationFinalize(dest) ? 1 : 0;
        }
        if (dest != NULL)
            CFRelease(dest);
        if (image != NULL)
            CGImageRelease(image);
    }
    CGContextRelease(ctx);
    free(px);
    return ok ? 0 : -1;
}

void mod_manager_reveal_folder(const char *path)
{
    if (path == NULL || path[0] == '\0')
        return;
    @autoreleasepool {
        NSString *p = [NSString stringWithUTF8String:path];
        if (p == NULL)
            return;
        [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:p isDirectory:YES]];
    }
}
