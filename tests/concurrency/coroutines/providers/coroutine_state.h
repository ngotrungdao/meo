#ifndef MEO_COROUTINE_STATE_H
#define MEO_COROUTINE_STATE_H

#include <stdint.h>

int64_t meo_probe_task_id(void);
void meo_probe_suspend(void);
void meo_state_arm_throw(void);
int64_t meo_state_finalizer(void);
void meo_state_expired(int64_t expired);
void *meo_state_open(void);
int meo_state_release(void *handle);

#endif
