// DSP program of the bench in place of the CX75 user ROM 0602: the mask ROM takes the commands from the ARM in its pipe
// interrupt, as in the firmware, and the idle loop calls the place that the patch hooks.

#define SHARED(offset)		(0xD800 + (offset))
#define READY				0xB001

entry start

// command pipe interrupts of the mask ROM 0602
segment p 0x0006
	br      0x14B0

segment p 0x000E
	br      0x14B0

segment p 0x0016
	br      0x13C3

// idle loop of the user ROM: the patch puts its hook on the nop
segment p 0x00B6
	nop
	ret

// user command 35 of the firmware: read program memory
segment p 0x0FE0
	br      read_program

// user command 49 with the "unknown command" address of the mask ROM
segment p 0x0FFC
	data    0x4180
	data    0x1867

segment p 0x0200
start:
	set     0x$0040 st2
	set     0x$000E st0
	mov     7, a0l
	mov     a0l, [TEAK_INT_EINTA0]
	mov     1, a0l
	mov     a0l, [TEAK_MCS_CFR]
	mov     READY, a0l
	mov     a0l, [SHARED(0)]
	eint

idle:
	call    0x00B6
	br      idle

// {P address, Shared RAM offset, words}
read_program:
	mov     [r0++], r2
	mov     [r0++], r1
	addv    SHARED(0), r1
	mov     [r0++], a0l
	dec     a0
	rep     a0l
	data    0x06AA					// mov p->d [r2++] [r1++]
	ret
