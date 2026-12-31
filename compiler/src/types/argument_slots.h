#ifndef MEO_ARGUMENT_SLOTS_H
#define MEO_ARGUMENT_SLOTS_H

#include <stddef.h>
#include <string.h>

/* AST-free policy for complete calls and partial cursor queries. The caller
   owns storage and diagnostics. Pending selects a suggestion, not a valid call. */
typedef struct { const char *name; int named; } MeoArgumentParameter;
typedef struct {
    const MeoArgumentParameter *parameters;
    unsigned count, positional;
    unsigned char *seen;
    int named;
} MeoArgumentSlots;
typedef enum {
    MEO_ARGUMENT_VALID, MEO_ARGUMENT_PENDING, MEO_ARGUMENT_UNKNOWN_NAME,
    MEO_ARGUMENT_EXPECT_NAME, MEO_ARGUMENT_EXCESS, MEO_ARGUMENT_DUPLICATE
} MeoArgumentStatus;

/* Known explicit type-argument cardinality. Inference and type-constructor
   arguments are distinct contexts selected by the caller before this query. */
static inline int meo_type_arity_matches(unsigned provided, unsigned required) {
    return provided == required;
}

static inline MeoArgumentStatus meo_argument_slot(MeoArgumentSlots *state,
        const char *name, size_t length, int partial, unsigned *slot) {
    unsigned index = state->positional;
    if (name) {
        for (index = 0; index < state->count; ++index) {
            const MeoArgumentParameter *p = &state->parameters[index];
            if (p->named && strlen(p->name) == length && !memcmp(p->name, name, length)) break;
        }
        if (index == state->count) return MEO_ARGUMENT_UNKNOWN_NAME;
        state->named = 1;
    } else if (state->named || (index < state->count && state->parameters[index].named)) {
        if (!partial) return MEO_ARGUMENT_EXPECT_NAME;
        for (index = 0; index < state->count; ++index)
            if (state->parameters[index].named && !state->seen[index]) break;
        if (index == state->count) return MEO_ARGUMENT_EXCESS;
        *slot = index;
        return MEO_ARGUMENT_PENDING;
    } else {
        if (index == state->count) return MEO_ARGUMENT_EXCESS;
        ++state->positional;
    }
    if (state->seen[index]) return MEO_ARGUMENT_DUPLICATE;
    state->seen[index] = 1;
    *slot = index;
    return MEO_ARGUMENT_VALID;
}

#endif
