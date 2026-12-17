// SBR overlay: high frequency generation. Every high band is predicted from a low band, then its energy is summed per
// envelope.
//
// Job record: {-3, first high band, high bands, first row, end row, patches, envelopes, borders, band table, exponents,
// energies} Patch, 4 words per high band: {source band, a0, a1 (Q14, chirp applied), 1 = plain copy}
// Energies: 32 bits per high band and envelope, high word first, sum of squares >> 4.

#include "layout.inc"
#include "../sbr_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

// variables at r7
#define V_LEFT				0
#define V_BAND_TABLE		1
#define V_EXP				2
#define V_BAND				3
#define V_BAND_ROWS			4
#define V_HIGH_START		5
#define V_HIGH_BANDS		6
#define V_ROW_START			7
#define V_ROW_END			8
#define V_PATCHES			9
#define V_ENVELOPES			10
#define V_BORDERS			11
#define V_ENERGIES			12
#define V_HIGH_BAND			13
#define V_SOURCE_BAND		14
#define V_NEW_EXP			15
#define V_BASE_EXP			16
#define V_ENVELOPE			17
#define V_ENERGY_PTR		18

segment p REGION_B REGION_B_END
	mov     [r0], a0
	cmp     #0, a0
	br      REGION_A, ge

patch_job:
	mov     SBR_JOB_VARS, r7
	modr    [r0++]
	ARG(V_HIGH_START)
	ARG(V_HIGH_BANDS)
	ARG(V_ROW_START)
	ARG(V_ROW_END)
	ARG(V_PATCHES)
	ARG(V_ENVELOPES)
	ARG(V_BORDERS)
	ARG(V_BAND_TABLE)
	ARG(V_EXP)
	ARG(V_ENERGIES)
	clr     a0
	mov     a0l, VAR(V_HIGH_BAND)
	load    #1, stepi

next_band:
	// patch of the band; the coefficients go to Y memory for the products
	mov     VAR(V_HIGH_BAND), a0
	shl     a0
	shl     a0
	add     VAR(V_PATCHES), a0
	mov     a0l, r0
	ARG(V_SOURCE_BAND)
	mov     SBR_LPC, r1
	mov     [r0++], a0
	mov     a0l, [r1++]
	mov     [r0++], a0
	mov     a0l, [r1++]
	mov     [r0++], a1

	// the prediction can double a value: one more bit for its exponent
	LOAD_INDEX(r0, V_EXP, V_SOURCE_BAND)
	mov     [r0], a0
	cmp     #0, a1
	br      base_found, neq
	inc     a0

base_found:
	// The band keeps rows of the last frame (0 .. first row - 1). The new exponent must hold them too: look for their
	// largest magnitude.
	mov     a0l, VAR(V_BASE_EXP)
	mov     VAR(V_HIGH_START), a0
	add     VAR(V_HIGH_BAND), a0
	mov     a0l, VAR(V_BAND)
	LOAD_INDEX(r2, V_EXP, V_BAND)
	LOAD_INDEX(r0, V_BAND_TABLE, V_BAND)
	mov     [r0], a0
	mov     a0l, VAR(V_BAND_ROWS)
	LOAD_PTR(r0, V_BAND_ROWS)
	clr     a1
	COPY_VAR(V_LEFT, V_ROW_START)

next_history_row:
	mov     [r0++], a0
	cmp     #0, a0
	br      magnitude, ge
	neg     a0

magnitude:
	cmp     a1, a0
	br      maximum_done, le
	mov     a0, a1

maximum_done:
	DEC_VAR(V_LEFT)
	br      next_history_row, neq

	// bits above 14 in the maximum raise the exponent
	COPY_VAR(V_NEW_EXP, V_BASE_EXP)
	cmp     #0, a1
	br      exponent_found, eq
	mov     [r2], a0
	sub     #14, a0

count_bits:
	cmp     #0, a1
	br      bits_counted, eq
	shr     a1
	inc     a0
	br      count_bits

bits_counted:
	cmp     VAR(V_BASE_EXP), a0
	br      exponent_found, le
	mov     a0l, VAR(V_NEW_EXP)

// the old rows move to the new exponent
exponent_found:
	mov     VAR(V_NEW_EXP), a0
	sub     [r2], a0
	br      history_done, eq
	mov     a0, a1
	mov     16, a0
	sub     a1, a0
	mov     a0l, sv
	LOAD_PTR(r0, V_BAND_ROWS)
	LOAD_PTR(r1, V_BAND_ROWS)
	mov     VAR(V_ROW_START), a0
	dec     a0
	mov     a0l, r3
	bkrep   r3, .requantize_end
	mov     [r0++], a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.requantize_end:
	br      history_done

segment p REGION_C REGION_C_END

// rows first .. end - 1: x[t] + a0 x[t - 1] + a1 x[t - 2] of the source band
history_done:
	mov     VAR(V_NEW_EXP), a0
	mov     a0l, [r2]
	LOAD_INDEX(r0, V_EXP, V_SOURCE_BAND)
	mov     2, a0                           // Q14 to the rounding position
	sub     VAR(V_NEW_EXP), a0
	add     [r0], a0
	mov     a0l, sv
	LOAD_INDEX(r0, V_BAND_TABLE, V_SOURCE_BAND)
	mov     [r0], a0
	add     VAR(V_ROW_START), a0
	mov     a0l, r0
	dec     a0
	mov     a0l, r1
	dec     a0
	mov     a0l, r2
	LOAD_INDEX(r3, V_BAND_ROWS, V_ROW_START)
	mov     VAR(V_ROW_END), a0
	sub     VAR(V_ROW_START), a0
	dec     a0
	mov     a0l, r5
	mov     SBR_LPC, r4
	bkrep   r5, .filter_rows_end
	mov     [r0++], a0                      // x[t] in Q14
	shfi    a0, a0, #14
	mpy     [r4++], [r1++], a1
	mac     [r4--], [r2++], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r3++]
.filter_rows_end:

	// energy of every envelope, its borders are rows
	mov     VAR(V_HIGH_BAND), a0
	shl     a0
	add     VAR(V_ENERGIES), a0
	mov     a0l, VAR(V_ENERGY_PTR)
	clr     a0
	mov     a0l, VAR(V_ENVELOPE)

next_envelope:
	LOAD_INDEX(r0, V_BORDERS, V_ENVELOPE)
	mov     [r0++], a0
	mov     [r0], a1
	sub     a0, a1
	dec     a1
	mov     a1l, r3
	add     VAR(V_BAND_ROWS), a0
	mov     a0l, r1

	// an empty product clears p
	mov     0, y0
	mpy     y0, [r1], a1
	clr     a0
	bkrep   r3, .squares_end
	mov     [r1], y0
	mac     y0, [r1++], a0
.squares_end:
	add     p*, a0
	shfi    a0, a0, #-4
	mov     VAR(V_ENERGY_PTR), a1
	mov     a1l, r1
	mov     a0h, [r1++]
	mov     a0l, [r1++]
	mov     VAR(V_ENERGY_PTR), a0
	add     VAR(V_HIGH_BANDS), a0
	add     VAR(V_HIGH_BANDS), a0
	mov     a0l, VAR(V_ENERGY_PTR)
	INC_VAR(V_ENVELOPE)
	cmp     VAR(V_ENVELOPES), a0
	br      next_envelope, lt
	INC_VAR(V_HIGH_BAND)
	cmp     VAR(V_HIGH_BANDS), a0
	br      next_band, lt
	ret
