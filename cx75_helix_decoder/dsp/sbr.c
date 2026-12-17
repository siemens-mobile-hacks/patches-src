#include <stddef.h>
#include "dsp.h"
#include "pack.h"
#include "sbr_map.h"
#include "sbr_tables.h"
#include "aacdec.h"

/* The SBR of a frame runs while Helix decodes the core of the next one: between its decoding steps Helix asks whether
 * the DSP is idle, reads the results of the last job and queues the next one. Only dsp_sbr_wait() waits. A failed
 * command sets has_failed, the hooks then do nothing. */

#define SLOTS					16			/* of an analysis job */
#define INPUT_SAMPLES			512			/* for them */
#define INPUT_FRACTION_BITS		3
#define PCM_PART				512
#define BANDS					64
#define LOW_BANDS_MAX			32
#define FIRST_ROW				2			/* of the synthesis in a band, HF_ADJ of Helix */
#define SINE_ENTRY_WORDS		3

static const struct dsp_fill sbr_fills[] = {
	{ SBR_COLUMNS0 - 1, SBR_COLUMNS_WORDS, 0 },
	{ SBR_HISTORY0, SBR_HISTORY_WORDS, 0 },
	{ SBR_HISTORY1, SBR_HISTORY_WORDS, 0 },
	{ SBR_DELAY0, 2 * SBR_DELAY_WORDS, 0 },
	{ SBR_DELAY_EXP0, 2 * SBR_DELAY_EXP_WORDS, 0 },
	{ SBR_HISTORY_POS0, 1, SBR_HISTORY0 + HISTORY_TOP },
	{ SBR_HISTORY_POS1, 1, SBR_HISTORY1 + HISTORY_TOP },
};

const struct dsp_codec dsp_codec_sbr = {
	.image = DSP_IMAGE_SBR_SYNTHESIS,
	.tables = sbr_tables,
	.table_count = sizeof(sbr_tables) / sizeof(sbr_tables[0]),
	.fills = sbr_fills,
	.fill_count = sizeof(sbr_fills) / sizeof(sbr_fills[0]),
};

/* The overlays stay in free data memory, the parts for the regions B and C apart: the DSP loads them in queue order. */
static const struct sbr_overlay {
	enum dsp_image_id image;
	uint16_t storage[DSP_OVERLAY_PARTS];
} sbr_overlays[] = {
	{ DSP_IMAGE_SBR_ANALYSIS, { SBR_ANALYSIS_B_IMAGE, SBR_ANALYSIS_C_IMAGE } },
	{ DSP_IMAGE_SBR_PACK, { SBR_PACK_B_IMAGE, SBR_PACK_C_IMAGE } },
	{ DSP_IMAGE_SBR_PATCH, { SBR_PATCH_B_IMAGE, SBR_PATCH_C_IMAGE } },
	{ DSP_IMAGE_SBR_GAIN, { SBR_GAIN_B_IMAGE, SBR_GAIN_C_IMAGE } },
};

static bool store_overlays(const struct dsp *dsp) {
	for (uint32_t i = 0; i < sizeof(sbr_overlays) / sizeof(sbr_overlays[0]); i++) {
		const struct dsp_image *image = &dsp->rom->images[sbr_overlays[i].image];
		for (uint32_t part = 0; part < DSP_OVERLAY_PARTS; part++) {
			if (!dsp_write(sbr_overlays[i].storage[part], image->parts[part].code, image->parts[part].words))
				return false;
		}
	}
	return true;
}

static bool load_overlay(struct dsp *dsp, enum dsp_image_id id) {
	if (dsp->sbr.overlay == id)
		return true;
	const struct sbr_overlay *overlay = &sbr_overlays[id - DSP_IMAGE_SBR_ANALYSIS];
	const struct dsp_program *parts = dsp->rom->images[id].parts;
	const uint16_t record[] = {
		CORE_RECORD_OVERLAY, DSP_OVERLAY_PARTS,
		parts[0].address, parts[0].words - 1, overlay->storage[0],
		parts[1].address, parts[1].words - 1, overlay->storage[1],
	};
	if (!dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0])))
		return false;
	dsp->sbr.overlay = id;
	return true;
}

bool dsp_sbr_start(struct dsp *dsp) {
	dsp->sbr.is_active = false;
	dsp->sbr.overlay = DSP_IMAGE_SBR_SYNTHESIS;
	if (!dsp_load_codec(dsp, &dsp_codec_sbr))
		return false;
	if (!store_overlays(dsp) || !load_overlay(dsp, DSP_IMAGE_SBR_ANALYSIS)) {
		dsp_unload_codec(dsp);
		return false;
	}
	return true;
}

bool dsp_sbr_is_loaded(const struct dsp *dsp) {
	return dsp_is_working(dsp, &dsp_codec_sbr) || dsp_is_working(dsp, &dsp_codec_qmf);
}

/* Helix waits for a job that has ended */
bool dsp_sbr_is_step_due(const struct dsp *dsp) {
	if (dsp->has_failed)
		return false;
	if (dsp->qmf.is_active)
		return dsp_qmf_is_ready(dsp);
	return dsp->sbr.is_active && dsp_is_idle(dsp);
}

/* ---- results ---- */

/* 32-bit values stored high word first */
static bool read_values(uint16_t src, int32_t *dst, uint32_t count) {
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	for (uint32_t done = 0; done < count; done += WINDOW_WORDS / 2) {
		uint32_t part = count - done < WINDOW_WORDS / 2 ? count - done : WINDOW_WORDS / 2;
		if (!dsp_copy(WINDOW, 2 * part, src + 2 * done))
			return false;
		for (uint32_t i = 0; i < part; i++) {
			uint32_t value = window[i];
			dst[done + i] = (int32_t) ((value << 16) | (value >> 16));
		}
	}
	return true;
}

static bool read_exponents(signed char *exponents) {
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	if (!dsp_copy(WINDOW, BANDS, SBR_EXPONENTS))
		return false;
	for (uint32_t i = 0; i < BANDS / 2; i++) {
		uint32_t pair = window[i];
		exponents[2 * i] = (signed char) pair;
		exponents[2 * i + 1] = (signed char) (pair >> 16);
	}
	return true;
}

static bool write_input(const int *samples) {
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	const int32_t *values = (const int32_t *) samples;
	dsp_pack_saturated_words(window, values, INPUT_SAMPLES / 2, INPUT_FRACTION_BITS);
	return dsp_copy(SBR_INPUT, INPUT_SAMPLES, WINDOW);
}

/* ---- operations for Helix ---- */

int dsp_sbr_idle(void *context) {
	const struct dsp *dsp = context;
	if (dsp->qmf.is_active)
		return dsp_qmf_is_ready(dsp);
	return !dsp_is_working(dsp, &dsp_codec_sbr) || dsp_is_idle(dsp);
}

void dsp_sbr_wait(void *context) {
	struct dsp *dsp = context;
	if (dsp->qmf.is_active) {
		dsp_qmf_wait(dsp);
	} else if (dsp_is_working(dsp, &dsp_codec_sbr) && !dsp_wait_done(dsp->queued)) {
		dsp->has_failed = true;
	}
}

/* Half 0 is the first 16 slots of a frame. Half 1 comes when half 0 is done: the other 16 slots, then the 16-bit rows
 * and the covariances. */
int dsp_sbr_analysis(void *context, int ch, const int *samples, int fraction_bits, int bands, int half) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return 0;

	if (ch > 1 || fraction_bits != INPUT_FRACTION_BITS || bands > LOW_BANDS_MAX)
		return 0;

	const uint16_t analysis[] = {
		SBR_JOB_ANALYSIS, ch ? SBR_HISTORY1 : SBR_HISTORY0, SBR_INPUT, SBR_IN_HIGH + SLOTS * half,
		SBR_IN_LOW + SLOTS * half, bands, SLOTS, ch ? SBR_HISTORY_POS1 : SBR_HISTORY_POS0,
	};
	const uint16_t pack[] = {
		SBR_JOB_PACK, bands, SBR_IN_HIGH, SBR_IN_LOW, ch ? SBR_DELAY1 : SBR_DELAY0,
		ch ? SBR_DELAY_EXP1 : SBR_DELAY_EXP0, SBR_BAND_TABLE, SBR_EXPONENTS, SBR_COVARIANCES,
	};
	bool is_queued = load_overlay(dsp, DSP_IMAGE_SBR_ANALYSIS) && write_input(samples + half * INPUT_SAMPLES) &&
		dsp_enqueue(dsp, analysis, sizeof(analysis) / sizeof(analysis[0]));
	if (is_queued && half == 1)
		is_queued = load_overlay(dsp, DSP_IMAGE_SBR_PACK) && dsp_enqueue(dsp, pack, sizeof(pack) / sizeof(pack[0]));
	dsp->has_failed = !is_queued;
	dsp->sbr.is_active = is_queued;
	return is_queued;
}

void dsp_sbr_pack_result(void *context, int bands, int *covariances, signed char *exponents) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return;
	if (!(read_values(SBR_COVARIANCES, (int32_t *) covariances, 5 * bands) && read_exponents(exponents)))
		dsp->has_failed = true;
}

void dsp_sbr_patch(
	void *context,
	int first_band,
	int bands,
	int first_row,
	int end_row,
	const short *patches,
	int envelopes,
	const short *borders
) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return;
	const uint16_t record[] = {
		SBR_JOB_PATCH, first_band, bands, first_row, end_row, SBR_PATCHES, envelopes, SBR_BORDERS, SBR_BAND_TABLE,
		SBR_EXPONENTS, SBR_COVARIANCES,
	};
	dsp->has_failed = !(dsp_write(SBR_PATCHES, patches, 4 * bands) && dsp_write(SBR_BORDERS, borders, envelopes + 1) &&
		load_overlay(dsp, DSP_IMAGE_SBR_PATCH) && dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0])));
}

void dsp_sbr_patch_result(void *context, int bands, int envelopes, unsigned int *energies, signed char *exponents) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return;
	if (!(read_values(SBR_COVARIANCES, (int32_t *) energies, bands * envelopes) && read_exponents(exponents)))
		dsp->has_failed = true;
}

void dsp_sbr_gain(
	void *context,
	int first_band,
	int bands,
	int first_row,
	int end_row,
	int envelopes,
	const short *gains,
	const short *sines,
	const signed char *output_exponents,
	int noise_index,
	int sine_phase
) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return;
	uint16_t exponents[BANDS];
	for (uint32_t i = 0; i < BANDS; i++)
		exponents[i] = (uint16_t) output_exponents[i];
	const uint16_t record[] = {
		SBR_JOB_GAIN, first_band, bands, first_row, end_row, envelopes, SBR_BORDERS, SBR_GAINS, SBR_SINES,
		SBR_OUT_EXPONENTS, noise_index, sine_phase, SBR_NOISE, SBR_BAND_TABLE, SBR_EXPONENTS,
	};
	dsp->has_failed = !(dsp_write(SBR_GAINS, gains, 4 * bands * envelopes) &&
		dsp_write(SBR_SINES, sines, envelopes * (1 + SINE_ENTRY_WORDS * AACDSP_SBR_MAX_SINES)) &&
		dsp_write(SBR_OUT_EXPONENTS, exponents, BANDS) && load_overlay(dsp, DSP_IMAGE_SBR_GAIN) &&
		dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0])));
}

/* The 32 slots go to three places of free memory; the last part is already in the window when the ARM reads it. */
static const struct synthesis_part {
	uint16_t first_slot;
	uint16_t slots;
	uint16_t pcm;
} synthesis_parts[] = {
	{ 0, 16, SBR_PCM },
	{ 16, 8, SBR_INPUT },
	{ 24, 8, WINDOW },
};

void dsp_sbr_synthesis(void *context, int ch, int bands_before, int border, int bands_from, int exponent) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return;
	for (uint32_t i = 0; i < sizeof(synthesis_parts) / sizeof(synthesis_parts[0]); i++) {
		const struct synthesis_part *part = &synthesis_parts[i];
		const uint16_t record[] = {
			exponent, ch ? SBR_COLUMNS1 : SBR_COLUMNS0, part->slots, part->pcm, FIRST_ROW + part->first_slot,
			bands_before, border, bands_from, SBR_BAND_TABLE, SBR_EXPONENTS,
		};
		if (!dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0]))) {
			dsp->has_failed = true;
			return;
		}
	}
}

/* Stores 512 samples of the window, or silence. The mix averages them with the samples that are there: mono output of a
 * pair. */
static void store_pcm(int16_t *dst, int stride, bool is_mix, bool is_valid) {
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	if (is_mix) {
		for (uint32_t i = 0; i < PCM_PART / 2; i++) {
			uint32_t pair = is_valid ? window[i] : 0;
			dst[2 * i] = (int16_t) ((dst[2 * i] + (int16_t) pair) >> 1);
			dst[2 * i + 1] = (int16_t) ((dst[2 * i + 1] + (int16_t) (pair >> 16)) >> 1);
		}
	} else if (is_valid && stride == 2) {
		dsp_read_interleaved(dst, window, PCM_PART / 2);
	} else {
		for (uint32_t i = 0; i < PCM_PART / 2; i++) {
			uint32_t pair = is_valid ? window[i] : 0;
			dst[2 * i * stride] = (int16_t) pair;
			dst[(2 * i + 1) * stride] = (int16_t) (pair >> 16);
		}
	}
}

/* Reads the PCM, then keeps the last rows of the channel for its next frame. */
void dsp_sbr_pcm(void *context, int ch, short *output, int stride, int is_mix) {
	static const uint16_t parts[] = { SBR_PCM, SBR_PCM + PCM_PART, SBR_INPUT };
	struct dsp *dsp = context;
	bool is_valid = dsp_is_working(dsp, &dsp_codec_sbr);
	store_pcm(output + 3 * PCM_PART * stride, stride, is_mix, is_valid);
	for (uint32_t i = 0; i < 3; i++) {
		is_valid = is_valid && dsp_copy(WINDOW, PCM_PART, parts[i]);
		store_pcm(output + i * PCM_PART * stride, stride, is_mix, is_valid);
	}
	if (!dsp_is_working(dsp, &dsp_codec_sbr))
		return;

	const uint16_t record[] = {
		SBR_JOB_SAVE_DELAY, SBR_BAND_TABLE, SBR_EXPONENTS, ch ? SBR_DELAY1 : SBR_DELAY0,
		ch ? SBR_DELAY_EXP1 : SBR_DELAY_EXP0,
	};
	is_valid = is_valid && load_overlay(dsp, DSP_IMAGE_SBR_ANALYSIS);
	is_valid = is_valid && dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0]));
	if (ch == 1)
		dsp->sbr.is_active = false;
	if (!is_valid)
		dsp->has_failed = true;
}
