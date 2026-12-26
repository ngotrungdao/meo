#include "../codegen/c/emit_c_statement_internal.h"
#include "../codegen/c/emit_c_exceptions.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"
#include "../codegen/c/emit_c_dispatch.h"

static const char *take_return_storage(const char *slot, Type type) {
    if (type == TEXT)
        return emit_c_format("meo_string_take(&%s)", slot);
    if (type == NULL_TEXT)
        return emit_c_format("(%s){(%s).present, meo_string_take(&(%s).value)}",
                      emit_c_type(type), slot, slot);
    if (emit_c_managed_struct(type))
        return emit_c_format("%s(&%s)", emit_c_struct_helper(type, "meo_struct_take_"), slot);
    return slot;
}

void emit_c_statement_loop_jump(EmitCContext *ctx, Statement *s, LoopBoundary *loop_boundary) {
    const char *name = s->token.text;
    {
        const LoopBoundary *target = loop_boundary;
        if (s->loop_label) {
            while (target && target->loop_label != s->loop_label)
                target = target->parent;
            if (!target) fail("missing resolved loop target for %s", name);
        } else if (s->kind == CONTINUE)
            while (target && !target->is_loop)
                target = target->parent;
        /* Each finally body starts with a fresh loop/switch boundary chain. */
        if (!target && ctx->finally_depth)
            fail("break and continue cannot exit a finally block");
        if (!target)
            fail("'%s' requires an enclosing %s", name,
                 s->kind == CONTINUE ? "loop" : "loop or switch");
        emit_c_exception_unwind_until(ctx, target->exception_context, NULL, VOID);
        emit_c_lowering_cleanup_to(ctx, target->owner);
        if (s->loop_label || (s->kind == BREAK && !target->is_loop)) {
            fprintf(ctx->output, "    goto %s;\n", s->kind == BREAK ? target->break_label : target->continue_label);
            return;
        }
    }
    fprintf(ctx->output, "    %s;\n", name);
}

void emit_c_throw(EmitCContext *ctx, Expression *payload, const char *path, int line) {
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value value = emit_c_lowering_lower(ctx, payload, INVALID);
    StructType *exception = struct_for_type(value.type);
    if (!exception || !exception->exception_type)
        fail("throw requires an exception value");
    const char *site = emit_c_format("%s, %d", emit_c_quoted_source_path(path), line);
    Function *fn = ctx->current_function;
    Module *module = fn ? token_module(fn->name) : NULL;
    if (emit_c_has_call_site(fn)) {
        fputs("    if (meo_call_path) meo_function_exception.function = NULL;\n", ctx->output);
        site = emit_c_format("meo_call_path ? meo_call_path : %s, meo_call_path ? meo_call_line : %d",
                             emit_c_quoted_source_path(path), line);
    } else if (module && module->raise_error == fn) {
        /* Skip intervening try frames and report the failing intrinsic. */
        fputs("    MeoExceptionFrame *meo_site = meo_function_exception.previous;\n"
              "    while (meo_site && !meo_site->function) meo_site = meo_site->previous;\n"
              "    meo_function_exception.function = NULL;\n", ctx->output);
        site = emit_c_format("meo_site ? meo_site->function->path : %s, meo_site ? *meo_site->line : %d",
                             emit_c_quoted_source_path(path), line);
    }
    fprintf(ctx->output, "    %s(%s, %s);\n",
            emit_c_symbol("meo_throw_", exception->name),
            emit_c_lowering_storage_code(value, exception->type, 1), site);
    emit_c_lowering_cleanup_to(ctx, boundary);
    flow_invalidate_receiver();
}

void emit_c_statement_rethrow(EmitCContext *ctx) {
    if (!ctx->catch_depth)
        fail("rethrow is only permitted inside a catch clause");
    fputs("    meo_exception_rethrow();\n", ctx->output);
    flow_invalidate_receiver();
}

void emit_c_statement_return(EmitCContext *ctx, Function *function, Statement *s, int is_main) {
    if (ctx->finally_depth)
        fail("return is not permitted inside a finally block");
    validate_return_ownership(s->value);
    if (function->native_result_release.text) {
        Function *release = emit_c_resource_contract(ctx, function->result_release);
        if (!s->value || s->value->kind != TRANSFER)
            fail("NativeResource return requires explicit transfer");
        Expression *source = s->value->left;
        if (source->kind == VARIABLE) {
            Binding *local = find_local(source->token.text);
            require_resource_transfer(local, "NativeResource return requires a strong resource local");
            if (local->native_resource_release != release)
                fail("NativeResource release contracts do not match");
            const char *resource = emit_c_name("meo_v_", local->name);
            const char *owner = emit_c_name("meo_owner_", local->name);
            fprintf(ctx->output, "    (void)meo_native_resource_borrow(%s);\n"
                    "    meo_native_resource_move_local(&%s, &meo_pending_resource_owner);\n"
                    "    %s = (MeoNativeResource *)%s.object;\n",
                    resource, owner, resource, owner);
        } else if (source->kind == FIELD) {
            const char *parent, *slot;
            Binding *field = emit_c_resource_field(ctx, source, &parent, &slot);
            emit_c_require_transferable_field(field);
            if (field->native_resource_release != release)
                fail("NativeResource release contracts do not match");
            fprintf(ctx->output, "    (void)meo_native_resource_borrow((MeoNativeResource *)%s);\n"
                    "    meo_native_resource_take_field((MeoObject *)%s, &%s, &meo_pending_resource_owner);\n",
                    slot, parent, slot);
        } else if (source->kind == CALL || source->kind == METHOD) {
            emit_c_resource_call(ctx, source, emit_c_resource_callee(source), release,
                                 "meo_pending_resource_owner");
            if (source->weak_access)
                fputs("    (void)meo_native_resource_borrow((MeoNativeResource *)meo_pending_resource_owner.object);\n", ctx->output);
        } else {
            fail("NativeResource return requires a local or direct resource call");
        }
        emit_c_exception_unwind_until(ctx, NULL, "meo_pending_resource_owner", OBJECT);
        fputs("    meo_native_resource_move_local(&meo_pending_resource_owner, meo_result_owner);\n"
              "    meo_exception_frame_pop(&meo_function_exception);\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, "meo_function_scope");
        fputs("    return;\n", ctx->output);
    } else if (function->type == VOID && !s->value) {
        emit_c_exception_unwind_until(ctx, NULL, NULL, VOID);
        fputs("    meo_exception_frame_pop(&meo_function_exception);\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, "meo_function_scope");
        emit_c_inout_copyback(ctx->output, function);
        fputs(is_main ? emit_c_entry_return() : "    return;\n", ctx->output);
    } else if (function->type == WEAK && s->value) {
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *value = emit_c_lowering_acquire_weak(ctx, s->value, function->result_class, LIST_NONE);
        fprintf(ctx->output, "    meo_weak_replace(&meo_return_weak, %s);\n", value);
        emit_c_lowering_cleanup_to(ctx, boundary);
        emit_c_exception_unwind_until(ctx, NULL, NULL, VOID);
        const char *returned_weak = emit_c_format("meo_return_value_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    meo_exception_frame_pop(&meo_function_exception);\n"
                        "    MeoWeakControl *%s = meo_return_weak;\n"
                        "    meo_return_weak = NULL;\n", returned_weak);
        emit_c_lowering_cleanup_to(ctx, "meo_function_scope");
        fprintf(ctx->output, "    return %s;\n", returned_weak);
    } else if (function->type != VOID && s->value) {
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        Value value = emit_c_lowering_expect(ctx, s->value, function->type);
        value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(value, function->type, 1), function->type});
        emit_c_lowering_cleanup_to(ctx, boundary);
        emit_c_exception_unwind_until(ctx, NULL, emit_c_managed_value(function->type) ? value.code : NULL,
                                    function->type);
        fputs("    meo_exception_frame_pop(&meo_function_exception);\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, "meo_function_scope");
        emit_c_inout_copyback(ctx->output, function);
        fprintf(ctx->output, "    return %s;\n", take_return_storage(value.code, function->type));
    } else {
        fail("return does not match %s", type_name(function->type));
    }
}

