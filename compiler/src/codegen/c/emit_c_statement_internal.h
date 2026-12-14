#ifndef VO4_EMIT_C_STATEMENT_INTERNAL_H
#define VO4_EMIT_C_STATEMENT_INTERNAL_H

#include "emit_c_statements.h"

void emit_c_invalidate_assigned_smart_types(Statement *statement);
int emit_c_statement_if(EmitCContext *ctx, Function *function, Statement *statement,
                        LoopBoundary *loop_boundary);
int emit_c_statement_switch(EmitCContext *ctx, Function *function, Statement *statement,
                            LoopBoundary *loop_boundary);
void emit_c_statement_while(EmitCContext *ctx, Function *function, Statement *statement,
                           LoopBoundary *loop_boundary);
void emit_c_statement_for(EmitCContext *ctx, Function *function, Statement *statement,
                         LoopBoundary *loop_boundary);
void emit_c_statement_own(EmitCContext *ctx, Statement *statement);
void emit_c_statement_observe(EmitCContext *ctx, Statement *statement);
void emit_c_statement_declare(EmitCContext *ctx, Statement *statement);
void emit_c_statement_loop_jump(EmitCContext *ctx, Statement *statement, LoopBoundary *loop_boundary);
void emit_c_statement_throw(EmitCContext *ctx, Statement *statement);
void emit_c_statement_rethrow(EmitCContext *ctx);
void emit_c_statement_return(EmitCContext *ctx, Function *function, Statement *statement, int is_main);

#endif
