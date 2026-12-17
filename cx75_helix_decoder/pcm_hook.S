	.syntax unified
	.arm

#include "firmware.h"

	/* WAV format check of the media framework: accept any sample rate, block align and sample size. */
	.section .jump.wav_format_check, "ax"
	cmp lr, lr
	ldrheq r3, [r4, #0x2E]
	ldrheq r12, [r2, #8]
	cmpeq lr, lr
	ldrheq r3, [r4, #0x20]
	ldrheq r2, [r2]
	cmpeq lr, lr

	.section .jump.wav_rate_lookup, "ax"
	cmpeq r3, r3

	/* PcmPlayer_Open: accept any sample rate instead of 8000 Hz. */
	.section .jump.pcm_player_open_rate, "ax"
	cmp r0, r0

	.section .ref.pcm_player_set_dsp_params, "a"
	.word pcm_player_set_dsp_params_any_rate

	.section .jump.pcm_player_copy_frame, "ax"
	b pcm_player_copy_frame

	/* PcmPlayer_SwitchBuffer: the DSP frame is 0x140 samples, the source frame size is in bytes. */
	.section .jump.pcm_player_clear_ram_frame, "ax"
	mov r3, #0x140

	.section .jump.pcm_player_clear_dsp_frame, "ax"
	mov r3, #0x140

	/* PcmPlayer_Hisr: switch buffers when less than one source frame remains. */
	.section .jump.pcm_player_buffer_end, "ax"
	bl pcm_player_buffer_end_minus_frame

	/* pmic_audio_set_dac_sample_rate: take the rate code chosen for the playing file once. */
	.section .jump.pmic_dac_sample_rate, "ax"
	stmfd sp!, {r3, lr}
	ldr r2, =ADDR_pcm_player
	ldrb r3, [r2]
	cmp r3, #0
	movne r0, r3
	movne r3, #0
	strbne r3, [r2]
	b ADDR_pmic_dac_sample_rate_resume
	.ltorg

	.text
pcm_player_buffer_end_minus_frame:
	ldr r3, [r4, #0x24]
	sub r1, r1, r3
	bx lr

	/*
	 * Audio script, DL_PCM0_S = MP3-AAC branch (WAV player and software SACC): DSP biquad block JTAB(3, 0x2F).
	 * The stock coefficients are an 8 kHz speech high-pass that the DSP runs over the interleaved L/R stream,
	 * so it removes everything where L and R are alike. Pass-through instead.
	 */
	.section .data.pcm0_biquad, "a"
	.hword 0x0000, 0x0000, 0x7FFF, 0x0000, 0x0000
	.hword 0x0000, 0x0000, 0x0000, 0x0000, 0x7FFF
