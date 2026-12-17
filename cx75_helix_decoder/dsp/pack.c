#include "pack.h"

#define MAX_MAGNITUDE	16383
#define PART_WORDS		16

int dsp_find_exponent(const int32_t *values, int count) {
	int whole = count & ~3;
	uint32_t bits = whole ? dsp_collect_bits(values, whole) : 0;
	for (int i = whole; i < count; i++)
		bits |= values[i] ^ (values[i] >> 31);
	int exponent = 0;
	while ((bits >> exponent) > MAX_MAGNITUDE)
		exponent++;
	return exponent;
}

static int32_t saturate16(int32_t value) {
	if (value > INT16_MAX)
		return INT16_MAX;
	return value < INT16_MIN ? INT16_MIN : value;
}

void dsp_pack_saturated_words(volatile uint32_t *dst, const int32_t *src, uint32_t words, uint32_t shift) {
	int32_t rounding = 1 << (shift - 1);
	uint32_t part;
	for (uint32_t done = 0; done < words; done += part) {
		const int32_t *values = src + 2 * done;
		part = words - done < PART_WORDS ? words - done : PART_WORDS;
		uint32_t magnitude = (dsp_collect_bits(values, 2 * part) + rounding) >> shift;
		if (magnitude <= INT16_MAX) {
			dsp_pack_words(dst + done, values, part, shift);
			continue;
		}
		for (uint32_t i = 0; i < part; i++) {
			int32_t low = saturate16((values[2 * i] + rounding) >> shift);
			int32_t high = saturate16((values[2 * i + 1] + rounding) >> shift);
			dst[done + i] = (uint16_t) low | ((uint32_t) high << 16);
		}
	}
}
