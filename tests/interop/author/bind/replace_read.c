/* Exchange two same-content files before the caller can verify the read.
   An unchanged digest alone cannot detect this replacement. */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include <stdlib.h>
#include "filesystem/native/filesystem.h"

static int64_t replace_read(void *path, int64_t n, void *out, int64_t cap, int64_t offset) {
    int64_t got = meoFsRead(path, n, out, cap, offset);
    if (got == 8 && !memcmp(out, "original", 8) && !rename("next", "switching")) {
        if (rename("source", "prior-source") || rename("switching", "source")) abort();
    }
    return got;
}
#define meoFsRead replace_read
#include "../../../memory/allocations/providers/allocation_probe.c"
