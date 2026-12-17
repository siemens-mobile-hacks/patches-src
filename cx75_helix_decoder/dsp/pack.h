#pragma once

#include <stdint.h>

/* 32-bit decoder values to pairs of 16-bit words, pack.S and pack.c. The number of 32-bit output words is a multiple of
 * 4. */

/* (src + rounding) >> shift, the results must fit 16 bits */
void dsp_pack_words(volatile uint32_t *dst, const int32_t *src, uint32_t words, uint32_t shift);
/* sign in bit 31 and magnitude to two's complement */
void dsp_pack_sign_magnitude_words(volatile uint32_t *dst, const int32_t *src, uint32_t words);
/* like dsp_pack_words() with saturation, shift > 0; fast where nothing saturates */
void dsp_pack_saturated_words(volatile uint32_t *dst, const int32_t *src, uint32_t words, uint32_t shift);

/* OR of value ^ (value >> 31): every value is in -(bits + 1)..bits. The number of values is a multiple of 4. */
uint32_t dsp_collect_bits(const int32_t *values, uint32_t count);
uint32_t dsp_find_max_magnitude(const int32_t *values, uint32_t count);

/* pairs of samples from the Shared RAM to every second sample from dst on, words is a multiple of 4 */
void dsp_read_interleaved(int16_t *dst, const volatile uint32_t *src, uint32_t words);

/* smallest shift that leaves one bit of headroom in 16 bits */
int dsp_find_exponent(const int32_t *values, int count);
