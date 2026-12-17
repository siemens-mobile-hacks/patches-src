// SBR synthesis filter bank, the resident part of the HE-AAC codec: 64 bands x 16-bit subband rows to 64 PCM samples
// per slot (real-valued, low-power SBR). The other steps are overlays in the regions B and C: sbr_analysis.asm,
// sbr_pack.asm, sbr_patch.asm, sbr_gain.asm. Every overlay starts with a branch to this program, so a synthesis job
// runs with any of
// them.
//
// Job record, first word >= 0:
//	shift       exponent of the row: the bands are scaled to it
//	columns     ring of the channel: 64 columns of 20 words, its position in the word before
//	slots       time slots to synthesize
//	output      PCM pointer, 64 samples a slot
//	row         first row of the subband matrix
//	bands before border, border, bands from border on
//	band table  pointers to the rows of the 64 bands
//	exponents   of the 64 bands

#include "layout.inc"
#include "../sbr_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

// one output sample: ten window taps, alternating between two columns of the ring, newest value first
#define OUTPUT_SAMPLE() \
	LOAD_PTR(r0, S_A_PTR); LOAD_PTR(r1, S_B_PTR); clr a0; \
	mpy [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	add p*, a0; shfi a0, a0, #2; ROUND(a0); mov a0h, [r5++]

// pointers of the two columns, offsets from the current position of the ring
#define SET_COLUMNS(a, b) \
	mov VAR(S_COLUMNS), a0; add VAR(S_RING), a0; add a, a0; mov a0l, VAR(S_A_PTR); \
	mov VAR(S_COLUMNS), a0; add VAR(S_RING), a0; add b, a0; mov a0l, VAR(S_B_PTR)

#define RING_SLOTS		10
#define COLUMN_WORDS	(2 * RING_SLOTS)

// variables at r7
#define S_SHIFT				0
#define S_COLUMNS			1
#define S_PCM_OUT			2
#define S_SLOTS				3
#define S_RING				4
#define S_A_PTR				5
#define S_B_PTR				6
#define S_XB_ROW			7
#define S_BANDS_BEFORE		8
#define S_BORDER			9
#define S_BANDS_FROM		10
#define S_BAND_TABLE		11
#define S_EXPONENTS			12
#define S_ROW_BANDS			13

segment p REGION_A REGION_A_END
synthesis_job:
	mov     SBR_VARS, r7
	ARG(S_SHIFT)
	ARG(S_COLUMNS)
	ARG(S_SLOTS)
	ARG(S_PCM_OUT)
	ARG(S_XB_ROW)
	ARG(S_BANDS_BEFORE)
	ARG(S_BORDER)
	ARG(S_BANDS_FROM)
	ARG(S_BAND_TABLE)
	ARG(S_EXPONENTS)

// Input row: band k comes from its own row block with its own exponent.
next_slot:
	mov     VAR(S_BANDS_FROM), a1
	mov     VAR(S_XB_ROW), a0
	cmp     VAR(S_BORDER), a0
	br      bands_selected, ge
	mov     VAR(S_BANDS_BEFORE), a1

bands_selected:
	mov     a1l, VAR(S_ROW_BANDS)
	load    #1, stepi
	mov     SBR_ROW, r1
	LOAD_PTR(r4, S_BAND_TABLE)
	LOAD_PTR(r5, S_EXPONENTS)
	cmp     #0, a1
	br      row_zero, eq
	dec     a1
	mov     a1l, r3
	bkrep   r3, .row_bands_end
	mov     VAR(S_SHIFT), a1
	sub     [r5++], a1
	mov     16, a0
	sub     a1, a0
	mov     a0l, sv
	mov     [r4++], a0
	add     VAR(S_XB_ROW), a0
	mov     a0l, r0
	mov     [r0], a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.row_bands_end:

// bands above the SBR range are silent
row_zero:
	mov     64, a0
	sub     VAR(S_ROW_BANDS), a0
	br      row_done, eq
	dec     a0
	mov     a0l, r3
	clr     a0
	rep     r3
	mov     a0l, [r1++]

// Transform of the row: sums of mirrored bands give the even columns of the ring, differences the odd ones.
row_done:
	mov     VAR(S_SHIFT), a0
	sub     #10, a0
	mov     a0l, sv
	mov     VAR(S_COLUMNS), a0
	dec     a0
	mov     a0l, r0
	mov     [r0], a0
	mov     a0l, VAR(S_RING)
	mov     SBR_ROW, r0
	mov     (SBR_ROW + 63), r1
	mov     SBR_SUM_DIFF, r2
	mov     (SBR_SUM_DIFF + 32), r3
	bkrep   #31, .sum_diff_end
	mov     [r0], a0
	add     [r1], a0
	mov     a0l, [r2++]
	mov     [r0++], a1
	sub     [r1--], a1
	mov     a1l, [r3++]
.sum_diff_end:

	// every value is stored twice, 10 words apart: ten consecutive words never wrap
	mov     SBR_DCT, r0
	LOAD_INDEX(r2, S_COLUMNS, S_RING)
	add     #RING_SLOTS, a0
	mov     a0l, r3
	load    #COLUMN_WORDS, stepi
	bkrep   #31, .dct_rows_end
	mov     SBR_SUM_DIFF, r4
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #30
	mac     [r4++], [r0++], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r2++s]
	mov     a0h, [r3++s]
	mov     (SBR_SUM_DIFF + 32), r4
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #30
	mac     [r4++], [r0++], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r2++s]
	mov     a0h, [r3++s]
.dct_rows_end:

	// 64 outputs: columns 32..63 up, column 0, then 1..31; the second column of the window runs in the opposite
	// direction
	load    #-2, stepi
	mov     SBR_SYNTHESIS_WINDOW, r4
	LOAD_PTR(r5, S_PCM_OUT)
	SET_COLUMNS(650, 649)
	bkrep   #31, .upper_half_end
	OUTPUT_SAMPLE()
	ADD_VAR(S_A_PTR, -COLUMN_WORDS)
	ADD_VAR(S_B_PTR, COLUMN_WORDS)
.upper_half_end:
	SET_COLUMNS(10, 9)
	OUTPUT_SAMPLE()
	SET_COLUMNS(30, 1269)
	bkrep   #30, .lower_half_end
	OUTPUT_SAMPLE()
	ADD_VAR(S_A_PTR, COLUMN_WORDS)
	ADD_VAR(S_B_PTR, -COLUMN_WORDS)
.lower_half_end:

	// next slot
	load    #1, stepi
	mov     VAR(S_RING), a0
	inc     a0
	cmp     #RING_SLOTS, a0
	br      ring_done, neq
	clr     a0

ring_done:
	mov     VAR(S_COLUMNS), a1
	dec     a1
	mov     a1l, r0
	mov     a0l, [r0]
	ADD_VAR(S_PCM_OUT, #64)
	INC_VAR(S_XB_ROW)
	DEC_VAR(S_SLOTS)
	br      next_slot, neq
	ret
