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

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EFBB_WARP_MAX_LEVELS   64
#define EFBB_WARP_MAX_CHAPTERS 4
#define EFBB_WARP_NAME_MAX     40
#define EFBB_WARP_TITLE_MAX    48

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

/* Called from CGameContext::Command_ChangeMap (0x000258B0) to track the active level. */
void efbb_warp_note_map_loaded(const char *raw_map_name);

#ifdef __cplusplus
}
#endif

#endif /* EFBB_WARP_HOTKEYS_H */
