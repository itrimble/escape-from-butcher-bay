/**
 * Show the guest framebuffer in a window: the POSIX half of fb_present.c.
 *
 * fb_present.c is Win32 GDI and runs its window on a thread of its own. That
 * cannot work on macOS, where AppKit -- and so SDL's video and event pump --
 * only runs on the process main thread, and the guest would otherwise own
 * that thread for the whole run. So the shape is inverted here:
 *
 *   process main thread   SDL window, the one SDL event loop, the presents
 *   "guest-main" pthread  the boot sequence and the recompiled entry point
 *
 * A title opts in by handing its boot sequence to xbox_HostWindowMain()
 * from main(). With RECOMP_FB_WINDOW set (the same switch as the Win32
 * window) it opens the window, starts the guest on a pthread with at least
 * the main thread's stack and, on macOS, its QoS, and pumps events and
 * presents until the guest returns or the window is closed. Without it, or
 * with RECOMP_HEADLESS=1, no display, or SDL video failing, the guest runs
 * on the calling thread exactly as before.
 *
 * Frames come from the executor's flip (xbox_FramebufferWindowPresent, on
 * the executor's thread). The flip copies the finished surface into a free
 * slot of three and publishes it with an index swap under a mutex held for a
 * few instructions, so the executor never waits for the window and the
 * window never reads guest memory the rasteriser may be writing. The surface
 * format is the GDI window's: 640x480, bpp from pitch / 640, 2 = R5G6B5,
 * 4 = X8R8G8B8. Before the first flip the window reads the AvSetDisplayMode
 * surface directly, as the GDI window does, for a title that never flips.
 *
 * Closing the window ends the process: the window owns the main thread, and
 * lifted code cannot be stopped mid-flight. atexit handlers still run.
 *
 * Knobs: RECOMP_PRESENT_VSYNC=0 presents without waiting for the display;
 * RECOMP_WINDOW_SCALE=<n> sizes the window (default 2);
 * RECOMP_FULLSCREEN=1 starts in borderless desktop fullscreen;
 * RECOMP_PRESENT_FPS_LOG=1 logs guest flips and new SDL presentations;
 * RECOMP_SDL_FRAME_CAPTURE=<path> saves the first sampled nonuniform frame.
 */
#if !defined(_WIN32)

#include <SDL.h>
#if defined(__APPLE__)
#include <SDL_metal.h>
#endif
#include <pthread.h>
#include "host_window.h"
#include <ctype.h>
#include <sched.h>
#include <stdint.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#include "video_player.h"
#include "keyboard_sdl.h"     /* src/input: keys into the pad stand-in */
#include "mkb_input.h"
#include "xinput_xbox.h"

/* Display gamma, applied when the frame is handed to SDL. */
static uint8_t  gamma_lut[256];
static int      gamma_on = -1;
static uint8_t *gamma_buf;
static size_t   gamma_cap;

extern ptrdiff_t xbox_GetMemoryOffset(void);

#define FB_W 640u
#define FB_H 480u

/* ── Handoff: three slots, one each for writer, reader and the ready frame ── */

struct fb_slot {
    uint8_t *px;
    size_t   cap;
    uint32_t bpp;
};

/* What the window takes from SDL, and gives back on every way out. */
#define FBWIN_SDL_SUBSYSTEMS \
    (SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER)

static struct fb_slot  s_slot[3];
static int             s_back = 0, s_ready = 1, s_front = 2;
static uint64_t        s_ready_seq;          /* frames published */
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int    s_running;            /* window up: flips copy */
static Uint32          s_frame_event;        /* wakes the main loop */
static volatile int    s_wake_pending;
static volatile int    s_in_present;         /* executor inside Present */
static volatile uint32_t s_fb_va, s_fb_pitch; /* AvSetDisplayMode surface */

/* Counted at the flip, read once a second for the title bar. */
static uint64_t s_flips;
static uint32_t s_frame_draws;

/* Optional direct CAMetalLayer presentation hook (macOS Metal NV2A backend). */
static XboxMetalPresentHook s_metal_hook;
static volatile int s_metal_active;
static XboxHotkeyHook s_hotkey_hook;
static XboxOverlayEventHook s_overlay_hook;
static XboxPresentOverlayHook s_present_overlay_hook;
static XboxPresentGradeHook s_present_grade_hook;
static XboxLiveCmdHook s_live_cmd_hook;

void xbox_HostWindowRegisterMetalHook(const XboxMetalPresentHook *hook)
{
    if (hook)
        s_metal_hook = *hook;
    else
        memset(&s_metal_hook, 0, sizeof s_metal_hook);
}

void xbox_HostWindowRegisterHotkeyHook(XboxHotkeyHook hook)
{
    s_hotkey_hook = hook;
}

void xbox_HostWindowRegisterOverlayEventHook(XboxOverlayEventHook hook)
{
    s_overlay_hook = hook;
}

void xbox_HostWindowRegisterPresentOverlayHook(XboxPresentOverlayHook hook)
{
    s_present_overlay_hook = hook;
}

void xbox_HostWindowRegisterPresentGradeHook(XboxPresentGradeHook hook)
{
    s_present_grade_hook = hook;
}

void xbox_HostWindowRegisterLiveCmdHook(XboxLiveCmdHook hook)
{
    s_live_cmd_hook = hook;
}

void xbox_HostWindowWakeMetalPresent(void)
{
    if (!__atomic_load_n(&s_running, __ATOMIC_ACQUIRE))
        return;
    if (!__atomic_exchange_n(&s_wake_pending, 1, __ATOMIC_ACQ_REL)) {
        SDL_Event ev;
        memset(&ev, 0, sizeof ev);
        ev.type = s_frame_event;
        if (SDL_PushEvent(&ev) <= 0)
            __atomic_store_n(&s_wake_pending, 0, __ATOMIC_RELEASE);
    }
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

/* RECOMP_HOTKEY_LIVE=<file>: hotkeys driven from a file, for automated runs.
 *
 * The function keys are host input, so a test run needs either Accessibility
 * permission for synthetic keystrokes or a second process pressing them. The
 * pad has RECOMP_PAD_LIVE for exactly this reason; append one name per line
 * ("f3", "shift+f5", "f12") and the same handler the window calls runs. */
static void hotkey_live_dispatch(char *token)
{
    SDL_Keycode sym;
    int shift = 0;
    char *p;

    while (*token == ' ' || *token == '\t')
        token++;
    if (!*token)
        return;
    if (s_live_cmd_hook && s_live_cmd_hook(token)) {
        fprintf(stderr, "  [HOTKEY] live cmd: %s\n", token);
        fflush(stderr);
        return;
    }
    if (strncasecmp(token, "shift+", 6) == 0) {
        shift = 1;
        token += 6;
    }
    for (p = token; *p; p++)
        *p = (char)toupper((unsigned char)*p);
    sym = SDL_GetKeyFromName(token);
    if (sym == SDLK_UNKNOWN) {
        fprintf(stderr, "  [HOTKEY] live: unknown key \"%s\"\n", token);
        return;
    }
    fprintf(stderr, "  [HOTKEY] live %s%s\n", shift ? "shift+" : "", token);
    fflush(stderr);
    if (s_overlay_hook) {
        SDL_Event fake;
        memset(&fake, 0, sizeof fake);
        fake.type = SDL_KEYDOWN;
        fake.key.state = SDL_PRESSED;
        fake.key.keysym.sym = sym;
        fake.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
        fake.key.keysym.mod = shift ? KMOD_SHIFT : 0;
        if (s_overlay_hook(&fake, 1280, 720))
            return;
    }
    if (s_hotkey_hook)
        s_hotkey_hook((int)sym, shift, 0);
}

static void hotkey_live_poll(void)
{
    static const char *path;
    static int checked;
    static long consumed;
    static uint64_t last_poll;
    static char pending[64];
    static size_t npending;
    uint64_t now = now_ms();
    FILE *f;
    int c;

    if (!checked) {
        checked = 1;
        path = getenv("RECOMP_HOTKEY_LIVE");
    }
    if (!path || !*path || !s_hotkey_hook)
        return;
    if (last_poll && now - last_poll < 50)
        return;
    last_poll = now;
    f = fopen(path, "rb");
    if (!f)
        return;
    if (fseek(f, consumed, SEEK_SET) != 0) {
        fclose(f);
        return;
    }
    while ((c = fgetc(f)) != EOF) {
        consumed++;
        if (c == '\n' || c == '\r') {
            if (npending) {
                pending[npending] = 0;
                hotkey_live_dispatch(pending);
                npending = 0;
            }
        } else if (npending + 1 < sizeof pending) {
            pending[npending++] = (char)c;
        }
    }
    fclose(f);
}

void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch)
{
    s_fb_va = fb_va;
    if (pitch)
        s_fb_pitch = pitch;
}

/* ponytail: the SDL window shows the surface unscaled; 2x2 anti-aliased
 * surfaces (#162) come through at twice the height until it honours this. */
void xbox_FramebufferWindowSetAA(uint32_t sy) { (void)sy; }

/* The window is opened by xbox_HostWindowMain, on the main thread. */
void xbox_FramebufferWindowStart(void) {}

/* The back slot is filled: make it the ready one. An unshown ready frame is
 * overwritten (dropped), never waited for. */
static void publish(uint32_t bpp)
{
    s_slot[s_back].bpp = bpp;          /* only this thread touches s_back */
    pthread_mutex_lock(&s_lock);
    {
        int t = s_ready;
        s_ready = s_back;
        s_back = t;
        s_ready_seq++;
    }
    pthread_mutex_unlock(&s_lock);

    /* Wake the main loop, once per batch of frames it has not looked at. */
    if (!__atomic_exchange_n(&s_wake_pending, 1, __ATOMIC_ACQ_REL)) {
        SDL_Event ev;
        memset(&ev, 0, sizeof ev);
        ev.type = s_frame_event;
        /* Not queued (full, or filtered): clear the latch, or no frame
         * would wake the loop again before its timeout. */
        if (SDL_PushEvent(&ev) <= 0)
            __atomic_store_n(&s_wake_pending, 0, __ATOMIC_RELEASE);
    }
}

static void present_copy(uint32_t fb_va, uint32_t pitch)
{
    struct fb_slot *s = &s_slot[s_back];
    const uint8_t *src;
    uint32_t bpp = pitch / FB_W, y;
    size_t need;

    if (bpp != 2 && bpp != 4)
        return;
    need = (size_t)FB_W * FB_H * bpp;
    if (s->cap < need) {
        uint8_t *n = (uint8_t *)realloc(s->px, need);
        if (!n)
            return;
        s->px = n;
        s->cap = need;
    }
    src = (const uint8_t *)((uintptr_t)fb_va + xbox_GetMemoryOffset());
    for (y = 0; y < FB_H; y++)
        memcpy(s->px + (size_t)y * FB_W * bpp, src + (size_t)y * pitch,
               (size_t)FB_W * bpp);
    publish(bpp);
}

/* Called by the pushbuffer executor when the title flips. */
void xbox_FramebufferWindowPresent(uint32_t fb_va, uint32_t pitch)
{
    /* When direct Metal GPU presentation is active, skip the CPU guest-RAM copy. */
    if (__atomic_load_n(&s_metal_active, __ATOMIC_ACQUIRE))
        return;
    /* Dekker-style handshake with the close path: each side stores its own
     * flag and then loads the other's, all seq_cst, so either the window sees
     * this present in flight or this present sees the window closing. */
    if (!__atomic_load_n(&s_running, __ATOMIC_SEQ_CST) || !fb_va || !pitch)
        return;
    __atomic_add_fetch(&s_in_present, 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&s_running, __ATOMIC_SEQ_CST))
        present_copy(fb_va, pitch);
    __atomic_sub_fetch(&s_in_present, 1, __ATOMIC_SEQ_CST);
}

/* Title bar: "<XBE title> | FPS: n | draws: n", as the GDI window shows it.
 * Written by the loader and the flip, read once a second by the main
 * thread; a torn read shows one stale value for a second. */
static char s_title[128] = "Xbox Recomp";

void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars)
{
    char buf[sizeof s_title];
    size_t o = 0;
    int i;

    /* UTF-16 (the certificate's title) to UTF-8 for SDL. BMP only: a lone
     * surrogate becomes '?'. */
    for (i = 0; i < max_chars && name[i]; i++) {
        uint32_t c = name[i];
        if (c >= 0xD800 && c <= 0xDFFF)
            c = '?';
        if (c < 0x80) {
            if (o + 1 >= sizeof buf) break;
            buf[o++] = (char)c;
        } else if (c < 0x800) {
            if (o + 2 >= sizeof buf) break;
            buf[o++] = (char)(0xC0 | (c >> 6));
            buf[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            if (o + 3 >= sizeof buf) break;
            buf[o++] = (char)(0xE0 | (c >> 12));
            buf[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            buf[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    if (o) {
        buf[o] = 0;
        memcpy(s_title, buf, o + 1);
    }
}

void xbox_FramebufferWindowFrameStats(uint32_t draws)
{
    __atomic_add_fetch(&s_flips, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&s_frame_draws, draws, __ATOMIC_RELAXED);
}

/* ── The guest thread ─────────────────────────────────────────────────── */

static int (*s_guest_main)(void);
static int s_guest_rc;
static int s_guest_finished;
static Uint32 s_guest_done_event;

static void *guest_thread(void *arg)
{
#if defined(__linux__)
    { extern int pthread_setname_np(unsigned long, const char *); extern unsigned long pthread_self(void); pthread_setname_np(pthread_self(), "guest"); }
#endif
    SDL_Event ev;

    (void)arg;
    s_guest_rc = s_guest_main();
    __atomic_store_n(&s_guest_finished, 1, __ATOMIC_RELEASE);
    memset(&ev, 0, sizeof ev);
    ev.type = s_guest_done_event;
    SDL_PushEvent(&ev);
    return NULL;
}

static int start_guest(pthread_t *thread)
{
    pthread_attr_t attr;
    struct rlimit rl;
    size_t stack = 64u << 20;
    int rc;

    /* At least the main thread's stack (8 MB by default), and generously
     * more: lifted code recurses on the native stack. */
    if (getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY
            && rl.rlim_cur > stack)
        stack = (size_t)rl.rlim_cur;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack);
#if defined(__APPLE__)
    /* Same scheduling class as the thread it replaces, so moving the guest
     * off the main thread does not move it to the efficiency cores. */
    {
        qos_class_t qos;
        int rel;
        if (pthread_get_qos_class_np(pthread_self(), &qos, &rel) == 0
                && qos != QOS_CLASS_UNSPECIFIED)
            pthread_attr_set_qos_class_np(&attr, qos, rel);
    }
#endif
    rc = pthread_create(thread, &attr, guest_thread, NULL);
    pthread_attr_destroy(&attr);
    return rc == 0;
}

/* ── The window, on the process main thread ───────────────────────────── */

static int env_on(const char *name)
{
    const char *e = getenv(name);
    return e && *e && *e != '0';
}

static int capture_frame(SDL_Renderer *renderer, const char *path)
{
    int width, height;
    if (SDL_GetRendererOutputSize(renderer, &width, &height) != 0)
        goto failed;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(
        0, width, height, 32, SDL_PIXELFORMAT_RGB888);
    if (!surface)
        goto failed;
    int result = SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_RGB888,
                                      surface->pixels, surface->pitch);
    if (result == 0) {
        const Uint32 mask = surface->format->Rmask | surface->format->Gmask |
                            surface->format->Bmask;
        const Uint32 first = *(const Uint32 *)surface->pixels & mask;
        const uint8_t *pixels = surface->pixels;
        for (int y = 0; y < height; y++) {
            const Uint32 *row = (const Uint32 *)(pixels + (size_t)y * surface->pitch);
            for (int x = 0; x < width; x++) {
                if ((row[x] & mask) != first) {
                    result = SDL_SaveBMP(surface, path);
                    SDL_FreeSurface(surface);
                    if (result != 0)
                        goto failed;
                    static int told;
                    if (!told++)
                        fprintf(stderr, "  [FBWIN] SDL frame captured: %s\n", path);
                    return 1;
                }
            }
        }
    }
    SDL_FreeSurface(surface);
    if (result == 0)
        return 0;
failed:
    fprintf(stderr, "  [FBWIN] SDL frame capture failed: %s\n", SDL_GetError());
    return -1;
}

int xbox_HostWindowMain(int (*guest_main)(void))
{
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex = NULL;
    pthread_t guest;
    uint32_t tex_bpp = 0;
    uint64_t shown_seq = 0, t_title = 0, flips_title = 0;
    uint64_t presented = 0, presented_title = 0;
    uint64_t fresh = 0, fresh_title = 0, presented_seq = 0;
    const char *e;
    const char *capture = getenv("RECOMP_SDL_FRAME_CAPTURE");
    uint64_t next_capture = 0;
    int log_fps = env_on("RECOMP_PRESENT_FPS_LOG");
    int vsync, scale, quit = 0, guest_done = 0, dirty = 1;

    /* Ctrl-C and SIGTERM keep their default meaning; SDL would turn them
     * into an SDL_QUIT that a headless run never reads. Set before the
     * headless return: audio and input start SDL subsystems there too. */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!env_on("RECOMP_FB_WINDOW") || env_on("RECOMP_HEADLESS"))
        return guest_main();

    e = getenv("RECOMP_PRESENT_VSYNC");
    vsync = !e || env_on("RECOMP_PRESENT_VSYNC");
    e = getenv("RECOMP_WINDOW_SCALE");
    scale = e ? atoi(e) : 0;

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    /* SDL leaves the pad's buttons at "up" while this window has no
     * keyboard focus, so a press on the main menu never reaches the
     * guest. A controller has to work with the pointer over another
     * window. Set before SDL_Init: that is when the joystick subsystem
     * reads the hint. */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#if defined(__APPLE__)
    /* Enable macOS native Fullscreen Spaces (activates Apple Game Mode,
     * Direct scanout, and low-latency Bluetooth polling in fullscreen), and
     * enable PS4/DualSense enhanced HIDAPI mode to avoid 13-48 ms poll spikes. */
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
    SDL_SetHint("SDL_JOYSTICK_ENHANCED_REPORTS", "1");
#endif
    if (SDL_Init(FBWIN_SDL_SUBSYSTEMS) != 0) {
        fprintf(stderr, "  [FBWIN] SDL video unavailable (%s); running headless\n",
                SDL_GetError());
        return guest_main();
    }
    /* settings.ini remembers windowed, borderless, and fullscreen.
     * RECOMP_FULLSCREEN still forces fullscreen when no file exists yet.
     * RECOMP_WINDOW_SCALE still sizes a first windowed launch. */
    HostWindow hw;
    int have_settings = access("settings.ini", R_OK) == 0;
    Uint32 window_flags;
    int win_w, win_h;
    host_window_load(&hw);
    if (!have_settings && env_on("RECOMP_FULLSCREEN"))
        hw.mode = 2;
    if (!have_settings && hw.mode == 0 && scale >= 1 && scale <= 8) {
        hw.w = (int)FB_W * scale;
        hw.h = (int)FB_H * scale;
    } else if (!have_settings && hw.mode == 0 && env_on("RECOMP_WIDESCREEN")) {
        hw.w = 1280;
        hw.h = 720;
    }
    host_window_flags(&hw, &window_flags, &win_w, &win_h);

    int use_metal_layer = 0;
#if defined(__APPLE__)
    SDL_MetalView metal_view = NULL;
    if (s_metal_hook.attach_layer && !(capture && *capture)) {
        window_flags |= SDL_WINDOW_METAL;
        use_metal_layer = 1;
    }
#endif

    win = SDL_CreateWindow(s_title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           win_w, win_h, window_flags);
    ren = NULL;
#if defined(__APPLE__)
    if (win && use_metal_layer) {
        metal_view = SDL_Metal_CreateView(win);
        void *ca_layer = metal_view ? SDL_Metal_GetLayer(metal_view) : NULL;
        int draw_w = 0, draw_h = 0, pt_w = 0, pt_h = 0;
        SDL_Metal_GetDrawableSize(win, &draw_w, &draw_h);
        SDL_GetWindowSize(win, &pt_w, &pt_h);
        float backing_scale = (pt_w > 0) ? ((float)draw_w / (float)pt_w) : 2.0f;
        if (ca_layer && s_metal_hook.attach_layer(ca_layer, draw_w, draw_h, backing_scale, vsync)) {
            __atomic_store_n(&s_metal_active, 1, __ATOMIC_RELEASE);
            fprintf(stderr, "  [FBWIN] direct CAMetalLayer window open (%dx%d drawable,"
                    " vsync %s); guest runs on a pthread\n",
                    draw_w, draw_h, vsync ? "on" : "off");
            host_window_note(&hw);
            if (hw.mode == 1)
                host_window_pin_borderless();
        } else {
            if (metal_view) {
                SDL_Metal_DestroyView(metal_view);
                metal_view = NULL;
            }
            use_metal_layer = 0;
        }
    }
#endif
    if (!use_metal_layer) {
        ren = win ? SDL_CreateRenderer(win, -1,
                                       vsync ? SDL_RENDERER_PRESENTVSYNC : 0)
                  : NULL;
        if (!ren) {
            fprintf(stderr, "  [FBWIN] SDL window/renderer failed (%s); running headless\n",
                    SDL_GetError());
            if (win)
                SDL_DestroyWindow(win);
            SDL_QuitSubSystem(FBWIN_SDL_SUBSYSTEMS);
            return guest_main();
        }
        /* A widescreen code mod publishes RECOMP_WS_ASPECT, and the guest's
         * 640x480 frame then holds that projection squeezed into 4:3. Give
         * the logical box the same aspect so the image fills a 16:10 window
         * instead of being pillarboxed at 4:3. */
        {
            const char *ws = getenv("RECOMP_WS_ASPECT");
            int logical_h = (int)FB_H;

            if (ws && *ws) {
                float aspect = (float)atof(ws);
                if (aspect >= 1.0f && aspect <= 3.0f)
                    logical_h = (int)((double)FB_W / (double)aspect + 0.5);
            }
            SDL_RenderSetLogicalSize(ren, (int)FB_W, logical_h);
        }
        {
            SDL_RendererInfo ri;
            if (SDL_GetRendererInfo(ren, &ri) == 0)
                fprintf(stderr, "  [FBWIN] framebuffer window open (%ux%u guest, SDL %s renderer,"
                        " vsync %s); guest runs on a pthread\n",
                        FB_W, FB_H, ri.name, vsync ? "on" : "off");
            host_window_note(&hw);
            if (hw.mode == 1)
                host_window_pin_borderless();
        }
    }

    s_guest_done_event = SDL_RegisterEvents(2);
    if (s_guest_done_event == (Uint32)-1) {
        fprintf(stderr, "  [FBWIN] SDL_RegisterEvents failed; running headless\n");
#if defined(__APPLE__)
        if (use_metal_layer) {
            __atomic_store_n(&s_metal_active, 0, __ATOMIC_RELEASE);
            if (s_metal_hook.detach) s_metal_hook.detach();
            if (metal_view) SDL_Metal_DestroyView(metal_view);
        }
#endif
        if (ren) SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_QuitSubSystem(FBWIN_SDL_SUBSYSTEMS);
        return guest_main();
    }
    s_frame_event = s_guest_done_event + 1;
    s_guest_main = guest_main;
    /* This thread pumps SDL events from here on, which also updates the
     * game controllers; the input layer then only reads the main-thread snapshot. */
    xbox_InputSetMainPump(1);
    xbox_InputSdlInit();
    xbox_InputMainThreadPoll();
    __atomic_store_n(&s_guest_finished, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&s_running, 1, __ATOMIC_SEQ_CST);
    if (!start_guest(&guest)) {
        fprintf(stderr, "  [FBWIN] cannot start the guest thread; running headless\n");
        __atomic_store_n(&s_running, 0, __ATOMIC_SEQ_CST);
        xbox_InputSetMainPump(0);
#if defined(__APPLE__)
        if (use_metal_layer) {
            __atomic_store_n(&s_metal_active, 0, __ATOMIC_RELEASE);
            if (s_metal_hook.detach) s_metal_hook.detach();
            if (metal_view) SDL_Metal_DestroyView(metal_view);
        }
#endif
        if (ren) SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_QuitSubSystem(FBWIN_SDL_SUBSYSTEMS);
        return guest_main();
    }

    while (!quit && !guest_done) {
        SDL_Event ev;
        uint64_t seq, now;

        hotkey_live_poll();
        const uint8_t *px = NULL;
        uint32_t bpp = 0, pitch = 0;
        int new_frame_uploaded = 0;

        /* Poll input frequently (<= 2 ms on Metal's non-blocking main loop)
         * so controller and keyboard state is always fresh for the guest
         * thread, while waking immediately on any SDL input or window event. */
        if (SDL_WaitEventTimeout(&ev, use_metal_layer ? 2 : 4)) {
            do {
                int consumed_hw = host_window_event(win, &ev, &hw);
                int consumed_ov = 0;
                int consumed_hk = 0;
                if (!consumed_hw && s_overlay_hook) {
                    int ww = 0, wh = 0;
                    SDL_GetWindowSize(win, &ww, &wh);
                    consumed_ov = s_overlay_hook(&ev, ww, wh);
                }
                if (!consumed_hw && !consumed_ov &&
                    ev.type == SDL_KEYDOWN && !ev.key.repeat && s_hotkey_hook) {
                    SDL_Keycode sym = ev.key.keysym.sym;
                    if ((sym >= SDLK_F2 && sym <= SDLK_F8) ||
                        sym == SDLK_F10 || sym == SDLK_F12) {
                        consumed_hk = s_hotkey_hook((int)sym,
                                                    (ev.key.keysym.mod & KMOD_SHIFT) != 0,
                                                    (ev.key.keysym.mod & KMOD_GUI) != 0);
                        if (consumed_hk && sym == SDLK_F2 && mkb_is_captured())
                            mkb_set_captured(win, 0);
                    }
                }
                if (!consumed_ov) {
                    /* Keys for the pad stand-in, and the window events that
                     * release them; it only reads the event. */
                    xbox_InputSdlEvent(&ev);
                }
                if (!consumed_hw && !consumed_ov && !consumed_hk) {
                    mkb_sdl_event(win, &ev);
                    if (ev.type == SDL_KEYDOWN && !ev.key.repeat &&
                        ev.key.keysym.sym == SDLK_F9 && s_hotkey_hook) {
                        s_hotkey_hook((int)SDLK_F9,
                                      (ev.key.keysym.mod & KMOD_SHIFT) != 0,
                                      (ev.key.keysym.mod & KMOD_GUI) != 0);
                    }
                }
                if (ev.type == SDL_QUIT)
                    quit = 1;
                else if (ev.type == s_frame_event)
                    __atomic_store_n(&s_wake_pending, 0, __ATOMIC_RELEASE);
                else if (ev.type == SDL_CONTROLLERDEVICEADDED
                         || ev.type == SDL_CONTROLLERDEVICEREMOVED
                         || ev.type == SDL_JOYDEVICEADDED
                         || ev.type == SDL_JOYDEVICEREMOVED)
                    xbox_InputNotifyDeviceChange();
                else if (ev.type == SDL_WINDOWEVENT
                         && (ev.window.event == SDL_WINDOWEVENT_EXPOSED
                             || ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED
                             || ev.window.event == SDL_WINDOWEVENT_RESIZED)) {
                    dirty = 1;
#if defined(__APPLE__)
                    if (use_metal_layer && s_metal_hook.resize &&
                        (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                         ev.window.event == SDL_WINDOWEVENT_RESIZED)) {
                        int dw = 0, dh = 0, pw = 0, ph = 0;
                        SDL_Metal_GetDrawableSize(win, &dw, &dh);
                        SDL_GetWindowSize(win, &pw, &ph);
                        float sc = (pw > 0) ? ((float)dw / (float)pw) : 2.0f;
                        s_metal_hook.resize(dw, dh, sc);
                    }
#endif
                }
            } while (SDL_PollEvent(&ev));
        }
        xbox_InputMainThreadPoll();
        if (mkb_is_captured() &&
            xbox_InputLastPadActivityMs() > mkb_last_activity_ms() + 100ull) {
            mkb_set_captured(win, 0);
        }
        guest_done = __atomic_load_n(&s_guest_finished, __ATOMIC_ACQUIRE);
        if (quit || guest_done)
            break;

        if (use_metal_layer) {
            if (dirty && s_metal_hook.tick)
                s_metal_hook.tick(dirty);
            dirty = 0;
            if (s_metal_hook.get_stats)
                s_metal_hook.get_stats(&presented, &fresh);
            goto update_title;
        }

        pthread_mutex_lock(&s_lock);
        seq = s_ready_seq;
        if (seq != shown_seq) {
            int t = s_front;
            s_front = s_ready;
            s_ready = t;
        }
        pthread_mutex_unlock(&s_lock);

        if (seq != shown_seq) {
            shown_seq = seq;
            px = s_slot[s_front].px;
            bpp = s_slot[s_front].bpp;
            pitch = FB_W * bpp;
        } else if (!shown_seq && s_fb_va && s_fb_pitch) {
            /* No flip yet: the display surface, as the GDI window reads it. */
            bpp = s_fb_pitch / FB_W;
            pitch = s_fb_pitch;
            if (bpp == 2 || bpp == 4)
                px = (const uint8_t *)((uintptr_t)s_fb_va + xbox_GetMemoryOffset());
        }
        if (px) {
            if (!tex || bpp != tex_bpp) {
                if (tex)
                    SDL_DestroyTexture(tex);
                tex = SDL_CreateTexture(ren, bpp == 4 ? SDL_PIXELFORMAT_RGB888
                                                      : SDL_PIXELFORMAT_RGB565,
                                        SDL_TEXTUREACCESS_STREAMING,
                                        (int)FB_W, (int)FB_H);
                tex_bpp = bpp;
            }
            /* Display transform, as the console's RAMDAC does it: the title's
             * framebuffer is written for a CRT and comes out about 1.5 gamma
             * dark when shown straight. Lifting it here leaves guest memory
             * alone, so anything the title reads back is untouched. */
            if (bpp == 4) {
                size_t need = (size_t)FB_W * FB_H * 4u;
                if (gamma_on < 0) {
                    const char *e = getenv("RECOMP_DISPLAY_GAMMA");
                    double g = e ? atof(e) : 1.5;
                    if (g < 0.1)
                        g = 1.0;
                    gamma_on = (g > 1.001 || g < 0.999);
                    for (int i = 0; i < 256; i++) {
                        double v = pow(i / 255.0, 1.0 / g) * 255.0 + 0.5;
                        gamma_lut[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
                    }
                }
                if (gamma_on) {
                    static int announced;
                    if (!announced) {
                        const char *e = getenv("RECOMP_DISPLAY_GAMMA");
                        announced = 1;
                        fprintf(stderr, "[FBWIN] display gamma %s applied at present\n",
                                e ? e : "1.5");
                    }
                    if (gamma_cap < need) {
                        uint8_t *nb = realloc(gamma_buf, need);
                        if (nb) { gamma_buf = nb; gamma_cap = need; }
                    }
                    if (gamma_buf && gamma_cap >= need) {
                        const uint8_t *src = px;
                        uint8_t *dst = gamma_buf;
                        for (size_t i = 0; i < need; i += 4) {
                            dst[i + 0] = gamma_lut[src[i + 0]];
                            dst[i + 1] = gamma_lut[src[i + 1]];
                            dst[i + 2] = gamma_lut[src[i + 2]];
                            dst[i + 3] = src[i + 3];
                        }
                        px = gamma_buf;
                    }
                }
                if (s_present_grade_hook) {
                    static uint8_t *grade_buf;
                    static size_t grade_cap;

                    if (grade_cap < need) {
                        uint8_t *nb = (uint8_t *)realloc(grade_buf, need);

                        if (nb) {
                            grade_buf = nb;
                            grade_cap = need;
                        }
                    }
                    if (grade_buf && grade_cap >= need
                        && pitch == (int)(FB_W * 4u)
                        && s_present_grade_hook(grade_buf, px, (int)FB_W, (int)FB_H,
                                                (int)pitch))
                        px = grade_buf;
                }
            }
            if (tex && SDL_UpdateTexture(tex, NULL, px, (int)pitch) == 0)
                new_frame_uploaded = seq != 0;
            dirty = 1;
        }
        if (dirty) {
            dirty = 0;
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            if (tex && SDL_RenderCopy(ren, tex, NULL, NULL) != 0)
                new_frame_uploaded = 0;
            /* Guest picture first, then the host plate, then the capture,
             * so a saved frame includes the plate the window is showing. */
            if (s_present_overlay_hook)
                s_present_overlay_hook(ren);
            if (capture && *capture && new_frame_uploaded) {
                now = now_ms();
                if (now >= next_capture) {
                    /* RECOMP_SDL_FRAME_CAPTURE_REPEAT keeps overwriting the
                     * file once a second; otherwise the first capture ends it. */
                    static int repeat = -1;
                    if (repeat < 0)
                        repeat = env_on("RECOMP_SDL_FRAME_CAPTURE_REPEAT");
                    next_capture = now + 1000;
                    int captured = capture_frame(ren, capture);
                    if (captured < 0 || (captured > 0 && !repeat))
                        capture = NULL;
                }
            }
            SDL_RenderPresent(ren);
            if (new_frame_uploaded) {
                presented++;
                /* A window event can present the same published image again.
                 * Count distinct published frames separately from presents. */
                if (seq != presented_seq) {
                    fresh++;
                    presented_seq = seq;
                }
            }
        }

update_title:
        now = now_ms();
        if (now - t_title >= 1000) {
            uint64_t f = __atomic_load_n(&s_flips, __ATOMIC_RELAXED);
            double span = t_title ? (double)(now - t_title) / 1000.0 : 0.0;
            /* SDL presentations and guest flips can both repeat unchanged
             * content. The pushbuffer content counter measures changes. */
            double present_fps = span > 0.0
                ? (double)(presented - presented_title) / span : 0.0;
            double guest_fps = span > 0.0
                ? (double)(f - flips_title) / span : 0.0;
            double fresh_fps = span > 0.0
                ? (double)(fresh - fresh_title) / span : 0.0;
            char tb[192];
            snprintf(tb, sizeof tb, "%s | present %.1f | fresh %.1f | guest flips %.1f | draws: %u",
                     s_title, present_fps, fresh_fps, guest_fps,
                     (unsigned)__atomic_load_n(&s_frame_draws, __ATOMIC_RELAXED));
            SDL_SetWindowTitle(win, tb);
            if (log_fps && span > 0.0)
                fprintf(stderr, "  [FBWIN] presented %.2f fps, guest %.2f fps, fresh %.2f fps\n",
                        present_fps, guest_fps, fresh_fps);
            t_title = now;
            flips_title = f;
            presented_title = presented;
            fresh_title = fresh;
        }
    }

    fprintf(stderr, "  [FBWIN] %s\n", quit ? "window closed" : "guest returned");

    /* Translated code has no cooperative cancellation point. A window close
     * with live guest code is process termination. Let the OS reclaim the
     * process without running SDL teardown or exit handlers alongside it. */
    if (quit && !guest_done)
        _Exit(0);

    pthread_join(guest, NULL);
    /* No present may be mid-publish (it pushes an SDL event) once SDL goes. */
    __atomic_store_n(&s_running, 0, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&s_in_present, __ATOMIC_SEQ_CST))
        sched_yield();

    /* Window and renderer go first, on this thread as AppKit wants. SDL_Quit
     * is only safe once nothing else uses SDL: the USB and guest threads read
     * the game controllers, so with one open SDL stays up and exit()
     * reclaims it. The main-pump flag stays set, so those threads do not
     * start calling SDL_GameControllerUpdate while SDL goes down. */
    if (tex)
        SDL_DestroyTexture(tex);
#if defined(__APPLE__)
    if (use_metal_layer) {
        __atomic_store_n(&s_metal_active, 0, __ATOMIC_RELEASE);
        if (s_metal_hook.detach) s_metal_hook.detach();
        if (metal_view) SDL_Metal_DestroyView(metal_view);
    }
#endif
    if (ren)
        SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    if (!xbox_InputAnyOpen())
        SDL_Quit();
    else
        SDL_QuitSubSystem(FBWIN_SDL_SUBSYSTEMS);
    return s_guest_rc;
}

#endif /* !_WIN32 */
