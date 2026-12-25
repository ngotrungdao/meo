#include "buffer_bridge.h"

int64_t meo_pico_mutate_buffer(void *data, int64_t length) {
    static const unsigned char expected[] = {0, 1, 127, 128, 255, 42, 85, 170};
    unsigned char *bytes = data;

    if (!bytes || length != (int64_t)sizeof(expected)) return -1;
    for (unsigned i = 0; i < sizeof(expected); ++i)
        if (bytes[i] != expected[i]) return -1;
    for (unsigned i = 0; i < sizeof(expected); ++i)
        bytes[i] ^= 0xa5;
    return length;
}
