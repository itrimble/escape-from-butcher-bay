/* Standalone tests for the mod code-hook registry.
 *
 * Build and run without the guest runtime:
 *   cc -std=c11 -Wall -Wextra -I src -o /tmp/test_recomp_hook \
 *      src/recomp_hook.c tests/test_recomp_hook.c && /tmp/test_recomp_hook
 */
#include "../src/recomp_hook.h"

#include <stdio.h>
#include <string.h>

static int failures;
static char order[128];
static int order_len;

#define CHECK(cond, what) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", what); failures++; } \
} while (0)

static void note(char c)
{
    if (order_len + 1 < (int)sizeof order) {
        order[order_len++] = c;
        order[order_len] = '\0';
    }
}

static void expect(const char *want, const char *what)
{
    CHECK(strcmp(order, want) == 0, what);
    if (strcmp(order, want) != 0)
        fprintf(stderr, "  want \"%s\", got \"%s\"\n", want, order);
    order[0] = '\0';
    order_len = 0;
}

static void before_one(void) { note('B'); }
static void before_two(void) { note('b'); }
static void after_one(void)  { note('A'); }
static void after_two(void)  { note('a'); }
static void replace_one(void) { note('R'); }
static void replace_two(void) { note('S'); }
static void original(void)   { note('O'); }

static uint32_t expected_va;
static void check_current_va(void)
{
    note(recomp_hook_current_va() == expected_va ? 'V' : 'x');
}

static recomp_hook_fn resolve_stub(uint32_t va)
{
    (void)va;
    return original;
}

int main(void)
{
    uint32_t va = 0;
    char name[96];
    recomp_hook_fn tramp;
    const uint32_t camera = 0x00188870u;
    const uint32_t slot = 0x0022A530u;

    recomp_hook_reset();
    recomp_hook_set_original_resolver(resolve_stub);

    /* Empty registry is the zero-overhead path. */
    CHECK(g_recomp_hook_count == 0, "starts empty");
    CHECK(recomp_hook_lookup(camera) == NULL, "no trampoline when empty");
    CHECK(recomp_hook_call_original(slot) == 1, "original resolver is reachable");
    expect("O", "the original resolver runs the unhooked function");

    /* Invalid registrations change nothing. */
    CHECK(recomp_hook_register(0, RECOMP_HOOK_BEFORE, before_one, "t", 0)
          == RECOMP_HOOK_ERR_ARG, "zero VA refused");
    CHECK(recomp_hook_register(slot, 9, before_one, "t", 0)
          == RECOMP_HOOK_ERR_ARG, "unknown kind refused");
    CHECK(recomp_hook_register(slot, RECOMP_HOOK_BEFORE, NULL, "t", 0)
          == RECOMP_HOOK_ERR_ARG, "null hook refused");
    CHECK(g_recomp_hook_count == 0, "refusals do not allocate a slot");

    /* before/after dispatch, in registration order around the original. */
    CHECK(recomp_hook_register(slot, RECOMP_HOOK_BEFORE, before_one, "base", 0)
          == RECOMP_HOOK_OK, "register before");
    CHECK(recomp_hook_register(slot, RECOMP_HOOK_AFTER, after_one, "base", 0)
          == RECOMP_HOOK_OK, "register after");
    tramp = recomp_hook_lookup(slot);
    CHECK(tramp != NULL, "trampoline appears");
    CHECK(g_recomp_hook_count == 1, "one hooked address");
    tramp();
    expect("BOA", "before, original, after");

    CHECK(recomp_hook_register(slot, RECOMP_HOOK_BEFORE, before_two, "extra", 0)
          == RECOMP_HOOK_OK, "second before");
    CHECK(recomp_hook_register(slot, RECOMP_HOOK_AFTER, after_two, "extra", 0)
          == RECOMP_HOOK_OK, "second after");
    tramp();
    expect("BbOAa", "several before/after hooks keep load order");

    expected_va = slot;
    CHECK(recomp_hook_register(slot, RECOMP_HOOK_BEFORE, check_current_va,
                               "extra", 0) == RECOMP_HOOK_OK, "current VA hook");
    tramp();
    expect("BbVOAa", "the running VA is visible to the hook");

    /* replace substitutes for the original. */
    CHECK(recomp_hook_register(camera, RECOMP_HOOK_REPLACE, replace_one,
                               "alpha", 0) == RECOMP_HOOK_OK, "first replace");
    tramp = recomp_hook_lookup(camera);
    CHECK(tramp != NULL, "replace trampoline");
    tramp();
    expect("R", "replace does not call the original");

    /* A second replace conflicts unless forced. */
    CHECK(recomp_hook_register(camera, RECOMP_HOOK_REPLACE, replace_two,
                               "beta", 0) == RECOMP_HOOK_ERR_CONFLICT,
          "unforced replace conflicts");
    tramp();
    expect("R", "the first replace survives a conflict");

    CHECK(recomp_hook_register(camera, RECOMP_HOOK_REPLACE, replace_two,
                               "beta", 1) == RECOMP_HOOK_OK,
          "force replaces");
    tramp();
    expect("S", "forced replace wins");

    /* before/after compose around a replacement. */
    CHECK(recomp_hook_register(camera, RECOMP_HOOK_BEFORE, before_one,
                               "alpha", 0) == RECOMP_HOOK_OK, "before replace");
    CHECK(recomp_hook_register(camera, RECOMP_HOOK_AFTER, after_one,
                               "alpha", 0) == RECOMP_HOOK_OK, "after replace");
    tramp();
    expect("BSA", "before and after run around a replace");

    /* Chaining to the unhooked implementation. */
    CHECK(recomp_hook_call_original(camera) == 1, "call_original succeeds");
    expect("O", "call_original reaches the original");

    /* Symbol names, class-style names and VAs all resolve. */
    CHECK(recomp_hook_resolve("cwclient_mod_render_get_camera", &va, name,
                              sizeof name) == RECOMP_HOOK_OK, "snake_case symbol");
    CHECK(va == camera, "symbol maps to its VA");
    CHECK(strcmp(name, "cwclient_mod_render_get_camera") == 0, "symbol name echoed");
    CHECK(recomp_hook_resolve("CWClient_Mod::Render_GetCamera", &va, name,
                              sizeof name) == RECOMP_HOOK_OK, "class-style symbol");
    CHECK(va == camera, "class-style symbol maps to the same VA");
    CHECK(recomp_hook_resolve("0x0022A530", &va, name, sizeof name) == RECOMP_HOOK_OK,
          "0x VA resolves");
    CHECK(va == slot, "0x VA value");
    CHECK(recomp_hook_resolve("va:0x00035D90", &va, name, sizeof name) == RECOMP_HOOK_OK,
          "va: prefix resolves");
    CHECK(recomp_hook_resolve("not_a_real_symbol_xyz", &va, name, sizeof name)
          == RECOMP_HOOK_ERR_SYMBOL, "unknown symbol refused");

    /* Named registration resolves and allocates the third slot. */
    CHECK(recomp_hook_register_named("present_retire_callback", RECOMP_HOOK_BEFORE,
                                     before_one, "named", 0) == RECOMP_HOOK_OK,
          "register by symbol");
    CHECK(g_recomp_hook_count == 3, "named registration allocates a slot");
    CHECK(recomp_hook_register_named("no_such_symbol_xyz", RECOMP_HOOK_BEFORE,
                                     before_one, "named", 0)
          == RECOMP_HOOK_ERR_SYMBOL, "unknown symbol registration refused");

    /* reset clears everything, including a forced replace. */
    recomp_hook_reset();
    CHECK(g_recomp_hook_count == 0, "reset clears the registry");
    CHECK(recomp_hook_lookup(camera) == NULL, "reset clears trampolines");

    printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK",
           failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
