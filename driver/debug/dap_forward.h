#ifndef VO4_DAP_FORWARD_H
#define VO4_DAP_FORWARD_H

#include "../common/debug_plan.h"
#include <stddef.h>

/* Rewrite only a client launch request. Returns 1 when rewritten output was
   produced, 0 for a message that passes through unchanged, and -1 on invalid
   JSON. The caller frees rewritten. */
int vo4_dap_forward_rewrite_launch(const Vo4DebugPlan *plan,
                                   const char *body, size_t body_length,
                                   char **rewritten, size_t *rewritten_length,
                                   char *error, size_t error_capacity);

#endif
