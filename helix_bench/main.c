/* Load of the decoders on the real phone: Helix, dsp/ and sacc_dsp.c of the patch.
 * The DSP jobs run in parallel with the ARM. */
#include <pmb887x.h>
#include <printf.h>
#include <string.h>
#include <stopwatch.h>
#include "dsp/dsp-hw.h"
#include "aacdec.h"
#include "mp3dec.h"
#include "dsp.h"
#include "sacc_dsp.h"
#include "shared_ram.h"
#include "harness.inc"

#define SHARED				((volatile uint16_t *) dsp_hw_shared_memory)
#define HEAP_SIZE			(768 * 1024)
#define CMP_SAMPLES			(200 * FRAME_SAMPLES * 2)
#define OUT_RATE			44100
#define RUN_LIMIT_MS		240000		/* then the watchdog resets the phone, whatever hangs */
#define FRAME_SAMPLES		2048

#define BLOCK_FRAMES		160
#define MP3_CMP_FRAMES		(CMP_SAMPLES / 2 / 1152 * 1152)
#define PLAYER_BUFFER		(SHARED + 0x22D)

struct stream {
	const uint8_t *start;
	const uint8_t *end;
};

#define STREAM(name)		{ name##_start, name##_end }

extern const uint8_t mp3_128_start[], mp3_128_end[], mp3_320_start[], mp3_320_end[];
extern const uint8_t aac_lc_start[], aac_lc_end[], he_aac_start[], he_aac_end[], he_aac_v2_start[], he_aac_v2_end[];
static uint8_t heap[HEAP_SIZE] __attribute__((aligned(8)));
static size_t heap_used;
static int16_t pcm[FRAME_SAMPLES * 2] __attribute__((aligned(4)));
static int16_t reference[CMP_SAMPLES];
static struct dsp mp3_dsp;
static struct dsp *dsp;
static uint8_t *aac_data;
static int aac_left;
static uint64_t wait_ticks;
static AACDspOps timed_aac_ops;

void *malloc(size_t size) {
	void *p = heap + heap_used;
	heap_used += (size + 7) & ~7;
	if (heap_used > HEAP_SIZE) {
		printf("out of heap\n");
		while (true)
			wdt_serve();
	}
	return memset(p, 0, size);
}

void free(void *_p) {
}

/* aligned data in words, as the memcpy() of the firmware does; that of the bsp copies bytes */
void *memcpy(void *dst, const void *src, size_t size) {
	size_t words = (((uintptr_t) dst | (uintptr_t) src) & 3) == 0 ? size / 4 : 0;
	shared_copy_words(dst, src, words);
	for (size_t i = words * 4; i < size; i++)
		((volatile uint8_t *) dst)[i] = ((const uint8_t *) src)[i];
	return dst;
}

void *helix_malloc(int size) {
	return malloc(size);
}

void helix_free(void *_p) {
}

void test_watchdog_serve(void) {
	wdt_serve();
}

/* the operations of the patch, with the waits for the DSP timed */
static void timed_sbr_wait(void *context) {
	stopwatch_t start = stopwatch_get();
	dsp_sbr_wait(context);
	wait_ticks += stopwatch_elapsed(start);
}

static bool dsp_start(void) {
	if (!dsp_hw_reset())
		return false;
	DSP_COM_CLEAR = UINT16_MAX;
	if (!dsp_hw_load_image(DSP_HARNESS, sizeof(DSP_HARNESS)))
		return false;
	SHARED[0] = 0;
	return dsp_hw_branch(0x0200) && dsp_hw_wait_shared(0, 0xB001, 1000);
}

static void print_load(const char *name, uint64_t ticks, uint32_t frames, uint32_t rate) {
	uint32_t audio_us = (uint64_t) frames * 1000000 / rate;
	uint32_t permille = ticks * 1000000 / cpu_get_stm_freq() * 1000 / audio_us;
	printf("%s %u.%u%%", name, permille / 10, permille % 10);
}

static uint32_t db_of(uint64_t signal, uint64_t error) {
	uint32_t steps = 0;
	for (uint64_t e = error + 1; e < signal; e += e / 4 + 1)
		steps++;
	return steps * 97 / 100;
}

/* the input of sacc_decode_aac() of the patch: the whole stream at once */
enum sacc_decode_result sacc_decode_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	int err = AACDecode(sacc->aac_decoder, &aac_data, &aac_left, buffer);
	if (err == ERR_AAC_INDATA_UNDERFLOW)
		return SACC_DECODE_NEED_DATA;
	if (err != ERR_AAC_NONE) {
		aac_data++;
		aac_left--;
		return SACC_DECODE_SKIPPED;
	}

	AACFrameInfo info;
	AACGetLastFrameInfo(sacc->aac_decoder, &info);
	frame->channels = info.nChans;
	frame->sample_rate = info.sampRateOut;
	frame->frames = info.outputSamps / info.nChans;
	return SACC_DECODE_FRAME;
}

/* one sacc_decode() step of the patch: with the DSP a frame comes out one call later, the last one at the end */
static enum sacc_decode_result decode_aac(struct sacc *sacc, struct sacc_frame *frame, int16_t *buffer) {
	if (!sacc->dsp)
		return sacc_decode_aac(sacc, frame, buffer);
	enum sacc_decode_result result = sacc_dsp_decode_aac(sacc, frame, buffer);
	if (result == SACC_DECODE_NEED_DATA && sacc_dsp_deliver_aac(sacc, frame, buffer))
		return SACC_DECODE_FRAME;
	return result;
}

/* A frame is due every frame period; until then the player interrupt lets the decoder task continue the SBR on the
 * DSP (sacc_hisr() of the patch). */
static uint64_t wait_frame_period(struct sacc *sacc, stopwatch_t start, uint32_t frames) {
	uint64_t step_ticks = 0;
	for (uint32_t block = 1; block <= frames / BLOCK_FRAMES; block++) {
		while (stopwatch_elapsed(start) < (uint64_t) cpu_get_stm_freq() * BLOCK_FRAMES * block / OUT_RATE)
			wdt_serve();
		stopwatch_t step = stopwatch_get();
		if (sacc->dsp && dsp_sbr_is_step_due(dsp))
			sacc_dsp_step(sacc);
		step_ticks += stopwatch_elapsed(step);
	}
	return step_ticks;
}

static void run_aac(const char *name, struct stream stream, bool use_dsp, bool mono) {
	heap_used = 0;
	wait_ticks = 0;
	struct sacc *sacc = malloc(sizeof(*sacc));
	sacc->aac = true;
	sacc->aac_decoder = AACInitDecoder();
	AACSetDownmix(sacc->aac_decoder, mono);
	AACSetPSEnable(sacc->aac_decoder, !mono);
	if (use_dsp) {
		if (dsp_start())
			sacc_dsp_open(sacc);
		if (!sacc->dsp) {
			printf("%s: dsp start failed\n", name);
			return;
		}
		dsp = &sacc->dsp->dsp;
		timed_aac_ops = dsp_aac_ops;
		timed_aac_ops.sbrWait = timed_sbr_wait;
		AACSetDsp(sacc->aac_decoder, &timed_aac_ops, dsp);
	}
	aac_data = (uint8_t *) stream.start;
	aac_left = stream.end - stream.start;

	uint64_t ticks = 0, signal = 0, error = 0;
	uint32_t calls = 0, played = 0, position = 0;
	int worst = 0;
	while (true) {
		wdt_serve();
		stopwatch_t start = stopwatch_get();
		struct sacc_frame frame;
		enum sacc_decode_result result = decode_aac(sacc, &frame, pcm);
		ticks += stopwatch_elapsed(start);
		if (result == SACC_DECODE_NEED_DATA)
			break;
		calls++;

		if (result == SACC_DECODE_FRAME) {
			uint32_t samples = frame.frames * frame.channels;
			for (uint32_t i = 0; i < samples && position < CMP_SAMPLES; i++, position++) {
				if (!use_dsp) {
					reference[position] = pcm[i];
					continue;
				}
				int expected = reference[position], d = pcm[i] - expected;
				signal += (int64_t) expected * expected;
				error += (int64_t) d * d;
				worst = MAX(worst, d < 0 ? -d : d);
			}
			played += frame.frames;
		}
		AACFrameInfo info;
		AACGetLastFrameInfo(sacc->aac_decoder, &info);
		ticks += wait_frame_period(sacc, start, info.outputSamps / MAX(info.nChans, 1));
	}

	uint32_t permille = ticks * 1000000 / cpu_get_stm_freq() * 1000 / ((uint64_t) played * 1000000 / OUT_RATE);
	printf("%s: %u ms, %u us per frame, load %u.%u%%", name, (uint32_t) ((uint64_t) played * 1000 / OUT_RATE),
		(uint32_t) (ticks * 1000000 / cpu_get_stm_freq() / calls), permille / 10, permille % 10);
	if (use_dsp) {
		uint32_t wait_us = wait_ticks * 1000000 / cpu_get_stm_freq() / calls;
		uint32_t db = db_of(signal, error);
		printf(", waits %u us per frame, failed %u, snr ~%u dB, worst %d", wait_us, dsp->has_failed, db, worst);
		sacc_dsp_close(sacc);
	}
	printf("\n");
}

/* The player takes BLOCK_FRAMES at the sample rate. On the ARM path the decoder output is copied into its buffer,
 * on the DSP path the DSP writes it (sacc_hisr() and sacc_decode() of the patch). Time between the blocks is idle. */
static void run_mp3(const char *name, struct stream stream, bool use_dsp) {
	memset(&mp3_dsp, 0, sizeof(mp3_dsp));
	dsp = &mp3_dsp;
	heap_used = 0;
	struct dsp_mp3_granule *granules = malloc(DSP_MP3_GRANULES * sizeof(struct dsp_mp3_granule));
	if (use_dsp && !(dsp_start() && dsp_open(dsp) && dsp_mp3_start(dsp, granules))) {
		printf("%s: dsp start failed\n", name);
		return;
	}
	HMP3Decoder decoder = MP3InitDecoder();
	if (use_dsp)
		MP3SetDsp(decoder, &dsp_mp3_ops, dsp);
	uint8_t *data = (uint8_t *) stream.start;
	int left = stream.end - stream.start;
	uint64_t decoder_ticks = 0, player_ticks = 0, signal = 0, error = 0;
	uint32_t decoded = 0, played = 0, underruns = 0, longest = 0;
	bool is_end = false, is_playing = false;
	stopwatch_t next_block = 0;
	const uint32_t block_ticks = (uint64_t) cpu_get_stm_freq() * BLOCK_FRAMES / OUT_RATE;
	while (!is_end || decoded - played >= BLOCK_FRAMES) {
		wdt_serve();
		bool has_room = use_dsp ? dsp_mp3_get_free_granules(dsp) >= 2 : decoded - played < 6144;
		if (is_playing && (int64_t) (stopwatch_get() - next_block) >= 0) {
			next_block += block_ticks;
			stopwatch_t start = stopwatch_get();
			bool is_ready = decoded - played >= BLOCK_FRAMES;
			if (use_dsp) {
				is_ready = is_ready && dsp_mp3_play(dsp, (volatile int16_t *) PLAYER_BUFFER, BLOCK_FRAMES);
				dsp_mp3_load_step(dsp);
			} else {
				volatile shared_word_t *buffer = (volatile shared_word_t *) (SHARED + 0x22E);
				shared_copy_words(buffer, (const shared_word_t *) pcm, BLOCK_FRAMES);
			}
			uint32_t ticks = stopwatch_elapsed(start);
			player_ticks += ticks;
			longest = MAX(longest, ticks);
			if (!is_ready) {
				underruns++;
				continue;
			}
			for (uint32_t i = 0; use_dsp && played + BLOCK_FRAMES <= MP3_CMP_FRAMES && i < BLOCK_FRAMES * 2; i++) {
				int expected = reference[played * 2 + i], d = (int16_t) PLAYER_BUFFER[i] - expected;
				signal += expected * expected;
				error += (int64_t) d * d;
			}
			played += BLOCK_FRAMES;
		} else if (!is_end && has_room) {
			stopwatch_t start = stopwatch_get();
			int offset = MP3FindSyncWord(data, left);
			if (offset >= 0) {
				data += offset;
				left -= offset;
				dsp_mp3_frame_begin(dsp);
				int result = MP3Decode(decoder, &data, &left, pcm, 0);
				is_end = result == ERR_MP3_INDATA_UNDERFLOW;
				if (!result) {
					if (use_dsp)
						dsp_mp3_frame_commit(dsp);
					decoded += 1152;
				} else if (result != ERR_MP3_MAINDATA_UNDERFLOW) {
					data++;
					left--;
				}
				decoder_ticks += stopwatch_elapsed(start);
				if (!use_dsp && !result && decoded <= MP3_CMP_FRAMES)
					memcpy(reference + (decoded - 1152) * 2, pcm, 1152 * 4);
			} else {
				is_end = true;
			}
		} else if (!is_playing) {
			if (use_dsp)
				dsp_mp3_prepare(dsp);
			is_playing = true;
			next_block = stopwatch_get();
		}
	}
	printf("%s: %u ms,", name, (uint32_t) ((uint64_t) played * 1000 / OUT_RATE));
	print_load(" decoder", decoder_ticks, played, OUT_RATE);
	print_load(", player", player_ticks, played, OUT_RATE);
	print_load(", load", decoder_ticks + player_ticks, played, OUT_RATE);
	printf(", longest interrupt %u us", (uint32_t) ((uint64_t) longest * 1000000 / cpu_get_stm_freq()));
	if (use_dsp)
		printf(", underruns %u, snr ~%u dB", underruns, db_of(signal, error));
	printf("\n");
}

static uint32_t mmu_table[4096] __attribute__((aligned(16384)));
static void mmu_enable(void) {
	for (uint32_t i = 0; i < 4096; i++) {
		uint32_t section = (i << 20) | (3 << 10) | (1 << 4) | 2;
		bool cacheable = i >= 0xA00 && i < 0xC00;
		mmu_table[i] = cacheable ? (section | (1 << 3) | (1 << 2)) : section;
	}

	__asm__ volatile (
		"mov r0, #0\n"
		"mcr p15, 0, r0, c7, c7, 0\n"
		"mcr p15, 0, r0, c8, c7, 0\n"
		"mcr p15, 0, %0, c2, c0, 0\n"
		"mvn r0, #0\n"
		"mcr p15, 0, r0, c3, c0, 0\n"
		"mrc p15, 0, r0, c1, c0, 0\n"
		"orr r0, r0, #(1 << 0)\n"
		"orr r0, r0, #(1 << 2)\n"
		"orr r0, r0, #(1 << 12)\n"
		"mcr p15, 0, r0, c1, c0, 0\n"
		: : "r" (mmu_table) : "r0", "memory"
	);
}

int main(void) {
	wdt_init();
	wdt_set_max_execution_time(RUN_LIMIT_MS);
	usart_flush(USART0);
	CGU_OSC = 0x00030505;
	while (!(CGU_STAT & CGU_STAT_LOCK));
	CGU_CON0 = 0x22000012;
	CGU_CON2 = 0x2000E022;
	CGU_CON1 = 0x00220002;
	usart_set_speed(USART0, 1625000);
	printf("cpu=%u stm=%u\n", cpu_get_freq(), cpu_get_stm_freq());
	mmu_enable();
	CGU_CON2 = (CGU_CON2 & ~CGU_CON2_DSP_CLKSEL) | CGU_CON2_DSP_CLKSEL_PLL;
	DSP_CLC = 1 << MOD_CLC_RMC_SHIFT;
	run_mp3("mp3 128, arm", (struct stream) STREAM(mp3_128), false);
	run_mp3("mp3 128, dsp", (struct stream) STREAM(mp3_128), true);
	run_mp3("mp3 320, arm", (struct stream) STREAM(mp3_320), false);
	run_mp3("mp3 320, dsp", (struct stream) STREAM(mp3_320), true);
	run_aac("aac-lc, arm", (struct stream) STREAM(aac_lc), false, false);
	run_aac("aac-lc, dsp", (struct stream) STREAM(aac_lc), true, false);
	run_aac("he-aac, arm", (struct stream) STREAM(he_aac), false, false);
	run_aac("he-aac, dsp", (struct stream) STREAM(he_aac), true, false);
	run_aac("he-aac mono, arm", (struct stream) STREAM(he_aac), false, true);
	run_aac("he-aac mono, dsp", (struct stream) STREAM(he_aac), true, true);
	run_aac("he-aac v2, arm", (struct stream) STREAM(he_aac_v2), false, false);
	run_aac("he-aac v2, dsp", (struct stream) STREAM(he_aac_v2), true, false);
	run_aac("he-aac v2 mono, arm", (struct stream) STREAM(he_aac_v2), false, true);
	run_aac("he-aac v2 mono, dsp", (struct stream) STREAM(he_aac_v2), true, true);
	printf("bench done\n");
	return 0;
}
