/* mod_plugin: dlopen a real test plugin, check ABI and failure handling. */
#include "mod_plugin.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int s_reg_count;
static int s_reg_kind[8];
static EfbbHookFn s_reg_fn[8];
static int s_init_logged;
static int s_shutdown_logged;
static int s_before_logged;
static int s_replace_logged;
static int s_after_logged;
static int s_failures;

#define CHECK(cond, what) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", what); s_failures++; } \
} while (0)

static int fake_register(const char *mod_name, const char *target, int kind,
                         EfbbHookFn fn, int force)
{
    (void)mod_name; (void)force;
    if (s_reg_count >= 8 || target == NULL || fn == NULL)
        return -1;
    s_reg_kind[s_reg_count] = kind;
    s_reg_fn[s_reg_count] = fn;
    s_reg_count++;
    return 0;
}

static void fake_log(int level, const char *format, ...)
{
    char message[160];
    va_list ap;

    (void)level;
    va_start(ap, format);
    vsnprintf(message, sizeof message, format != NULL ? format : "", ap);
    va_end(ap);
    if (strcmp(message, "init") == 0) s_init_logged = 1;
    else if (strcmp(message, "shutdown") == 0) s_shutdown_logged = 1;
    else if (strcmp(message, "dispatch before") == 0) s_before_logged = 1;
    else if (strcmp(message, "dispatch replace") == 0) s_replace_logged = 1;
    else if (strcmp(message, "dispatch after") == 0) s_after_logged = 1;
}

static uint32_t fake_current_va(void) { return 0; }
static void fake_call_original(uint32_t va) { (void)va; }
static uint32_t fake_guest_esp(void) { return 0; }
static void *fake_guest_ram_base(void) { return NULL; }
static int fake_read_guest(uint32_t va, void *out, size_t size)
{
    (void)va; (void)out; (void)size;
    return 0;
}
static int fake_write_guest(uint32_t va, const void *src, size_t size)
{
    (void)va; (void)src; (void)size;
    return 0;
}
static uint32_t fake_resolve(const char *symbol) { (void)symbol; return 0; }

int main(void)
{
    EfbbModApi api;
    EfbbModApi bad;
    int rc;

    memset(&api, 0, sizeof api);
    api.api_version = EFBB_MOD_API_VERSION;
    api.register_hook = fake_register;
    api.resolve_symbol = fake_resolve;
    api.guest_ram_base = fake_guest_ram_base;
    api.read_guest = fake_read_guest;
    api.write_guest = fake_write_guest;
    api.guest_esp = fake_guest_esp;
    api.current_va = fake_current_va;
    api.call_original = fake_call_original;
    api.log = fake_log;

    rc = mod_plugin_load(TEST_PLUGIN_DIR, "test_plugin_mod", "test-plugin",
                         &api, 0);
    CHECK(rc == 0, "load test plugin");
    CHECK(s_reg_count == 3, "three hooks registered");
    CHECK(s_reg_kind[0] == EFBB_HOOK_BEFORE, "before kind");
    CHECK(s_reg_kind[1] == EFBB_HOOK_REPLACE, "replace kind");
    CHECK(s_reg_kind[2] == EFBB_HOOK_AFTER, "after kind");
    CHECK(s_init_logged == 1, "init ran");

    if (s_reg_count == 3) {
        s_reg_fn[0]();
        s_reg_fn[1]();
        s_reg_fn[2]();
    }
    CHECK(s_before_logged == 1, "before dispatch");
    CHECK(s_replace_logged == 1, "replace dispatch");
    CHECK(s_after_logged == 1, "after dispatch");

    mod_plugin_unload_all();
    CHECK(s_shutdown_logged == 1, "shutdown ran");

    /* ABI mismatch must be rejected before efbb_mod_init is called. */
    s_reg_count = 0;
    bad = api;
    bad.api_version = EFBB_MOD_API_VERSION + 1u;
    rc = mod_plugin_load(TEST_PLUGIN_DIR, "test_plugin_mod", "bad-abi",
                         &bad, 0);
    CHECK(rc != 0, "ABI mismatch rejected");
    CHECK(s_reg_count == 0, "ABI mismatch registered nothing");

    /* A shared object with no entry point is a clean load failure. */
    rc = mod_plugin_load(TEST_PLUGIN_DIR, "test_plugin_bad", "bad-symbol",
                         &api, 0);
    CHECK(rc != 0, "missing efbb_mod_init rejected");

    /* Traversal must never leave the mod folder. */
    rc = mod_plugin_load(TEST_PLUGIN_DIR, "../test_plugin_mod", "escape",
                         &api, 0);
    CHECK(rc != 0, "traversal rejected");

    if (s_failures == 0)
        printf("OK (0 failures)\n");
    return s_failures == 0 ? 0 : 1;
}
