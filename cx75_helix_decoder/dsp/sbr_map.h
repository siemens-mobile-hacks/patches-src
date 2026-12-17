#pragma once

// Data memory of the SBR codec: X memory 0x0000..0x5FFF, Y memory 0xF400..0xFFFF.

// state of a channel from frame to frame
#define SBR_COLUMNS0			0x1201		// ring of the synthesis, its position is in the word before
#define SBR_COLUMNS1			0x1702
#define SBR_COLUMNS_WORDS		0x0A04		// both rings with their positions, from SBR_COLUMNS0 - 1 on
#define SBR_DELAY0				0x1C10		// last 8 rows of 64 bands
#define SBR_DELAY1				0x1E10
#define SBR_DELAY_WORDS			512
#define SBR_DELAY_EXP0			0x2010
#define SBR_DELAY_EXP1			0x2050
#define SBR_DELAY_EXP_WORDS		64
#define SBR_HISTORY_POS0		0x20D8		// pointers into the history of the analysis
#define SBR_HISTORY_POS1		0x20D9
#define SBR_HISTORY0			0x2900
#define SBR_HISTORY1			0x2D00
#define HISTORY_WORDS			288			// in use for a slot
#define HISTORY_TOP				224			// free words below them after a move
#define SBR_HISTORY_WORDS		(HISTORY_WORDS + HISTORY_TOP)

// Data of the channel in work. A band has 40 rows: 8 of the last frame, 32 new ones. The band table has a pointer per
// band.
#define BAND_ROWS				40
#define SBR_EXPONENTS			0x2090
#define SBR_BORDERS				0x20D0		// envelope borders, rows
#define SBR_IN_LOW				0x44F8		// 32-bit output of the analysis, 32 slots per band
#define SBR_IN_HIGH				0x4D00
#define SBR_GAINS				0x4D00		// shares the memory of the analysis output and of the PCM
#define SBR_PCM					0x4D00
#define SBR_INPUT				0x5300		// PCM of 16 slots for the analysis, later PCM of 8 slots
#define SBR_COVARIANCES			SBR_INPUT	// between them 32-bit results for the ARM: covariances, then energies
#define SBR_PATCHES				0x5E00		// patches, then sines
#define SBR_SINES				SBR_PATCHES
#define SBR_OUT_EXPONENTS		0x5EC0

// scratch
#define SBR_VARS				0x2100
#define SBR_JOB_VARS			0x21C0
#define SBR_ANALYSIS_V			0x2140
#define SBR_ANALYSIS_OUT		0x2160
#define SBR_SUM_DIFF			0xF880
#define SBR_BAND_COPY			0xFCC0
#define SBR_LPC					0xFCE8
#define SBR_ROW					0xFD40

// tables
#define SBR_DCT					0x0A00		// 64 x 32
#define SBR_NOISE				0x2400
#define NOISE_WORDS				512
#define SBR_SYNTHESIS_WINDOW	0xF600
#define SBR_ANALYSIS_WINDOW		0xF900
#define SBR_ANALYSIS_COS		0xFA40
#define SBR_ANALYSIS_PAIRS		0xFC40
#define SBR_BAND_TABLE			0xFD00

// programs of the overlays for the regions B and C, packed into the free memory: a longer program needs a new place
#define SBR_GAIN_B_IMAGE		0x2600
#define SBR_PACK_B_IMAGE		0x3D08
#define SBR_PACK_C_IMAGE		0x3D91
#define SBR_GAIN_C_IMAGE		0x4B00
#define SBR_ANALYSIS_B_IMAGE	0x4B97
#define SBR_PATCH_C_IMAGE		0xFD80
#define SBR_PATCH_B_IMAGE		0xFF00
#define SBR_ANALYSIS_C_IMAGE	0xFF7E

// job records: first word, anything else is a synthesis job
#define SBR_JOB_ANALYSIS		0xFFFF
#define SBR_JOB_PACK			0xFFFE
#define SBR_JOB_PATCH			0xFFFD
#define SBR_JOB_GAIN			0xFFFC
#define SBR_JOB_SAVE_DELAY		0xFFFB
