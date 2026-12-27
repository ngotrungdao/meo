#ifndef MEO_NATIVE_INCLUDE_ARGS_H
#define MEO_NATIVE_INCLUDE_ARGS_H
#include "../../common/native_units.h"
#include "wide_format.h"

static inline int native_include_args(wchar_t *command, size_t capacity, NativeUnits units,
                                      size_t start, size_t count) {
    size_t used = wcslen(command);
    for (size_t i = start; i < start + count; ++i) {
        int n = meo_wide_format(command + used, capacity - used, L" -I\"%ls\"", units.dirs[i]);
        if (n < 0) {
            fputs("native.include_dirs exceeds Clang command capacity\n", stderr);
            return 0;
        }
        used += (size_t)n;
    }
    return 1;
}
#endif
