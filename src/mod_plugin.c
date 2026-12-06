/* dlopen loader for shared-object code mods.  The game passes one EfbbModApi
 * to every plugin, so a plugin never links a game symbol. */
#include "mod_plugin.h"

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MOD_PLUGIN_MAX 32

typedef struct {
    void *handle;
    char name[96];
    void (*shutdown)(void);
} loaded_plugin;

static loaded_plugin s_plugins[MOD_PLUGIN_MAX];
static int s_plugin_count;

static const char *plugin_suffix(void)
{
#if defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

static int plugin_name_ok(const char *plugin)
{
    if (plugin == NULL || plugin[0] == '\0')
        return 0;
    if (strchr(plugin, '/') != NULL || strchr(plugin, '\\') != NULL)
        return 0;
    if (strstr(plugin, "..") != NULL)
        return 0;
    return strlen(plugin) < 80u;
}

static int path_inside(const char *base, const char *path)
{
    size_t n = strlen(base);

    if (n == 0 || strncmp(path, base, n) != 0)
        return 0;
    return path[n] == '/' || path[n] == '\0';
}

static void plugin_log_failure(const char *mod_name, const char *detail)
{
    fprintf(stderr, "[PLUGIN] failed to load %s: %s\n",
            mod_name != NULL ? mod_name : "?",
            detail != NULL ? detail : "unknown error");
    fflush(stderr);
}

static int load_one(const char *mod_dir, const char *plugin,
                    const char *mod_name, const EfbbModApi *api)
{
    char path[PATH_MAX];
    char base[PATH_MAX];
    char resolved[PATH_MAX];
    char *resolved_base;
    void *handle;
    void *sym;
    int (*init)(const EfbbModApi *, const char *) = NULL;
    void (*shutdown_fn)(void) = NULL;
    const char *suffix = plugin_suffix();

    if (mod_dir == NULL || api == NULL || !plugin_name_ok(plugin)) {
        plugin_log_failure(mod_name, "invalid plugin name");
        return -1;
    }
    if (strstr(plugin, ".dylib") == NULL && strstr(plugin, ".so") == NULL
        && strchr(plugin, '.') == NULL) {
        if (snprintf(path, sizeof path, "%s/%s%s", mod_dir, plugin,
                     suffix) >= (int)sizeof path) {
            plugin_log_failure(mod_name, "plugin path too long");
            return -1;
        }
    } else if (snprintf(path, sizeof path, "%s/%s", mod_dir, plugin)
               >= (int)sizeof path) {
        plugin_log_failure(mod_name, "plugin path too long");
        return -1;
    }
    resolved_base = realpath(mod_dir, base);
    if (resolved_base == NULL || realpath(path, resolved) == NULL) {
        plugin_log_failure(mod_name, strerror(errno));
        return -1;
    }
    if (!path_inside(base, resolved)) {
        plugin_log_failure(mod_name, "path escapes the mod folder");
        return -1;
    }
    handle = dlopen(resolved, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) {
        plugin_log_failure(mod_name, dlerror());
        return -1;
    }
    sym = dlsym(handle, "efbb_mod_init");
    if (sym == NULL) {
        plugin_log_failure(mod_name, "missing efbb_mod_init");
        dlclose(handle);
        return -1;
    }
    memcpy(&init, &sym, sizeof init);
    sym = dlsym(handle, "efbb_mod_shutdown");
    if (sym != NULL)
        memcpy(&shutdown_fn, &sym, sizeof shutdown_fn);

    if (api->api_version != EFBB_MOD_API_VERSION) {
        plugin_log_failure(mod_name, "ABI version mismatch");
        dlclose(handle);
        return -1;
    }
    if (init(api, mod_dir) != 0) {
        plugin_log_failure(mod_name, "efbb_mod_init failed");
        dlclose(handle);
        return -1;
    }
    s_plugins[s_plugin_count].handle = handle;
    s_plugins[s_plugin_count].shutdown = shutdown_fn;
    snprintf(s_plugins[s_plugin_count].name,
             sizeof s_plugins[s_plugin_count].name, "%s",
             mod_name != NULL ? mod_name : plugin);
    s_plugin_count++;
    fprintf(stderr, "[PLUGIN] loaded %s\n",
            mod_name != NULL ? mod_name : plugin);
    fflush(stderr);
    return 0;
}

int mod_plugin_load(const char *mod_dir, const char *plugin,
                    const char *mod_name, const EfbbModApi *api, int force)
{
    int i;

    if (plugin == NULL || plugin[0] == '\0')
        return 0;
    for (i = 0; i < s_plugin_count; i++) {
        if (mod_name != NULL
            && strcmp(s_plugins[i].name, mod_name) == 0) {
            /* Reloading would leave the old plugin's hook callbacks in the
             * registry after dlclose.  Keep the loaded copy; a fresh process
             * is the only safe reload until hooks can be unregistered. */
            plugin_log_failure(mod_name, force
                ? "already loaded (restart to reload)" : "already loaded");
            return -1;
        }
    }
    if (s_plugin_count >= MOD_PLUGIN_MAX) {
        plugin_log_failure(mod_name, "too many plugins");
        return -1;
    }
    return load_one(mod_dir, plugin, mod_name, api);
}

void mod_plugin_unload_all(void)
{
    int i;

    for (i = s_plugin_count - 1; i >= 0; i--) {
        if (s_plugins[i].shutdown != NULL)
            s_plugins[i].shutdown();
        if (s_plugins[i].handle != NULL)
            dlclose(s_plugins[i].handle);
    }
    s_plugin_count = 0;
    memset(s_plugins, 0, sizeof s_plugins);
}

int mod_plugin_count(void)
{
    return s_plugin_count;
}
