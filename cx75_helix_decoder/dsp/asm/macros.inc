// Shorthands of the DSP programs. VAR(name) is a variable of the program that includes this file.
// The mov instructions keep the flags: a br behind INC_VAR, DEC_VAR or ADD_VAR tests the new value.

// next word of the job record (r0) into a variable
#define ARG(var)						mov [r0++], a0; mov a0l, VAR(var)
#define SET_VAR(var, value)				mov value, a0; mov a0l, VAR(var)
#define COPY_VAR(dst, src)				mov VAR(src), a0; mov a0l, VAR(dst)
#define INC_VAR(var)					mov VAR(var), a0; inc a0; mov a0l, VAR(var)
#define DEC_VAR(var)					mov VAR(var), a0; dec a0; mov a0l, VAR(var)
#define ADD_VAR(var, value)				mov VAR(var), a0; add value, a0; mov a0l, VAR(var)
// address register = pointer variable, or pointer variable + index variable
#define LOAD_PTR(reg, var)				mov VAR(var), a0; mov a0l, reg
#define LOAD_INDEX(reg, base, index)	mov VAR(base), a0; add VAR(index), a0; mov a0l, reg
// Q16 accumulator to a saturated 16-bit value in its high word
#define ROUND(acc)						rnd acc; lim acc, acc
