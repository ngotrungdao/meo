#ifndef VO4_COROUTINE_STATE_H
#define VO4_COROUTINE_STATE_H

#include <stdint.h>

int64_t vo_probe_task_id(void);
void vo_probe_suspend(void);
void vo_state_arm_throw(void);
int64_t vo_state_finalizer(void);
void vo_state_expired(int64_t expired);
void *vo_state_open(void);
int vo_state_release(void *handle);

#endif
