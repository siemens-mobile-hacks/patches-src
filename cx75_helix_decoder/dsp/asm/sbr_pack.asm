// SBR overlay: the 32-bit bands of the analysis become 16-bit rows with one exponent per band, and the DSP sums the
// covariances that the ARM needs for the linear prediction.
//
// Job record: {-2, bands, high words, low words, delay rows, delay exponents, band table, exponents, covariances}
// A band has 40 rows: 8 delay rows from the last frame and 32 new ones. Covariances: 5 values of 32 bits per band, high
// word first. Bands above the low ones get their delay rows and silence.

#include "layout.inc"
#include "../sbr_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

// [r5++] = sum of 38 products of the rows at r0 and r4 >> 4
#define CORRELATE() \
	clr a0; mpy [r4++], [r0++], a0; rep #36; mac [r4++], [r0++], a0; add p*, a0; \
	shfi a0, a0, #-4; mov a0h, [r5++]; mov a0l, [r5++]
#define MUL8(acc)		shl acc; shl acc; shl acc

// variables at r7
#define V_LOW_BANDS			0
#define V_IN_HIGH			1
#define V_IN_LOW			2
#define V_DELAY				3
#define V_DELAY_EXP			4
#define V_BAND_TABLE		5
#define V_EXP				6
#define V_COVARIANCE		7
#define V_BAND				8
#define V_BAND_EXP			9
#define V_BAND_ROWS			10

segment p REGION_B REGION_B_END
	mov     [r0], a0
	cmp     #0, a0
	br      REGION_A, ge

pack_job:
	mov     SBR_JOB_VARS, r7
	modr    [r0++]
	ARG(V_LOW_BANDS)
	ARG(V_IN_HIGH)
	ARG(V_IN_LOW)
	ARG(V_DELAY)
	ARG(V_DELAY_EXP)
	ARG(V_BAND_TABLE)
	ARG(V_EXP)
	ARG(V_COVARIANCE)
	clr     a0
	mov     a0l, VAR(V_BAND)
	load    #1, stepi

// a1 = OR of all magnitudes of the band: its top bit gives the exponent
next_band:
	LOAD_INDEX(r0, V_DELAY_EXP, V_BAND)
	mov     [r0], a0
	mov     a0l, sv
	mov     VAR(V_BAND), a0
	MUL8(a0)
	add     VAR(V_DELAY), a0
	mov     a0l, r1
	clr     a1
	bkrep   #7, .delay_mask_end
	mov     [r1++], a0
	shfc    a0, a0
	cmp     #0, a0
	neg     a0 lt
	or      a0, a1
.delay_mask_end:
	mov     VAR(V_BAND), a0
	MUL8(a0)
	shl     a0
	shl     a0
	mov     a0, b0
	add     VAR(V_IN_HIGH), a0
	mov     a0l, r2
	mov     b0l, a0
	add     VAR(V_IN_LOW), a0
	mov     a0l, r3
	bkrep   #31, .input_mask_end
	clr     a0
	mov     [r2++], a0h
	addl    [r3++], a0
	cmp     #0, a0
	neg     a0 lt
	or      a0, a1
.input_mask_end:

	// mantissas below 2^14
	clr     a0
	mov     a0l, VAR(V_BAND_EXP)

find_exponent:
	cmp     0x3FFF, a1
	br      exponent_found, le
	shfi    a1, a1, #-1
	INC_VAR(V_BAND_EXP)
	br      find_exponent

// delay rows: from their old exponent to the new one
exponent_found:
	LOAD_INDEX(r0, V_EXP, V_BAND)
	mov     VAR(V_BAND_EXP), a0
	mov     a0l, [r0]
	LOAD_INDEX(r0, V_BAND_TABLE, V_BAND)
	mov     [r0], a0
	mov     a0l, VAR(V_BAND_ROWS)
	mov     a0l, r4
	LOAD_INDEX(r0, V_DELAY_EXP, V_BAND)
	mov     [r0], a0
	add     #16, a0
	sub     VAR(V_BAND_EXP), a0
	mov     a0l, sv
	mov     VAR(V_BAND), a0
	MUL8(a0)
	add     VAR(V_DELAY), a0
	mov     a0l, r1
	bkrep   #7, .write_delay_end
	mov     [r1++], a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r4++]
.write_delay_end:

	// new rows
	mov     16, a0
	sub     VAR(V_BAND_EXP), a0
	mov     a0l, sv
	mov     b0l, a0
	add     VAR(V_IN_HIGH), a0
	mov     a0l, r2
	mov     b0l, a0
	add     VAR(V_IN_LOW), a0
	mov     a0l, r3
	bkrep   #31, .write_input_end
	clr     a0
	mov     [r2++], a0h
	addl    [r3++], a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r4++]
.write_input_end:

// the DSP multiplies two rows only from X and Y memory: the second operand is a copy in Y
copy_band:
	LOAD_PTR(r0, V_BAND_ROWS)
	mov     SBR_BAND_COPY, r1
	bkrep   #39, .copy_rows_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.copy_rows_end:
	br      covariances

segment p REGION_C REGION_C_END

// rows t = 0..37: x[t + 1] x[t + 2], x[t + 1] x[t + 1], x[t] x[t + 1], x[t] x[t], x[t] x[t + 2]
covariances:
	mov     VAR(V_COVARIANCE), a0
	mov     VAR(V_BAND), a1
	mov     a1, b1
	MUL8(a1)
	add     a1, a0                          // band * 10 words
	mov     b1l, a1
	shl     a1
	add     a1, a0
	mov     a0l, r5
	LOAD_PTR(r0, V_BAND_ROWS)
	mov     (SBR_BAND_COPY + 2), r4
	modr    [r0++]
	CORRELATE()
	LOAD_PTR(r0, V_BAND_ROWS)
	mov     (SBR_BAND_COPY + 1), r4
	modr    [r0++]
	CORRELATE()
	LOAD_PTR(r0, V_BAND_ROWS)
	mov     (SBR_BAND_COPY + 1), r4
	CORRELATE()
	LOAD_PTR(r0, V_BAND_ROWS)
	mov     SBR_BAND_COPY, r4
	CORRELATE()
	LOAD_PTR(r0, V_BAND_ROWS)
	mov     (SBR_BAND_COPY + 2), r4
	CORRELATE()
	INC_VAR(V_BAND)
	cmp     VAR(V_LOW_BANDS), a0
	br      next_band, lt

// the rest of the 64 bands
next_high_band:
	mov     VAR(V_BAND), a0
	cmp     #64, a0
	ret     ge
	LOAD_INDEX(r0, V_DELAY_EXP, V_BAND)
	mov     [r0], a1
	LOAD_INDEX(r0, V_EXP, V_BAND)
	mov     a1l, [r0]
	LOAD_INDEX(r0, V_BAND_TABLE, V_BAND)
	mov     [r0], a0
	mov     a0l, r4
	mov     VAR(V_BAND), a0
	MUL8(a0)
	add     VAR(V_DELAY), a0
	mov     a0l, r1
	bkrep   #7, .high_delay_end
	mov     [r1++], a0
	mov     a0l, [r4++]
.high_delay_end:
	clr     a0
	mov     31, a1
	mov     a1l, r3
	rep     r3
	mov     a0l, [r4++]
	INC_VAR(V_BAND)
	br      next_high_band
