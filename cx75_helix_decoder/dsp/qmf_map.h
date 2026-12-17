#pragma once

// Data memory of the QMF codec, in the pages of X and Y memory that the firmware leaves free while it plays.

// rings of the synthesis: 128 columns of 20 words, the 10 newest values of a column stored twice
#define QMF_RING0				0x0A00
#define QMF_RING1				0x1400
#define QMF_RING_WORDS			0x0A00
#define QMF_VARS				0x2400
#define QMF_POS0				0x2440		// newest value in the columns of a ring, 0..9
#define QMF_POS1				0x2441
#define QMF_ROWS				0x2460		// addresses of the 32 matrix rows
#define QMF_BLOCK				0x2480		// delay block of the channel in work before it goes into the columns
// matrix rows n = 0..31 of cos(phi) and sin(phi) of the 64 bands, Q15, in three parts
#define QMF_MATRIX0				0x1E00		// rows 0..7
#define QMF_MATRIX1				0x4200		// rows 8..23
#define QMF_MATRIX2				0x3B00		// rows 24..31

#define QMF_WINDOW				0xF600		// 640 coefficients in the order of the convolution, Q15
#define QMF_U					0xF880		// row of the channel in work: {re[64], im[64]}
#define QMF_U_MIRROR			0xF900		// {(-1)^k im[k], (-1)^k re[k]}

// Job record: {channels}. The job synthesizes the time slots of a frame as the ARM hands them over in the halves of
// the window, slot s in half s & 1: input first, then the header word QMF_SEQ = s + 1. The DSP puts the PCM of the
// slot at the start of the half (64 samples per channel, the channels interleaved) and sets QMF_DONE = s + 1.
// QMF_END in QMF_SEQ ends the frame.
#define QMF_RECORD_WORDS		1
#define QMF_FRAME_SLOTS			32
#define QMF_HALF_WORDS			288
// input of a channel: 64 bands {re, im} as mantissas
#define QMF_ROW_WORDS			128
// header of a half: exponents of the rows (band value = mantissa * 2^exponent) and the handshake
#define QMF_EXP0				256
#define QMF_EXP1				257
#define QMF_SEQ					258
#define QMF_DONE				259
#define QMF_END					0x7FFF
