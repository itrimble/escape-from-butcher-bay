/*
 * mkb_input_sdl.c -- POSIX/macOS SDL2 Mouse + Keyboard virtual Xbox gamepad.
 *
 * Maps keyboard and relative mouse input onto Xbox port 0 using Riddick's
 * Config_Xbox_1.mpp layout:
 *   WASD             -> Left Stick (Move)
 *   Mouse (captured) -> Right Stick (Look / Aim, radial deadzone compensated)
 *   LMB / RMB        -> Right Trigger (Primary fire) / Left Trigger (Block)
 *   Space            -> A (Jump / Menu Select)
 *   R / Backspace    -> B (Reload / Menu Back)
 *   E                -> X (Use / Interact)
 *   Q / Mouse Wheel  -> Y (Next Weapon)
 *   Z / MMB          -> Black (Zoom)
 *   F / Mouse X1     -> White (Flashlight)
 *   C / LControl     -> Left Thumbstick Click (Crouch / Stealth)
 *   V / LShift       -> Right Thumbstick Click (Nightvision / Eyeshine)
 *   Tab              -> Back (Objectives / Journal)
 *   Esc / Enter      -> Start (Pause-menu / Press START)
 *   Arrow keys       -> D-Pad
 *
 * F9 toggles relative mouse capture (cursor lock for FPS look). Clicking
 * inside the window also offers capture once MKB is active, and focus loss
 * or physical controller use releases capture automatically.
 */
#if !defined(_WIN32)

#include "mkb_input.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    double sens;        /* mouse sensitivity multiplier (default 1.0)    */
    double dz;          /* assumed guest stick deadzone (default 0.18)   */
    double acc;         /* aim curve exponent (1.0 = linear)             */
    double full;        /* mouse counts per poll for full throw          */
    int    invert_y;    /* invert vertical mouse look                    */
} MkbSdlConfig;

static MkbSdlConfig s_cfg = { 1.0, 0.18, 1.0, 10.0, 0 };

/* Lock-free state written on SDL main thread, read/drained on guest thread. */
static volatile int s_dx;
static volatile int s_dy;
static volatile int s_mouse_btn;       /* bit0=L, bit1=R, bit2=M, bit3=X1, bit4=X2 */
static volatile uint8_t s_scancode_down[SDL_NUM_SCANCODES];
static volatile int s_captured;
static volatile int s_focused = 1;
static volatile uint64_t s_wheel_until_ms;
static volatile uint64_t s_last_activity_ms;

static uint64_t mkb_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static void mkb_load_env_config(void)
{
    const char *e;
    double d;

    e = getenv("RECOMP_MKB_SENS");
    if (e && *e) {
        d = strtod(e, NULL);
        if (d > 0.05 && d < 20.0)
            s_cfg.sens = d;
    }
    e = getenv("RECOMP_MKB_DZ");
    if (e && *e) {
        d = strtod(e, NULL);
        if (d >= 0.0 && d < 0.85)
            s_cfg.dz = d;
    }
    e = getenv("RECOMP_MKB_ACC");
    if (e && *e) {
        d = strtod(e, NULL);
        if (d > 0.1 && d < 5.0)
            s_cfg.acc = d;
    }
    e = getenv("RECOMP_MKB_FULL");
    if (e && *e) {
        d = strtod(e, NULL);
        if (d >= 1.0 && d <= 200.0)
            s_cfg.full = d;
    }
    e = getenv("RECOMP_MKB_INVERT_Y");
    if (e && *e)
        s_cfg.invert_y = (*e != '0');
}

int mkb_enabled(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_MKB");
        if (e && *e) {
            on = (*e != '0');
        } else {
#if defined(__APPLE__)
            /* Enabled by default on macOS (without grabbing cursor until F9/click),
             * unless legacy RECOMP_KEYBOARD=1 is explicitly active. */
            const char *kb = getenv("RECOMP_KEYBOARD");
            on = !(kb && *kb && *kb != '0');
#else
            on = 0;
#endif
        }
        if (on)
            mkb_load_env_config();
    }
    return on;
}

void mkb_set_config(float sens, int invert_y)
{
    if (sens > 0.05f && sens < 20.0f)
        s_cfg.sens = (double)sens;
    s_cfg.invert_y = invert_y ? 1 : 0;
}

int mkb_is_captured(void)
{
    return __atomic_load_n(&s_captured, __ATOMIC_ACQUIRE) != 0;
}

uint64_t mkb_last_activity_ms(void)
{
    return __atomic_load_n(&s_last_activity_ms, __ATOMIC_ACQUIRE);
}

static void mkb_clear_inputs(void)
{
    for (int i = 0; i < SDL_NUM_SCANCODES; i++)
        __atomic_store_n(&s_scancode_down[i], 0, __ATOMIC_RELAXED);
    __atomic_store_n(&s_mouse_btn, 0, __ATOMIC_RELEASE);
    __atomic_exchange_n(&s_dx, 0, __ATOMIC_RELAXED);
    __atomic_exchange_n(&s_dy, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&s_wheel_until_ms, 0, __ATOMIC_RELEASE);
}

void mkb_set_captured(void *sdl_window, int captured)
{
    SDL_Window *win = (SDL_Window *)sdl_window;
    int prev = __atomic_exchange_n(&s_captured, captured ? 1 : 0, __ATOMIC_ACQ_REL);

    if (prev != (captured ? 1 : 0)) {
        SDL_SetRelativeMouseMode(captured ? SDL_TRUE : SDL_FALSE);
        if (win)
            SDL_SetWindowGrab(win, captured ? SDL_TRUE : SDL_FALSE);
        __atomic_exchange_n(&s_dx, 0, __ATOMIC_RELAXED);
        __atomic_exchange_n(&s_dy, 0, __ATOMIC_RELAXED);
        if (!captured)
            __atomic_store_n(&s_mouse_btn, 0, __ATOMIC_RELEASE);
        fprintf(stderr, "  [MKB] mouse capture %s (F9 to toggle)\n",
                captured ? "ON" : "OFF");
    }
}

static int is_gameplay_scancode(SDL_Scancode sc)
{
    switch (sc) {
    case SDL_SCANCODE_W:
    case SDL_SCANCODE_A:
    case SDL_SCANCODE_S:
    case SDL_SCANCODE_D:
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_R:
    case SDL_SCANCODE_BACKSPACE:
    case SDL_SCANCODE_E:
    case SDL_SCANCODE_Q:
    case SDL_SCANCODE_Z:
    case SDL_SCANCODE_F:
    case SDL_SCANCODE_C:
    case SDL_SCANCODE_V:
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
    case SDL_SCANCODE_TAB:
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT:
        return 1;
    default:
        return 0;
    }
}

void mkb_sdl_event(void *sdl_window, const void *sdl_event)
{
    const SDL_Event *ev = (const SDL_Event *)sdl_event;
    if (!ev || !mkb_enabled())
        return;

    switch (ev->type) {
    case SDL_KEYDOWN: {
        SDL_Keycode sym = ev->key.keysym.sym;
        SDL_Scancode sc = ev->key.keysym.scancode;
        Uint16 mod = ev->key.keysym.mod;

        /* Release held keys on Cmd/Super shortcuts (Cmd+Tab, Cmd+F, Cmd+Q). */
        if (sym == SDLK_LGUI || sym == SDLK_RGUI) {
            mkb_clear_inputs();
            return;
        }
        if (mod & KMOD_GUI)
            return;
        if (sym == SDLK_RETURN && (mod & KMOD_ALT))
            return;

        if (sym == SDLK_F9 && !ev->key.repeat) {
            int next = !mkb_is_captured();
            mkb_set_captured(sdl_window, next);
            if (next)
                __atomic_store_n(&s_last_activity_ms, mkb_now_ms(), __ATOMIC_RELEASE);
            return;
        }
        if (sym >= SDLK_F1 && sym <= SDLK_F12)
            return;

        if ((unsigned)sc < SDL_NUM_SCANCODES) {
            __atomic_store_n(&s_scancode_down[sc], 1, __ATOMIC_RELEASE);
            if (!ev->key.repeat && is_gameplay_scancode(sc))
                __atomic_store_n(&s_last_activity_ms, mkb_now_ms(), __ATOMIC_RELEASE);
        }
        break;
    }
    case SDL_KEYUP: {
        SDL_Scancode sc = ev->key.keysym.scancode;
        if ((unsigned)sc < SDL_NUM_SCANCODES)
            __atomic_store_n(&s_scancode_down[sc], 0, __ATOMIC_RELEASE);
        break;
    }
    case SDL_MOUSEMOTION:
        if (mkb_is_captured() && __atomic_load_n(&s_focused, __ATOMIC_ACQUIRE)) {
            int rx = ev->motion.xrel;
            int ry = ev->motion.yrel;
            if (rx) __atomic_fetch_add(&s_dx, rx, __ATOMIC_RELAXED);
            if (ry) __atomic_fetch_add(&s_dy, ry, __ATOMIC_RELAXED);
            if (abs(rx) >= 2 || abs(ry) >= 2)
                __atomic_store_n(&s_last_activity_ms, mkb_now_ms(), __ATOMIC_RELEASE);
        }
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        int down = (ev->type == SDL_MOUSEBUTTONDOWN);
        int bit = 0;
        switch (ev->button.button) {
        case SDL_BUTTON_LEFT:   bit = 1;  break;
        case SDL_BUTTON_RIGHT:  bit = 2;  break;
        case SDL_BUTTON_MIDDLE: bit = 4;  break;
        case SDL_BUTTON_X1:     bit = 8;  break;
        case SDL_BUTTON_X2:     bit = 16; break;
        default: break;
        }
        if (down && !mkb_is_captured()) {
            /* Left-clicking inside a focused window captures mouse for FPS look
             * without firing a stray shot on the capture click itself. */
            if (ev->button.button == SDL_BUTTON_LEFT &&
                __atomic_load_n(&s_focused, __ATOMIC_ACQUIRE)) {
                mkb_set_captured(sdl_window, 1);
                __atomic_store_n(&s_last_activity_ms, mkb_now_ms(), __ATOMIC_RELEASE);
            }
            return;
        }
        if (bit) {
            if (down) {
                __atomic_fetch_or(&s_mouse_btn, bit, __ATOMIC_RELEASE);
                __atomic_store_n(&s_last_activity_ms, mkb_now_ms(), __ATOMIC_RELEASE);
            } else {
                __atomic_fetch_and(&s_mouse_btn, ~bit, __ATOMIC_RELEASE);
            }
        }
        break;
    }
    case SDL_MOUSEWHEEL:
        if (ev->wheel.y != 0 && __atomic_load_n(&s_focused, __ATOMIC_ACQUIRE)) {
            uint64_t now = mkb_now_ms();
            __atomic_store_n(&s_wheel_until_ms, now + 120ull, __ATOMIC_RELEASE);
            __atomic_store_n(&s_last_activity_ms, now, __ATOMIC_RELEASE);
        }
        break;
    case SDL_WINDOWEVENT:
        if (ev->window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
            __atomic_store_n(&s_focused, 1, __ATOMIC_RELEASE);
        } else if (ev->window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                   ev->window.event == SDL_WINDOWEVENT_HIDDEN ||
                   ev->window.event == SDL_WINDOWEVENT_MINIMIZED) {
            __atomic_store_n(&s_focused, 0, __ATOMIC_RELEASE);
            mkb_clear_inputs();
            if (mkb_is_captured())
                mkb_set_captured(sdl_window, 0);
        }
        break;
    default:
        break;
    }
}

static void mkb_aim_vector(double ax, double ay, SHORT *out_x, SHORT *out_y)
{
    double r = hypot(ax, ay);
    double len, fx, fy;
    long v;

    if (r <= 0.0) {
        *out_x = 0;
        *out_y = 0;
        return;
    }
    double r_clamped = (r > 1.0) ? 1.0 : r;
    len = s_cfg.dz + (1.0 - s_cfg.dz) * pow(r_clamped, s_cfg.acc);
    len *= s_cfg.sens;
    if (len > 1.0)
        len = 1.0;
    fx = (ax / r) * len;
    fy = (ay / r) * len;
    v = (long)llround(fx * 32767.0);
    *out_x = (SHORT)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    v = (long)llround(fy * 32767.0);
    *out_y = (SHORT)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

#define MKB_DOWN(sc) (__atomic_load_n(&s_scancode_down[(sc)], __ATOMIC_RELAXED) != 0)

int mkb_merge(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    static DWORD s_packet = 1;
    SHORT aim_x = 0, aim_y = 0, mov_x = 0, mov_y = 0;
    WORD b = 0;
    BYTE analog[8];
    int dx, dy, btn, any = 0;

    if (!pState || dwPort != 0 || !mkb_enabled())
        return 0;

    if (!__atomic_load_n(&s_focused, __ATOMIC_ACQUIRE)) {
        __atomic_exchange_n(&s_dx, 0, __ATOMIC_RELAXED);
        __atomic_exchange_n(&s_dy, 0, __ATOMIC_RELAXED);
        return 0;
    }

    dx  = __atomic_exchange_n(&s_dx, 0, __ATOMIC_ACQ_REL);
    dy  = __atomic_exchange_n(&s_dy, 0, __ATOMIC_ACQ_REL);
    btn = __atomic_load_n(&s_mouse_btn, __ATOMIC_ACQUIRE);
    memset(analog, 0, sizeof analog);

    /* Mouse buttons (active while captured) */
    if (mkb_is_captured()) {
        if (btn & 0x01) analog[XBOX_BUTTON_RTRIGGER] = 255; /* Primary fire / Punch */
        if (btn & 0x02) analog[XBOX_BUTTON_LTRIGGER] = 255; /* Secondary fire / Block */
        if (btn & 0x04) analog[XBOX_BUTTON_BLACK]    = 255; /* Zoom (MMB) */
        if (btn & 0x08) analog[XBOX_BUTTON_WHITE]    = 255; /* Flashlight (X1) */
        if (btn & 0x10) analog[XBOX_BUTTON_B]        = 255; /* Reload (X2) */

        if (dx || dy) {
            double ax =  (double)dx / s_cfg.full;
            double ay = -(double)dy / s_cfg.full;
            if (s_cfg.invert_y)
                ay = -ay;
            mkb_aim_vector(ax, ay, &aim_x, &aim_y);
        }
    }

    /* WASD -> Left Stick */
    {
        double mx = 0.0, my = 0.0;
        if (MKB_DOWN(SDL_SCANCODE_W)) my += 1.0;
        if (MKB_DOWN(SDL_SCANCODE_S)) my -= 1.0;
        if (MKB_DOWN(SDL_SCANCODE_A)) mx -= 1.0;
        if (MKB_DOWN(SDL_SCANCODE_D)) mx += 1.0;
        if (mx != 0.0 || my != 0.0) {
            double r = hypot(mx, my);
            mov_x = (SHORT)((mx / r) * 32767.0);
            mov_y = (SHORT)((my / r) * 32767.0);
        }
    }

    /* Riddick Config_Xbox_1.mpp face, shoulder, stick-click, and menu keys */
    if (MKB_DOWN(SDL_SCANCODE_SPACE))
        analog[XBOX_BUTTON_A] = 255; /* Jump / Menu Select */
    if (MKB_DOWN(SDL_SCANCODE_R) || MKB_DOWN(SDL_SCANCODE_BACKSPACE))
        analog[XBOX_BUTTON_B] = 255; /* Reload / Menu Back */
    if (MKB_DOWN(SDL_SCANCODE_E))
        analog[XBOX_BUTTON_X] = 255; /* Use / Interact */
    if (MKB_DOWN(SDL_SCANCODE_Q) ||
        (__atomic_load_n(&s_wheel_until_ms, __ATOMIC_ACQUIRE) > mkb_now_ms()))
        analog[XBOX_BUTTON_Y] = 255; /* Next weapon */
    if (MKB_DOWN(SDL_SCANCODE_Z))
        analog[XBOX_BUTTON_BLACK] = 255; /* Zoom */
    if (MKB_DOWN(SDL_SCANCODE_F))
        analog[XBOX_BUTTON_WHITE] = 255; /* Flashlight */

    if (MKB_DOWN(SDL_SCANCODE_C) || MKB_DOWN(SDL_SCANCODE_LCTRL) || MKB_DOWN(SDL_SCANCODE_RCTRL))
        b |= XBOX_GAMEPAD_LEFT_THUMB;  /* Crouch / Stealth */
    if (MKB_DOWN(SDL_SCANCODE_V) || MKB_DOWN(SDL_SCANCODE_LSHIFT) || MKB_DOWN(SDL_SCANCODE_RSHIFT))
        b |= XBOX_GAMEPAD_RIGHT_THUMB; /* Nightvision / Eyeshine */
    if (MKB_DOWN(SDL_SCANCODE_TAB))
        b |= XBOX_GAMEPAD_BACK;        /* Objectives / Journal */
    if (MKB_DOWN(SDL_SCANCODE_ESCAPE) || MKB_DOWN(SDL_SCANCODE_RETURN) || MKB_DOWN(SDL_SCANCODE_KP_ENTER))
        b |= XBOX_GAMEPAD_START;       /* Pause-menu / Press START */

    if (MKB_DOWN(SDL_SCANCODE_UP))    b |= XBOX_GAMEPAD_DPAD_UP;
    if (MKB_DOWN(SDL_SCANCODE_DOWN))  b |= XBOX_GAMEPAD_DPAD_DOWN;
    if (MKB_DOWN(SDL_SCANCODE_LEFT))  b |= XBOX_GAMEPAD_DPAD_LEFT;
    if (MKB_DOWN(SDL_SCANCODE_RIGHT)) b |= XBOX_GAMEPAD_DPAD_RIGHT;

    if (b) {
        pState->Gamepad.wButtons |= b;
        any = 1;
    }
    for (int i = 0; i < 8; i++) {
        if (analog[i] > pState->Gamepad.bAnalogButtons[i]) {
            pState->Gamepad.bAnalogButtons[i] = analog[i];
            any = 1;
        }
    }
    if (mov_x || mov_y) {
        pState->Gamepad.sThumbLX = mov_x;
        pState->Gamepad.sThumbLY = mov_y;
        any = 1;
    }
    if (aim_x || aim_y) {
        pState->Gamepad.sThumbRX = aim_x;
        pState->Gamepad.sThumbRY = aim_y;
        any = 1;
    }

    if (any)
        pState->dwPacketNumber = ++s_packet;
    return any;
}

#endif /* !_WIN32 */
