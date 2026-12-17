// SBR overlay: envelope adjustment of the high bands: gain, noise and added sines.
//
// Job record: {-4, first high band, high bands, first row, end row, envelopes, borders, gains, sines, output exponents,
//	noise index, sine phase, noise table, band table, exponents}
// Gains, 4 words per envelope and band: {gain, shift, noise level, shift}
// Sines, 25 words per envelope: {count, {band + 1, value for even phases, value for odd phases} x 8}

#include "layout.inc"
#include "../sbr_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

#define SINE_WORDS		25			// per envelope

// variables at r7
#define V_GAINS				0
#define V_SINES				1
#define V_OUT_EXP			2
#define V_NOISE_INDEX		3
#define V_SINE_PHASE0		4
#define V_NOISE_TABLE		5
#define V_ROW				6
#define V_GAIN_PTR			7
#define V_SUM				8
#define V_SINE_PHASE		9
#define V_SINES_LEFT		10
#define V_BAND_TABLE		11
#define V_EXP				12
#define V_BAND				13
#define V_HIGH_START		14
#define V_HIGH_BANDS		15
#define V_ROW_START			16
#define V_ROW_END			17
#define V_ENVELOPES			18
#define V_BORDERS			19
#define V_HIGH_BAND			20
#define V_ENVELOPE			21

segment p REGION_B REGION_B_END
	mov     [r0], a0
	cmp     #0, a0
	br      REGION_A, ge

gain_job:
	mov     SBR_JOB_VARS, r7
	modr    [r0++]
	ARG(V_HIGH_START)
	ARG(V_HIGH_BANDS)
	ARG(V_ROW_START)
	ARG(V_ROW_END)
	ARG(V_ENVELOPES)
	ARG(V_BORDERS)
	ARG(V_GAINS)
	ARG(V_SINES)
	ARG(V_OUT_EXP)
	ARG(V_NOISE_INDEX)
	ARG(V_SINE_PHASE0)
	ARG(V_NOISE_TABLE)
	ARG(V_BAND_TABLE)
	ARG(V_EXP)
	clr     a0
	mov     a0l, VAR(V_HIGH_BAND)
	load    #1, stepi

// rows outside of the envelopes keep their value: to the new exponent
next_requantized:
	mov     VAR(V_HIGH_START), a0
	add     VAR(V_HIGH_BAND), a0
	mov     a0l, VAR(V_BAND)
	LOAD_INDEX(r0, V_OUT_EXP, V_BAND)
	LOAD_INDEX(r1, V_EXP, V_BAND)
	mov     [r0], a1
	mov     [r0], a0
	sub     [r1], a0
	mov     a1l, [r1]
	br      band_requantized, eq
	mov     a0, a1
	mov     16, a0
	sub     a1, a0
	mov     a0l, sv
	LOAD_INDEX(r0, V_BAND_TABLE, V_BAND)
	mov     [r0], a0
	mov     a0l, r0
	mov     a0l, r1
	mov     VAR(V_ROW_START), a1
	dec     a1
	mov     a1l, r3
	bkrep   r3, .rows_before_end
	mov     [r0++], a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.rows_before_end:
	LOAD_INDEX(r0, V_BAND_TABLE, V_BAND)
	mov     [r0], a0
	add     VAR(V_ROW_END), a0
	mov     a0l, r0
	mov     a0l, r1
	mov     (BAND_ROWS - 1), a1
	sub     VAR(V_ROW_END), a1
	br      band_requantized, lt
	mov     a1l, r3
	bkrep   r3, .rows_after_end
	mov     [r0++], a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.rows_after_end:

band_requantized:
	INC_VAR(V_HIGH_BAND)
	cmp     VAR(V_HIGH_BANDS), a0
	br      next_requantized, lt
	clr     a0
	mov     a0l, VAR(V_ENVELOPE)
	COPY_VAR(V_GAIN_PTR, V_GAINS)

// rows of the envelopes
next_envelope:
	LOAD_INDEX(r0, V_BORDERS, V_ENVELOPE)
	mov     [r0], a0
	mov     a0l, VAR(V_ROW)
	br      next_row

segment p REGION_C REGION_C_END

// row * gain + noise * level; noise runs through a table of 512 values
next_row:
	LOAD_PTR(r1, V_GAIN_PTR)
	LOAD_INDEX(r4, V_BAND_TABLE, V_HIGH_START)
	mov     VAR(V_HIGH_BANDS), a0
	dec     a0
	mov     a0l, r3
	bkrep   r3, .bands_end
	mov     [r4++], a0
	add     VAR(V_ROW), a0
	mov     a0l, r0
	mov     [r1++], y0
	mpy     y0, [r0], a1
	mov     [r1++], a0
	mov     a0l, sv
	clr     a0
	add     p*, a0
	shfc    a0, a0
	rnd     a0
	shfi    a0, a0, #-16
	mov     a0l, VAR(V_SUM)
	LOAD_INDEX(r2, V_NOISE_INDEX, V_NOISE_TABLE)
	mov     VAR(V_NOISE_INDEX), a0
	inc     a0
	and     (NOISE_WORDS - 1), a0
	mov     a0l, VAR(V_NOISE_INDEX)
	mov     [r1++], y0
	mpy     y0, [r2], a1
	mov     [r1++], a0
	mov     a0l, sv
	clr     a0
	add     p*, a0
	shfc    a0, a0
	rnd     a0
	shfi    a0, a0, #-16
	add     VAR(V_SUM), a0
	shfi    a0, a0, #16
	lim     a0, a0
	mov     a0h, [r0]
.bands_end:

	// the sines of the envelope
	mov     VAR(V_ENVELOPE), a1
	mov     0, a0

find_sines:
	cmp     #0, a1
	br      sines_found, eq
	add     #SINE_WORDS, a0
	dec     a1
	br      find_sines

sines_found:
	add     VAR(V_SINES), a0
	mov     a0l, r1
	mov     [r1++], a0
	cmp     #0, a0
	br      row_done, eq
	mov     a0l, VAR(V_SINES_LEFT)

	// the phase advances by a quarter turn a row: +even, +odd, -even, -odd
	LOAD_PTR(r0, V_BORDERS)
	mov     VAR(V_SINE_PHASE0), a0
	add     VAR(V_ROW), a0
	sub     [r0], a0
	and     3, a0
	mov     a0l, VAR(V_SINE_PHASE)

next_sine:
	mov     [r1++], a0
	dec     a0
	add     VAR(V_HIGH_START), a0
	mov     a0l, VAR(V_BAND)
	LOAD_INDEX(r0, V_BAND_TABLE, V_BAND)
	mov     [r0], a0
	add     VAR(V_ROW), a0
	mov     a0l, r0
	mov     VAR(V_SINE_PHASE), a0
	and     1, a0
	br      value_selected, eq
	modr    [r1++]

value_selected:
	mov     [r1], a1
	mov     VAR(V_SINE_PHASE), a0
	and     2, a0
	br      add_sine, eq
	neg     a1

add_sine:
	mov     [r0], a0
	add     a1, a0
	shfi    a0, a0, #16
	lim     a0, a0
	mov     a0h, [r0]
	mov     VAR(V_SINE_PHASE), a0
	and     1, a0
	br      sine_added, neq
	modr    [r1++]                          // always three words a sine

sine_added:
	modr    [r1++]
	DEC_VAR(V_SINES_LEFT)
	br      next_sine, neq

row_done:
	LOAD_INDEX(r0, V_BORDERS, V_ENVELOPE)
	modr    [r0++]
	INC_VAR(V_ROW)
	cmp     [r0], a0
	br      next_row, lt

	// next envelope: four words a band
	mov     VAR(V_GAIN_PTR), a0
	add     VAR(V_HIGH_BANDS), a0
	add     VAR(V_HIGH_BANDS), a0
	add     VAR(V_HIGH_BANDS), a0
	add     VAR(V_HIGH_BANDS), a0
	mov     a0l, VAR(V_GAIN_PTR)
	INC_VAR(V_ENVELOPE)
	cmp     VAR(V_ENVELOPES), a0
	br      next_envelope, lt
	clr     a0
	mov     a0l, VAR(V_HIGH_BAND)

// the bands have the output exponents now
store_exponents:
	mov     VAR(V_HIGH_START), a0
	add     VAR(V_HIGH_BAND), a0
	mov     a0l, VAR(V_BAND)
	LOAD_INDEX(r0, V_OUT_EXP, V_BAND)
	LOAD_INDEX(r1, V_EXP, V_BAND)
	mov     [r0], a0
	mov     a0l, [r1]
	INC_VAR(V_HIGH_BAND)
	cmp     VAR(V_HIGH_BANDS), a0
	br      store_exponents, lt
	ret
