#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "firmware.h"
#include "mp3dec.h"
#include "aacdec.h"

#define SACC_CHUNK_SIZE			0x1000
#define SACC_INPUT_SIZE			(5 * SACC_CHUNK_SIZE)
#define SACC_PCM_FRAMES			8192
#define SACC_MAX_FRAME_FRAMES	2048

struct sacc_frame {
	int channels;
	int sample_rate;
	int frames;
};

enum sacc_decode_result {
	SACC_DECODE_FRAME,
	SACC_DECODE_SKIPPED,
	SACC_DECODE_NEED_DATA,
};

struct sacc_dsp;

struct sacc {
	struct sacc_dsp *dsp;			/* NULL = all the work on the ARM */
	HMP3Decoder mp3;
	HAACDecoder aac_decoder;
	bool aac;
	bool adif;
	bool input_started;
	bool input_end;
	bool decoder_done;
	bool chunk_requested;
	bool streaming;
	bool paused;
	bool output_finished;
	volatile bool decode_pending;
	volatile bool drained_pending;
	volatile bool dsp_step_pending;
	int rate;
	struct aud_hisr_slot *hisr_slot;
	volatile int16_t *dsp_buffer;
	uint32_t frames_reported;
	volatile uint32_t pcm_read;
	volatile uint32_t pcm_write;
	size_t input_pos;
	size_t input_size;
	uint8_t input[SACC_INPUT_SIZE];
	int16_t frame[SACC_MAX_FRAME_FRAMES * 2];
	int16_t pcm[SACC_PCM_FRAMES * 2] __attribute__((aligned(4)));
};

#define sacc_state					(*(struct sacc **) ADDR_sacc_soft_state)

/* one frame with the filter banks on the ARM */
enum sacc_decode_result sacc_decode_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer);
