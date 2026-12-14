#include <stdint.h>
#include <stddef.h>

void *native_message(void);
void native_release(void *pointer);
size_t native_capacity(void *pointer);
int64_t native_active(void);
