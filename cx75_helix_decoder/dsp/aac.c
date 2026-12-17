#include <stddef.h>
#include "dsp.h"
#include "aacdec.h"
#include "dequant.h"
#include "pack.h"
#include "aac_tables.h"

#define FRAME_SAMPLES			1024
#define HALF_FRAME				(FRAME_SAMPLES / 2)
#define MAX_QUANTIZED			127			/* AAC_POW43 */
#define MAX_EXPONENT			31
#define MIN_OPERATION_SHIFT		(-31)
#define OUTPUT_SHIFT			(-3)		/* IMDCT result to PCM */

static const struct dsp_fill aac_fills[] = {
	{ AAC_OVERLAP0, AAC_OVERLAP_WORDS, 0 },
	{ AAC_OVERLAP1, AAC_OVERLAP_WORDS, 0 },
};

const struct dsp_codec dsp_codec_aac = {
	.image = DSP_IMAGE_AAC,
	.tables = aac_tables,
	.table_count = sizeof(aac_tables) / sizeof(aac_tables[0]),
	.fills = aac_fills,
	.fill_count = sizeof(aac_fills) / sizeof(aac_fills[0]),
};

static const struct dsp_program *find_program(const struct dsp_image *image, uint16_t address) {
	for (uint32_t i = 0; i < image->count; i++) {
		if (image->parts[i].address == address)
			return &image->parts[i];
	}
	return NULL;
}

/* Copies the words of the overlay, or of the codec under the overlay, to data memory and prepares the queue record that
 * loads them: the DSP switches between two programs without the ARM. */
static bool store_overlay(
	const struct dsp_image *overlay,
	const struct dsp_image *source,
	uint16_t storage,
	uint16_t *record
) {
	*record++ = CORE_RECORD_OVERLAY;
	*record++ = overlay->count;
	for (uint32_t i = 0; i < overlay->count; i++) {
		const struct dsp_program *place = &overlay->parts[i];
		const struct dsp_program *program = find_program(source, place->address);
		if (!dsp_write(storage, program->code, place->words))
			return false;
		*record++ = place->address;
		*record++ = place->words - 1;
		*record++ = storage;
		storage += place->words;
	}
	return true;
}

bool dsp_aac_start(struct dsp *dsp) {
	struct dsp_aac *aac = &dsp->aac;
	const struct dsp_image *codec = &dsp->rom->images[DSP_IMAGE_AAC];
	const struct dsp_image *dequantize = &dsp->rom->images[DSP_IMAGE_AAC_DEQUANT];
	aac->is_started = false;
	aac->slot_sequence = 0;
	aac->current_jobs = 0;
	aac->pending_jobs = 0;
	return dsp_load_codec(dsp, &dsp_codec_aac) &&
		store_overlay(dequantize, dequantize, AAC_DEQUANT_IMAGE, aac->dequantize_overlay) &&
		store_overlay(dequantize, codec, AAC_RESTORE_IMAGE, aac->restore_overlay);
}

void dsp_aac_frame_begin(struct dsp *dsp, int16_t *output) {
	dsp->aac.output = output;
	dsp->aac.current_jobs = 0;
	dsp->aac.dequantized[0].is_valid = false;
	dsp->aac.dequantized[1].is_valid = false;
}

void dsp_aac_frame_end(struct dsp *dsp) {
	struct dsp_aac *aac = &dsp->aac;
	for (uint32_t i = 0; i < aac->current_jobs; i++)
		aac->pending[i] = aac->current[i];
	aac->pending_jobs = aac->current_jobs;
	aac->current_jobs = 0;
}

/* PCM of the last frame; silence when the DSP fails */
void dsp_aac_collect(struct dsp *dsp, int16_t *output) {
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	struct dsp_aac *aac = &dsp->aac;
	for (uint32_t i = 0; i < aac->pending_jobs; i++) {
		const struct dsp_aac_job *job = &aac->pending[i];
		bool is_done = dsp_wait_done(job->done);
		for (uint32_t half = 0; half < 2; half++) {
			int16_t *dst = output + job->offset + half * HALF_FRAME * job->stride;
			is_done = is_done && dsp_copy(WINDOW, HALF_FRAME, job->slot + half * HALF_FRAME);
			if (is_done && job->stride == 2) {
				dsp_read_interleaved(dst, window, HALF_FRAME / 2);
				continue;
			}
			for (uint32_t k = 0; k < HALF_FRAME / 2; k++) {
				uint32_t pair = is_done ? window[k] : 0;
				dst[2 * k * job->stride] = (int16_t) pair;
				dst[(2 * k + 1) * job->stride] = (int16_t) (pair >> 16);
			}
		}
	}
	aac->pending_jobs = 0;
}

static uint16_t get_slot(const struct dsp_aac *aac, uint32_t ch) {
	return (aac->slot_sequence + ch) & 1 ? AAC_SLOT1 : AAC_SLOT0;
}

static bool write_slot(uint16_t slot, const int32_t *values, int exponent) {
	for (uint32_t half = 0; half < 2; half++) {
		volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
		dsp_pack_words(window, values + half * HALF_FRAME, HALF_FRAME / 2, exponent);
		if (!dsp_copy(slot + half * HALF_FRAME, HALF_FRAME, WINDOW))
			return false;
	}
	return true;
}

/* ---- operations for Helix ---- */

/* IMDCT, window and overlap of a channel instead of the ARM's; the PCM comes with dsp_aac_collect(). After a failure
 * the ARM takes the following frames; a channel that the DSP dequantized is lost then. */
static int aac_transform(
	void *context,
	int output_channel,
	int output_channels,
	int *values,
	int sequence,
	int shape,
	int previous_shape,
	short *pcm
) {
	struct dsp *dsp = context;
	struct dsp_aac *aac = &dsp->aac;
	bool is_dequantized = aac->dequantized[output_channel & 1].is_valid;
	if (!is_dequantized) {
		if (!dsp_is_working(dsp, &dsp_codec_aac) || !aac->is_started || aac->current_jobs == DSP_AAC_JOBS)
			return 0;
	}

	uint16_t overlap = output_channel ? AAC_OVERLAP1 : AAC_OVERLAP0;
	uint16_t slot;
	int exponent;
	if (is_dequantized) {
		aac->dequantized[output_channel & 1].is_valid = false;
		slot = aac->dequantized[output_channel & 1].slot;
		exponent = aac->dequantized[output_channel & 1].exponent;
	} else {
		exponent = dsp_find_exponent((const int32_t *) values, FRAME_SAMPLES);
		slot = get_slot(aac, 0);
		aac->slot_sequence++;
		if (!write_slot(slot, (const int32_t *) values, exponent)) {
			dsp->has_failed = true;
			return 0;
		}
	}

	uint16_t segments = slot == AAC_SLOT0 ? AAC_SEGMENTS0 : AAC_SEGMENTS1;
	uint16_t record[4 + AAC_COUNTS + 1] = { (uint16_t) (exponent + OUTPUT_SHIFT), sequence, overlap, slot };
	uint32_t count = aac_build_segments(sequence, shape, previous_shape, slot, overlap, aac->segments, &record[4]);
	record[4 + AAC_COUNTS] = segments;
	bool is_queued = dsp_write(segments, aac->segments, count * sizeof(aac->segments[0]) / sizeof(uint16_t)) &&
		dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0]));
	if (!is_queued) {
		dsp->has_failed = true;
		return is_dequantized;
	}
	aac->current[aac->current_jobs++] = (struct dsp_aac_job) {
		.done = dsp->queued,
		.slot = slot,
		.stride = output_channels,
		.offset = pcm - aac->output,
	};
	return 1;
}

/* ---- dequantization ---- */

/* largest dequantized value of a band; false when the DSP cannot take it */
static bool find_band_peak(const int *quantized, const AACDspBand *band, uint64_t *peak) {
	uint32_t max_quantized = dsp_find_max_magnitude((const int32_t *) quantized + band->pos, band->len);
	if (max_quantized > MAX_QUANTIZED)
		return false;
	return dsp_dequantize_peak(max_quantized, dsp_root_up[band->gain & 3], (band->gain >> 2) - 12, 31, peak);
}

static bool find_peaks(const AACDspElement *element, uint64_t (*peaks)[AACDSP_MAX_BANDS]) {
	for (int ch = 0; ch < element->nChans; ch++) {
		for (int i = 0; i < element->nBands[ch]; i++) {
			if (!find_band_peak(element->coef[ch], &element->bands[ch][i], &peaks[ch][i]))
				return false;
		}
	}
	return true;
}

/* Peak of the band at pos, 0 without one. The positions only rise: next is where the search goes on. */
static uint64_t find_peak_at(const AACDspElement *element, const uint64_t *peaks, int ch, int pos, int *next) {
	while (*next < element->nBands[ch] && element->bands[ch][*next].pos < pos)
		(*next)++;
	return *next < element->nBands[ch] && element->bands[ch][*next].pos == pos ? peaks[*next] : 0;
}

/* Right peak of a stereo band: mid/side gives both channels at most mid + side, intensity scales the left channel. */
static uint64_t get_right_peak(const AACDspStereoBand *band, uint64_t left, uint64_t right) {
	if (!band->intensity)
		return left + right;
	uint64_t scaled = (left * dsp_root_down[band->sf & 3]) >> 14;
	int shift = -(band->sf >> 2);
	if (shift < 0)
		return scaled >> -shift;
	return shift > 20 ? UINT64_MAX >> 1 : scaled << shift;
}

/* Exponents that keep every step of an element in 16 bits. Channels with common stereo bands share one. */
static bool find_exponents(const AACDspElement *element, struct dsp_aac *aac, int *exponents) {
	uint64_t channel_peaks[2] = { 0, 0 };
	int next[2] = { 0, 0 };
	for (int i = 0; i < element->nStereo; i++) {
		const AACDspStereoBand *band = &element->stereo[i];
		uint64_t left = find_peak_at(element, aac->peaks[0], 0, band->pos, &next[0]);
		uint64_t right = get_right_peak(band, left, find_peak_at(element, aac->peaks[1], 1, band->pos, &next[1]));
		if (!band->intensity && right > channel_peaks[0])
			channel_peaks[0] = right;
		if (right > channel_peaks[1])
			channel_peaks[1] = right;
	}
	for (int ch = 0; ch < element->nChans; ch++) {
		for (int i = 0; i < element->nBands[ch]; i++) {
			if (aac->peaks[ch][i] > channel_peaks[ch])
				channel_peaks[ch] = aac->peaks[ch][i];
		}
	}

	if (element->nStereo) {
		uint64_t peak = channel_peaks[0] > channel_peaks[1] ? channel_peaks[0] : channel_peaks[1];
		exponents[0] = dsp_find_peak_exponent(peak, 0);
		exponents[1] = exponents[0];
	} else {
		exponents[0] = dsp_find_peak_exponent(channel_peaks[0], 0);
		exponents[1] = element->nChans == 2 ? dsp_find_peak_exponent(channel_peaks[1], 0) : 0;
	}
	return exponents[0] <= MAX_EXPONENT && exponents[1] <= MAX_EXPONENT;
}

static uint32_t write_band_operations(
	const AACDspElement *element,
	int ch,
	int exponent,
	uint16_t slot,
	uint16_t *operation
) {
	for (int i = 0; i < element->nBands[ch]; i++) {
		const AACDspBand *band = &element->bands[ch][i];
		int shift = 4 + (band->gain >> 2) - exponent;
		operation[0] = band->len - 1;
		operation[1] = shift < MIN_OPERATION_SHIFT ? MIN_OPERATION_SHIFT : shift;
		operation[2] = dsp_root_up[band->gain & 3];
		operation[3] = slot + band->pos;
		operation += AAC_OPERATION_WORDS;
	}
	return element->nBands[ch] * AAC_OPERATION_WORDS;
}

static uint32_t write_stereo_operations(const AACDspElement *element, const uint16_t *slots, uint16_t *operation) {
	for (int i = 0; i < element->nStereo; i++) {
		const AACDspStereoBand *band = &element->stereo[i];
		int factor = dsp_root_down[band->sf & 3];
		operation[0] = band->intensity ? AAC_STEREO_INTENSITY : AAC_STEREO_MID_SIDE;
		operation[1] = band->len - 1;
		operation[2] = slots[0] + band->pos;
		operation[3] = slots[1] + band->pos;
		operation[4] = 2 - (band->sf >> 2);
		operation[5] = band->negative ? -factor : factor;
		operation += AAC_STEREO_WORDS;
	}
	if (element->downmix) {
		const uint16_t downmix[AAC_STEREO_WORDS] = { AAC_STEREO_DOWNMIX, FRAME_SAMPLES - 1, slots[0], slots[1], 0, 0 };
		for (uint32_t i = 0; i < AAC_STEREO_WORDS; i++)
			operation[i] = downmix[i];
	}
	return (element->nStereo + element->downmix) * AAC_STEREO_WORDS;
}

/* Takes a channel element before its dequantization; 0 when Helix must do it. */
static int aac_dequantize(void *context, const AACDspElement *element) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_aac) || !dsp->aac.is_started)
		return 0;

	if (element->nChans < 1 || element->nChans > 2)
		return 0;

	struct dsp_aac *aac = &dsp->aac;
	uint32_t jobs = element->downmix ? 1 : element->nChans;
	uint32_t bands = element->nBands[0] + (element->nChans == 2 ? element->nBands[1] : 0);
	uint32_t stereo_bands = element->nStereo + element->downmix;
	if (aac->current_jobs + jobs > DSP_AAC_JOBS)
		return 0;
	if (bands * AAC_OPERATION_WORDS + stereo_bands * AAC_STEREO_WORDS > AAC_OPERATIONS_WORDS)
		return 0;

	int exponents[2];
	if (!find_peaks(element, aac->peaks) || !find_exponents(element, aac, exponents))
		return 0;

	uint16_t slots[2];
	uint16_t record[1 + 3 * 2] = { element->nChans };
	uint32_t fields = 1;
	uint32_t words = 0;
	for (int ch = 0; ch < element->nChans; ch++) {
		slots[ch] = get_slot(aac, ch);
		if (!write_slot(slots[ch], (const int32_t *) element->coef[ch], 0))
			return 0;
		record[fields++] = AAC_OPERATIONS + words;
		record[fields++] = element->nBands[ch];
		words += write_band_operations(element, ch, exponents[ch], slots[ch], aac->operations + words);
	}
	record[fields++] = AAC_OPERATIONS + words;
	record[fields++] = stereo_bands;
	words += write_stereo_operations(element, slots, aac->operations + words);

	if (!dsp_write(AAC_OPERATIONS, aac->operations, words))
		return 0;
	if (!dsp_enqueue(dsp, aac->dequantize_overlay, DSP_OVERLAY_RECORD_WORDS) || !dsp_enqueue(dsp, record, fields) ||
			!dsp_enqueue(dsp, aac->restore_overlay, DSP_OVERLAY_RECORD_WORDS))
		return 0;

	aac->slot_sequence += element->nChans;
	for (uint32_t ch = 0; ch < jobs; ch++) {
		aac->dequantized[ch].is_valid = true;
		aac->dequantized[ch].slot = slots[ch];
		aac->dequantized[ch].exponent = exponents[ch];
	}
	return 1;
}

const AACDspOps dsp_aac_ops = {
	.dequantize = aac_dequantize,
	.transform = aac_transform,
	.sbrIdle = dsp_sbr_idle,
	.sbrWait = dsp_sbr_wait,
	.sbrAnalysis = dsp_sbr_analysis,
	.sbrPackResult = dsp_sbr_pack_result,
	.sbrPatch = dsp_sbr_patch,
	.sbrPatchResult = dsp_sbr_patch_result,
	.sbrGain = dsp_sbr_gain,
	.sbrSynthesis = dsp_sbr_synthesis,
	.sbrPcm = dsp_sbr_pcm,
	.qmfStart = dsp_qmf_start,
	.qmfSynthesis = dsp_qmf_synthesis,
	.qmfFinish = dsp_qmf_finish,
	.qmfReset = dsp_qmf_reset,
};
