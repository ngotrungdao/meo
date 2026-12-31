#ifndef MEO_NUKLEAR_STORAGE_H
#define MEO_NUKLEAR_STORAGE_H
#include "ui.h"
#include <stddef.h>

/* Native hosts keep this exclusive 16-byte-aligned span until mn_release.
   mn_release owns only the descriptor returned by mn_fixed. */
size_t mn_fixed_size(void);
uint8_t *mn_fixed(void *span, size_t size);
#endif
