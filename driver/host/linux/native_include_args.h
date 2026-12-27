#ifndef MEO_POSIX_INCLUDE_ARGS_H
#define MEO_POSIX_INCLUDE_ARGS_H
#include "../../common/native_units.h"
#include <stdint.h>
#include <stdlib.h>

/* Borrow the paths until the synchronous Clang invocation returns. */
static inline char **native_include_args(char **args, NativeUnits units, size_t start, size_t count) {
    if (!count) return args;
    size_t n = 0;
    while (args[n]) ++n;
    if (count > (SIZE_MAX / sizeof(char *) - n - 1) / 2) return NULL;
    char **expanded = malloc((n + 2 * count + 1) * sizeof *expanded);
    if (!expanded) return NULL;
    for (size_t i = 0; i < n; ++i) expanded[i] = args[i];
    for (size_t i = start; i < start + count; ++i) {
        expanded[n++] = "-I";
        expanded[n++] = (char *)units.dirs[i];
    }
    expanded[n] = NULL;
    return expanded;
}
#endif
