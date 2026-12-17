#include <stdlib.h>
#include "utils/helix_memory.h"

void *helix_malloc(int size) {
	return malloc(size);
}

void helix_free(void *ptr) {
	free(ptr);
}
