#ifndef MEO_NATIVE_MACOS_SDK_H
#define MEO_NATIVE_MACOS_SDK_H
#include <stdlib.h>

/* Snapshot-owned. Each projection owns its TAPI bytes and an independent
   sorted export index. Name and export pointers borrow from strings. */
typedef struct {
    unsigned char *data;
    char *name, *strings, **exports;
    size_t size, count;
    unsigned current, compatibility;
} MacSdkStub;

static inline void mac_free_sdk_stub(MacSdkStub *stub) {
    free(stub->data);
    free(stub->exports);
    free(stub->strings);
    *stub = (MacSdkStub){0};
}
#endif
