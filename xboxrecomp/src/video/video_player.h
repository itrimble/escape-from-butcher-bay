/**
 * Shared FMV player: Media Foundation decode onto a D3D8 texture.
 *
 * For a title whose video is a container Windows can already decode, the
 * decoder does not have to be emulated for the video to be watchable. The
 * recompiled title still decides when: it opens the file as its own logic
 * dictates, and the runtime plays the file it opened.
 */

#ifndef XBOXRECOMP_VIDEO_PLAYER_H
#define XBOXRECOMP_VIDEO_PLAYER_H

#include <stdint.h>

/* Initialize/shutdown Media Foundation (call once at app start/end) */
int  video_init(void);
void video_shutdown(void);

/* Open a video file for playback. Returns 0 on success. */
int  video_open(const char *path);

/* Advance playback by dt seconds, decode next frame if needed.
 * Returns 1 if a new frame is ready, 0 if unchanged, -1 if finished. */
int  video_update(float dt);

/* Render the current video frame as a fullscreen quad.
 * Call between BeginScene/EndScene. */
void video_render(void);

/* Check if the video has finished playing. */
int  video_is_finished(void);

/* Close the current video and release resources. */
void video_close(void);

/* === Boot sequence state machine === */

/* Boot phases */

/* Get current boot phase */

/* Advance boot state machine. Call once per frame.
 * skip=1 if user pressed a button to skip current video.
 * Returns the new phase. */

/* Render current boot phase (video frame or press-start screen). */


/* Play one video file, start to finish, in its own window on its own thread.
 * Returns 0 if the pump started. Blocking work happens on that thread, so the
 * guest carries on running while the video plays. */
int  xbox_VideoPlayFile(const char *host_path);
int  xbox_VideoIsPlaying(void);

/* Write the current decoded frame to a 24-bit BMP -- evidence that real
 * pixels reached the renderer, which a log line cannot give. */
int  video_dump_frame_bmp(const char *path);

/* Show the guest framebuffer in its own window (RECOMP_FB_WINDOW). Whatever
 * the title renders into guest RAM appears there; nothing else scans it out. */
void xbox_FramebufferWindowStart(void);
void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch);
/* Rows per displayed row: 2 for a 2x2 anti-aliased surface, else 1. */
void xbox_FramebufferWindowSetAA(uint32_t sy);
int  xbox_FramebufferDumpBmp(const char *path);
/* Title bar: "<XBE title> | FPS: n | draws: n". The name is the certificate's
 * UTF-16 title (40 chars max); the stats come from each flip. */
void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars);
void xbox_FramebufferWindowFrameStats(uint32_t draws);

#if !defined(_WIN32)
/* Optional direct Metal CAMetalLayer presenter hook (macOS). When registered,
 * xbox_HostWindowMain creates an SDL_WINDOW_METAL window instead of an
 * SDL_Renderer and drives direct triple-buffered GPU presentation. */
typedef struct {
    int  (*attach_layer)(void *ca_metal_layer, int drawable_w, int drawable_h,
                         float backing_scale, int vsync);
    void (*resize)(int drawable_w, int drawable_h, float backing_scale);
    void (*detach)(void);
    int  (*tick)(int force_redraw);
    void (*get_stats)(uint64_t *presented_out, uint64_t *fresh_out);
} XboxMetalPresentHook;
void xbox_HostWindowRegisterMetalHook(const XboxMetalPresentHook *hook);
void xbox_HostWindowWakeMetalPresent(void);

/* Function-key hotkey callback (e.g. F2..F10, F12). Returns 1 if handled. */
typedef int (*XboxHotkeyHook)(int sdl_keycode, int shift_held, int cmd_held);
void xbox_HostWindowRegisterHotkeyHook(XboxHotkeyHook hook);

/* Optional modal overlay event hook (e.g. interactive Level Select menu).
 * Receives `const SDL_Event *` and current window logical size; returns 1 when
 * the event is consumed by the overlay and must not reach the guest. */
typedef int (*XboxOverlayEventHook)(const void *sdl_event, int win_w, int win_h);
void xbox_HostWindowRegisterOverlayEventHook(XboxOverlayEventHook hook);

/* Optional plate drawn after the guest frame is copied and before
 * SDL_RenderPresent. sdl_renderer is SDL_Renderer *. The hook owns its
 * texture. A closed plate returns without drawing. */
typedef void (*XboxPresentOverlayHook)(void *sdl_renderer);
void xbox_HostWindowRegisterPresentOverlayHook(XboxPresentOverlayHook hook);

/* Optional grade of a new 32-bit guest frame, after display gamma and
 * before the texture upload. The desk is drawn later, so it is not graded.
 * Return 1 when dst holds the frame to show. Return 0 to keep src.
 * dst and src must not alias. pitch is the byte stride of both. */
typedef int (*XboxPresentGradeHook)(uint8_t *dst, const uint8_t *src,
                                    int width, int height, int pitch);
void xbox_HostWindowRegisterPresentGradeHook(XboxPresentGradeHook hook);

/* Optional live command hook for RECOMP_HOTKEY_LIVE lines that aren't plain
 * SDL key names (e.g. "warp:Pa2_Courtyard"). Returns 1 if handled. */
typedef int (*XboxLiveCmdHook)(const char *cmd);
void xbox_HostWindowRegisterLiveCmdHook(XboxLiveCmdHook hook);

/* POSIX hosts: the framebuffer window needs the process main thread (AppKit
 * on macOS), so a title that wants it calls this from main() with its boot
 * sequence. With RECOMP_FB_WINDOW set it opens the window, runs guest_main on
 * a pthread and pumps events until guest_main returns (its value is returned)
 * or the window is closed (the process exits). Otherwise, or headless, it
 * just calls guest_main. */
int  xbox_HostWindowMain(int (*guest_main)(void));
#endif

#endif /* BURNOUT3_VIDEO_PLAYER_H */
