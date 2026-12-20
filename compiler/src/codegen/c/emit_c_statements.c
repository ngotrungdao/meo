#include "emit_c_statement_internal.h"
#include "emit_c_assignment.h"
#include "emit_c_exceptions.h"
#include "emit_c_strings.h"

int emit_c_lower_block(EmitCContext *ctx, Function *function, Statement *body, LoopBoundary *loop_boundary) {
    int returned = 0;
    int is_main = emit_c_is_entry(function);
    Binding *outer = locals;
    Statement *outer_statement = ctx->current_statement;
    const char *block_scope = emit_c_lowering_cleanup_mark(ctx);
    if (!ctx->this_live)
        fputs("#ifdef VO4_TASKS\n    vo_task_poll();\n#endif\n", ctx->output);
    else
        fputs("#ifdef VO4_TASKS\n    vo_task_checkpoint();\n#endif\n", ctx->output);
    for (Statement *s = body; s; s = s->next) {
        ctx->current_statement = s;
        locate(s->token);
        if (s->kind != WHILE && s->token.line > 0)
            fprintf(ctx->output, "    vo_source_line = %d;\n", s->token.line);
        fputs("#ifdef VO4_TASKS\n    vo_task_checkpoint();\n#endif\n", ctx->output);
        StatementKind kind = s->kind;
        if (kind == OBSERVE && !s->list_type && s->class_name.generic_type) {
            StructType *signature = find_struct(s->class_name);
            if (signature && signature->callable_type) {
                kind = DECLARE;
                s->type = signature->type;
            }
        }
        switch (kind) {
        case SUPER:
            fail("super(...) must be the first statement of a derived constructor");
            break;
        case BLOCK: {
            int block_returns;
            fputs("    {\n", ctx->output);
            if (s->atomic_block) {
                ++ctx->atomic_depth;
                fputs("#ifdef VO4_TASKS\n    VoOwner vo_atomic_guard;\n"
                      "    vo_atomic_enter(&vo_atomic_guard);\n#endif\n", ctx->output);
            }
            block_returns = emit_c_lower_block(ctx, function, s->body, loop_boundary);
            if (s->atomic_block) {
                --ctx->atomic_depth;
                if (!block_returns)
                    fputs("#ifdef VO4_TASKS\n    vo_cleanup_to(vo_atomic_guard.previous);\n#endif\n", ctx->output);
            }
            returned = returned || block_returns;
            fputs("    }\n", ctx->output);
            break;
        }
        case IF: {
            int branch_returns = emit_c_statement_if(ctx, function, s, loop_boundary);
            returned = returned || branch_returns;
            break;
        }
        case SWITCH: {
            int switch_returns = emit_c_statement_switch(ctx, function, s, loop_boundary);
            returned = returned || switch_returns;
            break;
        }
        case WHILE:
            emit_c_statement_while(ctx, function, s, loop_boundary);
            break;
        case FOR_IN:
            emit_c_statement_for(ctx, function, s, loop_boundary);
            break;
        case BREAK:
        case CONTINUE:
            emit_c_statement_loop_jump(ctx, s, loop_boundary);
            break;
        case TRY: {
            emit_c_invalidate_assigned_smart_types(s->body);
            emit_c_invalidate_assigned_smart_types(s->finally_body);
            for (CatchClause *clause = s->catches; clause; clause = clause->next)
                emit_c_invalidate_assigned_smart_types(clause->body);
            /* Check finalizer jumps even after an unconditional exit. */
            int try_returns = emit_c_lower_try(ctx, function, s, loop_boundary);
            returned = returned || try_returns;
            break;
        }
        case THROW:
            emit_c_statement_throw(ctx, s);
            returned = 1;
            break;
        case RETHROW:
            emit_c_statement_rethrow(ctx);
            returned = 1;
            break;
        case OWN:
            emit_c_statement_own(ctx, s);
            break;
        case OBSERVE:
            emit_c_statement_observe(ctx, s);
            break;
        case DECLARE:
            emit_c_statement_declare(ctx, s);
            break;
        case ASSIGN:
            emit_c_assignment(ctx, s);
            if (s->destination->kind == VARIABLE) {
                Binding *assigned = find_local(s->destination->token.text);
                if (assigned)
                    assigned->smart_class = NULL;
            }
            break;
        case RETURN:
            emit_c_statement_return(ctx, function, s, is_main);
            returned = 1;
            break;
        case INVOKE: {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            if (s->value->kind == CALL && equal(s->value->token.text, "yield") &&
                !s->value->token.qualified && !find_function(s->value->token) && !find_local("yield")) {
                if (s->value->arguments)
                    fail("yield expects no arguments");
                if (ctx->finally_depth)
                    fail("yield is not allowed in finally");
                emit_c_note_suspension(ctx, "yield");
                ctx->this_live = 0;
                fputs("#ifdef VO4_TASKS\n    vo_task_pause(0);\n#endif\n", ctx->output);
                break;
            }
            if (s->value->kind == METHOD || s->value->kind == AWAIT) {
                emit_c_lowering_lower(ctx, s->value, VOID);
                emit_c_lowering_cleanup_to(ctx, boundary);
                break;
            }
            if (s->value->kind == LAMBDA && s->value->lambda->task_body)
                fail(s->value->lambda->isolate_body ? "isolate requires a strong or embedded Isolate<T> owner" :
                     "async requires a strong or embedded Task<T> owner");
            if (s->value->kind != CALL)
                fail("expected an assignment or function call");
            if (!s->value->token.qualified && equal(s->value->token.text, "print")) {
                Expression *argument = s->value->arguments;
                if (!argument || argument->next)
                    fail("print requires one argument");
                emit_c_lowering_print_expression(ctx, argument);
                fputs("    vo_write(\"\\n\");\n", ctx->output);
            } else {
                Value value = emit_c_lowering_lower(ctx, s->value, INVALID);
                fprintf(ctx->output, "    %s;\n", value.code);
            }
            emit_c_lowering_cleanup_to(ctx, boundary);
            break;
        }
        }
        fputs("#ifdef VO4_TASKS\n    vo_co_checkpoint();\n#endif\n"
              "#ifdef VO4_RUNTIME_VALIDATE\n"
              "    vo_validate_runtime(1);\n"
              "#endif\n", ctx->output);
    }
    if (!returned)
        emit_c_lowering_cleanup_to(ctx, block_scope);
    locals = outer;
    ctx->current_statement = outer_statement;
    return returned;
}

int emit_c_lower_statements(EmitCContext *ctx, Function *function, Statement *body) {
    return emit_c_lower_block(ctx, function, body, NULL);
}
