// SBR overlay: analysis filter bank, 32 PCM samples of the AAC core to 32 subband samples per slot, and the job that
// keeps the last rows of a channel for its next frame.
//
// Job records:
//	{-1, history, input, output high words, output low words, bands, slots, position variable}
//		history: 512 words, newest sample first; the position variable points to the newest sample of the last slot
//		output: 32-bit values in two matrices of 32 rows per band
//	{-5, band table, exponents, delay rows, delay exponents}

#include "layout.inc"
#include "../sbr_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

// variables at r7: S_ of the analysis, V_ of save_delay
#define S_HISTORY			0
#define S_INPUT				1
#define S_OUT_HIGH			2
#define S_OUT_LOW			3
#define S_BANDS				4
#define S_ANA_SLOTS			5
#define S_COS_ROW			6
#define S_ROW				7
#define S_HISTORY_START		8
#define S_HISTORY_POS		9

#define V_DELAY				0
#define V_DELAY_EXP			1
#define V_BAND_TABLE		2
#define V_EXP				3
#define V_BAND				4

segment p REGION_B REGION_B_END
	mov     [r0], a0
	cmp     #0, a0
	br      REGION_A, ge
	cmp     SBR_JOB_SAVE_DELAY, a0
	br      save_delay, eq

analysis_job:
	mov     SBR_VARS, r7
	modr    [r0++]
	ARG(S_HISTORY_START)
	ARG(S_INPUT)
	ARG(S_OUT_HIGH)
	ARG(S_OUT_LOW)
	ARG(S_BANDS)
	ARG(S_ANA_SLOTS)
	ARG(S_HISTORY_POS)

// The history moves down by 32 words a slot. At the bottom the 288 words still in use go back to the top.
next_slot:
	LOAD_PTR(r0, S_HISTORY_POS)
	mov     [r0], a0
	cmp     VAR(S_HISTORY_START), a0
	br      history_ready, neq
	mov     VAR(S_HISTORY_START), a0
	add     (HISTORY_WORDS - 1), a0
	mov     a0l, r0
	add     #HISTORY_TOP, a0
	mov     a0l, r1
	mov     (HISTORY_WORDS - 1), a0
	mov     a0l, r3
	bkrep   r3, .move_history_end
	mov     [r0--], a0
	mov     a0l, [r1--]
.move_history_end:
	mov     VAR(S_HISTORY_START), a0
	add     #HISTORY_TOP, a0

history_ready:
	sub     #32, a0
	mov     a0l, VAR(S_HISTORY)

	// the new samples, newest first
	LOAD_PTR(r0, S_HISTORY_POS)
	mov     VAR(S_HISTORY), a0
	mov     a0l, [r0]
	mov     VAR(S_INPUT), a0
	add     #31, a0
	mov     a0l, r0
	inc     a0
	mov     a0l, VAR(S_INPUT)
	LOAD_PTR(r1, S_HISTORY)
	bkrep   #31, .insert_input_end
	mov     [r0--], a0
	mov     a0l, [r1++]
.insert_input_end:

	// Window and folding: 32 values of 10 taps, every 64th sample. A value adds two branches with {window pointer,
	// history offset} from the pair table; both pointers go down by 64.
	load    #-64, stepi
	load    #-64, stepj
	mov     SBR_ANALYSIS_PAIRS, r2
	mov     SBR_ANALYSIS_V, r3
	bkrep   #31, .fold_end
	mov     [r2++], a1
	mov     a1l, r4
	mov     [r2++], a1
	add     VAR(S_HISTORY), a1
	mov     a1l, r0
	clr     a0
	mpy     [r4++s], [r0++s], a0
	rep     #3
	mac     [r4++s], [r0++s], a0
	mov     [r2++], a1
	mov     a1l, r4
	mov     [r2++], a1
	add     VAR(S_HISTORY), a1
	mov     a1l, r0
	rep     #4
	mac     [r4++s], [r0++s], a0
	add     p*, a0
	ROUND(a0)
	mov     a0h, [r3++]
.fold_end:
	load    #2, stepi
	load    #2, stepj
	clr     a0
	mov     a0l, VAR(S_ROW)
	SET_VAR(S_COS_ROW, SBR_ANALYSIS_COS)
	br      next_row

segment p REGION_C REGION_C_END

// 32-point transform: the even and odd values give two sums for a pair of bands, sum and difference
next_row:
	mov     VAR(S_ROW), a0
	shl     a0
	add     SBR_ANALYSIS_OUT, a0
	mov     a0l, r1
	mov     VAR(S_ROW), a1
	shl     a1
	mov     (SBR_ANALYSIS_OUT + 62), a0
	sub     a1, a0
	mov     a0l, r2
	LOAD_PTR(r4, S_COS_ROW)                 // even values
	mov     SBR_ANALYSIS_V, r0
	clr     a0
	mpy     [r4++s], [r0++s], a0
	rep     #14
	mac     [r4++s], [r0++s], a0
	add     p*, a0
	mov     VAR(S_COS_ROW), a1              // odd values
	inc     a1
	mov     a1l, r4
	mov     (SBR_ANALYSIS_V + 1), r0
	clr     a1
	mpy     [r4++s], [r0++s], a1
	rep     #14
	mac     [r4++s], [r0++s], a1
	add     p*, a1
	add     a1, a0                          // band ROW = even + odd
	shl     a1                              // band 31 - ROW = even - odd
	sub     a0, a1
	neg     a1

	// 32 bits, 8 fraction bits less
	shfi    a0, a0, #-8
	shfi    a1, a1, #-8
	mov     a0l, [r1++]
	mov     a0h, [r1++]
	mov     a1l, [r2++]
	mov     a1h, [r2++]
	ADD_VAR(S_COS_ROW, #32)
	INC_VAR(S_ROW)
	cmp     #16, a0
	br      next_row, lt
	mov     VAR(S_BANDS), a0
	dec     a0
	mov     a0l, r3

	// low words and high words go to separate matrices, a row of 32 slots per band
	mov     SBR_ANALYSIS_OUT, r0
	load    #32, stepi
	LOAD_PTR(r1, S_OUT_HIGH)
	LOAD_PTR(r2, S_OUT_LOW)
	bkrep   r3, .store_bands_end
	mov     [r0++], a0
	mov     a0l, [r2++s]
	mov     [r0++], a0
	mov     a0l, [r1++s]
.store_bands_end:
	load    #1, stepi
	INC_VAR(S_OUT_HIGH)
	INC_VAR(S_OUT_LOW)
	DEC_VAR(S_ANA_SLOTS)
	br      next_slot, neq
	ret

// Rows 32..39 of every band are the delay rows 0..7 of the next frame.
save_delay:
	mov     SBR_JOB_VARS, r7
	modr    [r0++]
	ARG(V_BAND_TABLE)
	ARG(V_EXP)
	ARG(V_DELAY)
	ARG(V_DELAY_EXP)
	LOAD_PTR(r4, V_BAND_TABLE)
	LOAD_PTR(r1, V_DELAY)
	load    #1, stepi
	clr     a0
	mov     a0l, VAR(V_BAND)

next_band:
	mov     [r4++], a0
	add     #32, a0
	mov     a0l, r0
	bkrep   #7, .save_rows_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.save_rows_end:
	INC_VAR(V_BAND)
	cmp     #64, a0
	br      next_band, lt
	LOAD_PTR(r0, V_EXP)
	LOAD_PTR(r1, V_DELAY_EXP)
	bkrep   #63, .save_exponents_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.save_exponents_end:
	ret
