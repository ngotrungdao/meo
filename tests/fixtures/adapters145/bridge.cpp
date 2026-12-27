#include "bridge.h"

namespace {
int live;
struct Lease {
    Lease() { ++live; }
    ~Lease() { --live; }
};

int library_call(int mode) {
    Lease scoped;
    if (mode == 1) throw 7;
    if (mode != 0) throw "unexpected error";
    return 42;
}
}

BRIDGE_API int bridge_live(void) { return live; }

BRIDGE_API int bridge_call(int mode) {
    try {
        return library_call(mode);
    } catch (int code) {
        return -code;
    } catch (...) {
        return -99;
    }
}
