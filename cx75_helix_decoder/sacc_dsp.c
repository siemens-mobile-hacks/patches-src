#include <stdlib.h>
#include <string.h>
#include "sacc_dsp.h"

_Static_assert(DSP_MP3_GRANULES * sizeof(struct dsp_mp3_granule) <= sizeof(((struct sacc *) 0)->pcm), "granules");
_Static_assert(DSP_AAC_FRAME_VALUES == SACC_MAX_FRAME_FRAMES * 2, "AAC frame size");

void sacc_dsp_open(struct sacc *sacc) {
	struct sacc_dsp *dsp = malloc(sizeof(*dsp));
	if (!dsp)
		return;
	memset(dsp, 0, offsetof(struct sacc_dsp, frames));
	if (dsp_open(&dsp->dsp)) {
		struct dsp_mp3_granule *granules = (struct dsp_mp3_granule *) sacc->pcm;
		if (sacc->aac && dsp_aac_start(&dsp->dsp)) {
			AACSetDsp(sacc->aac_decoder, &dsp_aac_ops, &dsp->dsp);
			sacc->dsp = dsp;
			return;
		}
		if (!sacc->aac && dsp_mp3_start(&dsp->dsp, granules)) {
			MP3SetDsp(sacc->mp3, &dsp_mp3_ops, &dsp->dsp);
			sacc->dsp = dsp;
			return;
		}
		dsp_close(&dsp->dsp);
	}
	free(dsp);
}

void sacc_dsp_close(struct sacc *sacc) {
	if (sacc->aac) {
		AACSetDsp(sacc->aac_decoder, NULL, NULL);
	} else {
		MP3SetDsp(sacc->mp3, NULL, NULL);
	}
	dsp_close(&sacc->dsp->dsp);
	free(sacc->dsp);
	sacc->dsp = NULL;
}

/* An AAC frame comes out one call after its decoding: its channels were queued to the DSP, or its PCM waits in
 * frames[]. */
bool sacc_dsp_deliver_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	struct sacc_dsp *dsp = sacc->dsp;
	if (dsp->dsp.aac.pending_jobs) {
		dsp_aac_collect(&dsp->dsp, buffer);
	} else if (dsp->is_frame_ready) {
		memcpy(buffer, dsp->frames[dsp->frame_index ^ 1], dsp->last.frames * dsp->last.channels * sizeof(int16_t));
		dsp->is_frame_ready = false;
	} else {
		return false;
	}
	*frame = dsp->last;
	return true;
}

/* Helix finishes the SBR of a frame on the DSP while it decodes the core of the next one, so a frame is complete only
 * then. */
static enum sacc_decode_result decode_aac_sbr(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	struct sacc_dsp *dsp = sacc->dsp;
	struct sacc_frame current;
	enum sacc_decode_result result = sacc_decode_aac(sacc, &current, dsp->frames[dsp->frame_index]);
	if (result != SACC_DECODE_FRAME)
		AACDspFinish(sacc->aac_decoder);
	bool is_delivered = sacc_dsp_deliver_aac(sacc, frame, buffer);
	if (result == SACC_DECODE_FRAME) {
		dsp->last = current;
		dsp->is_frame_ready = true;
		dsp->frame_index ^= 1;
		result = SACC_DECODE_SKIPPED;
	}
	return is_delivered ? SACC_DECODE_FRAME : result;
}

static enum sacc_decode_result decode_aac_lc(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	struct sacc_dsp *dsp = sacc->dsp;
	struct sacc_frame current;
	bool is_delivered = sacc_dsp_deliver_aac(sacc, frame, buffer);
	dsp->frame_index = 0;
	dsp_aac_frame_begin(&dsp->dsp, dsp->frames[0]);
	enum sacc_decode_result result = sacc_decode_aac(sacc, &current, dsp->frames[0]);
	if (result == SACC_DECODE_FRAME) {
		AACFrameInfo info;
		AACGetLastFrameInfo(sacc->aac_decoder, &info);
		dsp->has_sbr = info.sampRateOut != info.sampRateCore;
		dsp->dsp.aac.is_started = true;
		dsp->last = current;
		dsp->frame_index = 1;
		if (dsp->dsp.aac.current_jobs) {
			dsp_aac_frame_end(&dsp->dsp);
		} else {
			dsp->is_frame_ready = true;
		}
		result = SACC_DECODE_SKIPPED;
	}
	return is_delivered ? SACC_DECODE_FRAME : result;
}

enum sacc_decode_result sacc_dsp_decode_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	struct sacc_dsp *dsp = sacc->dsp;
	if (dsp->has_sbr && dsp->dsp.codec == &dsp_codec_aac) {
		bool is_delivered = sacc_dsp_deliver_aac(sacc, frame, buffer);
		dsp_sbr_start(&dsp->dsp);
		if (is_delivered)
			return SACC_DECODE_FRAME;
	}
	if (dsp_is_working(&dsp->dsp, &dsp_codec_sbr))
		return decode_aac_sbr(sacc, frame, buffer);
	if (dsp_is_working(&dsp->dsp, &dsp_codec_aac))
		return decode_aac_lc(sacc, frame, buffer);
	/* the QMF codec or a failure: the frame of the SBR codec that is still waiting first */
	if (sacc_dsp_deliver_aac(sacc, frame, buffer))
		return SACC_DECODE_FRAME;
	return sacc_decode_aac(sacc, frame, buffer);
}

void sacc_dsp_step(struct sacc *sacc) {
	AACDspStep(sacc->aac_decoder);
}
