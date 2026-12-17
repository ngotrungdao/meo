#ifndef VO4_PICO_BUFFER_BRIDGE_H
#define VO4_PICO_BUFFER_BRIDGE_H

#include <stdint.h>

int64_t vo4_pico_mutate_buffer(void *data, int64_t length);
int64_t vo4_pico_before_resize(void *data, int64_t length);
int64_t vo4_pico_buffer_iterations(void);
int64_t vo4_pico_buffer_checkpoint(void);

#endif
