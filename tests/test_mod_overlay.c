/* Tests for the mod overlay resolver. Build and run:
 *   cc -Wall -Wextra -o /tmp/test_mod_overlay \
 *      src/mod_overlay.c tests/test_mod_overlay.c && /tmp/test_mod_overlay
 */
#include "../src/mod_overlay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond, what) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", what); failures++; } \
} while (0)

static void touch(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f) { fputs("x", f); fclose(f); }
}

int main(void)
{
    char root[] = "/tmp/mod-overlay-test-XXXXXX";
    char out[2048], key[256];
    char nested[2048];

    if (mkdtemp(root) == NULL) { perror("mkdtemp"); return 2; }
    snprintf(nested, sizeof nested, "%s/data", root);
    mkdir(nested, 0700);
    snprintf(nested, sizeof nested, "%s/data/0_files", root);
    mkdir(nested, 0700);
    snprintf(nested, sizeof nested, "%s/data/0_files/level.xrg", root);
    touch(nested);

    /* Disabled until a root is set. */
    CHECK(mod_overlay_enabled() == 0, "disabled by default");
    CHECK(mod_overlay_resolve("data\\0_Files\\level.xrg", out, sizeof out) == 0,
          "no resolution while disabled");

    CHECK(mod_overlay_init(root) == 0, "init");
    CHECK(mod_overlay_enabled() == 1, "enabled after init");

    /* Case folding and separators. */
    CHECK(mod_overlay_key("DATA\\0_Files\\level.XRG", key, sizeof key) == 0, "key");
    CHECK(strcmp(key, "data/0_files/level.xrg") == 0, "key is folded and slashed");
    CHECK(mod_overlay_key("a//b", key, sizeof key) == 0 && strcmp(key, "a/b") == 0,
          "repeated separators collapse");

    /* Resolution of an existing file, and a miss. */
    CHECK(mod_overlay_resolve("data\\0_Files\\level.xrg", out, sizeof out) == 1, "hit");
    CHECK(strstr(out, "/data/0_files/level.xrg") != NULL, "path joins the root");
    CHECK(mod_overlay_resolve("data\\0_Files\\absent.xrg", out, sizeof out) == 0, "miss");

    /* Escapes and absolutes are refused. */
    CHECK(mod_overlay_key("../secret", key, sizeof key) == -1, "parent refused");
    CHECK(mod_overlay_key("a/../../x", key, sizeof key) == -1, "nested parent refused");
    CHECK(mod_overlay_key("/abs", key, sizeof key) == -1, "absolute refused");
    CHECK(mod_overlay_key("d:\\x", key, sizeof key) == -1, "drive refused");
    CHECK(mod_overlay_key(".", key, sizeof key) == -1, "dot refused");
    CHECK(mod_overlay_resolve("..\\..\\etc\\passwd", out, sizeof out) == 0, "escape not resolved");

    printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
