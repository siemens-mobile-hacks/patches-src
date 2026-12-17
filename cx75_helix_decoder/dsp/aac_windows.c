#include "aac_windows.h"
#include "aac_map.h"

#define LONG			1024
#define SHORT			128
#define MAX_POINTS		12

/* a short slope in a long window starts here, and the first short window of eight */
#define SLOPE_START		((LONG - SHORT) / 2)
#define SLOPE_END		(SLOPE_START + SHORT)

struct point_list {
	uint32_t count;
	int points[MAX_POINTS];
};

static void point_list_insert(struct point_list *list, int point) {
	uint32_t pos = list->count;
	for (uint32_t i = 0; i < list->count; i++) {
		if (list->points[i] == point)
			return;
	}
	while (pos > 0 && list->points[pos - 1] > point) {
		list->points[pos] = list->points[pos - 1];
		pos--;
	}
	list->points[pos] = point;
	list->count++;
}

/* quarters of the IMDCT output, where its order or sign changes */
static void point_list_init(struct point_list *list, int size) {
	list->count = 0;
	for (int i = 0; i <= 4; i++)
		point_list_insert(list, i * size / 2);
}

/* the IMDCT output of 2 * size samples from the DCT-IV values */
static void set_input(struct aac_segment *segment, int size, int sample) {
	int index;
	if (sample < size / 2) {
		index = sample + size / 2;
		segment->is_forward = 1;
		segment->is_negative = 0;
	} else if (sample < 3 * size / 2) {
		index = 3 * size / 2 - 1 - sample;
		segment->is_forward = 0;
		segment->is_negative = 1;
	} else {
		index = sample - 3 * size / 2;
		segment->is_forward = 1;
		segment->is_negative = 1;
	}
	segment->input = 2 * index;
}

static void set_window(struct aac_segment *segment, uint16_t address, int step) {
	segment->window = address;
	segment->window_step = (uint16_t) step;
}

/* rising half with the shape of the last frame */
static void set_rising_window(struct aac_segment *segment, enum aac_window_sequence sequence, int is_kbd, int sample) {
	if (sequence != AAC_LONG_STOP) {
		set_window(segment, (is_kbd ? AAC_KBD_LONG : AAC_SINE_LONG) + sample, 1);
	} else if (sample < SLOPE_START) {
		set_window(segment, AAC_ZERO, 0);
	} else if (sample < SLOPE_END) {
		set_window(segment, (is_kbd ? AAC_KBD_SHORT : AAC_SINE_SHORT) + sample - SLOPE_START, 1);
	} else {
		set_window(segment, AAC_ONE, 0);
	}
}

static void set_falling_window(struct aac_segment *segment, enum aac_window_sequence sequence, int is_kbd, int sample) {
	if (sequence != AAC_LONG_START) {
		set_window(segment, (is_kbd ? AAC_KBD_LONG : AAC_SINE_LONG) + LONG - 1 - sample, -1);
	} else if (sample < SLOPE_START) {
		set_window(segment, AAC_ONE, 0);
	} else if (sample < SLOPE_END) {
		set_window(segment, (is_kbd ? AAC_KBD_SHORT : AAC_SINE_SHORT) + SLOPE_END - 1 - sample, -1);
	} else {
		set_window(segment, AAC_ZERO, 0);
	}
}

static uint32_t build_long_segments(
	enum aac_window_sequence sequence,
	int is_kbd,
	int is_previous_kbd,
	uint16_t slot,
	uint16_t overlap,
	struct aac_segment *segments,
	uint16_t counts[AAC_COUNTS]
) {
	struct point_list list;
	point_list_init(&list, LONG);
	if (sequence == AAC_LONG_START) {
		point_list_insert(&list, LONG + SLOPE_START);
		point_list_insert(&list, LONG + SLOPE_END);
	} else if (sequence == AAC_LONG_STOP) {
		point_list_insert(&list, SLOPE_START);
		point_list_insert(&list, SLOPE_END);
	}

	for (uint32_t i = 0; i + 1 < list.count; i++) {
		int sample = list.points[i];
		struct aac_segment *segment = &segments[i];
		segment->samples = list.points[i + 1] - sample;
		set_input(segment, LONG, sample);
		if (sample < LONG) {
			set_rising_window(segment, sequence, is_previous_kbd, sample);
			segment->output = slot + sample;
			segment->added = overlap + sample;
			counts[0]++;
		} else {
			set_falling_window(segment, sequence, is_kbd, sample - LONG);
			segment->output = overlap + sample - LONG;
			segment->added = 0;
			counts[1]++;
		}
	}
	return list.count - 1;
}

/* the eight windows overlap by half; the first ones end in the output, the others in the overlap */
static uint32_t build_short_segments(
	int is_kbd,
	int is_previous_kbd,
	uint16_t slot,
	uint16_t overlap,
	struct aac_segment *segments,
	uint16_t counts[AAC_COUNTS]
) {
	uint16_t current = is_kbd ? AAC_KBD_SHORT : AAC_SINE_SHORT;
	uint16_t previous = is_previous_kbd ? AAC_KBD_SHORT : AAC_SINE_SHORT;
	uint32_t total = 0;
	for (int window = 0; window < 8; window++) {
		int start = SLOPE_START + window * SHORT;
		int split = LONG - start;
		struct point_list list;
		point_list_init(&list, SHORT);
		if (split > 0 && split < 2 * SHORT)
			point_list_insert(&list, split);

		for (uint32_t i = 0; i + 1 < list.count; i++) {
			int sample = list.points[i];
			int position = start + sample;
			struct aac_segment *segment = &segments[total++];
			segment->samples = list.points[i + 1] - sample;
			set_input(segment, SHORT, sample);
			if (sample < SHORT) {
				set_window(segment, (window == 0 ? previous : current) + sample, 1);
			} else {
				set_window(segment, current + 2 * SHORT - 1 - sample, -1);
			}
			segment->output = position < LONG ? slot + position : overlap + position - LONG;
			segment->added = 0;
			counts[window]++;
		}
	}
	return total;
}

uint32_t aac_build_segments(
	enum aac_window_sequence sequence,
	int is_kbd,
	int is_previous_kbd,
	uint16_t slot,
	uint16_t overlap,
	struct aac_segment *segments,
	uint16_t counts[AAC_COUNTS]
) {
	for (uint32_t i = 0; i < AAC_COUNTS; i++)
		counts[i] = 0;
	if (sequence == AAC_EIGHT_SHORT)
		return build_short_segments(is_kbd, is_previous_kbd, slot, overlap, segments, counts);
	return build_long_segments(sequence, is_kbd, is_previous_kbd, slot, overlap, segments, counts);
}
