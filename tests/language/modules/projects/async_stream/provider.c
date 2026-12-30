#include "main.h"
#include <string.h>

int64_t large_stream(uint8_t *data, int64_t length, void *sink) {
    typedef int (*Append)(void *, const void *, size_t);
    Append append = *(Append *)sink;
    if (length != 1) return -7;
    int fail = data[0];
    data[0] = 77;
    uint8_t block[4096];
    for (int i = 0; i < 256; ++i) {
        memset(block, i, sizeof block);
        if (!append(sink, block, sizeof block)) return -8;
    }
    if (append(sink, block, 1)) return -9;
    return fail ? -6 : 0;
}
