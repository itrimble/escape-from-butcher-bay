#if !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif
/* Tests for the mod overlay resolver and the mod catalog. Build and run:
 *   /usr/bin/clang -Wall -Wextra -I src -o /tmp/test_mod_overlay \
 *      src/mod_overlay.c src/mod_catalog.c tests/test_mod_overlay.c \
 *      && /tmp/test_mod_overlay
 */
#include "../src/mod_overlay.h"
#include "../src/mod_catalog.h"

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

    /* Guest path mapping: D:\<rel> and Z:\FileCache\<rel> are the same asset. */
    CHECK(mod_overlay_guest_key("d:\\Content\\Fonts\\TEXT.XFC", key, sizeof key) == 0, "d: key");
    CHECK(strcmp(key, "content/fonts/text.xfc") == 0, "d: key value");
    CHECK(mod_overlay_guest_key("z:\\FileCache\\Content\\Fonts\\TEXT.XFC", key, sizeof key) == 0, "z: key");
    CHECK(strcmp(key, "content/fonts/text.xfc") == 0, "cache key equals the disc key");
    CHECK(mod_overlay_guest_key("u:\\Saves\\slot0.sav", key, sizeof key) == -1, "u: refused");
    CHECK(mod_overlay_guest_key("t:\\Data\\x.dat", key, sizeof key) == -1, "t: refused");
    CHECK(mod_overlay_guest_key("z:\\Other\\x.dat", key, sizeof key) == -1, "z: outside FileCache refused");

    /* A real overlay hit, then the write gate: only read-only opens move. */
    snprintf(nested, sizeof nested, "%s/content", root);
    mkdir(nested, 0700);
    snprintf(nested, sizeof nested, "%s/content/fonts", root);
    mkdir(nested, 0700);
    snprintf(nested, sizeof nested, "%s/content/fonts/text.xfc", root);
    touch(nested);

    {
        char host[1024];
        const unsigned access_read = 0x80000000u;
        const unsigned access_write = 0x40000000u;
        CHECK(mod_overlay_asset_path("d:\\Content\\Fonts\\TEXT.XFC", 1, 0, access_read,
                                     host, sizeof host) == 1, "read-only open served");
        CHECK(strstr(host, "/content/fonts/text.xfc") != NULL, "served from the overlay");
        CHECK(mod_overlay_asset_path("z:\\FileCache\\Content\\Fonts\\TEXT.XFC", 1, 0, access_read,
                                     host, sizeof host) == 1, "cached path served too");
        CHECK(mod_overlay_asset_path("d:\\Content\\Fonts\\TEXT.XFC", 1, 0, access_write,
                                     host, sizeof host) == 0, "write access not served");
        CHECK(mod_overlay_asset_path("d:\\Content\\Fonts\\TEXT.XFC", 4, 0, access_read,
                                     host, sizeof host) == 0, "overwrite disposition not served");
        CHECK(mod_overlay_asset_path("z:\\FileCache\\Content\\Fonts\\TEXT.XFC", 2, 0, access_read,
                                     host, sizeof host) == 0, "create disposition not served");
        CHECK(mod_overlay_asset_path("u:\\Saves\\slot0.sav", 1, 0, access_read,
                                     host, sizeof host) == 0, "save path never served");
        CHECK(mod_overlay_asset_path("d:\\Content\\Fonts\\TEXT.XFC", 1, 1, access_read,
                                     host, sizeof host) == 0, "directory open never served");
    }

    /* Multi-mod: two enabled mods, one disabled, one conflict. */
    {
        char mods[] = "/tmp/mod-mods-test-XXXXXX";
        char path[1200], host[1024];
        if (mkdtemp(mods) == NULL) { perror("mkdtemp mods"); return 2; }
        mkdir(mods, 0700);
        snprintf(path, sizeof path, "%s/alpha", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/alpha/files", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/alpha/files/content", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/alpha/mod.ini", mods);
        { FILE *f=fopen(path,"wb"); fputs("name = Alpha\npriority = 0\n", f); fclose(f); }
        snprintf(path, sizeof path, "%s/alpha/files/content/pb.xrg", mods); touch(path);

        snprintf(path, sizeof path, "%s/beta", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/beta/files", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/beta/files/content", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/beta/mod.ini", mods);
        { FILE *f=fopen(path,"wb"); fputs("name = Beta\npriority = 5\nforce = true\n", f); fclose(f); }
        snprintf(path, sizeof path, "%s/beta/files/content/pb.xrg", mods); touch(path);

        snprintf(path, sizeof path, "%s/off", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/off/mod.ini", mods);
        { FILE *f=fopen(path,"wb"); fputs("name = Off\nenabled = false\nversion = 2\n"
                                         "; see Off::Sample at 0x0000ABCD\n", f); fclose(f); }

        CHECK(mod_catalog_load(mods) == 0, "load mods");
        CHECK(mod_catalog_count() == 2, "disabled mod skipped");
        CHECK(mod_catalog_row_count() == 3, "rows keep the disabled mod");
        {
            int i, saw = 0;
            for (i = 0; i < mod_catalog_row_count(); i++) {
                ModCatalogRow row;
                CHECK(mod_catalog_row(i, &row) == 0, "row copy");
                if (strcmp(row.folder, "off") == 0) {
                    saw = 1;
                    CHECK(row.enabled == 0, "off row is disabled");
                    CHECK(strcmp(row.name, "Off") == 0, "off row name");
                    CHECK(strcmp(row.version, "2") == 0, "off row version");
                    CHECK(strcmp(row.hook_name, "Off::Sample") == 0, "off hook name");
                    CHECK(strcmp(row.hook_va, "0x0000ABCD") == 0, "off hook address");
                }
            }
            CHECK(saw == 1, "disabled row is listed");
        }
        CHECK(mod_overlay_resolve("content/pb.xrg", host, sizeof host) == 1, "conflict resolves");
        CHECK(strstr(host, "/beta/") != NULL, "higher priority wins the conflict");

        /* load_order.txt beats priority. */
        snprintf(path, sizeof path, "%s/load_order.txt", mods);
        { FILE *f=fopen(path,"wb"); fputs("alpha\nbeta\n", f); fclose(f); }
        CHECK(mod_catalog_load(mods) == 0, "reload with order");
        CHECK(mod_overlay_resolve("content/pb.xrg", host, sizeof host) == 1, "order resolves");
        CHECK(strstr(host, "/alpha/") != NULL, "load_order beats priority");

        /* A mod with no files/ folder keeps source beside assets. The source
         * is not a game file. */
        snprintf(path, sizeof path, "%s/gamma", mods); mkdir(path, 0700);
        snprintf(path, sizeof path, "%s/gamma/mod.ini", mods);
        { FILE *f=fopen(path,"wb"); fputs("name = Gamma\npriority = 1\n", f); fclose(f); }
        snprintf(path, sizeof path, "%s/gamma/note.c", mods); touch(path);
        snprintf(path, sizeof path, "%s/gamma/loose.xrg", mods); touch(path);
        CHECK(mod_catalog_load(mods) == 0, "reload with a loose mod");
        {
            int loose = mod_overlay_resolve("loose.xrg", host, sizeof host);
            printf("RESOLVE loose.xrg -> %d %s\n", loose, host);
            CHECK(loose == 1, "loose asset resolves");
            CHECK(strstr(host, "/gamma/loose.xrg") != NULL, "loose asset is gamma's");
            int src = mod_overlay_resolve("note.c", host, sizeof host);
            printf("RESOLVE note.c -> %d\n", src);
            CHECK(src == 0, "source is not an asset");
            int ini = mod_overlay_resolve("mod.ini", host, sizeof host);
            printf("RESOLVE mod.ini -> %d\n", ini);
            CHECK(ini == 0, "manifest is not an asset");
        }
    }

    printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
