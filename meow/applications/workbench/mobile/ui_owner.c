#include <stdlib.h>
#ifdef WB_CHECKS
void *wb_allocate(size_t,size_t);
void wb_release(void *);
#define MN_ALLOC(n) wb_allocate(1,n)
#define MN_FREE(p) wb_release(p)
#endif
#include "ui.c"
