// Synthesis filter bank of high-quality SBR (complex-valued, ISO 14496-3 4.6.18.4.2): a time slot of 64 complex bands
// to 64 PCM samples, for one channel or the two of parametric stereo. Input and output are in the window (qmf_map.h).
//
// The delay block and the convolution follow libhelix-aac/sbrqmf.c: block value j < 64 is V[j], value 64 + i is
// V[127 - i]. With phi = pi / 64 (k + 0.5) (n + 0.5), A_n = sum(re[k] cos(phi)) and B_n = sum(im[k] sin(phi)),
// n = 0..63, give the whole block: V[n] = B_n - A_n, V[127 - n] = A_n + B_n. Row 63 - n of cos and sin is row n of sin
// and cos with the bands alternately negated, so 32 rows serve: the mirrored input QMF_U_MIRROR gives B_63-n and A_63-n
// from row n.
//
// Parametric stereo (8.6.4.5): the ARM sends the mono signal s as hybrid subbands and the mixing factors. The
// decorrelator gives d: all-pass filters in the subbands 0..29, plain delays of 14 slots in 30..41 and of one slot
// above.

#include "layout.inc"
#include "../qmf_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

#define RING_SLOTS		10
#define COLUMN_WORDS	(2 * RING_SLOTS)

// A ring value is V / 2^12, so that the convolution of loud slots stays in 16 bits. A row sum is V of the mantissas in
// Q15: its high word after a shift by (exponent - 11) is the ring value.
#define RING_SHIFT		11

// one output sample: ten window taps, alternating between column k (newest value first) and column 127 - k (from the
// second newest on)
#define OUTPUT_SAMPLE() \
	LOAD_PTR(r0, Q_A_PTR); LOAD_PTR(r1, Q_B_PTR); clr a0; \
	mpy [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	add p*, a0; shfi a0, a0, #2; ROUND(a0); mov a0h, [r5++s]

// a0 = the sum of re and the row's cos, a1 = that of im and sin, over the b0l + 2 bands in use. r0 = the row, r4 = in.
#define ROW_SUMS(in) \
	clr a0; mpy [r4++], [r0++], a0; rep b0l; mac [r4++], [r0++], a0; add p*, a0; \
	mov VAR(Q_ROW), a1; add #64, a1; mov a1l, r0; mov (in + 64), r4; \
	clr a1; mpy [r4++], [r0++], a1; rep b0l; mac [r4++], [r0++], a1; add p*, a1

// variables at r7
#define Q_HALF			0			// of the window
#define Q_CHANNELS		1
#define Q_LEFT			2			// channels still to do
#define Q_INPUT			3			// row of the channel in work
#define Q_PCM			4			// its first PCM sample
#define Q_RING			5
#define Q_POS_PTR		6
#define Q_COLUMNS		7			// ring + position: column 0 at the newest value
#define Q_A_PTR			8
#define Q_B_PTR			9
#define Q_ROW_PTR		10			// entry of the matrix row in QMF_ROWS
#define Q_ROW			11
#define Q_SUBBANDS		12			// of hybrid_synthesis: next component and how many are left
#define Q_COMPONENTS	13
#define Q_BANDS			14			// that can be in use, the others are zero

// -a0 in a0h, the largest negative value limited
#define NEGATE()	shfi a0, a0, #16; neg a0; lim a0, a0

// Q15 product sum in p and a0 to a 16-bit value in a0h
#define END_Q15()	add p*, a0; shfi a0, a0, #1; ROUND(a0)
#define END_Q14()	add p*, a0; shfi a0, a0, #2; ROUND(a0)

// the next slot reads the row behind r0 of the delay line, the first one after the last
#define NEXT_ROW(index, first, end) \
	mov r0, a0; cmp end, a0; br .next##index, neq; mov first, a0; \
	.next##index: mov a0l, [PS_ROWS + index]

// one all-pass link of the 30 bands, gain g: out = c * delayed - g * in, delayed = in + g * out.
// r0 = row of the delay line, r1 = in, r2 = out, r4 = factors
#define LINK(index, in, out) \
	mov [PS_ROWS + index], a0; mov a0l, r0; mov in, r1; mov out, r2; call link

segment p REGION_B REGION_B_END
	br      job

// 71 subbands at r0 to the row of 64 QMF bands behind PS_FIRST_QMF: the hybrid subbands 0..5, 6..7 and 8..9 add up to
// the QMF bands 0, 1 and 2. r2 = the row.
hybrid_synthesis:
	load    #2, stepi
	mov     PS_TEMP, r1
	mov     (PS_TEMP + 1), r3
	SET_VAR(Q_COMPONENTS, 2)
	mov     r0, a0
	mov     a0l, VAR(Q_SUBBANDS)

hybrid_component:
	mov     [r0++s], a0
	rep     #4
	add     [r0++s], a0
	mov     [r0++s], a1
	add     [r0++s], a1
	shfi    a0, a0, #16
	lim     a0, a0
	mov     a0h, [r1++s]
	shfi    a1, a1, #16
	lim     a1, a1
	mov     a1h, [r1++s]
	mov     [r0++s], a1
	add     [r0++s], a1
	shfi    a1, a1, #16
	lim     a1, a1
	mov     a1h, [r1]
	mov     r3, a0
	mov     a0l, r1
	INC_VAR(Q_SUBBANDS)
	mov     a0l, r0
	DEC_VAR(Q_COMPONENTS)
	br      hybrid_component, neq

	mov     PS_TEMP, r1
	bkrep   #5, .sums_end
	mov     [r1++], a0
	mov     a0l, [r2++]
.sums_end:
	ret

// subbands 0..29 of d: s two slots ago, rotated and through the three links
allpass:
	mov     [PS_ROWS], a0
	mov     a0l, r0
	mov     PS_INPUT, r1
	mov     PS_TEMP, r2
	mov     PS_ROTATION, r4
	bkrep   #29, .rotation_end
	clr     a0
	mpy     [r4++], [r0++], a0
	mac     [r4++], [r0--], a0
	END_Q15()
	mov     a0h, [r2++]
	clr     a0
	mpy     [r4++], [r0++], a0
	mac     [r4++], [r0--], a0
	END_Q15()
	mov     a0h, [r2++]
	mov     [r1++], a0
	mov     a0l, [r0++]
	mov     [r1++], a0
	mov     a0l, [r0++]
.rotation_end:
	NEXT_ROW(0, PS_INPUT_LINE, PS_LINK0)

	mov     PS_LINK_FACTORS, r4
	LINK(1, PS_TEMP, PS_DELAYED)
	NEXT_ROW(1, PS_LINK0, PS_LINK1)
	LINK(2, PS_DELAYED, PS_TEMP)
	NEXT_ROW(2, PS_LINK1, PS_LINK2)
	LINK(3, PS_TEMP, PS_DELAYED)
	NEXT_ROW(3, PS_LINK2, PS_LONG_LINE)
	ret

segment p REGION_C REGION_C_END
// the factors are followed by those of the next link
link:
	bkrep   #29, .link_end
	clr     a0
	mpy     [r4++], [r0++], a0
	mac     [r4++], [r0--], a0
	mac     [r4++], [r1++], a0
	END_Q15()
	mov     a0h, [r2++]
	clr     a0
	mpy     [r4++], [r0++], a0
	mac     [r4++], [r0--], a0
	mac     [r4++], [r1--], a0
	END_Q15()
	mov     a0h, [r2--]
	mov     [r2++], y0
	mpy     y0, [r4], a1
	mov     [r1++], a0
	shfi    a0, a0, #15
	END_Q15()
	mov     a0h, [r0++]
	mov     [r2++], y0
	mpy     y0, [r4++], a1
	mov     [r1++], a0
	shfi    a0, a0, #15
	END_Q15()
	mov     a0h, [r0++]
.link_end:
	ret

// delay line at r0, r3 + 1 words: the old values to r2, those at r1 in their place
delay:
	bkrep   r3, .delay_end
	mov     [r0], a0
	mov     a0l, [r2++]
	mov     [r1++], a0
	mov     a0l, [r0++]
.delay_end:
	ret

// s and the factors of the slot, delay lines at its exponent
load_stereo:
	LOAD_PTR(r0, Q_HALF)
	mov     PS_INPUT, r1
	bkrep   #(PS_SUBBAND_WORDS - 1), .input_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.input_end:
	mov     PS_MIX, r1
	bkrep   #(PS_MIX_WORDS - 1), .factors_end
	mov     [r0++], a0
	mov     a0l, [r1++]
.factors_end:

	// the delay lines follow the exponent of the frame
	mov     VAR(Q_HALF), a0
	add     QMF_SHIFT, a0
	mov     a0l, r0
	mov     [r0], a0
	cmp     #0, a0
	ret     eq
	mov     a0l, sv
	mov     PS_STATE, r0
	mov     (PS_STATE_WORDS - 1), r3
	bkrep   r3, .scale_end
	mov     [r0], a0
	shfi    a0, a0, #16
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r0++]
.scale_end:
	ret

// left = s * f0 + d * f1, right = s * f2 + d * f3 with the factors of the parameter band, then the rows of both
// channels
mix:
	mov     PS_INPUT, r0
	mov     PS_DELAYED, r1
	mov     PS_LEFT, r2
	mov     PS_RIGHT, r3
	mov     PS_BAND_FACTORS, r5
	bkrep   #(PS_SUBBANDS - 1), .mix_end
	mov     [r5], a0
	mov     a0l, r4
	clr     a0
	mpy     [r4++], [r0], a0
	mac     [r4++], [r1], a0
	END_Q14()
	mov     a0h, [r2++]
	clr     a0
	mpy     [r4++], [r0++], a0
	mac     [r4++], [r1++], a0
	END_Q14()
	mov     a0h, [r3++]
	mov     [r5++], a0
	mov     a0l, r4
	clr     a0
	mpy     [r4++], [r0], a0
	mac     [r4++], [r1], a0
	END_Q14()
	mov     a0h, [r2++]
	clr     a0
	mpy     [r4++], [r0++], a0
	mac     [r4++], [r1++], a0
	END_Q14()
	mov     a0h, [r3++]
.mix_end:
	mov     PS_LEFT, r0
	mov     (PS_LEFT + PS_FIRST_QMF), r2
	call    hybrid_synthesis
	mov     PS_RIGHT, r0
	mov     (PS_RIGHT + PS_FIRST_QMF), r2
	call    hybrid_synthesis
	SET_VAR(Q_INPUT, (PS_LEFT + PS_FIRST_QMF))
	ret

segment p REGION_A REGION_A_END
job:
	mov     QMF_VARS, r7
	ARG(Q_HALF)
	ARG(Q_CHANNELS)
	ARG(Q_BANDS)
	COPY_VAR(Q_INPUT, Q_HALF)
	COPY_VAR(Q_PCM, Q_HALF)
	SET_VAR(Q_RING, QMF_RING0)
	SET_VAR(Q_POS_PTR, QMF_POS0)
	COPY_VAR(Q_LEFT, Q_CHANNELS)
	cmp     #2, a0
	call    stereo, eq

next_channel:
	// QMF_U and QMF_U_MIRROR from the pairs of the row
	LOAD_PTR(r0, Q_INPUT)
	mov     QMF_U, r1
	mov     (QMF_U + 64), r2
	mov     QMF_U_MIRROR, r4
	mov     (QMF_U_MIRROR + 64), r5
	bkrep   #31, .copy_end
	mov     [r0++], a0
	mov     a0l, [r1++]
	mov     a0l, [r5++]
	mov     [r0++], a0
	mov     a0l, [r2++]
	mov     a0l, [r4++]
	mov     [r0++], a0
	mov     a0l, [r1++]
	NEGATE()
	mov     a0h, [r5++]
	mov     [r0++], a0
	mov     a0l, [r2++]
	NEGATE()
	mov     a0h, [r4++]
.copy_end:

	// the newest value of every column moves one word down
	LOAD_PTR(r0, Q_POS_PTR)
	mov     [r0], a0
	add     #(RING_SLOTS - 1), a0
	cmp     #RING_SLOTS, a0
	br      position_done, lt
	sub     #RING_SLOTS, a0

position_done:
	mov     a0l, [r0]
	add     VAR(Q_RING), a0
	mov     a0l, VAR(Q_COLUMNS)

	// QMF_BLOCK from the rows n = 0..31: V[n] and V[127 - n] with QMF_U, V[63 - n] and V[64 + n] with QMF_U_MIRROR
	mov     VAR(Q_HALF), a0
	add     QMF_EXP, a0
	mov     a0l, r0
	mov     [r0], a0
	sub     #RING_SHIFT, a0
	mov     a0l, sv
	SET_VAR(Q_ROW_PTR, QMF_ROWS)
	mov     VAR(Q_BANDS), a0
	sub     #2, a0
	mov     a0l, b0l
	mov     QMF_BLOCK, r2
	mov     (QMF_BLOCK + 64), r3
	mov     (QMF_BLOCK + 63), r1
	mov     (QMF_BLOCK + 127), r5
	bkrep   #31, .rows_end
	LOAD_PTR(r0, Q_ROW_PTR)
	mov     [r0], a0
	mov     a0l, VAR(Q_ROW)
	INC_VAR(Q_ROW_PTR)
	LOAD_PTR(r0, Q_ROW)
	mov     QMF_U, r4
	ROW_SUMS(QMF_U)
	sub     a0, a1
	shfi    a0, a0, #1
	add     a1, a0
	shfc    a1, a1
	ROUND(a1)
	mov     a1h, [r2++]
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r3++]
	LOAD_PTR(r0, Q_ROW)
	mov     QMF_U_MIRROR, r4
	ROW_SUMS(QMF_U_MIRROR)
	sub     a1, a0
	shfi    a1, a1, #1
	add     a0, a1
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1--]
	shfc    a1, a1
	ROUND(a1)
	mov     a1h, [r5--]
.rows_end:

	// every value of the block into its column twice, 10 words apart
	mov     QMF_BLOCK, r0
	LOAD_PTR(r2, Q_COLUMNS)
	mov     VAR(Q_COLUMNS), a0
	add     #RING_SLOTS, a0
	mov     a0l, r3
	load    #COLUMN_WORDS, stepi
	bkrep   #127, .columns_end
	mov     [r0++], a0
	mov     a0l, [r2++s]
	mov     a0l, [r3++s]
.columns_end:

	// 64 outputs, sample k from the columns k and 127 - k, into the half: the input is no longer needed there
	mov     VAR(Q_COLUMNS), a0
	mov     a0l, VAR(Q_A_PTR)
	add     (127 * COLUMN_WORDS + 1), a0
	mov     a0l, VAR(Q_B_PTR)
	load    #2, stepi
	load    #1, stepj
	mov     VAR(Q_CHANNELS), a0
	cmp     #1, a0
	br      stride_done, eq
	load    #2, stepj

stride_done:
	mov     QMF_WINDOW, r4
	LOAD_PTR(r5, Q_PCM)
	bkrep   #63, .outputs_end
	OUTPUT_SAMPLE()
	ADD_VAR(Q_A_PTR, COLUMN_WORDS)
	ADD_VAR(Q_B_PTR, -COLUMN_WORDS)
.outputs_end:

	// right channel: its row, ring, and the odd PCM samples
	DEC_VAR(Q_LEFT)
	ret     eq
	SET_VAR(Q_INPUT, (PS_RIGHT + PS_FIRST_QMF))
	INC_VAR(Q_PCM)
	SET_VAR(Q_RING, QMF_RING1)
	SET_VAR(Q_POS_PTR, QMF_POS1)
	br      next_channel

// s of the slot to the rows of both channels
stereo:
	call    load_stereo

	call    allpass

	// plain delays
	mov     [PS_ROWS + 4], a0
	mov     a0l, r0
	mov     (PS_INPUT + PS_ALLPASS_WORDS), r1
	mov     (PS_DELAYED + PS_ALLPASS_WORDS), r2
	mov     (PS_LONG_WORDS - 1), r3
	call    delay
	NEXT_ROW(4, PS_LONG_LINE, PS_SHORT_LINE)
	mov     PS_SHORT_LINE, r0
	mov     (PS_SHORT_WORDS - 1), r3
	call    delay
	br      mix
