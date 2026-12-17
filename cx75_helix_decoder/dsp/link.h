#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "image.h"
#include "core_map.h"

struct dsp;

#define DSP_SHARED		((volatile uint16_t *) 0xF6001000)

/* words from data, or word i = get(data, i, words) for an even number of words */
struct dsp_table {
	uint16_t address;
	uint16_t words;
	const int16_t *data;
	int16_t (*get)(const int16_t *data, uint32_t i, uint32_t words);
};

struct dsp_fill {
	uint16_t address;
	uint16_t words;
	uint16_t value;
};

/* A codec is a program in the free program memory of the DSP with its tables and the initial state in data memory. One
 * codec is loaded at a time. */
struct dsp_codec {
	enum dsp_image_id image;
	uint16_t table_count;
	uint16_t fill_count;
	const struct dsp_table *tables;
	const struct dsp_fill *fills;
};

/* Loads the core next to the user ROM of the firmware and hooks it in; false for an unknown DSP. dsp_close() removes
 * the codec and the hooks, the DSP then runs the firmware alone. */
bool dsp_open(struct dsp *dsp);
void dsp_close(struct dsp *dsp);

bool dsp_load_codec(struct dsp *dsp, const struct dsp_codec *codec);
void dsp_unload_codec(struct dsp *dsp);

/* Runtime command of the mask ROM, waits for its end. Returns false when the DSP rejects it. Not reentrant. */
bool dsp_command(uint16_t id, const uint16_t *words, uint32_t count);
/* runtime command 49 with a subcommand of asm/core.asm in words[0] */
bool dsp_core_command(const uint16_t *words, uint32_t count);

void dsp_write_window(const uint16_t *src, uint32_t words);
bool dsp_copy(uint16_t dst, uint16_t words, uint16_t src);
bool dsp_fill(uint16_t dst, uint16_t words, uint16_t value);
bool dsp_write(uint16_t dst, const void *src, uint32_t words);
bool dsp_program(const struct dsp_program *program);

/* Jobs run in the order of their queueing. dsp->queued is what SHARED_DONE will be after the last one. */
bool dsp_enqueue(struct dsp *dsp, const uint16_t *record, uint32_t words);
bool dsp_is_done(uint16_t jobs);
bool dsp_is_idle(const struct dsp *dsp);
bool dsp_wait_done(uint16_t jobs);
