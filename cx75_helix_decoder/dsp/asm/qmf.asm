// Synthesis filter bank of high-quality SBR (complex-valued, ISO 14496-3 4.6.18.4.2): the 32 time slots of a frame,
// 64 complex bands each, to 64 PCM samples per slot, for one channel or the two of parametric stereo. The job takes the
// slots from the window as the ARM writes them (qmf_map.h), so no command passes per slot.
//
// The delay block and the convolution follow libhelix-aac/sbrqmf.c: block value j < 64 is V[j], value 64 + i is
// V[127 - i]. With phi = pi / 64 (k + 0.5) (n + 0.5), A_n = sum(re[k] cos(phi)) and B_n = sum(im[k] sin(phi)),
// n = 0..63, give the whole block: V[n] = B_n - A_n, V[127 - n] = A_n + B_n. Row 63 - n of cos and sin is row n of sin
// and cos with the bands alternately negated, so 32 rows serve: the mirrored input QMF_U_MIRROR gives B_63-n and A_63-n
// from row n.

#include "layout.inc"
#include "../qmf_map.h"

#define VAR(name)		[r7 + name]
#include "macros.inc"

#define RING_SLOTS		10
#define COLUMN_WORDS	(2 * RING_SLOTS)

// A ring value is V / 2^12, so that the convolution of loud slots stays in 16 bits. A row sum is V of the mantissas in
// Q15: its high word after a shift by (exponent - 11) is the ring value.
#define RING_SHIFT		11

// polls of QMF_SEQ: WAIT_ROUNDS x 32767, more than 100 ms
#define WAIT_ROUNDS		64

// one output sample: ten window taps, alternating between column k (newest value first) and column 127 - k (from the
// second newest on)
#define OUTPUT_SAMPLE() \
	LOAD_PTR(r0, Q_A_PTR); LOAD_PTR(r1, Q_B_PTR); clr a0; \
	mpy [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	mac [r4++], [r0++s], a0; mac [r4++], [r1++s], a0; \
	add p*, a0; shfi a0, a0, #2; ROUND(a0); mov a0h, [r5++s]

// variables at r7
#define Q_CHANNELS		0
#define Q_SLOT			1			// number of the slot in work + 1, the value of QMF_SEQ that starts it
#define Q_HALF			2			// its half of the window
#define Q_WAIT			3
#define Q_INPUT			4			// row of the channel in work
#define Q_PCM			5			// its first PCM sample
#define Q_EXP_PTR		6			// its exponent
#define Q_LEFT			7			// channels still to do
#define Q_RING			8
#define Q_POS_PTR		9
#define Q_COLUMNS		10			// ring + position: column 0 at the newest value
#define Q_A_PTR			11
#define Q_B_PTR			12
#define Q_ROW_PTR		13			// entry of the matrix row in QMF_ROWS
#define Q_ROW			14

segment p REGION_B REGION_B_END
	br      job

segment p REGION_A REGION_A_END
job:
	mov     QMF_VARS, r7
	ARG(Q_CHANNELS)
	SET_VAR(Q_SLOT, 1)
	SET_VAR(Q_HALF, WINDOW)

// the rows of the slot: wait for QMF_SEQ of its half
next_slot:
	SET_VAR(Q_WAIT, WAIT_ROUNDS)
	mov     VAR(Q_HALF), a0
	add     QMF_SEQ, a0
	mov     a0l, r0

wait_round:
	mov     0x7FFF, a1

wait:
	mov     [r0], a0
	cmp     VAR(Q_SLOT), a0
	br      rows_ready, eq
	cmp     QMF_END, a0
	br      job_end, eq
	sub     #1, a1
	br      wait, gt
	DEC_VAR(Q_WAIT)
	br      wait_round, gt
	ret

rows_ready:
	COPY_VAR(Q_INPUT, Q_HALF)
	COPY_VAR(Q_PCM, Q_HALF)
	mov     VAR(Q_HALF), a0
	add     QMF_EXP0, a0
	mov     a0l, VAR(Q_EXP_PTR)
	COPY_VAR(Q_LEFT, Q_CHANNELS)
	SET_VAR(Q_RING, QMF_RING0)
	SET_VAR(Q_POS_PTR, QMF_POS0)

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
	neg     a0
	mov     a0l, [r5++]
	mov     [r0++], a0
	mov     a0l, [r2++]
	neg     a0
	mov     a0l, [r4++]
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
	LOAD_PTR(r0, Q_EXP_PTR)
	mov     [r0], a0
	sub     #RING_SHIFT, a0
	mov     a0l, sv
	SET_VAR(Q_ROW_PTR, QMF_ROWS)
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
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #62
	mac     [r4++], [r0++], a0
	add     p*, a0
	clr     a1
	mpy     [r4++], [r0++], a1
	rep     #62
	mac     [r4++], [r0++], a1
	add     p*, a1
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
	clr     a0
	mpy     [r4++], [r0++], a0
	rep     #62
	mac     [r4++], [r0++], a0
	add     p*, a0
	clr     a1
	mpy     [r4++], [r0++], a1
	rep     #62
	mac     [r4++], [r0++], a1
	add     p*, a1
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

	// 64 outputs, sample k from the columns k and 127 - k, into the half: its row is in QMF_U already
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

	// second channel: its row, exponent, ring, and the odd PCM samples
	DEC_VAR(Q_LEFT)
	br      slot_done, eq
	ADD_VAR(Q_INPUT, QMF_ROW_WORDS)
	INC_VAR(Q_PCM)
	INC_VAR(Q_EXP_PTR)
	SET_VAR(Q_RING, QMF_RING1)
	SET_VAR(Q_POS_PTR, QMF_POS1)
	br      next_channel

slot_done:
	mov     VAR(Q_HALF), a0
	add     QMF_DONE, a0
	mov     a0l, r0
	mov     VAR(Q_SLOT), a0
	mov     a0l, [r0]
	INC_VAR(Q_SLOT)
	cmp     #(QMF_FRAME_SLOTS + 1), a0
	br      job_end, eq
	// slot s in half s & 1
	SET_VAR(Q_HALF, WINDOW)
	mov     VAR(Q_SLOT), a0
	and     1, a0
	br      next_slot, neq
	SET_VAR(Q_HALF, (WINDOW + QMF_HALF_WORDS))
	br      next_slot

job_end:
	ret
