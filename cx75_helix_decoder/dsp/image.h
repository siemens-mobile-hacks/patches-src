#pragma once

#include <stdint.h>

/* DSP programs assembled by tools/build_dsp.py from asm/, once for every DSP mask ROM that the firmware supports. */

#define DSP_IMAGE_PARTS		4

struct dsp_program {
	uint16_t address;
	uint16_t words;
	const uint16_t *code;
};

struct dsp_image {
	uint32_t count;
	struct dsp_program parts[DSP_IMAGE_PARTS];
};

enum dsp_image_id {
	DSP_IMAGE_CORE,
	DSP_IMAGE_MP3,
	DSP_IMAGE_AAC,
	DSP_IMAGE_AAC_DEQUANT,
	DSP_IMAGE_SBR_SYNTHESIS,
	DSP_IMAGE_SBR_ANALYSIS,
	DSP_IMAGE_SBR_PACK,
	DSP_IMAGE_SBR_PATCH,
	DSP_IMAGE_SBR_GAIN,
	DSP_IMAGE_QMF,
	DSP_IMAGE_COUNT,
};

extern const struct dsp_image dsp_images_0602[DSP_IMAGE_COUNT];
extern const struct dsp_image dsp_images_0605[DSP_IMAGE_COUNT];
