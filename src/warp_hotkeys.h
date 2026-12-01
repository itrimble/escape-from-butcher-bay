/* Native in-engine level switcher & interactive 4K Level Select overlay.
 *
 * Unlike config-file patching or guest-RAM string scanning, this module queues
 * commands for the guest main thread's CGameContextMod::Simulate() hook
 * (sub_00014120 in src/recomp_manual.c), which executes them directly through
 * the engine's own CConsole::ExecuteString() (sub_002F1030 + sub_003C7F60).
 *
 * Works out of the box with zero edits to game_files/ and preserves every
 * controller binding (including R3/Eyeshine).
 *
 * Controls:
 *   F2                Toggle interactive Native-4K Level Select overlay
 *   F3 / F4           Instant previous / next level in campaign order
 *   Shift+F3 / F4     Instant previous / next chapter
 *   --level <name>    Auto-load a level at startup (or EFBB_START_LEVEL=<name>)
 */
#ifndef EFBB_WARP_HOTKEYS_H
#define EFBB_WARP_HOTKEYS_H

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EFBB_WARP_MAX_LEVELS   64
#define EFBB_WARP_MAX_CHAPTERS 4
#define EFBB_WARP_NAME_MAX     40
#define EFBB_WARP_TITLE_MAX    48

/* How long a tracked map request may stay open before it is called a
 * timeout, in guest frames. A level that loads takes well under a second;
 * a minute of guest frames is far past anything a healthy load needs. */
#define EFBB_WARP_SCENE_TIMEOUT_FRAMES 3600u

/* Decode the map argument through a range-checked guest reader. An incomplete
 * string is not a map observation; in particular, never report a truncated
 * name when a guest allocation ends at a page boundary. */
typedef int (*EfbbWarpGuestRead)(void *context, uint32_t address, void *out, size_t size);

/* Strip the optional path prefix ("worlds\\") and the ".xw" extension the guest
 * puts on map names. Returns 0 when nothing is left. */
static inline int efbb_warp_clean_map_name(const char *raw, char *out, size_t cap)
{
    const char *p = raw;
    size_t n;

    if (!out || cap == 0)
        return 0;
    out[0] = '\0';
    if (!raw || !*raw)
        return 0;
    {
        const char *slash = strrchr(p, '\\');
        const char *fslash = strrchr(p, '/');
        if (fslash && (!slash || fslash > slash))
            slash = fslash;
        if (slash && slash[1])
            p = slash + 1;
    }
    n = strlen(p);
    if (n > 3u && strcasecmp(p + n - 3u, ".xw") == 0)
        n -= 3u;
    if (n == 0)
        return 0;
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, p, n);
    out[n] = '\0';
    return 1;
}

/* Lower-case copy. The guest names a map with the case the package file has on
 * disc, and the host asks for it in the catalogue's case, so the two are
 * compared without regard to case. */
static inline void efbb_warp_lower(const char *in, char *out, size_t cap)
{
    size_t n = 0;

    if (!out || cap == 0)
        return;
    out[0] = '\0';
    if (!in)
        return;
    while (in[n] && n + 1u < cap) {
        out[n] = (char)tolower((unsigned char)in[n]);
        n++;
    }
    out[n] = '\0';
}

/* 1 when both names clean to the same non-empty level, ignoring case, a
 * path prefix, and a trailing ".xw". An empty or unreadable name does not
 * match anything, including another empty name. */
static inline int efbb_warp_same_level(const char *engine_level, const char *requested)
{
    char engine_clean[EFBB_WARP_NAME_MAX];
    char requested_clean[EFBB_WARP_NAME_MAX];
    char engine_key[EFBB_WARP_NAME_MAX];
    char requested_key[EFBB_WARP_NAME_MAX];

    if (!efbb_warp_clean_map_name(engine_level, engine_clean, sizeof engine_clean))
        return 0;
    if (!efbb_warp_clean_map_name(requested, requested_clean, sizeof requested_clean))
        return 0;
    efbb_warp_lower(engine_clean, engine_key, sizeof engine_key);
    efbb_warp_lower(requested_clean, requested_key, sizeof requested_key);
    if (!engine_key[0] || !requested_key[0])
        return 0;
    return strcmp(engine_key, requested_key) == 0;
}

/* 1 when a published stamp may be treated as `requested`: the guest reported
 * the level ready, the load count is zero, the name was readable, and the
 * name is that level. The presenter's post-ready frame count is not part of
 * this check. */
static inline int efbb_scene_identity_ok(int ready, int valid, uint32_t load_refcount,
                                         const char *level, const char *requested)
{
    if (!ready || !valid || load_refcount != 0u)
        return 0;
    return efbb_warp_same_level(level, requested);
}

static inline int efbb_warp_read_map_name(EfbbWarpGuestRead read_guest, void *context,
                                          uint32_t address, char *out, size_t cap)
{
    uint8_t header[2], bytes[2];
    size_t width;
    uint16_t flags;

    if (!read_guest || !out || cap < 2 || !read_guest(context, address, header, sizeof header))
        return 0;
    flags = (uint16_t)(header[0] | ((uint16_t)header[1] << 8));
    if ((flags & 0xA000u) == 0u)
        width = 1;
    else if ((flags & 0x8000u) != 0u && (flags & 0x2000u) == 0u)
        width = 2;
    else
        return 0;

    for (size_t i = 0; i < cap; i++) {
        uint64_t at = (uint64_t)address + 2u + (uint64_t)i * width;
        uint16_t ch;
        if (at + width > (uint64_t)UINT32_MAX + 1u ||
            !read_guest(context, (uint32_t)at, bytes, width))
            return 0;
        ch = bytes[0];
        if (width == 2)
            ch |= (uint16_t)bytes[1] << 8;
        if (!ch) {
            out[i] = '\0';
            return i != 0;
        }
        if (i + 1u >= cap)
            return 0;
        out[i] = (width == 1 || ch < 128u) ? (char)ch : '?';
    }
    return 0;
}

typedef struct {
    char id[EFBB_WARP_NAME_MAX];        /* XDF package base name, e.g. "Pa2_Courtyard" */
    char title[EFBB_WARP_TITLE_MAX];    /* Human-readable title, e.g. "Recreation Courtyard" */
    int  chapter;                       /* 0..3 (Single Max, Guard Quarters, Tower 17 & Mines, Facility) */
    int  is_cutscene;                   /* 1 for cutscene/transition-only maps (Pa2_Intro, Pa3_Intro) */
} EfbbLevelInfo;

typedef struct {
    int           open;                                    /* 1 when F2 overlay is visible */
    int           chapter;                                 /* Selected chapter tab (0..chapter_count-1) */
    int           selected_in_chapter;                     /* Highlighted row index within chapter */
    int           current_index;                           /* Global index of currently loaded level (-1 if none) */
    int           chapter_count;                           /* Always 4 */
    const char   *chapter_names[EFBB_WARP_MAX_CHAPTERS];
    int           chapter_counts[EFBB_WARP_MAX_CHAPTERS];
    int           chapter_rows[EFBB_WARP_MAX_CHAPTERS][32]; /* Global indices per chapter */
    int           level_count;
    EfbbLevelInfo levels[EFBB_WARP_MAX_LEVELS];
    char          current_raw[EFBB_WARP_NAME_MAX];         /* Raw map name last seen by Command_ChangeMap */
    uint64_t      revision;                                /* Monotonic counter bumped on any UI state change */
} EfbbWarpUiSnapshot;

/* Initialize level catalog from game_files/Content/XDF (idempotent). */
void efbb_warp_init(void);

/* 1 when level switching is available (always true unless EFBB_WARP_DISABLE=1). */
int  efbb_warp_enabled(void);

/* Queue an auto-warp to `name` once the engine finishes boot (CLI --level / EFBB_START_LEVEL). */
void efbb_warp_set_start_level(const char *name);

/* Step directly to previous (-1) or next (+1) level in campaign order. */
void efbb_warp_step(int direction);

/* Step directly to previous (-1) or next (+1) chapter's first level. */
void efbb_warp_step_chapter(int direction);

/* Warp directly to a level by package name (case-insensitive) or 1-based index string.
 * Returns 1 if matched and queued, 0 otherwise. */
int  efbb_warp_to_name(const char *name);

/* Toggle or close the interactive F2 Level Select overlay. */
void efbb_warp_toggle_menu(void);
void efbb_warp_close_menu(void);
int  efbb_warp_menu_is_open(void);

/* Copy a consistent snapshot of the Level Select state for the Metal OSD renderer. */
void efbb_warp_get_ui_snapshot(EfbbWarpUiSnapshot *out);
uint64_t efbb_warp_ui_revision(void);

/* Format a short label for the current level (used by the F10 OSD). */
void efbb_warp_current_label(char *buf, size_t cap);

/* Handle SDL events while the F2 Level Select overlay is open.
 * `sdl_event` is `const SDL_Event *`; `win_w`/`win_h` are window logical dimensions.
 * Returns 1 if the event was consumed by the overlay. */
int  efbb_warp_handle_sdl_event(const void *sdl_event, int win_w, int win_h);

/* ── Guest-thread hooks called from src/recomp_manual.c ── */

/* Called from CGameContextMod::Simulate (0x00014120, from_simulate=1) and
 * XInputGetState (0x004E7C98, from_simulate=0, so warps also land while paused).
 * Only Simulate ticks advance the --level startup timer; XInputGetState drains
 * user-queued warps once Simulate has ticked at least once.
 * Pops a queued console command (if any) into `cmd_out` and returns 1. */
int  efbb_warp_guest_pop_command(char *cmd_out, size_t cap, int from_simulate);

/* Re-queue a popped command when ConExecute returned 0 (console not ready yet). */
void efbb_warp_guest_requeue_command(const char *cmd);

/* Called from CGameContext::Command_ChangeMap (0x000258B0) when the guest asks
 * for a map change. This is a REQUEST, not a load: the guest has not loaded
 * anything yet. It opens a tracked request so the level that comes up can be
 * matched against it. */
void efbb_warp_note_map_requested(const char *raw_map_name);

/* Called once per guest frame. Reads the engine's own level identity and its
 * level-load counter, and closes a tracked request when the guest reports the
 * requested level loaded.
 *
 * Log lines:
 *   [WARP] map request   -> <name> (req <n>) frame <f>  request opened
 *   [WARP] scene ready   -> <name> (req <n>) frame <f>   the guest loaded it
 *   [WARP] scene mismatch -> engine=<e> requested=<r> (req <n>)
 *   [WARP] scene timeout   -> <name> (req <n>)
 *   [WARP] scene superseded -> <name> (req <n>)         a newer request won
 */
void efbb_warp_check_scene_ready(void);

/* The request the presenter should stamp onto the next frame.
 * While a request is in flight, `request_id` is that request and `ready_valid`
 * is 0. After one has completed and nothing newer is open, `request_id` is the
 * completed request, `ready_name` is its level, and `ready_valid` is 1.
 * Otherwise every output is zero. Any pointer may be NULL. */
void efbb_warp_scene_observables(char *ready_name, size_t cap,
                                 uint32_t *request_id, uint64_t *ready_frame,
                                 int *ready_valid);

#ifdef __cplusplus
}
#endif

#endif /* EFBB_WARP_HOTKEYS_H */
