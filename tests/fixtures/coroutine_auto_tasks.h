#ifndef VO4_COROUTINE_AUTO_TASKS_H
#define VO4_COROUTINE_AUTO_TASKS_H

#include <stdint.h>

int64_t vo_probe_task_id(void);
void vo_probe_suspend(void);
int64_t vo_probe_task_check(int64_t stage);
void vo_probe_task_event(int64_t event);
void vo_probe_task_result(int64_t status);
void vo_probe_save_catch(void);
int64_t vo_probe_task_secondary(void);
int64_t vo_probe_fatal_secondary(void);
void *vo_probe_native_open(void);
void vo_probe_native_close(void *handle);

#endif
