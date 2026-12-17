#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The DSP dequantizes: sign(q) * |q|^(4/3) * 2^(gain / 4). The ARM finds the block exponent that keeps the results in
 * 16 bits. */

#define DSP_MAX_QUANTIZED	255

/* sign(q) * |q|^(4/3) in Q19 for q = -255..255, also the table of the MP3 and AAC codecs (32 bits, low word first) */
extern const int32_t dsp_pow43[2 * DSP_MAX_QUANTIZED + 1];

/* 2^(n / 4) and 2^(-n / 4) in Q14 */
extern const uint16_t dsp_root_up[4];
extern const uint16_t dsp_root_down[4];

/* Magnitude of one dequantized value for dsp_find_peak_exponent(); false when it needs more than integer_bits. */
bool dsp_dequantize_peak(uint32_t quantized, uint16_t factor, int shift, int integer_bits, uint64_t *peak);

/* smallest exponent that leaves one bit of headroom for mid + side */
int dsp_find_peak_exponent(uint64_t mid_peak, uint64_t side_peak);
