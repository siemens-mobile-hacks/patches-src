// AAC-LC codec: IMDCT, window and overlap of one channel. The ARM sends 1024 coefficients, scaled to 16 bits, or leaves
// the result of aac_dequant.asm in the slot; the PCM replaces them.
//
// Job record, 13 words:
//	shift       output shift
//	sequence    window sequence of the frame, 2 = eight short windows
//	overlap     1024 words, the second half of the last frame
//	slot        1024 words: coefficients in, PCM out
//	counts[8]   long windows: segments of the output half and of the overlap half; short windows: segments per window
//	segments    records of the windowing, see run_segments
//
// The IMDCT of 2N outputs is a DCT-IV of N = 1024 or 128 points: N/2 complex values are twiddled, transformed by a
// radix-2 FFT in 32 bits and twiddled again. The window segments pick the DCT values in the order the IMDCT unfolds
// them.

#include "layout.inc"
#include "../aac_map.h"

#define VAR(name)		[AAC_VARS + name]
#include "macros.inc"

// 32 x 16 bit products: [r0++] is a 32-bit value, low word first, [r5] a Q15 factor. Sums of value * factor >> 16 in
// a0, the last product still in p. MSU32 subtracts.
#define MPY32()			mov [r5], a1; mov a1l, y0; clr a0; mpysu y0, [r0++], a0; maa y0, [r0++], a0
#define MAC32()			mov [r5], a1; mov a1l, y0; macsu y0, [r0++], a0; maa y0, [r0++], a0
#define MSU32()			mov [r5], a1; neg a1; mov a1l, y0; macsu y0, [r0++], a0; maa y0, [r0++], a0
// 32-bit value at reg, low word first; reg points to the high word and is moved to the low one
#define LOAD32(reg, acc)	mov [reg], acc; shfi acc, acc, #16; modr [reg--]; addl [reg], acc

// variables
#define V_M					0
#define V_L					1
#define V_PRE_TWIDDLE		2
#define V_POST_TWIDDLE		3
#define V_REVERSE			4
#define V_INPUT				5
#define V_SIZE				6
#define V_HALF				7
#define V_TWIDDLE_STEP		8
#define V_K					9
#define V_TWIDDLE_PTR		10
#define V_GROUPS			11
#define V_GROUP_STEP		12
#define V_WINDOW			13
#define V_SEG_PTR			14
#define V_SEGS_LEFT			15
#define V_COUNT				16
#define V_SHIFT				17

// words of the job record
#define R_SHIFT			0
#define R_SEQUENCE		1
#define R_OVERLAP		2
#define R_SLOT			3
#define R_COUNTS		4
#define R_SEGMENTS		12

// places in AAC_TEMP
#define T_W_RE			0			// twiddle w of the butterflies: re, im, -im
#define T_W_IM			1
#define T_W_MINUS_IM	2
#define T_RE			4			// product, 32 bits each
#define T_IM			6
#define T_FIRST			8			// two complex values of the post-twiddle
#define T_LAST			12
#define T_FIRST_W_RE	16			// and their twiddles
#define T_FIRST_W_IM	17
#define T_LAST_W_RE		18
#define T_LAST_W_IM		19

segment p REGION_A REGION_A_END

// ---- DCT-IV ----

// V_M 16-bit values at V_INPUT to V_M 32-bit values at AAC_WORK; V_M .. V_REVERSE describe the size.

// Pre-twiddle: z[n] = (x[2n] + i x[M - 1 - 2n]) * w[n], stored at the bit-reversed place.
dct4:
	LOAD_PTR(r0, V_INPUT)
	mov     VAR(V_INPUT), a0
	add     VAR(V_M), a0
	dec     a0
	mov     a0l, r1
	LOAD_PTR(r4, V_PRE_TWIDDLE)
	LOAD_PTR(r5, V_REVERSE)
	mov     VAR(V_L), a0
	dec     a0
	mov     a0l, r3
	bkrep   r3, .pre_twiddle_end
	mov     [r5++], a1
	shl     a1
	shl     a1
	add     AAC_WORK, a1
	mov     a1l, r2
	mov     [r4++], y0
	clr     a0
	mpy     y0, [r0], a0
	mov     [r4], y0
	mac     y0, [r1], a0
	sub     p*, a0
	mov     a0l, [r2++]
	mov     a0h, [r2++]
	clr     a0
	mpy     y0, [r0], a0
	modr    [r4--]
	mov     [r4++], y0
	mac     y0, [r1], a0
	add     p*, a0
	mov     a0l, [r2++]
	mov     a0h, [r2++]
	modr    [r4++]
	modr    [r0++]
	modr    [r0++]
	modr    [r1--]
	modr    [r1--]
.pre_twiddle_end:
	br      fft

// One twiddle of an FFT stage: the butterflies with index V_K of all groups.
next_twiddle:
	LOAD_PTR(r4, V_TWIDDLE_PTR)
	mov     [r4++], a0
	mov     (AAC_TEMP + T_W_RE), r5
	mov     a0l, [r5++]
	mov     [r4], a0
	mov     a0l, [r5++]
	neg     a0
	mov     a0l, [r5]
	ADD_VAR(V_TWIDDLE_PTR, VAR(V_TWIDDLE_STEP))
	mov     VAR(V_K), a0
	shl     a0
	shl     a0
	add     AAC_WORK, a0
	mov     a0l, r1                         // upper value
	mov     VAR(V_HALF), a1
	shl     a1
	shl     a1
	add     a1, a0
	mov     a0l, r3                         // lower value, HALF further
	mov     VAR(V_GROUPS), a0
	dec     a0
	mov     a0l, r2
	bkrep   r2, .butterflies_end

	// product = lower * twiddle
	mov     r3, r0
	mov     (AAC_TEMP + T_W_RE), r5
	MPY32()
	mov     (AAC_TEMP + T_W_MINUS_IM), r5
	MAC32()
	add     p*, a0
	mov     (AAC_TEMP + T_RE), r5
	mov     a0l, [r5++]
	mov     a0h, [r5]
	mov     r3, r0
	mov     (AAC_TEMP + T_W_IM), r5
	MPY32()
	mov     (AAC_TEMP + T_W_RE), r5
	MAC32()
	add     p*, a0
	mov     (AAC_TEMP + T_IM), r5
	mov     a0l, [r5++]
	mov     a0h, [r5]

	// upper = upper / 2 + product, lower = upper / 2 - product; a stage scales by 1/2 (the products are halved already)
	modr    [r1++]
	LOAD32(r1, a1)
	shfi    a1, a1, #-1
	mov     (AAC_TEMP + T_RE + 1), r5
	LOAD32(r5, a0)
	add     a0, a1
	mov     a1l, [r1++]
	mov     a1h, [r1++]
	sub     a0, a1
	sub     a0, a1
	mov     a1l, [r3++]
	mov     a1h, [r3++]

	// the same for the imaginary part
	modr    [r1++]
	LOAD32(r1, a1)
	shfi    a1, a1, #-1
	mov     (AAC_TEMP + T_IM + 1), r5
	LOAD32(r5, a0)
	add     a0, a1
	mov     a1l, [r1++]
	mov     a1h, [r1++]
	sub     a0, a1
	sub     a0, a1
	mov     a1l, [r3++]
	mov     a1h, [r3++]

	// same index in the next group
	mov     r1, a0
	add     VAR(V_GROUP_STEP), a0
	mov     a0l, r1
	mov     r3, a0
	add     VAR(V_GROUP_STEP), a0
	mov     a0l, r3
.butterflies_end:
	INC_VAR(V_K)
	cmp     VAR(V_HALF), a0
	br      next_twiddle, neq
	mov     VAR(V_SIZE), a0
	shl     a0
	mov     a0l, VAR(V_SIZE)
	cmp     VAR(V_L), a0
	br      next_stage, le

	// Post-twiddle in place, a pair n and L - 1 - n a pass: both are read before the results overwrite them.
	mov     AAC_WORK, r1
	mov     VAR(V_L), a0
	dec     a0
	shl     a0
	shl     a0
	add     AAC_WORK, a0
	mov     a0l, r3
	LOAD_PTR(r4, V_POST_TWIDDLE)
	mov     VAR(V_L), a0
	dec     a0
	shl     a0
	add     VAR(V_POST_TWIDDLE), a0
	mov     a0l, r2
	mov     VAR(V_L), a0
	shr     a0
	dec     a0
	mov     a0l, VAR(V_COUNT)

next_pair:
	mov     (AAC_TEMP + T_FIRST), r5
	mov     r1, r0
	bkrep   #3, .copy_n_end
	mov     [r0++], a0
	mov     a0l, [r5++]
.copy_n_end:
	mov     r3, r0
	bkrep   #3, .copy_m_end
	mov     [r0++], a0
	mov     a0l, [r5++]
.copy_m_end:
	mov     [r4++], a0
	mov     a0l, [r5++]
	mov     [r4++], a0
	mov     a0l, [r5++]
	mov     r2, r0
	mov     [r0++], a0
	mov     a0l, [r5++]
	mov     [r0], a0
	mov     a0l, [r5++]

	// output 2n = Re(first * twiddle)
	mov     (AAC_TEMP + T_FIRST), r0
	mov     (AAC_TEMP + T_FIRST_W_RE), r5
	MPY32()
	mov     (AAC_TEMP + T_FIRST_W_IM), r5
	MSU32()
	add     p*, a0
	mov     r1, r0
	mov     a0l, [r0++]
	mov     a0h, [r0]

	// output M - 1 - 2n = -Im(first * twiddle), the high half of the last value
	mov     (AAC_TEMP + T_FIRST), r0
	mov     (AAC_TEMP + T_FIRST_W_IM), r5
	MPY32()
	mov     (AAC_TEMP + T_FIRST_W_RE), r5
	MAC32()
	add     p*, a0
	neg     a0
	mov     r3, a1
	add     #2, a1
	mov     a1l, r0
	mov     a0l, [r0++]
	mov     a0h, [r0]

	// the same for the last value with its own twiddle
	mov     (AAC_TEMP + T_LAST), r0
	mov     (AAC_TEMP + T_LAST_W_RE), r5
	MPY32()
	mov     (AAC_TEMP + T_LAST_W_IM), r5
	MSU32()
	add     p*, a0
	mov     r3, r0
	mov     a0l, [r0++]
	mov     a0h, [r0]
	mov     (AAC_TEMP + T_LAST), r0
	mov     (AAC_TEMP + T_LAST_W_IM), r5
	MPY32()
	mov     (AAC_TEMP + T_LAST_W_RE), r5
	MAC32()
	add     p*, a0
	neg     a0
	mov     r1, a1
	add     #2, a1
	mov     a1l, r0
	mov     a0l, [r0++]
	mov     a0h, [r0]
	br      pair_done

segment p REGION_C REGION_C_END

// FFT stages: SIZE = 2, 4 .. L points; HALF = SIZE / 2, GROUPS = L / SIZE
fft:
	SET_VAR(V_SIZE, 2)

next_stage:
	mov     VAR(V_SIZE), a0
	shr     a0
	mov     a0l, VAR(V_HALF)

	// the twiddle table is for 512 points: step = 1024 / SIZE words
	mov     1024, a1
	mov     VAR(V_SIZE), a0

find_step:
	shr     a0
	shr     a1
	cmp     #1, a0
	br      find_step, neq
	mov     a1l, VAR(V_TWIDDLE_STEP)
	mov     VAR(V_L), a0
	mov     VAR(V_SIZE), a1

find_groups:
	shr     a0
	shr     a1
	cmp     #1, a1
	br      find_groups, neq
	mov     a0l, VAR(V_GROUPS)

	// words from behind a lower value to the next group
	mov     VAR(V_SIZE), a0
	shl     a0
	shl     a0
	sub     #4, a0
	mov     a0l, VAR(V_GROUP_STEP)
	clr     a0
	mov     a0l, VAR(V_K)
	SET_VAR(V_TWIDDLE_PTR, AAC_FFT_TWIDDLES)
	br      next_twiddle

// ---- windows ----

// Second part of the short block setup: the overlap is zero, all eight windows add to it and to the slot.
short_windows:
	mov     [AAC_RECORD + R_OVERLAP], a0
	mov     a0l, r1
	clr     a0
	mov     1023, a1
	mov     a1l, r3
	rep     r3
	mov     a0l, [r1++]
	mov     [AAC_RECORD + R_SEGMENTS], a0
	mov     a0l, VAR(V_SEG_PTR)
	clr     a0
	mov     a0l, VAR(V_WINDOW)
	mov     AAC_CONFIG_SHORT, r0
	mov     (AAC_VARS + V_M), r1
	bkrep   #4, .config_short_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.config_short_end:
	br      next_window

// V_SEGS_LEFT segments at V_SEG_PTR of 8 words:
//	samples, offset in AAC_WORK, 1 = DCT values forward | 0 = backward, 1 = negate,
//	window pointer, window step 1 | -1 | 0, pointer of the samples to add (0 = the output itself), output pointer
run_segments:
	mov     VAR(V_SHIFT), a0
	mov     a0l, sv

next_segment:
	LOAD_PTR(r2, V_SEG_PTR)
	mov     [r2++], a0
	dec     a0
	mov     a0l, r3
	mov     [r2++], a0
	add     AAC_WORK, a0
	mov     a0l, r0
	mov     [r2++], a0
	cmp     #1, a0
	br      input_forward, eq
	load    #-3, stepi                      // a 32-bit value back, the low word was read already
	br      input_step_done

input_forward:
	load    #1, stepi

input_step_done:
	mov     [r2++], a0
	mov     a0l, VAR(V_COUNT)
	mov     [r2++], a0
	mov     a0l, r4
	mov     [r2++], a0
	cmp     #1, a0
	br      window_forward, eq
	cmp     #0, a0
	br      window_constant, eq
	load    #-1, stepj
	br      window_step_done

window_forward:
	load    #1, stepj
	br      window_step_done

window_constant:
	load    #0, stepj

window_step_done:
	mov     [r2++], a1
	mov     [r2++], a0
	mov     a0l, r1
	cmp     #0, a1
	br      add_output, eq
	mov     a1l, r5
	br      add_selected

add_output:
	mov     r1, r5

add_selected:
	mov     r2, a0
	mov     a0l, VAR(V_SEG_PTR)
	mov     VAR(V_COUNT), a0
	cmp     #0, a0
	br      negative_segment, neq

	// output = DCT value * window * 2^shift + samples to add
	bkrep   r3, .positive_end
	mov     [r4++s], y0
	clr     a0
	mpysu   y0, [r0++], a0
	maa     y0, [r0++s], a0
	add     p*, a0
	shfc    a0, a0
	rnd     a0
	addh    [r5++], a0
	lim     a0, a0
	mov     a0h, [r1++]
.positive_end:
	br      segment_done

negative_segment:
	bkrep   r3, .negative_end
	mov     [r4++s], y0
	clr     a0
	mpysu   y0, [r0++], a0
	maa     y0, [r0++s], a0
	add     p*, a0
	neg     a0
	shfc    a0, a0
	rnd     a0
	addh    [r5++], a0
	lim     a0, a0
	mov     a0h, [r1++]
.negative_end:

segment_done:
	DEC_VAR(V_SEGS_LEFT)
	br      next_segment, neq
	ret

// ---- job ----

segment p REGION_B REGION_B_END
job:
	mov     AAC_RECORD, r1
	bkrep   #12, .copy_record_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.copy_record_end:
	mov     [AAC_RECORD + R_SHIFT], a0
	mov     a0l, VAR(V_SHIFT)
	mov     [AAC_RECORD + R_SEQUENCE], a0
	cmp     #2, a0
	br      short_job, eq

	// long windows: M, L, pre-twiddle, post-twiddle and bit-reversal table
	mov     AAC_CONFIG_LONG, r0
	mov     (AAC_VARS + V_M), r1
	bkrep   #4, .config_long_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.config_long_end:
	mov     [AAC_RECORD + R_SLOT], a0
	mov     a0l, VAR(V_INPUT)
	call    dct4

	// output half: windows the DCT values and adds the overlap of the last frame
	mov     [AAC_RECORD + R_SEGMENTS], a0
	mov     a0l, VAR(V_SEG_PTR)
	mov     [AAC_RECORD + R_COUNTS], a0
	mov     a0l, VAR(V_SEGS_LEFT)
	cmp     #0, a0
	br      first_half_done, eq
	call    run_segments

first_half_done:
	// overlap half: adds to zero
	mov     [AAC_RECORD + R_OVERLAP], a0
	mov     a0l, r1
	clr     a0
	mov     1023, a1
	mov     a1l, r3
	rep     r3
	mov     a0l, [r1++]
	mov     [AAC_RECORD + R_COUNTS + 1], a0
	mov     a0l, VAR(V_SEGS_LEFT)
	cmp     #0, a0
	br      job_end, eq
	call    run_segments

job_end:
	ret

// Short windows: the slot takes the old overlap and the windows add to it, so the coefficients move to the half of
// AAC_WORK that a short FFT leaves free.
short_job:
	mov     [AAC_RECORD + R_SLOT], a0
	mov     a0l, r0
	mov     (AAC_WORK + 1024), a0
	mov     a0l, r1
	mov     1023, a0
	mov     a0l, r3
	bkrep   r3, .save_input_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.save_input_end:
	mov     [AAC_RECORD + R_OVERLAP], a0
	mov     a0l, r0
	mov     [AAC_RECORD + R_SLOT], a0
	mov     a0l, r1
	mov     1023, a0
	mov     a0l, r3
	bkrep   r3, .move_overlap_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.move_overlap_end:
	br      short_windows

next_window:
	mov     VAR(V_WINDOW), a0               // 128 coefficients a window
	shl     a0
	shl     a0
	shl     a0
	shl     a0
	shl     a0
	shl     a0
	shl     a0
	add     (AAC_WORK + 1024), a0
	mov     a0l, VAR(V_INPUT)
	call    dct4
	mov     VAR(V_WINDOW), a0
	add     (AAC_RECORD + R_COUNTS), a0
	mov     a0l, r0
	mov     [r0], a0
	mov     a0l, VAR(V_SEGS_LEFT)
	cmp     #0, a0
	br      window_done, eq
	call    run_segments

window_done:
	INC_VAR(V_WINDOW)
	cmp     #8, a0
	br      next_window, neq
	br      job_end

// rest of the post-twiddle loop of the DCT
pair_done:
	mov     r1, a0
	add     #4, a0
	mov     a0l, r1
	mov     r3, a0
	sub     #4, a0
	mov     a0l, r3
	mov     r2, a0
	sub     #2, a0
	mov     a0l, r2
	DEC_VAR(V_COUNT)
	br      next_pair, ge
	ret
