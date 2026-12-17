#include <stddef.h>
#include <stdint.h>

/* memcpy and memset of the firmware return the end of the area instead of dst; the compiler uses the result as dst. */
void *firmware_memcpy(void *dst, const void *src, size_t n);
void *firmware_memset(void *dst, int value, size_t n);

void *memcpy(void *dst, const void *src, size_t n) {
	firmware_memcpy(dst, src, n);
	return dst;
}

void *memset(void *dst, int value, size_t n) {
	firmware_memset(dst, value, n);
	return dst;
}

/*
 * The firmware memmove (0xA0EF2430) corrupts the Helix AAC TNS history on the phone: with it some TNS frames
 * decode into full-scale noise, with this copy they match the reference decoder bit for bit.
 */
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void *memmove(void *dst, const void *src, size_t n) {
	uint8_t *d = dst;
	const uint8_t *s = src;
	if (d < s) {
		/* four bytes a pass, all read before written: safe for any overlap with d below s */
		for (; n >= 4; n -= 4, d += 4, s += 4) {
			uint8_t b0 = s[0], b1 = s[1], b2 = s[2], b3 = s[3];
			d[0] = b0;
			d[1] = b1;
			d[2] = b2;
			d[3] = b3;
		}
		while (n--)
			*d++ = *s++;
	} else {
		d += n;
		s += n;
		while (n--)
			*--d = *--s;
	}
	return dst;
}
