#include <stdint.h>

void *native_get(int64_t mode);
void native_release(void *pointer);
void native_mutate(void *pointer);
int64_t native_active(void);
