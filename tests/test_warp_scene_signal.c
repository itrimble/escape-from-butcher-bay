/* Unit test for the level-switch scene signal's name handling.
 *
 * The guest names a map with the case the package file has on disc and with a
 * path prefix and a ".xw" extension; the host asks for it in the catalogue's
 * case. The request and the level the engine reports are matched on the
 * cleaned, lower-cased form, so that is what is tested here. */
#include "warp_hotkeys.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void check(int condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "FAIL %s\n", what);
        failures++;
    }
}

static void check_clean(const char *raw, const char *expected)
{
    char out[64];

    out[0] = '\0';
    check(efbb_warp_clean_map_name(raw, out, sizeof out) == 1, raw);
    check(strcmp(out, expected) == 0, raw);
    if (strcmp(out, expected) != 0)
        fprintf(stderr, "  got \"%s\" wanted \"%s\"\n", out, expected);
}

int main(void)
{
    char lower[64];

    /* The guest's own forms: with a path prefix, with the extension, both. */
    check_clean("worlds\\pa1_thedream.xw", "pa1_thedream");
    check_clean("Pa2_Courtyard", "Pa2_Courtyard");
    check_clean("worlds/Pa2_Courtyard.xw", "Pa2_Courtyard");
    check_clean("pa1_intro", "pa1_intro");

    /* Nothing usable left is not a name. */
    {
        char out[64];
        out[0] = 'x';
        check(efbb_warp_clean_map_name("", out, sizeof out) == 0, "empty name");
        check(out[0] == '\0', "empty name clears the buffer");
        check(efbb_warp_clean_map_name(NULL, out, sizeof out) == 0, "null name");
    }

    /* The two sides are compared without regard to case: the host asks for
     * "Pa1_Infirmary", the engine reports "pa1_infirmary". */
    efbb_warp_lower("Pa1_Infirmary", lower, sizeof lower);
    check(strcmp(lower, "pa1_infirmary") == 0, "lower case");
    efbb_warp_lower("", lower, sizeof lower);
    check(lower[0] == '\0', "lower case of empty");
    efbb_warp_lower(NULL, lower, sizeof lower);
    check(lower[0] == '\0', "lower case of null");

    /* A short buffer truncates rather than overflowing. */
    {
        char small[4];
        efbb_warp_lower("Pa2_Courtyard", small, sizeof small);
        check(strlen(small) == 3, "truncated lower case");
    }

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("warp scene signal: all checks passed\n");
    return 0;
}
