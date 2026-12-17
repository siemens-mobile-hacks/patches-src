#include <stddef.h>
#include "dsp.h"
#include "mp3dec.h"
#include "dequant.h"
#include "pack.h"
#include "shared_ram.h"
#include "mp3_tables.h"

#define MAX_EXPONENT		11			/* of a granule, more would shift left in the IMDCT */
#define MIN_SEGMENT_SHIFT	(-31)
#define PREPARE_LOOPS		1000000

/* the subcommand that asm/mp3.asm serves as "play" */
#define CORE_COMMAND_PLAY	7

static const struct dsp_fill mp3_fills[] = {
	{ MP3_STATE, MP3_STATE_WORDS, 0 },
};

const struct dsp_codec dsp_codec_mp3 = {
	.image = DSP_IMAGE_MP3,
	.tables = mp3_tables,
	.table_count = sizeof(mp3_tables) / sizeof(mp3_tables[0]),
	.fills = mp3_fills,
	.fill_count = sizeof(mp3_fills) / sizeof(mp3_fills[0]),
};

bool dsp_mp3_start(struct dsp *dsp, struct dsp_mp3_granule *granules) {
	dsp->mp3 = (struct dsp_mp3) { .granules = granules };
	return dsp_load_codec(dsp, &dsp_codec_mp3);
}

static struct dsp_mp3_granule *get_staged_granule(struct dsp_mp3 *mp3) {
	return &mp3->granules[(mp3->written + mp3->staged) % DSP_MP3_GRANULES];
}

void dsp_mp3_frame_begin(struct dsp *dsp) {
	dsp->mp3.staged = 0;
}

void dsp_mp3_frame_commit(struct dsp *dsp) {
	dsp->mp3.written += dsp->mp3.staged;
	dsp->mp3.staged = 0;
}

uint32_t dsp_mp3_get_free_granules(const struct dsp *dsp) {
	return DSP_MP3_GRANULES - (dsp->mp3.written - dsp->mp3.loaded);
}

/* ---- operations for Helix ---- */

/* 32-bit words of 16-bit pairs, in steps of 4 for the pack functions */
static uint32_t get_value_words(int values) {
	return ((values + 7) >> 3) << 2;
}

/* a granule that Helix dequantized itself comes channel by channel */
static void mp3_synthesize(
	void *context,
	int ch,
	int channels,
	int output_channels,
	int *values,
	int count,
	int block_type,
	int is_mixed
) {
	struct dsp *dsp = context;
	struct dsp_mp3_granule *granule = get_staged_granule(&dsp->mp3);
	uint32_t words = get_value_words(count);
	for (uint32_t i = count; i < 2 * words; i++)
		values[i] = 0;

	int exponent = dsp_find_exponent((const int32_t *) values, count);
	if (exponent > MAX_EXPONENT) {
		exponent = MAX_EXPONENT;
		dsp_pack_saturated_words(granule->values[ch], (const int32_t *) values, words, exponent);
	} else if (words) {
		dsp_pack_words(granule->values[ch], (const int32_t *) values, words, exponent);
	}

	granule->value_words[ch] = words;
	granule->channel[ch] = (struct dsp_mp3_channel) {
		.block_type = block_type,
		.is_mixed = is_mixed,
		.shift = exponent,
	};
	granule->type = MP3_JOB_COEFFICIENTS;
	granule->channels = channels;
	granule->is_mono = channels > output_channels;
	granule->segment_words = 0;
	if (ch == channels - 1)
		dsp->mp3.staged++;
}

/* Packs the quantized values of a channel and finds its largest dequantized value; false when the DSP cannot take
 * them. */
static bool pack_quantized(
	const MP3DspChannel *channel,
	uint32_t *values,
	uint16_t *value_words,
	uint64_t *channel_peak
) {
	const int *huffman = channel->huff;
	int pos = 0;
	*channel_peak = 0;
	for (int i = 0; i < channel->nSegs; i++) {
		const MP3DspSegment *segment = &channel->segs[i];
		uint32_t max_quantized = 0;
		for (int end = pos + segment->len; pos < end; pos++) {
			uint32_t magnitude = huffman[pos] & 0x7FFFFFFF;
			max_quantized = magnitude > max_quantized ? magnitude : max_quantized;
		}
		if (max_quantized > DSP_MAX_QUANTIZED)
			return false;

		uint64_t peak;
		if (!dsp_dequantize_peak(max_quantized, dsp_root_down[segment->gain & 3], 8 - (segment->gain >> 2), 26, &peak))
			return false;
		*channel_peak = peak > *channel_peak ? peak : *channel_peak;
	}
	*value_words = get_value_words(pos);
	if (*value_words)
		dsp_pack_sign_magnitude_words(values, (const int32_t *) huffman, *value_words);
	return true;
}

/* segment records of a channel, long blocks before short ones as Helix orders them */
static uint32_t write_segments(
	const MP3DspChannel *channel,
	int exponent,
	uint16_t *record,
	uint16_t *long_segments
) {
	*long_segments = 0;
	for (int i = 0; i < channel->nSegs; i++) {
		const MP3DspSegment *segment = &channel->segs[i];
		int shift = 24 - (segment->gain >> 2) - exponent;
		record[0] = segment->len - 1;
		record[1] = shift < MIN_SEGMENT_SHIFT ? MIN_SEGMENT_SHIFT : shift;
		record[2] = dsp_root_down[segment->gain & 3];
		record[3] = MP3_X + segment->out;
		record += MP3_SEGMENT_WORDS;
		if (segment->stride == 1)
			(*long_segments)++;
	}
	return channel->nSegs * MP3_SEGMENT_WORDS;
}

/* Takes a granule before its dequantization; 0 when Helix must do it. */
static int mp3_dequantize(void *context, const MP3DspChannel *channels, int count, int output_channels, int is_joint) {
	struct dsp *dsp = context;
	struct dsp_mp3_granule *granule = get_staged_granule(&dsp->mp3);
	bool is_mid_side = is_joint && count == 2;
	uint64_t peaks[2] = { 0, 0 };
	for (int ch = 0; ch < count; ch++) {
		if (!pack_quantized(&channels[ch], granule->values[ch], &granule->value_words[ch], &peaks[ch]))
			return 0;
	}

	int exponents[2];
	if (is_mid_side) {
		exponents[0] = exponents[1] = dsp_find_peak_exponent(peaks[0], peaks[1]);
	} else {
		for (int ch = 0; ch < count; ch++)
			exponents[ch] = dsp_find_peak_exponent(peaks[ch], 0);
	}
	for (int ch = 0; ch < count; ch++) {
		if (exponents[ch] > MAX_EXPONENT)
			return 0;
	}

	granule->type = is_mid_side ? MP3_JOB_QUANTIZED_MS : MP3_JOB_QUANTIZED;
	granule->channels = count;
	granule->is_mono = count > output_channels;
	granule->segment_words = 0;
	for (int ch = 0; ch < count; ch++) {
		struct dsp_mp3_channel *channel = &granule->channel[ch];
		uint16_t *record = granule->segments + granule->segment_words;
		channel->segments = MP3_SEGMENTS + granule->segment_words;
		granule->segment_words += write_segments(&channels[ch], exponents[ch], record, &channel->long_segments);
		channel->short_segments = channels[ch].nSegs - channel->long_segments;
		channel->block_type = channels[ch].blockType;
		channel->is_mixed = channels[ch].mixedBlock;
		channel->shift = exponents[ch];
	}
	dsp->mp3.staged++;
	return 1;
}

const MP3DspOps dsp_mp3_ops = {
	.dequantize = mp3_dequantize,
	.synthesize = mp3_synthesize,
};

/* ---- player ---- */

static uint16_t get_slot(uint32_t granule, int ch) {
	return (ch ? MP3_SLOT_RIGHT : MP3_SLOT_LEFT) + (granule & 1) * MP3_SLOT_WORDS;
}

static bool load_values(const struct dsp_mp3_granule *granule, uint32_t index, int ch) {
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	uint32_t words = granule->value_words[ch];
	if (words)
		shared_copy_words(window, granule->values[ch], words);
	if (words < MP3_SLOT_WORDS / 2)
		shared_clear_words(window + words, MP3_SLOT_WORDS / 2 - words);
	return dsp_copy(get_slot(index, ch), MP3_SLOT_WORDS, WINDOW);
}

static bool start_synthesis(struct dsp *dsp, const struct dsp_mp3_granule *granule, uint32_t index) {
	uint16_t record[2 + 2 * MP3_JOB_CHANNEL_WORDS] = { granule->type, granule->channels };
	for (int ch = 0; ch < granule->channels; ch++) {
		const struct dsp_mp3_channel *channel = &granule->channel[ch];
		uint16_t *fields = record + 2 + ch * MP3_JOB_CHANNEL_WORDS;
		fields[0] = get_slot(index, ch);
		fields[1] = channel->segments;
		fields[2] = channel->long_segments;
		fields[3] = channel->short_segments;
		fields[4] = channel->block_type;
		fields[5] = channel->is_mixed;
		fields[6] = channel->shift;
	}
	if (granule->segment_words && !dsp_write(MP3_SEGMENTS, granule->segments, granule->segment_words))
		return false;
	return dsp_enqueue(dsp, record, sizeof(record) / sizeof(record[0]));
}

/* a granule is one job */
static bool is_synthesized(const struct dsp_mp3 *mp3, uint32_t index) {
	return index != mp3->loaded && dsp_is_done((uint16_t) (index + 1));
}

/* One step: the DSP holds two granules, the one in play and the next one. A step loads the values of a channel, the
 * last one starts the synthesis. A step that fails is repeated by the next call. Returns false when there is nothing to
 * load. */
bool dsp_mp3_load_step(struct dsp *dsp) {
	struct dsp_mp3 *mp3 = &dsp->mp3;
	uint32_t index = mp3->loaded;
	if (index == mp3->written || index - mp3->played >= 2)
		return false;
	if (index != mp3->played && !is_synthesized(mp3, index - 1))
		return true;

	const struct dsp_mp3_granule *granule = &mp3->granules[index % DSP_MP3_GRANULES];
	if (mp3->loaded_channels + 1 < granule->channels) {
		if (load_values(granule, index, 0))
			mp3->loaded_channels++;
		return true;
	}
	if (load_values(granule, index, granule->channels - 1) && start_synthesis(dsp, granule, index)) {
		mp3->is_mono[index & 1] = granule->is_mono || granule->channels == 1;
		mp3->has_right[index & 1] = granule->channels == 2;
		mp3->loaded_channels = 0;
		mp3->loaded++;
	}
	return true;
}

/* fills the DSP before the first block is played */
void dsp_mp3_prepare(struct dsp *dsp) {
	for (uint32_t spin = 0; spin < PREPARE_LOOPS; spin++) {
		if (!dsp_mp3_load_step(dsp) && is_synthesized(&dsp->mp3, dsp->mp3.played))
			break;
	}
}

/* The DSP interleaves the next frames into the buffer of its PCM player; false when they are not ready. */
bool dsp_mp3_play(struct dsp *dsp, volatile int16_t *buffer, uint32_t frames) {
	struct dsp_mp3 *mp3 = &dsp->mp3;
	uint16_t destination = SHARED_BASE + (uint16_t) ((volatile uint16_t *) buffer - DSP_SHARED);
	uint16_t command[3 + 4 * 2] = { CORE_COMMAND_PLAY, destination };
	uint32_t index = mp3->played;
	uint32_t pos = mp3->played_frames;
	uint32_t count = 3;
	while (frames) {
		if (!is_synthesized(mp3, index))
			return false;
		uint32_t part = frames < MP3_SLOT_WORDS - pos ? frames : MP3_SLOT_WORDS - pos;
		command[count++] = part - 1;
		command[count++] = get_slot(index, 0) + pos;
		command[count++] = get_slot(index, mp3->has_right[index & 1]) + pos;
		command[count++] = mp3->is_mono[index & 1];
		command[2]++;
		frames -= part;
		pos += part;
		if (pos == MP3_SLOT_WORDS) {
			pos = 0;
			index++;
		}
	}
	if (!dsp_core_command(command, count))
		return false;
	mp3->played = index;
	mp3->played_frames = pos;
	return true;
}
