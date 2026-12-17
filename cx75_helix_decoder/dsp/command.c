#include "link.h"

#define DSP_COM_SET			(*(volatile uint32_t *) 0xF600001C)
#define DSP_COM_STATUS		(*(volatile uint32_t *) 0xF6000024)
#define SCU_DSP_INT			(*(volatile uint32_t *) 0xF4400030)

/* Pipe 2 is the pipe of the audio driver; pipe 0 belongs to GSM layer 1. The decoder task runs in user mode and cannot
 * mask interrupts: the patch sends commands from one context at a time, the decoder task or the interrupt of the player
 * (MP3 only, while the task sends none). */
#define PIPE				(DSP_SHARED + 0x3D)
#define PIPE_FLAG			(1 << 2)
#define INT_PULSE_LOOPS		200
#define PIPE_WAIT_LOOPS		1000000

static bool wait_pipe(void) {
	for (uint32_t spin = 0; spin < PIPE_WAIT_LOOPS; spin++) {
		if ((DSP_COM_STATUS & PIPE_FLAG) == 0)
			return true;
	}
	return false;
}

bool dsp_command(uint16_t id, const uint16_t *words, uint32_t count) {
	if (!wait_pipe())
		return false;

	PIPE[0] = id;
	for (uint32_t i = 0; i < count; i++)
		PIPE[1 + i] = words[i];
	DSP_COM_SET = PIPE_FLAG;
	SCU_DSP_INT |= PIPE_FLAG;
	for (volatile int i = 0; i < INT_PULSE_LOOPS; i++);
	SCU_DSP_INT &= ~PIPE_FLAG;

	/* a second interrupt would run the answer as a command and replace it by 0 */
	return wait_pipe() && PIPE[0] == (uint16_t) -id;
}
