#include "bindings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
_Static_assert(sizeof(int) == 4 && sizeof(int64_t) == 8 && sizeof(void *) == 8, "host ABI");
int main(void) {
    assert(!meter_open(1) && !meter_open(2));
    meter_close(NULL);
    struct Meter *p = meter_open(0), *empty = meter_open(3);
    assert(p && empty && meter_write(empty, NULL, 0, 0) == 0);
    meter_close(empty);
    unsigned char b[10], saved[10];
    memset(b, 42, sizeof b);
    memcpy(saved,b,sizeof b);
    assert(meter_write(NULL,b,8,0) == -1 && meter_write(p,NULL,8,0) == -1);
    assert(meter_write(p,b,-1,0) == -1 && meter_write(p,b,7,0) == -2);
    assert(meter_write(p,b,8,1) == -3 && !memcmp(saved,b,sizeof b));
    assert(meter_take(p,1) == -4 && meter_write(p,b+1,8,0) == 8);
    assert(meter_take(p,0) == 0);
    const unsigned char result[] = {42,65,0,195,169,240,159,152,128,42};
    assert(!memcmp(b,result,sizeof b));
#ifdef MG_TEST
    assert(meter_count(0)==3 && meter_count(1)==3 && meter_count(2)==2 && meter_count(3)==2);
#endif
    puts("8");
}
