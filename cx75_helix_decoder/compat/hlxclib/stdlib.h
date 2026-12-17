/* Standard library of the Helix AAC decoder (built without USE_DEFAULT_STDLIB): dietlibc, no console output. */
#pragma once
#include <stdlib.h>

#define printf(...)		((void) 0)
