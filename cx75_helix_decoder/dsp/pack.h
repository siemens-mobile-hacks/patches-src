#pragma once

#include <stdint.h>

/* 32-bit decoder values to pairs of 16-bit words, pack.S and pack.c. The number of 32-bit output words is a multiple of
 * 4. */

/* (src + rounding) >> shift, the results must fit 16 bits */
void dsp_pack_words(volatile uint32_t *dst, const int32_t *src, uint32_t words, uint32_t shift);
/* sign in bit 31 and magnitude to two's complement */
void dsp_pack_sign_magnitude_words(volatile uint32_t *dst, const int32_t *src, uint32_t words);
/* like dsp_pack_words() with saturation, shift > 0 */
void dsp_pack_saturated_words(volatile uint32_t *dst, const int32_t *src, uint32_t words, uint32_t shift);

/* smallest shift that leaves one bit of headroom in 16 bits */
int dsp_find_exponent(const int32_t *values, int count);
