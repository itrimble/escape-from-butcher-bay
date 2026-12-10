/* Draw the mod desk to a PNG without booting the game.
 *   tools/mac/dump_mod_manager [mods_dir] [out.png]
 */
#include "mod_catalog.h"
#include "mod_manager.h"
#include "mod_manager_draw.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *mods = (argc > 1) ? argv[1] : "mods";
    const char *out = (argc > 2) ? argv[2] : "/tmp/efbb-mod-manager.png";
    ModManagerView view;
    int i;

    memset(&view, 0, sizeof view);
    if (mod_catalog_load(mods) != 0) {
        fprintf(stderr, "cannot read %s\n", mods);
        return 1;
    }
    view.count = mod_catalog_row_count();
    if (view.count > MOD_MANAGER_MAX)
        view.count = MOD_MANAGER_MAX;
    for (i = 0; i < view.count; i++) {
        if (mod_catalog_row(i, &view.rows[i]) != 0)
            return 1;
        if (strcmp(view.rows[i].folder, "widescreen-16x10") == 0)
            view.selected = i;
    }
    if (mod_manager_write_png(out, 1920, 1080, &view) != 0) {
        fprintf(stderr, "could not write %s\n", out);
        return 1;
    }
    printf("wrote %s (%d mods, selected %d)\n", out, view.count, view.selected);
    return 0;
}
