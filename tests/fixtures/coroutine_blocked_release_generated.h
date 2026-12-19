#ifndef VO4_COROUTINE_BLOCKED_RELEASE_GENERATED_H
#define VO4_COROUTINE_BLOCKED_RELEASE_GENERATED_H

#include <stdint.h>

void *vo_block_open(int index);
int vo_block_release(void *handle);
void vo_block_before_failure(void);
void vo_block_before_allocation(void);
int64_t vo_block_mode(void);

#endif
