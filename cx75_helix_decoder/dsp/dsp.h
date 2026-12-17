#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "link.h"
#include "aac_map.h"
#include "aac_windows.h"
#include "mp3_map.h"
#include "qmf_map.h"

/* Helix on the ARM with its filter banks, dequantization and SBR on the DSP. */

/* ---- MP3 ----
 * The decoder fills granules in RAM; the interrupt of the PCM player loads them into the DSP and lets the DSP write the
 * PCM into the player buffer. Granules are counted from the start of the stream. */

#define DSP_MP3_GRANULES			10
#define DSP_MP3_MAX_SEGMENTS		48			/* per channel */

struct dsp_mp3_channel {
	uint16_t segments;			/* address in the DSP */
	uint16_t long_segments;
	uint16_t short_segments;
	uint16_t block_type;
	uint16_t is_mixed;
	uint16_t shift;
};

/* quantized values (or coefficients) of a granule and what the DSP needs to synthesize it */
struct dsp_mp3_granule {
	uint16_t type;				/* MP3_JOB_* */
	uint8_t channels;
	bool is_mono;
	uint16_t value_words[2];	/* 32-bit words */
	uint16_t segment_words;
	struct dsp_mp3_channel channel[2];
	uint16_t segments[2 * DSP_MP3_MAX_SEGMENTS * MP3_SEGMENT_WORDS] __attribute__((aligned(4)));
	uint32_t values[2][MP3_SLOT_WORDS / 2];
};

struct dsp_mp3 {
	struct dsp_mp3_granule *granules;
	uint32_t staged;			/* granules of the frame in work, not yet written */
	volatile uint32_t written;
	volatile uint32_t loaded;
	uint32_t loaded_channels;	/* of the next granule */
	uint32_t played;
	uint32_t played_frames;		/* of the granule in play */
	bool is_mono[2];			/* per slot */
	bool has_right[2];
};

/* ---- AAC ---- */

#define DSP_AAC_JOBS				2
#define DSP_AAC_FRAME_VALUES		4096		/* HE-AAC, two channels */
#define DSP_OVERLAY_PARTS			2
#define DSP_OVERLAY_RECORD_WORDS	(2 + 3 * DSP_OVERLAY_PARTS)

/* one channel of a frame in work on the DSP */
struct dsp_aac_job {
	uint16_t done;				/* value of the job counter behind it */
	uint16_t slot;
	uint8_t stride;
	uint32_t offset;			/* in the output buffer */
};

struct dsp_aac {
	bool is_started;			/* the first frame runs on the ARM: it shows whether the stream has SBR */
	uint16_t slot_sequence;
	uint16_t dequantize_overlay[DSP_OVERLAY_RECORD_WORDS];
	uint16_t restore_overlay[DSP_OVERLAY_RECORD_WORDS];
	struct {
		bool is_valid;
		uint16_t slot;
		int8_t exponent;
	} dequantized[2];
	int16_t *output;
	uint32_t current_jobs;
	uint32_t pending_jobs;
	struct dsp_aac_job current[DSP_AAC_JOBS];
	struct dsp_aac_job pending[DSP_AAC_JOBS];
	uint64_t peaks[2][64];
	uint16_t operations[AAC_OPERATIONS_WORDS] __attribute__((aligned(4)));
	struct aac_segment segments[AAC_MAX_SEGMENTS] __attribute__((aligned(4)));
};

/* ---- HE-AAC ---- */

struct dsp_sbr {
	enum dsp_image_id overlay;	/* in the regions B and C */
	volatile bool is_active;	/* Helix waits for jobs */
};

#define DSP_PS_HOLD_FRAMES			2

/* high-quality SBR synthesis of the frame in work */
struct dsp_qmf {
	volatile bool is_active;	/* a frame waits for its slots or for their PCM */
	uint16_t slots;				/* handed over */
	uint16_t channels;
	uint16_t stride;			/* of mono PCM */
	uint16_t bands;				/* the most that a slot of the frame has in use */
	uint16_t last_bands;		/* the same for the last frame */
	uint16_t half_jobs[2];		/* job counter behind the job in a half of the window */
	int16_t *pcm[QMF_FRAME_SLOTS];
	/* parametric stereo: exponent of the delay lines, its change with this frame, those that the last frames needed */
	int8_t exponent;
	int8_t shift;
	int8_t needed_exponents[DSP_PS_HOLD_FRAMES];
};

#define DSP_CORE_HOOKS				2

/* a DSP mask ROM that the patch knows */
struct dsp_rom {
	const struct dsp_image *images;
	uint16_t replaced[DSP_CORE_HOOKS];		/* user ROM words under the hooks of the core */
};

struct dsp {
	const struct dsp_rom *rom;
	const struct dsp_codec *codec;
	uint16_t queued;
	volatile bool has_failed;
	struct dsp_mp3 mp3;
	struct dsp_aac aac;
	struct dsp_sbr sbr;
	struct dsp_qmf qmf;
};

extern const struct dsp_codec dsp_codec_mp3;
extern const struct dsp_codec dsp_codec_aac;
extern const struct dsp_codec dsp_codec_sbr;
extern const struct dsp_codec dsp_codec_qmf;

struct _AACDspSlot;

/* Operations for Helix (MP3DspOps of mp3dsp.h, AACDspOps of aacdsp.h), the context is the struct dsp */
extern const struct _MP3DspOps dsp_mp3_ops;
extern const struct _AACDspOps dsp_aac_ops;

/* this codec is loaded and no command has failed */
bool dsp_is_working(const struct dsp *dsp, const struct dsp_codec *codec);

bool dsp_mp3_start(struct dsp *dsp, struct dsp_mp3_granule *granules);
void dsp_mp3_frame_begin(struct dsp *dsp);
void dsp_mp3_frame_commit(struct dsp *dsp);
uint32_t dsp_mp3_get_free_granules(const struct dsp *dsp);
bool dsp_mp3_load_step(struct dsp *dsp);
void dsp_mp3_prepare(struct dsp *dsp);
bool dsp_mp3_play(struct dsp *dsp, volatile int16_t *buffer, uint32_t frames);

bool dsp_aac_start(struct dsp *dsp);
void dsp_aac_frame_begin(struct dsp *dsp, int16_t *output);
void dsp_aac_frame_end(struct dsp *dsp);
void dsp_aac_collect(struct dsp *dsp, int16_t *output);

bool dsp_sbr_start(struct dsp *dsp);
/* with the SBR or the QMF codec the DSP completes a frame while Helix decodes the next one */
bool dsp_sbr_is_loaded(const struct dsp *dsp);
bool dsp_sbr_is_step_due(const struct dsp *dsp);

/* SBR operations of dsp_aac_ops */
int dsp_sbr_idle(void *context);
void dsp_sbr_wait(void *context);
int dsp_sbr_analysis(void *context, int ch, const int *samples, int fraction_bits, int bands, int half);
void dsp_sbr_pack_result(void *context, int bands, int *covariances, signed char *exponents);
void dsp_sbr_patch(void *context, int first_band, int bands, int first_row, int end_row, const short *patches,
	int envelopes, const short *borders);
void dsp_sbr_patch_result(void *context, int bands, int envelopes, unsigned int *energies, signed char *exponents);
void dsp_sbr_gain(void *context, int first_band, int bands, int first_row, int end_row, int envelopes,
	const short *gains, const short *sines, const signed char *output_exponents, int noise_index, int sine_phase);
void dsp_sbr_synthesis(void *context, int ch, int bands_before, int border, int bands_from, int exponent);
void dsp_sbr_pcm(void *context, int ch, short *output, int stride, int is_mix);

/* high-quality SBR operations of dsp_aac_ops */
int dsp_qmf_start(void *context, int channels, unsigned int peak);
void dsp_qmf_synthesis(void *context, const struct _AACDspSlot *slot_values, short *pcm, int stride);
void dsp_qmf_finish(void *context);
/* for the next slot or for the end of the frame */
bool dsp_qmf_is_ready(const struct dsp *dsp);
void dsp_qmf_wait(struct dsp *dsp);
void dsp_qmf_reset(void *context, int ch);
