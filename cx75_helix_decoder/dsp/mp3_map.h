#pragma once

// Data memory of the MP3 codec: X memory 0x0000..0x5FFF, Y memory 0xF400..0xFFFF.

// granule slots: values in, PCM out; two per channel, one plays while the next one is synthesized
#define MP3_SLOT_LEFT			0x0A00
#define MP3_SLOT_RIGHT			0x0E80
#define MP3_SLOT_WORDS			576

// state from granule to granule, zero at the start of a stream
#define MP3_STATE				0x1400
#define MP3_STATE_WORDS			0x0E00
#define MP3_V0					0x1400		// rings of the polyphase window: 2 halves x 17 columns x 32 words
#define MP3_V1					0x1840
#define MP3_OVERLAP0			0x1C80		// second half of the last IMDCT, 32 x 18
#define MP3_OVERLAP1			0x1EC0
#define MP3_VARS				0x21E0

// scratch
#define MP3_IMDCT_OUT			0x2100		// 36 windowed samples of a subband
#define MP3_IMDCT_CORE			0x2140
#define MP3_DCT_OUT				0x2160
#define MP3_X					0x2400		// coefficients of a channel
#define MP3_SEGMENTS			0x2900		// dequantization segments of a granule
#define MP3_Y					0x4D00		// subband samples, 18 slots x 32 subbands
#define MP3_DCT_IN				0xFCA4
#define MP3_IMDCT_IN			0xFCC4

// tables
#define MP3_POW43				0x3B00		// |q|^(4/3) with the sign of q, 32 bits, q = -255..255
#define MP3_POW43_ZERO			(MP3_POW43 + 2 * 255)
#define MP3_IMDCT_LONG			0x4200		// 18 x 18
#define MP3_DCT					0x4344		// 33 x 32
#define MP3_POLYPHASE			0xFA00
#define MP3_IMDCT_SHORT			0xFBF8		// 6 x 6
#define MP3_WINDOW_NORMAL		0xFC1C
#define MP3_WINDOW_START		0xFC40
#define MP3_WINDOW_STOP			0xFC64
#define MP3_WINDOW_SHORT		0xFC88
#define MP3_ALIAS_CS			0xFC94
#define MP3_ALIAS_CA			0xFC9C

// job records
#define MP3_JOB_QUANTIZED		2
#define MP3_JOB_QUANTIZED_MS	3
#define MP3_JOB_COEFFICIENTS	4
#define MP3_JOB_CHANNEL_WORDS	7
#define MP3_SEGMENT_WORDS		4
