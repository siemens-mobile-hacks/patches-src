#pragma once

// Data memory of the QMF codec, in the pages of X and Y memory that the firmware leaves free while it plays.

// rings of the synthesis: 128 columns of 20 words, the 10 newest values of a column stored twice
#define QMF_RING0				0x0A00
#define QMF_RING1				0x1400
#define QMF_RING_WORDS			0x0A00
#define QMF_VARS				0x2400
#define QMF_POS0				0x2440		// newest value in the columns of a ring, 0..9
#define QMF_POS1				0x2441
#define PS_ROWS					0x2442		// for each delay line the row that the slot reads and replaces
#define PS_LINES				5
#define QMF_ROWS				0x2460		// addresses of the 32 matrix rows
#define QMF_BLOCK				0x2480		// delay block of the channel in work before it goes into the columns
// matrix rows n = 0..31 of cos(phi) and sin(phi) of the 64 bands, Q15, in pages of 2 to 8 rows
#define QMF_MATRIX0				0x1E00		// rows 0..7
#define QMF_MATRIX1				0x3B00		// rows 8..15
#define QMF_MATRIX2				0x4D00		// rows 16..23
#define QMF_MATRIX3				0x2900		// rows 24..27
#define QMF_MATRIX4				0x2D00		// rows 28..31

// Parametric stereo: delay lines of complex subband values, a row per slot of delay. The mantissas of a frame and of
// all lines have one exponent.
#define PS_STATE				0x4200
#define PS_STATE_WORDS			1234
#define PS_INPUT_LINE			0x4200		// 2 slots x 30 all-pass bands
#define PS_LINK0				0x4278		// 3 slots x 30 bands
#define PS_LINK1				0x432C		// 4 slots
#define PS_LINK2				0x441C		// 5 slots
#define PS_LONG_LINE			0x4548		// 14 slots x 12 bands
#define PS_SHORT_LINE			0x4698		// 1 slot x 29 bands
#define PS_ALLPASS_WORDS		60
#define PS_LONG_WORDS			24
#define PS_SHORT_WORDS			58
// slot in work, pairs {re, im} of the 71 hybrid subbands
#define PS_SUBBANDS				71
#define PS_SUBBAND_WORDS		142
#define PS_INPUT				0x4700		// s
#define PS_DELAYED				0x4790		// d
#define PS_LEFT					0x4820
#define PS_RIGHT				0x48B0
#define PS_TEMP					0x4940		// 60 words
#define PS_BAND_FACTORS			0x4980		// address of the factors in PS_MIX for each subband
#define PS_FIRST_QMF			14			// words before the row of the 64 QMF bands in PS_LEFT and PS_RIGHT

#define QMF_WINDOW				0xF600		// 640 coefficients in the order of the convolution, Q15
#define QMF_U					0xF880		// row of the channel in work: {re[64], im[64]}
#define QMF_U_MIRROR			0xF900		// {(-1)^k im[k], (-1)^k re[k]}
#define PS_ROTATION				0xF980		// 30 bands x {c.re, -c.im, c.im, c.re}, Q15
#define PS_ROTATION_WORDS		120
#define PS_LINK_FACTORS			0xF9F8		// 3 links x 30 bands x {c.re, -c.im, -g, c.im, c.re, -g, g}, Q15
#define PS_LINK_FACTOR_WORDS	630
#define PS_MIX					0xFC80		// 20 parameter bands x {left s, left d, right s, right d}, Q14
#define PS_MIX_WORDS			80

// Job record: {half, channels, bands in use}. A job synthesizes the time slot in a half of the window and puts its
// PCM at the start of the half: 64 samples per channel, the channels interleaved.
#define QMF_RECORD_WORDS		3
#define QMF_FRAME_SLOTS			32
#define QMF_HALF_WORDS			288
// input: pairs {re, im} as mantissas; mono: the 64 QMF bands; parametric stereo: PS_INPUT, then PS_MIX
// header of a half: the exponent of the slot (value = mantissa * 2^exponent), the shift of the delay lines to it from
// the slot before (left > 0)
#define QMF_EXP					256
#define QMF_SHIFT				257
