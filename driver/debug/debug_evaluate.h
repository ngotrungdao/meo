#ifndef MEO_DEBUG_EVALUATE_H
#define MEO_DEBUG_EVALUATE_H

#include "meo_debug_map.h"
#include <stddef.h>

typedef struct {
    const MeoDebugLocal *local;
    const MeoDebugField *field;
    char *expression;
    unsigned index_plus_one;
    int checking_parent;
} MeoDebugEvaluation;

typedef struct {
    const char *name;
    unsigned kind;
    unsigned width;
} MeoDebugElement;

const MeoDebugElement *meo_debug_list_element(const char *type);

enum { MEO_DEBUG_CHECK_LIST = 4, MEO_DEBUG_CHECK_RECEIVE = 5 };

/* Resolve one read-only Meo local path to a generated-C access expression.
   Returns 1 when resolved, 0 when unsupported/rejected, -1 on allocation
   failure. The caller owns result->expression until disposal. */
const MeoDebugField *meo_debug_delivery(const MeoDebugLocal *local, const char **status);
int meo_debug_delivery_received(const char *value);
int meo_debug_evaluate_prepare(const MeoDebugMap *map, uint32_t function_id, uint64_t offset,
                               const char *expression, unsigned checked, MeoDebugEvaluation *result,
                               char *error, size_t error_capacity);
void meo_debug_evaluate_dispose(MeoDebugEvaluation *result);

#endif
