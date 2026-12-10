/* Proudi's Awesome FX, reduced to the published numbers that change the
 * picture without a full-screen blur or a third-party antialias shader.
 *
 * From SweetFX_settings.txt (SweetFX 2.0 Preview, CeeJay.dk; the preset is
 * Proudi's, the injector was ReShade by Crosire):
 *
 *   Tonemap  Saturation -0.20, Defog 0.100, FogColor (0.10, 0.10, 0.00)
 *            Gamma 1, Exposure 0, Bleach 0, so those three do nothing
 *   Curves   mode 2 (luma and chroma), contrast 0.15, formula 3 (smoothstep)
 *   Sharpen  strength 0.85, clamp 0.035, pattern 2, offset bias 1
 *   LiftGammaGain is 1,1,1 on every channel, so it is a no-op
 *
 * SMAA, bloom, the HDR blur and the curtain transition are not applied.
 * The desk draws the color change with efbb_awesome_fx_color. The frame
 * grade runs only when EFBB_AWESOME_FX is set, which the plugin does at
 * load. The plate is drawn later, so it is not graded.
 */
#include "awesome_fx_grade.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float clampf(float v)
{
    if (v < 0.0f)
        return 0.0f;
    if (v > 1.0f)
        return 1.0f;
    return v;
}

static float luma_of(float r, float g, float b)
{
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

static void grade_rgb(float *r, float *g, float *b)
{
    float y;
    float c;
    float s;

    /* Defog 0.100 * FogColor (0.10, 0.10, 0.00). */
    *r = clampf(*r - 0.01f);
    *g = clampf(*g - 0.01f);
    y = luma_of(*r, *g, *b);
    /* Saturation -0.20 keeps 80% of the distance from luma. */
    *r = y + (*r - y) * 0.80f;
    *g = y + (*g - y) * 0.80f;
    *b = y + (*b - y) * 0.80f;
    *r = clampf(*r);
    *g = clampf(*g);
    *b = clampf(*b);
    c = *r;
    s = c * c * (3.0f - 2.0f * c);
    *r = clampf(c + (s - c) * 0.15f);
    c = *g;
    s = c * c * (3.0f - 2.0f * c);
    *g = clampf(c + (s - c) * 0.15f);
    c = *b;
    s = c * c * (3.0f - 2.0f * c);
    *b = clampf(c + (s - c) * 0.15f);
}

static uint8_t to_byte(float v)
{
    int n = (int)(v * 255.0f + 0.5f);

    if (n < 0)
        return 0;
    if (n > 255)
        return 255;
    return (uint8_t)n;
}

void efbb_awesome_fx_color(uint8_t b, uint8_t g, uint8_t r,
                           uint8_t *out_b, uint8_t *out_g, uint8_t *out_r)
{
    float rf = (float)r / 255.0f;
    float gf = (float)g / 255.0f;
    float bf = (float)b / 255.0f;

    grade_rgb(&rf, &gf, &bf);
    if (out_b)
        *out_b = to_byte(bf);
    if (out_g)
        *out_g = to_byte(gf);
    if (out_r)
        *out_r = to_byte(rf);
}

static int grade_wanted(void)
{
    const char *env = getenv("EFBB_AWESOME_FX");

    return env != NULL && env[0] != '\0' && strcmp(env, "0") != 0;
}

int efbb_awesome_fx_grade(uint8_t *dst, const uint8_t *src,
                          int width, int height, int pitch)
{
    static uint8_t *graded;
    static size_t graded_cap;
    static int logged;
    size_t need;
    int y;
    int x;

    if (!grade_wanted() || dst == NULL || src == NULL)
        return 0;
    if (width < 2 || height < 2 || pitch < width * 4)
        return 0;
    need = (size_t)height * (size_t)pitch;
    if (graded_cap < need) {
        uint8_t *nb = (uint8_t *)realloc(graded, need);

        if (nb == NULL)
            return 0;
        graded = nb;
        graded_cap = need;
    }
    if (!logged) {
        logged = 1;
        fprintf(stderr,
                "[MODS] awesome-fx: sat -0.20, defog 0.10, curve 0.15, "
                "sharpen 0.85 clamp 0.035. SMAA, bloom and HDR are not applied\n");
    }
    for (y = 0; y < height; y++) {
        const uint8_t *srow = src + (size_t)y * (size_t)pitch;
        uint8_t *drow = graded + (size_t)y * (size_t)pitch;

        for (x = 0; x < width; x++) {
            float rf = (float)srow[x * 4 + 2] / 255.0f;
            float gf = (float)srow[x * 4 + 1] / 255.0f;
            float bf = (float)srow[x * 4 + 0] / 255.0f;

            grade_rgb(&rf, &gf, &bf);
            drow[x * 4 + 0] = to_byte(bf);
            drow[x * 4 + 1] = to_byte(gf);
            drow[x * 4 + 2] = to_byte(rf);
            drow[x * 4 + 3] = srow[x * 4 + 3];
        }
    }
    for (y = 0; y < height; y++) {
        const uint8_t *crow = graded + (size_t)y * (size_t)pitch;
        uint8_t *orow = dst + (size_t)y * (size_t)pitch;

        for (x = 0; x < width; x++) {
            float add = 0.0f;

            if (x > 0 && y > 0 && x + 1 < width && y + 1 < height) {
                const uint8_t *nrow = graded + (size_t)(y - 1) * (size_t)pitch;
                const uint8_t *srow = graded + (size_t)(y + 1) * (size_t)pitch;
                float ly;
                float around;
                float d;

                ly = luma_of((float)crow[x * 4 + 2] / 255.0f,
                             (float)crow[x * 4 + 1] / 255.0f,
                             (float)crow[x * 4 + 0] / 255.0f);
                around = luma_of((float)nrow[x * 4 + 2] / 255.0f,
                                 (float)nrow[x * 4 + 1] / 255.0f,
                                 (float)nrow[x * 4 + 0] / 255.0f);
                around += luma_of((float)srow[x * 4 + 2] / 255.0f,
                                  (float)srow[x * 4 + 1] / 255.0f,
                                  (float)srow[x * 4 + 0] / 255.0f);
                around += luma_of((float)crow[(x - 1) * 4 + 2] / 255.0f,
                                  (float)crow[(x - 1) * 4 + 1] / 255.0f,
                                  (float)crow[(x - 1) * 4 + 0] / 255.0f);
                around += luma_of((float)crow[(x + 1) * 4 + 2] / 255.0f,
                                  (float)crow[(x + 1) * 4 + 1] / 255.0f,
                                  (float)crow[(x + 1) * 4 + 0] / 255.0f);
                around *= 0.25f;
                d = ly - around;
                /* sharp_clamp 0.035, then sharp_strength 0.85. */
                if (d > 0.035f)
                    d = 0.035f;
                if (d < -0.035f)
                    d = -0.035f;
                add = d * 0.85f;
            }
            orow[x * 4 + 0] = to_byte(clampf((float)crow[x * 4 + 0] / 255.0f + add));
            orow[x * 4 + 1] = to_byte(clampf((float)crow[x * 4 + 1] / 255.0f + add));
            orow[x * 4 + 2] = to_byte(clampf((float)crow[x * 4 + 2] / 255.0f + add));
            orow[x * 4 + 3] = crow[x * 4 + 3];
        }
    }
    return 1;
}
