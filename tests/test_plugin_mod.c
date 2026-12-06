/* Test plugin: registers one hook of each kind and exercises the API. */
#include "efbb_mod_api.h"

#include <string.h>

static const EfbbModApi *s_api;

static void before_hook(void)
{
    s_api->log(0, "dispatch before");
}

static void replace_hook(void)
{
    s_api->log(0, "dispatch replace");
}

static void after_hook(void)
{
    s_api->log(0, "dispatch after");
}

int efbb_mod_init(const EfbbModApi *api, const char *mod_dir)
{
    (void)mod_dir;
    if (api == NULL || api->api_version != EFBB_MOD_API_VERSION)
        return -1;
    s_api = api;
    if (api->register_hook("test-plugin", "test.before",
                           EFBB_HOOK_BEFORE, before_hook, 0) != 0)
        return -1;
    if (api->register_hook("test-plugin", "test.replace",
                           EFBB_HOOK_REPLACE, replace_hook, 0) != 0)
        return -1;
    if (api->register_hook("test-plugin", "test.after",
                           EFBB_HOOK_AFTER, after_hook, 0) != 0)
        return -1;
    api->log(0, "init");
    return 0;
}

void efbb_mod_shutdown(void)
{
    if (s_api != NULL)
        s_api->log(0, "shutdown");
    s_api = NULL;
}
