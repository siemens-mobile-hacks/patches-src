#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "pcm.h"
#include "sacc.h"
#include "sacc_dsp.h"
#include "shared_ram.h"

/*
 * Software replacement of the Epson SACC MP3/AAC chip behind the SDD SACC job API of CX75:
 * mpegplayer keeps parsing files, cutting them into 4 KiB chunks and tracking the position,
 * Helix decodes in the SACC process (cepid 0x3600) and the DSP PCM player outputs the result.
 */

#define SACC_CEPID				0x3600
#define SACC_INPUT_REQUEST_FREE	(2 * SACC_CHUNK_SIZE)
#define SACC_PCM_START_FRAMES	6144
#define SACC_DSP_BLOCK_FRAMES	0xA0
#define SACC_HISR_SLOTS			10
#define SACC_DECODE_BATCH		8
#define CPU_CLOCK_CLIENT_HIGH	2

enum sacc_job_id {
	SACC_JOB_AUDIO_CONFIG,
	SACC_JOB_AUDIO_CONFIG_I2S,
	SACC_JOB_MUTE,
	SACC_JOB_MP3_START,
	SACC_JOB_MP3_DATA,
	SACC_JOB_MP3_PAUSE,
	SACC_JOB_MP3_STOP,
	SACC_JOB_MP3_ABORT,
	SACC_JOB_AAC_START,
	SACC_JOB_AAC_DATA,
	SACC_JOB_AAC_PAUSE,
	SACC_JOB_AAC_STOP,
	SACC_JOB_AAC_ABORT,
	SACC_JOB_POSTFILTER,
	SACC_JOB_VOLUME,
};

enum sacc_msg_id {
	SACC_MSG_DECODE = 0x40,
	SACC_MSG_OUTPUT_DRAINED,
	SACC_MSG_JOB,
	SACC_MSG_DSP_STEP,
};

enum sacc_job_result {
	SACC_JOB_OK,
};

enum dsp_cmd {
	DSP_CMD_DCONF_2S = 0x25,
};

enum dsp_int {
	DSP_INT_PCM_DATA = 8,
};

struct sacc_job {
	void *session;
	uint8_t id;
	uint8_t unknown_05[3];
	union {
		uint8_t flag;
		struct {
			uint16_t size;
			uint16_t unknown_0a;
			const uint8_t *data;
		} chunk;
	};
	uint8_t unknown_10[0xEE - 0x10];
	uint8_t result;
	uint8_t unknown_ef;
	uint16_t error;
};
_Static_assert(offsetof(struct sacc_job, result) == 0xEE, "sacc_job layout");

struct aud_hisr_slot {
	uint16_t cepid;
	uint16_t unknown_02;
	void (*callback)(void);
	uint32_t enabled;
};

typedef void sddsacc_ind_ready_t(uint32_t frames, uint32_t unknown, uint32_t rate);
typedef void *msg_alloc_t(void **msg, uint32_t cepid, uint32_t id, uint32_t size);
typedef void dsp_send_cmd_t(uint32_t cmd, const uint16_t *words, uint32_t count, uint32_t unknown);

#define sddsacc_ind_mp3_ready		((sddsacc_ind_ready_t *) ADDR_sddsacc_ind_mp3_ready)
#define sddsacc_ind_aac_ready		((sddsacc_ind_ready_t *) ADDR_sddsacc_ind_aac_ready)
#define sddsacc_ind_output_finished	((void (*)(void)) ADDR_sddsacc_ind_output_finished)
#define sddsacc_ind_postfilter_done	((void (*)(void)) ADDR_sddsacc_ind_postfilter_done)
#define sddsacc_ind_volume_done		((void (*)(void)) ADDR_sddsacc_ind_volume_done)
#define sddsacc_ind_mute_done		((void (*)(void)) ADDR_sddsacc_ind_mute_done)
#define sddsacc_process				((void (*)(void **msg)) ADDR_sddsacc_process)
/* selectors of the applied audio script path */
#define audio_path_config			((const volatile uint8_t *) ADDR_audio_path_config)
#define msg_alloc					((msg_alloc_t *) ADDR_msg_alloc)
#define msg_send					((void (*)(void **msg)) ADDR_msg_send)
#define msg_get_id					((uint16_t (*)(void **msg)) ADDR_msg_get_id)
#define msg_get_payload				((void *(*)(void **msg)) ADDR_msg_get_payload)
#define dsp_send_cmd				((dsp_send_cmd_t *) ADDR_dsp_send_cmd)
#define dsp_raise_int				((void (*)(uint32_t irq)) ADDR_dsp_raise_int)
#define dsp_get_pcm_play_buffer		((volatile int16_t *(*)(void)) ADDR_dsp_get_pcm_play_buffer)
#define set_cpu_clock_hi			((void (*)(int client)) ADDR_set_cpu_clock_hi)
#define set_cpu_clock_low			((void (*)(int client)) ADDR_set_cpu_clock_low)
#define aud_hisr_group0				((struct aud_hisr_slot *) ADDR_aud_hisr_group0)

void *calloc(size_t count, size_t size) {
	void *ptr = malloc(count * size);
	if (ptr)
		memset(ptr, 0, count * size);
	return ptr;
}

static void sacc_post(uint32_t id) {
	void *msg;
	msg_alloc(&msg, SACC_CEPID, id, 0);
	msg_send(&msg);
}

static void sacc_schedule_decode(struct sacc *sacc) {
	if (sacc->decode_pending)
		return;
	sacc->decode_pending = true;
	sacc_post(SACC_MSG_DECODE);
}

static uint32_t sacc_pcm_free(const struct sacc *sacc) {
	return SACC_PCM_FRAMES - (sacc->pcm_write - sacc->pcm_read);
}

/* An L/R frame goes as one 32-bit word. A DSP buffer that is not word aligned takes 16-bit stores. */
static void sacc_copy_frames(volatile int16_t *dst, const int16_t *src, uint32_t frames) {
	if (((uintptr_t) dst & 3) == 0) {
		shared_copy_words((volatile shared_word_t *) dst, (const shared_word_t *) src, frames);
	} else {
		for (uint32_t i = 0; i < frames * 2; i++)
			dst[i] = src[i];
	}
}

static void sacc_clear_frames(volatile int16_t *dst, uint32_t frames) {
	if (((uintptr_t) dst & 3) == 0) {
		shared_clear_words((volatile shared_word_t *) dst, frames);
	} else {
		for (uint32_t i = 0; i < frames * 2; i++)
			dst[i] = 0;
	}
}

/* MP3 synthesized by the DSP: pcm[] holds granules, pcm_write and pcm_read only count frames */
static bool sacc_is_dsp_mp3(const struct sacc *sacc) {
	return sacc_has_dsp(sacc) && !sacc->aac;
}

static bool sacc_has_room(const struct sacc *sacc, uint32_t frames) {
	if (sacc_is_dsp_mp3(sacc))
		return dsp_mp3_get_free_granules(&sacc->dsp->dsp) >= 2 * frames;
	return sacc_pcm_free(sacc) >= frames * SACC_MAX_FRAME_FRAMES;
}

static bool sacc_is_buffered(const struct sacc *sacc) {
	if (sacc_is_dsp_mp3(sacc))
		return !sacc_has_room(sacc, 1);
	return sacc->pcm_write - sacc->pcm_read >= SACC_PCM_START_FRAMES;
}

static void sacc_hisr(void) {
	struct sacc *sacc = sacc_state;
	if (!sacc)
		return;

	volatile int16_t *block = sacc->dsp_buffer;
	uint32_t available = sacc->pcm_write - sacc->pcm_read;

	if (available < SACC_DSP_BLOCK_FRAMES) {
		sacc_clear_frames(block, SACC_DSP_BLOCK_FRAMES);
	} else if (sacc_is_dsp_mp3(sacc)) {
		if (dsp_mp3_play(&sacc->dsp->dsp, block, SACC_DSP_BLOCK_FRAMES)) {
			sacc->pcm_read += SACC_DSP_BLOCK_FRAMES;
		} else {
			sacc_clear_frames(block, SACC_DSP_BLOCK_FRAMES);
		}
	} else {
		uint32_t pos = sacc->pcm_read % SACC_PCM_FRAMES;
		uint32_t first = SACC_PCM_FRAMES - pos;
		if (first > SACC_DSP_BLOCK_FRAMES)
			first = SACC_DSP_BLOCK_FRAMES;
		sacc_copy_frames(block, &sacc->pcm[pos * 2], first);
		sacc_copy_frames(block + first * 2, sacc->pcm, SACC_DSP_BLOCK_FRAMES - first);
		sacc->pcm_read += SACC_DSP_BLOCK_FRAMES;
	}
	dsp_raise_int(DSP_INT_PCM_DATA);

	if (sacc_is_dsp_mp3(sacc))
		dsp_mp3_load_step(&sacc->dsp->dsp);
	if (sacc_has_dsp(sacc) && dsp_sbr_is_step_due(&sacc->dsp->dsp) && !sacc->dsp_step_pending) {
		sacc->dsp_step_pending = true;
		sacc_post(SACC_MSG_DSP_STEP);
	}
	/* frame by frame with the SBR on the DSP: its jobs run in the time between two frames */
	bool is_dsp_sbr = sacc_has_dsp(sacc) && sacc->dsp->dsp.codec == &dsp_codec_sbr;
	if (!sacc->decoder_done && sacc_has_room(sacc, is_dsp_sbr ? 1 : 2))
		sacc_schedule_decode(sacc);
	if (sacc->decoder_done && sacc->pcm_write - sacc->pcm_read < SACC_DSP_BLOCK_FRAMES && !sacc->drained_pending) {
		sacc->drained_pending = true;
		sacc_post(SACC_MSG_OUTPUT_DRAINED);
	}
}

static void sacc_send_dconf_2s(const struct sacc *sacc, uint16_t enable) {
	const struct pcm_rate *rate = &pcm_rates[sacc->rate];
	uint16_t words[] = {
		0x000C, 0x0001, enable, 0x0047, 0x1010, 0x0659,
		rate->i2s_mul, rate->i2s_div, 0x0015, PCM_I2S_MODE_STEREO, 0x0808,
	};
	dsp_send_cmd(DSP_CMD_DCONF_2S, words, sizeof(words) / sizeof(words[0]), 2);
}

static void sacc_stream_start(struct sacc *sacc) {
	/* the DSP takes commands from one context at a time: it is filled before the interrupt runs */
	if (sacc_is_dsp_mp3(sacc))
		dsp_mp3_prepare(&sacc->dsp->dsp);

	for (int i = 1; i < SACC_HISR_SLOTS; i++) {
		struct aud_hisr_slot *slot = &aud_hisr_group0[i];
		if (slot->callback)
			continue;
		slot->cepid = SACC_CEPID;
		slot->callback = sacc_hisr;
		slot->enabled = 1;
		sacc->hisr_slot = slot;
		break;
	}
	if (!sacc->hisr_slot)
		return;

	sacc->dsp_buffer = dsp_get_pcm_play_buffer();
	sacc->streaming = true;
	set_cpu_clock_hi(CPU_CLOCK_CLIENT_HIGH);
	sacc_hisr();
	sacc_send_dconf_2s(sacc, 3);
}

static void sacc_stream_stop(struct sacc *sacc) {
	if (!sacc->streaming)
		return;
	sacc_send_dconf_2s(sacc, 0);
	sacc->hisr_slot->enabled = 0;
	sacc->hisr_slot->callback = NULL;
	sacc->hisr_slot = NULL;
	sacc->streaming = false;
	set_cpu_clock_low(CPU_CLOCK_CLIENT_HIGH);
}

static uint8_t *sacc_input_data(struct sacc *sacc) {
	return sacc->input + sacc->input_pos;
}

static int sacc_input_left(const struct sacc *sacc) {
	return sacc->input_size - sacc->input_pos;
}

static void sacc_report_ready(struct sacc *sacc) {
	uint32_t frames = sacc->pcm_read - sacc->frames_reported;
	int rate = sacc->rate < 0 ? 7 : sacc->rate;

	sacc->frames_reported += frames;
	sacc->chunk_requested = true;
	if (sacc->aac) {
		sddsacc_ind_aac_ready(frames, 0, rate);
	} else {
		sddsacc_ind_mp3_ready(frames, 0, rate);
	}
}

static void sacc_request_chunk(struct sacc *sacc) {
	if (sacc->chunk_requested || sacc->input_end)
		return;
	if (SACC_INPUT_SIZE - sacc_input_left(sacc) < SACC_INPUT_REQUEST_FREE)
		return;
	sacc_report_ready(sacc);
}

/* The decoders write 16-bit interleaved output, the layout of the ring: a frame is decoded straight into the ring when
 * it fits before the end, otherwise into frame[] and copied. Decoding starts only with two frames free, and the HISR
 * reads only up to pcm_write, so the space is not in use. */
static int16_t *sacc_frame_buffer(struct sacc *sacc) {
	uint32_t pos = sacc->pcm_write % SACC_PCM_FRAMES;

	if (pos + SACC_MAX_FRAME_FRAMES <= SACC_PCM_FRAMES)
		return &sacc->pcm[pos * 2];
	return sacc->frame;
}

static void sacc_write_pcm(struct sacc *sacc, const struct sacc_frame *frame, int16_t *buffer) {
	if (buffer != sacc->frame) {
		/* in the ring already: a mono frame is spread to both channels from the end, so no sample is overwritten
		 * before it is read */
		if (frame->channels == 1) {
			for (int i = frame->frames - 1; i >= 0; i--) {
				int16_t sample = buffer[i];
				buffer[i * 2] = sample;
				buffer[i * 2 + 1] = sample;
			}
		}
	} else {
		for (int i = 0; i < frame->frames; i++) {
			uint32_t pos = (sacc->pcm_write + i) % SACC_PCM_FRAMES;
			int16_t left = buffer[i * frame->channels];
			sacc->pcm[pos * 2] = left;
			sacc->pcm[pos * 2 + 1] = frame->channels == 2 ? buffer[i * 2 + 1] : left;
		}
	}
	sacc->pcm_write += frame->frames;
}

static void sacc_write_frame(struct sacc *sacc, const struct sacc_frame *frame, int16_t *buffer) {
	if (sacc->rate < 0)
		sacc->rate = pcm_rate_find(frame->sample_rate);
	if (sacc->rate < 0 || frame->channels > 2)
		return;
	if (sacc_is_dsp_mp3(sacc)) {
		dsp_mp3_frame_commit(&sacc->dsp->dsp);
		sacc->pcm_write += frame->frames;
	} else {
		sacc_write_pcm(sacc, frame, buffer);
	}
}

static enum sacc_decode_result sacc_decode_mp3(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	unsigned char *data = sacc_input_data(sacc);
	int left = sacc_input_left(sacc);
	int err = MP3Decode(sacc->mp3, &data, &left, buffer, 0);
	if (err == ERR_MP3_INDATA_UNDERFLOW)
		return SACC_DECODE_NEED_DATA;
	if (err != ERR_MP3_NONE && err != ERR_MP3_MAINDATA_UNDERFLOW) {
		sacc->input_pos++;
		return SACC_DECODE_SKIPPED;
	}
	sacc->input_pos = data - sacc->input;
	if (err == ERR_MP3_MAINDATA_UNDERFLOW)
		return SACC_DECODE_SKIPPED;

	MP3FrameInfo info;
	MP3GetLastFrameInfo(sacc->mp3, &info);
	frame->channels = info.nChans;
	frame->sample_rate = info.samprate;
	frame->frames = info.outputSamps / info.nChans;
	return SACC_DECODE_FRAME;
}

enum sacc_decode_result sacc_decode_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	unsigned char *data = sacc_input_data(sacc);
	int left = sacc_input_left(sacc);
	int err = AACDecode(sacc->aac_decoder, &data, &left, buffer);
	if (err == ERR_AAC_INDATA_UNDERFLOW)
		return SACC_DECODE_NEED_DATA;
	if (err != ERR_AAC_NONE) {
		sacc->input_pos++;
		return SACC_DECODE_SKIPPED;
	}
	sacc->input_pos = data - sacc->input;

	AACFrameInfo info;
	AACGetLastFrameInfo(sacc->aac_decoder, &info);
	frame->channels = info.nChans;
	frame->sample_rate = info.sampRateOut;
	frame->frames = info.outputSamps / info.nChans;
	return SACC_DECODE_FRAME;
}

/* audio script selectors of the applied path: WiredAcc (selector 1) and DL_Dest (selector 5) */
#define AUDIO_PATH_WIRED_ACC		0
#define AUDIO_PATH_DL_DEST			4

enum audio_wired_acc {
	AUDIO_WIRED_ACC_HEADSET_STEREO = 8,
	AUDIO_WIRED_ACC_HEADSET_FM = 11,
	AUDIO_WIRED_ACC_MP3_PLAYER = 12,
	AUDIO_WIRED_ACC_MOBILE_SOUND = 18,
};

enum audio_dl_dest {
	AUDIO_DL_DEST_WIRE = 3,
	AUDIO_DL_DEST_SPEAKER_WIRE = 5,
	AUDIO_DL_DEST_SPEAKER_BT_WIRE = 6,
	AUDIO_DL_DEST_BT_WIRE = 7,
};

/* Two channels reach the listener only through a stereo wired accessory; the loudspeaker, mono headsets and BT voice
 * play one channel. */
static bool sacc_output_is_stereo(void) {
	switch (audio_path_config[AUDIO_PATH_DL_DEST]) {
		case AUDIO_DL_DEST_WIRE:
		case AUDIO_DL_DEST_SPEAKER_WIRE:
		case AUDIO_DL_DEST_SPEAKER_BT_WIRE:
		case AUDIO_DL_DEST_BT_WIRE:
			break;

		default:
			return false;
	}

	switch (audio_path_config[AUDIO_PATH_WIRED_ACC]) {
		case AUDIO_WIRED_ACC_HEADSET_STEREO:
		case AUDIO_WIRED_ACC_HEADSET_FM:
		case AUDIO_WIRED_ACC_MP3_PLAYER:
		case AUDIO_WIRED_ACC_MOBILE_SOUND:
			return true;

		default:
			return false;
	}
}

/* Decodes one frame; false when more input is needed or the stream has ended. */
static bool sacc_decode_frame(struct sacc *sacc) {
	uint8_t *data = sacc_input_data(sacc);
	int left = sacc_input_left(sacc);
	int sync = 0;
	if (!sacc->aac) {
		sync = MP3FindSyncWord(data, left);
	} else if (!sacc->adif) {
		sync = AACFindSyncWord(data, left);
	}
	if (sync < 0) {
		if (left > 3)
			sacc->input_pos += left - 3;
		return false;
	}
	sacc->input_pos += sync;

	bool stereo = sacc_output_is_stereo();
	if (sacc->aac) {
		AACSetPSEnable(sacc->aac_decoder, stereo);
		AACSetDownmix(sacc->aac_decoder, !stereo);
	} else {
		MP3SetDownmix(sacc->mp3, !stereo);
	}

	struct sacc_frame frame;
	enum sacc_decode_result result;
	bool is_dsp_mp3 = sacc_is_dsp_mp3(sacc);
	int16_t *buffer = is_dsp_mp3 ? sacc->frame : sacc_frame_buffer(sacc);
	if (is_dsp_mp3)
		dsp_mp3_frame_begin(&sacc->dsp->dsp);
	if (!sacc->aac) {
		result = sacc_decode_mp3(sacc, &frame, buffer);
	} else if (sacc_has_dsp(sacc)) {
		result = sacc_dsp_decode_aac(sacc, &frame, buffer);
	} else {
		result = sacc_decode_aac(sacc, &frame, buffer);
	}

	if (result == SACC_DECODE_NEED_DATA)
		return false;
	if (result == SACC_DECODE_SKIPPED)
		return true;

	sacc_write_frame(sacc, &frame, buffer);
	return true;
}

/* the DSP delivers AAC frames later than Helix decodes them: the rest at the end of the stream */
static bool sacc_flush_frame(struct sacc *sacc) {
	if (!sacc_has_dsp(sacc) || !sacc->aac)
		return false;
	struct sacc_frame frame;
	int16_t *buffer = sacc_frame_buffer(sacc);
	if (!sacc_dsp_deliver_aac(sacc, &frame, buffer))
		return false;
	sacc_write_frame(sacc, &frame, buffer);
	return true;
}

static void sacc_finish_output(struct sacc *sacc) {
	if (sacc->output_finished)
		return;
	sacc->output_finished = true;
	sddsacc_ind_output_finished();
}

static void sacc_decode(struct sacc *sacc) {
	sacc->decode_pending = false;
	int frames = 0;
	while (!sacc->decoder_done && sacc_has_room(sacc, 1)) {
		if (frames == SACC_DECODE_BATCH) {
			sacc_schedule_decode(sacc);
			break;
		}
		if (!sacc_decode_frame(sacc)) {
			if (sacc->input_end && sacc_flush_frame(sacc))
				continue;
			sacc->decoder_done = sacc->input_end;
			break;
		}
		frames++;
	}
	sacc_request_chunk(sacc);

	if (sacc->streaming || sacc->paused || sacc->output_finished)
		return;
	if (sacc->rate >= 0 && (sacc_is_buffered(sacc) || sacc->decoder_done))
		sacc_stream_start(sacc);
	if (sacc->decoder_done && !sacc->streaming)
		sacc_finish_output(sacc);
}

static void sacc_output_drained(struct sacc *sacc) {
	sacc_stream_stop(sacc);
	sacc_finish_output(sacc);
}

static void sacc_handle_job(const struct sacc_job *job);

/* Messages of the stock SDD SACC process (power up and standby of the SACC chip) keep going to its handler. */
void sacc_process(void **msg) {
	struct sacc *sacc = sacc_state;

	switch (msg_get_id(msg)) {
		case SACC_MSG_JOB:
			sacc_handle_job(msg_get_payload(msg));
			break;

		case SACC_MSG_DECODE:
			if (sacc)
				sacc_decode(sacc);
			break;

		case SACC_MSG_DSP_STEP:
			if (sacc && sacc_has_dsp(sacc) && sacc->dsp_step_pending) {
				sacc->dsp_step_pending = false;
				sacc_dsp_step(sacc);
			}
			break;

		case SACC_MSG_OUTPUT_DRAINED:
			if (sacc)
				sacc_output_drained(sacc);
			break;

		default:
			sddsacc_process(msg);
			break;
	}
}

static void sacc_close(void) {
	struct sacc *sacc = sacc_state;
	if (!sacc)
		return;
	sacc_stream_stop(sacc);
	if (sacc_has_dsp(sacc))
		sacc_dsp_close(sacc);
	sacc_state = NULL;
	if (sacc->mp3)
		MP3FreeDecoder(sacc->mp3);
	if (sacc->aac_decoder)
		AACFreeDecoder(sacc->aac_decoder);
	free(sacc);
}

static void sacc_open(bool aac) {
	sacc_close();
	struct sacc *sacc = malloc(sizeof(*sacc));
	if (!sacc)
		return;
	memset(sacc, 0, offsetof(struct sacc, input));
	sacc->aac = aac;
	sacc->rate = -1;
	if (aac) {
		sacc->aac_decoder = AACInitDecoder();
	} else {
		sacc->mp3 = MP3InitDecoder();
	}
	if (!sacc->mp3 && !sacc->aac_decoder) {
		free(sacc);
		return;
	}
	if (SACC_USE_DSP)
		sacc_dsp_open(sacc);
	sacc_state = sacc;
}

static void sacc_write_chunk(const struct sacc_job *job) {
	struct sacc *sacc = sacc_state;
	if (!sacc)
		return;

	sacc->chunk_requested = false;
	if (job->chunk.size == 0) {
		sacc->input_end = true;
	} else {
		/* an ADIF stream has one header for the file and no frame sync words: Helix reads it from the start */
		if (!sacc->input_started) {
			const uint8_t *head = job->chunk.data;
			sacc->input_started = true;
			bool is_adif = head[0] == 'A' && head[1] == 'D' && head[2] == 'I' && head[3] == 'F';
			sacc->adif = sacc->aac && job->chunk.size >= 4 && is_adif;
		}
		/* the decoder reads from input_pos on: move the rest down only when the chunk does not fit behind it */
		if (sacc->input_size + job->chunk.size > SACC_INPUT_SIZE) {
			sacc->input_size -= sacc->input_pos;
			memmove(sacc->input, sacc->input + sacc->input_pos, sacc->input_size);
			sacc->input_pos = 0;
		}
		size_t size = job->chunk.size;
		if (size > SACC_INPUT_SIZE - sacc->input_size)
			size = SACC_INPUT_SIZE - sacc->input_size;
		memcpy(sacc->input + sacc->input_size, job->chunk.data, size);
		sacc->input_size += size;
	}
	sacc_schedule_decode(sacc);
}

static void sacc_pause(const struct sacc_job *job) {
	struct sacc *sacc = sacc_state;
	if (!sacc)
		return;

	sacc->paused = job->flag != 0;
	if (sacc->paused) {
		sacc_stream_stop(sacc);
		sddsacc_ind_output_finished();
	} else {
		sacc_schedule_decode(sacc);
	}
}

/* Runs in the SACC process, in order with decoding: the decoder owns the input buffer. */
static void sacc_handle_job(const struct sacc_job *job) {
	switch (job->id) {
		case SACC_JOB_MP3_START:
			sacc_open(false);
			break;

		case SACC_JOB_AAC_START:
			sacc_open(true);
			break;

		case SACC_JOB_MP3_DATA:
		case SACC_JOB_AAC_DATA:
			sacc_write_chunk(job);
			break;

		case SACC_JOB_MP3_PAUSE:
		case SACC_JOB_AAC_PAUSE:
			sacc_pause(job);
			break;

		case SACC_JOB_MP3_STOP:
		case SACC_JOB_MP3_ABORT:
		case SACC_JOB_AAC_STOP:
		case SACC_JOB_AAC_ABORT:
			sacc_close();
			break;
	}
}

/* Runs in the task of the client (mpegplayer): hand the job over to the SACC process. */
void sacc_execute_job(struct sacc_job *job) {
	switch (job->id) {
		case SACC_JOB_POSTFILTER:
			sddsacc_ind_postfilter_done();
			break;

		case SACC_JOB_VOLUME:
			sddsacc_ind_volume_done();
			break;

		case SACC_JOB_MUTE:
			sddsacc_ind_mute_done();
			break;

		default: {
			void *msg;
			struct sacc_job *copy = msg_alloc(&msg, SACC_CEPID, SACC_MSG_JOB, sizeof(*job));
			memcpy(copy, job, sizeof(*job));
			msg_send(&msg);
			break;
		}
	}
	job->result = SACC_JOB_OK;
	job->error = 0;
}
