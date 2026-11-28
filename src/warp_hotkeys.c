/* Native in-engine level switcher & interactive 4K Level Select overlay.
 * See warp_hotkeys.h for overview.
 *
 * Level transitions are dispatched cleanly through the engine's own console
 * command executor (`ConExecute` at 0x003C7F60) from CGameContextMod::Simulate
 * (0x00014120), using Starbreeze's native `campaignmap "<level>"` command
 * (the same command wired into CubeWnd.xcr's developer ZoneMenu). */
#include "warp_hotkeys.h"

#include <SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef HAVE_NV2A_METAL
#include "metal_present.h"
#endif

typedef struct {
    const char *id;
    const char *title;
    int         chapter;
    int         is_cutscene;
} CuratedLevel;

static const char *const kChapterNames[EFBB_WARP_MAX_CHAPTERS] = {
    "Single Max",
    "Guard Quarters",
    "Tower 17 & Mines",
    "Facility & Finale",
};

/* Official Starbreeze campaign order (from CubeWnd.xcr PA1/I1/PA2/PA3_ZONES),
 * plus the 2 transition/intro packages (Pa2_Intro, Pa3_Intro) shipped in XDF/. */
static const CuratedLevel kCuratedLevels[] = {
    /* Act 0: Prison Area 1 — Butcher Bay Single Max */
    { "Pa1_Intro",         "Intro: Arrival Flight",       0, 0 },
    { "Pa1_TheDream",      "The Dream (Tutorial)",        0, 0 },
    { "Pa1_Arrival",       "Landing Bay / Arrival",       0, 0 },
    { "Pa1_PrisonArea",    "Prison Yard",                 0, 0 },
    { "Pa1_Aquila",        "Aquila Territory",            0, 0 },
    { "Pa1_Infirmary",     "Infirmary",                   0, 0 },
    { "Pa1_MainFrame",     "Mainframe",                   0, 0 },
    { "Pa1_Riot",          "Prison Riot",                 0, 0 },
    { "Pa1_Pit",           "The Pit",                     0, 0 },
    { "Pa1_PopeJoe",       "Pope Joe's Den",              0, 0 },
    { "Pa1_Nightvision",   "Dark Tunnels (Eyeshine)",     0, 0 },

    /* Act 1: Guard Quarters (I1) */
    { "I1_Showers",        "Showers",                     1, 0 },
    { "I1_Pigsville",      "Guard Quarters (Pigsville)",  1, 0 },
    { "I1_Abbott",         "Abbott's Apartment",          1, 0 },

    /* Act 2: Prison Area 2 — Double Max, Tower 17 & Mines */
    { "Pa2_t17",           "Tower 17",                    2, 0 },
    { "Pa2_t17_base",      "Tower 17 Base",               2, 0 },
    { "Pa2_Courtyard",     "Recreation Courtyard",        2, 0 },
    { "Pa2_Diner",         "Feed Ward (Diner)",           2, 0 },
    { "Pa2_WorkPass",      "Work Pass",                   2, 0 },
    { "Pa2_M_Rift",        "Mine Rift",                   2, 0 },
    { "Pa2_M_Entrance",    "Mine Entrance",               2, 0 },
    { "Pa2_M_Upper",       "Upper Mines",                 2, 0 },
    { "Pa2_Transport",     "Cargo Transport",             2, 0 },
    { "Pa2_M_Lower",       "Lower Mines",                 2, 0 },
    { "Pa2_t19",           "Tower 19",                    2, 0 },
    { "Pa2_Rail",          "Mining Rail",                 2, 0 },
    { "Pa2_Cellcrash",     "Cell Crash",                  2, 0 },
    { "Pa2_Lair",          "The Lair (Dwellers)",         2, 0 },
    { "Pa2_M_Exit",        "Mine Exit",                   2, 0 },
    { "Pa2_PrisonExit",    "Prison Exit",                 2, 0 },
    { "Pa2_FuelTransport", "Fuel Transport",              2, 0 },
    { "Pa2_Hangar",        "Hangar",                      2, 0 },
    { "Pa2_Intro",         "Act 2 Intro (Cutscene)",      2, 1 },

    /* Act 3: Prison Area 3 — Upper Facility & Finale */
    { "Pa3_RecArea",       "Facility Rec Area",           3, 0 },
    { "Pa3_CryoPyramids",  "Cryo Pyramids",               3, 0 },
    { "Pa3_PowerShutDown", "Power Central",               3, 0 },
    { "Pa3_CorpOffice",    "Corporate Office",            3, 0 },
    { "Pa3_FinalBattle",   "Final Battle (Hoxie)",        3, 0 },
    { "Pa3_Intro",         "Act 3 Intro (Cutscene)",      3, 1 },
};

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

static int           s_initialized;
static EfbbLevelInfo s_levels[EFBB_WARP_MAX_LEVELS];
static int           s_level_count;
static int           s_chapter_counts[EFBB_WARP_MAX_CHAPTERS];
static int           s_chapter_rows[EFBB_WARP_MAX_CHAPTERS][32];

static int           s_menu_open;
static int           s_sel_chapter;
static int           s_sel_row;
static int           s_current_index = -1;
static char          s_current_raw[EFBB_WARP_NAME_MAX];
static uint64_t      s_ui_rev = 1;

/* Pending console command for the guest main thread (1-slot latest-wins queue). */
static int           s_cmd_pending;
static char          s_cmd_buf[256];
static int           s_pending_index = -1;

/* Optional startup level (--level <name> or EFBB_START_LEVEL=<name>). */
static char          s_start_level[EFBB_WARP_NAME_MAX];
static int           s_start_dispatched;
static uint64_t      s_sim_ticks;

static void notify_osd_changed(void)
{
#ifdef HAVE_NV2A_METAL
    metal_present_notify_osd_dirty();
#endif
}

static void show_toast(const char *msg)
{
#ifdef HAVE_NV2A_METAL
    metal_present_show_toast(msg);
#else
    (void)msg;
#endif
}

static int str_eq_ci(const char *a, const char *b)
{
    return strcasecmp(a, b) == 0;
}

static int find_level_locked(const char *name)
{
    int i;
    if (!name || !*name)
        return -1;
    for (i = 0; i < s_level_count; i++) {
        if (str_eq_ci(s_levels[i].id, name))
            return i;
    }
    return -1;
}

static void add_level_locked(const char *id, const char *title, int chapter, int is_cutscene)
{
    int idx;
    if (s_level_count >= EFBB_WARP_MAX_LEVELS)
        return;
    if (chapter < 0 || chapter >= EFBB_WARP_MAX_CHAPTERS)
        chapter = EFBB_WARP_MAX_CHAPTERS - 1;
    if (s_chapter_counts[chapter] >= 32)
        return;

    idx = s_level_count++;
    snprintf(s_levels[idx].id, sizeof s_levels[idx].id, "%s", id);
    snprintf(s_levels[idx].title, sizeof s_levels[idx].title, "%s", title);
    s_levels[idx].chapter = chapter;
    s_levels[idx].is_cutscene = is_cutscene;
    s_chapter_rows[chapter][s_chapter_counts[chapter]++] = idx;
}

static int cmp_str_ci(const void *a, const void *b)
{
    return strcasecmp((const char *)a, (const char *)b);
}

static void load_catalog_locked(void)
{
    char disk[EFBB_WARP_MAX_LEVELS][EFBB_WARP_NAME_MAX];
    int disk_used[EFBB_WARP_MAX_LEVELS];
    int disk_count = 0;
    DIR *d;
    struct dirent *e;
    size_t i;
    int j;

    if (s_initialized)
        return;
    s_initialized = 1;
    s_level_count = 0;
    memset(s_chapter_counts, 0, sizeof s_chapter_counts);
    memset(disk_used, 0, sizeof disk_used);

    d = opendir("game_files/Content/XDF");
    if (d) {
        static const char suffix[] = "_Server.XDF";
        const size_t slen = sizeof suffix - 1u;
        while ((e = readdir(d)) != NULL && disk_count < EFBB_WARP_MAX_LEVELS) {
            size_t n = strlen(e->d_name);
            if (n <= slen || strcasecmp(e->d_name + n - slen, suffix) != 0)
                continue;
            n -= slen;
            if (n >= EFBB_WARP_NAME_MAX)
                continue;
            memcpy(disk[disk_count], e->d_name, n);
            disk[disk_count][n] = '\0';
            disk_count++;
        }
        closedir(d);
        qsort(disk, (size_t)disk_count, EFBB_WARP_NAME_MAX, cmp_str_ci);
    }

    /* Populate curated campaign-ordered entries that exist on disc (or all if
     * XDF dir was not scanned yet). */
    for (i = 0; i < sizeof kCuratedLevels / sizeof kCuratedLevels[0]; i++) {
        const CuratedLevel *cl = &kCuratedLevels[i];
        int match = -1;
        for (j = 0; j < disk_count; j++) {
            if (str_eq_ci(disk[j], cl->id)) {
                match = j;
                break;
            }
        }
        if (disk_count == 0 || match >= 0) {
            const char *exact_id = (match >= 0) ? disk[match] : cl->id;
            add_level_locked(exact_id, cl->title, cl->chapter, cl->is_cutscene);
            if (match >= 0)
                disk_used[match] = 1;
        }
    }

    /* Append any extra/custom *_Server.XDF packages found on disc. */
    for (j = 0; j < disk_count; j++) {
        if (!disk_used[j])
            add_level_locked(disk[j], disk[j], EFBB_WARP_MAX_CHAPTERS - 1, 0);
    }

    if (!s_start_level[0]) {
        const char *env_start = getenv("EFBB_START_LEVEL");
        if (env_start && *env_start)
            snprintf(s_start_level, sizeof s_start_level, "%s", env_start);
    }

    fprintf(stderr, "  [WARP] native level switcher ready: %d levels across %d chapters "
                    "(F2 Level Select, F3/F4 Prev/Next)\n",
            s_level_count, EFBB_WARP_MAX_CHAPTERS);
}

void efbb_warp_init(void)
{
    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    pthread_mutex_unlock(&s_lock);
}

int efbb_warp_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *dis = getenv("EFBB_WARP_DISABLE");
        enabled = !(dis && *dis && *dis != '0');
    }
    return enabled;
}

void efbb_warp_set_start_level(const char *name)
{
    if (!name || !*name)
        return;
    pthread_mutex_lock(&s_lock);
    snprintf(s_start_level, sizeof s_start_level, "%s", name);
    s_start_dispatched = 0;
    pthread_mutex_unlock(&s_lock);
}

static void sync_selection_to_index_locked(int global_idx)
{
    int c, r;
    if (global_idx < 0 || global_idx >= s_level_count)
        return;
    for (c = 0; c < EFBB_WARP_MAX_CHAPTERS; c++) {
        for (r = 0; r < s_chapter_counts[c]; r++) {
            if (s_chapter_rows[c][r] == global_idx) {
                s_sel_chapter = c;
                s_sel_row = r;
                return;
            }
        }
    }
}

static void queue_level_locked(int idx, char *toast_out, size_t toast_cap)
{
    const EfbbLevelInfo *lv;
    const char *mode;

    if (idx < 0 || idx >= s_level_count)
        return;
    lv = &s_levels[idx];

    /* Use the engine's native `campaignmap` command via `deferredscript` so
     * it executes at CGameContext::ProcessMessages() cleanly from ANY state
     * (Main Menu, Pause Menu, or mid-gameplay). Clearing menus and unpausing
     * first ensures the pause overlay never stays stuck over the new level. */
    mode = getenv("EFBB_WARP_CMD");
    if (mode && strcmp(mode, "changemap") == 0) {
        snprintf(s_cmd_buf, sizeof s_cmd_buf,
                 "deferredscript \"cg_clearmenus; pause 0; changemap \\\"%s\\\", 0\"",
                 lv->id);
    } else if (mode && strcmp(mode, "map") == 0) {
        snprintf(s_cmd_buf, sizeof s_cmd_buf,
                 "deferredscript \"cg_clearmenus; pause 0; map \\\"%s\\\"\"",
                 lv->id);
    } else {
        snprintf(s_cmd_buf, sizeof s_cmd_buf,
                 "deferredscript \"cg_clearmenus; pause 0; campaignmap \\\"%s\\\"\"",
                 lv->id);
    }

    s_cmd_pending = 1;
    s_pending_index = idx;
    sync_selection_to_index_locked(idx);
    s_ui_rev++;

    snprintf(toast_out, toast_cap, "Level %d/%d: %s  (%s)",
             idx + 1, s_level_count, lv->title, lv->id);
    fprintf(stderr, "  [WARP] queued -> %s (%s) [%s]\n",
            lv->id, lv->title, s_cmd_buf);
    fflush(stderr);
}

void efbb_warp_step(int direction)
{
    char toast[128] = "";
    int base, next;

    if (!efbb_warp_enabled() || direction == 0)
        return;

    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    if (s_level_count <= 0) {
        pthread_mutex_unlock(&s_lock);
        return;
    }

    base = (s_pending_index >= 0) ? s_pending_index : s_current_index;
    if (base < 0)
        next = (direction > 0) ? 0 : (s_level_count - 1);
    else
        next = (base + direction + s_level_count) % s_level_count;

    s_menu_open = 0;
    queue_level_locked(next, toast, sizeof toast);
    pthread_mutex_unlock(&s_lock);

    if (toast[0])
        show_toast(toast);
    notify_osd_changed();
}

void efbb_warp_step_chapter(int direction)
{
    char toast[128] = "";
    int cur_ch = 0, next_ch, tries;

    if (!efbb_warp_enabled() || direction == 0)
        return;

    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    if (s_level_count <= 0) {
        pthread_mutex_unlock(&s_lock);
        return;
    }

    {
        int base = (s_pending_index >= 0) ? s_pending_index : s_current_index;
        if (base >= 0 && base < s_level_count)
            cur_ch = s_levels[base].chapter;
        else
            cur_ch = (direction > 0) ? (EFBB_WARP_MAX_CHAPTERS - 1) : 0;
    }

    next_ch = cur_ch;
    for (tries = 0; tries < EFBB_WARP_MAX_CHAPTERS; tries++) {
        next_ch = (next_ch + direction + EFBB_WARP_MAX_CHAPTERS) % EFBB_WARP_MAX_CHAPTERS;
        if (s_chapter_counts[next_ch] > 0)
            break;
    }
    if (s_chapter_counts[next_ch] > 0) {
        s_menu_open = 0;
        queue_level_locked(s_chapter_rows[next_ch][0], toast, sizeof toast);
    }
    pthread_mutex_unlock(&s_lock);

    if (toast[0])
        show_toast(toast);
    notify_osd_changed();
}

int efbb_warp_to_name(const char *name)
{
    char toast[128] = "";
    int idx = -1;

    if (!efbb_warp_enabled() || !name || !*name)
        return 0;

    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    idx = find_level_locked(name);
    if (idx < 0 && isdigit((unsigned char)name[0])) {
        int num = atoi(name);
        if (num >= 1 && num <= s_level_count)
            idx = num - 1;
    }
    if (idx >= 0) {
        s_menu_open = 0;
        queue_level_locked(idx, toast, sizeof toast);
    } else {
        fprintf(stderr, "  [WARP] unknown level \"%s\"\n", name);
    }
    pthread_mutex_unlock(&s_lock);

    if (toast[0])
        show_toast(toast);
    if (idx >= 0)
        notify_osd_changed();
    return idx >= 0;
}

void efbb_warp_toggle_menu(void)
{
    int now_open;
    if (!efbb_warp_enabled())
        return;

    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    s_menu_open = !s_menu_open;
    now_open = s_menu_open;
    if (now_open) {
        if (s_current_index >= 0)
            sync_selection_to_index_locked(s_current_index);
        if (s_chapter_counts[s_sel_chapter] == 0) {
            int c;
            for (c = 0; c < EFBB_WARP_MAX_CHAPTERS; c++) {
                if (s_chapter_counts[c] > 0) {
                    s_sel_chapter = c;
                    s_sel_row = 0;
                    break;
                }
            }
        }
        if (s_sel_row >= s_chapter_counts[s_sel_chapter])
            s_sel_row = 0;
    }
    s_ui_rev++;
    pthread_mutex_unlock(&s_lock);

    fprintf(stderr, "  [WARP] Level Select menu: %s\n", now_open ? "OPEN" : "CLOSED");
    notify_osd_changed();
}

void efbb_warp_close_menu(void)
{
    int changed = 0;
    pthread_mutex_lock(&s_lock);
    if (s_menu_open) {
        s_menu_open = 0;
        s_ui_rev++;
        changed = 1;
    }
    pthread_mutex_unlock(&s_lock);
    if (changed)
        notify_osd_changed();
}

int efbb_warp_menu_is_open(void)
{
    int open;
    pthread_mutex_lock(&s_lock);
    open = s_menu_open;
    pthread_mutex_unlock(&s_lock);
    return open;
}

uint64_t efbb_warp_ui_revision(void)
{
    uint64_t rev;
    pthread_mutex_lock(&s_lock);
    rev = s_ui_rev;
    pthread_mutex_unlock(&s_lock);
    return rev;
}

void efbb_warp_get_ui_snapshot(EfbbWarpUiSnapshot *out)
{
    int i;
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    out->open = s_menu_open;
    out->chapter = s_sel_chapter;
    out->selected_in_chapter = s_sel_row;
    out->current_index = s_current_index;
    out->chapter_count = EFBB_WARP_MAX_CHAPTERS;
    for (i = 0; i < EFBB_WARP_MAX_CHAPTERS; i++) {
        out->chapter_names[i] = kChapterNames[i];
        out->chapter_counts[i] = s_chapter_counts[i];
        memcpy(out->chapter_rows[i], s_chapter_rows[i], sizeof out->chapter_rows[i]);
    }
    out->level_count = s_level_count;
    memcpy(out->levels, s_levels, sizeof out->levels);
    memcpy(out->current_raw, s_current_raw, sizeof out->current_raw);
    out->revision = s_ui_rev;
    pthread_mutex_unlock(&s_lock);
}

void efbb_warp_current_label(char *buf, size_t cap)
{
    if (!buf || cap == 0)
        return;
    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    if (s_current_index >= 0 && s_current_index < s_level_count) {
        snprintf(buf, cap, "%s (%s) [%d/%d]",
                 s_levels[s_current_index].title,
                 s_levels[s_current_index].id,
                 s_current_index + 1, s_level_count);
    } else if (s_current_raw[0]) {
        snprintf(buf, cap, "%s", s_current_raw);
    } else {
        snprintf(buf, cap, "Main Menu");
    }
    pthread_mutex_unlock(&s_lock);
}

static void move_row_locked(int delta)
{
    int count = s_chapter_counts[s_sel_chapter];
    if (count <= 0)
        return;
    s_sel_row = (s_sel_row + delta + count) % count;
    s_ui_rev++;
}

static void switch_chapter_locked(int next_ch)
{
    if (next_ch < 0)
        next_ch = EFBB_WARP_MAX_CHAPTERS - 1;
    if (next_ch >= EFBB_WARP_MAX_CHAPTERS)
        next_ch = 0;
    if (s_chapter_counts[next_ch] <= 0)
        return;
    if (next_ch != s_sel_chapter) {
        s_sel_chapter = next_ch;
        s_sel_row = 0;
        s_ui_rev++;
    }
}

static void activate_selection_locked(char *toast_out, size_t toast_cap)
{
    int count = s_chapter_counts[s_sel_chapter];
    int global_idx;
    if (count <= 0 || s_sel_row < 0 || s_sel_row >= count)
        return;
    global_idx = s_chapter_rows[s_sel_chapter][s_sel_row];
    s_menu_open = 0;
    queue_level_locked(global_idx, toast_out, toast_cap);
}

/* Hit-test the centered Level Select panel in normalized [0..1] window coords.
 * Matches the exact geometry rendered in nv2a_glyphs.mm (scaled by H/1080). */
static void handle_mouse_locked(float mx, float my, int win_w, int win_h, int clicked,
                                char *toast_out, size_t toast_cap, int *dirty)
{
    if (win_w <= 0 || win_h <= 0)
        return;

    /* Match the exact layout metrics in nv2a_glyphs.mm (logical 1080p reference). */
    double W = (double)win_w;
    double H = (double)win_h;
    double sc = H / 1080.0;
    double pw = 840.0 * sc;
    if (pw > W * 0.92)
        pw = W * 0.92;
    double ph = 696.0 * sc;
    if (ph > H * 0.92)
        ph = H * 0.92;
    double px = (W - pw) * 0.5;
    double py = (H - ph) * 0.5;

    if (mx < px || mx > px + pw || my < py || my > py + ph) {
        if (clicked) {
            s_menu_open = 0;
            s_ui_rev++;
            *dirty = 1;
        }
        return;
    }

    /* Chapter tabs strip: y = py + 52*sc .. py + 88*sc */
    double tabs_y0 = py + 52.0 * sc;
    double tabs_y1 = py + 88.0 * sc;
    double tabs_x0 = px + 18.0 * sc;
    double tabs_w  = pw - 36.0 * sc;
    if (my >= tabs_y0 && my <= tabs_y1 && mx >= tabs_x0 && mx <= tabs_x0 + tabs_w) {
        int tab = (int)((mx - tabs_x0) / (tabs_w / (double)EFBB_WARP_MAX_CHAPTERS));
        if (tab >= 0 && tab < EFBB_WARP_MAX_CHAPTERS && clicked) {
            switch_chapter_locked(tab);
            *dirty = 1;
        }
        return;
    }

    /* Level rows: y = py + 102*sc, row height = 28.0*sc */
    double list_y0 = py + 102.0 * sc;
    double row_h   = 28.0 * sc;
    int count = s_chapter_counts[s_sel_chapter];
    if (my >= list_y0 && count > 0) {
        int row = (int)((my - list_y0) / row_h);
        if (row >= 0 && row < count) {
            if (row != s_sel_row) {
                s_sel_row = row;
                s_ui_rev++;
                *dirty = 1;
            }
            if (clicked) {
                activate_selection_locked(toast_out, toast_cap);
                *dirty = 1;
            }
        }
    }
}

int efbb_warp_handle_sdl_event(const void *sdl_event, int win_w, int win_h)
{
    const SDL_Event *ev = (const SDL_Event *)sdl_event;
    char toast[128] = "";
    int dirty = 0;
    int consumed = 0;

    if (!ev)
        return 0;

    pthread_mutex_lock(&s_lock);
    if (!s_menu_open) {
        pthread_mutex_unlock(&s_lock);
        return 0;
    }

    switch (ev->type) {
    case SDL_KEYDOWN: {
        SDL_Keycode sym = ev->key.keysym.sym;
        Uint16 mod = ev->key.keysym.mod;
        /* Let system/window/graphics shortcuts still pass through cleanly. */
        if ((mod & KMOD_GUI) || sym == SDLK_F11 ||
            (sym >= SDLK_F5 && sym <= SDLK_F8) ||
            sym == SDLK_F10 || sym == SDLK_F12) {
            break;
        }
        consumed = 1;
        switch (sym) {
        case SDLK_F2:
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE:
            if (!ev->key.repeat) {
                s_menu_open = 0;
                s_ui_rev++;
                dirty = 1;
            }
            break;
        case SDLK_UP:
        case SDLK_w:
        case SDLK_F3:
            if (sym == SDLK_F3 && (mod & KMOD_SHIFT))
                switch_chapter_locked(s_sel_chapter - 1);
            else
                move_row_locked(-1);
            dirty = 1;
            break;
        case SDLK_DOWN:
        case SDLK_s:
        case SDLK_F4:
            if (sym == SDLK_F4 && (mod & KMOD_SHIFT))
                switch_chapter_locked(s_sel_chapter + 1);
            else
                move_row_locked(1);
            dirty = 1;
            break;
        case SDLK_PAGEUP:
            move_row_locked(-5);
            dirty = 1;
            break;
        case SDLK_PAGEDOWN:
            move_row_locked(5);
            dirty = 1;
            break;
        case SDLK_LEFT:
        case SDLK_a:
            switch_chapter_locked(s_sel_chapter - 1);
            dirty = 1;
            break;
        case SDLK_RIGHT:
        case SDLK_d:
            switch_chapter_locked(s_sel_chapter + 1);
            dirty = 1;
            break;
        case SDLK_TAB:
            switch_chapter_locked(s_sel_chapter + ((mod & KMOD_SHIFT) ? -1 : 1));
            dirty = 1;
            break;
        case SDLK_1: switch_chapter_locked(0); dirty = 1; break;
        case SDLK_2: switch_chapter_locked(1); dirty = 1; break;
        case SDLK_3: switch_chapter_locked(2); dirty = 1; break;
        case SDLK_4: switch_chapter_locked(3); dirty = 1; break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            if (!ev->key.repeat) {
                activate_selection_locked(toast, sizeof toast);
                dirty = 1;
            }
            break;
        default:
            break;
        }
        break;
    }
    case SDL_KEYUP:
        consumed = 1;
        break;
    case SDL_MOUSEMOTION:
        consumed = 1;
        handle_mouse_locked((float)ev->motion.x, (float)ev->motion.y,
                            win_w, win_h, 0, toast, sizeof toast, &dirty);
        break;
    case SDL_MOUSEBUTTONDOWN:
        consumed = 1;
        if (ev->button.button == SDL_BUTTON_LEFT) {
            handle_mouse_locked((float)ev->button.x, (float)ev->button.y,
                                win_w, win_h, 1, toast, sizeof toast, &dirty);
        } else if (ev->button.button == SDL_BUTTON_RIGHT) {
            s_menu_open = 0;
            s_ui_rev++;
            dirty = 1;
        }
        break;
    case SDL_MOUSEBUTTONUP:
        consumed = 1;
        break;
    case SDL_MOUSEWHEEL:
        consumed = 1;
        if (ev->wheel.y > 0) {
            move_row_locked(-1);
            dirty = 1;
        } else if (ev->wheel.y < 0) {
            move_row_locked(1);
            dirty = 1;
        }
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        consumed = 1;
        switch (ev->cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            move_row_locked(-1);
            dirty = 1;
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            move_row_locked(1);
            dirty = 1;
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
            switch_chapter_locked(s_sel_chapter - 1);
            dirty = 1;
            break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
            switch_chapter_locked(s_sel_chapter + 1);
            dirty = 1;
            break;
        case SDL_CONTROLLER_BUTTON_A:
            activate_selection_locked(toast, sizeof toast);
            dirty = 1;
            break;
        case SDL_CONTROLLER_BUTTON_B:
        case SDL_CONTROLLER_BUTTON_START:
        case SDL_CONTROLLER_BUTTON_BACK:
            s_menu_open = 0;
            s_ui_rev++;
            dirty = 1;
            break;
        default:
            break;
        }
        break;
    case SDL_CONTROLLERBUTTONUP:
    case SDL_CONTROLLERAXISMOTION:
        consumed = 1;
        break;
    default:
        break;
    }

    pthread_mutex_unlock(&s_lock);

    if (toast[0])
        show_toast(toast);
    if (dirty)
        notify_osd_changed();
    return consumed;
}

int efbb_warp_guest_pop_command(char *cmd_out, size_t cap, int from_simulate)
{
    int got = 0;
    char start_toast[128] = "";

    pthread_mutex_lock(&s_lock);
    if (from_simulate) {
        s_sim_ticks++;

        /* Auto-load --level / EFBB_START_LEVEL once CGameContextMod::Simulate
         * has ticked ~1.5s so the console and subsystems are fully live. */
        if (s_start_level[0] && !s_start_dispatched && s_sim_ticks >= 90u) {
            int idx;
            load_catalog_locked();
            s_start_dispatched = 1;
            idx = find_level_locked(s_start_level);
            if (idx >= 0) {
                queue_level_locked(idx, start_toast, sizeof start_toast);
            } else {
                fprintf(stderr, "  [WARP] EFBB_START_LEVEL unknown: \"%s\"\n", s_start_level);
            }
        }
    } else if (s_sim_ticks == 0u) {
        /* Never run ConExecute from early-boot XInputGetState before Simulate
         * has started ticking at least once. */
        pthread_mutex_unlock(&s_lock);
        return 0;
    }

    if (s_cmd_pending && cmd_out && cap > 1u) {
        snprintf(cmd_out, cap, "%s", s_cmd_buf);
        s_cmd_pending = 0;
        got = 1;
    }
    pthread_mutex_unlock(&s_lock);

    if (start_toast[0])
        show_toast(start_toast);
    return got;
}

void efbb_warp_guest_requeue_command(const char *cmd)
{
    if (!cmd || !*cmd)
        return;
    pthread_mutex_lock(&s_lock);
    if (!s_cmd_pending) {
        snprintf(s_cmd_buf, sizeof s_cmd_buf, "%s", cmd);
        s_cmd_pending = 1;
    }
    pthread_mutex_unlock(&s_lock);
}

void efbb_warp_note_map_loaded(const char *raw_map_name)
{
    char clean[EFBB_WARP_NAME_MAX];
    const char *p;
    size_t n;
    int idx;

    if (!raw_map_name || !*raw_map_name)
        return;

    /* Strip optional path prefix ("worlds\\") and ".xw" extension. */
    p = raw_map_name;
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
        return;
    if (n >= sizeof clean)
        n = sizeof clean - 1u;
    memcpy(clean, p, n);
    clean[n] = '\0';

    pthread_mutex_lock(&s_lock);
    load_catalog_locked();
    snprintf(s_current_raw, sizeof s_current_raw, "%s", clean);
    idx = find_level_locked(clean);
    if (idx >= 0) {
        s_current_index = idx;
        s_pending_index = -1;
        if (!s_menu_open)
            sync_selection_to_index_locked(idx);
    }
    s_ui_rev++;
    pthread_mutex_unlock(&s_lock);

    fprintf(stderr, "  [WARP] active map -> %s (index %d/%d)\n",
            clean, idx + 1, s_level_count);
    notify_osd_changed();
}
