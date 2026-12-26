#ifndef MEO_EMIT_C_DEBUG_H
#define MEO_EMIT_C_DEBUG_H

#include "emit_c_lowering.h"

void emit_c_debug_program_begin(EmitCContext *ctx, FILE *debug_stream,
                                const char *generated_source_path);
void emit_c_debug_set_generated_path(EmitCContext *ctx, const char *generated_source_path);
void emit_c_debug_program_finish(EmitCContext *ctx, FILE *debug_stream);
void emit_c_debug_function_begin(EmitCContext *ctx, Function *function);
void emit_c_debug_function_end(EmitCContext *ctx);
void emit_c_debug_statement_begin(EmitCContext *ctx, Statement *statement);
void emit_c_debug_loop_test(EmitCContext *ctx);
void emit_c_debug_statement_end(EmitCContext *ctx);
void emit_c_debug_locals_sync(EmitCContext *ctx, Statement *scope, Statement *last, int entering);
void emit_c_debug_prepare_copy(EmitCContext *ctx, FILE *destination);
int emit_c_debug_copy_range(EmitCContext *ctx, FILE *bodies, FILE *destination,
                            long begin, long end);

#endif
