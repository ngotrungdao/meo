#ifndef VO4_WINDOWS_WIDE_FORMAT_H
#define VO4_WINDOWS_WIDE_FORMAT_H

#include <stdarg.h>
#include <stddef.h>
#include <wchar.h>

static inline int vo4_wide_format(wchar_t *buffer, size_t capacity, const wchar_t *format, ...) {
    if (!capacity)
        return -1;
    va_list arguments;
    va_start(arguments, format);
    int written = _vsnwprintf(buffer, capacity, format, arguments);
    va_end(arguments);
    if (written < 0 || (size_t)written >= capacity) {
        buffer[0] = 0;
        return -1;
    }
    return written;
}

#endif
