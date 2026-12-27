#include "bindings.h"
#include <stdlib.h>
#include <string.h>
struct Meter { int empty; };
#ifdef MG_TEST
static int counts[4];
int meter_count(int k) { return k >= 0 && k < 4 ? counts[k] : -1; }
#define ADD(k) counts[k]++
#else
#define ADD(k) ((void)0)
#endif
struct Meter *meter_open(int mode) {
    if (mode != 0 && mode != 2 && mode != 3) return NULL;
    struct Meter *p = malloc(sizeof *p);
    if (!p) return NULL;
    ADD(0);
    if (mode == 2) { free(p); ADD(1); return NULL; }
    p->empty = mode == 3;
    ADD(2);
    return p;
}
void meter_close(struct Meter *p) {
    if (p) { free(p); ADD(1); ADD(3); }
}
int meter_write(struct Meter *p, void *dst, int64_t n, int fail) {
    const unsigned char data[] = {65,0,195,169,240,159,152,128};
    if (!p || n < 0) return -1;
    if (p->empty) return 0;
    if (n < 8) return -2;
    if (!dst) return -1;
    if (fail) return -3;
    memcpy(dst, data, sizeof data);
    return 8;
}
int meter_take(struct Meter *p, int reject) {
    if (!p || reject) return -4;
    meter_close(p);
    return 0;
}
