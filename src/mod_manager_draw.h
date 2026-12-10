/* CoreGraphics mod desk. cg_context is a CGContextRef in the same top-left
 * space as the Metal OSD. The PNG writer is for a still, without booting
 * the game.
 */
#ifndef MOD_MANAGER_DRAW_H
#define MOD_MANAGER_DRAW_H

#include "mod_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

void mod_manager_draw(void *cg_context, double w, double h, const ModManagerView *view);
int mod_manager_write_png(const char *path, int w, int h, const ModManagerView *view);
void mod_manager_reveal_folder(const char *path);

#ifdef __cplusplus
}
#endif

#endif
