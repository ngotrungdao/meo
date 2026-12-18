#include "native_empty_arrays.h"
#include <stddef.h>

/* Zero elements are accessible. Check only nullness, identity and alignment. */
#define CHECK(name, type) \
    int name(type *a, const type *b, const type *absent) { \
        struct alignment { char c; type item; }; \
        return a && a == b && !absent && \
               (uintptr_t)(void *)a % offsetof(struct alignment, item) == 0; \
    }

CHECK(empty_bytes, uint8_t)
CHECK(empty_ints, int32_t)
CHECK(empty_bools, _Bool)
CHECK(empty_alias, int)
CHECK(empty_structs, struct EmptyItem)
