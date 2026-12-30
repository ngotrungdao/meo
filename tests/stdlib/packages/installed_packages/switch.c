/* Replace one entry after its initial identity lookup, with no timing race. */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "paths/native/meo_paths.h"

static int64_t checked_query(int64_t mode, const void *input, int64_t n, void *out, int64_t cap) {
    if (mode == 3 && !strcmp(input, "restricted")) {
#ifdef _WIN32
        return -ERROR_ACCESS_DENIED;
#else
        return -EACCES;
#endif
    }
    int64_t size = meoPathQuery(mode, input, n, out, cap);
    if (size >= 0 && mode == 3 && !strcmp(input, "tree/item") &&
        !rename("next", "staged")) {
        if (rename("tree/item", "prior") || rename("staged", "tree/item")) abort();
    }
    return size;
}
#define meoPathQuery checked_query
#include "../../../memory/allocations/providers/allocation_probe.c"
