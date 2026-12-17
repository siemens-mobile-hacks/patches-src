#include <stddef.h>
#include <stdint.h>
#include "firmware.h"
#include "pcm.h"

/*
 * 8..48 kHz, 8/16 bit, mono/stereo linear PCM in the stock WAV player, extending the x65_PCM_Player patches
 * (ILYA_ZX, Dimadze, Маришка) from siemens-mobile-hacks/sieelf.
 * Each DSP request takes 0x140 16-bit samples. Linear PCM is played in stereo mode, 0xA0 interleaved L/R frames
 * per request with mono duplicated: in mono mode (TXCONF 0x714) rates above 8 kHz glitch at every request.
 * The DSP puts one sample into each I2S slot; 18-bit slots (stereo mode) take two FIFO words each.
 * I2S frame rate = 104 MHz * i2s_mul / (i2s_div * 32 * 4).
 */

#define PCM_DSP_BLOCK_FRAMES	0xA0

enum pcm_fill_mode {
	PCM_FILL_LINEAR,
	PCM_FILL_ALAW,
	PCM_FILL_ULAW,
};

struct pcm_wave_info {
	uint8_t unknown_00[0x2C];
	uint32_t channels;
	uint32_t sample_rate;
	uint32_t byte_rate;
	uint16_t block_align;
	uint16_t bits_per_sample;
};
_Static_assert(offsetof(struct pcm_wave_info, bits_per_sample) == 0x3A, "pcm_wave_info layout");

struct pcm_dsp_params {
	uint16_t unknown_00[6];
	uint16_t i2s_mul;
	uint16_t i2s_div;
	uint16_t unknown_10;
	uint16_t i2s_mode;
	uint16_t unknown_14;
};

struct pcm_player {
	uint8_t dac_rate_index;
	uint8_t unknown_01[2];
	uint8_t fill_mode;
	uint8_t unknown_04[0x10];
	const uint8_t *read_pos;
	uint8_t unknown_18[4];
	uint32_t samples_played;
	uint8_t unknown_20[4];
	uint32_t frame_size;
	uint32_t sample_rate;
	uint8_t unknown_2c[0x14];
	const struct pcm_wave_info *wave;
	uint8_t unknown_44[0x20];
	struct pcm_dsp_params *dsp_params;
};
_Static_assert(offsetof(struct pcm_player, dsp_params) == 0x64, "pcm_player layout");


#define pcm_player					(*(struct pcm_player *) ADDR_pcm_player)
#define pcm_player_set_dsp_params	((void (*)(void *request)) ADDR_pcm_player_set_dsp_params)
#define pcm_player_fill_alaw		((void (*)(int16_t *frame)) ADDR_pcm_player_fill_alaw)
#define pcm_player_fill_ulaw		((void (*)(int16_t *frame)) ADDR_pcm_player_fill_ulaw)

const struct pcm_rate pcm_rates[PCM_RATE_COUNT] = {
	{ 8000,  0x1010, 0x0659 },
	{ 11025, 0x11B9, 0x7EF4 },
	{ 12000, 0x1018, 0x0659 },
	{ 16000, 0x1020, 0x0659 },
	{ 22050, 0x11B9, 0x3F7A },
	{ 24000, 0x1030, 0x0659 },
	{ 32000, 0x1040, 0x0659 },
	{ 44100, 0x1372, 0x3F7A },
	{ 48000, 0x1060, 0x0659 },
};

int pcm_rate_find(uint32_t sample_rate) {
	for (int i = 0; i < PCM_RATE_COUNT; i++) {
		if (pcm_rates[i].sample_rate == sample_rate)
			return i;
	}
	return -1;
}

void pcm_player_set_dsp_params_any_rate(void *request) {
	pcm_player_set_dsp_params(request);

	const struct pcm_wave_info *wave = pcm_player.wave;
	if (pcm_player.fill_mode != PCM_FILL_LINEAR)
		return;
	if (wave->bits_per_sample != 8 && wave->bits_per_sample != 16)
		return;
	if (wave->channels != 1 && wave->channels != 2)
		return;

	int rate = pcm_rate_find(pcm_player.sample_rate);
	if (rate < 0)
		return;

	struct pcm_dsp_params *dsp = pcm_player.dsp_params;
	dsp->i2s_mul = pcm_rates[rate].i2s_mul;
	dsp->i2s_div = pcm_rates[rate].i2s_div;
	dsp->i2s_mode = PCM_I2S_MODE_STEREO;
	pcm_player.dac_rate_index = rate;
	pcm_player.frame_size = PCM_DSP_BLOCK_FRAMES * wave->channels * wave->bits_per_sample / 8;
}

static int16_t pcm_player_read_sample(int i) {
	if (pcm_player.wave->bits_per_sample == 16)
		return ((const int16_t *) pcm_player.read_pos)[i];
	return (pcm_player.read_pos[i] ^ 0x80) << 8;
}

static void pcm_player_copy_linear(int16_t *frame) {
	if (pcm_player.wave->channels == 2) {
		for (int i = 0; i < PCM_DSP_BLOCK_FRAMES * 2; i++)
			frame[i] = pcm_player_read_sample(i);
	} else {
		for (int i = 0; i < PCM_DSP_BLOCK_FRAMES; i++) {
			int16_t sample = pcm_player_read_sample(i);
			frame[i * 2] = sample;
			frame[i * 2 + 1] = sample;
		}
	}
}

void pcm_player_copy_frame(int16_t *frame) {
	switch (pcm_player.fill_mode) {
		case PCM_FILL_ALAW:
			pcm_player_fill_alaw(frame);
			break;

		case PCM_FILL_ULAW:
			pcm_player_fill_ulaw(frame);
			break;

		default:
			pcm_player_copy_linear(frame);
			break;
	}
	pcm_player.read_pos += pcm_player.frame_size;
	pcm_player.samples_played += pcm_player.frame_size;
}
