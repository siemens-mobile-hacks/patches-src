	.syntax unified
	.arm
	.text

/*
 * Word copies to the DSP Shared RAM: an stm of eight words takes about 14 cycles a word there, single stores about 22
 * (PMB8875, measured with the DSP idle).
 *
 * void shared_copy_words(volatile uint32_t *dst, const uint32_t *src, uint32_t words)
 * void shared_clear_words(volatile uint32_t *dst, uint32_t words)
 *
 * The PCM player buffer of the DSP starts at the high half of a word: an stm there takes the source shifted by a sample.
 *
 * void shared_copy_player_frames(volatile int16_t *dst, const int16_t *src, uint32_t frames)
 */
	.global shared_copy_words
	.type shared_copy_words, %function
shared_copy_words:
	push	{r4-r10, lr}
	subs	r2, r2, #8
	blo		2f
1:
	ldmia	r1!, {r3-r10}
	stmia	r0!, {r3-r10}
	subs	r2, r2, #8
	bhs		1b
2:
	adds	r2, r2, #8
	beq		4f
3:
	ldr		r3, [r1], #4
	str		r3, [r0], #4
	subs	r2, r2, #1
	bne		3b
4:
	pop		{r4-r10, pc}
	.size shared_copy_words, . - shared_copy_words

	.global shared_clear_words
	.type shared_clear_words, %function
shared_clear_words:
	push	{r4-r9, lr}
	mov		r2, #0
	mov		r3, #0
	mov		r4, #0
	mov		r5, #0
	mov		r6, #0
	mov		r7, #0
	mov		r8, #0
	mov		r9, #0
	subs	r1, r1, #8
	blo		2f
1:
	stmia	r0!, {r2-r9}
	subs	r1, r1, #8
	bhs		1b
2:
	adds	r1, r1, #8
	beq		4f
3:
	str		r2, [r0], #4
	subs	r1, r1, #1
	bne		3b
4:
	pop		{r4-r9, pc}
	.size shared_clear_words, . - shared_clear_words

/* r12 = source word that has its high half still to go */
	.macro SHIFT_WORDS first, second, rest:vararg
	mov		\first, \first, lsr #16
	orr		\first, \first, \second, lsl #16
	.ifnb \rest
	SHIFT_WORDS \second, \rest
	.endif
	.endm

	.global shared_copy_player_frames
	.type shared_copy_player_frames, %function
shared_copy_player_frames:
	push	{r4-r11, lr}
	ldr		r12, [r1], #4
	strh	r12, [r0], #2
	sub		r2, r2, #1
	subs	r2, r2, #8
	blo		2f
1:
	ldmia	r1!, {r4-r11}
	mov		r3, r12
	mov		r12, r11
	SHIFT_WORDS r3, r4, r5, r6, r7, r8, r9, r10, r11
	stmia	r0!, {r3-r10}
	subs	r2, r2, #8
	bhs		1b
2:
	adds	r2, r2, #8
	beq		4f
3:
	ldr		r4, [r1], #4
	SHIFT_WORDS r12, r4
	str		r12, [r0], #4
	mov		r12, r4
	subs	r2, r2, #1
	bne		3b
4:
	mov		r12, r12, lsr #16
	strh	r12, [r0]
	pop		{r4-r11, pc}
	.size shared_copy_player_frames, . - shared_copy_player_frames
