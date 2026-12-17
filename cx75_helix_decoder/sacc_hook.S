	.syntax unified
	.arm

#include "firmware.h"

	/* sddsacc_session_start/stop: no SACC chip to wake up or put to standby. */
	.section .jump.sacc_session_start, "ax"
	b ADDR_sacc_session_start_skip

	.section .jump.sacc_session_stop, "ax"
	b ADDR_sacc_session_stop_skip

	/* sddsacc_request_job: execute jobs in the software SACC instead of the SACC process and chip. */
	.section .jump.sacc_request_job, "ax"
	b sacc_execute_job

	/* add_build_audio_path_config: mpegplayer plays through the DSP PCM0 channel (DL_PCM0_S = MP3-AAC) instead of SACC
	 * I2S. */
	.section .jump.mpegplayer_dl_pcm0_source, "ax"
	mov r0, #1

	/* SDD SACC process descriptor: the software SACC handles its messages. */
	.section .ref.sacc_process, "a"
	.word sacc_process
