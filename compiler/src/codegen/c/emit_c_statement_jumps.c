#include "emit_c_statement_internal.h"
#include "emit_c_exceptions.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static const char *take_return_storage(const char *slot, Type type) {
    if (type == TEXT)
        return emit_c_format("vo_string_take(&%s)", slot);
    if (type == NULL_TEXT)
        return emit_c_format("(%s){(%s).present, vo_string_take(&(%s).value)}",
                      emit_c_type(type), slot, slot);
    if (emit_c_managed_struct(type))
        return emit_c_format("%s(&%s)", emit_c_struct_helper(type, "vo_struct_take_"), slot);
    return slot;
}

void emit_c_statement_loop_jump(EmitCContext *ctx, Statement *s, LoopBoundary *loop_boundary) {
    const char *name = s->token.text;
    if (ctx->finally_depth)
        fail("break and continue cannot exit a finally block");
    {
        const LoopBoundary *target = loop_boundary;
        if (s->kind == CONTINUE)
            while (target && !target->is_loop)
                target = target->parent;
        if (!target)
            fail("'%s' requires an enclosing %s", name,
                 s->kind == CONTINUE ? "loop" : "loop or switch");
        emit_c_exception_unwind_until(ctx, target->exception_context, NULL, VOID);
        emit_c_lowering_cleanup_to(ctx, target->owner);
        if (s->kind == BREAK && !target->is_loop) {
            fprintf(ctx->output, "    goto %s;\n", target->break_label);
            return;
        }
    }
    fprintf(ctx->output, "    %s;\n", name);
}

void emit_c_statement_throw(EmitCContext *ctx, Statement *s) {
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value value = emit_c_lowering_lower(ctx, s->value, INVALID);
    StructType *exception = struct_for_type(value.type);
    if (!exception || !exception->exception_type)
        fail("throw requires an exception value");
    fprintf(ctx->output, "    %s(%s, %s, %d);\n",
            emit_c_symbol("vo_throw_", exception->name),
            emit_c_lowering_storage_code(value, exception->type, 1),
            emit_c_quoted_source_path(s->token.path), s->token.line);
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
}

void emit_c_statement_rethrow(EmitCContext *ctx) {
    if (!ctx->catch_depth)
        fail("rethrow is only permitted inside a catch clause");
    fputs("    vo_exception_rethrow();\n", ctx->output);
    ctx->this_live = 0;
}

void emit_c_statement_return(EmitCContext *ctx, Function *function, Statement *s, int is_main) {
    if (ctx->finally_depth)
        fail("return is not permitted inside a finally block");
    if (s->value && s->value->kind == LAMBDA)
        fail("capturing closures cannot be returned");
    if (s->value && s->value->kind == VARIABLE) {
        Binding *returned = find_local(s->value->token.text);
        if (returned && returned->closure_owner)
            fail("capturing closure owner '%s' cannot be returned", returned->name);
    }
    if (function->type == VOID && !s->value) {
        emit_c_exception_unwind_until(ctx, NULL, NULL, VOID);
        fputs("    vo_exception_frame_pop(&vo_function_exception);\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
        fputs(is_main ? emit_c_entry_return() : "    return;\n", ctx->output);
    } else if (function->type == WEAK && s->value) {
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *value = emit_c_lowering_acquire_weak(ctx, s->value, function->result_class, LIST_NONE);
        fprintf(ctx->output, "    vo_weak_replace(&vo_return_weak, %s);\n", value);
        emit_c_lowering_cleanup_to(ctx, boundary);
        emit_c_exception_unwind_until(ctx, NULL, NULL, VOID);
        const char *returned_weak = emit_c_format("vo_return_value_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    vo_exception_frame_pop(&vo_function_exception);\n"
                        "    VoWeakControl *%s = vo_return_weak;\n"
                        "    vo_return_weak = NULL;\n", returned_weak);
        emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
        fprintf(ctx->output, "    return %s;\n", returned_weak);
    } else if (function->type != VOID && s->value) {
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        Value value = emit_c_lowering_expect(ctx, s->value, function->type);
        value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(value, function->type, 1), function->type});
        emit_c_lowering_cleanup_to(ctx, boundary);
        emit_c_exception_unwind_until(ctx, NULL, emit_c_managed_value(function->type) ? value.code : NULL,
                                    function->type);
        fputs("    vo_exception_frame_pop(&vo_function_exception);\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
        fprintf(ctx->output, "    return %s;\n", take_return_storage(value.code, function->type));
    } else {
        fail("return does not match %s", type_name(function->type));
    }
}

