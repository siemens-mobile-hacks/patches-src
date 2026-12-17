#include "dsp.h"
#include "aacdec.h"
#include "pack.h"
#include "qmf_map.h"
#include "qmf_tables.h"
#include "shared_ram.h"

/* High-quality SBR of a mono element: the synthesis QMF of every time slot on the DSP, with the decorrelator and the
 * mixing of parametric stereo (qmf*() of aacdsp.h). A job per slot works in one half of the window and leaves the PCM
 * there: the ARM reads it when it writes the slot after next, the last two in dsp_qmf_finish(). Helix hands over a slot
 * when its half is free (dsp_qmf_is_ready() or dsp_qmf_wait()), also between two frames. A failure sets has_failed: the
 * rest of the frame comes out silent, the ARM takes the following frames. */

#define BANDS				64
#define SLOT_SAMPLES		64
#define MATRIX_ROWS			32
#define MATRIX_ROW_WORDS	(2 * BANDS)
#define MATRIX_PART_ROWS	(WINDOW_WORDS / MATRIX_ROW_WORDS)
#define BANDS_MIN			2			/* of a matrix row on the DSP */
#define MANTISSA_MAX		32766		/* rounded mantissas stay within +-32767 */
#define HYBRID_BANDS		10
#define HYBRID_QMF_BANDS	3			/* that they replace */
#define PARAMETER_BANDS		20
#define ALLPASS_BANDS		30
#define ALLPASS_LINKS		3

static const struct dsp_table qmf_tables[] = {
	{ QMF_WINDOW, sizeof(qmf_window) / sizeof(qmf_window[0]), qmf_window },
};

static const struct dsp_fill qmf_fills[] = {
	{ QMF_RING0, 2 * QMF_RING_WORDS, 0 },
	{ QMF_POS0, 2, 0 },
	{ PS_STATE, PS_STATE_WORDS, 0 },
};

const struct dsp_codec dsp_codec_qmf = {
	.image = DSP_IMAGE_QMF,
	.tables = qmf_tables,
	.table_count = sizeof(qmf_tables) / sizeof(qmf_tables[0]),
	.fills = qmf_fills,
	.fill_count = sizeof(qmf_fills) / sizeof(qmf_fills[0]),
};

/* sin(pi m / 256) in Q15 */
static int16_t sine(uint32_t m) {
	uint32_t quarter = m & 255;
	int16_t value = qmf_sine[quarter <= 128 ? quarter : 256 - quarter];
	return (m & 256) ? -value : value;
}

/* QMF_ROWS: every four rows of the matrix are contiguous */
static uint16_t get_row_address(uint32_t n) {
	static const uint16_t parts[MATRIX_ROWS / 4] = {
		QMF_MATRIX0, QMF_MATRIX0 + 4 * MATRIX_ROW_WORDS,
		QMF_MATRIX1, QMF_MATRIX1 + 4 * MATRIX_ROW_WORDS,
		QMF_MATRIX2, QMF_MATRIX2 + 4 * MATRIX_ROW_WORDS,
		QMF_MATRIX3, QMF_MATRIX4,
	};
	return parts[n / 4] + (n % 4) * MATRIX_ROW_WORDS;
}

/* row n: cos(phi) and sin(phi) of the bands k, phi = pi / 256 (2k + 1) (2n + 1) */
static bool write_matrix(void) {
	volatile uint16_t *window = DSP_SHARED + SHARED_WINDOW;
	for (uint32_t first = 0; first < MATRIX_ROWS; first += MATRIX_PART_ROWS) {
		for (uint32_t row = 0; row < MATRIX_PART_ROWS; row++) {
			uint32_t n = first + row;
			for (uint32_t k = 0; k < BANDS; k++) {
				uint32_t m = (2 * k + 1) * (2 * n + 1);
				window[row * MATRIX_ROW_WORDS + k] = sine(m + 128);
				window[row * MATRIX_ROW_WORDS + BANDS + k] = sine(m);
			}
		}
		if (!dsp_copy(get_row_address(first), MATRIX_PART_ROWS * MATRIX_ROW_WORDS, WINDOW))
			return false;
	}

	uint16_t rows[MATRIX_ROWS];
	for (uint32_t n = 0; n < MATRIX_ROWS; n++)
		rows[n] = get_row_address(n);
	return dsp_write(QMF_ROWS, rows, MATRIX_ROWS);
}

/* tables and the delay line pointers of parametric stereo */
static bool write_stereo_tables(void) {
	volatile uint16_t *factor = DSP_SHARED + SHARED_WINDOW;
	for (uint32_t k = 0; k < ALLPASS_BANDS; k++) {
		const int16_t *c = &ps_allpass[k * (2 + 3 * ALLPASS_LINKS)];
		*factor++ = c[0];
		*factor++ = -c[1];
		*factor++ = c[1];
		*factor++ = c[0];
	}
	if (!dsp_copy(PS_ROTATION, PS_ROTATION_WORDS, WINDOW))
		return false;

	uint16_t link_words = PS_LINK_FACTOR_WORDS / ALLPASS_LINKS;
	for (uint32_t link = 0; link < ALLPASS_LINKS; link++) {
		factor = DSP_SHARED + SHARED_WINDOW;
		for (uint32_t k = 0; k < ALLPASS_BANDS; k++) {
			const int16_t *c = &ps_allpass[k * (2 + 3 * ALLPASS_LINKS) + 2 + 3 * link];
			*factor++ = c[0];
			*factor++ = -c[1];
			*factor++ = -c[2];
			*factor++ = c[1];
			*factor++ = c[0];
			*factor++ = -c[2];
			*factor++ = c[2];
		}
		if (!dsp_copy(PS_LINK_FACTORS + link * link_words, link_words, WINDOW))
			return false;
	}

	static const uint16_t lines[PS_LINES] = { PS_INPUT_LINE, PS_LINK0, PS_LINK1, PS_LINK2, PS_LONG_LINE };
	uint16_t band_factors[PS_SUBBANDS];
	for (uint32_t k = 0; k < PS_SUBBANDS; k++)
		band_factors[k] = PS_MIX + PS_MIX_WORDS / PARAMETER_BANDS * ps_parameter_bands[k];
	return dsp_write(PS_ROWS, lines, PS_LINES) && dsp_write(PS_BAND_FACTORS, band_factors, PS_SUBBANDS);
}

static volatile uint16_t *get_half(uint32_t slot) {
	return DSP_SHARED + SHARED_WINDOW + (slot & 1) * QMF_HALF_WORDS;
}

/* Takes the place of the idle SBR codec at the first SBR frame, when the delay lines are empty on both sides. */
static bool load(struct dsp *dsp) {
	if (!dsp_is_working(dsp, &dsp_codec_sbr) || dsp->sbr.is_active || !dsp_is_idle(dsp))
		return false;
	if (!dsp_load_codec(dsp, &dsp_codec_qmf))
		return false;
	if (!write_matrix() || !write_stereo_tables()) {
		dsp_unload_codec(dsp);
		return false;
	}
	return true;
}

static int get_exponent(uint32_t peak) {
	int exponent = 0;
	while ((peak >> exponent) > MANTISSA_MAX)
		exponent++;
	return exponent;
}

static int find_row_exponent(const int *values, int bands) {
	uint32_t peak = 0;
	for (int i = 0; i < 2 * bands; i++)
		peak |= values[i] < 0 ? -values[i] : values[i];
	return get_exponent(peak);
}

/* bands pairs {re, im} as mantissas, the pairs from bands on zero */
static void write_row(volatile uint32_t *pairs, const int *values, int bands, int exponent) {
	dsp_pack_words(pairs, (const int32_t *) values, BANDS, exponent);
	for (int k = bands; k < BANDS; k++)
		pairs[k] = 0;
}

static uint16_t get_mantissa(int value, int exponent) {
	int mantissa = (value + ((1 << exponent) >> 1)) >> exponent;
	if (mantissa > INT16_MAX)
		return INT16_MAX;
	return mantissa < -INT16_MAX ? -INT16_MAX : mantissa;
}

/* PS_INPUT and PS_MIX. The row goes first: its bands 0..2 make room for the last hybrid subbands. */
static void write_stereo(volatile uint32_t *pairs, const AACDspSlot *slot, int exponent) {
	write_row(pairs + HYBRID_BANDS - HYBRID_QMF_BANDS, slot->bands, slot->nBands, exponent);
	for (uint32_t k = 0; k < HYBRID_BANDS; k++) {
		uint32_t re = get_mantissa(slot->hybrid[k][0], exponent);
		pairs[k] = re | (uint32_t) get_mantissa(slot->hybrid[k][1], exponent) << 16;
	}

	volatile uint32_t *factors = pairs + PS_SUBBANDS;
	for (uint32_t b = 0; b < PARAMETER_BANDS; b++) {
		uint32_t left = slot->mixLeft[b];
		uint32_t right = slot->mixRight[b];
		int gain = slot->gain[b];
		*factors++ = (left & 0xFFFF) | (uint32_t) (((int32_t) left >> 16) * gain >> 15) << 16;
		*factors++ = (right & 0xFFFF) | (uint32_t) (((int32_t) right >> 16) * gain >> 15) << 16;
	}
}

/* Exponent of a stereo frame and of the delay lines: it stays for two frames, until loud values have left the lines. */
static int update_exponent(struct dsp_qmf *qmf, uint32_t peak) {
	int needed = get_exponent(peak);
	int exponent = needed;
	for (uint32_t i = 0; i < DSP_PS_HOLD_FRAMES; i++) {
		if (qmf->needed_exponents[i] > exponent)
			exponent = qmf->needed_exponents[i];
	}
	for (uint32_t i = DSP_PS_HOLD_FRAMES - 1; i > 0; i--)
		qmf->needed_exponents[i] = qmf->needed_exponents[i - 1];
	qmf->needed_exponents[0] = needed;
	return exponent;
}

/* PCM of a slot from its half, silent after a failure. Stereo PCM is interleaved there as in the output. */
static void read_pcm(struct dsp *dsp, uint32_t slot) {
	struct dsp_qmf *qmf = &dsp->qmf;
	const volatile shared_word_t *pairs = (const volatile shared_word_t *) get_half(slot);
	uint32_t words = SLOT_SAMPLES * qmf->channels / 2;
	int16_t *pcm = qmf->pcm[slot];
	bool is_aligned = ((uintptr_t) pcm & 3) == 0;
	if (qmf->channels == 2 && is_aligned && !dsp->has_failed) {
		shared_copy_words((shared_word_t *) pcm, (const shared_word_t *) pairs, words);
		return;
	}

	uint32_t step = qmf->channels == 2 ? 1 : qmf->stride;
	for (uint32_t i = 0; i < words; i++) {
		uint32_t pair = dsp->has_failed ? 0 : pairs[i];
		pcm[2 * i * step] = (int16_t) pair;
		pcm[(2 * i + 1) * step] = (int16_t) (pair >> 16);
	}
}

int dsp_qmf_start(void *context, int channels, unsigned int peak) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_qmf) && !load(dsp))
		return 0;

	struct dsp_qmf *qmf = &dsp->qmf;
	qmf->slots = 0;
	qmf->channels = channels;
	qmf->last_bands = qmf->bands;
	qmf->bands = BANDS_MIN;
	qmf->is_active = true;
	if (channels == 2) {
		int exponent = update_exponent(qmf, peak);
		qmf->shift = qmf->exponent - exponent;
		qmf->exponent = exponent;
	}
	return 1;
}

/* value of the job counter that the next step needs: its half is free, at the end of the frame both are */
static uint16_t get_awaited_job(const struct dsp *dsp) {
	const struct dsp_qmf *qmf = &dsp->qmf;
	return qmf->slots == QMF_FRAME_SLOTS ? dsp->queued : qmf->half_jobs[qmf->slots & 1];
}

bool dsp_qmf_is_ready(const struct dsp *dsp) {
	return dsp->has_failed || dsp->qmf.slots < 2 || dsp_is_done(get_awaited_job(dsp));
}

void dsp_qmf_wait(struct dsp *dsp) {
	if (!dsp->has_failed && dsp->qmf.slots >= 2 && !dsp_wait_done(get_awaited_job(dsp)))
		dsp->has_failed = true;
}

void dsp_qmf_synthesis(void *context, const AACDspSlot *slot_values, short *pcm, int stride) {
	struct dsp *dsp = context;
	struct dsp_qmf *qmf = &dsp->qmf;
	uint32_t slot = qmf->slots++;
	if (slot >= 2)
		read_pcm(dsp, slot - 2);
	qmf->pcm[slot] = pcm;
	qmf->stride = stride;
	if (dsp->has_failed)
		return;

	if (slot_values->nBands > qmf->bands)
		qmf->bands = slot_values->nBands;
	volatile uint16_t *half = get_half(slot);
	volatile uint32_t *pairs = (volatile uint32_t *) half;
	if (qmf->channels == 2) {
		write_stereo(pairs, slot_values, qmf->exponent);
		half[QMF_EXP] = qmf->exponent;
		half[QMF_SHIFT] = slot == 0 ? qmf->shift : 0;
	} else {
		int exponent = find_row_exponent(slot_values->bands, slot_values->nBands);
		write_row(pairs, slot_values->bands, slot_values->nBands, exponent);
		half[QMF_EXP] = exponent;
	}

	/* the delay lines of parametric stereo still have bands of the last frame */
	uint16_t bands = qmf->bands > qmf->last_bands ? qmf->bands : qmf->last_bands;
	const uint16_t record[QMF_RECORD_WORDS] = { WINDOW + (slot & 1) * QMF_HALF_WORDS, qmf->channels, bands };
	if (!dsp_enqueue(dsp, record, QMF_RECORD_WORDS))
		dsp->has_failed = true;
	qmf->half_jobs[slot & 1] = dsp->queued;
}

void dsp_qmf_finish(void *context) {
	struct dsp *dsp = context;
	read_pcm(dsp, QMF_FRAME_SLOTS - 2);
	read_pcm(dsp, QMF_FRAME_SLOTS - 1);
	dsp->qmf.is_active = false;
}

void dsp_qmf_reset(void *context, int ch) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_qmf))
		return;
	bool is_empty = dsp_fill(ch ? QMF_RING1 : QMF_RING0, QMF_RING_WORDS, 0);
	if (ch)
		is_empty = is_empty && dsp_fill(PS_STATE, PS_STATE_WORDS, 0);
	if (!is_empty)
		dsp->has_failed = true;
}
