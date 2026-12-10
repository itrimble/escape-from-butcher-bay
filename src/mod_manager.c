/* Pending edits for the mod desk. The catalog keeps the running game's
 * enabled set; this file keeps the switches the player has not written yet.
 */
#include "mod_manager.h"
#include "warp_hotkeys.h"

#include <SDL.h>

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#ifdef __APPLE__
#include "metal_present.h"
#include "mod_manager_draw.h"
#endif

typedef struct {
    ModCatalogRow shown;
    int disk_enabled;
    int disk_priority;
} PendItem;

static PendItem s_item[MOD_MANAGER_MAX];
static char s_disk_folder[MOD_MANAGER_MAX][128];
static int s_count;
static int s_sel;
static int s_open;
/* Last stick sample, and the one-step latch. A Deck trackpad swipe and a
 * stick that chatters back through the middle used to count once per spike,
 * so one push skipped rows. The latch holds until the control rests. */
static int s_ax_lx;
static int s_ax_ly;
static int s_ax_rx;
static int s_ax_ry;
static int s_nav_dir;
static int s_nav_src;
static Uint32 s_nav_since;
static Uint32 s_nav_quiet;
static int s_nav_quiet_valid;
static Uint32 s_nav_repeat_at;
static int s_nav_hold;
static unsigned s_key_bits;
static unsigned s_pad_bits;
/* The face buttons sit on the right stick. Pressing one shoves that stick
 * before the click, and it often flicks the other way as the thumb lifts.
 * s_anchor is the highlight from the last moment the stick had settled.
 * A stick move stays uncommitted until that settle, so a toggle puts the
 * highlight back and then waits out a real rest. */
static int s_anchor;
static int s_axis_dirty;
static int s_pend_dir;
static int s_pend_src;
static Uint32 s_pend_since;
static int s_face_need_rest;
static Uint32 s_face_at;
static Uint32 s_face_quiet;
static int s_face_quiet_valid;
static uint64_t s_rev;
static char s_banner[160];
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

static void nav_clear(void);
static void nav_unlatch(void);
static int axes_quiet(void);
static void nav_tick_locked(Uint32 now);

static void notify_osd(void)
{
#ifdef __APPLE__
    metal_present_notify_osd_dirty();
#endif
}

static void show_toast(const char *msg)
{
#ifdef __APPLE__
    metal_present_show_toast(msg);
#else
    (void)msg;
#endif
}

static void trim_copy(char *s)
{
    size_t n = strlen(s);
    size_t i = 0;

    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (i)
        memmove(s, s + i, n - i + 1);
}

static int order_dirty_locked(void)
{
    int i;

    for (i = 0; i < s_count; i++) {
        if (strcmp(s_item[i].shown.folder, s_disk_folder[i]) != 0)
            return 1;
    }
    return 0;
}

static void reload_from_disk(void)
{
    ModCatalogRow rows[MOD_MANAGER_MAX];
    int disk_enabled[MOD_MANAGER_MAX];
    int disk_priority[MOD_MANAGER_MAX];
    char folders[MOD_MANAGER_MAX][128];
    const char *dir;
    int n, i, sel = 0;
    char keep[128];

    keep[0] = '\0';
    pthread_mutex_lock(&s_lock);
    if (s_count > 0 && s_sel >= 0 && s_sel < s_count)
        snprintf(keep, sizeof keep, "%s", s_item[s_sel].shown.folder);
    pthread_mutex_unlock(&s_lock);

    dir = mod_catalog_dir();
    if (dir == NULL || dir[0] == '\0')
        mod_catalog_refresh_rows("mods");
    else
        mod_catalog_refresh_rows(NULL);

    n = mod_catalog_row_count();
    if (n > MOD_MANAGER_MAX)
        n = MOD_MANAGER_MAX;
    for (i = 0; i < n; i++) {
        if (mod_catalog_row(i, &rows[i]) != 0) {
            n = i;
            break;
        }
        disk_enabled[i] = rows[i].enabled;
        disk_priority[i] = rows[i].priority;
        snprintf(folders[i], sizeof folders[i], "%s", rows[i].folder);
        if (strcmp(rows[i].folder, "widescreen-16x10") == 0)
            sel = i;
    }
    if (keep[0] != '\0') {
        for (i = 0; i < n; i++) {
            if (strcmp(rows[i].folder, keep) == 0) {
                sel = i;
                break;
            }
        }
    }

    pthread_mutex_lock(&s_lock);
    s_count = n;
    s_sel = (n == 0) ? 0 : sel;
    s_anchor = s_sel;
    s_axis_dirty = 0;
    s_pend_dir = 0;
    s_banner[0] = '\0';
    for (i = 0; i < n; i++) {
        s_item[i].shown = rows[i];
        s_item[i].disk_enabled = disk_enabled[i];
        s_item[i].disk_priority = disk_priority[i];
        snprintf(s_disk_folder[i], sizeof s_disk_folder[i], "%s", folders[i]);
    }
    s_rev++;
    pthread_mutex_unlock(&s_lock);
}

static int write_ini_fields(const char *root, int write_enabled, int enabled,
                            int write_priority, int priority)
{
    char path[1200], tmp[1200], line[512];
    FILE *in, *out;
    int saw_enabled = 0, saw_priority = 0;

    if ((size_t)snprintf(path, sizeof path, "%s/mod.ini", root) >= sizeof path)
        return -1;
    if ((size_t)snprintf(tmp, sizeof tmp, "%s/mod.ini.tmp", root) >= sizeof tmp)
        return -1;
    in = fopen(path, "r");
    if (in == NULL)
        return -1;
    out = fopen(tmp, "w");
    if (out == NULL) {
        fclose(in);
        return -1;
    }
    while (fgets(line, sizeof line, in) != NULL) {
        char scratch[512], *eq;
        int replaced = 0;

        snprintf(scratch, sizeof scratch, "%s", line);
        trim_copy(scratch);
        if (scratch[0] != ';' && scratch[0] != '#' && scratch[0] != '[') {
            eq = strchr(scratch, '=');
            if (eq != NULL) {
                *eq = '\0';
                trim_copy(scratch);
                if (write_enabled && strcasecmp(scratch, "enabled") == 0) {
                    fprintf(out, "enabled = %s\n", enabled ? "true" : "false");
                    saw_enabled = 1;
                    replaced = 1;
                } else if (write_priority && strcasecmp(scratch, "priority") == 0) {
                    fprintf(out, "priority = %d\n", priority);
                    saw_priority = 1;
                    replaced = 1;
                }
            }
        }
        if (!replaced)
            fputs(line, out);
    }
    if (write_enabled && !saw_enabled)
        fprintf(out, "enabled = %s\n", enabled ? "true" : "false");
    if (write_priority && !saw_priority)
        fprintf(out, "priority = %d\n", priority);
    fclose(in);
    if (fclose(out) != 0) {
        remove(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

static void apply_pending(void)
{
    PendItem copy[MOD_MANAGER_MAX];
    int count, dirty, i, writes = 0, failed = 0;

    pthread_mutex_lock(&s_lock);
    count = s_count;
    dirty = order_dirty_locked();
    memcpy(copy, s_item, sizeof copy);
    pthread_mutex_unlock(&s_lock);

    for (i = 0; i < count; i++) {
        int write_enabled = copy[i].shown.enabled != copy[i].disk_enabled;
        int priority = (count - i) * 10;

        if (!write_enabled && !dirty)
            continue;
        writes++;
        if (write_ini_fields(copy[i].shown.root, write_enabled, copy[i].shown.enabled,
                             dirty, priority) != 0)
            failed++;
    }
    reload_from_disk();
    pthread_mutex_lock(&s_lock);
    if (writes == 0)
        snprintf(s_banner, sizeof s_banner, "NOTHING TO WRITE.");
    else if (failed)
        snprintf(s_banner, sizeof s_banner, "COULD NOT WRITE EVERY MOD FILE.");
    else
        snprintf(s_banner, sizeof s_banner,
                 "SAVED. THIS BOOT KEEPS THE MODS IT ALREADY LOADED.");
    s_rev++;
    pthread_mutex_unlock(&s_lock);
    show_toast(s_banner);
    notify_osd();
    fprintf(stderr, "  [MODS] %s\n", s_banner);
}

static void open_folder(void)
{
    const char *dir = mod_catalog_dir();

#ifdef __APPLE__
    if (dir != NULL && dir[0] != '\0')
        mod_manager_reveal_folder(dir);
#else
    (void)dir;
    fprintf(stderr, "  [MODS] mods folder: %s\n", dir != NULL ? dir : "(none)");
#endif
}

int efbb_mod_manager_is_open(void)
{
    int open;

    pthread_mutex_lock(&s_lock);
    open = s_open;
    /* The desk is drawn every frame from here. A held stick sends no
     * new event, so a delayed step has to finish on that frame. */
    if (open)
        nav_tick_locked(SDL_GetTicks());
    pthread_mutex_unlock(&s_lock);
    return open;
}

uint64_t efbb_mod_manager_revision(void)
{
    uint64_t rev;

    pthread_mutex_lock(&s_lock);
    rev = s_rev;
    pthread_mutex_unlock(&s_lock);
    return rev;
}

void efbb_mod_manager_close(void)
{
    int changed = 0;

    pthread_mutex_lock(&s_lock);
    if (s_open) {
        s_open = 0;
        nav_clear();
        s_rev++;
        changed = 1;
    }
    pthread_mutex_unlock(&s_lock);
    if (changed) {
        fprintf(stderr, "  [MODS] mod manager: CLOSED\n");
        notify_osd();
    }
}

void efbb_mod_manager_view(ModManagerView *out)
{
    int i;

    if (out == NULL)
        return;
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&s_lock);
    out->count = s_count;
    out->selected = s_sel;
    snprintf(out->banner, sizeof out->banner, "%s", s_banner);
    for (i = 0; i < s_count; i++)
        out->rows[i] = s_item[i].shown;
    pthread_mutex_unlock(&s_lock);
}

/* from_axis: this step came from a stick. A stick step stays uncommitted
 * until the stick rests, and so does any other step taken while a stick
 * is still shoved (a desktop layout can echo that shove as a key). */
static int select_delta_locked(int dir, int from_axis)
{
    int next;

    if (s_count <= 0 || dir == 0)
        return 0;
    next = s_sel + (dir < 0 ? -1 : 1);
    if (next < 0 || next >= s_count)
        return 0;
    s_sel = next;
    s_rev++;
    if (from_axis || !axes_quiet())
        s_axis_dirty = 1;
    else {
        s_anchor = s_sel;
        s_axis_dirty = 0;
    }
    return 1;
}

static void move_priority_locked(int dir)
{
    int j;
    PendItem t;

    if (s_count <= 0 || dir == 0)
        return;
    j = s_sel + dir;
    if (j < 0 || j >= s_count)
        return;
    t = s_item[s_sel];
    s_item[s_sel] = s_item[j];
    s_item[j] = t;
    s_sel = j;
    s_anchor = s_sel;
    s_axis_dirty = 0;
    s_rev++;
}

static void toggle_locked(void)
{
    if (s_count <= 0)
        return;
    s_item[s_sel].shown.enabled = !s_item[s_sel].shown.enabled;
    s_rev++;
}

/* One row per push, swipe, or wheel flick. The outer band is a real
 * deflection. Coming back through the middle does not count again until
 * the control has stayed there. A hold that never dips repeats slowly.
 * A trackpad pulse train dips, so it stays one row. */
#define NAV_OUTER 20000
#define NAV_INNER 12000
#define NAV_REST_MS 180u
#define NAV_COMMIT_MS 100u
#define NAV_REPEAT_ARM_MS 520u
#define NAV_REPEAT_MS 300u
#define NAV_X 1
#define NAV_Y 2
#define NAV_BTN 3

static int axis_mag(int v)
{
    return v < 0 ? -v : v;
}

static int axis_dir(int v)
{
    if (v > NAV_OUTER)
        return 1;
    if (v < -NAV_OUTER)
        return -1;
    return 0;
}

static int axes_quiet(void)
{
    return axis_mag(s_ax_lx) < NAV_INNER && axis_mag(s_ax_ly) < NAV_INNER
        && axis_mag(s_ax_rx) < NAV_INNER && axis_mag(s_ax_ry) < NAV_INNER;
}

static void nav_clear(void)
{
    s_ax_lx = s_ax_ly = s_ax_rx = s_ax_ry = 0;
    s_nav_dir = 0;
    s_nav_src = 0;
    s_nav_since = 0;
    s_nav_quiet = 0;
    s_nav_quiet_valid = 0;
    s_nav_repeat_at = 0;
    s_nav_hold = 0;
    s_key_bits = 0;
    s_pad_bits = 0;
    s_anchor = s_sel;
    s_axis_dirty = 0;
    s_pend_dir = 0;
    s_pend_src = 0;
    s_pend_since = 0;
    s_face_need_rest = 0;
    s_face_at = 0;
    s_face_quiet = 0;
    s_face_quiet_valid = 0;
}

/* Put the highlight back on the row it had before this stick shove, and
 * ignore further shoves until the stick has sat still. now is the button. */
static void nav_on_face(Uint32 now)
{
    if (s_axis_dirty && s_anchor >= 0 && s_anchor < s_count && s_sel != s_anchor) {
        fprintf(stderr, "  [MODS] toggle stayed on row %d\n", s_anchor + 1);
        s_sel = s_anchor;
        s_rev++;
    }
    s_axis_dirty = 0;
    s_pend_dir = 0;
    s_face_need_rest = 1;
    s_face_at = now;
    if (axes_quiet()) {
        s_face_quiet = now;
        s_face_quiet_valid = 1;
    } else {
        s_face_quiet_valid = 0;
    }
    nav_unlatch();
}

static void nav_unlatch(void)
{
    s_nav_dir = 0;
    s_nav_src = 0;
    s_nav_quiet = 0;
    s_nav_quiet_valid = 0;
    s_nav_repeat_at = 0;
    s_nav_since = 0;
}

static int nav_rested(Uint32 now)
{
    if (s_nav_dir == 0)
        return 1;
    if (s_nav_hold)
        return 0;
    if (!axes_quiet()) {
        if (s_nav_quiet_valid && now - s_nav_quiet >= NAV_REST_MS)
            return 1;
        return 0;
    }
    if (!s_nav_quiet_valid) {
        s_nav_quiet = now;
        s_nav_quiet_valid = 1;
    }
    return now - s_nav_quiet >= NAV_REST_MS;
}

/* After a face button the stick has to sit inside the inner band for the
 * full rest. Crossing the middle, or flicking back the other way before
 * that, is still the same press. Keys are not blocked: a desktop layout
 * can echo the shove as an arrow, and the caller drops those while the
 * stick is still out. */
static void face_rest_tick(Uint32 now)
{
    if (!s_face_need_rest)
        return;
    if (!axes_quiet()) {
        if (s_face_quiet_valid && now - s_face_quiet >= NAV_REST_MS) {
            s_face_need_rest = 0;
            s_face_quiet_valid = 0;
            s_anchor = s_sel;
            s_axis_dirty = 0;
            return;
        }
        s_face_quiet_valid = 0;
        return;
    }
    if (!s_face_quiet_valid) {
        s_face_quiet = now;
        s_face_quiet_valid = 1;
        return;
    }
    if (now - s_face_quiet < NAV_REST_MS)
        return;
    s_face_need_rest = 0;
    s_face_quiet_valid = 0;
    s_anchor = s_sel;
    s_axis_dirty = 0;
}

static int face_blocks_nav(Uint32 now)
{
    face_rest_tick(now);
    return s_face_need_rest;
}

static int nav_axis_step(Uint32 now)
{
    int dx;
    int dy;
    int magx;
    int magy;
    int outside;

    if (face_blocks_nav(now))
        return 0;

    if (s_nav_dir != 0 && nav_rested(now)) {
        nav_unlatch();
        s_anchor = s_sel;
        s_axis_dirty = 0;
    }

    dx = axis_dir(s_ax_lx);
    if (dx == 0)
        dx = axis_dir(s_ax_rx);
    dy = axis_dir(s_ax_ly);
    if (dy == 0)
        dy = axis_dir(s_ax_ry);
    magx = axis_mag(s_ax_lx);
    if (axis_mag(s_ax_rx) > magx)
        magx = axis_mag(s_ax_rx);
    magy = axis_mag(s_ax_ly);
    if (axis_mag(s_ax_ry) > magy)
        magy = axis_mag(s_ax_ry);

    if (s_nav_dir != 0) {
        if (s_nav_src == NAV_BTN) {
            if (!axes_quiet())
                s_nav_quiet_valid = 0;
            return 0;
        }
        outside = (s_nav_src == NAV_Y && dy == s_nav_dir)
            || (s_nav_src == NAV_X && dx == s_nav_dir);
        if (!outside) {
            s_nav_repeat_at = 0;
            s_nav_since = now;
            if (!axes_quiet())
                s_nav_quiet_valid = 0;
            return 0;
        }
        s_nav_quiet_valid = 0;
        if (s_nav_repeat_at == 0)
            s_nav_repeat_at = s_nav_since + NAV_REPEAT_ARM_MS;
        if (now >= s_nav_repeat_at) {
            s_nav_repeat_at = now + NAV_REPEAT_MS;
            s_nav_since = now;
            return s_nav_dir;
        }
        return 0;
    }

    /* A thumb hitting A shoves the stick for a moment. Wait until the
     * shove is still there on a later frame before it counts as a move.
     * The frame tick commits it: a held stick does not send a new event. */
    if (dy != 0 && magy >= magx) {
        outside = dy;
        dx = NAV_Y;
    } else if (dx != 0) {
        outside = dx;
        dx = NAV_X;
    } else {
        s_pend_dir = 0;
        return 0;
    }
    if (s_pend_dir != outside || s_pend_src != dx) {
        s_pend_dir = outside;
        s_pend_src = dx;
        s_pend_since = now;
        return 0;
    }
    if (now - s_pend_since < NAV_COMMIT_MS)
        return 0;
    s_nav_dir = outside;
    s_nav_src = dx;
    s_nav_since = now;
    s_nav_quiet_valid = 0;
    s_nav_repeat_at = 0;
    s_pend_dir = 0;
    return s_nav_dir;
}

/* Present calls this every frame, with the lock held. A stick that is
 * held still sends no further events, so the delayed step finishes here. */
static void nav_tick_locked(Uint32 now)
{
    int step;

    if (!s_open)
        return;
    face_rest_tick(now);
    if (s_pend_dir == 0 || s_face_need_rest)
        return;
    if (now - s_pend_since < NAV_COMMIT_MS)
        return;
    step = nav_axis_step(now);
    if (step != 0)
        select_delta_locked(step, 1);
}

static int nav_edge(int dir, Uint32 now)
{
    if (dir == 0)
        return 0;
    face_rest_tick(now);
    if (s_nav_dir != 0 && nav_rested(now)) {
        nav_unlatch();
        s_anchor = s_sel;
        s_axis_dirty = 0;
    }
    if (s_nav_dir != 0) {
        s_nav_quiet_valid = 0;
        return 0;
    }
    s_nav_dir = dir;
    s_nav_src = NAV_BTN;
    s_nav_since = now;
    s_nav_quiet_valid = 0;
    s_nav_repeat_at = 0;
    s_nav_hold = 1;
    return dir;
}

static void nav_note_release(Uint32 now)
{
    if (s_key_bits != 0 || s_pad_bits != 0)
        return;
    s_nav_hold = 0;
    if (s_nav_dir != 0 && axes_quiet() && !s_nav_quiet_valid) {
        s_nav_quiet = now;
        s_nav_quiet_valid = 1;
    }
}

static int nav_key(int dir, int is_repeat, Uint32 now)
{
    if (!is_repeat)
        return nav_edge(dir, now);
    if (s_nav_dir != dir || !s_nav_hold)
        return 0;
    if (s_nav_repeat_at == 0)
        s_nav_repeat_at = s_nav_since + NAV_REPEAT_ARM_MS;
    if (now >= s_nav_repeat_at) {
        s_nav_repeat_at = now + NAV_REPEAT_MS;
        s_nav_since = now;
        return dir;
    }
    return 0;
}

static int arrow_bit(SDL_Keycode sym)
{
    if (sym == SDLK_LEFT)
        return 1;
    if (sym == SDLK_RIGHT)
        return 2;
    if (sym == SDLK_UP)
        return 4;
    if (sym == SDLK_DOWN)
        return 8;
    return 0;
}

static int pad_nav_bit(int button, int *bit, int *dir)
{
    if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) {
        *bit = 1;
        *dir = -1;
        return 1;
    }
    if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
        *bit = 2;
        *dir = 1;
        return 1;
    }
    if (button == SDL_CONTROLLER_BUTTON_DPAD_UP) {
        *bit = 4;
        *dir = -1;
        return 1;
    }
    if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
        *bit = 8;
        *dir = 1;
        return 1;
    }
    return 0;
}

static int pad_opens_desk(int button)
{
    if (button == SDL_CONTROLLER_BUTTON_MISC1
        || button == SDL_CONTROLLER_BUTTON_TOUCHPAD
        || button == SDL_CONTROLLER_BUTTON_GUIDE)
        return 1;
    /* Steam Deck back paddles. The 2004 game does not read them.
     * Start stays pause and Back stays the journal. */
#ifdef SDL_CONTROLLER_BUTTON_PADDLE1
    if (button == SDL_CONTROLLER_BUTTON_PADDLE1
        || button == SDL_CONTROLLER_BUTTON_PADDLE2
        || button == SDL_CONTROLLER_BUTTON_PADDLE3
        || button == SDL_CONTROLLER_BUTTON_PADDLE4)
        return 1;
#endif
    return 0;
}

static void open_manager(void)
{
    efbb_warp_close_menu();
    reload_from_disk();
    pthread_mutex_lock(&s_lock);
    s_open = 1;
    nav_clear();
    s_rev++;
    pthread_mutex_unlock(&s_lock);
    fprintf(stderr, "  [MODS] mod manager: OPEN\n");
    notify_osd();
}

int efbb_mod_manager_handle_sdl_event(const void *sdl_event, int win_w, int win_h)
{
    const SDL_Event *ev = (const SDL_Event *)sdl_event;
    int open;

    (void)win_w;
    (void)win_h;
    if (ev == NULL)
        return 0;

    pthread_mutex_lock(&s_lock);
    open = s_open;
    pthread_mutex_unlock(&s_lock);

    if (!open) {
        if (ev->type == SDL_KEYDOWN && !ev->key.repeat && ev->key.keysym.sym == SDLK_F1) {
            open_manager();
            return 1;
        }
        if (ev->type == SDL_CONTROLLERBUTTONDOWN && pad_opens_desk(ev->cbutton.button)) {
            open_manager();
            return 1;
        }
        return 0;
    }

    if (ev->type == SDL_KEYDOWN) {
        SDL_Keycode sym = ev->key.keysym.sym;
        Uint16 mod = ev->key.keysym.mod;

        if ((mod & KMOD_GUI) || sym == SDLK_F11 ||
            (sym >= SDLK_F5 && sym <= SDLK_F8) ||
            sym == SDLK_F10 || sym == SDLK_F12)
            return 0;
        if (sym == SDLK_F2) {
            efbb_mod_manager_close();
            return 0;
        }
        if (ev->key.repeat &&
            sym != SDLK_UP && sym != SDLK_DOWN &&
            sym != SDLK_LEFT && sym != SDLK_RIGHT)
            return 1;

        pthread_mutex_lock(&s_lock);
        switch (sym) {
        case SDLK_ESCAPE:
        case SDLK_F1:
        case SDLK_BACKSPACE:
            s_open = 0;
            nav_clear();
            s_rev++;
            pthread_mutex_unlock(&s_lock);
            fprintf(stderr, "  [MODS] mod manager: CLOSED\n");
            notify_osd();
            return 1;
        case SDLK_LEFT:
        case SDLK_RIGHT:
        case SDLK_UP:
        case SDLK_DOWN: {
            int bit = arrow_bit(sym);
            int dir = (sym == SDLK_LEFT || sym == SDLK_UP) ? -1 : 1;
            int step;

            s_key_bits |= (unsigned)bit;
            face_rest_tick(SDL_GetTicks());
            /* An arrow while the stick is still shoved is the desktop
             * layout echoing that shove, not a separate press. */
            if (s_face_need_rest && !axes_quiet())
                step = 0;
            else
                step = nav_key(dir, ev->key.repeat, SDL_GetTicks());
            /* Shift plus up or down still reorders. A plain arrow, and
             * every pad direction, only moves the highlight. */
            if (step != 0 && (mod & KMOD_SHIFT) &&
                (sym == SDLK_UP || sym == SDLK_DOWN))
                move_priority_locked(step);
            else
                select_delta_locked(step, 0);
            break;
        }
        case SDLK_SPACE:
            nav_on_face(SDL_GetTicks());
            toggle_locked();
            break;
        case SDLK_r:
            pthread_mutex_unlock(&s_lock);
            reload_from_disk();
            notify_osd();
            return 1;
        case SDLK_o:
            pthread_mutex_unlock(&s_lock);
            open_folder();
            return 1;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            /* A desktop layout often emits Enter for the A button. Writing
             * then would save and move the highlight. X on the pad still
             * writes. Enter works once the stick has settled. */
            face_rest_tick(SDL_GetTicks());
            if (s_face_need_rest || !axes_quiet())
                break;
            pthread_mutex_unlock(&s_lock);
            apply_pending();
            return 1;
        default:
            break;
        }
        pthread_mutex_unlock(&s_lock);
        notify_osd();
        return 1;
    }

    if (ev->type == SDL_KEYUP || ev->type == SDL_MOUSEMOTION ||
        ev->type == SDL_MOUSEBUTTONDOWN || ev->type == SDL_MOUSEBUTTONUP ||
        ev->type == SDL_MOUSEWHEEL || ev->type == SDL_CONTROLLERBUTTONDOWN ||
        ev->type == SDL_CONTROLLERBUTTONUP || ev->type == SDL_CONTROLLERAXISMOTION) {
        Uint32 now = SDL_GetTicks();

        if (ev->type == SDL_KEYUP) {
            int bit = arrow_bit(ev->key.keysym.sym);

            if (bit != 0) {
                pthread_mutex_lock(&s_lock);
                s_key_bits &= ~(unsigned)bit;
                nav_note_release(now);
                pthread_mutex_unlock(&s_lock);
            }
            return 1;
        }
        if (ev->type == SDL_MOUSEWHEEL) {
            int dir = 0;
            int step = 0;

            if (ev->wheel.y > 0)
                dir = -1;
            else if (ev->wheel.y < 0)
                dir = 1;
            else if (ev->wheel.x < 0)
                dir = -1;
            else if (ev->wheel.x > 0)
                dir = 1;
            pthread_mutex_lock(&s_lock);
            face_rest_tick(now);
            if (s_face_need_rest && !axes_quiet())
                step = 0;
            else
                step = nav_edge(dir, now);
            nav_note_release(now);
            select_delta_locked(step, 0);
            pthread_mutex_unlock(&s_lock);
            if (step != 0)
                notify_osd();
            return 1;
        }
        if (ev->type == SDL_CONTROLLERBUTTONDOWN) {
            int button = ev->cbutton.button;
            int bit = 0;
            int dir = 0;
            int step = 0;

            if (pad_opens_desk(button) ||
                button == SDL_CONTROLLER_BUTTON_B ||
                button == SDL_CONTROLLER_BUTTON_START ||
                button == SDL_CONTROLLER_BUTTON_BACK) {
                efbb_mod_manager_close();
                return 1;
            }
            if (button == SDL_CONTROLLER_BUTTON_X) {
                apply_pending();
                return 1;
            }
            if (button == SDL_CONTROLLER_BUTTON_Y) {
                reload_from_disk();
                notify_osd();
                return 1;
            }
            pthread_mutex_lock(&s_lock);
            if (pad_nav_bit(button, &bit, &dir)) {
                s_pad_bits |= (unsigned)bit;
                face_rest_tick(now);
                if (s_face_need_rest && !axes_quiet())
                    step = 0;
                else
                    step = nav_edge(dir, now);
                select_delta_locked(step, 0);
            } else if (button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) {
                move_priority_locked(-1);
            } else if (button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) {
                move_priority_locked(1);
            } else if (button == SDL_CONTROLLER_BUTTON_A) {
                nav_on_face(now);
                toggle_locked();
            }
            pthread_mutex_unlock(&s_lock);
            notify_osd();
            return 1;
        }
        if (ev->type == SDL_CONTROLLERBUTTONUP) {
            int bit = 0;
            int dir = 0;

            if (pad_nav_bit(ev->cbutton.button, &bit, &dir)) {
                pthread_mutex_lock(&s_lock);
                s_pad_bits &= ~(unsigned)bit;
                nav_note_release(now);
                pthread_mutex_unlock(&s_lock);
            }
            return 1;
        }
        if (ev->type == SDL_CONTROLLERAXISMOTION &&
            (ev->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX ||
             ev->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY ||
             ev->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTX ||
             ev->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTY)) {
            int step;

            pthread_mutex_lock(&s_lock);
            if (ev->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX)
                s_ax_lx = ev->caxis.value;
            else if (ev->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY)
                s_ax_ly = ev->caxis.value;
            else if (ev->caxis.axis == SDL_CONTROLLER_AXIS_RIGHTX)
                s_ax_rx = ev->caxis.value;
            else
                s_ax_ry = ev->caxis.value;
            step = nav_axis_step(now);
            select_delta_locked(step, 1);
            pthread_mutex_unlock(&s_lock);
            if (step != 0)
                notify_osd();
            return 1;
        }
        return 1;
    }
    return 0;
}
