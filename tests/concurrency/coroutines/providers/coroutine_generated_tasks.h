#ifndef MEO_COROUTINE_GENERATED_TASKS_H
#define MEO_COROUTINE_GENERATED_TASKS_H

#include <stdint.h>

int64_t meo_probe_task_id(void);
void meo_probe_suspend(void);
int64_t meo_probe_task_check(int64_t stage);
void meo_probe_task_event(int64_t event);
void meo_probe_task_result(int64_t status);
void meo_probe_save_catch(void);

#endif
