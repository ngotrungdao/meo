/* Check each private Swift declaration against the generated Clang header.
   Keep Swift types and untyped handles off the public surface. */
#include "bindings.h"
#include "SwiftMeter.h"
_Static_assert(sizeof(int) == 4 && sizeof(int64_t) == 8, "unsupported host");
struct Meter *meter_open(int mode) { return mg_open(mode); }
void meter_close(struct Meter *owner) { mg_close(owner); }
int meter_write(struct Meter *owner, void *output, int64_t capacity, int fault) {
    return mg_write(owner, output, capacity, fault);
}
int meter_take(struct Meter *owner, int reject) { return mg_take(owner, reject); }
#ifdef MG_TEST
int meter_count(int key) { return mg_count(key); }
#endif
