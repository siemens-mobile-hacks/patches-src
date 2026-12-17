#pragma once

#include <stdint.h>

#define PCM_I2S_MODE_STEREO		0x0294
#define PCM_RATE_COUNT			9

struct pcm_rate {
	uint32_t sample_rate;
	uint16_t i2s_mul;
	uint16_t i2s_div;
};

/* Index = PMIC DAC sample rate code and SDD SACC sample rate index. */
extern const struct pcm_rate pcm_rates[PCM_RATE_COUNT];

int pcm_rate_find(uint32_t sample_rate);
