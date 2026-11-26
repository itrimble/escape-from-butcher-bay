/* Unit tests for POSIX/macOS SDL2 Mouse+Keyboard FPS bindings (mkb_input_sdl.c)
 * and radial stick tuning / active glyph resolution (xinput_device.c). */
#include "mkb_input.h"
#include "xinput_xbox.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_fail;

#define CHECK(c) do { \
    if (!(c)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
        s_fail = 1; \
    } \
} while (0)

int xbox_InputKeyboardPoll(XBOX_INPUT_STATE *state)
{
    (void)state;
    return 0;
}

static void send_key(SDL_Scancode sc, SDL_Keycode sym, int down, Uint16 mod)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    ev.key.keysym.scancode = sc;
    ev.key.keysym.sym = sym;
    ev.key.keysym.mod = mod;
    mkb_sdl_event(NULL, &ev);
}

static void send_mouse_btn(Uint8 btn, int down)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    ev.button.button = btn;
    mkb_sdl_event(NULL, &ev);
}

static void send_mouse_motion(Sint32 xrel, Sint32 yrel)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_MOUSEMOTION;
    ev.motion.xrel = xrel;
    ev.motion.yrel = yrel;
    mkb_sdl_event(NULL, &ev);
}

int main(void)
{
    XBOX_INPUT_STATE st;

    setenv("RECOMP_MKB", "1", 1);
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    CHECK(mkb_enabled() == 1);
    CHECK(mkb_is_captured() == 0);

    /* 1. Keyboard gameplay bindings work without capturing the mouse. */
    send_key(SDL_SCANCODE_W, SDLK_w, 1, 0);
    send_key(SDL_SCANCODE_D, SDLK_d, 1, 0);
    send_key(SDL_SCANCODE_SPACE, SDLK_SPACE, 1, 0);
    send_key(SDL_SCANCODE_E, SDLK_e, 1, 0);
    send_key(SDL_SCANCODE_F, SDLK_f, 1, 0);
    send_key(SDL_SCANCODE_C, SDLK_c, 1, 0);
    send_key(SDL_SCANCODE_TAB, SDLK_TAB, 1, 0);

    memset(&st, 0, sizeof st);
    CHECK(mkb_merge(0, &st) == 1);
    /* Normalized diagonal W+D: ~23170 each */
    CHECK(st.Gamepad.sThumbLX > 22000 && st.Gamepad.sThumbLX < 24000);
    CHECK(st.Gamepad.sThumbLY > 22000 && st.Gamepad.sThumbLY < 24000);
    CHECK(st.Gamepad.bAnalogButtons[XBOX_BUTTON_A] == 255);
    CHECK(st.Gamepad.bAnalogButtons[XBOX_BUTTON_X] == 255);
    CHECK(st.Gamepad.bAnalogButtons[XBOX_BUTTON_WHITE] == 255);
    CHECK((st.Gamepad.wButtons & XBOX_GAMEPAD_LEFT_THUMB) != 0);
    CHECK((st.Gamepad.wButtons & XBOX_GAMEPAD_BACK) != 0);
    CHECK(xbox_InputActiveGlyphStyle() == XBOX_GLYPH_PC);

    /* Release keys */
    send_key(SDL_SCANCODE_W, SDLK_w, 0, 0);
    send_key(SDL_SCANCODE_D, SDLK_d, 0, 0);
    send_key(SDL_SCANCODE_SPACE, SDLK_SPACE, 0, 0);
    send_key(SDL_SCANCODE_E, SDLK_e, 0, 0);
    send_key(SDL_SCANCODE_F, SDLK_f, 0, 0);
    send_key(SDL_SCANCODE_C, SDLK_c, 0, 0);
    send_key(SDL_SCANCODE_TAB, SDLK_TAB, 0, 0);

    /* 2. Mouse motion ignored while uncaptured. */
    send_mouse_motion(10, -6);
    memset(&st, 0, sizeof st);
    CHECK(mkb_merge(0, &st) == 0);
    CHECK(st.Gamepad.sThumbRX == 0 && st.Gamepad.sThumbRY == 0);

    /* 3. F9 captures mouse; relative motion drives Right Stick with deadzone compensation. */
    send_key(SDL_SCANCODE_F9, SDLK_F9, 1, 0);
    CHECK(mkb_is_captured() == 1);
    send_mouse_motion(5, -5); /* right + up (SDL -Y -> Xbox +Y) */
    send_mouse_btn(SDL_BUTTON_LEFT, 1);
    send_mouse_btn(SDL_BUTTON_RIGHT, 1);
    memset(&st, 0, sizeof st);
    CHECK(mkb_merge(0, &st) == 1);
    CHECK(st.Gamepad.sThumbRX > 10000);
    CHECK(st.Gamepad.sThumbRY > 10000);
    CHECK(st.Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] == 255);
    CHECK(st.Gamepad.bAnalogButtons[XBOX_BUTTON_LTRIGGER] == 255);

    /* 4. Invert-Y flips vertical aim cleanly. */
    mkb_set_config(1.0f, 1);
    send_mouse_motion(0, -5);
    memset(&st, 0, sizeof st);
    CHECK(mkb_merge(0, &st) == 1);
    CHECK(st.Gamepad.sThumbRY < -10000);

    /* 5. Focus loss releases capture and clears held mouse/keyboard inputs. */
    {
        SDL_Event fev;
        memset(&fev, 0, sizeof fev);
        fev.type = SDL_WINDOWEVENT;
        fev.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        mkb_sdl_event(NULL, &fev);
    }
    CHECK(mkb_is_captured() == 0);
    memset(&st, 0, sizeof st);
    CHECK(mkb_merge(0, &st) == 0);
    CHECK(st.Gamepad.bAnalogButtons[XBOX_BUTTON_RTRIGGER] == 0);

    /* 6. Port 0 reports connected with MKB enabled even with no physical gamepad. */
    CHECK(xbox_InputIsConnected(0) == TRUE);

    if (!s_fail)
        puts("SDL MKB + tuning: ok");
    return s_fail;
}
