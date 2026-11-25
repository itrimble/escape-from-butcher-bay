#include <SDL.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

int xbox_HostWindowMain(int (*guest_main)(void));

ptrdiff_t xbox_GetMemoryOffset(void) { return 0; }
int xbox_InputAnyOpen(void) { return 0; }
void xbox_InputSdlEvent(const SDL_Event *event) { (void)event; }
void xbox_InputSdlInit(void) {}
void xbox_InputSetMainPump(int enabled) { (void)enabled; }
void xbox_InputMainThreadPoll(void) {}
void xbox_InputNotifyDeviceChange(void) {}
uint64_t xbox_InputLastPadActivityMs(void) { return 0; }
void mkb_sdl_event(void *w, const void *e) { (void)w; (void)e; }
int mkb_is_captured(void) { return 0; }
void mkb_set_captured(void *w, int c) { (void)w; (void)c; }
uint64_t mkb_last_activity_ms(void) { return 0; }

static int guest_returns(void)
{
    return 43;
}

static int guest_requests_close(void)
{
    SDL_Event event = {.type = SDL_QUIT};

    if (SDL_PushEvent(&event) != 1)
        return 44;
    /* A translated guest can stay live indefinitely after the close event. */
    for (;;)
        SDL_Delay(1);
}

static void unexpected_exit_handler(void)
{
    _Exit(45);
}

int main(void)
{
    pid_t child = fork();
    int status;

    if (child < 0)
        return 1;
    if (child == 0) {
        if (atexit(unexpected_exit_handler) != 0)
            _Exit(46);
        exit(xbox_HostWindowMain(guest_requests_close));
    }
    if (waitpid(child, &status, 0) != child ||
            !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fputs("Window close did not terminate with the guest still live\n", stderr);
        return 1;
    }
    if (xbox_HostWindowMain(guest_returns) != 43) {
        fputs("Guest return status was not propagated\n", stderr);
        return 1;
    }
    return 0;
}
