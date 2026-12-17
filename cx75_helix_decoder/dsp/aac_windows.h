#pragma once

#include <stdint.h>

#define AAC_MAX_SEGMENTS	40
#define AAC_COUNTS			8

/* window segment of asm/aac.asm */
struct aac_segment {
	uint16_t samples;
	uint16_t input;			/* offset in AAC_WORK */
	uint16_t is_forward;
	uint16_t is_negative;
	uint16_t window;
	uint16_t window_step;
	uint16_t added;			/* samples to add, 0 = the output itself */
	uint16_t output;
};

enum aac_window_sequence {
	AAC_ONLY_LONG,
	AAC_LONG_START,
	AAC_EIGHT_SHORT,
	AAC_LONG_STOP,
};

/* Windows and overlap-add of a channel: cuts the IMDCT output where its order, its sign or the window changes.
 * counts[]: segments of the output half and of the overlap half, or of each short window. Returns the sum. */
uint32_t aac_build_segments(
	enum aac_window_sequence sequence,
	int is_kbd,
	int is_previous_kbd,
	uint16_t slot,
	uint16_t overlap,
	struct aac_segment *segments,
	uint16_t counts[AAC_COUNTS]
);
