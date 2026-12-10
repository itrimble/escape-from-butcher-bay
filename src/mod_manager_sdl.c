/* Mod desk for the SDL framebuffer window. The Mac plate is CoreGraphics
 * in mod_manager_draw.mm. This one is the same list, drawn into a texture
 * and copied over the guest picture. Numbers come from the mod files.
 *
 * The 8x8 glyphs are the public-domain VGA font collected by Daniel Hepper.
 */
#include "mod_manager.h"
#include "awesome_fx_grade.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct Rgb {
    uint8_t r, g, b;
} Rgb;

typedef struct Pix {
    uint8_t *p;
    int w;
    int h;
} Pix;

static const Rgb COL_BG = { 9, 12, 14 };
static const Rgb COL_PLATE = { 24, 30, 36 };
static const Rgb COL_ROW = { 18, 22, 28 };
static const Rgb COL_HOT = { 12, 36, 48 };
static const Rgb COL_EDGE = { 96, 122, 138 };
static const Rgb COL_CYAN = { 90, 214, 245 };
static const Rgb COL_AMBER = { 242, 178, 64 };
static const Rgb COL_TEXT = { 214, 222, 228 };
static const Rgb COL_DIM = { 140, 162, 176 };

/* Glyphs U+0020..U+007E. Bit 0 is the left pixel. */
static const uint8_t k_font8x8[95][8] = {
#include "mod_manager_font8x8.inc"
};

static void px_set(Pix *d, int x, int y, Rgb c)
{
    uint8_t *p;

    if ((unsigned)x >= (unsigned)d->w || (unsigned)y >= (unsigned)d->h)
        return;
    p = d->p + ((size_t)y * (size_t)d->w + (size_t)x) * 4u;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = 255;
}

static void fill_rect(Pix *d, int x, int y, int w, int h, Rgb c)
{
    int yy, xx;

    for (yy = 0; yy < h; yy++) {
        for (xx = 0; xx < w; xx++)
            px_set(d, x + xx, y + yy, c);
    }
}

static void stroke_rect(Pix *d, int x, int y, int w, int h, Rgb c)
{
    int i;

    if (w <= 0 || h <= 0)
        return;
    for (i = 0; i < w; i++) {
        px_set(d, x + i, y, c);
        px_set(d, x + i, y + h - 1, c);
    }
    for (i = 0; i < h; i++) {
        px_set(d, x, y + i, c);
        px_set(d, x + w - 1, y + i, c);
    }
}

static void hline(Pix *d, int x, int y, int w, Rgb c)
{
    int i;

    for (i = 0; i < w; i++)
        px_set(d, x + i, y, c);
}

static int glyph(Pix *d, int x, int y, int scale, unsigned char ch, Rgb c)
{
    const uint8_t *bits;
    int row, col, sy, sx;

    if (ch < 32 || ch > 126)
        ch = '?';
    bits = k_font8x8[ch - 32];
    for (row = 0; row < 8; row++) {
        for (col = 0; col < 8; col++) {
            if ((bits[row] & (1u << col)) == 0)
                continue;
            for (sy = 0; sy < scale; sy++) {
                for (sx = 0; sx < scale; sx++)
                    px_set(d, x + col * scale + sx, y + row * scale + sy, c);
            }
        }
    }
    return 8 * scale;
}

static void text(Pix *d, int x, int y, int scale, int max_x, const char *s, Rgb c)
{
    if (s == NULL)
        return;
    while (*s != '\0' && x + 8 * scale <= max_x) {
        x += glyph(d, x, y, scale, (unsigned char)*s, c);
        s++;
    }
}

/* Length of the next word, keeping a slash or a double colon with the
 * word before it so a path or a C++ name breaks on a boundary. */
static int token_len(const char *s)
{
    int n = 0;

    if (*s == '\0')
        return 0;
    if (*s == ' ')
        return 1;
    while (s[n] != '\0' && s[n] != ' ' && s[n] != '/' && s[n] != ':')
        n++;
    if (s[n] == '/' || s[n] == ':') {
        n++;
        if (s[n] == ':')
            n++;
    }
    return n > 0 ? n : 1;
}

/* Draws s, wrapping before a word that would pass max_x. Returns the y
 * of the next line under the last row that was drawn. */
static int text_wrap(Pix *d, int x, int y, int scale, int max_x, int max_y,
                     const char *s, Rgb c)
{
    int start = x;
    int step = 8 * scale + 2;
    int adv = 8 * scale;

    if (s == NULL)
        return y;
    while (*s != '\0' && y + 8 * scale <= max_y) {
        int n = token_len(s);

        if (x != start && x + n * adv > max_x) {
            x = start;
            y += step;
            if (*s == ' ')
                s++;
            continue;
        }
        if (x + adv > max_x) {
            if (x == start)
                break;
            x = start;
            y += step;
            continue;
        }
        x += glyph(d, x, y, scale, (unsigned char)*s, c);
        s++;
    }
    return y + step;
}

static int ascii_has(const char *hay, const char *needle)
{
    size_t n, i;

    if (hay == NULL || needle == NULL)
        return 0;
    n = strlen(needle);
    if (n == 0)
        return 0;
    for (; *hay != '\0'; hay++) {
        for (i = 0; i < n; i++) {
            char a = hay[i];
            char b = needle[i];

            if (a >= 'A' && a <= 'Z')
                a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z')
                b = (char)(b - 'A' + 'a');
            if (a == '\0' || a != b)
                break;
        }
        if (i == n)
            return 1;
    }
    return 0;
}

static void plugin_line(const ModCatalogRow *row, char *shown, size_t shown_n,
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

static int row_is(const ModCatalogRow *row, const char *word)
{
    return ascii_has(row->name, word) || ascii_has(row->folder, word);
}

static const char *schematic_caption(const ModCatalogRow *row)
{
    if (row_is(row, "Awesome") || row_is(row, "awesome-fx"))
        return "SCHEMATIC  BEFORE | AFTER   SAT -0.20  CURVE 0.15";
    if (row_is(row, "Ultrawide") || row_is(row, "ultrawide"))
        return "SCHEMATIC  4:3  |  2.35 HOR+";
    if (row_is(row, "Widescreen") || row_is(row, "widescreen"))
        return "SCHEMATIC  16:10 HOR+    4:3 HUD SAFE";
    if (row_is(row, "Zoom"))
        return "SCHEMATIC  NARROWER FIELD OF VIEW";
    if (row_is(row, "Dutch"))
        return "SCHEMATIC  ROLLED CAMERA";
    if (row_is(row, "Shoulder"))
        return "SCHEMATIC  CAMERA OFFSET";
    return "SCHEMATIC  HOOK TARGET";
}

static void draw_frame(Pix *d, int x, int y, int w, int h, Rgb c)
{
    stroke_rect(d, x, y, w, h, c);
}

static void fit_frame(int bw, int bh, int numer, int denom, int *fw, int *fh)
{
    *fw = bw;
    *fh = (denom > 0) ? bw * denom / numer : bh;
    if (*fh > bh && *fh > 0) {
        *fh = bh;
        *fw = bh * numer / denom;
    }
    if (*fw < 4)
        *fw = 4;
    if (*fh < 4)
        *fh = 4;
}

static void draw_grade_split(Pix *d, int x, int y, int w, int h)
{
    static const uint8_t swatch[5][3] = {
        { 40, 28, 18 },
        { 180, 140, 70 },
        { 80, 120, 190 },
        { 210, 230, 255 },
        { 40, 40, 220 }
    };
    int mid = x + w / 2;
    int rows = 5;
    int label_h = 10;
    int gap = 2;
    int bar_h;
    int i;

    text(d, x + 4, y + 2, 1, mid - 2, "BEFORE", COL_DIM);
    text(d, mid + 4, y + 2, 1, x + w - 2, "AFTER", COL_AMBER);
    bar_h = (h - label_h - 6) / rows - gap;
    if (bar_h < 3) {
        rows = 3;
        bar_h = (h - label_h - 6) / rows - gap;
    }
    if (bar_h < 2)
        bar_h = 2;
    for (i = 0; i < rows; i++) {
        uint8_t ob, og, orr;
        Rgb before, after;
        int by = y + label_h + i * (bar_h + gap);
        int bw = mid - x - 8;

        before.b = swatch[i][0];
        before.g = swatch[i][1];
        before.r = swatch[i][2];
        efbb_awesome_fx_color(before.b, before.g, before.r, &ob, &og, &orr);
        after.b = ob;
        after.g = og;
        after.r = orr;
        if (bw > 2)
            fill_rect(d, x + 3, by, bw, bar_h, before);
        if (x + w - mid - 6 > 2)
            fill_rect(d, mid + 3, by, x + w - mid - 6, bar_h, after);
    }
    for (i = 0; i < h; i++)
        px_set(d, mid, y + i, COL_AMBER);
}

static void draw_ultrawide_split(Pix *d, int x, int y, int w, int h)
{
    int mid = x + w / 2;
    int fw, fh, fx, fy, i;
    int box_w;
    int box_h = h - 14;

    if (box_h < 8)
        box_h = 8;
    text(d, x + 4, y + 2, 1, mid - 2, "4:3", COL_DIM);
    text(d, mid + 4, y + 2, 1, x + w - 2, "2.35", COL_AMBER);
    box_w = mid - x - 8;
    fit_frame(box_w, box_h, 4, 3, &fw, &fh);
    fx = x + 4 + (box_w - fw) / 2;
    fy = y + 12 + (box_h - fh) / 2;
    draw_frame(d, fx, fy, fw, fh, COL_CYAN);
    box_w = x + w - mid - 8;
    fit_frame(box_w, box_h, 235, 100, &fw, &fh);
    fx = mid + 4 + (box_w - fw) / 2;
    fy = y + 12 + (box_h - fh) / 2;
    draw_frame(d, fx, fy, fw, fh, COL_CYAN);
    {
        int safe_w = fh * 4 / 3;
        int sx;

        if (safe_w > fw - 4)
            safe_w = fw - 4;
        sx = fx + (fw - safe_w) / 2;
        for (i = 2; i < fh - 2; i += 3) {
            px_set(d, sx + 1, fy + i, COL_AMBER);
            px_set(d, sx + safe_w - 2, fy + i, COL_AMBER);
        }
    }
}

static void draw_schematic(Pix *d, int x, int y, int w, int h, const ModCatalogRow *row)
{
    int awesome = row_is(row, "Awesome") || row_is(row, "awesome-fx");
    int ultrawide = row_is(row, "Ultrawide") || row_is(row, "ultrawide");
    int widescreen = row_is(row, "Widescreen") || row_is(row, "widescreen");
    int zoom = row_is(row, "Zoom");
    int dutch = row_is(row, "Dutch");
    int shoulder = row_is(row, "Shoulder");
    int fw, fh, fx, fy, i;
    Rgb well = { 8, 12, 16 };

    fill_rect(d, x, y, w, h, well);
    stroke_rect(d, x, y, w, h, COL_CYAN);
    if (awesome) {
        draw_grade_split(d, x + 1, y + 1, w - 2, h - 2);
        return;
    }
    if (ultrawide) {
        draw_ultrawide_split(d, x + 1, y + 1, w - 2, h - 2);
        return;
    }
    fw = w - 16;
    fh = widescreen ? fw * 10 / 16 : fw * 3 / 4;
    if (fh > h - 16) {
        fh = h - 16;
        fw = widescreen ? fh * 16 / 10 : fh * 4 / 3;
    }
    if (zoom) {
        fw = fw * 68 / 100;
        fh = fh * 68 / 100;
    }
    fx = x + (w - fw) / 2;
    fy = y + (h - fh) / 2;
    if (dutch)
        fx += fw / 10;
    draw_frame(d, fx, fy, fw, fh, COL_CYAN);
    for (i = 1; i <= 2; i++) {
        int inset = i * (fw / 8);
        int inset_y = i * (fh / 8);

        if (fw - inset * 2 > 4 && fh - inset_y * 2 > 4)
            draw_frame(d, fx + inset, fy + inset_y, fw - inset * 2, fh - inset_y * 2,
                       COL_DIM);
    }
    if (widescreen) {
        int safe_w = fh * 4 / 3;
        int sx;

        if (safe_w > fw - 8)
            safe_w = fw - 8;
        sx = fx + (fw - safe_w) / 2;
        for (i = 4; i < fh - 4; i += 4) {
            px_set(d, sx + 3, fy + i, COL_AMBER);
            px_set(d, sx + safe_w - 4, fy + i, COL_AMBER);
        }
    }
    if (shoulder) {
        int cx = fx + fw * 3 / 4;
        int cy = fy + fh / 3;

        fill_rect(d, cx, cy, 5, 5, COL_AMBER);
    }
}

static void paint_plate(Pix *d, const ModManagerView *view)
{
    int w = d->w;
    int h = d->h;
    int m = w / 80;
    int scale = (h >= 700) ? 2 : 1;
    int title_s = scale + 1;
    int y, top, bot, gap, left_w, right_x, right_w, pane_h;
    int active = 0;
    int i;
    char status[180];
    const ModCatalogRow *sel = NULL;

    if (m < 6)
        m = 6;
    fill_rect(d, 0, 0, w, h, COL_BG);

    for (i = 0; i < view->count; i++) {
        if (view->rows[i].enabled)
            active++;
    }
    if (view->banner[0] != '\0')
        snprintf(status, sizeof status, "%s", view->banner);
    else
        snprintf(status, sizeof status, "%d ACTIVE / %d FOUND", active, view->count);

    text(d, m, 6, title_s, w - m, "ESCAPE FROM BUTCHER BAY", COL_TEXT);
    y = 6 + 8 * title_s + 2;
    text(d, m, y, scale, w / 2, "MOD MANAGER  -  EFBBMODAPI V1", COL_CYAN);
    text(d, w / 2, y, scale, w - m, status, COL_AMBER);
    y += 8 * scale + 4;
    hline(d, m, y, (w - m * 2) * 70 / 100, COL_CYAN);
    hline(d, m + (w - m * 2) * 70 / 100, y, (w - m * 2) - (w - m * 2) * 70 / 100, COL_AMBER);

    top = y + 6;
    bot = h - (8 * scale + 10);
    if (bot < top + 40)
        bot = h - 4;
    gap = 8;
    left_w = (w - m * 2 - gap) * 48 / 100;
    right_x = m + left_w + gap;
    right_w = w - m - right_x;
    pane_h = bot - top;

    fill_rect(d, m, top, left_w, pane_h, COL_PLATE);
    fill_rect(d, right_x, top, right_w, pane_h, COL_PLATE);
    stroke_rect(d, m, top, left_w, pane_h, COL_EDGE);
    stroke_rect(d, right_x, top, right_w, pane_h, COL_EDGE);

    text(d, m + 8, top + 6, scale, m + left_w - 8, "LOAD ORDER", COL_TEXT);
    {
        int row_y = top + 8 + 8 * scale + 6;
        int row_h = 8 * scale + 14;
        int shown = view->count;

        if (shown > 8)
            shown = 8;
        for (i = 0; i < shown; i++) {
            const ModCatalogRow *row = &view->rows[i];
            int hot = (i == view->selected);
            char idx[8];
            char name[96];
            int nx;

            if (row_y + row_h > bot - 4)
                break;
            snprintf(idx, sizeof idx, "%02d", i + 1);
            snprintf(name, sizeof name, "%s", row->name);
            fill_rect(d, m + 6, row_y, left_w - 12, row_h - 4,
                      hot ? COL_HOT : COL_ROW);
            stroke_rect(d, m + 6, row_y, left_w - 12, row_h - 4,
                        hot ? COL_CYAN : COL_EDGE);
            text(d, m + 10, row_y + 4, scale, m + 10 + 8 * scale * 3, idx,
                 hot ? COL_CYAN : COL_DIM);
            nx = m + 10 + 8 * scale * 3;
            text(d, nx, row_y + 4, scale, m + left_w - 8 * scale * 4, name, COL_TEXT);
            text(d, m + left_w - 8 * scale * 4, row_y + 4, scale, m + left_w - 8,
                 row->enabled ? "ON" : "OFF",
                 row->enabled ? COL_CYAN : COL_DIM);
            row_y += row_h;
        }
        if (view->count == 0)
            text(d, m + 10, top + 36, scale, m + left_w - 8,
                 "NO MOD FOLDERS", COL_DIM);
    }

    text(d, right_x + 8, top + 6, scale, right_x + right_w - 8,
         "MOD DETAILS", COL_TEXT);
    if (view->selected >= 0 && view->selected < view->count)
        sel = &view->rows[view->selected];
    if (sel != NULL) {
        char line[192];
        char shown[160];
        char sz[32];
        int ty = top + 8 + 8 * scale + 6;
        int well_w, well_h, well_x, well_y;

        snprintf(line, sizeof line, "%02d  %s", view->selected + 1, sel->name);
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 8,
                       line, COL_CYAN);
        snprintf(line, sizeof line, "%s   %s",
                 sel->enabled ? "ACTIVE" : "INACTIVE",
                 sel->plugin[0] ? "CODE PLUGIN" : "NO PLUGIN");
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 8,
                       line, COL_AMBER);
        ty += 2;
        if (sel->hook_name[0])
            snprintf(line, sizeof line, "HOOK  %s", sel->hook_name);
        else
            snprintf(line, sizeof line, "HOOK  NONE DECLARED");
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 8,
                       line, COL_TEXT);
        if (sel->hook_va[0] && sel->via[0])
            snprintf(line, sizeof line, "VA %s   %s", sel->hook_va, sel->via);
        else if (sel->hook_va[0])
            snprintf(line, sizeof line, "VA %s", sel->hook_va);
        else
            snprintf(line, sizeof line, "VA  -");
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 8,
                       line, COL_TEXT);
        snprintf(line, sizeof line, "PRIORITY %d%s", sel->priority,
                 sel->force ? "   FORCE" : "");
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 8,
                       line, COL_DIM);
        ty += 4;

        well_w = right_w - 16;
        well_h = pane_h / 3;
        if (well_h < 36)
            well_h = 36;
        if (ty + well_h > bot - 8 * scale * 3)
            well_h = bot - ty - 8 * scale * 3;
        if (well_h < 24)
            well_h = 24;
        well_x = right_x + 8;
        well_y = ty;
        draw_schematic(d, well_x, well_y, well_w, well_h, sel);
        ty = well_y + well_h + 4;
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 4,
                       schematic_caption(sel), COL_DIM);
        plugin_line(sel, shown, sizeof shown, sz, sizeof sz);
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 4,
                       shown, COL_TEXT);
        if (sel->version[0])
            snprintf(line, sizeof line, "SIZE %s   VERSION %s", sz, sel->version);
        else
            snprintf(line, sizeof line, "SIZE %s", sz);
        ty = text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 4,
                       line, COL_TEXT);
        if (sel->note[0] != '\0')
            text_wrap(d, right_x + 8, ty, scale, right_x + right_w - 8, bot - 4,
                      sel->note, COL_DIM);
    }

    text(d, m, bot + 4, scale, w - m,
         "A TOGGLE    X APPLY & RELOAD    Y REFRESH    B BACK    L4 OR F1 OPENS",
         COL_DIM);
}

#ifndef EFBB_MOD_PLATE_DUMP
#include <SDL.h>

void efbb_mod_manager_present(void *sdl_renderer)
{
    SDL_Renderer *ren = (SDL_Renderer *)sdl_renderer;
    static SDL_Texture *tex;
    static uint8_t *buf;
    static size_t cap;
    static int cached_w, cached_h;
    static uint64_t cached_rev;
    static int announced;
    ModManagerView view;
    int w = 0, h = 0;
    uint64_t rev;
    Pix pix;

    if (ren == NULL || !efbb_mod_manager_is_open())
        return;

    SDL_RenderGetLogicalSize(ren, &w, &h);
    if (w < 32 || h < 32)
        SDL_GetRendererOutputSize(ren, &w, &h);
    if (w < 32 || h < 32)
        return;
    if (w > 1920)
        w = 1920;
    if (h > 1080)
        h = 1080;

    rev = efbb_mod_manager_revision();
    if (tex == NULL || w != cached_w || h != cached_h || rev != cached_rev) {
        size_t need = (size_t)w * (size_t)h * 4u;

        if (cap < need) {
            uint8_t *nb = (uint8_t *)realloc(buf, need);

            if (nb == NULL)
                return;
            buf = nb;
            cap = need;
        }
        memset(&view, 0, sizeof view);
        efbb_mod_manager_view(&view);
        pix.p = buf;
        pix.w = w;
        pix.h = h;
        paint_plate(&pix, &view);
        if (tex == NULL || w != cached_w || h != cached_h) {
            if (tex != NULL)
                SDL_DestroyTexture(tex);
            tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                    SDL_TEXTUREACCESS_STREAMING, w, h);
            if (tex == NULL)
                return;
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
            cached_w = w;
            cached_h = h;
        }
        if (SDL_UpdateTexture(tex, NULL, buf, w * 4) != 0)
            return;
        cached_rev = rev;
        if (!announced) {
            announced = 1;
            fprintf(stderr, "  [MODS] mod desk drawn (%dx%d)\n", w, h);
        }
    }
    SDL_RenderCopy(ren, tex, NULL, NULL);
}
#else
int main(void)
{
    ModManagerView view;
    Pix pix;
    FILE *f;
    int x, y;

    memset(&view, 0, sizeof view);
    view.count = 4;
    view.selected = 2;
    snprintf(view.rows[0].folder, sizeof view.rows[0].folder, "dutch-angle");
    snprintf(view.rows[0].name, sizeof view.rows[0].name, "Dutch Angle Camera");
    snprintf(view.rows[0].version, sizeof view.rows[0].version, "1");
    snprintf(view.rows[0].plugin, sizeof view.rows[0].plugin, "dutch_angle");
    snprintf(view.rows[0].hook_name, sizeof view.rows[0].hook_name,
             "CWClient_Mod::Render_GetCamera");
    snprintf(view.rows[0].hook_va, sizeof view.rows[0].hook_va, "0x00188870");
    snprintf(view.rows[0].via, sizeof view.rows[0].via, "RECOMP_ICALL");
    view.rows[0].priority = 10;
    view.rows[0].enabled = 0;
    snprintf(view.rows[1].folder, sizeof view.rows[1].folder, "shoulder-cam");
    snprintf(view.rows[1].name, sizeof view.rows[1].name, "Shoulder Cam");
    snprintf(view.rows[1].version, sizeof view.rows[1].version, "1");
    snprintf(view.rows[1].plugin, sizeof view.rows[1].plugin, "shoulder_cam");
    snprintf(view.rows[1].hook_name, sizeof view.rows[1].hook_name,
             "CWClient_Mod::Render_GetCamera");
    snprintf(view.rows[1].hook_va, sizeof view.rows[1].hook_va, "0x00188870");
    snprintf(view.rows[1].via, sizeof view.rows[1].via, "RECOMP_ICALL");
    view.rows[1].priority = 10;
    view.rows[1].enabled = 1;
    snprintf(view.rows[2].folder, sizeof view.rows[2].folder, "widescreen-16x10");
    snprintf(view.rows[2].name, sizeof view.rows[2].name, "Widescreen 16:10 Hor+");
    snprintf(view.rows[2].version, sizeof view.rows[2].version, "1");
    snprintf(view.rows[2].plugin, sizeof view.rows[2].plugin, "widescreen_16x10");
    snprintf(view.rows[2].root, sizeof view.rows[2].root, "mods/widescreen-16x10");
    snprintf(view.rows[2].hook_name, sizeof view.rows[2].hook_name,
             "CWorld_ClientCore::Render_ModifyViewport");
    snprintf(view.rows[2].hook_va, sizeof view.rows[2].hook_va, "0x0022A6D0");
    snprintf(view.rows[2].via, sizeof view.rows[2].via, "RECOMP_ICALL");
    view.rows[2].priority = 10;
    view.rows[2].enabled = 1;
    snprintf(view.rows[3].folder, sizeof view.rows[3].folder, "zoom-lens");
    snprintf(view.rows[3].name, sizeof view.rows[3].name, "Zoom Lens");
    snprintf(view.rows[3].version, sizeof view.rows[3].version, "1");
    snprintf(view.rows[3].plugin, sizeof view.rows[3].plugin, "zoom_lens");
    snprintf(view.rows[3].hook_name, sizeof view.rows[3].hook_name,
             "CWClient_Mod::Render_ModifyViewport");
    snprintf(view.rows[3].hook_va, sizeof view.rows[3].hook_va, "0x0022A6D0");
    snprintf(view.rows[3].via, sizeof view.rows[3].via, "RECOMP_ICALL");
    view.rows[3].priority = 10;
    view.rows[3].enabled = 1;
    view.rows[3].force = 1;

    pix.w = 640;
    pix.h = 400;
    pix.p = (uint8_t *)calloc(1, (size_t)pix.w * (size_t)pix.h * 4u);
    if (pix.p == NULL)
        return 1;
    paint_plate(&pix, &view);
    f = fopen("/tmp/efbb-plate.ppm", "wb");
    if (f == NULL)
        return 1;
    fprintf(f, "P6\n%d %d\n255\n", pix.w, pix.h);
    for (y = 0; y < pix.h; y++) {
        for (x = 0; x < pix.w; x++) {
            uint8_t *p = pix.p + ((size_t)y * (size_t)pix.w + (size_t)x) * 4u;
            fputc(p[0], f);
            fputc(p[1], f);
            fputc(p[2], f);
        }
    }
    fclose(f);
    free(pix.p);
    return 0;
}
#endif
