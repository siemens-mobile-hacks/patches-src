// Places of our code in the program memory, 0x0000..0x0FFF. tools/build_dsp.py defines DSP_ROM, the ID of the mask ROM.
//
// The boot container of the firmware loads a user ROM for the mask ROM of the phone; the rest of the memory is ours.
// The codecs are written for three regions. A is never replaced by overlays; B starts with the entry points of the
// codec.

#if DSP_ROM == 0x0602
	// the user ROM ends at 0x0DC4 in CX75v13 and at 0x0DEE in CX75v25; its init code 0x0020..0x00B5 and 0x00CD..0x0179
	// is dead after the boot
	#define IDLE_LOOP		0x00B6
	#define WORKER_STUB		0x00CD
	#define REGION_CORE		0x0DEE
	#define REGION_CORE_END	0x0E92
	#define REGION_A		REGION_CORE_END
	#define REGION_A_END	0x0FE0
	#define REGION_B		0x0020
	#define REGION_B_END	0x00B6
	#define REGION_C		(WORKER_STUB + 2)
	#define REGION_C_END	0x017A
#elif DSP_ROM == 0x0605
	// this mask ROM needs only 0x2D7 words of user ROM, its init code 0x00CB..0x0107 is dead after the boot
	#define IDLE_LOOP		0x00B4
	#define WORKER_STUB		0x00CB
	#define REGION_CORE		0x02D8
	#define REGION_CORE_END	0x0380
	#define REGION_B		REGION_CORE_END
	#define REGION_B_END	0x0420
	#define REGION_C		REGION_B_END
	#define REGION_C_END	0x04D0
	#define REGION_A		REGION_C_END
	#define REGION_A_END	0x0FE0
#else
	#error "unknown DSP mask ROM"
#endif

#define CODEC_ENTRY			REGION_B
#define CODEC_COMMAND		(REGION_B + 2)

// address word of the branch that the mask ROM calls for runtime command 49
#define COMMAND_49_TARGET	0x0FFD

#include "../core_map.h"
