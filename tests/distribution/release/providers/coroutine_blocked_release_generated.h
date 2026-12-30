#ifndef MEO_COROUTINE_BLOCKED_RELEASE_GENERATED_H
#define MEO_COROUTINE_BLOCKED_RELEASE_GENERATED_H

#include <stdint.h>

void *meo_block_open(int index);
int meo_block_release(void *handle);
void meo_block_before_failure(void);
void meo_block_before_allocation(void);
int64_t meo_block_mode(void);

#endif
