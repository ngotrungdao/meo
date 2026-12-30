#include <stdint.h>

void *native_open(void) { static int value; return &value; }
void native_release(void *value) { (void)value; }
uint32_t native_bad(int *a, int *b, const _Bool *c) {
    (void)a; (void)b; (void)c;
    return 0;
}
int64_t native_direct(const int32_t *a) { (void)a; return 0; }
