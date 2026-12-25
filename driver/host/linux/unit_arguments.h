#ifndef MEO_UNIT_ARGUMENTS_H
#define MEO_UNIT_ARGUMENTS_H
#include "../../common/source_build.h"
#include <stdint.h>
#include <stdlib.h>

/* Only allocate a pointer vector. The build owns all path strings. */
static inline char **unit_arguments(char **args) {
    if (!meo_link_units.count) return args;
    size_t n = 0;
    while (args[n]) ++n;
    if (meo_link_units.count > SIZE_MAX / sizeof(char *) - n - 4) return NULL;
    char **all = malloc((n + meo_link_units.count + 4) * sizeof(*all));
    if (!all) return NULL;
    for (size_t i = 0; i < n; ++i) all[i] = args[i];
    all[n++] = "-std=c99";
    all[n++] = "-x";
    all[n++] = "c";
    for (size_t i = 0; i < meo_link_units.count; ++i)
        all[n++] = (char *)meo_link_units.files[i];
    all[n] = NULL;
    return all;
}
#endif
