#include <stdlib.h>
#ifdef WB_CHECKS
void *wb_allocate(size_t,size_t);
void wb_release(void *);
#define calloc wb_allocate
#define free wb_release
#endif
#include "bridge.c"
