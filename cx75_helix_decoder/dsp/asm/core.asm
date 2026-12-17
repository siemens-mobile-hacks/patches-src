// Resident part of the patch on the DSP: runtime command 49 and the worker of the idle loop. The ARM loads it when a
// stream starts (dsp/link.c) and takes the hooks out at its end.
//
// Command 49 {subcommand, arguments} comes from the ARM through the firmware pipe and runs in the interrupt handler, so
// it only moves words. Jobs go to a queue; the worker runs them from the idle loop of the firmware with interrupts
// enabled.
//
//	1 copy      {destination, count, source}                data memory, the window in the Shared RAM included
//	2 fill      {destination, count, value}
//	3 enqueue   {count, job record}                         up to 16 words
//	4 program   {destination, count - 1, source}            data memory to program memory
//	6 activate  {0 | 1}                                     empties the queue, the job counters go on
//	7 codec     {arguments of the codec}                    runs CODEC_COMMAND at once
//
// The codec is the program in the regions A, B and C. It starts with two branches: CODEC_ENTRY runs the job record at
// r0, CODEC_COMMAND serves subcommand 7. The ARM replaces it at any time while the queue is empty and inactive.
//
// An overlay record {CORE_RECORD_OVERLAY, parts, {destination, count - 1, source} x parts} in the queue loads other
// program words between two jobs.

#include "layout.inc"

// mov d->p [r0++] [r4++]: teak-assembler has no spelling for this form
#define COPY_TO_PROGRAM	data 0x5FA8

segment p REGION_CORE REGION_CORE_END

// r0 = arguments. The firmware may run with modulo addressing on: st2 bits 0..5 off for our loops. b1 stays untouched,
// the mask ROM returns it to the ARM.
command:
	push    st2
	rst     63, st2
	push    cfgi
	push    sv
	mov     [r0++], a0
	cmp     #1, a0
	br      copy, eq
	cmp     #2, a0
	br      fill, eq
	cmp     #3, a0
	br      enqueue, eq
	cmp     #4, a0
	br      program, eq
	cmp     #6, a0
	br      activate, eq
	cmp     #7, a0
	call    CODEC_COMMAND, eq

command_end:
	pop     sv
	pop     cfgi
	pop     st2
	ret

copy:
	mov     [r0++], r2
	mov     [r0++], a0
	dec     a0
	mov     a0l, r3
	mov     [r0++], r1
	bkrep   r3, .copy_end
	mov     [r1++], a0
	mov     a0l, [r2++]
.copy_end:
	br      command_end

fill:
	mov     [r0++], r2
	mov     [r0++], a0
	dec     a0
	mov     a0l, r3
	mov     [r0++], a0
	rep     r3
	mov     a0l, [r2++]
	br      command_end

// HEAD and TAIL count records and wrap at 65536; the ARM keeps at most CORE_QUEUE_RECORDS in the queue.
enqueue:
	mov     [CORE_TAIL], a1
	and     (CORE_QUEUE_RECORDS - 1), a1
	shfi    a1, a1, #4
	add     CORE_QUEUE, a1
	mov     a1l, r2
	mov     [r0++], a0
	dec     a0
	mov     a0l, r3
	bkrep   r3, .record_end
	mov     [r0++], a0
	mov     a0l, [r2++]
.record_end:
	mov     [CORE_TAIL], a0
	inc     a0
	mov     a0l, [CORE_TAIL]
	br      command_end

// Only while no job runs: r4 is not saved.
program:
	mov     [r0++], r4
	mov     [r0++], r3
	mov     [r0++], a0
	mov     a0l, r0
	rep     r3
	COPY_TO_PROGRAM
	br      command_end

// The worker may be between its reads of HEAD and TAIL: TAIL stays, so that an empty queue stays empty for it.
activate:
	mov     [r0++], a0
	mov     a0l, [CORE_READY]
	mov     [CORE_TAIL], a0
	mov     a0l, [CORE_HEAD]
	mov     a0l, [CORE_DONE]
	br      command_end

// Idle loop hook: runs every queued job. CORE_DONE counts the finished jobs for the ARM.
worker:
	mov     [CORE_READY], a0
	cmp     #0, a0
	br      worker_end, eq
	mov     [CORE_HEAD], a0
	cmp     [CORE_TAIL], a0
	br      worker_end, eq
	push    st2
	rst     63, st2
	push    cfgi
	push    cfgj
	push    sv
	push    r7

next_job:
	mov     [CORE_HEAD], a1
	and     (CORE_QUEUE_RECORDS - 1), a1
	shfi    a1, a1, #4
	add     CORE_QUEUE, a1
	mov     a1l, r0
	mov     [r0], a0
	cmp     CORE_RECORD_OVERLAY, a0
	br      overlay, eq
	call    CODEC_ENTRY

job_done:
	mov     [CORE_HEAD], a0
	inc     a0
	mov     a0l, [CORE_HEAD]
	mov     a0l, [CORE_DONE]
	cmp     [CORE_TAIL], a0
	br      next_job, neq
	pop     r7
	pop     sv
	pop     cfgj
	pop     cfgi
	pop     st2

worker_end:
	ret

overlay:
	modr    [r0++]
	mov     [r0++], a1
	mov     r0, a0
	mov     a0l, r1

overlay_part:
	mov     [r1++], r4
	mov     [r1++], r3
	mov     [r1++], r0
	rep     r3
	COPY_TO_PROGRAM
	dec     a1
	br      overlay_part, neq
	br      job_done

// The hook in the idle loop must be one word: the DSP may wait in the middle of the place. A relative call reaches this
// branch.
segment p WORKER_STUB
worker_stub:
	br      worker

// ---- hooks ----

// One word each, the ARM writes them last. The first one was a nop, the second one the address of "unknown command".
segment p IDLE_LOOP
	callr   worker_stub

segment p COMMAND_49_TARGET
	data    command
