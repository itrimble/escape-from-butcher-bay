#include "mod_catalog.h"

#include "mod_overlay.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdatomic.h>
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
    char version[32];
    char hook_name[96];
    char hook_va[32];
    char via[32];
    char note[480];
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
static mod_entry s_rows[MOD_MAX];
static int s_row_count;
static atomic_int s_rows_mu;
static char s_mods_dir[1024];

static void rows_lock(void)
{
    int expected = 0;

    while (!atomic_compare_exchange_weak_explicit(&s_rows_mu, &expected, 1,
                                                  memory_order_acquire,
                                                  memory_order_relaxed))
        expected = 0;
}

static void rows_unlock(void)
{
    atomic_store_explicit(&s_rows_mu, 0, memory_order_release);
}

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

static void append_note(mod_entry *m, const char *text)
{
    size_t used = strlen(m->note);
    size_t add;

    if (text[0] == '\0' || used + 2 >= sizeof m->note)
        return;
    if (used > 0) {
        m->note[used++] = ' ';
        m->note[used] = '\0';
    }
    add = strlen(text);
    if (used + add >= sizeof m->note)
        add = sizeof m->note - used - 1;
    memcpy(m->note + used, text, add);
    m->note[used + add] = '\0';
}

/* A comment may name the hooked function and its guest address. An explicit
 * hook=, va= or via= key later in the file replaces what a comment found. */
static void absorb_comment(mod_entry *m, const char *line)
{
    const char *s = line;
    const char *p;

    while (*s == ';' || *s == '#' || *s == ' ' || *s == '\t')
        s++;
    if (*s == '\0')
        return;
    if (m->hook_name[0] == '\0') {
        for (p = s; *p; p++) {
            if (p[0] == ':' && p[1] == ':') {
                const char *a = p;
                const char *b = p + 2;
                size_t n;

                while (a > s && (isalnum((unsigned char)a[-1]) || a[-1] == '_'))
                    a--;
                while (*b && (isalnum((unsigned char)*b) || *b == '_'))
                    b++;
                if (a < p && b > p + 2) {
                    n = (size_t)(b - a);
                    if (n > sizeof m->hook_name - 1)
                        n = sizeof m->hook_name - 1;
                    memcpy(m->hook_name, a, n);
                    m->hook_name[n] = '\0';
                    break;
                }
            }
        }
    }
    if (m->hook_va[0] == '\0') {
        for (p = s; *p; p++) {
            if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
                const char *b = p + 2;
                int hex = 0;
                size_t n;

                while (isxdigit((unsigned char)*b)) {
                    b++;
                    hex++;
                }
                if (hex >= 4) {
                    n = (size_t)(b - p);
                    if (n > sizeof m->hook_va - 1)
                        n = sizeof m->hook_va - 1;
                    memcpy(m->hook_va, p, n);
                    m->hook_va[n] = '\0';
                    if (m->hook_va[1] == 'X')
                        m->hook_va[1] = 'x';
                    break;
                }
            }
        }
    }
    if (m->via[0] == '\0' && strstr(s, "RECOMP_ICALL") != NULL)
        snprintf(m->via, sizeof m->via, "RECOMP_ICALL");
    append_note(m, s);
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
        if (line[0] == '#' || line[0] == ';' || line[0] == '\0') {
            if (line[0] == '#' || line[0] == ';')
                absorb_comment(m, line);
            continue;
        }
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
        else if (ci_equal(key, "version"))
            snprintf(m->version, sizeof m->version, "%s", value);
        else if (ci_equal(key, "hook"))
            snprintf(m->hook_name, sizeof m->hook_name, "%s", value);
        else if (ci_equal(key, "va"))
            snprintf(m->hook_va, sizeof m->hook_va, "%s", value);
        else if (ci_equal(key, "via"))
            snprintf(m->via, sizeof m->via, "%s", value);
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

/* 1 when a should stay ahead of b. Listed load_order wins, then a higher
 * priority number, then the folder name. */
static int entry_before(const mod_entry *a, const mod_entry *b,
                        const char *order[], int order_count)
{
    int oa = by_load_order(order, order_count, a->folder);
    int ob = by_load_order(order, order_count, b->folder);

    if (oa >= 0 || ob >= 0) {
        if (oa < 0)
            return 0;
        if (ob < 0)
            return 1;
        return oa < ob;
    }
    if (a->priority != b->priority)
        return a->priority > b->priority;
    return strcmp(a->folder, b->folder) < 0;
}

static void sort_entries(mod_entry *mods, int count, const char *order[], int order_count)
{
    int i, j;

    for (i = 0; i < count; i++) {
        for (j = i + 1; j < count; j++) {
            if (!entry_before(&mods[i], &mods[j], order, order_count)
                && entry_before(&mods[j], &mods[i], order, order_count)) {
                mod_entry t = mods[i];
                mods[i] = mods[j];
                mods[j] = t;
            }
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

/* Every folder that has a mod.ini, including enabled = false. Returns the
 * count, or -1 when the directory cannot be opened. */
static int read_mod_dir(const char *mods_dir, mod_entry *rows, int max)
{
    DIR *d;
    struct dirent *e;
    int n = 0;

    d = opendir(mods_dir);
    if (d == NULL)
        return -1;
    while ((e = readdir(d)) != NULL && n < max) {
        char ini[1200];
        struct stat st;
        mod_entry m;

        if (e->d_name[0] == '.')
            continue;
        if (ci_equal(e->d_name, "load_order.txt"))
            continue;
        snprintf(ini, sizeof ini, "%s/%s", mods_dir, e->d_name);
        if (stat(ini, &st) != 0 || !S_ISDIR(st.st_mode))
            continue;
        memset(&m, 0, sizeof m);
        snprintf(m.folder, sizeof m.folder, "%s", e->d_name);
        snprintf(m.root, sizeof m.root, "%s", ini);
        if (parse_ini(&m) != 0)
            continue;
        rows[n++] = m;
    }
    closedir(d);
    return n;
}

static void publish_rows(const mod_entry *rows, int count)
{
    rows_lock();
    if (count < s_row_count)
        s_row_count = count;
    if (count > 0)
        memcpy(s_rows, rows, (size_t)count * sizeof *rows);
    s_row_count = count;
    rows_unlock();
}

static void entry_to_row(const mod_entry *m, ModCatalogRow *out)
{
    memset(out, 0, sizeof *out);
    snprintf(out->folder, sizeof out->folder, "%s", m->folder);
    snprintf(out->name, sizeof out->name, "%s", m->name);
    snprintf(out->version, sizeof out->version, "%s", m->version);
    snprintf(out->plugin, sizeof out->plugin, "%s", m->plugin);
    snprintf(out->root, sizeof out->root, "%s", m->root);
    snprintf(out->hook_name, sizeof out->hook_name, "%s", m->hook_name);
    snprintf(out->hook_va, sizeof out->hook_va, "%s", m->hook_va);
    snprintf(out->via, sizeof out->via, "%s", m->via);
    snprintf(out->note, sizeof out->note, "%s", m->note);
    out->priority = m->priority;
    out->enabled = m->enabled;
    out->force = m->force;
}

int mod_catalog_load_hooks(const char *mods_dir,
                           mod_catalog_hook_fn apply,
                           mod_catalog_plugin_fn plugin_apply)
{
    catalog_key *claimed = NULL;
    char (*mod_keys)[256] = NULL;
    int key_count = 0;
    const char *order[32];
    int order_count = 0;
    int i, total_files = 0, conflicts = 0;
    int hooks_ok = 0, hooks_bad = 0;
    int plugins_ok = 0, plugins_bad = 0;
    mod_entry *fresh = NULL;
    int row_n;

    if (mods_dir == NULL || mods_dir[0] == '\0')
        return -1;
    snprintf(s_mods_dir, sizeof s_mods_dir, "%s", mods_dir);
    s_mod_count = 0;
    order_count = load_order_file(s_mods_dir, order, 32);
    if (order_count < 0)
        return -1;

    fresh = calloc((size_t)MOD_MAX, sizeof *fresh);
    if (fresh == NULL) {
        free_order(order, order_count);
        return -1;
    }
    row_n = read_mod_dir(s_mods_dir, fresh, MOD_MAX);
    if (row_n < 0) {
        free(fresh);
        free_order(order, order_count);
        return -1;
    }
    sort_entries(fresh, row_n, order, order_count);
    for (i = 0; i < row_n; i++) {
        if (!fresh[i].enabled) {
            fprintf(stderr, "[OVERLAY] mod %s disabled\n", fresh[i].folder);
            continue;
        }
        s_mods[s_mod_count++] = fresh[i];
    }
    publish_rows(fresh, row_n);
    free(fresh);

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

int mod_catalog_row_count(void)
{
    int n;

    rows_lock();
    n = s_row_count;
    rows_unlock();
    return n;
}

int mod_catalog_row(int index, ModCatalogRow *out)
{
    if (out == NULL)
        return -1;
    rows_lock();
    if (index < 0 || index >= s_row_count) {
        rows_unlock();
        return -1;
    }
    entry_to_row(&s_rows[index], out);
    rows_unlock();
    return 0;
}

const char *mod_catalog_dir(void)
{
    return s_mods_dir;
}

int mod_catalog_refresh_rows(const char *mods_dir)
{
    const char *dir;
    mod_entry *fresh;
    const char *order[32];
    int order_count;
    int row_n;

    if (mods_dir != NULL && mods_dir[0] != '\0') {
        if (s_mods_dir[0] == '\0')
            snprintf(s_mods_dir, sizeof s_mods_dir, "%s", mods_dir);
        dir = mods_dir;
    } else {
        dir = s_mods_dir;
    }
    if (dir[0] == '\0')
        return -1;

    order_count = load_order_file((char *)dir, order, 32);
    if (order_count < 0)
        return -1;
    fresh = calloc((size_t)MOD_MAX, sizeof *fresh);
    if (fresh == NULL) {
        free_order(order, order_count);
        return -1;
    }
    row_n = read_mod_dir(dir, fresh, MOD_MAX);
    if (row_n < 0) {
        free(fresh);
        free_order(order, order_count);
        return -1;
    }
    sort_entries(fresh, row_n, order, order_count);
    publish_rows(fresh, row_n);
    free(fresh);
    free_order(order, order_count);
    return 0;
}
