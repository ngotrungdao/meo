#ifndef MEO_ARCHIVE_VIEW_H
#define MEO_ARCHIVE_VIEW_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Views borrow bytes from one invocation's capture. No pointers survive
   release of that capture. Check positions before pointer arithmetic. */
static inline int ar_decimal(const unsigned char *field, size_t width, size_t *value) {
    size_t n = 0;
    int digits = 0, trailing = 0;
    for (size_t i = 0; i < width; ++i) {
        unsigned char c = field[i];
        if (c == ' ') {
            trailing = digits;
        } else if (c >= '0' && c <= '9' && !trailing) {
            if (n > (SIZE_MAX - (c - '0')) / 10)
                return 0;
            n = n * 10 + c - '0';
            digits = 1;
        } else {
            return 0;
        }
    }
    *value = n;
    return digits;
}

static inline int ar_extent(uint64_t limit, uint64_t pos, uint64_t size, uint64_t *next) {
    if (pos > limit || limit - pos < 60 || size > limit - pos - 60)
        return 0;
    uint64_t end = pos + 60 + size;
    if ((size & 1) && end == limit)
        return 0;
    *next = end + (size & 1);
    return 1;
}

static inline int ar_header_view(const unsigned char *data, size_t len, size_t pos,
                                 int external, size_t *size, size_t *next) {
    uint64_t end;
    if (pos > len || len - pos < 60 || data[pos + 58] != 96 || data[pos + 59] != '\n' ||
        !ar_decimal(data + pos + 48, 10, size) ||
        !ar_extent(len, pos, external ? 0 : *size, &end))
        return 0;
    *next = (size_t)end;
    return 1;
}

static inline void ar_name(const unsigned char *field, char out[17]) {
    size_t n = 16;
    while (n && field[n - 1] == ' ')
        --n;
    memcpy(out, field, n);
    out[n] = 0;
}
/* Validate UTF-8 without normalizing the spelling used for the open. */
static inline int ar_path(const unsigned char *path, size_t length) {
    size_t start = 0;
    for (size_t i = 0; i <= length; ++i) {
        if (i == length || path[i] == '/') {
            size_t n = i - start;
            if (!n || (n == 1 && path[start] == '.') || (n == 2 && !memcmp(path + start, "..", 2)))
                return 0;
            start = i + 1;
            continue;
        }
        unsigned c = path[i];
        if (c < 32 || c == 127 || c == ':' || c == '\\')
            return 0;
        if (c < 128)
            continue;
        if (c < 0xc2 || c > 0xf4)
            return 0;
        unsigned extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (length - i <= extra ||
            (c == 0xe0 && path[i + 1] < 0xa0) || (c == 0xed && path[i + 1] >= 0xa0) ||
            (c == 0xf0 && path[i + 1] < 0x90) || (c == 0xf4 && path[i + 1] >= 0x90))
            return 0;
        for (unsigned j = 0; j < extra; ++j)
            if ((path[++i] & 0xc0) != 0x80)
                return 0;
    }
    return 1;
}

#endif
