/* Unit test for the level-switch scene signal's name handling.
 *
 * The guest names a map with the case the package file has on disc and with a
 * path prefix and a ".xw" extension; the host asks for it in the catalogue's
 * case. The request and the level the engine reports are matched on the
 * cleaned, lower-cased form, so that is what is tested here. */
#include "nv2a_metal_frame_marker.h"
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

    /* Same-level: case, path and extension do not make a different level.
     * An empty name matches nothing, including another empty name. */
    check(efbb_warp_same_level("Pa2_Rail", "pa2_rail") == 1, "same level case");
    check(efbb_warp_same_level("worlds\\Pa2_Rail.xw", "Pa2_Rail") == 1, "same level path");
    check(efbb_warp_same_level("I1_Abbott", "Pa2_Rail") == 0, "different level");
    check(efbb_warp_same_level("", "Pa2_Rail") == 0, "empty engine level");
    check(efbb_warp_same_level("Pa2_Rail", "") == 0, "empty requested level");
    check(efbb_warp_same_level("", "") == 0, "empty does not match empty");
    check(efbb_warp_same_level(NULL, "Pa2_Rail") == 0, "null engine level");
    check(efbb_warp_same_level("Pa2_Rail", NULL) == 0, "null requested level");

    /* The verdict is the stamp's identity. post_ready_frames is a presenter
     * overlay and is not an argument here. */
    check(efbb_scene_identity_ok(1, 1, 0, "Pa2_Rail", "pa2_rail") == 1, "identity ok");
    check(efbb_scene_identity_ok(1, 1, 0, "worlds\\Pa2_Rail.xw", "Pa2_Rail") == 1,
          "identity path");
    check(efbb_scene_identity_ok(1, 1, 1, "Pa2_Rail", "Pa2_Rail") == 0, "load open");
    check(efbb_scene_identity_ok(0, 1, 0, "Pa2_Rail", "Pa2_Rail") == 0, "not ready");
    check(efbb_scene_identity_ok(1, 0, 0, "Pa2_Rail", "Pa2_Rail") == 0, "not valid");
    check(efbb_scene_identity_ok(1, 1, 0, "I1_Abbott", "Pa2_Rail") == 0, "identity mismatch");
    check(efbb_scene_identity_ok(1, 1, 0, "", "Pa2_Rail") == 0, "identity empty");

    /* Fixed little-endian vector for Pa2_Rail, request 3, two presented
     * frames after ready, guest frame 1948. Python decodes the same bytes. */
    {
        static const uint8_t k_pa2_rail[EFBB_SCENE_STAMP_BYTES] = {
            'S', 'C', 'I', 'D', 1, 1, 1, 0,
            0, 0, 0, 0,
            3, 0, 0, 0,
            2, 0, 0, 0,
            0x9c, 0x07, 0, 0, 0, 0, 0, 0,
            'P', 'a', '2', '_', 'R', 'a', 'i', 'l', 0,
        };
        EfbbSceneStampFields in, out;
        uint8_t encoded[EFBB_SCENE_STAMP_BYTES];

        memset(&in, 0, sizeof in);
        in.ready = 1;
        in.valid = 1;
        in.load_refcount = 0;
        in.request_id = 3;
        in.post_ready_frames = 2;
        in.guest_frame = 1948;
        memcpy(in.level, "Pa2_Rail", 9);
        check(efbb_scene_stamp_encode(encoded, &in) == 1, "encode rail");
        check(memcmp(encoded, k_pa2_rail, sizeof k_pa2_rail) == 0, "fixed vector");
        check(efbb_scene_stamp_decode(k_pa2_rail, sizeof k_pa2_rail, &out) == 1, "decode rail");
        check(out.ready == 1 && out.valid == 1, "decoded flags");
        check(out.load_refcount == 0, "decoded load");
        check(out.request_id == 3, "decoded request");
        check(out.post_ready_frames == 2, "decoded post");
        check(out.guest_frame == 1948, "decoded frame");
        check(strcmp(out.level, "Pa2_Rail") == 0, "decoded level");
        check(efbb_scene_stamp_decode(k_pa2_rail, sizeof k_pa2_rail - 1, &out) == 0,
              "short stamp");
        encoded[0] = 'X';
        check(efbb_scene_stamp_decode(encoded, sizeof encoded, &out) == 0, "bad magic");
    }

    /* A name with no room for a NUL is invalid, not a truncated match. */
    {
        EfbbSceneStampFields over, back;
        uint8_t raw[EFBB_SCENE_STAMP_BYTES];

        memset(&over, 0, sizeof over);
        memset(over.level, 'A', sizeof over.level);
        over.ready = 1;
        over.valid = 1;
        over.request_id = 9;
        check(efbb_scene_stamp_encode(raw, &over) == 1, "encode overflow");
        check(raw[5] == 0 && raw[6] == 0, "overflow clears ready and valid");
        check(raw[28] == 0, "overflow writes no name");
        check(efbb_scene_stamp_decode(raw, sizeof raw, &back) == 1, "overflow decodes");
        check(back.ready == 0 && back.valid == 0 && back.level[0] == '\0',
              "overflow is not a level");
        check(back.request_id == 9, "overflow keeps the request id");
    }

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("warp scene signal: all checks passed\n");
    return 0;
}
