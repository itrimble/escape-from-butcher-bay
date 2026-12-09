#include "mod_catalog.h"

#include "mod_overlay.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MOD_MAX 32
#define MOD_MAX_HOOKS 8
#define MOD_KEY_CAP (MOD_MAX * 64)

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

typedef struct {
    char key[256];
    int owner;
} catalog_key;

static mod_entry s_mods[MOD_MAX];
static int s_mod_count;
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

static void free_order(const char **order, int order_count);

static char *dup_text(const char *s)
{
    size_t n = strlen(s) + 1;
    char *copy = malloc(n);

    if (copy != NULL)
        memcpy(copy, s, n);
    return copy;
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
        char *copy;
        trim(line);
        if (line[0] == '#' || line[0] == '\0')
            continue;
        copy = dup_text(line);
        if (copy == NULL) {
            fclose(f);
            free_order(order, n);
            return -1;
        }
        order[n++] = copy;
    }
    fclose(f);
    return n;
}

static void free_order(const char **order, int order_count)
{
    int i;

    for (i = 0; i < order_count; i++)
        free((void *)order[i]);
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

int mod_catalog_count(void)
{
    return s_mod_count;
}

int mod_catalog_resolve(const char *key, char *out, size_t out_size)
{
    int i;

    if (key == NULL || out == NULL || out_size == 0)
        return 0;
    /* The same names walk() refuses. A mod with no files/ folder keeps its
     * source next to the assets, and that source must not be served. */
    {
        const char *base = strrchr(key, '/');
        base = base != NULL ? base + 1 : key;
        if (is_code_artifact(base))
            return 0;
    }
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

int mod_catalog_load_hooks(const char *mods_dir,
                           mod_catalog_hook_fn apply,
                           mod_catalog_plugin_fn plugin_apply)
{
    DIR *d;
    struct dirent *e;
    catalog_key *claimed = NULL;
    char (*mod_keys)[256] = NULL;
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
    if (order_count < 0)
        return -1;

    d = opendir(s_mods_dir);
    if (d == NULL) {
        free_order(order, order_count);
        return -1;
    }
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

    claimed = calloc((size_t)MOD_KEY_CAP, sizeof *claimed);
    mod_keys = calloc((size_t)MOD_KEY_CAP, sizeof *mod_keys);
    if (claimed == NULL || mod_keys == NULL) {
        free(claimed);
        free(mod_keys);
        free_order(order, order_count);
        s_mod_count = 0;
        return -1;
    }

    /* Claim each key for the first mod in load order; log later claims. */
    for (i = 0; i < s_mod_count; i++) {
        char files_root[1200];
        int mod_count = 0, k, j;
        struct stat st;
        snprintf(files_root, sizeof files_root, "%s/files", s_mods[i].root);
        if (stat(files_root, &st) != 0 || !S_ISDIR(st.st_mode))
            snprintf(files_root, sizeof files_root, "%s", s_mods[i].root);
        walk(files_root, "", mod_keys, &mod_count, MOD_KEY_CAP);
        for (k = 0; k < mod_count; k++) {
            int claimed_already = 0;
            for (j = 0; j < key_count; j++)
                if (strcmp(claimed[j].key, mod_keys[k]) == 0) {
                    claimed_already = 1;
                    break;
                }
            if (!claimed_already) {
                snprintf(claimed[key_count].key, sizeof claimed[key_count].key,
                         "%s", mod_keys[k]);
                claimed[key_count].owner = i;
                key_count++;
                total_files++;
            } else {
                conflicts++;
                fprintf(stderr, "[OVERLAY] CONFLICT %s: %s vs %s", mod_keys[k],
                        s_mods[claimed[j].owner].folder, s_mods[i].folder);
                if (s_mods[claimed[j].owner].force)
                    fprintf(stderr, " (force, %s wins)\n",
                            s_mods[claimed[j].owner].folder);
                else
                    fprintf(stderr, " (kept %s)\n",
                            s_mods[claimed[j].owner].folder);
            }
        }
    }
    free(claimed);
    free(mod_keys);

    /* Code hooks run in the same load order as the files. A replace conflict
     * is counted here, not silently dropped by the registry. */
    if (apply != NULL) {
        int k;
        for (i = 0; i < s_mod_count; i++) {
            for (k = 0; k < s_mods[i].hook_count; k++) {
                int rc = apply(s_mods[i].hook_target[k], s_mods[i].hook_spec[k],
                               s_mods[i].folder, s_mods[i].force);
                if (rc == 0)
                    hooks_ok++;
                else
                    hooks_bad++;
            }
        }
        if (hooks_ok || hooks_bad)
            fprintf(stderr, "[OVERLAY] code hooks: %d applied, %d rejected\n",
                    hooks_ok, hooks_bad);
    }
    /* A failed plugin only logs; the files and the rest of the boot continue. */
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
    free_order(order, order_count);
    return 0;
}

int mod_catalog_load(const char *mods_dir)
{
    return mod_catalog_load_hooks(mods_dir, NULL, NULL);
}
