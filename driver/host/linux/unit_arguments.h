#ifndef MEO_UNIT_ARGUMENTS_H
#define MEO_UNIT_ARGUMENTS_H
#include "../../common/native_units.h"
#include "unit_ir_posix.h"
#include <stdint.h>
#include <stdlib.h>

/* Only allocate a pointer vector. The build owns all path strings. */
static inline char **unit_arguments(char **args) {
    if (!meo_link_units.count) return args;
    size_t n = 0;
    while (args[n]) ++n;
    if (meo_link_units.count > (SIZE_MAX / sizeof(char *) - n - 4) / 3 ||
        !meo_posix_unit_ir(meo_link_units, args, n)) return NULL;
    char **all = malloc((n + 3 * meo_link_units.count + 4) * sizeof(*all));
    if (!all) return NULL;
    for (size_t i = 0; i < n; ++i) all[i] = args[i];
    all[n++] = "-std=c99";
    for (size_t i = 0; i < meo_link_units.count; ++i) {
        MeoUnitCheck *check = meo_unit_check(meo_link_units, i);
        all[n++] = "-x";
        all[n++] = check ? "ir" : "c";
        all[n++] = check ? check->ir : (char *)meo_link_units.files[i];
    }
    all[n] = NULL;
    return all;
}
#endif
