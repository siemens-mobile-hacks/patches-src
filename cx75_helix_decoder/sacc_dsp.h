#pragma once

#include "sacc.h"
#include "dsp/dsp.h"

/* The player with the DSP, built with HELIX_DSP. Without it sacc_has_dsp() is constant false and no call remains. */
#ifdef HELIX_DSP
	#define SACC_USE_DSP	1
#else
	#define SACC_USE_DSP	0
#endif

struct sacc_dsp {
	struct dsp dsp;
	bool has_sbr;							/* HE-AAC, known from the first frame on */
	bool is_frame_ready;					/* in the other one of frames[] */
	uint8_t frame_index;					/* of the frame in work */
	struct sacc_frame last;					/* frame that the next call delivers */
	int16_t frames[2][SACC_MAX_FRAME_FRAMES * 2] __attribute__((aligned(4)));
};

static inline bool sacc_has_dsp(const struct sacc *sacc) {
	return SACC_USE_DSP && sacc->dsp;
}

/* sets sacc->dsp when the DSP takes the codec */
void sacc_dsp_open(struct sacc *sacc);
void sacc_dsp_close(struct sacc *sacc);

enum sacc_decode_result sacc_dsp_decode_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer);
bool sacc_dsp_deliver_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer);
/* SBR between two frames */
void sacc_dsp_step(struct sacc *sacc);
