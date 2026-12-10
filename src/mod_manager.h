/* In-game mod desk. F1 opens it, and so does Share, the PS touchpad click,
 * or the Guide button. The list includes mods that are switched off.
 * Arrows, the stick, the trackpad and the d-pad move the highlight one row
 * per press or swipe. Shift+up/down, or the shoulders, reorder the pending
 * list. Enter or Square writes mod.ini. The plugins already in this boot
 * stay as they are until the next launch.
 */
#ifndef MOD_MANAGER_H
#define MOD_MANAGER_H

#include "mod_catalog.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MOD_MANAGER_MAX 32

typedef struct ModManagerView {
    ModCatalogRow rows[MOD_MANAGER_MAX];
    int count;
    int selected;
    char banner[160];
} ModManagerView;

int efbb_mod_manager_is_open(void);
uint64_t efbb_mod_manager_revision(void);
void efbb_mod_manager_close(void);
void efbb_mod_manager_view(ModManagerView *out);

/* sdl_event is const SDL_Event *. Returns 1 when the desk ate the event. */
int efbb_mod_manager_handle_sdl_event(const void *sdl_event, int win_w, int win_h);

/* sdl_renderer is SDL_Renderer *. Draws the open desk in logical pixels.
 * Does nothing when the desk is closed. */
void efbb_mod_manager_present(void *sdl_renderer);

#ifdef __cplusplus
}
#endif

#endif
