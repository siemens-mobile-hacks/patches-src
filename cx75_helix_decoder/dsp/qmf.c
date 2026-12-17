#include "dsp.h"
#include "pack.h"
#include "qmf_map.h"
#include "qmf_tables.h"

/* High-quality SBR of a mono element or of parametric stereo: the synthesis QMF of every time slot on the DSP
 * (qmf*() of aacdsp.h). One job per frame takes the slots from the two halves of the window as the ARM writes
 * them, and leaves the PCM of a slot in its half: the ARM reads it when it writes the slot after next there, the last
 * two in dsp_qmf_finish(). No command passes per slot. A failure sets has_failed: the rest of the frame comes out
 * silent, the ARM takes the following frames. */

#define BANDS				64
#define SLOT_SAMPLES		64
#define MATRIX_ROWS			32
#define MATRIX_ROW_WORDS	(2 * BANDS)
#define MATRIX_PART_ROWS	(WINDOW_WORDS / MATRIX_ROW_WORDS)
#define MANTISSA_MAX		32766		/* rounded mantissas stay within +-32767 */
#define DONE_WAIT_LOOPS		3000000

static const struct dsp_table qmf_tables[] = {
	{ QMF_WINDOW, sizeof(qmf_window) / sizeof(qmf_window[0]), qmf_window },
};

static const struct dsp_fill qmf_fills[] = {
	{ QMF_RING0, 2 * QMF_RING_WORDS, 0 },
	{ QMF_POS0, 2, 0 },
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

/* QMF_ROWS: the parts of the matrix in the free pages of the DSP */
static uint16_t get_row_address(uint32_t n) {
	if (n < 8)
		return QMF_MATRIX0 + n * MATRIX_ROW_WORDS;
	if (n < 24)
		return QMF_MATRIX1 + (n - 8) * MATRIX_ROW_WORDS;
	return QMF_MATRIX2 + (n - 24) * MATRIX_ROW_WORDS;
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
		for (uint32_t row = 0; row < MATRIX_PART_ROWS; row++) {
			uint16_t src = WINDOW + row * MATRIX_ROW_WORDS;
			if (!dsp_copy(get_row_address(first + row), MATRIX_ROW_WORDS, src))
				return false;
		}
	}

	uint16_t rows[MATRIX_ROWS];
	for (uint32_t n = 0; n < MATRIX_ROWS; n++)
		rows[n] = get_row_address(n);
	return dsp_write(QMF_ROWS, rows, MATRIX_ROWS);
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
	if (!write_matrix()) {
		dsp_unload_codec(dsp);
		return false;
	}
	return true;
}

/* bands pairs {re, im} as mantissas with one exponent, the pairs from bands on zero */
static int write_row(volatile uint16_t *dst, const int *values, int bands) {
	uint32_t peak = 0;
	for (int i = 0; i < 2 * bands; i++)
		peak |= values[i] < 0 ? -values[i] : values[i];
	int exponent = 0;
	while ((peak >> exponent) > MANTISSA_MAX)
		exponent++;

	volatile uint32_t *pairs = (volatile uint32_t *) dst;
	dsp_pack_words(pairs, (const int32_t *) values, BANDS, exponent);
	for (int k = bands; k < BANDS; k++)
		pairs[k] = 0;
	return exponent;
}

static bool wait_slot(uint32_t slot) {
	volatile uint16_t *done = get_half(slot) + QMF_DONE;
	for (uint32_t spin = 0; spin < DONE_WAIT_LOOPS; spin++) {
		if (*done == slot + 1)
			return true;
	}
	return false;
}

/* PCM of a slot from its half, silent after a failure */
static void read_pcm(struct dsp *dsp, uint32_t slot) {
	struct dsp_qmf *qmf = &dsp->qmf;
	if (!dsp->has_failed && !wait_slot(slot))
		dsp->has_failed = true;
	volatile uint32_t *pairs = (volatile uint32_t *) get_half(slot);
	int16_t *pcm = qmf->pcm[slot];
	uint32_t step = qmf->channels == 2 ? 1 : qmf->stride;
	for (uint32_t i = 0; i < SLOT_SAMPLES * qmf->channels / 2; i++) {
		uint32_t pair = dsp->has_failed ? 0 : pairs[i];
		pcm[2 * i * step] = (int16_t) pair;
		pcm[(2 * i + 1) * step] = (int16_t) (pair >> 16);
	}
}

int dsp_qmf_start(void *context, int channels) {
	struct dsp *dsp = context;
	if (!dsp_is_working(dsp, &dsp_codec_qmf) && !load(dsp))
		return 0;

	dsp->qmf.slots = 0;
	dsp->qmf.channels = channels;
	for (uint32_t half = 0; half < 2; half++) {
		get_half(half)[QMF_SEQ] = 0;
		get_half(half)[QMF_DONE] = 0;
	}
	const uint16_t record[QMF_RECORD_WORDS] = { channels };
	if (!dsp_enqueue(dsp, record, QMF_RECORD_WORDS)) {
		dsp->has_failed = true;
		return 0;
	}
	return 1;
}

void dsp_qmf_synthesis(void *context, const int *left, const int *right, int bands, short *pcm, int stride) {
	struct dsp *dsp = context;
	struct dsp_qmf *qmf = &dsp->qmf;
	uint32_t slot = qmf->slots++;
	if (slot >= 2)
		read_pcm(dsp, slot - 2);
	qmf->pcm[slot] = pcm;
	qmf->stride = stride;
	if (dsp->has_failed)
		return;

	volatile uint16_t *half = get_half(slot);
	half[QMF_EXP0] = write_row(half, left, bands);
	if (right)
		half[QMF_EXP1] = write_row(half + QMF_ROW_WORDS, right, bands);
	half[QMF_SEQ] = slot + 1;
}

void dsp_qmf_finish(void *context) {
	struct dsp *dsp = context;
	read_pcm(dsp, QMF_FRAME_SLOTS - 2);
	read_pcm(dsp, QMF_FRAME_SLOTS - 1);
	if (!dsp->has_failed && !dsp_wait_done(dsp->queued))
		dsp->has_failed = true;
	if (dsp->has_failed) {
		get_half(0)[QMF_SEQ] = QMF_END;
		get_half(1)[QMF_SEQ] = QMF_END;
	}
}

void dsp_qmf_reset(void *context, int ch) {
	struct dsp *dsp = context;
	if (dsp_is_working(dsp, &dsp_codec_qmf) && !dsp_fill(ch ? QMF_RING1 : QMF_RING0, QMF_RING_WORDS, 0))
		dsp->has_failed = true;
}
