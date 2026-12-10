/* Host-side grade for Proudi's Awesome FX preset.
 * The numbers are the ones in that SweetFX 2.0 Preview settings file.
 * This is not ReShade and it does not include SweetFX's shaders.
 * Pixels are SDL_PIXELFORMAT_RGB888 on a little-endian host: B, G, R, pad.
 */
#ifndef AWESOME_FX_GRADE_H
#define AWESOME_FX_GRADE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Tonemap and the smoothstep curve for one pixel. No sharpen. */
void efbb_awesome_fx_color(uint8_t b, uint8_t g, uint8_t r,
                           uint8_t *out_b, uint8_t *out_g, uint8_t *out_r);

/* Grade src into dst. Returns 1 when EFBB_AWESOME_FX is set and dst holds
 * the graded frame. Returns 0 when the grade is off; dst is then untouched.
 * src and dst must not alias. pitch is the byte stride of both. */
int efbb_awesome_fx_grade(uint8_t *dst, const uint8_t *src,
                          int width, int height, int pitch);

#ifdef __cplusplus
}
#endif

#endif
