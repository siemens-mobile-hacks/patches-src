#include "pack.h"

#define MAX_MAGNITUDE	16383

int dsp_find_exponent(const int32_t *values, int count) {
	int32_t mask = 0;
	for (int i = 0; i < count; i++)
		mask |= values[i] < 0 ? -values[i] : values[i];
	int exponent = 0;
	while ((mask >> exponent) > MAX_MAGNITUDE)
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
	for (uint32_t i = 0; i < words; i++) {
		int32_t low = saturate16((src[2 * i] + rounding) >> shift);
		int32_t high = saturate16((src[2 * i + 1] + rounding) >> shift);
		dst[i] = (uint16_t) low | ((uint32_t) high << 16);
	}
}
