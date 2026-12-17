#include <stddef.h>
#include "dsp.h"
#include "link.h"
#include "shared_ram.h"

#define JOB_WAIT_LOOPS		30000000

/* runtime commands of the mask ROM: {source, destination, words}, Shared RAM as word offset */
enum dsp_rom_command {
	DSP_ROM_WRITE_DATA = 32,
	DSP_ROM_WRITE_PROGRAM = 34,
	DSP_ROM_READ_PROGRAM = 35,
	DSP_ROM_USER = 49,
};

/* subcommands of asm/core.asm */
enum dsp_core_command {
	DSP_CORE_COPY = 1,
	DSP_CORE_FILL = 2,
	DSP_CORE_ENQUEUE = 3,
	DSP_CORE_PROGRAM = 4,
	DSP_CORE_ACTIVATE = 6,
};

/* parts of DSP_IMAGE_CORE: the program and then the hooks, one word each */
#define CORE_PROGRAMS		2
#define CORE_PARTS			(CORE_PROGRAMS + DSP_CORE_HOOKS)

static const struct dsp_rom dsp_roms[] = {
	{ dsp_images_0602, { 0x0000, 0x1867 } },
	{ dsp_images_0605, { 0x0000, 0x1865 } },
};

bool dsp_core_command(const uint16_t *words, uint32_t count) {
	return dsp_command(DSP_ROM_USER, words, count);
}

/* pairs of words go as 32-bit stores, the low half first; an odd last word goes alone */
void dsp_write_window(const uint16_t *src, uint32_t words) {
	volatile uint16_t *window = DSP_SHARED + SHARED_WINDOW;
	if (((uintptr_t) src & 3) == 0) {
		shared_copy_words((volatile uint32_t *) window, (const uint32_t *) src, words / 2);
		if (words & 1)
			window[words - 1] = src[words - 1];
	} else {
		for (uint32_t i = 0; i < words; i++)
			window[i] = src[i];
	}
}

bool dsp_copy(uint16_t dst, uint16_t words, uint16_t src) {
	const uint16_t command[] = { DSP_CORE_COPY, dst, words, src };
	return dsp_core_command(command, 4);
}

bool dsp_fill(uint16_t dst, uint16_t words, uint16_t value) {
	const uint16_t command[] = { DSP_CORE_FILL, dst, words, value };
	return dsp_core_command(command, 4);
}

bool dsp_write(uint16_t dst, const void *src, uint32_t words) {
	const uint16_t *data = src;
	for (uint32_t done = 0; done < words; done += WINDOW_WORDS) {
		uint32_t part = words - done < WINDOW_WORDS ? words - done : WINDOW_WORDS;
		dsp_write_window(data + done, part);
		if (!dsp_copy(dst + done, part, WINDOW))
			return false;
	}
	return true;
}

static bool dsp_write_table(const struct dsp_table *table) {
	if (!table->get)
		return dsp_write(table->address, table->data, table->words);
	volatile uint32_t *window = (volatile uint32_t *) (DSP_SHARED + SHARED_WINDOW);
	for (uint32_t done = 0; done < table->words; done += WINDOW_WORDS) {
		uint32_t part = table->words - done < WINDOW_WORDS ? table->words - done : WINDOW_WORDS;
		for (uint32_t i = 0; i < part; i += 2) {
			uint16_t low = table->get(table->data, done + i, table->words);
			uint16_t high = table->get(table->data, done + i + 1, table->words);
			window[i / 2] = low | ((uint32_t) high << 16);
		}
		if (!dsp_copy(table->address + done, part, WINDOW))
			return false;
	}
	return true;
}

/* only while no job runs */
bool dsp_program(const struct dsp_program *program) {
	dsp_write_window(program->code, program->words);
	const uint16_t command[] = { DSP_CORE_PROGRAM, program->address, program->words - 1, WINDOW };
	return dsp_core_command(command, 4);
}

static bool dsp_activate(bool active) {
	const uint16_t command[] = { DSP_CORE_ACTIVATE, active };
	return dsp_core_command(command, 2);
}

bool dsp_is_working(const struct dsp *dsp, const struct dsp_codec *codec) {
	return dsp->codec == codec && !dsp->has_failed;
}

bool dsp_is_done(uint16_t jobs) {
	return (int16_t) (DSP_SHARED[SHARED_DONE] - jobs) >= 0;
}

bool dsp_is_idle(const struct dsp *dsp) {
	return dsp_is_done(dsp->queued);
}

bool dsp_wait_done(uint16_t jobs) {
	for (uint32_t spin = 0; spin < JOB_WAIT_LOOPS; spin++) {
		if (dsp_is_done(jobs))
			return true;
	}
	return false;
}

bool dsp_enqueue(struct dsp *dsp, const uint16_t *record, uint32_t words) {
	if (!dsp_wait_done(dsp->queued - CORE_QUEUE_RECORDS + 1))
		return false;
	uint16_t command[2 + CORE_RECORD_WORDS] = { DSP_CORE_ENQUEUE, words };
	for (uint32_t i = 0; i < words; i++)
		command[2 + i] = record[i];
	dsp->queued++;
	return dsp_core_command(command, 2 + words);
}

static bool dsp_rom_write(enum dsp_rom_command command, uint16_t dst, const uint16_t *src, uint16_t words) {
	dsp_write_window(src, words);
	const uint16_t arguments[] = { SHARED_WINDOW, dst, words };
	return dsp_command(command, arguments, 3);
}

/* the hook is in place or the user ROM has the word that it replaces */
static bool dsp_can_hook(const struct dsp_program *hook, uint16_t replaced) {
	const uint16_t arguments[] = { hook->address, SHARED_WINDOW, 1 };
	if (!dsp_command(DSP_ROM_READ_PROGRAM, arguments, 3))
		return false;
	uint16_t word = DSP_SHARED[SHARED_WINDOW];
	return word == replaced || word == hook->code[0];
}

/* The hooks of the two mask ROMs are in different places: a match identifies the ROM. */
static const struct dsp_rom *dsp_find_rom(void) {
	for (uint32_t i = 0; i < sizeof(dsp_roms) / sizeof(dsp_roms[0]); i++) {
		const struct dsp_rom *rom = &dsp_roms[i];
		const struct dsp_program *hooks = &rom->images[DSP_IMAGE_CORE].parts[CORE_PROGRAMS];
		if (dsp_can_hook(&hooks[0], rom->replaced[0]) && dsp_can_hook(&hooks[1], rom->replaced[1]))
			return rom;
	}
	return NULL;
}

static void dsp_remove_core(const struct dsp_rom *rom) {
	const struct dsp_program *hooks = &rom->images[DSP_IMAGE_CORE].parts[CORE_PROGRAMS];
	for (uint32_t i = 0; i < DSP_CORE_HOOKS; i++)
		dsp_rom_write(DSP_ROM_WRITE_PROGRAM, hooks[i].address, &rom->replaced[i], 1);
}

/* The queue is inactive before the first hook runs. */
static bool dsp_install_core(const struct dsp_rom *rom) {
	static const uint16_t inactive[] = { 0, 0, 0 };
	_Static_assert(CORE_READY == CORE_HEAD + 2, "queue state");
	if (!dsp_rom_write(DSP_ROM_WRITE_DATA, CORE_HEAD, inactive, 3))
		return false;
	const struct dsp_image *core = &rom->images[DSP_IMAGE_CORE];
	for (uint32_t i = 0; i < CORE_PARTS; i++) {
		if (!dsp_rom_write(DSP_ROM_WRITE_PROGRAM, core->parts[i].address, core->parts[i].code, core->parts[i].words))
			return false;
	}
	return true;
}

bool dsp_open(struct dsp *dsp) {
	const struct dsp_rom *rom = dsp_find_rom();
	if (!rom)
		return false;
	if (!dsp_install_core(rom)) {
		dsp_remove_core(rom);
		return false;
	}
	dsp->rom = rom;
	return true;
}

void dsp_close(struct dsp *dsp) {
	if (!dsp->rom)
		return;
	dsp_unload_codec(dsp);
	dsp_remove_core(dsp->rom);
	dsp->rom = NULL;
}

bool dsp_load_codec(struct dsp *dsp, const struct dsp_codec *codec) {
	dsp_unload_codec(dsp);
	const struct dsp_image *image = &dsp->rom->images[codec->image];
	for (uint32_t i = 0; i < image->count; i++) {
		if (!dsp_program(&image->parts[i]))
			return false;
	}
	for (uint32_t i = 0; i < codec->table_count; i++) {
		if (!dsp_write_table(&codec->tables[i]))
			return false;
	}
	for (uint32_t i = 0; i < codec->fill_count; i++) {
		if (!dsp_fill(codec->fills[i].address, codec->fills[i].words, codec->fills[i].value))
			return false;
	}
	if (!dsp_activate(true))
		return false;
	dsp->queued = DSP_SHARED[SHARED_DONE];
	dsp->has_failed = false;
	dsp->codec = codec;
	return true;
}

/* The program memory is free for another codec afterwards: the last job has ended and the core calls nothing. */
void dsp_unload_codec(struct dsp *dsp) {
	if (!dsp->codec)
		return;
	dsp_wait_done(dsp->queued);
	dsp_activate(false);
	dsp->codec = NULL;
}
