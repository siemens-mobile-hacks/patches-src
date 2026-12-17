#pragma once

// Data memory of the resident core (asm/core.asm), X memory unless noted. The map headers are for C and for the DSP
// sources.
#define CORE_HEAD				0x2680		// job counters and the queue
#define CORE_TAIL				0x2681
#define CORE_READY				0x2682		// 1 = a codec is loaded
#define CORE_QUEUE				0x2690
#define CORE_QUEUE_RECORDS		4
#define CORE_RECORD_WORDS		16

// first word of a queue record that loads an overlay instead of running the codec
#define CORE_RECORD_OVERLAY		0xFFF0

// Shared RAM: word offsets for the ARM, addresses for the DSP. The firmware leaves 0x36F..0x5AF alone.
#define SHARED_BASE				0xD800
#define SHARED_DONE				0x36F		// finished jobs since the codec was loaded
#define SHARED_WINDOW			0x370		// data from and to the ARM
#define WINDOW_WORDS			576
#define CORE_DONE				(SHARED_BASE + SHARED_DONE)
#define WINDOW					(SHARED_BASE + SHARED_WINDOW)
