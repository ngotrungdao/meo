#ifndef MEO_SOURCE_IDENTIFIER_H
#define MEO_SOURCE_IDENTIFIER_H

#include <ctype.h>
#include <stdint.h>
#include <stddef.h>
#include "identifier_digits.h"

/* Both callers validate the complete UTF-8 input before scanning names. */
static inline unsigned scalar_width(unsigned char lead) {
    return lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
}

static inline int decimal_start(const unsigned char *s) {
    unsigned width = scalar_width(*s);
    uint32_t scalar = *s & (0x7f >> width);
    for (unsigned i = 1; i < width; ++i)
        scalar = (scalar << 6) | (s[i] & 63);
    size_t lo = 0, hi = sizeof decimal_starts / sizeof *decimal_starts;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (scalar < decimal_starts[mid]) hi = mid;
        else if (scalar - decimal_starts[mid] < 10) return 1;
        else lo = mid + 1;
    }
    return 0;
}

static inline const char *meo_identifier_end(const char *start) {
    const unsigned char *s = (const unsigned char *)start;
    if (*s >= 128 ? decimal_start(s) : !(*s == '_' || isalpha(*s))) return start;
    do ++s; while (*s == '_' || *s >= 128 || isalnum(*s));
    return (const char *)s;
}

static inline int meo_source_utf8(const unsigned char *s) {
    while (*s) {
        unsigned lead = *s++, count, minimum;
        uint32_t scalar;
        if (lead < 128)
            continue;
        if (lead >= 0xc2 && lead <= 0xdf) {
            count = 1; scalar = lead & 31; minimum = 128;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            count = 2; scalar = lead & 15; minimum = 2048;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            count = 3; scalar = lead & 7; minimum = 65536;
        } else {
            return 0;
        }
        while (count--) {
            if ((*s & 0xc0) != 0x80)
                return 0;
            scalar = (scalar << 6) | (*s++ & 63);
        }
        if (scalar < minimum || scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff))
            return 0;
    }
    return 1;
}

#endif
