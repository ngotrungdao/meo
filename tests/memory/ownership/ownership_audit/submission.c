#include "../../../interop/resources/permanent_fields/account.c"
#include "submission.h"
#include <stdatomic.h>
#include <stdlib.h>

static atomic_int pair_calls;

int64_t pair_starts(void) { return pair_calls; }

int64_t pair_with_error(uint8_t *data, int64_t n, const uint8_t *left,
                        const uint8_t *right, uint8_t *error, int64_t size) {
    ++pair_calls;
    if (size != 6) abort();
    for (int i = 0; i < size; ++i) if (error[i]) abort();
    error[0] = 1; /* Successful work must leave the caller's error bytes alone. */
    return field_pair(data, n, left, right);
}
