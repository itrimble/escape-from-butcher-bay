#include "mod_overlay.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

static char s_root[1024];
static int s_mod_count;
static int resolve_mods(const char *key, char *out, size_t out_size);

int mod_overlay_init(const char *root)
{
    size_t n;

    if (root == NULL || root[0] == '\0')
        return -1;
    n = strlen(root);
    if (n >= sizeof s_root)
        return -1;
    memcpy(s_root, root, n + 1);
    while (n > 1 && (s_root[n - 1] == '/' || s_root[n - 1] == '\\'))
        s_root[--n] = '\0';
    return 0;
}

int mod_overlay_enabled(void)
{
    return s_root[0] != '\0' || s_mod_count > 0;
}

int mod_overlay_key(const char *relative, char *out, size_t out_size)
{
    size_t o = 0;
    const char *p;

    if (relative == NULL || out == NULL || out_size == 0)
        return -1;
    if (relative[0] == '\0' || relative[0] == '/' || relative[0] == '\\')
        return -1;
    /* A drive letter or a colon anywhere is a full guest path, not a relative
     * one; the caller is expected to pass the remainder after the rules. */
    if (strchr(relative, ':') != NULL)
        return -1;

    for (p = relative; *p; p++) {
        char c = *p;

        if (c == '\\' || c == '/') {
            /* Collapse repeats and drop a leading separator. */
            if (o == 0 || out[o - 1] == '/')
                continue;
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (o + 2 >= out_size)
            return -1;
        out[o++] = c;
    }
    if (o == 0)
        return -1;
    while (o > 0 && out[o - 1] == '/')
        o--;
    out[o] = '\0';

    /* Reject "." and ".." components; an overlay may never escape its root. */
    {
        char *part = out;
        while (part != NULL && *part != '\0') {
            char *slash = strchr(part, '/');
            size_t len = slash ? (size_t)(slash - part) : strlen(part);
            if ((len == 1 && part[0] == '.') || (len == 2 && part[0] == '.' && part[1] == '.'))
                return -1;
            part = slash ? slash + 1 : NULL;
        }
    }
    return 0;
}

int mod_overlay_resolve(const char *relative, char *out, size_t out_size)
{
    char key[1024];
    struct stat st;

    if (!mod_overlay_enabled())
        return 0;
    if (mod_overlay_key(relative, key, sizeof key) != 0)
        return 0;
    if (s_mod_count > 0)
        return resolve_mods(key, out, out_size);
    if ((size_t)snprintf(out, out_size, "%s/%s", s_root, key) >= out_size)
        return 0;
    if (stat(out, &st) != 0 || !S_ISREG(st.st_mode))
        return 0;
    return 1;
}

/* Open dispositions and the access bits that make an open a write. Values are
 * the Xbox NT constants; the kernel passes them through unchanged. */
#define DISP_FILE_OPEN      1u
#define DISP_FILE_OPEN_IF   3u
#define ACCESS_DELETE       0x00010000u
#define ACCESS_FILE_WRITE   0x00000002u
#define ACCESS_APPEND       0x00000004u
#define ACCESS_WRITE_EA     0x00000010u
#define ACCESS_WRITE_ATTR   0x00000100u
#define ACCESS_GENERIC_WRITE 0x40000000u
#define ACCESS_GENERIC_ALL  0x10000000u

static int prefix_ci(const char *s, const char *prefix, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        char a = s[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a == '\0' || a != b)
            return 0;
    }
    return 1;
}

static int read_only_open(unsigned disposition, unsigned access)
{
    unsigned writes = ACCESS_DELETE | ACCESS_FILE_WRITE | ACCESS_APPEND
                    | ACCESS_WRITE_EA | ACCESS_WRITE_ATTR
                    | ACCESS_GENERIC_WRITE | ACCESS_GENERIC_ALL;

    if (disposition != DISP_FILE_OPEN && disposition != DISP_FILE_OPEN_IF)
        return 0;
    return (access & writes) == 0;
}

int mod_overlay_guest_key(const char *guest_path, char *out, size_t out_size)
{
    const char *rest = NULL;
    size_t i;

    if (guest_path == NULL)
        return -1;
    if ((guest_path[0] == 'd' || guest_path[0] == 'D') && guest_path[1] == ':'
        && (guest_path[2] == '\\' || guest_path[2] == '/'))
        rest = guest_path + 3;
    else if (strlen(guest_path) > 12
             && (guest_path[0] == 'z' || guest_path[0] == 'Z') && guest_path[1] == ':'
             && (guest_path[2] == '\\' || guest_path[2] == '/')
             && prefix_ci(guest_path + 3, "filecache", 9)
             && (guest_path[12] == '\\' || guest_path[12] == '/'))
        rest = guest_path + 13;
    if (rest == NULL || rest[0] == '\0')
        return -1;
    (void)i;
    return mod_overlay_key(rest, out, out_size);
}

int mod_overlay_asset_path(const char *guest_path, unsigned disposition,
                           unsigned options, unsigned access,
                           char *out, unsigned out_size)
{
    char key[1024];
    char host[1024];
    size_t i;

    (void)options;
    if (getenv("RECOMP_OVERLAY_DEBUG"))
        fprintf(stderr, "[OVERLAY?] %s disp=%u access=%08x\n", guest_path, disposition, access);
    if (!mod_overlay_enabled())
        return 0;
    /* A directory open must stay a directory; the overlay serves files only. */
    if ((options & 0x00000001u) != 0)
        return 0;
    if (!read_only_open(disposition, access))
        return 0;
    if (mod_overlay_guest_key(guest_path, key, sizeof key) != 0)
        return 0;
    if (!mod_overlay_resolve(key, host, sizeof host))
        return 0;
    if (strlen(host) >= out_size)
        return 0;
    memcpy(out, host, strlen(host) + 1);

    /* One line per distinct guest path: the disc path and the cache path of
     * the same asset are separate lines, but repeated opens of one are not. */
    {
        static char seen[64][1024];
        static unsigned seen_count;
        for (i = 0; i < seen_count; i++)
            if (strcmp(seen[i], guest_path) == 0)
                return 1;
        if (seen_count < 64) {
            memcpy(seen[seen_count], guest_path, strlen(guest_path) + 1);
            seen_count++;
        }
        fprintf(stderr, "[OVERLAY] %s -> %s\n", guest_path, host);
        fflush(stderr);
    }
    return 1;
}

/* ---- multi-mod mode ---------------------------------------------------- */

#include <dirent.h>

#define MOD_MAX 32
#define MOD_MAX_HOOKS 8

typedef struct {
    char folder[128];
    char name[128];
    char root[1024];
    int priority;
    int force;
    int enabled;
    char plugin[128];
    int hook_count;
    char hook_target[MOD_MAX_HOOKS][96];
    char hook_spec[MOD_MAX_HOOKS][80];
} mod_entry;

static mod_entry s_mods[MOD_MAX];
static char s_mods_dir[1024];

static int ci_equal(const char *a, const char *b)
{
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return *a == '\0' && *b == '\0';
}

static int ends_with_ci(const char *text, const char *suffix)
{
    size_t n = strlen(text), m = strlen(suffix);
    return n >= m && ci_equal(text + n - m, suffix);
}

/* Files that belong to a code mod, not to the guest asset tree. */
static int is_code_artifact(const char *name)
{
    return ci_equal(name, "mod.ini") || ci_equal(name, "load_order.txt")
           || ends_with_ci(name, ".dylib") || ends_with_ci(name, ".so")
           || ends_with_ci(name, ".c") || ends_with_ci(name, ".h")
           || ends_with_ci(name, ".md");
}

static void trim(char *s)
{
    size_t n = strlen(s), i = 0;
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (i) memmove(s, s + i, n - i + 1);
}

static int parse_ini(mod_entry *m)
{
    char path[1200], line[512];
    FILE *f;
    int in_hooks = 0;

    m->enabled = 1;
    m->priority = 0;
    m->force = 0;
    m->plugin[0] = '\0';
    m->hook_count = 0;
    snprintf(path, sizeof path, "%s/mod.ini", m->root);
    f = fopen(path, "r");
    if (f == NULL)
        return -1;
    while (fgets(line, sizeof line, f) != NULL) {
        char *eq, *key, *value;
        trim(line);
        if (line[0] == '#' || line[0] == ';' || line[0] == '\0')
            continue;
        if (line[0] == '[') {
            in_hooks = ci_equal(line, "[hooks]");
            continue;
        }
        eq = strchr(line, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        key = line;
        value = eq + 1;
        trim(key); trim(value);
        if (in_hooks) {
            if (m->hook_count < MOD_MAX_HOOKS) {
                snprintf(m->hook_target[m->hook_count], 96, "%s", key);
                snprintf(m->hook_spec[m->hook_count], 80, "%s", value);
                m->hook_count++;
            } else {
                fprintf(stderr, "[OVERLAY] %s: more than %d hooks, ignoring %s\n",
                        m->folder, MOD_MAX_HOOKS, key);
            }
            continue;
        }
        if (ci_equal(key, "name")) snprintf(m->name, sizeof m->name, "%s", value);
        else if (ci_equal(key, "priority")) m->priority = atoi(value);
        else if (ci_equal(key, "enabled"))
            m->enabled = ci_equal(value, "true") || ci_equal(value, "1");
        else if (ci_equal(key, "force"))
            m->force = ci_equal(value, "true") || ci_equal(value, "1");
        else if (ci_equal(key, "plugin"))
            snprintf(m->plugin, sizeof m->plugin, "%s", value);
        else if (ci_equal(key, "version")) { /* accepted, not used yet */ }
    }
    fclose(f);
    if (m->name[0] == '\0')
        snprintf(m->name, sizeof m->name, "%s", m->folder);
    return 0;
}

static int by_load_order(const char *order[], int order_count, const char *folder)
{
    int i;
    for (i = 0; i < order_count; i++)
        if (ci_equal(order[i], folder))
            return i;
    return -1;
}

static void sort_mods(const char *order[], int order_count)
{
    int i, j;
    for (i = 0; i < s_mod_count; i++) {
        for (j = i + 1; j < s_mod_count; j++) {
            mod_entry *a = &s_mods[i], *b = &s_mods[j];
            int oa = by_load_order(order, order_count, a->folder);
            int ob = by_load_order(order, order_count, b->folder);
            int swap;
            if (oa >= 0 || ob >= 0)
                swap = (ob >= 0 && (oa < 0 || ob < oa));       /* listed first wins */
            else if (a->priority != b->priority)
                swap = b->priority > a->priority;               /* higher wins */
            else
                swap = strcmp(a->folder, b->folder) > 0;        /* alphabetical */
            if (swap) { mod_entry t = *a; *a = *b; *b = t; }
        }
    }
}

static int load_order_file(char *dir, const char **order, int max)
{
    char path[1200], line[256];
    FILE *f;
    int n = 0;

    snprintf(path, sizeof path, "%s/load_order.txt", dir);
    f = fopen(path, "r");
    if (f == NULL)
        return 0;
    while (n < max && fgets(line, sizeof line, f) != NULL) {
        trim(line);
        if (line[0] == '#' || line[0] == '\0')
            continue;
        order[n++] = strdup(line);
    }
    fclose(f);
    return n;
}

static void walk(const char *base, const char *prefix, char keys[][256], int *count, int max)
{
    DIR *d = opendir(base);
    struct dirent *e;
    char path[1200];

    if (d == NULL)
        return;
    while ((e = readdir(d)) != NULL) {
        char rel[256];
        struct stat st;
        if (e->d_name[0] == '.')
            continue;
        snprintf(path, sizeof path, "%s/%s", base, e->d_name);
        if (stat(path, &st) != 0)
            continue;
        if (prefix[0] != '\0')
            snprintf(rel, sizeof rel, "%s/%s", prefix, e->d_name);
        else
            snprintf(rel, sizeof rel, "%s", e->d_name);
        if (!S_ISDIR(st.st_mode) && is_code_artifact(e->d_name))
            continue;
        if (S_ISDIR(st.st_mode)) {
            walk(path, rel, keys, count, max);
        } else if (*count < max) {
            char key[256];
            if (mod_overlay_key(rel, key, sizeof key) == 0)
                snprintf(keys[(*count)++], 256, "%s", key);
        }
    }
    closedir(d);
}

int mod_overlay_load_mods_with_hooks(const char *mods_dir,
                                     recomp_hook_manifest_fn apply,
                                     mod_plugin_manifest_fn plugin_apply)
{
    DIR *d;
    struct dirent *e;
    char keys[MOD_MAX * 64][256];
    int key_mod[MOD_MAX * 64];
    int key_count = 0;
    const char *order[32];
    int order_count = 0;
    int i, total_files = 0, conflicts = 0;
    int hooks_ok = 0, hooks_bad = 0;
    int plugins_ok = 0, plugins_bad = 0;

    if (mods_dir == NULL || mods_dir[0] == '\0')
        return -1;
    snprintf(s_mods_dir, sizeof s_mods_dir, "%s", mods_dir);
    s_mod_count = 0;
    order_count = load_order_file(s_mods_dir, order, 32);

    d = opendir(s_mods_dir);
    if (d == NULL)
        return -1;
    while ((e = readdir(d)) != NULL && s_mod_count < MOD_MAX) {
        char ini[1200];
        struct stat st;
        mod_entry m;
        if (e->d_name[0] == '.')
            continue;
        if (ci_equal(e->d_name, "load_order.txt"))
            continue;
        snprintf(ini, sizeof ini, "%s/%s", s_mods_dir, e->d_name);
        if (stat(ini, &st) != 0 || !S_ISDIR(st.st_mode))
            continue;
        memset(&m, 0, sizeof m);
        snprintf(m.folder, sizeof m.folder, "%s", e->d_name);
        snprintf(m.root, sizeof m.root, "%s", ini);
        if (parse_ini(&m) != 0)
            continue;                       /* not a mod: no mod.ini */
        if (!m.enabled) {
            fprintf(stderr, "[OVERLAY] mod %s disabled\n", m.folder);
            continue;
        }
        s_mods[s_mod_count++] = m;
    }
    closedir(d);
    sort_mods(order, order_count);

    /* Claim each key for the first mod in load order; log later claims. */
    for (i = 0; i < s_mod_count; i++) {
        char files_root[1200];
        char mod_keys[MOD_MAX * 64][256];
        int mod_count = 0, k, j;
        struct stat st;
        snprintf(files_root, sizeof files_root, "%s/files", s_mods[i].root);
        if (stat(files_root, &st) != 0 || !S_ISDIR(st.st_mode))
            snprintf(files_root, sizeof files_root, "%s", s_mods[i].root);
        walk(files_root, "", mod_keys, &mod_count, MOD_MAX * 64);
        for (k = 0; k < mod_count; k++) {
            int claimed = 0;
            for (j = 0; j < key_count; j++)
                if (strcmp(keys[j], mod_keys[k]) == 0) { claimed = 1; break; }
            if (!claimed) {
                snprintf(keys[key_count], 256, "%s", mod_keys[k]);
                key_mod[key_count++] = i;
                total_files++;
            } else {
                conflicts++;
                fprintf(stderr, "[OVERLAY] CONFLICT %s: %s vs %s", mod_keys[k],
                        s_mods[key_mod[j]].folder, s_mods[i].folder);
                if (s_mods[key_mod[j]].force)
                    fprintf(stderr, " (force, %s wins)\n", s_mods[key_mod[j]].folder);
                else
                    fprintf(stderr, " (kept %s)\n", s_mods[key_mod[j]].folder);
            }
        }
    }
    /* Code hooks are applied after the sort, so before/after run in the same
     * load order the asset layer uses.  A replace conflict is counted here,
     * not silently dropped by the registry. */
    if (apply != NULL) {
        int k;
        for (i = 0; i < s_mod_count; i++) {
            for (k = 0; k < s_mods[i].hook_count; k++) {
                int rc = apply(s_mods[i].hook_target[k], s_mods[i].hook_spec[k],
                               s_mods[i].folder, s_mods[i].force);
                if (rc == RECOMP_HOOK_OK)
                    hooks_ok++;
                else
                    hooks_bad++;
            }
        }
        if (hooks_ok || hooks_bad)
            fprintf(stderr, "[OVERLAY] code hooks: %d applied, %d rejected\n",
                    hooks_ok, hooks_bad);
    }
    /* dlopen mods last, in the same load order.  A failed plugin only logs;
     * the asset overlay and the rest of the boot continue. */
    if (plugin_apply != NULL) {
        for (i = 0; i < s_mod_count; i++) {
            if (s_mods[i].plugin[0] == '\0')
                continue;
            if (plugin_apply(s_mods[i].root, s_mods[i].plugin,
                             s_mods[i].folder, s_mods[i].force) == 0)
                plugins_ok++;
            else
                plugins_bad++;
        }
        if (plugins_ok || plugins_bad)
            fprintf(stderr, "[OVERLAY] code plugins: %d loaded, %d failed\n",
                    plugins_ok, plugins_bad);
    }
    fprintf(stderr, "[OVERLAY] loaded %d mods, %d files (%d conflicts)\n",
            s_mod_count, total_files, conflicts);
    for (i = 0; i < order_count; i++)
        free((void *)order[i]);
    return 0;
}

int mod_overlay_load_mods(const char *mods_dir)
{
    return mod_overlay_load_mods_with_hooks(mods_dir, NULL, NULL);
}

int mod_overlay_mod_count(void)
{
    return s_mod_count;
}

static int resolve_mods(const char *key, char *out, size_t out_size)
{
    int i;

    for (i = 0; i < s_mod_count; i++) {
        char base[1200];
        struct stat st;
        snprintf(base, sizeof base, "%s/files", s_mods[i].root);
        if (stat(base, &st) != 0 || !S_ISDIR(st.st_mode))
            snprintf(base, sizeof base, "%s", s_mods[i].root);
        if ((size_t)snprintf(out, out_size, "%s/%s", base, key) >= out_size)
            continue;
        if (stat(out, &st) == 0 && S_ISREG(st.st_mode))
            return 1;
    }
    return 0;
}
