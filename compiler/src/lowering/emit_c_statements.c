#include "../codegen/c/emit_c_statement_internal.h"
#include "../codegen/c/emit_c_assignment.h"
#include "../codegen/c/emit_c_debug.h"
#include "../codegen/c/emit_c_exceptions.h"
#include "../codegen/c/emit_c_strings.h"

FlowRoutes emit_c_lower_sequence(EmitCContext *ctx, Function *function, Statement *body, LoopBoundary *loop_boundary) {
    Statement *last = body;
    if (ctx->debug && body) {
        while (last->next)
            last = last->next;
        emit_c_debug_locals_sync(ctx, body, last, 1);
    }
    FlowRoutes routes = FLOW_NEXT;
    int is_main = emit_c_is_entry(function);
    Binding *outer = meo_context->locals;
    Statement *outer_statement = ctx->current_statement;
    const char *block_scope = emit_c_lowering_cleanup_mark(ctx);
    if (ctx->debug_tasks)
        fputs("#ifdef MEO_DEBUG_TASKS\n    meo_function_exception.debug_frame[2] = 0;\n#endif\n", ctx->output);
    if (!meo_context->current_this_live)
        fputs("#ifdef MEO_TASKS\n    if (MEO_TASK_FRAME) meo_task_poll();\n#endif\n", ctx->output);
    else
        fputs("#ifdef MEO_TASKS\n    if (MEO_TASK_FRAME) meo_task_checkpoint();\n#endif\n", ctx->output);
    for (Statement *s = body; s; s = s->next) {
        ctx->current_statement = s;
        locate(s->token);
        emit_c_debug_statement_begin(ctx, s);
        if (s->kind != WHILE && s->token.line > 0)
            fprintf(ctx->output, "    meo_source_line = %d;\n", s->token.line);
        fputs("#ifdef MEO_TASKS\n    if (MEO_TASK_FRAME) meo_task_checkpoint();\n#endif\n", ctx->output);
        FlowRoutes nested = FLOW_NEXT;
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
            fputs("    {\n", ctx->output);
            if (s->atomic_block) {
                ++ctx->atomic_depth;
                fputs("#ifdef MEO_TASKS\n    MeoOwner meo_atomic_guard;\n"
                      "    meo_atomic_enter(&meo_atomic_guard);\n#endif\n", ctx->output);
            }
            nested = emit_c_lower_sequence(ctx, function, s->body, loop_boundary);
            if (s->atomic_block) {
                --ctx->atomic_depth;
                if (nested & FLOW_NEXT)
                    fputs("#ifdef MEO_TASKS\n    meo_cleanup_to(meo_atomic_guard.previous);\n#endif\n", ctx->output);
            }
            fputs("    }\n", ctx->output);
            break;
        }
        case IF:
            nested = emit_c_statement_if(ctx, function, s, loop_boundary);
            break;
        case SWITCH:
            nested = emit_c_statement_switch(ctx, function, s, loop_boundary);
            break;
        case WHILE:
            nested = emit_c_statement_while(ctx, function, s, loop_boundary);
            break;
        case FOR_IN:
            nested = emit_c_statement_for(ctx, function, s, loop_boundary);
            break;
        case BREAK:
        case CONTINUE:
            emit_c_statement_loop_jump(ctx, s, loop_boundary);
            break;
        case TRY:
            nested = emit_c_lower_try(ctx, function, s, loop_boundary);
            break;
        case THROW:
            emit_c_throw(ctx, s->value, s->token.path, s->token.line);
            break;
        case RETHROW:
            emit_c_statement_rethrow(ctx);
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
            break;
        case RETURN:
            emit_c_statement_return(ctx, function, s, is_main);
            break;
        case INVOKE: {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            if (s->value->kind == CALL && equal(s->value->token.text, "yield") &&
                !s->value->token.qualified && !find_function(s->value->token) && !find_local("yield")) {
                Expression *delay = s->value->arguments;
                if (delay && (delay->next || delay->argument_label))
                    fail("yield expects at most one positional delay in milliseconds");
                emit_c_note_suspension(ctx, "yield");
                flow_invalidate_receiver();
                if (delay) {
                    ctx->features |= USE_TIMER;
                    Value ms = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, delay, INTEGER));
                    emit_c_lowering_cleanup_to(ctx, boundary);
                    fprintf(ctx->output, "#ifdef MEO_TASKS\n"
                            "    if (%s > 0) meo_io_wait_ready(0, meo_deadline_after((uint64_t)%s));\n"
                            "    else meo_task_yield();\n#endif\n", ms.code, ms.code);
                } else {
                    fputs("#ifdef MEO_TASKS\n    meo_task_yield();\n#endif\n", ctx->output);
                }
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
            {
                Value value = emit_c_lowering_lower(ctx, s->value, INVALID);
                /* The statement discards the result. Cleanup below still owns
                   any managed temporary produced by the call. */
                if (value.code && *value.code)
                    fprintf(ctx->output, value.type == VOID ? "    %s;\n" : "    (void)(%s);\n", value.code);
            }
            emit_c_lowering_cleanup_to(ctx, boundary);
            break;
        }
        }
        emit_c_debug_statement_end(ctx);
        emit_c_debug_locals_sync(ctx, s, last, 0);
        routes = flow_append(routes, kind, nested);
        fputs("#ifdef MEO_TASKS\n    if (MEO_TASK_FRAME) meo_co_checkpoint();\n#endif\n"
              "#ifdef MEO_RUNTIME_VALIDATE\n"
              "    meo_validate_runtime(1);\n"
              "#endif\n", ctx->output);
    }
    if (routes & FLOW_NEXT)
        emit_c_lowering_cleanup_to(ctx, block_scope);
    flow_pop_locals(outer);
    ctx->current_statement = outer_statement;
    return routes;
}

FlowRoutes emit_c_lower_block(EmitCContext *ctx, Function *function, Statement *body, LoopBoundary *loop_boundary) {
    FlowState entry = flow_snapshot();
    FlowRoutes routes = emit_c_lower_sequence(ctx, function, body, loop_boundary);
    flow_end_scope(entry);
    return routes;
}

int emit_c_lower_statements(EmitCContext *ctx, Function *function, Statement *body) {
    return !(emit_c_lower_block(ctx, function, body, NULL) & FLOW_NEXT);
}
