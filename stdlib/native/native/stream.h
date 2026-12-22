#ifndef VO4_NATIVE_STREAM_H
#define VO4_NATIVE_STREAM_H

#include <stdint.h>
#include <string.h>

// vo4:auto
/* Only withhold an incomplete scalar that could still become valid.
   Leave malformed input intact for readUtf8 to diagnose at the original offset. */
static int64_t vo4StreamPrefix(const void *data, int64_t size, int64_t start, int64_t length) {
    if (start < 0 || length < 0 || start > size || length > size - start) return -1;
    if (!length) return 0;
    const uint8_t *bytes = (const uint8_t *)data + start;
    for (int64_t i = 0; i < length;) {
        unsigned lead = bytes[i];
        if (lead < 0x80) { ++i; continue; }
        if (lead < 0xc2 || lead > 0xf4) return length;
        int width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        int64_t left = length - i;
        for (int j = 1; j < width && j < left; ++j)
            if ((bytes[i + j] & 0xc0) != 0x80) return length;
        if (left < width) {
            if (left > 1) {
                unsigned second = bytes[i + 1];
                if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
                    (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90))
                    return length;
            }
            return i;
        }
        i += width;
    }
    return length;
}

// vo4:end
// vo4:auto
static void vo4StreamAppend(void *out, int64_t size, const void *in, int64_t start, int64_t length) {
    /* The wrapper checked the input slice and allocated a distinct exact-size buffer. */
    if (length > 0 && length <= size)
        memcpy((uint8_t *)out + (size - length), (const uint8_t *)in + start, (size_t)length);
}
// vo4:end

#endif
