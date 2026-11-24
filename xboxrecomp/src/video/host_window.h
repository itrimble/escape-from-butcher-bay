/* Window mode shared by the framebuffer window and the OpenGL device.
 * settings.ini, next to the process working directory:
 *   window_mode = 0   windowed, size remembered
 *   window_mode = 1   borderless, pinned to the panel origin
 *   window_mode = 2   fullscreen
 *   window_w, window_h   logical points, used in windowed mode
 * F11 cycles the three. Vsync stays on. The guest picture is still the
 * Xbox framebuffer; the window is only how it is presented.
 */
#ifndef HOST_WINDOW_H
#define HOST_WINDOW_H

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct HostWindow {
    int mode;
    int w;
    int h;
} HostWindow;

static void host_window_load(HostWindow *o)
{
    char line[256];
    FILE *f;

    o->mode = 0;
#if defined(__APPLE__)
    o->w = 1280;
    o->h = 720;
#else
    o->w = 960;
    o->h = 600;
#endif
    f = fopen("settings.ini", "r");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char key[64];
        int val;
        if (sscanf(line, " %63[A-Za-z0-9_] = %d", key, &val) != 2)
            continue;
        if (strcmp(key, "window_mode") == 0)
            o->mode = val;
        else if (strcmp(key, "window_w") == 0)
            o->w = val;
        else if (strcmp(key, "window_h") == 0)
            o->h = val;
    }
    fclose(f);
    if (o->mode < 0 || o->mode > 2)
        o->mode = 0;
    if (o->w < 640)
        o->w = 640;
    if (o->h < 480)
        o->h = 480;
}

static void host_window_save(const HostWindow *o)
{
    char extra[4096];
    size_t extra_len = 0;
    FILE *in = fopen("settings.ini", "r");
    if (in) {
        char line[256];
        while (fgets(line, sizeof line, in)) {
            char key[64];
            if (sscanf(line, " %63[A-Za-z0-9_] =", key) == 1 &&
                (strcmp(key, "window_mode") == 0 ||
                 strcmp(key, "window_w") == 0 ||
                 strcmp(key, "window_h") == 0))
                continue;
            size_t len = strlen(line);
            if (extra_len + len < sizeof extra - 1) {
                memcpy(extra + extra_len, line, len);
                extra_len += len;
            }
        }
        fclose(in);
    }
    extra[extra_len] = '\0';

    FILE *f = fopen("settings.ini", "w");
    if (!f)
        return;
    fprintf(f, "window_mode = %d\nwindow_w = %d\nwindow_h = %d\n", o->mode, o->w, o->h);
    if (extra_len)
        fwrite(extra, 1, extra_len, f);
    fclose(f);
}

/* Hyprland places a floating window under the bar, so a desktop-sized
 * borderless window starts one bar-height too low. Move this pid to the
 * origin now and again after the compositor has placed it. */
/* SDL's window size is in pixels. This panel is scale 2, so a 960-wide
 * request was a 480-point window. DPI is 96 times that scale. */
static int host_px_scale(void)
{
#if defined(__APPLE__)
    /* AppKit/Cocoa SDL windows already take logical points when
     * SDL_WINDOW_ALLOW_HIGHDPI is set; multiplying by DPI double-scales. */
    return 1;
#else
    float ddpi = 0.f, hdpi = 0.f, vdpi = 0.f;
    int s;
    const char *deck = getenv("SteamDeck");
    const char *gamescope = getenv("GAMESCOPE_WAYLAND_DISPLAY");

    if ((deck && *deck && *deck != '0') || (gamescope && *gamescope))
        return 1;
    if (SDL_GetDisplayDPI(0, &ddpi, &hdpi, &vdpi) != 0 || ddpi < 96.f)
        return 1;
    s = (int)(ddpi / 96.f + 0.5f);
    if (s < 1)
        s = 1;
    if (s > 4)
        s = 4;
    return s;
#endif
}

static void host_window_pin_borderless(void)
{
#if defined(__linux__)
    const char *hypr = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    char cmd[384];
    pid_t pid;

    if (!hypr || !*hypr)
        return;
    pid = getpid();
    snprintf(cmd, sizeof cmd,
             "{ /usr/bin/hyprctl dispatch 'hl.dsp.window.move({ window = \"pid:%d\", x = 0, y = 0 })'; "
             "/usr/bin/sleep 0.35; "
             "/usr/bin/hyprctl dispatch 'hl.dsp.window.move({ window = \"pid:%d\", x = 0, y = 0 })'; "
             "} >/dev/null 2>&1 &",
             (int)pid, (int)pid);
    if (system(cmd) != 0)
        fprintf(stderr, "[window] borderless pin failed\n");
#else
    return;
#endif
}

static void host_window_flags(const HostWindow *o, Uint32 *flags, int *w, int *h)
{
    SDL_DisplayMode dm;
    *flags = SDL_WINDOW_ALLOW_HIGHDPI;
    *w = o->w;
    *h = o->h;
    if (o->mode == 0) {
        int s = host_px_scale();
        *flags |= SDL_WINDOW_RESIZABLE;
        *w = o->w * s;
        *h = o->h * s;
        return;
    }
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0) {
        *w = dm.w;
        *h = dm.h;
    }
#if defined(__APPLE__)
    *flags |= SDL_WINDOW_RESIZABLE | SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
    if (o->mode == 1)
        *flags |= SDL_WINDOW_BORDERLESS;
    else
        *flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif
}

static void host_window_note(const HostWindow *o)
{
    static const char *names[] = {"windowed", "borderless", "fullscreen"};
    fprintf(stderr, "[window] %s %dx%d, vsync on\n", names[o->mode], o->w, o->h);
}

/* F11 (or Alt+Enter / Cmd+F on macOS) cycles window modes. A windowed resize
 * is written back. Returns 1 if the caller should treat the key as consumed. */
static int host_window_event(SDL_Window *win, const SDL_Event *ev, HostWindow *o)
{
    int toggle_fs = 0;
    if (ev->type == SDL_KEYDOWN && !ev->key.repeat) {
        SDL_Keycode sym = ev->key.keysym.sym;
        Uint16 mod = ev->key.keysym.mod;
        if (sym == SDLK_F11)
            toggle_fs = 1;
        else if (sym == SDLK_RETURN && (mod & KMOD_ALT))
            toggle_fs = 1;
#if defined(__APPLE__)
        else if (sym == SDLK_f && (mod & KMOD_GUI))
            toggle_fs = 1;
#endif
    }
    if (toggle_fs) {
#if defined(__APPLE__)
        /* On macOS, toggle directly between windowed (0) and native macOS
         * Fullscreen Space (1 = SDL_WINDOW_FULLSCREEN_DESKTOP), which triggers
         * Apple Game Mode + Direct scanout without display mode switching. */
        o->mode = (o->mode == 0) ? 1 : 0;
#else
        o->mode = (o->mode + 1) % 3;
#endif
        if (o->mode == 0) {
            SDL_SetWindowFullscreen(win, 0);
            SDL_SetWindowBordered(win, SDL_TRUE);
            SDL_SetWindowResizable(win, SDL_TRUE);
            SDL_SetWindowSize(win, o->w * host_px_scale(), o->h * host_px_scale());
            SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        } else if (o->mode == 1) {
            SDL_SetWindowFullscreen(win, 0);
#if !defined(__APPLE__)
            SDL_SetWindowBordered(win, SDL_FALSE);
            SDL_SetWindowResizable(win, SDL_FALSE);
#endif
            host_window_pin_borderless();
            SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP);
        } else {
            SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN);
        }
        host_window_save(o);
        host_window_note(o);
        return 1;
    }
    if (ev->type == SDL_WINDOWEVENT && ev->window.event == SDL_WINDOWEVENT_SIZE_CHANGED && o->mode == 0) {
        int w = 0, h = 0, s = host_px_scale();
        SDL_GetWindowSize(win, &w, &h);
        w /= s;
        h /= s;
        if (w >= 640 && h >= 480 && (w != o->w || h != o->h)) {
            o->w = w;
            o->h = h;
            host_window_save(o);
        }
    }
    return 0;
}

#endif
