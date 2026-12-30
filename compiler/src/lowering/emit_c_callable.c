#include "compiler.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_builtin.h"
#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_values.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"

struct CallableWrapper {
    StructType *callable;
    Function *function;
    struct CallableWrapper *next;
};

const char *emit_c_function_name(Function *function) {
    if (function->external)
        return native_symbol(function);
    if (function->generic_instance)
        return emit_c_format("meo_generic_%u", function->generic_instance->id);
    if (function->struct_owner)
        return emit_c_format("%s_%s", emit_c_symbol("meo_sm_", function->struct_owner->name),
                      emit_c_name("method_", function->name.text));
    if (function->owner)
        return emit_c_format("%s_%s_%u", emit_c_symbol("meo_m_", function->owner->name),
                      emit_c_name("method_", function->name.text), parameter_count(function));
    return emit_c_format("%s_%u", emit_c_symbol("meo_f_", function->name), parameter_count(function));
}

static const char *callable_wrapper_name(StructType *callable, Function *function) {
    return emit_c_name("meo_callable_", emit_c_format("%s_%s", emit_c_symbol("", callable->name),
                                         emit_c_function_name(function)));
}

const char *emit_c_register_callable_wrapper(struct EmitCContext *ctx, StructType *callable, Function *function) {
    emit_c_reference(ctx, function);
    CallableWrapper **wrappers = &ctx->callable_wrappers;
    for (CallableWrapper *wrapper = *wrappers; wrapper; wrapper = wrapper->next)
        if (wrapper->callable == callable && wrapper->function == function)
            return callable_wrapper_name(callable, function);
    CallableWrapper *wrapper = allocate(sizeof(*wrapper));
    wrapper->callable = callable;
    wrapper->function = function;
    wrapper->next = *wrappers;
    *wrappers = wrapper;
    return callable_wrapper_name(callable, function);
}

void emit_c_callable_wrappers(FILE *output, CallableWrapper *wrappers) {
    for (CallableWrapper *wrapper = wrappers; wrapper; wrapper = wrapper->next) {
        StructType *callable = wrapper->callable;
        Function *function = wrapper->function;
        if (function->stream_wait) {
            locate(function->name);
            fail("%s must be called directly", function->name.text);
        }
        if (!function->reachable) continue;
        fprintf(output, "static %s %s(MeoWeakControl *meo_context",
                emit_c_type(callable->callable_result),
                callable_wrapper_name(callable, function));
        unsigned index = 0;
        for (CallableParameter *parameter = callable->callable_parameters;
             parameter; parameter = parameter->next)
            fprintf(output, ", %s meo_callable_arg_%u", emit_c_type(parameter->type), index++);
        fputs(") {\n    (void)meo_context;\n", output);
        fputs("    ", output);
        if (callable->callable_result != VOID)
            fputs("return ", output);
        int bound = function->owner && !function->static_method;
        fprintf(output, "%s(", bound && function->virtual_root ?
                emit_c_dispatch_name(function->virtual_root) : emit_c_function_name(function));
        if (bound)
            fputs("meo_context", output);
        for (index = 0; index < parameter_count(function); index++)
            fprintf(output, "%smeo_callable_arg_%u", (index || bound) ? ", " : "", index);
        fputs(");\n}\n\n", output);
    }
}

const char *emit_c_dispatch_name(Function *root) {
    return emit_c_format("meo_dispatch_%s", emit_c_function_name(root));
}

Value emit_c_lower_callable_call(EmitCContext *ctx, Expression *e, StructType *callable,
                                 Binding *binding) {
    emit_c_note_callable_call(ctx, callable, e);
    Value weak_result = callable->callable_result == WEAK ?
                        emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value target = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, callable->type));
    Type result_type = callable->callable_result;
    int may_skip = callable_may_skip(e, binding);
    int nullable_result = result_type != VOID && result_type != WEAK && may_skip;
    if (nullable_result && !nullable_type(base_value_type(result_type)))
        fail("weak callable result type '%s' cannot be represented as nullable",
             type_name(result_type));
    const char *storage = NULL;
    if (result_type == WEAK)
        storage = weak_result.code;
    else if (result_type != VOID)
        storage = emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("(%s){0}", emit_c_type(result_type)), result_type
        }).code;

    /* Keep the result outside the optional argument scope. The target is
       evaluated once, but argument evaluation may invalidate its weak link. */
    const char *live = may_skip ?
        emit_c_format("%s.invoke && (!%s.target || meo_weak_target(%s.target))",
                      target.code, target.code, target.code) : NULL;
    const char *present = nullable_result && !has_nullable_storage(result_type) ?
        emit_c_lowering_temporary(ctx, (Value){"0", BOOL}).code : NULL;
    int guard_arguments = may_skip && e->weak_access && e->arguments;
    if (guard_arguments)
        fprintf(ctx->output, "    if (%s) {\n", live);
    const char *argument_scope = guard_arguments ? emit_c_lowering_cleanup_mark(ctx) : NULL;
    const char *arguments = "";
    CallableParameter *parameter = callable->callable_parameters;
    Expression *argument = e->arguments;
    unsigned index = 0;
    for (; parameter && argument; parameter = parameter->next, argument = argument->next, index++) {
        require_callable_slot(callable, parameter, argument);
        Value value;
        if (parameter->type == WEAK) {
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, argument, parameter->class_type, LIST_NONE), WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
        } else {
            Value staged = emit_c_lowering_expect(ctx, argument, parameter->type);
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(staged, parameter->type, 0), parameter->type});
        }
        arguments = emit_c_format("%s%s%s", arguments, index ? ", " : "", value.code);
    }
    require_callable_slot(callable, parameter, argument);

    if (present)
        fprintf(ctx->output, "    %s = %s;\n", present, live);
    if (may_skip)
        fprintf(ctx->output, "    if (%s) ", present ? present : live);
    else
        fputs("    ", ctx->output);
    if (storage) fprintf(ctx->output, "%s = ", storage);
    fprintf(ctx->output, "%s.invoke(%s.target%s%s);\n", target.code, target.code,
            *arguments ? ", " : "", arguments);
    if (guard_arguments) {
        /* Pop argument owners before their C locals leave scope. */
        emit_c_lowering_cleanup_to(ctx, argument_scope);
        fputs("    }\n", ctx->output);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    flow_invalidate_receiver();
    if (result_type == VOID) return (Value){"(void)0", VOID};
    if (result_type == WEAK) return weak_result;
    return emit_c_lowering_owned_result(ctx, (Value){storage, result_type}, present);
}
