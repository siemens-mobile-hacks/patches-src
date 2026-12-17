	.syntax unified
	.arm
	.text

/*
 * void dsp_pack_words(volatile uint32_t *dst, const int32_t *src, uint32_t words, uint32_t shift)
 * dst[i] = (uint16_t) ((src[2i] + round) >> shift) | ((src[2i + 1] + round) >> shift) << 16, round = (1 << shift) >> 1;
 * words is a multiple of 4, the shifted values must fit 16 bits
 */
	.global dsp_pack_words
	.type dsp_pack_words, %function
dsp_pack_words:
	push	{r4-r11, lr}
	mov		r12, #1
	mov		r12, r12, lsl r3
	mov		r12, r12, lsr #1
1:
	ldmia	r1!, {r4-r11}
	add		r4, r4, r12
	add		r5, r5, r12
	add		r6, r6, r12
	add		r7, r7, r12
	add		r8, r8, r12
	add		r9, r9, r12
	add		r10, r10, r12
	add		r11, r11, r12
	mov		r4, r4, asr r3
	mov		r5, r5, asr r3
	mov		r6, r6, asr r3
	mov		r7, r7, asr r3
	mov		r8, r8, asr r3
	mov		r9, r9, asr r3
	mov		r10, r10, asr r3
	mov		r11, r11, asr r3
	mov		r4, r4, lsl #16
	mov		r6, r6, lsl #16
	mov		r8, r8, lsl #16
	mov		r10, r10, lsl #16
	mov		r4, r4, lsr #16
	mov		r6, r6, lsr #16
	mov		r8, r8, lsr #16
	mov		r10, r10, lsr #16
	orr		r4, r4, r5, lsl #16
	orr		r5, r6, r7, lsl #16
	orr		r6, r8, r9, lsl #16
	orr		r7, r10, r11, lsl #16
	stmia	r0!, {r4-r7}
	subs	r2, r2, #4
	bhi		1b
	pop		{r4-r11, pc}
	.size dsp_pack_words, . - dsp_pack_words

/*
 * void dsp_pack_sign_magnitude_words(volatile uint32_t *dst, const int32_t *src, uint32_t words)
 * src holds sign|magnitude values (sign in bit 31) that fit 16 bits; dst[i] = (uint16_t) v[2i] | v[2i + 1] << 16;
 * words is a multiple of 4
 */
	.global dsp_pack_sign_magnitude_words
	.type dsp_pack_sign_magnitude_words, %function
dsp_pack_sign_magnitude_words:
	push	{r4-r11, lr}
1:
	ldmia	r1!, {r4-r11}
	.irp	reg, r4, r5, r6, r7, r8, r9, r10, r11
	bic		r12, \reg, #0x80000000
	eor		r12, r12, \reg, asr #31
	sub		\reg, r12, \reg, asr #31
	.endr
	mov		r4, r4, lsl #16
	mov		r6, r6, lsl #16
	mov		r8, r8, lsl #16
	mov		r10, r10, lsl #16
	mov		r4, r4, lsr #16
	mov		r6, r6, lsr #16
	mov		r8, r8, lsr #16
	mov		r10, r10, lsr #16
	orr		r4, r4, r5, lsl #16
	orr		r5, r6, r7, lsl #16
	orr		r6, r8, r9, lsl #16
	orr		r7, r10, r11, lsl #16
	stmia	r0!, {r4-r7}
	subs	r2, r2, #4
	bhi		1b
	pop		{r4-r11, pc}
	.size dsp_pack_sign_magnitude_words, . - dsp_pack_sign_magnitude_words

/*
 * uint32_t dsp_collect_bits(const int32_t *values, uint32_t count)
 * OR of value ^ (value >> 31): every value is in -(bits + 1)..bits; count is a multiple of 4
 */
	.global dsp_collect_bits
	.type dsp_collect_bits, %function
dsp_collect_bits:
	push	{r4, r5}
	mov		r12, #0
1:
	ldmia	r0!, {r2-r5}
	.irp	reg, r2, r3, r4, r5
	eor		\reg, \reg, \reg, asr #31
	orr		r12, r12, \reg
	.endr
	subs	r1, r1, #4
	bhi		1b
	mov		r0, r12
	pop		{r4, r5}
	bx		lr
	.size dsp_collect_bits, . - dsp_collect_bits

/* uint32_t dsp_find_max_magnitude(const int32_t *values, uint32_t count), count is a multiple of 4 */
	.global dsp_find_max_magnitude
	.type dsp_find_max_magnitude, %function
dsp_find_max_magnitude:
	push	{r4, r5}
	mov		r12, #0
1:
	ldmia	r0!, {r2-r5}
	.irp	reg, r2, r3, r4, r5
	cmp		\reg, r12
	movgt	r12, \reg
	cmn		\reg, r12
	rsblt	r12, \reg, #0
	.endr
	subs	r1, r1, #4
	bhi		1b
	mov		r0, r12
	pop		{r4, r5}
	bx		lr
	.size dsp_find_max_magnitude, . - dsp_find_max_magnitude

/*
 * void dsp_read_interleaved(int16_t *dst, const volatile uint32_t *src, uint32_t words)
 * the 2 * words samples at src to every second sample from dst on; words is a multiple of 4
 */
	.global dsp_read_interleaved
	.type dsp_read_interleaved, %function
dsp_read_interleaved:
	push	{r4, r5}
1:
	ldmia	r1!, {r3, r4, r5, r12}
	.irp	reg, r3, r4, r5, r12
	strh	\reg, [r0], #4
	mov		\reg, \reg, lsr #16
	strh	\reg, [r0], #4
	.endr
	subs	r2, r2, #4
	bhi		1b
	pop		{r4, r5}
	bx		lr
	.size dsp_read_interleaved, . - dsp_read_interleaved
