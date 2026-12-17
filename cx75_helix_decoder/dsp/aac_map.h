#pragma once

// Data memory of the AAC-LC codec: X memory 0x0000..0x5FFF, Y memory 0xF400..0xFFFF.

#define AAC_SLOT0				0x0A00		// 1024 words a channel: coefficients in, PCM out
#define AAC_SLOT1				0x0E00
#define AAC_OVERLAP0			0x3B00		// second half of the last frame
#define AAC_OVERLAP1			0x4D00
#define AAC_OVERLAP_WORDS		1024
#define AAC_SEGMENTS0			0x2900		// window segments of the two jobs of a frame
#define AAC_SEGMENTS1			0x2D00

// scratch
#define AAC_VARS				0x2100
#define AAC_TEMP				0x2140
#define AAC_RECORD				0x2160		// copy of the job record
#define AAC_WORK				0x4200		// 32-bit complex values of the FFT, 2048 words

// Overlay of the dequantization: its program words and those it replaces, its variables and operations. The operations
// share the FFT memory, no FFT runs while they are in use.
#define AAC_DEQUANT_IMAGE		0x2400
#define AAC_RESTORE_IMAGE		0x2500
#define AAC_DEQUANT_VARS		0x25C0
#define AAC_OPERATIONS			AAC_WORK
#define AAC_OPERATIONS_WORDS	1024
#define AAC_OPERATION_WORDS		4
#define AAC_STEREO_WORDS		6
#define AAC_STEREO_MID_SIDE		0
#define AAC_STEREO_INTENSITY	1
#define AAC_STEREO_DOWNMIX		2

// tables
#define AAC_PRE_TWIDDLE_LONG	0x1200
#define AAC_POST_TWIDDLE_LONG	0x1600
#define AAC_SINE_LONG			0x1A00
#define AAC_REVERSE_LONG		0x1E00		// bit-reversed indices
#define AAC_PRE_TWIDDLE_SHORT	0x2000
#define AAC_POST_TWIDDLE_SHORT	0x2080
#define AAC_POW43				0x5300		// |q|^(4/3) with the sign of q, 32 bits, q = -127..127
#define AAC_POW43_ZERO			(AAC_POW43 + 2 * 127)
#define AAC_KBD_LONG			0xF600
#define AAC_FFT_TWIDDLES		0xFA00
#define AAC_SINE_SHORT			0xFC00
#define AAC_KBD_SHORT			0xFC80
#define AAC_REVERSE_SHORT		0xFD00
#define AAC_ONE					0xFD40		// constant windows
#define AAC_ZERO				0xFD41
#define AAC_CONFIG_LONG			0xFD44		// V_M .. V_REVERSE of the two transform sizes
#define AAC_CONFIG_SHORT		0xFD4A
