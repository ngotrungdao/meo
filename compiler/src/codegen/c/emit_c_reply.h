#ifndef MEO_EMIT_C_REPLY_H
#define MEO_EMIT_C_REPLY_H

#include "core/compiler_internal.h"

/* Called after native record layouts and map entry descriptors exist. */
void emit_c_ordered_replies(FILE *out, StructType *layouts, Function *functions);

#endif
