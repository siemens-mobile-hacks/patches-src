#pragma once

#include <stdint.h>

/* Word copies to the DSP Shared RAM, shared_ram.S. It takes a 32-bit store as two 16-bit words, the low half first. */

typedef uint32_t __attribute__((may_alias)) shared_word_t;

void shared_copy_words(volatile shared_word_t *dst, const shared_word_t *src, uint32_t words);
void shared_clear_words(volatile shared_word_t *dst, uint32_t words);
/* L/R frames to the PCM player buffer of the DSP: dst is 2 bytes behind a word, src is aligned, frames > 0 */
void shared_copy_player_frames(volatile int16_t *dst, const int16_t *src, uint32_t frames);
