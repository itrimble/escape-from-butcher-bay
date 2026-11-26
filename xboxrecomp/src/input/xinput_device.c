/**
 * Xbox Input Compatibility Layer
 *
 * Translates the Xbox controller API to a host gamepad backend.
 * Handles the structural differences between the Xbox gamepad
 * (analog buttons as bytes, separate trigger channels) and the host
 * (digital face buttons, trigger axes).
 *
 *   _WIN32 -> Windows XInput
 *   POSIX  -> SDL2 GameController
 */

#include "xinput_xbox.h"
#include "keyboard.h"
#include "mkb_input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Merge the keyboard on top of a pad on port 0 rather than only standing in
 * for a missing one.
 *
 * The first version put the keyboard behind XInput's failure, on the
 * assumption that with nothing plugged in the call would fail. It does
 * not: under Wine XInputGetState returns ERROR_SUCCESS and a gamepad
 * with every button at rest, so the fallback was unreachable and
 * pressing a key did nothing at all.
 *
 * Merging is also the better rule. A real pad keeps working -- its
 * buttons are already in pState and the keyboard only adds to them --
 * and there is no special case left to get wrong. */
static void keyboard_merge(XBOX_INPUT_STATE *pState)
{
    XBOX_INPUT_STATE kb;
    int i;

    if (!xbox_InputKeyboardPoll(&kb))
        return;
    pState->Gamepad.wButtons |= kb.Gamepad.wButtons;
    for (i = 0; i < 8; i++)
        if (kb.Gamepad.bAnalogButtons[i] > pState->Gamepad.bAnalogButtons[i])
            pState->Gamepad.bAnalogButtons[i] = kb.Gamepad.bAnalogButtons[i];
    if (kb.Gamepad.sThumbLX) pState->Gamepad.sThumbLX = kb.Gamepad.sThumbLX;
    if (kb.Gamepad.sThumbLY) pState->Gamepad.sThumbLY = kb.Gamepad.sThumbLY;
    if (kb.Gamepad.sThumbRX) pState->Gamepad.sThumbRX = kb.Gamepad.sThumbRX;
    if (kb.Gamepad.sThumbRY) pState->Gamepad.sThumbRY = kb.Gamepad.sThumbRY;
    /* The input layer records edges, so an unchanged packet number is
     * read as the same state and the press never happens. */
    pState->dwPacketNumber = kb.dwPacketNumber;
}

/* ======================================================================== */
#if defined(_WIN32)
/* ====================  XInput backend  ================================== */
/* ======================================================================== */

#include <xinput.h>
#pragma comment(lib, "xinput.lib")

static BOOL  g_controller_connected[XBOX_MAX_CONTROLLERS] = { FALSE };
static DWORD g_last_packet[XBOX_MAX_CONTROLLERS] = { 0 };

/* The keyboard on port 0 (RECOMP_KEYBOARD=1) comes from keyboard.c, shared
 * with the SDL backend; the GDI window in fb_present.c records the keys. */

void xbox_InputInit(void)
{
    for (DWORD i = 0; i < XBOX_MAX_CONTROLLERS; i++) {
        XINPUT_STATE state;
        DWORD result = XInputGetState(i, &state);
        g_controller_connected[i] = (result == ERROR_SUCCESS);
    }
}

DWORD xbox_InputGetState(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    XINPUT_STATE xi_state;
    DWORD result;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pState)
        return ERROR_DEVICE_NOT_CONNECTED;

    result = XInputGetState(dwPort, &xi_state);
    if (result != ERROR_SUCCESS) {
        g_controller_connected[dwPort] = FALSE;
        if (dwPort == 0) {
            /* Keyboard and mouse stand in for an absent pad, so the game is
             * playable with no controller plugged in. */
            int kb;
            memset(pState, 0, sizeof *pState);
            kb = xbox_InputKeyboardPoll(pState);
            if (mkb_merge(dwPort, pState))
                g_controller_connected[dwPort] = TRUE;
            if (kb || mkb_enabled())
                return ERROR_SUCCESS;
        }
        return result;
    }

    g_controller_connected[dwPort] = TRUE;
    g_last_packet[dwPort] = xi_state.dwPacketNumber;

    memset(pState, 0, sizeof(XBOX_INPUT_STATE));
    pState->dwPacketNumber = xi_state.dwPacketNumber;
    pState->Gamepad.wButtons = xi_state.Gamepad.wButtons & 0x00FF;

    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_A] =
        (xi_state.Gamepad.wButtons & XINPUT_GAMEPAD_A) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_B] =
        (xi_state.Gamepad.wButtons & XINPUT_GAMEPAD_B) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_X] =
        (xi_state.Gamepad.wButtons & XINPUT_GAMEPAD_X) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_Y] =
        (xi_state.Gamepad.wButtons & XINPUT_GAMEPAD_Y) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_BLACK] =
        (xi_state.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_WHITE] =
        (xi_state.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_LTRIGGER] = xi_state.Gamepad.bLeftTrigger;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] = xi_state.Gamepad.bRightTrigger;

    pState->Gamepad.sThumbLX = xi_state.Gamepad.sThumbLX;
    pState->Gamepad.sThumbLY = xi_state.Gamepad.sThumbLY;
    pState->Gamepad.sThumbRX = xi_state.Gamepad.sThumbRX;
    pState->Gamepad.sThumbRY = xi_state.Gamepad.sThumbRY;

    if (dwPort == 0)
        keyboard_merge(pState);

    /* Mouse+keyboard merges on top of a real pad too: the mouse owns the
     * aim stick while it is moving, WASD owns movement while held. */
    if (dwPort == 0)
        mkb_merge(dwPort, pState);

    return ERROR_SUCCESS;
}

DWORD xbox_InputSetState(DWORD dwPort, const XBOX_VIBRATION *pVibration)
{
    XINPUT_VIBRATION xi_vib;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pVibration)
        return ERROR_DEVICE_NOT_CONNECTED;

    xi_vib.wLeftMotorSpeed = pVibration->wLeftMotorSpeed;
    xi_vib.wRightMotorSpeed = pVibration->wRightMotorSpeed;
    return XInputSetState(dwPort, &xi_vib);
}

BOOL xbox_InputIsConnected(DWORD dwPort)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS) return FALSE;
    return g_controller_connected[dwPort];
}

DWORD xbox_InputGetCapabilities(DWORD dwPort, DWORD dwFlags, XBOX_INPUT_CAPABILITIES *pCaps)
{
    XINPUT_CAPABILITIES xi_caps;
    DWORD result;

    if (dwPort >= XBOX_MAX_CONTROLLERS || !pCaps)
        return ERROR_DEVICE_NOT_CONNECTED;

    result = XInputGetCapabilities(dwPort, dwFlags, &xi_caps);
    if (result != ERROR_SUCCESS) return result;

    memset(pCaps, 0, sizeof(XBOX_INPUT_CAPABILITIES));
    pCaps->Type = xi_caps.Type;
    pCaps->SubType = xi_caps.SubType;
    pCaps->Flags = xi_caps.Flags;
    return ERROR_SUCCESS;
}

/* ======================================================================== */
#else /* !_WIN32 */
/* ====================  SDL2 GameController backend  ===================== */
/* ======================================================================== */

#include <SDL.h>
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <time.h>

static SDL_GameController *g_pads[XBOX_MAX_CONTROLLERS];
static BOOL  g_controller_connected[XBOX_MAX_CONTROLLERS];
static DWORD g_packet[XBOX_MAX_CONTROLLERS];

/* Snapshot updated strictly on the main thread when g_main_pump is active.
 * Background threads (e.g. OHCI USB polling) read only this snapshot and queue
 * rumble updates here so SDL joystick APIs are never called concurrently with
 * SDL_WaitEventTimeout/Event3to2 inside sdl2-compat on macOS. */
static pthread_mutex_t g_pad_lock = PTHREAD_MUTEX_INITIALIZER;
static XBOX_INPUT_STATE g_snap_state[XBOX_MAX_CONTROLLERS];
static BOOL g_snap_connected[XBOX_MAX_CONTROLLERS];
static int g_snap_any_open;
static int g_pad_family[XBOX_MAX_CONTROLLERS];
static char g_pad_name[XBOX_MAX_CONTROLLERS][64];
static uint64_t g_last_pad_activity_ms;
static char g_input_toast[160];
static volatile int g_input_toast_ready;
static XBOX_VIBRATION g_rumble_pending[XBOX_MAX_CONTROLLERS];
static XBOX_VIBRATION g_rumble_last[XBOX_MAX_CONTROLLERS];
static uint64_t g_rumble_last_ms[XBOX_MAX_CONTROLLERS];
static int g_rumble_dirty[XBOX_MAX_CONTROLLERS];

/* Configurable modern stick shaping (radial deadzone, response curve, sens). */
static int   g_stick_cfg_loaded = 0;
static float g_stick_deadzone = 0.08f;
static float g_stick_curve = 1.0f;
static float g_stick_sens = 1.0f;

/* Set while the framebuffer window's main thread pumps SDL events
 * (src/video/fb_present_sdl.c). The pump already updates the controllers,
 * and SDL_GameControllerUpdate pumps events itself, which on macOS must only
 * happen on the main thread; so then this side only reads them. */
static SDL_atomic_t g_main_pump;
static SDL_atomic_t g_pad_refresh_needed;
static uint64_t g_last_pad_refresh_ms;

static uint64_t pad_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static void stick_tuning_ensure_loaded(void)
{
    if (g_stick_cfg_loaded)
        return;
    g_stick_cfg_loaded = 1;
    const char *e = getenv("RECOMP_STICK_DEADZONE");
    if (e && *e) {
        float v = (float)atof(e);
        if (v >= 0.0f && v <= 0.45f)
            g_stick_deadzone = v;
    }
    e = getenv("RECOMP_STICK_CURVE");
    if (e && *e) {
        float v = (float)atof(e);
        if (v >= 0.5f && v <= 3.0f)
            g_stick_curve = v;
    }
    e = getenv("RECOMP_STICK_SENS");
    if (e && *e) {
        float v = (float)atof(e);
        if (v >= 0.25f && v <= 2.5f)
            g_stick_sens = v;
    }
}

void xbox_InputSetStickTuning(float deadzone, float curve, float sensitivity)
{
    g_stick_cfg_loaded = 1;
    if (deadzone >= 0.0f && deadzone <= 0.45f)
        g_stick_deadzone = deadzone;
    if (curve >= 0.5f && curve <= 3.0f)
        g_stick_curve = curve;
    if (sensitivity >= 0.25f && sensitivity <= 2.5f)
        g_stick_sens = sensitivity;
}

static void apply_radial_stick(SHORT in_x, SHORT in_y, SHORT *out_x, SHORT *out_y)
{
    stick_tuning_ensure_loaded();
    double nx = (double)in_x / 32767.0;
    double ny = (double)in_y / 32767.0;
    if (nx < -1.0) nx = -1.0;
    if (ny < -1.0) ny = -1.0;
    double r = hypot(nx, ny);
    double dz = (double)g_stick_deadzone;

    if (r <= dz || r <= 1e-6) {
        *out_x = 0;
        *out_y = 0;
        return;
    }
    double clamped = (r > 1.0) ? 1.0 : r;
    double norm = (clamped - dz) / (1.0 - dz);
    if (g_stick_curve != 1.0f)
        norm = pow(norm, (double)g_stick_curve);
    norm *= (double)g_stick_sens;
    if (norm > 1.0)
        norm = 1.0;
    long ox = (long)llround((nx / r) * norm * 32767.0);
    long oy = (long)llround((ny / r) * norm * 32767.0);
    *out_x = (SHORT)(ox > 32767 ? 32767 : ox < -32768 ? -32768 : ox);
    *out_y = (SHORT)(oy > 32767 ? 32767 : oy < -32768 ? -32768 : oy);
}

static int str_contains_ci(const char *hay, const char *needle)
{
    if (!hay || !needle || !*needle)
        return 0;
    size_t nlen = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < nlen && hay[i] &&
               tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen)
            return 1;
    }
    return 0;
}

static int detect_controller_family(SDL_GameController *c)
{
    if (!c)
        return XBOX_GLYPH_XBOX;
    SDL_GameControllerType type = SDL_GameControllerGetType(c);
    if (type == SDL_CONTROLLER_TYPE_PS3 ||
        type == SDL_CONTROLLER_TYPE_PS4 ||
        type == SDL_CONTROLLER_TYPE_PS5)
        return XBOX_GLYPH_PS;
    if (SDL_GameControllerGetVendor(c) == 0x054Cu) /* Sony Interactive Entertainment */
        return XBOX_GLYPH_PS;
    const char *name = SDL_GameControllerName(c);
    if (name && (str_contains_ci(name, "playstation") ||
                 str_contains_ci(name, "dualshock") ||
                 str_contains_ci(name, "dualsense") ||
                 str_contains_ci(name, "ps4") ||
                 str_contains_ci(name, "ps5") ||
                 str_contains_ci(name, "ps3")))
        return XBOX_GLYPH_PS;
    return XBOX_GLYPH_XBOX;
}

static int pad_state_has_activity(const XBOX_INPUT_STATE *st)
{
    if (st->Gamepad.wButtons)
        return 1;
    for (int i = 0; i < 6; i++)
        if (st->Gamepad.bAnalogButtons[i] >= 30)
            return 1;
    if (st->Gamepad.bAnalogButtons[XBOX_BUTTON_LTRIGGER] >= 24 ||
        st->Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] >= 24)
        return 1;
    if (abs(st->Gamepad.sThumbLX) > 2000 || abs(st->Gamepad.sThumbLY) > 2000 ||
        abs(st->Gamepad.sThumbRX) > 2000 || abs(st->Gamepad.sThumbRY) > 2000)
        return 1;
    return 0;
}

uint64_t xbox_InputLastPadActivityMs(void)
{
    return __atomic_load_n(&g_last_pad_activity_ms, __ATOMIC_ACQUIRE);
}

int xbox_InputConsumeToast(char *buf, size_t cap)
{
    if (!buf || cap == 0 || !__atomic_load_n(&g_input_toast_ready, __ATOMIC_ACQUIRE))
        return 0;
    int got = 0;
    pthread_mutex_lock(&g_pad_lock);
    if (__atomic_load_n(&g_input_toast_ready, __ATOMIC_RELAXED) && g_input_toast[0]) {
        snprintf(buf, cap, "%s", g_input_toast);
        g_input_toast[0] = '\0';
        __atomic_store_n(&g_input_toast_ready, 0, __ATOMIC_RELEASE);
        got = 1;
    }
    pthread_mutex_unlock(&g_pad_lock);
    return got;
}

int xbox_InputControllerFamily(DWORD dwPort)
{
    int fam = XBOX_GLYPH_XBOX;
    if (dwPort >= XBOX_MAX_CONTROLLERS)
        return fam;
    pthread_mutex_lock(&g_pad_lock);
    if (g_snap_connected[dwPort])
        fam = g_pad_family[dwPort];
    pthread_mutex_unlock(&g_pad_lock);
    return fam;
}

const char *xbox_InputControllerName(DWORD dwPort)
{
    static char s_name_copy[64];
    if (dwPort >= XBOX_MAX_CONTROLLERS)
        return "None";
    pthread_mutex_lock(&g_pad_lock);
    if (g_snap_connected[dwPort] && g_pad_name[dwPort][0]) {
        snprintf(s_name_copy, sizeof s_name_copy, "%s", g_pad_name[dwPort]);
        pthread_mutex_unlock(&g_pad_lock);
        return s_name_copy;
    }
    pthread_mutex_unlock(&g_pad_lock);
    return mkb_enabled() ? "Keyboard + Mouse" : "No Controller";
}

int xbox_InputActiveGlyphStyle(void)
{
    BOOL pad0_conn = FALSE;
    int pad0_fam = XBOX_GLYPH_XBOX;
    pthread_mutex_lock(&g_pad_lock);
    pad0_conn = g_snap_connected[0];
    pad0_fam = g_pad_family[0];
    pthread_mutex_unlock(&g_pad_lock);

    uint64_t pad_ms = xbox_InputLastPadActivityMs();
    uint64_t mkb_ms = mkb_enabled() ? mkb_last_activity_ms() : 0ull;

    if (mkb_enabled() && (mkb_is_captured() || (mkb_ms > 0 && mkb_ms >= pad_ms)))
        return XBOX_GLYPH_PC;
    if (pad0_conn)
        return pad0_fam;
    if (mkb_enabled())
        return XBOX_GLYPH_PC;
    return XBOX_GLYPH_XBOX;
}

void xbox_InputSetMainPump(int on)
{
    SDL_AtomicSet(&g_main_pump, on);
}

void xbox_InputNotifyDeviceChange(void)
{
    SDL_AtomicSet(&g_pad_refresh_needed, 1);
}

static void update_controllers(void)
{
    if (!SDL_AtomicGet(&g_main_pump))
        SDL_GameControllerUpdate();
}

static void sample_controller_state(SDL_GameController *c, XBOX_INPUT_STATE *pState)
{
    memset(pState, 0, sizeof(XBOX_INPUT_STATE));

    WORD btn = 0;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_UP))    btn |= XBOX_GAMEPAD_DPAD_UP;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  btn |= XBOX_GAMEPAD_DPAD_DOWN;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  btn |= XBOX_GAMEPAD_DPAD_LEFT;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) btn |= XBOX_GAMEPAD_DPAD_RIGHT;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_START))      btn |= XBOX_GAMEPAD_START;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_BACK))       btn |= XBOX_GAMEPAD_BACK;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_LEFTSTICK))  btn |= XBOX_GAMEPAD_LEFT_THUMB;
    if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) btn |= XBOX_GAMEPAD_RIGHT_THUMB;
    pState->Gamepad.wButtons = btn;

    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_A] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_A) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_B] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_B) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_X] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_X) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_Y] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_Y) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_BLACK] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ? 255 : 0;
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_WHITE] =
        SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) ? 255 : 0;

    /* SDL trigger axes are 0..32767 -> Xbox analog button 0..255 */
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_LTRIGGER] =
        (BYTE)(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7);
    pState->Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] =
        (BYTE)(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7);

    /* SDL Y axis points down; the Xbox Y axis points up -- invert.
     * Use (-1 - v) so v = -32768 does not overflow SHORT. */
    SHORT raw_lx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);
    SHORT raw_ly = (SHORT)(-1 - SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY));
    SHORT raw_rx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX);
    SHORT raw_ry = (SHORT)(-1 - SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY));
    apply_radial_stick(raw_lx, raw_ly, &pState->Gamepad.sThumbLX, &pState->Gamepad.sThumbLY);
    apply_radial_stick(raw_rx, raw_ry, &pState->Gamepad.sThumbRX, &pState->Gamepad.sThumbRY);
}

static int controller_is_open_locked(SDL_JoystickID instance_id)
{
    for (int slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++) {
        if (g_pads[slot]) {
            SDL_Joystick *joystick = SDL_GameControllerGetJoystick(g_pads[slot]);
            if (joystick && SDL_JoystickInstanceID(joystick) == instance_id)
                return 1;
        }
    }
    return 0;
}

static void refresh_controllers_locked(void)
{
    int count;

    for (int slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++) {
        if (g_pads[slot] && !SDL_GameControllerGetAttached(g_pads[slot])) {
            SDL_GameControllerClose(g_pads[slot]);
            g_pads[slot] = NULL;
            g_controller_connected[slot] = FALSE;
        }
    }

    count = SDL_NumJoysticks();
    for (int i = 0; i < count; i++) {
        SDL_GameController *controller;
        SDL_JoystickID instance_id;
        int slot;

        if (!SDL_IsGameController(i))
            continue;
        instance_id = SDL_JoystickGetDeviceInstanceID(i);
        if (instance_id < 0 || controller_is_open_locked(instance_id))
            continue;
        for (slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++)
            if (!g_pads[slot])
                break;
        if (slot == XBOX_MAX_CONTROLLERS)
            break;
        controller = SDL_GameControllerOpen(i);
        if (controller) {
            g_pads[slot] = controller;
            g_controller_connected[slot] = TRUE;
        }
    }
}

void xbox_InputMainThreadPoll(void)
{
    XBOX_INPUT_STATE states[XBOX_MAX_CONTROLLERS];
    BOOL connected[XBOX_MAX_CONTROLLERS];
    int families[XBOX_MAX_CONTROLLERS];
    char names[XBOX_MAX_CONTROLLERS][64];
    XBOX_VIBRATION rumbles[XBOX_MAX_CONTROLLERS];
    int rumble_dirty[XBOX_MAX_CONTROLLERS];
    int any = 0;

    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER))
        return;

    pthread_mutex_lock(&g_pad_lock);
    for (int slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++) {
        rumble_dirty[slot] = g_rumble_dirty[slot];
        rumbles[slot] = g_rumble_pending[slot];
        g_rumble_dirty[slot] = 0;
    }
    pthread_mutex_unlock(&g_pad_lock);

    SDL_LockJoysticks();
    {
        uint64_t now_ms = pad_now_ms();
        int do_refresh = (SDL_AtomicSet(&g_pad_refresh_needed, 0) != 0) ||
                         g_last_pad_refresh_ms == 0 ||
                         (now_ms - g_last_pad_refresh_ms) >= 250ull;
        if (!do_refresh) {
            for (int slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++) {
                if (g_pads[slot] && !SDL_GameControllerGetAttached(g_pads[slot])) {
                    do_refresh = 1;
                    break;
                }
            }
        }
        if (do_refresh) {
            refresh_controllers_locked();
            g_last_pad_refresh_ms = now_ms ? now_ms : 1ull;
        }
    }
    for (int slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++) {
        SDL_GameController *c = g_pads[slot];
        names[slot][0] = '\0';
        families[slot] = XBOX_GLYPH_XBOX;
        if (c && SDL_GameControllerGetAttached(c)) {
            connected[slot] = TRUE;
            families[slot] = detect_controller_family(c);
            const char *cname = SDL_GameControllerName(c);
            snprintf(names[slot], sizeof names[slot], "%s", cname ? cname : "Game Controller");
            sample_controller_state(c, &states[slot]);
            if (slot == 0 && pad_state_has_activity(&states[slot]))
                __atomic_store_n(&g_last_pad_activity_ms, pad_now_ms(), __ATOMIC_RELEASE);
            if (rumble_dirty[slot])
                SDL_GameControllerRumble(c, rumbles[slot].wLeftMotorSpeed,
                                         rumbles[slot].wRightMotorSpeed, 1000);
            any = 1;
        } else {
            connected[slot] = FALSE;
            memset(&states[slot], 0, sizeof states[slot]);
        }
        g_controller_connected[slot] = connected[slot];
    }
    SDL_UnlockJoysticks();

    pthread_mutex_lock(&g_pad_lock);
    for (int slot = 0; slot < XBOX_MAX_CONTROLLERS; slot++) {
        if (connected[slot] && !g_snap_connected[slot]) {
            const char *fam_str = (families[slot] == XBOX_GLYPH_PS) ? "PlayStation" : "Xbox";
            fprintf(stderr, "  [INPUT] port %d connected: '%s' (glyphs: %s)\n",
                    slot, names[slot], fam_str);
            if (slot == 0) {
                /* Immediately switch active glyphs to PlayStation/Xbox upon Bluetooth/USB
                 * pair even before the user presses a button, and queue a crisp OSD toast. */
                __atomic_store_n(&g_last_pad_activity_ms, pad_now_ms() + 1ull, __ATOMIC_RELEASE);
                snprintf(g_input_toast, sizeof g_input_toast,
                         "Controller Connected: %s (%s Glyphs)", names[slot], fam_str);
                __atomic_store_n(&g_input_toast_ready, 1, __ATOMIC_RELEASE);
            }
        } else if (!connected[slot] && g_snap_connected[slot] && slot == 0) {
            fprintf(stderr, "  [INPUT] port 0 disconnected\n");
            snprintf(g_input_toast, sizeof g_input_toast,
                     "Controller Disconnected (%s)",
                     mkb_enabled() ? "Computer Controls Active" : "No Controller");
            __atomic_store_n(&g_input_toast_ready, 1, __ATOMIC_RELEASE);
        }
        g_snap_connected[slot] = connected[slot];
        g_snap_state[slot] = states[slot];
        g_pad_family[slot] = families[slot];
        memcpy(g_pad_name[slot], names[slot], sizeof g_pad_name[slot]);
    }
    g_snap_any_open = any;
    pthread_mutex_unlock(&g_pad_lock);
}

static SDL_GameController *controller_for_port_locked(DWORD port)
{
    SDL_GameController *controller = g_pads[port];

    if (!controller || !SDL_GameControllerGetAttached(controller)) {
        refresh_controllers_locked();
        controller = g_pads[port];
    }
    g_controller_connected[port] =
        controller && SDL_GameControllerGetAttached(controller);
    return g_controller_connected[port] ? controller : NULL;
}

/* Whether any controller is open: SDL must stay up for it at shutdown. */
int xbox_InputAnyOpen(void)
{
    int any = 0;

    if (SDL_AtomicGet(&g_main_pump)) {
        pthread_mutex_lock(&g_pad_lock);
        any = g_snap_any_open;
        pthread_mutex_unlock(&g_pad_lock);
        return any;
    }

    update_controllers();
    SDL_LockJoysticks();
    for (int i = 0; i < XBOX_MAX_CONTROLLERS; i++) {
        if (g_pads[i] && !SDL_GameControllerGetAttached(g_pads[i])) {
            SDL_GameControllerClose(g_pads[i]);
            g_pads[i] = NULL;
            g_controller_connected[i] = FALSE;
        }
        any |= g_pads[i] != NULL;
    }
    SDL_UnlockJoysticks();
    return any;
}

void xbox_InputInit(void)
{
    if (SDL_AtomicGet(&g_main_pump))
        return;

    /* Keep the default SIGINT/SIGTERM: SDL would turn them into an SDL_QUIT
     * that nothing reads without a window, and Ctrl-C would stop working. */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER))
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_LockJoysticks();
    refresh_controllers_locked();
    SDL_UnlockJoysticks();
}

DWORD xbox_InputGetState(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pState)
        return ERROR_DEVICE_NOT_CONNECTED;

    if (SDL_AtomicGet(&g_main_pump)) {
        BOOL connected;
        pthread_mutex_lock(&g_pad_lock);
        connected = g_snap_connected[dwPort];
        if (connected) {
            *pState = g_snap_state[dwPort];
            pState->dwPacketNumber = ++g_packet[dwPort];
        }
        pthread_mutex_unlock(&g_pad_lock);
        if (!connected) {
            if (dwPort == 0) {
                memset(pState, 0, sizeof *pState);
                int kb = xbox_InputKeyboardPoll(pState);
                mkb_merge(dwPort, pState);
                if (kb || mkb_enabled())
                    return ERROR_SUCCESS;
            }
            return ERROR_DEVICE_NOT_CONNECTED;
        }
        if (dwPort == 0) {
            keyboard_merge(pState);
            mkb_merge(dwPort, pState);
        }
        return ERROR_SUCCESS;
    }

    update_controllers();
    SDL_LockJoysticks();
    SDL_GameController *c = controller_for_port_locked(dwPort);
    if (!c) {
        SDL_UnlockJoysticks();
        if (dwPort == 0) {
            memset(pState, 0, sizeof *pState);
            int kb = xbox_InputKeyboardPoll(pState);
            mkb_merge(dwPort, pState);
            if (kb || mkb_enabled())
                return ERROR_SUCCESS;
        }
        return ERROR_DEVICE_NOT_CONNECTED;
    }

    sample_controller_state(c, pState);
    pState->dwPacketNumber = ++g_packet[dwPort];
    SDL_UnlockJoysticks();

    if (dwPort == 0) {
        keyboard_merge(pState);
        mkb_merge(dwPort, pState);
    }
    return ERROR_SUCCESS;
}

DWORD xbox_InputSetState(DWORD dwPort, const XBOX_VIBRATION *pVibration)
{
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pVibration)
        return ERROR_DEVICE_NOT_CONNECTED;

    if (SDL_AtomicGet(&g_main_pump)) {
        BOOL connected;
        uint64_t now_ms = pad_now_ms();
        pthread_mutex_lock(&g_pad_lock);
        connected = g_snap_connected[dwPort];
        if (connected) {
            int changed = (pVibration->wLeftMotorSpeed != g_rumble_last[dwPort].wLeftMotorSpeed ||
                           pVibration->wRightMotorSpeed != g_rumble_last[dwPort].wRightMotorSpeed);
            int active = (pVibration->wLeftMotorSpeed != 0 || pVibration->wRightMotorSpeed != 0);
            if (changed || (active && (now_ms - g_rumble_last_ms[dwPort]) >= 400ull)) {
                g_rumble_pending[dwPort] = *pVibration;
                g_rumble_last[dwPort] = *pVibration;
                g_rumble_last_ms[dwPort] = now_ms;
                g_rumble_dirty[dwPort] = 1;
            }
        }
        pthread_mutex_unlock(&g_pad_lock);
        return connected ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
    }

    update_controllers();
    SDL_LockJoysticks();
    SDL_GameController *c = controller_for_port_locked(dwPort);
    if (!c) {
        SDL_UnlockJoysticks();
        return ERROR_DEVICE_NOT_CONNECTED;
    }

    /* SDL rumble needs a duration; refresh for ~1s on each call (the game
     * polls vibration continuously). */
    SDL_GameControllerRumble(c, pVibration->wLeftMotorSpeed,
                             pVibration->wRightMotorSpeed, 1000);
    SDL_UnlockJoysticks();
    return ERROR_SUCCESS;
}

BOOL xbox_InputIsConnected(DWORD dwPort)
{
    BOOL connected;

    if (dwPort >= XBOX_MAX_CONTROLLERS)
        return FALSE;
    if (dwPort == 0 && mkb_enabled())
        return TRUE;
    if (SDL_AtomicGet(&g_main_pump)) {
        pthread_mutex_lock(&g_pad_lock);
        connected = g_snap_connected[dwPort];
        pthread_mutex_unlock(&g_pad_lock);
        return connected;
    }
    update_controllers();
    SDL_LockJoysticks();
    connected = controller_for_port_locked(dwPort) != NULL;
    SDL_UnlockJoysticks();
    return connected;
}

DWORD xbox_InputGetCapabilities(DWORD dwPort, DWORD dwFlags, XBOX_INPUT_CAPABILITIES *pCaps)
{
    (void)dwFlags;
    if (dwPort >= XBOX_MAX_CONTROLLERS || !pCaps)
        return ERROR_DEVICE_NOT_CONNECTED;

    if (SDL_AtomicGet(&g_main_pump)) {
        BOOL connected;
        pthread_mutex_lock(&g_pad_lock);
        connected = g_snap_connected[dwPort];
        pthread_mutex_unlock(&g_pad_lock);
        if (!connected && !(dwPort == 0 && mkb_enabled()))
            return ERROR_DEVICE_NOT_CONNECTED;
        memset(pCaps, 0, sizeof(XBOX_INPUT_CAPABILITIES));
        pCaps->Type    = 1;   /* XINPUT_DEVTYPE_GAMEPAD */
        pCaps->SubType = 1;   /* XINPUT_DEVSUBTYPE_GAMEPAD */
        pCaps->Flags   = 0;
        return ERROR_SUCCESS;
    }

    update_controllers();
    SDL_LockJoysticks();
    if (!controller_for_port_locked(dwPort) && !(dwPort == 0 && mkb_enabled())) {
        SDL_UnlockJoysticks();
        return ERROR_DEVICE_NOT_CONNECTED;
    }

    memset(pCaps, 0, sizeof(XBOX_INPUT_CAPABILITIES));
    pCaps->Type    = 1;   /* XINPUT_DEVTYPE_GAMEPAD */
    pCaps->SubType = 1;   /* XINPUT_DEVSUBTYPE_GAMEPAD */
    pCaps->Flags   = 0;
    SDL_UnlockJoysticks();
    return ERROR_SUCCESS;
}

#endif /* _WIN32 */
