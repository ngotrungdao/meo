#include "emit_c_lowering.h"
#include "emit_c_builtin.h"
#include "emit_c_callable.h"
#include "emit_c_closure.h"
#include "emit_c_dispatch.h"
#include "emit_c_fields.h"
#include "emit_c_inference.h"
#include "emit_c_literals.h"
#include "emit_c_methods.h"
#include "emit_c_names.h"
#include "emit_c_operators.h"
#include "emit_c_strings.h"
#include "emit_c_switch.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

Value emit_c_lowering_expect(EmitCContext *ctx, Expression *e, Type type) {
    Type base = base_value_type(type);
    if (is_native_pointer(type) && emit_c_is_null(e))
        return (Value){"NULL", type};
    if (has_nullable_storage(type) && emit_c_is_null(e))
        return (Value){base == TEXT ? "(VoString){0}" :
                       struct_for_type(base) && !struct_for_type(base)->enum_type ?
                       emit_c_format("(%s){0}", emit_c_type(base)) : "0", base, "0"};
    Value value = emit_c_lowering_lower(ctx, e, type);
    if (!has_nullable_storage(type) && emit_c_lowering_nullable(value))
        fail("expected non-null %s, got nullable %s", type_name(type), type_name(value.type));
    if (value.type != base)
        fail("expected %s, got %s", type_name(type), type_name(value.type));
    return value;
}

/* Probe through the normal expression checker so inference sees the exact
   value type, including nullability. Rewind the staged output before emitting
   the real argument; none of the probe's operations enter the executable. */
Type emit_c_lowering_probe_value_type(EmitCContext *ctx, Expression *input, Type expected) {
    fpos_t start;
    if (fgetpos(ctx->output, &start))
        fail("could not mark temporary C output");
    int saved_id = ctx->temporary_id, saved_liveness = ctx->this_live;
    Value value = emit_c_lowering_lower(ctx, input, expected);
    if (fflush(ctx->output) || fsetpos(ctx->output, &start))
        fail("could not rewind temporary C output");
    ctx->temporary_id = saved_id;
    ctx->this_live = saved_liveness;
    return emit_c_lowering_nullable(value) ? nullable_type(value.type) : value.type;
}

static Value lower_struct_literal(EmitCContext *ctx, Expression *e, StructType *structure) {
    if (structure->native_opaque)
        fail("opaque C struct '%s' cannot be constructed", structure->name.text);
    Expression *argument = e->arguments;
    if (structure->constructor || structure->managed) {
        const char *slot = emit_c_format("vo_constructed_value_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(structure->type), slot,
                emit_c_struct_default(structure));
        emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, structure->type);
        const char *scope = emit_c_lowering_cleanup_mark(ctx);
        if (structure->constructor) {
            e->direct_call = structure->constructor;
            const char *args = emit_c_lowering_arguments(ctx, NULL, argument, structure->constructor, emit_c_format("&%s", slot));
            fprintf(ctx->output, "    %s(%s);\n", emit_c_function_name(structure->constructor), args);
        } else {
            for (Binding *field = structure->fields; field; field = field->next) {
                if (!argument)
                    fail("too few fields for '%s(...)'", structure->name.text);
                const char *member = emit_c_name("vo_field_", field->name);
                if (field->type == WEAK) {
                    const char *weak = emit_c_lowering_acquire_weak(ctx, argument, field->class_type, field->list_type);
                    fprintf(ctx->output, "    %s.%s = %s;\n", slot, member, weak);
                } else if (field->type == EMBEDDED) {
                    if (!emit_c_is_null(argument)) {
                        if (argument->kind != NEW_OBJECT || argument->list_type != field->list_type ||
                            reference_class(argument->token, argument->list_type) != field->class_type ||
                            argument->arguments)
                            fail("embedded struct field '%s' requires a matching new collection or null", field->name);
                        const char *owner;
                        emit_c_stage_child(ctx, field->class_type, field->list_type, &owner);
                        fprintf(ctx->output, "    %s.%s = %s.object;\n    vo_disarm_owner(&%s);\n",
                                slot, member, owner, owner);
                    }
                } else {
                    Value value = emit_c_lowering_expect(ctx, argument, field->type);
                    fprintf(ctx->output, "    %s.%s = %s;\n", slot, member,
                            emit_c_lowering_storage_code(value, field->type, 1));
                }
                argument = argument->next;
            }
            if (argument)
                fail("too many fields for '%s(...)'", structure->name.text);
        }
        emit_c_lowering_cleanup_to(ctx, scope);
        return (Value){slot, structure->type, NULL, structure->managed};
    }
    const char *values = "";
    for (Binding *field = structure->fields; field; field = field->next) {
        if (!argument)
            fail("too few fields for '%s(...)'", structure->name.text);
        int unsigned_native = structure->native_struct &&
                              emit_c_native_field_unsigned(field->native_field_type);
        Type inferred = unsigned_native ? hint(argument) : INVALID;
        int signed_value = unsigned_native &&
                           (inferred == INTEGER || (!inferred && argument->kind == NEGATE));
        Type expected = signed_value ? INTEGER : field->type;
        Value value = emit_c_lowering_expect(ctx, argument, expected);
        Value stored = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(value, expected, 0), expected});
        const char *code = structure->native_struct &&
                           field->native_field_type >= C_INT &&
                           field->native_field_type <= C_UINTMAX_T ?
                           emit_c_native_field_write(field->native_field_type, stored.code, signed_value) :
                           stored.code;
        if (field->native_field_type == CSTRING)
            code = emit_c_format("(const char *)(%s)", code);
        if (structure->native_struct)
            values = emit_c_format("%s%s.%s = %s", values, *values ? ", " : "",
                                   emit_c_field_name(field), code);
        else
            values = emit_c_format("%s%s%s", values, *values ? ", " : "", code);
        argument = argument->next;
    }
    if (argument)
        fail("too many fields for '%s(...)'", structure->name.text);
    return (Value){emit_c_format("(%s){%s}", emit_c_type(structure->type), *values ? values : "0"),
                   structure->type};
}

static Value lower_cast(EmitCContext *ctx, Expression *e) {
    Class *target_type = require_class(e->token);
    const char *source = "NULL";
    if (!emit_c_is_null(e->left)) {
        Binding *binding = object_binding(e->left);
        if (binding->list_type || !binding->class_type)
            fail("cast source must be a class or interface reference");
        source = emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, 0);
    }
    Value held = emit_c_lowering_temporary(ctx, (Value){source, WEAK});
    emit_c_lowering_track_weak(ctx, held.code);
    const char *target = emit_c_format("vo_cast_target_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", target, held.code);
    const char *matches = emit_c_type_match(ctx->output, &ctx->temporary_id, &ctx->interface_casts, target, target_type);
    if (e->cast_nullable) {
        fprintf(ctx->output, "    if (!%s) { vo_weak_release(%s); %s = NULL; }\n",
                matches, held.code, held.code);
    } else {
        Token name = {NAME, "InvalidCastException", 0, NULL, NULL, NULL, NULL};
        StructType *error = find_struct(name);
        if (!error || !error->exception_type)
            fail("missing built-in InvalidCastException type");
        fprintf(ctx->output, "    if (!%s) %s((%s){0}, %s, %d);\n", matches,
                emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                emit_c_quoted_source_path(e->token.path), e->token.line);
    }
    return held;
}

static Value lower_type_test(EmitCContext *ctx, Expression *e) {
    Class *target_type = require_class(e->token);
    const char *source = "NULL";
    if (!emit_c_is_null(e->left)) {
        Binding *binding = object_binding(e->left);
        if (binding->list_type || !binding->class_type)
            fail("type test source must be a class or interface reference");
        if (binding->type == OBJECT && e->left->kind == VARIABLE)
            source = emit_c_name("vo_v_", binding->name);
        else {
            Value value = emit_c_lowering_lower(ctx, e->left, binding->type);
            source = binding->type == WEAK ? emit_c_lowering_target_code(value) : value.code;
        }
    }
    const char *target = emit_c_format("vo_type_test_target_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    VoObject *%s = (VoObject *)(%s);\n", target, source);
    return (Value){emit_c_type_match(ctx->output, &ctx->temporary_id, &ctx->interface_casts, target, target_type), BOOL};
}

static Value lower_await(EmitCContext *ctx, Expression *e) {
    if (ctx->finally_depth)
        fail("await is not allowed in finally");
    emit_c_note_suspension(ctx, "await");
    Binding *binding = object_binding(e->left);
    if (!binding->class_type || !binding->class_type->task_result || binding->list_type)
        fail("await requires a Task<T>");
    Type result = binding->class_type->task_result;
    const char *weak = emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, 0);
    Value held = emit_c_lowering_temporary(ctx, (Value){weak, WEAK});
    emit_c_lowering_track_weak(ctx, held.code);
    const char *pin = emit_c_format("vo_pin_%d", ++ctx->temporary_id);
    const char *task = emit_c_format("vo_await_%d", ++ctx->temporary_id);
    StructType *error = find_struct((Token){NAME, binding->class_type->isolate ?
                                          "IsolateCancelledException" : "TaskCancelledException"});
    fprintf(ctx->output, "    VoOwner %s_guard;\n    VoTask *%s = NULL;\n"
                         "    VoTask *%s = vo_task_await(vo_weak_target(%s), &%s_guard, &%s, (VoTraceEntry){&vo_function_info, %d});\n"
                         "    if (!%s && %s) %s((%s){0}, %s, %d);\n",
            pin, pin, task, held.code, pin, pin, e->token.line, task, pin,
            emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            emit_c_quoted_source_path(e->token.path), e->token.line);
    if (binding->class_type->isolate) {
        StructType *failure = find_struct((Token){NAME, "IsolateException"});
        fprintf(ctx->output, "    if (%s && %s->failure[0]) {\n"
                             "        %s->observed = 1;\n"
                             "        %s((%s){0}, %s, %d);\n    }\n",
                task, task, task, emit_c_symbol("vo_throw_", failure->name),
                emit_c_type(failure->type), emit_c_quoted_source_path(e->token.path), e->token.line);
    }
    ctx->this_live = 0;
    if (result == VOID)
        return (Value){"(void)0", VOID};
    const char *type = emit_c_type(result);
    const char *data = emit_c_format("(*(%s *)%s->result)", type, task);
    const char *slot = emit_c_format("vo_result_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = {0};\n    if (%s) {\n", type, slot, task);
    if (emit_c_managed_value(result)) {
        StructType *copy_error = find_struct((Token){NAME, "TaskResultCopyException"});
        if (result == NULL_TEXT)
            fprintf(ctx->output, "        %s.present = %s.present;\n", slot, data);
        const char *copy = base_value_type(result) == TEXT ?
            emit_c_format("vo_string_try_clone(&%s, %s)", emit_c_text_slot(slot, result),
                          emit_c_text_slot(data, result)) :
            emit_c_format("%s(&%s, &%s)", emit_c_struct_helper(result, "vo_struct_try_copy_"), slot, data);
        fprintf(ctx->output, "        if (!%s) {\n"
                             "            static %s payload;\n"
                             "            static VoExceptionRecord error = {.permanent = 1, .type = %u,\n"
                             "                .name = \"TaskResultCopyException\", .payload = &payload,\n"
                             "                .path = %s, .line = %d};\n"
                             "            vo_exception_raise_record(&error);\n        }\n",
                copy, emit_c_type(copy_error->type), (unsigned)copy_error->type,
                emit_c_quoted_source_path(e->token.path), e->token.line);
    } else {
        fprintf(ctx->output, "        %s = %s;\n", slot, data);
    }
    fputs("    }\n", ctx->output);
    return emit_c_lowering_owned_result(ctx, (Value){slot, result},
            binding->type == OBJECT ? NULL : emit_c_format("(%s != NULL)", task));
}

Value emit_c_lowering_lower(EmitCContext *ctx, Expression *e, Type expected) {
    const char *text = e->token.text;
    Type result_context = expected;
    expected = base_value_type(expected);
    locate(e->token);
    switch (e->kind) {
    case CAST:
        return lower_cast(ctx, e);
    case TYPE_TEST:
        return lower_type_test(ctx, e);
    case SWITCH_EXPRESSION:
        return emit_c_switch_expression(ctx, e, result_context);
    case LAMBDA:
        return emit_c_lower_lambda(ctx, e, expected, NULL, NULL, NULL);
    case AWAIT:
        return lower_await(ctx, e);
    case INDEX:
        return emit_c_lower_index(ctx, e);
    case METHOD:
        return emit_c_lower_method_expression(ctx, e, result_context);
    case NEW_OBJECT:
        fail("new requires a strong local or embedded field destination");
        break;
    case FIELD: {
        StructType *callable = struct_for_type(base_value_type(expected));
        Binding *receiver = NULL;
        Function *method = callable && callable->callable_type ?
                           resolve_bound_method(e, &receiver) : NULL;
        if (!method) {
            if (e->type_arguments)
                fail("type arguments require a generic method reference or call");
            return emit_c_lower_field(ctx, e);
        }
        if (method->generic_template)
            method = e->type_arguments ? infer_generic_method(e, method, INVALID, 1) :
                                         emit_c_specialize_bound_method(e, method, callable);
        e->callable_target = method;
        e->exact_receiver = emit_c_exact_receiver(e, receiver);
        if (!emit_c_callable_matches_function(callable, method))
            fail("method '%s' does not match callable '%s'",
                 e->token.text, callable->name.text);
        Value target = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, receiver->class_type, 0), WEAK});
        Value value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s){.target = %s, .invoke = %s ? %s : NULL}",
                                               emit_c_type(callable->type), target.code, target.code,
                                               emit_c_register_callable_wrapper(&ctx->callable_wrappers, callable, method)),
                                       callable->type});
        return emit_c_lowering_owned_result(ctx, value, NULL);
    }
    case LITERAL:
        if (emit_c_is_null(e))
            return (Value){"NULL", WEAK};
        if (equal(text, "true") || equal(text, "false"))
            return (Value){equal(text, "true") ? "1" : "0", BOOL};
        if (e->token.kind == CHARACTER)
            return (Value){emit_c_character_literal(text), CHAR4};
        if (e->token.kind == STRING)
            return (Value){emit_c_format("vo_string_literal(%s)", emit_c_quoted_text(text + 1, text + strlen(text) - 1)), TEXT};
        if (e->token.kind == TEMPLATE)
            return emit_c_lower_template(ctx, e);
        errno = 0;
        if (expected == FLOAT32) {
            float number = strtof(text, NULL);
            /* Some CRTs report ERANGE for representable subnormals, and
               possibly for a tiny result rounded up to the minimum normal. */
            if (!isfinite(number) ||
                (errno == ERANGE && (number == 0.0f || number > FLT_MIN || number < -FLT_MIN)))
                fail("float32 literal is out of range");
            return (Value){emit_c_format("%.9ef", (double)number), FLOAT32};
        }
        if (expected == FLOAT || strpbrk(text, ".eE")) {
            double number = strtod(text, NULL);
            if (!isfinite(number) ||
                (errno == ERANGE && (number == 0.0 || number > DBL_MIN || number < -DBL_MIN)))
                fail("float64 literal is out of range");
            return (Value){emit_c_format("%.17e", number), FLOAT};
        } else {
            Type type = is_integer_type(expected) ? expected : INTEGER;
            unsigned long long number = strtoull(text, NULL, 10);
            if (errno == ERANGE || (type != TYPE_UINT64 && number > (uint64_t)emit_c_integer_max(type)))
                fail("%s literal is out of range", type_name(type));
            return (Value){emit_c_format(type == TYPE_UINT64 ? "UINT64_C(%llu)" : "INT64_C(%llu)", number), type};
        }
    case TRANSFER:
        fail("transfer is only supported for a native transfer parameter");
        return (Value){0};
    case VARIABLE: {
        Binding *local = find_local(text);
        if (!local) {
            StructType *callable = struct_for_type(expected);
            if (callable && callable->callable_type) {
                Function *function = emit_c_function_for_callable(e->token, callable);
                if (!function)
                    fail("function '%s' does not match callable '%s'",
                         text, callable->name.text);
                e->callable_target = function;
                return (Value){emit_c_format("(%s){.target = NULL, .invoke = %s}",
                                      emit_c_type(callable->type),
                                      emit_c_register_callable_wrapper(&ctx->callable_wrappers, callable, function)),
                               callable->type};
            }
            fail("unknown variable '%s'", text);
        }
        if (emit_c_lowering_is_struct_this(e) && current_struct->enum_type)
            return emit_c_lowering_read_storage(ctx, current_struct->type, emit_c_lowering_struct_this_code(ctx));
        if (emit_c_lowering_is_struct_this(e))
            fail("struct 'this' cannot escape; use a field or method on it");
        if (local->type == OBJECT)
            fail("strong owner '%s' can only be used for field access", text);
        return emit_c_lowering_read_storage(ctx, local->type, local->exception_value ?
                            emit_c_format("(*%s)", emit_c_name("vo_v_", text)) : emit_c_name("vo_v_", text));
    }
    case CALL: {
        if (is_builtin_net_module(e->token.qualified) &&
            (equal(text, "listen") || equal(text, "connectAsync")))
            fail("%s requires a strong %s local initializer", text,
                 equal(text, "listen") ? "TcpListener" : "TcpStream");
        Binding *callee_binding = e->left && e->left->kind == VARIABLE ?
                                  find_local(e->left->token.text) : NULL;
        StructType *callee_type = struct_for_type(callee_binding ? callee_binding->type :
                                                   e->left ? hint(e->left) : INVALID);
        if (callee_type && callee_type->callable_type)
            return emit_c_lower_callable_call(ctx, e, callee_type, callee_binding);
        if (callee_binding)
            fail("variable '%s' is not callable", callee_binding->name);
        Token constructor = e->left && e->left->kind == VARIABLE ?
                            e->left->token : e->token;
        StructType *structure = e->specialization ? NULL : find_struct(constructor);
        if (structure) {
            require_visible(e->token, structure->exported);
            return lower_struct_literal(ctx, e, structure);
        }
        Function *function = find_function_call(e);
        if (!function)
            function = infer_generic_call(e, result_context, 1);
        if (equal(text, "main") || (!function && !find_function(e->token)))
            fail("unknown callable function '%s'", text);
        if (!function) {
            function = find_function(e->token);
            require_visible(e->token, function->exported);
        }
        if (function->native_result_release.text)
            fail("NativeResource result requires an explicit transfer");
        if (function->builtin_console)
            return emit_c_builtin_console(ctx, e, function);
        if (function->builtin_process)
            return emit_c_builtin_process(ctx, e, function);
        if (function->builtin_file)
            return emit_c_builtin_file(ctx, e, function);
        if (function->external) {
            if (function->external_owned_result)
                fail("owned C pointer result requires a NativeResource constructor");
            function->external_called = 1;
            if (!e->unsafe_context)
                fail("call to external function '%s' requires an unsafe block", text);
            if (e->weak_access)
                fail("external function '%s' must be called directly", text);
            for (Expression *argument = e->arguments; argument; argument = argument->next)
                if (argument->argument_label && !find_local(argument->argument_label))
                    fail("external function '%s' does not accept named arguments", text);
        }
        Value weak_result = function->type == WEAK ? emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        NativeBorrow *borrows = NULL;
        const char *arguments = emit_c_lowering_native_arguments(ctx, e, e->arguments, function, "", &borrows);
        const char *call = emit_c_commit_native_transfer(ctx, e->arguments, function,
            emit_c_format("%s(%s)", emit_c_function_name(function), arguments));
        int owned_outputs = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            owned_outputs |= parameter->native_owned_out;
        if (owned_outputs) {
            /* Capture the exact native result, then own every output BEFORE
               any checked result conversion (including c_borrow dereference). */
            if (function->external_result == VOID) {
                fprintf(ctx->output, "    %s;\n", call);
                call = "(void)0";
            } else {
                const char *raw = emit_c_format("vo_native_raw_result_%d", ++ctx->temporary_id);
                StructType *structure = struct_for_type(function->external_result);
                const char *type = structure ? emit_c_format("struct %s", structure->name.text) :
                                   function->external_result == BOOL ? "_Bool" :
                                   emit_c_type(function->external_result);
                fprintf(ctx->output, "    %s%s%s %s = %s;\n",
                        (function->external_borrowed_result == 2 || function->external_erased_result == 2) ? "const " : "",
                        type, (function->external_borrowed_result || function->external_erased_result) ? " *" : "",
                        raw, call);
                call = raw;
            }
            const char *error = emit_c_acquire_native_outputs(ctx, e->arguments, function, borrows, call);
            fprintf(ctx->output, "    if (%s) { fputs(\"VO4 native owned output aliases an owned handle\\n\", stderr); vo_cleanup_and_exit(); }\n", error);
        }
        Value borrowed_result = {0};
        if (function->external_borrowed_result) {
            /* The provider retains ownership. Copy before borrow copyback or
               argument cleanup: its pointer may refer to a staged argument. */
            Type native = function->external_result;
            const char *pointer = emit_c_format("vo_borrowed_result_%d", ++ctx->temporary_id);
            const char *storage = emit_c_format("vo_borrowed_value_%d", ++ctx->temporary_id);
            StructType *structure = struct_for_type(native);
            const char *pointee = structure ? emit_c_format("struct %s", structure->name.text) :
                                  native == BOOL ? "_Bool" : emit_c_type(native);
            const char *read = emit_c_format("*%s", pointer);
            if (native == CHAR4)
                read = emit_c_format("vo_native_char4_result(%s)", read);
            else if (native >= C_INT && native <= C_UINTMAX_T)
                read = emit_c_native_field_read(native, read);
            else if (native == BOOL)
                read = emit_c_format("!!(%s)", read);
            fprintf(ctx->output, "    %s%s *%s = %s;\n"
                                 "    %s %s = {0};\n"
                                 "    if (%s) { %s.value = %s; %s.present = 1; }\n",
                    function->external_borrowed_result == 2 ? "const " : "", pointee, pointer, call,
                    emit_c_type(function->type), storage, pointer, storage, read, storage);
            borrowed_result = (Value){storage, function->type};
        } else if (function->external_erased_result) {
            /* Object-pointer conversion to void preserves identity; no copy
               or ownership operation is performed. */
        } else if (function->external && function->external_result == CSTRING)
            call = emit_c_format("(const void *)(%s)", call);
        else if (function->external && function->external_result == C_INT)
            call = emit_c_format("vo_native_int_result(%s)", call);
        else if (function->external && function->external_result == C_SIZE_T)
            call = emit_c_format("vo_native_size_result(%s)", call);
        else if (function->external && function->external_result == C_LONG)
            call = emit_c_format("vo_native_long_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_LONG)
            call = emit_c_format("vo_native_ulong_result(%s)", call);
        else if (function->external && function->external_result == C_PTRDIFF_T)
            call = emit_c_format("vo_native_ptrdiff_result(%s)", call);
        else if (function->external && function->external_result == C_INTPTR_T)
            call = emit_c_format("vo_native_intptr_result(%s)", call);
        else if (function->external && function->external_result == C_UINTPTR_T)
            call = emit_c_format("vo_native_uintptr_result(%s)", call);
        else if (function->external && function->external_result == C_CHAR)
            call = emit_c_format("vo_native_char_result(%s)", call);
        else if (function->external && function->external_result == C_SIGNED_CHAR)
            call = emit_c_format("vo_native_schar_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_CHAR)
            call = emit_c_format("vo_native_uchar_result(%s)", call);
        else if (function->external && function->external_result == C_SHORT)
            call = emit_c_format("vo_native_short_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_SHORT)
            call = emit_c_format("vo_native_ushort_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_INT)
            call = emit_c_format("vo_native_uint_result(%s)", call);
        else if (function->external && function->external_result == C_LONG_LONG)
            call = emit_c_format("vo_native_llong_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_LONG_LONG)
            call = emit_c_format("vo_native_ullong_result(%s)", call);
        else if (function->external && function->external_result == C_INTMAX_T)
            call = emit_c_format("vo_native_intmax_result(%s)", call);
        else if (function->external && function->external_result == C_UINTMAX_T)
            call = emit_c_format("vo_native_uintmax_result(%s)", call);
        else if (function->external && function->external_result == CHAR4)
            call = emit_c_format("vo_native_char4_result(%s)", call);
        Value result = {call, function->type};
        if (function->external_borrowed_result) {
            result = borrowed_result;
        } else if (result.type == VOID) {
            fprintf(ctx->output, "    %s;\n", result.code);
            result.code = "(void)0";
        } else if (function->type == WEAK) {
            fprintf(ctx->output, "    %s = %s;\n", weak_result.code, call);
            result = weak_result;
        } else {
            result = emit_c_lowering_temporary(ctx, result);
        }
        StructType *native_result = function->external && !function->external_erased_result ?
                                    struct_for_type(function->external_result) : NULL;
        if (native_result) {
            if (function->external_borrowed_result) {
                fprintf(ctx->output, "    if (%s.present) {\n", result.code);
                emit_c_validate_native_struct(ctx, native_result, emit_c_format("%s.value", result.code));
                fputs("    }\n", ctx->output);
            } else
                emit_c_validate_native_struct(ctx, native_result, result.code);
        }
        if (function->external)
            emit_c_validate_native_borrows(ctx, e->arguments, function, borrows);
        emit_c_lowering_cleanup_to(ctx, boundary);
        ctx->this_live = 0;
        return emit_c_lowering_owned_result(ctx, result, NULL);
    }
    case NEGATE:
    case BINARY:
        return emit_c_lower_operator(ctx, e, expected);
    }
    fail("invalid expression");
    return (Value){NULL, INVALID};
}

