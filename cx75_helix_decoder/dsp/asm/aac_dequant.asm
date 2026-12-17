// Overlay of the AAC codec: dequantization and joint stereo of a channel element. It replaces the start of the regions
// B and C
// while one job runs; the queue then restores them (aac.c).
//
// Job record: {channels, {operations, count} x channels, stereo operations, count}
// Operation: {samples - 1, shift, factor, address}, in place.
// Stereo operation: {0 mid/side | 1 intensity | 2 downmix, samples - 1, left, right, shift, factor}

#include "layout.inc"
#include "../aac_map.h"

#define VAR(name)		[AAC_DEQUANT_VARS + name]
#include "macros.inc"

// variables
#define V_DQ_CHANNELS		0
#define V_DQ_LEFT			1
#define V_DQ_RECORD			2

segment p REGION_B REGION_B_END
	br      dequantize_job

segment p REGION_C REGION_C_END
dequantize_job:
	ARG(V_DQ_CHANNELS)
	load    #1, stepi

next_channel:
	mov     [r0++], a0
	mov     a0l, r2
	mov     [r0++], a0
	mov     r0, a1
	mov     a1l, VAR(V_DQ_RECORD)
	mov     AAC_POW43_ZERO, a1
	call    dequantize_ops
	LOAD_PTR(r0, V_DQ_RECORD)
	DEC_VAR(V_DQ_CHANNELS)
	br      next_channel, neq
	LOAD_PTR(r0, V_DQ_RECORD)
	mov     [r0++], a0
	mov     a0l, r2
	mov     [r0++], a0

// a0 = stereo operations left, r2 = next one
next_stereo_op:
	cmp     #0, a0
	ret     eq
	mov     a0l, VAR(V_DQ_LEFT)
	mov     [r2++], a1
	mov     [r2++], a0
	mov     a0l, r3
	mov     [r2++], a0
	mov     a0l, r0
	mov     [r2++], a0
	mov     a0l, r1
	mov     [r2++], a0
	mov     a0l, sv
	mov     [r2++], y0
	cmp     #AAC_STEREO_INTENSITY, a1
	br      intensity, eq
	br      downmix, gt

	// the ARM left one bit of room for the sum
	bkrep   r3, .mid_side_end
	mov     [r0], a0
	add     [r1], a0
	mov     [r0], a1
	sub     [r1], a1
	mov     a0l, [r0++]
	mov     a1l, [r1++]
.mid_side_end:
	br      stereo_op_done

// mono output: the average goes to the left channel
downmix:
	bkrep   r3, .downmix_end
	mov     [r0], a0
	add     [r1], a0
	shfi    a0, a0, #-1
	mov     a0l, [r0++]
	modr    [r1++]
.downmix_end:
	br      stereo_op_done

// right = left * factor * 2^shift
intensity:
	bkrep   r3, .scale_right_end
	clr     a0
	mpy     y0, [r0++], a0
	add     p*, a0
	shfc    a0, a0
	ROUND(a0)
	mov     a0h, [r1++]
.scale_right_end:

stereo_op_done:
	mov     VAR(V_DQ_LEFT), a0
	dec     a0
	br      next_stereo_op

// a0 = operations at r2, a1 = AAC_POW43_ZERO.
// output = sign(q) * |q|^(4/3) * factor * 2^shift, the table has a 32-bit value per q, low word first
dequantize_ops:
	cmp     #0, a0
	ret     eq
	mov     a0l, VAR(V_DQ_LEFT)

next_op:
	mov     [r2++], a0
	mov     a0l, r3
	mov     [r2++], a0
	mov     a0l, sv
	mov     [r2++], y0
	mov     [r2++], a0
	mov     a0l, r0
	mov     a0l, r1
	bkrep   r3, .samples_end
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
	mov     a0h, [r1++]
.samples_end:
	DEC_VAR(V_DQ_LEFT)
	br      next_op, neq
	ret
