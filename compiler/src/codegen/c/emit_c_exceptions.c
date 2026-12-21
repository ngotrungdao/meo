#include "emit_c_exceptions.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

#include <string.h>

static void emit_finally_inline(EmitCContext *ctx, ExceptionContext *context, int preserve_exception,
                                const char *return_slot, Type return_type) {
    if (!context->finally_body)
        return;
    FlowState saved_flow = flow_snapshot();
    int saved_live = current_this_live;
    flow_enter_region(context->finally_entry);
    emit_c_lowering_cleanup_to(ctx, context->boundary);
    ExceptionContext *saved_context = ctx->active_exception_context;
    Binding *saved_locals = locals;
    unsigned saved_catch_depth = ctx->catch_depth;
    unsigned saved_atomic_depth = ctx->atomic_depth;
    ctx->atomic_depth = context->atomic_depth;
    ctx->active_exception_context = context->previous;
    locals = context->outer_locals;
    ctx->catch_depth = 0;
    ctx->finally_depth++;
    fputs("    ++vo_finally_depth;\n", ctx->output);
    if (preserve_exception) {
        unsigned id = (unsigned)++ctx->temporary_id;
        const char *saved = emit_c_format("vo_pending_exception_%u", id);
        const char *owner = emit_c_format("vo_pending_exception_owner_%u", id);
        const char *frame = emit_c_format("vo_finally_frame_%u", id);
        const char *boundary = emit_c_format("vo_finally_boundary_%u", id);
        fprintf(ctx->output, "#ifdef VO4_TASKS\n    VoAwaitTrace %s_awaits = vo_await_trace;\n#endif\n", saved);
        fprintf(ctx->output, "    VoExceptionRecord *%s = vo_pending_exception;\n"
                        "    vo_pending_exception = NULL;\n"
                        "    VoOwner %s;\n"
                        "    vo_exception_track(&%s, &%s);\n"
                        "    VoOwner *%s = &%s;\n"
                        "    VoExceptionFrame %s;\n"
                        "    vo_exception_frame_push(&%s, %s);\n"
                        "    if (setjmp(%s.target) == 0) {\n",
                saved, owner, owner, saved, boundary, owner, frame, frame, boundary, frame);
        emit_c_lower_block(ctx, ctx->current_function, context->finally_body, NULL);
        fprintf(ctx->output, "    vo_exception_frame_pop(&%s);\n"
                        "    } else {\n"
                        "        vo_exception_frame_pop(&%s);\n"
                        "        vo_exception_finally_failure(&%s);\n"
                        "    }\n"
                        "    vo_exception_untrack(&%s);\n"
                        "    vo_pending_exception = %s;\n",
                frame, frame, saved, owner, saved);
        fprintf(ctx->output, "#ifdef VO4_TASKS\n    vo_await_trace = %s_awaits;\n#endif\n", saved);
    } else if (return_slot && return_type != OBJECT) {
        /* Fatal exits can drain owners without jumping to an exception frame.
           Keep the pending value rooted until this finalizer completes. */
        const char *guard = emit_c_track_storage(ctx->output, &ctx->temporary_id, return_slot, return_type);
        emit_c_lower_block(ctx, ctx->current_function, context->finally_body, NULL);
        fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", guard);
    } else if (return_slot) {
        /* Native transfers already have a function-scope owner. */
        unsigned id = (unsigned)++ctx->temporary_id;
        const char *frame = emit_c_format("vo_finally_frame_%u", id);
        const char *boundary = emit_c_format("vo_finally_boundary_%u", id);
        fprintf(ctx->output, "    VoOwner *%s = vo_owners;\n"
                        "    VoExceptionFrame %s;\n"
                        "    vo_exception_frame_push(&%s, %s);\n"
                        "    if (setjmp(%s.target) == 0) {\n",
                boundary, frame, frame, boundary, frame);
        emit_c_lower_block(ctx, ctx->current_function, context->finally_body, NULL);
        fprintf(ctx->output, "    vo_exception_frame_pop(&%s);\n"
                        "    } else {\n"
                        "        vo_exception_frame_pop(&%s);\n",
                frame, frame);
        fprintf(ctx->output, "        vo_native_resource_release(%s.object);\n", return_slot);
        fputs("        vo_exception_forward();\n        abort();\n    }\n", ctx->output);
    } else {
        emit_c_lower_block(ctx, ctx->current_function, context->finally_body, NULL);
    }
    fputs("    --vo_finally_depth;\n", ctx->output);
    ctx->finally_depth--;
    ctx->atomic_depth = saved_atomic_depth;
    ctx->catch_depth = saved_catch_depth;
    locals = saved_locals;
    ctx->active_exception_context = saved_context;
    flow_restore(saved_flow);
    current_this_live = saved_live;
}

void emit_c_exception_unwind_until(EmitCContext *ctx, ExceptionContext *boundary,
                                        const char *return_slot, Type return_type) {
    ExceptionContext *saved = ctx->active_exception_context;
    for (ExceptionContext *context = saved; context && context != boundary; context = context->previous) {
        ctx->active_exception_context = context->previous;
        fprintf(ctx->output, "    vo_exception_frame_pop(&%s);\n", context->frame);
        emit_finally_inline(ctx, context, 0, return_slot, return_type);
    }
    ctx->active_exception_context = saved;
}

FlowRoutes emit_c_lower_try(EmitCContext *ctx, Function *function, Statement *statement, LoopBoundary *loop_boundary) {
    unsigned id = (unsigned)++ctx->temporary_id;
    const char *boundary = emit_c_format("vo_try_boundary_%u", id);
    const char *frame = emit_c_format("vo_try_frame_%u", id);
    FlowPlan plan = flow_plan_control(statement);
    ExceptionContext context = {
        frame, boundary, statement->finally_body, locals, ctx->active_exception_context, ctx->atomic_depth, plan.cleanup
    };
    ExceptionContext *outer_context = ctx->active_exception_context;
    Binding *outer_locals = locals;
    int has_catch = 0;
    fprintf(ctx->output, "    {\n    VoOwner *%s = vo_owners;\n"
                    "    VoExceptionFrame %s;\n"
                    "    vo_exception_frame_push(&%s, %s);\n",
            boundary, frame, frame, boundary);
    for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
        if (clause->catch_all || !strcmp(clause->type_name.text, "OutOfMemoryException")) {
            fprintf(ctx->output, "#ifdef VO4_LIBRARY_RUNTIME\n    %s.catches_oom = 1;\n#endif\n", frame);
            break;
        }
    }
    fprintf(ctx->output, "    if (setjmp(%s.target) == 0) {\n", frame);
    ctx->active_exception_context = &context;
    FlowRoutes routes = emit_c_lower_sequence(ctx, function, statement->body, loop_boundary);
    ctx->active_exception_context = outer_context;
    if (routes & FLOW_NEXT) {
        fprintf(ctx->output, "    vo_exception_frame_pop(&%s);\n", frame);
        emit_finally_inline(ctx, &context, 0, NULL, VOID);
    }
    fputs("    } else {\n", ctx->output);
    fprintf(ctx->output, "    vo_exception_frame_pop(&%s);\n", frame);
    for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
        StructType *exception = NULL;
        const char *record = emit_c_format("vo_caught_exception_%u", (unsigned)++ctx->temporary_id);
        const char *catch_boundary = emit_c_format("vo_catch_boundary_%u", (unsigned)ctx->temporary_id);
        const char *catch_frame = emit_c_format("vo_catch_frame_%u", (unsigned)ctx->temporary_id);
        const char *catch_context_name = emit_c_format("vo_catch_context_%u", (unsigned)ctx->temporary_id);
        const char *owner = emit_c_format("vo_catch_owner_%u", (unsigned)ctx->temporary_id);
        ExceptionContext catch_context;
        flow_enter_handler(plan, clause);
        Binding *catch_outer = locals;
        if (clause->catch_all) {
            fprintf(ctx->output, "    %sif (vo_pending_exception) {\n", has_catch ? "else " : "");
            has_catch = 1;
        } else {
            exception = struct_for_type(intern_struct(clause->type_name)->type);
            if (!exception || !exception->exception_type) {
                locate(clause->type_name);
                fail("catch type '%s' is not a defined exception", clause->type_name.text);
            }
            fprintf(ctx->output, "    %sif (vo_exception_matches(vo_pending_exception, %u)) {\n",
                    has_catch ? "else " : "", (unsigned)exception->type);
            has_catch = 1;
        }
        fprintf(ctx->output, "    VoOwner *%s = vo_owners;\n"
                        "    VoExceptionRecord *%s = vo_exception_take_pending();\n"
                        "    VoOwner %s;\n"
                        "    vo_exception_track(&%s, &%s);\n"
                        "    VoCatchContext %s = {.record = %s, .previous = vo_catch_context};\n"
                        "#ifdef VO4_TASKS\n    %s.awaits = vo_await_trace;\n#endif\n"
                        "    VoExceptionFrame %s;\n"
                        "    vo_exception_frame_push(&%s, %s);\n"
                        "    if (setjmp(%s.target) == 0) {\n"
                        "        vo_catch_context = &%s;\n",
                catch_boundary, record, owner, owner, record, catch_context_name, record, catch_context_name,
                catch_frame, catch_frame, catch_boundary, catch_frame, catch_context_name);
        if (exception) {
            const char *slot = emit_c_name("vo_v_", clause->binding.text);
            bind_catch(clause);
            const char *type = emit_c_type(exception->type);
            /* Emergency records have no heap payload. A fresh throw of the
               caught value still needs an addressable, empty Vo4 value. */
            if (!strcmp(exception->name.text, "OutOfMemoryException"))
                fprintf(ctx->output, "        %s *%s = &(%s){0};\n", type, slot, type);
            else
                fprintf(ctx->output, "        %s *%s = (%s *)%s->payload;\n", type, slot, type, record);
        }
        catch_context = (ExceptionContext){
            catch_frame, catch_boundary, statement->finally_body, outer_locals, outer_context, ctx->atomic_depth, context.finally_entry
        };
        ctx->active_exception_context = &catch_context;
        ctx->catch_depth++;
        FlowRoutes caught = emit_c_lower_sequence(ctx, function, clause->body, loop_boundary);
        ctx->catch_depth--;
        ctx->active_exception_context = outer_context;
        flow_pop_locals(catch_outer);
        if (caught & FLOW_NEXT) {
            fprintf(ctx->output, "    vo_exception_frame_pop(&%s);\n", catch_frame);
            emit_c_lowering_cleanup_to(ctx, catch_boundary);
            emit_finally_inline(ctx, &catch_context, 0, NULL, VOID);
        }
        fputs("    } else {\n", ctx->output);
        fprintf(ctx->output, "        vo_exception_frame_pop(&%s);\n", catch_frame);
        emit_finally_inline(ctx, &catch_context, 1, NULL, VOID);
        fputs("        vo_exception_forward();\n        abort();\n    }\n", ctx->output);
        fputs("    }\n", ctx->output);
        if (clause->catch_all)
            break;
    }
    if (has_catch)
        fputs("    else {\n", ctx->output);
    emit_finally_inline(ctx, &context, 1, NULL, VOID);
    fputs("        vo_exception_forward();\n        abort();\n", ctx->output);
    if (has_catch)
        fputs("    }\n", ctx->output);
    fputs("    }\n    }\n", ctx->output);
    locals = outer_locals;
    ctx->active_exception_context = outer_context;
    return flow_finish_control(plan);
}

