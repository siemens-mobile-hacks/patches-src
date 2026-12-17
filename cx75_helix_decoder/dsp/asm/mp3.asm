// MP3 codec: everything behind the Huffman decoder. The ARM sends quantized values or coefficients of a granule; the
// DSP dequantizes, undoes mid/side, and runs alias reduction, IMDCT, overlap, the 32-band DCT and the polyphase window.
// The PCM stays in the slots of the granule until the player interrupt asks for it.
//
// Job record: {type, channels, then for each channel:
//	slot        576 words: values in, PCM out
//	segments    {samples - 1, shift, factor, output address} per scale factor band, long blocks before short ones
//	long segments, short segments
//	block type, mixed block flag
//	shift       bits the coefficients were scaled down by}
// type: 2 quantized values, 3 quantized mid/side values, 4 coefficients.
//
// Command 7 (play): {destination, parts, {frames - 1, left, right, mono} x parts} interleaves PCM into the player
// buffer.
//
// Registers across the stages: r7 = MP3_VARS, stepi = 32.

#include "layout.inc"
#include "../mp3_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

// variables at r7
#define V_CH				0
#define V_BLOCK_TYPE		1
#define V_MIXED				2
#define V_SHIFT				3
#define V_SUBBAND			4
#define V_X_PTR				5
#define V_OVERLAP_PTR		6
#define V_Y_PTR				7
#define V_WINDOW_PTR		8
#define V_BOUNDARY			9
#define V_RING				10
#define V_POS_B				11
#define V_POS_C				12
#define V_SLOT_IN			13
#define V_PCM_OUT			14
#define V_PAIRS				15
#define V_SHORT_IN			16
#define V_SHORT_OUT			17
#define V_WINDOWS			18
#define V_SYNTH_BASE		19
#define V_RING0				20
#define V_RING1				21
#define V_SLOT				22
#define V_TYPE				23
#define V_CHANNELS			24
#define V_RECORD			25
#define V_DQ_SLOT			26
#define V_LONG_SEGS			27
#define V_SHORT_SEGS		28
#define V_SEGS_LEFT			29

segment p REGION_A REGION_A_END

// ---- dequantization ----

// r0 = channel of the record. Replaces the quantized values in the slot by coefficients in natural order.
dequantize_channel:
	ARG(V_DQ_SLOT)
	mov     [r0++], r2
	ARG(V_LONG_SEGS)
	ARG(V_SHORT_SEGS)

	// bands without values stay zero
	mov     MP3_X, r1
	clr     a0
	mov     575, r3
	rep     r3
	mov     a0l, [r1++]
	LOAD_PTR(r0, V_DQ_SLOT)
	mov     MP3_POW43_ZERO, a1

	// long blocks fill consecutive coefficients, the windows of a short block are interleaved
	load    #1, stepi
	mov     VAR(V_LONG_SEGS), a0
	call    dequantize_segments
	load    #3, stepi
	mov     VAR(V_SHORT_SEGS), a0
	call    dequantize_segments
	LOAD_PTR(r1, V_DQ_SLOT)
	mov     MP3_X, r0
	mov     575, r3
	bkrep   r3, .copy_back_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.copy_back_end:
	ret

// ---- hybrid filter bank ----

// One channel of a granule: coefficients in the slot to 576 PCM samples in the same slot.
synthesize_channel:
	SET_VAR(V_SYNTH_BASE, MP3_V0)
	SET_VAR(V_OVERLAP_PTR, MP3_OVERLAP0)
	COPY_VAR(V_RING, V_RING0)
	mov     VAR(V_CH), a1
	cmp     #0, a1
	br      state_selected, eq
	SET_VAR(V_SYNTH_BASE, MP3_V1)
	SET_VAR(V_OVERLAP_PTR, MP3_OVERLAP1)
	COPY_VAR(V_RING, V_RING1)

state_selected:
	// the slot becomes the output, work on a copy
	LOAD_PTR(r0, V_SLOT)
	mov     MP3_X, r1
	mov     575, r3
	bkrep   r3, .copy_input_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.copy_input_end:

	// the IMDCT shift gives the PCM scale: 10 bits less than the scale of the coefficients
	mov     VAR(V_SHIFT), a0
	sub     #10, a0
	mov     a0l, sv

	// Alias reduction between neighbour subbands: 31 boundaries, only the first one in a mixed block, none in a short
	// block.
	mov     VAR(V_BLOCK_TYPE), a0
	cmp     #2, a0
	br      alias_long, neq
	mov     VAR(V_MIXED), a0
	cmp     #0, a0
	br      alias_done, eq
	mov     0, a0
	br      alias_run

alias_long:
	mov     30, a0

alias_run:
	mov     a0l, r3
	SET_VAR(V_BOUNDARY, (MP3_X + 18))
	bkrep   r3, .alias_bands_end

	// r1 goes up from the boundary, r0 down from the sample below it
	mov     VAR(V_BOUNDARY), a1
	mov     a1l, r1
	mov     a1l, r0
	modr    [r0--]
	mov     MP3_ALIAS_CS, r4
	mov     MP3_ALIAS_CA, r5
	bkrep   #7, .alias_butterflies_end
	clr     a0                              // below = below * cs - above * ca
	mpy     [r4], [r0], a0
	mac     [r5], [r1], a0
	sub     p*, a0
	shfi    a0, a0, #1
	ROUND(a0)
	clr     a1                              // above = above * cs + below * ca
	mpy     [r4++], [r1], a1
	mac     [r5++], [r0], a1
	add     p*, a1
	shfi    a1, a1, #1
	ROUND(a1)
	mov     a0h, [r0--]
	mov     a1h, [r1++]
.alias_butterflies_end:
	mov     VAR(V_BOUNDARY), a1
	add     #18, a1
	mov     a1l, VAR(V_BOUNDARY)
.alias_bands_end:

// IMDCT of 32 subbands. Subband n writes column n of the matrix MP3_Y[18][32].
alias_done:
	clr     a0
	mov     a0l, VAR(V_SUBBAND)
	SET_VAR(V_X_PTR, MP3_X)
	SET_VAR(V_Y_PTR, MP3_Y)

next_subband:
	mov     MP3_IMDCT_OUT, r1
	clr     a0
	mov     35, a1
	mov     a1l, r3
	rep     r3
	mov     a0l, [r1++]
	mov     VAR(V_BLOCK_TYPE), a0
	cmp     #2, a0
	br      select_long_window, neq
	mov     VAR(V_MIXED), a0
	cmp     #0, a0
	br      short_block, eq

	// the two lowest subbands of a mixed block are long
	mov     VAR(V_SUBBAND), a0
	cmp     #2, a0
	br      short_block, ge
	mov     MP3_WINDOW_NORMAL, a0
	br      long_block

// block types: 0 normal, 1 start, 3 stop
select_long_window:
	mov     MP3_WINDOW_NORMAL, a1
	cmp     #1, a0
	br      not_start_block, neq
	mov     MP3_WINDOW_START, a1

not_start_block:
	cmp     #3, a0
	br      not_stop_block, neq
	mov     MP3_WINDOW_STOP, a1

not_stop_block:
	mov     a1l, a0

long_block:
	mov     a0l, VAR(V_WINDOW_PTR)
	LOAD_PTR(r0, V_X_PTR)
	mov     MP3_IMDCT_IN, r1
	bkrep   #17, .imdct_input_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.imdct_input_end:

	// 18 input values to the 18 distinct values of the IMDCT, the other half follows by symmetry
	mov     MP3_IMDCT_LONG, r0
	mov     MP3_IMDCT_CORE, r1
	bkrep   #17, .imdct_rows_end
	mov     MP3_IMDCT_IN, r4
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #16
	mac     [r4++], [r0++], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.imdct_rows_end:

	// The window unfolds them to 36 samples: up and down through the first 9 values, then through the last 9.
	LOAD_PTR(r4, V_WINDOW_PTR)
	mov     MP3_IMDCT_OUT, r1
	mov     8, a0
	mov     a0l, r3
	mov     MP3_IMDCT_CORE, r0
	call    window_up
	mov     (MP3_IMDCT_CORE + 8), r0
	call    window_down
	mov     (MP3_IMDCT_CORE + 9), r0
	call    window_up
	mov     (MP3_IMDCT_CORE + 17), r0
	call    window_down

// samples 0..17 plus the overlap of the last granule go out, samples 18..35 become the new overlap
overlap_add:
	mov     MP3_IMDCT_OUT, r0
	LOAD_PTR(r1, V_OVERLAP_PTR)
	LOAD_PTR(r3, V_Y_PTR)
	mov     VAR(V_SUBBAND), a0
	and     1, a0
	br      overlap_odd, neq
	bkrep   #17, .overlap_even_end
	clr     a0
	mov     [r0++], a0h
	addh    [r1++], a0
	lim     a0, a0
	mov     a0h, [r3++s]
.overlap_even_end:
	br      save_overlap

// odd subbands: every second sample changes its sign (frequency inversion)
overlap_odd:
	bkrep   #8, .overlap_odd_rows_end
	clr     a0
	mov     [r0++], a0h
	addh    [r1++], a0
	lim     a0, a0
	mov     a0h, [r3++s]
	clr     a0
	mov     [r0++], a0h
	addh    [r1++], a0
	neg     a0
	lim     a0, a0
	mov     a0h, [r3++s]
.overlap_odd_rows_end:

save_overlap:
	mov     (MP3_IMDCT_OUT + 18), r0
	LOAD_PTR(r1, V_OVERLAP_PTR)
	bkrep   #17, .save_half_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.save_half_end:
	ADD_VAR(V_X_PTR, #18)
	ADD_VAR(V_OVERLAP_PTR, #18)
	ADD_VAR(V_Y_PTR, #1)
	INC_VAR(V_SUBBAND)
	cmp     #32, a0
	br      next_subband, lt

	// 18 time slots of 32 subband samples to PCM, two slots a pass.
	// The ring has two halves of 16 columns; the slots of a pair swap their roles. V_RING is the position in the ring,
	// 0..7.
	SET_VAR(V_SLOT_IN, MP3_Y)
	COPY_VAR(V_PCM_OUT, V_SLOT)
	SET_VAR(V_PAIRS, 9)

next_slot_pair:
	COPY_VAR(V_POS_B, V_RING)
	add     560, a0
	mov     a0l, VAR(V_POS_C)
	call    synthesize_slot
	mov     VAR(V_RING), a0
	add     544, a0
	mov     a0l, VAR(V_POS_B)
	mov     VAR(V_RING), a0
	sub     #1, a0
	and     7, a0
	mov     a0l, VAR(V_RING)
	add     #16, a0
	mov     a0l, VAR(V_POS_C)
	call    synthesize_slot
	DEC_VAR(V_PAIRS)
	br      next_slot_pair, neq

	// the ring position belongs to the channel
	mov     VAR(V_RING), a0
	mov     VAR(V_CH), a1
	cmp     #0, a1
	br      save_ring1, neq
	mov     a0l, VAR(V_RING0)
	ret

save_ring1:
	mov     a0l, VAR(V_RING1)
	ret

// [r1++] += window [r4++] * [r0++], r3 + 1 values. Windows of a short block overlap here.
window_up:
	bkrep   r3, .up_end
	clr     a0
	mpy     [r4++], [r0++], a0
	add     p*, a0
	shfi    a0, a0, #1
	addh    [r1], a0
	ROUND(a0)
	mov     a0h, [r1++]
.up_end:
	ret

// the same with r0 going down
window_down:
	bkrep   r3, .down_end
	clr     a0
	mpy     [r4++], [r0--], a0
	add     p*, a0
	shfi    a0, a0, #1
	addh    [r1], a0
	ROUND(a0)
	mov     a0h, [r1++]
.down_end:
	ret

// ---- entry points of the core ----

segment p REGION_B REGION_B_END
	br      job
	br      play

// a0 = segments at r2, r0 = quantized values, a1 = MP3_POW43_ZERO, stepi = distance of the output values.
// output = sign(q) * |q|^(4/3) * factor * 2^shift
dequantize_segments:
	cmp     #0, a0
	br      segments_done, eq
	mov     a0l, VAR(V_SEGS_LEFT)

next_segment:
	mov     [r2++], r3
	mov     [r2++], sv
	mov     [r2++], y0
	mov     [r2++], r1
	bkrep   r3, .samples_end

	// the table has a 32-bit value per q, low word first
	mov     [r0++], a0
	shl     a0
	add     a1, a0
	mov     a0l, r4
	mpysu   y0, [r4++], a0
	clr     a0
	maa     y0, [r4], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++s]
.samples_end:
	DEC_VAR(V_SEGS_LEFT)
	br      next_segment, neq

segments_done:
	ret

// One slot: 32-point DCT of [V_SLOT_IN], 33 results because the polyphase uses both signs of the first one.
synthesize_slot:
	LOAD_PTR(r0, V_SLOT_IN)
	mov     MP3_DCT_IN, r1
	bkrep   #31, .dct_input_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.dct_input_end:
	mov     MP3_DCT, r0
	mov     MP3_DCT_OUT, r5
	bkrep   #32, .dct_rows_end
	mov     MP3_DCT_IN, r4
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #30
	mac     [r4++], [r0++], a0
	add     p*, a0
	shfi    a0, a0, #2
	ROUND(a0)
	mov     a0h, [r5++]
.dct_rows_end:

	// Every ring value is stored twice, 8 words apart: 8 consecutive words never wrap.
	mov     VAR(V_POS_B), a1
	add     VAR(V_SYNTH_BASE), a1
	mov     a1l, r0
	add     #8, a1
	mov     a1l, r2
	mov     (MP3_DCT_OUT + 1), r1
	bkrep   #15, .write_b_end
	mov     [r1++], a0
	mov     a0l, [r0++s]
	mov     a0l, [r2++s]
.write_b_end:

	mov     VAR(V_POS_C), a1
	add     VAR(V_SYNTH_BASE), a1
	mov     a1l, r0
	add     #8, a1
	mov     a1l, r2
	bkrep   #15, .write_c_end
	mov     [r1++], a0
	mov     a0l, [r0++s]
	mov     a0l, [r2++s]
.write_c_end:

	// value 0 belongs to the last column of the second half
	mov     VAR(V_POS_C), a1
	add     VAR(V_SYNTH_BASE), a1
	add     496, a1
	mov     a1l, r0
	add     #8, a1
	mov     a1l, r2
	mov     [MP3_DCT_OUT], a0
	mov     a0l, [r0]
	mov     a0l, [r2]

	// 32 outputs: 16 going up through the columns, the middle one, 15 going down
	LOAD_PTR(r5, V_PCM_OUT)
	mov     VAR(V_POS_B), a1
	add     VAR(V_SYNTH_BASE), a1
	mov     MP3_POLYPHASE, r4
	mov     #9, r3
	mov     15, a0
	mov     a0l, r2
	call    polyphase
	mov     a1l, r0
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #6
	mac     [r4++], [r0++], a0
	add     p*, a0
	shfi    a0, a0, #3
	ROUND(a0)
	mov     a0h, [r5++]
	sub     32, a1
	mov     -55, r3
	mov     14, a0
	mov     a0l, r2
	call    polyphase
	mov     r5, a0
	mov     a0l, VAR(V_PCM_OUT)
	ADD_VAR(V_SLOT_IN, #32)
	ret

// r2 + 1 outputs of 16 taps: 8 forward at a1, 8 backward at a1 + 23; r3 moves a1 to the next column
polyphase:
	bkrep   r2, .outputs_end
	mov     a1l, r0
	add     #23, a1
	mov     a1l, r1
	add     r3, a1
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #6
	mac     [r4++], [r0++], a0
	rep     #7
	mac     [r4++], [r1--], a0
	add     p*, a0
	shfi    a0, a0, #3
	ROUND(a0)
	mov     a0h, [r5++]
.outputs_end:
	ret

// ---- short blocks ----

// Three windows of 6 values. They land at 6, 12 and 18 of the 36 samples and overlap by 6.

segment p REGION_C REGION_C_END
short_block:
	load    #3, stepi
	COPY_VAR(V_SHORT_IN, V_X_PTR)
	SET_VAR(V_SHORT_OUT, (MP3_IMDCT_OUT + 6))
	SET_VAR(V_WINDOWS, 3)

// the windows are interleaved: every third value
next_window:
	mov     VAR(V_SHORT_IN), a1
	mov     MP3_IMDCT_SHORT, r4
	mov     MP3_IMDCT_CORE, r1
	bkrep   #5, .short_rows_end
	mov     a1l, r0
	clr     a0                              // 6 x 6 matrix
	mpy     [r4++], [r0++s], a0
	rep     #4
	mac     [r4++], [r0++s], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.short_rows_end:
	mov     MP3_WINDOW_SHORT, r4
	mov     #2, r3
	LOAD_PTR(r1, V_SHORT_OUT)
	mov     MP3_IMDCT_CORE, r0
	call    window_up
	mov     (MP3_IMDCT_CORE + 2), r0
	call    window_down
	mov     (MP3_IMDCT_CORE + 3), r0
	call    window_up
	mov     (MP3_IMDCT_CORE + 5), r0
	call    window_down
	ADD_VAR(V_SHORT_IN, #1)
	ADD_VAR(V_SHORT_OUT, #6)
	DEC_VAR(V_WINDOWS)
	br      next_window, neq
	load    #32, stepi
	br      overlap_add

// ---- job ----

job:
	mov     MP3_VARS, r7
	ARG(V_TYPE)
	mov     [r0++], a1
	mov     a1l, VAR(V_CHANNELS)
	mov     r0, a1
	mov     a1l, VAR(V_RECORD)
	cmp     #MP3_JOB_COEFFICIENTS, a0
	br      synthesize, eq
	call    dequantize_channel
	mov     VAR(V_CHANNELS), a0
	cmp     #2, a0
	br      synthesize, neq

	// mid/side: left = mid + side, right = mid - side; the ARM left room for the sum
	mov     VAR(V_RECORD), a0
	add     #MP3_JOB_CHANNEL_WORDS, a0
	mov     a0l, r0
	call    dequantize_channel
	mov     VAR(V_TYPE), a0
	cmp     #MP3_JOB_QUANTIZED_MS, a0
	br      synthesize, neq
	LOAD_PTR(r2, V_RECORD)
	mov     [r2], r0
	mov     VAR(V_RECORD), a0
	add     #MP3_JOB_CHANNEL_WORDS, a0
	mov     a0l, r2
	mov     [r2], r1
	mov     575, r3
	bkrep   r3, .mid_side_end
	mov     [r0], a0
	add     [r1], a0
	mov     [r0], a1
	sub     [r1], a1
	mov     a0l, [r0++]
	mov     a1l, [r1++]
.mid_side_end:

// coefficients are ready: synthesize the channels in turn
synthesize:
	clr     a0
	mov     a0l, VAR(V_CH)
	LOAD_PTR(r2, V_RECORD)
	call    load_channel
	mov     VAR(V_CHANNELS), a0
	cmp     #2, a0
	br      job_end, neq
	SET_VAR(V_CH, 1)
	mov     VAR(V_RECORD), a0
	add     #MP3_JOB_CHANNEL_WORDS, a0
	mov     a0l, r2
	call    load_channel

job_end:
	ret

// r2 = channel of the record
load_channel:
	mov     [r2++], a0
	mov     a0l, VAR(V_SLOT)
	modr    [r2++]
	modr    [r2++]
	modr    [r2++]
	mov     [r2++], a0
	mov     a0l, VAR(V_BLOCK_TYPE)
	mov     [r2++], a0
	mov     a0l, VAR(V_MIXED)
	mov     [r2++], a0
	mov     a0l, VAR(V_SHIFT)
	load    #32, stepi
	br      synthesize_channel

// ---- player ----

// Runs in the command handler: r4 belongs to the interrupted job and is saved, r0..r3 by the mask ROM.
play:
	push    r4
	mov     [r0++], r4
	mov     [r0++], a1

next_part:
	mov     [r0++], r3
	mov     [r0++], r1
	mov     [r0++], r2
	mov     [r0++], a0
	cmp     #0, a0
	br      play_mono, neq
	bkrep   r3, .stereo_end
	mov     [r1++], a0
	mov     a0l, [r4++]
	mov     [r2++], a0
	mov     a0l, [r4++]
.stereo_end:
	br      part_done

// average of both channels; a mono stream has two equal pointers
play_mono:
	bkrep   r3, .mono_end
	mov     [r1++], a0
	add     [r2++], a0
	shr     a0
	mov     a0l, [r4++]
	mov     a0l, [r4++]
.mono_end:

part_done:
	dec     a1
	br      next_part, neq
	pop     r4
	ret
