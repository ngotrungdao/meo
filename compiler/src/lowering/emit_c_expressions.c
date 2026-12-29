#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_builtin.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_closure.h"
#include "../codegen/c/emit_c_dispatch.h"
#include "../codegen/c/emit_c_fields.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_methods.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_operators.h"
#include "../codegen/c/emit_c_strings.h"
#include "../codegen/c/emit_c_switch.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"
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
        return (Value){base == TEXT ? "(MeoString){0}" :
                       struct_for_type(base) && !struct_for_type(base)->enum_type ?
                       emit_c_format("(%s){0}", emit_c_type(base)) : "0", base, "0"};
    Value value = emit_c_lowering_lower(ctx, e, type);
    require_value_type(type, value.type, emit_c_lowering_nullable(value));
    return value;
}

static Value lower_struct_literal(EmitCContext *ctx, Expression *e, StructType *structure) {
    require_constructible(structure);
    Expression *argument = e->arguments;
    if (!structure->constructor)
        require_positional_arguments(e);
    if (structure->native_array_fields) {
        require_field_argument(structure, structure->fields, argument);
        return (Value){emit_c_format("(%s){0}", emit_c_type(structure->type)), structure->type};
    }
    if (structure->constructor || structure->managed) {
        const char *slot = emit_c_format("meo_constructed_value_%d", ++ctx->temporary_id);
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
                require_field_argument(structure, field, argument);
                const char *member = emit_c_name("meo_field_", field->name);
                if (field->type == WEAK) {
                    const char *weak = emit_c_lowering_acquire_weak(ctx, argument, field->class_type, field->list_type);
                    fprintf(ctx->output, "    %s.%s = %s;\n", slot, member, weak);
                } else if (field->type == EMBEDDED) {
                    if (!emit_c_is_null(argument)) {
                        if (!matches_embedded_constructor(argument, field->class_type, field->list_type) ||
                            argument->arguments)
                            fail("embedded struct field '%s' requires a matching new collection or null", field->name);
                        const char *owner;
                        emit_c_stage_child(ctx, field->class_type, field->list_type, &owner);
                        fprintf(ctx->output, "    %s.%s = %s.object;\n    meo_disarm_owner(&%s);\n",
                                slot, member, owner, owner);
                    }
                } else {
                    Value value = emit_c_lowering_expect(ctx, argument, field->type);
                    fprintf(ctx->output, "    %s.%s = %s;\n", slot, member,
                            emit_c_lowering_storage_code(value, field->type, 1));
                }
                argument = argument->next;
            }
            require_field_argument(structure, NULL, argument);
        }
        emit_c_lowering_cleanup_to(ctx, scope);
        return (Value){slot, structure->type, NULL, structure->managed};
    }
    const char *values = "";
    for (Binding *field = structure->fields; field; field = field->next) {
        require_field_argument(structure, field, argument);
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
    require_field_argument(structure, NULL, argument);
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
    const char *target = emit_c_format("meo_cast_target_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    MeoObject *%s = meo_weak_target(%s);\n", target, held.code);
    const char *matches = emit_c_type_match(ctx->output, &ctx->temporary_id, &ctx->interface_casts, target, target_type);
    if (e->cast_nullable) {
        fprintf(ctx->output, "    if (!%s) { meo_weak_release(%s); %s = NULL; }\n",
                matches, held.code, held.code);
    } else {
        Token name = {NAME, "InvalidCastException", 0, NULL, NULL, NULL, NULL};
        StructType *error = find_struct(name);
        if (!error || !error->exception_type)
            fail("missing built-in InvalidCastException type");
        fprintf(ctx->output, "    if (!%s) %s((%s){0}, %s, %d);\n", matches,
                emit_c_symbol("meo_throw_", error->name), emit_c_type(error->type),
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
            source = emit_c_name("meo_v_", binding->name);
        else {
            Value value = emit_c_lowering_lower(ctx, e->left, binding->type);
            source = binding->type == WEAK ? emit_c_lowering_target_code(value) : value.code;
        }
    }
    const char *target = emit_c_format("meo_type_test_target_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    MeoObject *%s = (MeoObject *)(%s);\n", target, source);
    return (Value){emit_c_type_match(ctx->output, &ctx->temporary_id, &ctx->interface_casts, target, target_type), BOOL};
}

static Value lower_await(EmitCContext *ctx, Expression *e) {
    emit_c_note_suspension(ctx, "await");
    Binding *binding = object_binding(e->left);
    if (!binding->class_type || !binding->class_type->task_result || binding->list_type)
        fail("await requires a Task<T>");
    Type result = binding->class_type->task_result;
    const char *weak = emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, 0);
    Value held = emit_c_lowering_temporary(ctx, (Value){weak, WEAK});
    emit_c_lowering_track_weak(ctx, held.code);
    const char *pin = emit_c_format("meo_pin_%d", ++ctx->temporary_id);
    const char *task = emit_c_format("meo_await_%d", ++ctx->temporary_id);
    StructType *error = find_struct((Token){NAME, binding->class_type->isolate ?
                                          "IsolateCancelledException" : "TaskCancelledException"});
    fprintf(ctx->output, "    MeoOwner %s_guard;\n    MeoTask *%s = NULL;\n"
                         "    MeoTask *%s = meo_task_await(meo_weak_target(%s), &%s_guard, &%s, (MeoTraceEntry){&meo_function_info, %d});\n"
                         "    if (!%s && %s) %s((%s){0}, %s, %d);\n",
            pin, pin, task, held.code, pin, pin, e->token.line, task, pin,
            emit_c_symbol("meo_throw_", error->name), emit_c_type(error->type),
            emit_c_quoted_source_path(e->token.path), e->token.line);
    if (binding->class_type->isolate) {
        StructType *failure = find_struct((Token){NAME, "IsolateException"});
        fprintf(ctx->output, "    if (%s && %s->failure[0]) {\n"
                             "        %s->observed = 1;\n"
                             "        %s((%s){0}, %s, %d);\n    }\n",
                task, task, task, emit_c_symbol("meo_throw_", failure->name),
                emit_c_type(failure->type), emit_c_quoted_source_path(e->token.path), e->token.line);
    }
    flow_invalidate_receiver();
    if (result == VOID)
        return (Value){"(void)0", VOID};
    const char *type = emit_c_type(result);
    const char *data = emit_c_format("(*(%s *)%s->result)", type, task);
    const char *slot = emit_c_format("meo_result_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = {0};\n    if (%s) {\n", type, slot, task);
    if (emit_c_managed_value(result)) {
        StructType *copy_error = find_struct((Token){NAME, "TaskResultCopyException"});
        if (result == NULL_TEXT)
            fprintf(ctx->output, "        %s.present = %s.present;\n", slot, data);
        const char *copy = base_value_type(result) == TEXT ?
            emit_c_format("meo_string_try_clone(&%s, %s)", emit_c_text_slot(slot, result),
                          emit_c_text_slot(data, result)) :
            emit_c_format("%s(&%s, &%s)", emit_c_struct_helper(result, "meo_struct_try_copy_"), slot, data);
        fprintf(ctx->output, "        if (!%s) {\n"
                             "            static %s payload;\n"
                             "            static MeoExceptionRecord error = {.permanent = 1, .type = %u,\n"
                             "                .name = \"TaskResultCopyException\", .payload = &payload,\n"
                             "                .path = %s, .line = %d};\n"
                             "            meo_exception_raise_record(&error);\n        }\n",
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
        return emit_c_lower_method_expression(ctx, e);
    case NEW_OBJECT:
        fail("new requires a strong local or embedded field destination");
        break;
    case FIELD: {
        StructType *callable = struct_for_type(base_value_type(expected));
        Binding *receiver = NULL;
        Function *method = callable && callable->callable_type ?
                           resolve_callable_reference(e, callable, &receiver) : NULL;
        if (!method) {
            if (e->type_arguments)
                fail("type arguments require a generic method reference or call");
            return emit_c_lower_field(ctx, e);
        }
        e->exact_receiver = receiver && emit_c_exact_receiver(e, receiver);
        if (method->static_method)
            return (Value){emit_c_format("(%s){.target = NULL, .invoke = %s}", emit_c_type(callable->type),
                                         emit_c_register_callable_wrapper(ctx, callable, method)),
                           callable->type};
        Value target = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, receiver->class_type, 0), WEAK});
        Value value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s){.target = %s, .invoke = %s ? %s : NULL}",
                                               emit_c_type(callable->type), target.code, target.code,
                                               emit_c_register_callable_wrapper(ctx, callable, method)),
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
            return (Value){emit_c_format("meo_string_literal(%s)", emit_c_quoted_text(text + 1, text + strlen(text) - 1)), TEXT};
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
                Function *function = resolve_callable_reference(e, callable, NULL);
                return (Value){emit_c_format("(%s){.target = NULL, .invoke = %s}",
                                      emit_c_type(callable->type),
                                      emit_c_register_callable_wrapper(ctx, callable, function)),
                               callable->type};
            }
            require_variable(local, text);
        }
        if (emit_c_lowering_is_struct_this(e) && meo_context->current_struct->enum_type)
            return emit_c_lowering_read_storage(ctx, meo_context->current_struct->type, emit_c_lowering_struct_this_code(ctx));
        require_value_binding(local);
        Value read = emit_c_lowering_read_storage(ctx, local->type, local->exception_value ?
                            emit_c_format("(*%s)", emit_c_name("meo_v_", text)) : emit_c_name("meo_v_", text));
        read.known_present = flow_present(local);
        return read;
    }
    case CALL: {
        if (e->final_read && e->specialization && e->specialization->constant) {
            Function *f = e->specialization;
            FinalValue *v = f->constant;
            if (v->literal && v->literal->kind == LITERAL && !has_nullable_storage(f->type))
                return emit_c_lowering_lower(ctx, v->literal, f->type);
            if (f->type == BOOL) return (Value){v->bits ? "1" : "0", BOOL};
            if (f->type == FLOAT32) return (Value){emit_c_format("%.9ef", v->real), FLOAT32};
            if (f->type == FLOAT) return (Value){emit_c_format("%.17e", v->real), FLOAT};
            if (is_integer_type(f->type)) {
                if (f->type == TYPE_UINT64)
                    return (Value){emit_c_format("UINT64_C(%llu)", (unsigned long long)v->bits), f->type};
                if ((int64_t)v->bits == INT64_MIN) return (Value){"INT64_MIN", f->type};
                return (Value){emit_c_format("INT64_C(%lld)", (long long)v->bits), f->type};
            }
        }
        ReadyOp *factory = ready_operation(token_module(e->token), RT_NONE, text);
        if (factory)
            fail("%s requires a strong %s local initializer", text, runtime_traits(factory->creates).name);
        Binding *callee_binding = e->left && e->left->kind == VARIABLE ?
                                  find_local(e->left->token.text) : NULL;
        StructType *callee_type = struct_for_type(callee_binding ? callee_binding->type :
                                                   e->left ? hint(e->left) : INVALID);
        if (callee_type && callee_type->callable_type)
            return emit_c_lower_callable_call(ctx, e, callee_type, callee_binding);
        require_callable_local(callee_binding);
        Token constructor = e->left && e->left->kind == VARIABLE ?
                            e->left->token : e->token;
        StructType *structure = e->specialization ? NULL : find_struct(constructor);
        if (structure) {
            require_visible(e->token, structure->exported);
            return lower_struct_literal(ctx, e, structure);
        }
        Function *function = require_function_target(e, find_function_call(e));
        if (function->native_result_release.text)
            fail("NativeResource result requires an explicit transfer");
        if (function->external) {
            if (function->external_owned_result)
                fail("owned C pointer result requires a NativeResource constructor");
            validate_external_call(e);
            function->external_called = 1;
            if (reply_provider(function))
                return emit_c_lower_reply(ctx, e, function);
        }
        /* The output survives argument cleanup. Scratch and temporary inputs
           are above the mark and unwind together on every exit. */
        Value output = {0};
        if (string_sink_result(function))
            output = emit_c_lowering_text_temporary(ctx, "(MeoString){0}", NULL);
        Value weak_result = function->type == WEAK ? emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        NativeBorrow *borrows = NULL;
        const char *arguments = emit_c_lowering_native_arguments(ctx, e, e->arguments, function, "", &borrows, NULL);
        if (string_sink_result(function)) {
            Value scratch = emit_c_lowering_text_temporary(ctx, "(MeoString){0}", NULL);
            int id = ++ctx->temporary_id;
            fprintf(ctx->output,
                    "    MeoSinkState meo_state_%d = {&%s, &%s, 0};\n"
                    "    const struct meo_string_sink meo_sink_%d = meo_sink_open(&meo_state_%d);\n"
                    "    %s(&meo_sink_%d%s%s);\n"
                    "    meo_sink_finish(&meo_state_%d);\n",
                    id, output.code, scratch.code, id, id, emit_c_function_name(function),
                    id, *arguments ? ", " : "", arguments, id);
            emit_c_lowering_cleanup_to(ctx, boundary);
            flow_invalidate_receiver();
            return output;
        }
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
                const char *raw = emit_c_format("meo_native_raw_result_%d", ++ctx->temporary_id);
                StructType *structure = struct_for_type(function->external_result);
                const char *type = structure ? emit_c_native_record(structure) :
                                   function->external_result == BOOL ? "_Bool" :
                                   emit_c_type(function->external_result);
                fprintf(ctx->output, "    %s%s%s %s = %s;\n",
                        (function->external_borrowed_result == 2 || function->external_erased_result == 2) ? "const " : "",
                        type, (function->external_borrowed_result || function->external_erased_result) ? " *" : "",
                        raw, call);
                call = raw;
            }
            const char *error = emit_c_acquire_native_outputs(ctx, e->arguments, function, borrows, call);
            fprintf(ctx->output, "    if (%s) { fputs(\"MEO native owned output aliases an owned handle\\n\", stderr); meo_cleanup_and_exit(); }\n", error);
        }
        Value borrowed_result = {0};
        if (function->external_borrowed_result) {
            /* The provider retains ownership. Copy before borrow copyback or
               argument cleanup: its pointer may refer to a staged argument. */
            Type native = function->external_result;
            const char *pointer = emit_c_format("meo_borrowed_result_%d", ++ctx->temporary_id);
            const char *storage = emit_c_format("meo_borrowed_value_%d", ++ctx->temporary_id);
            StructType *structure = struct_for_type(native);
            const char *pointee = structure ? emit_c_native_record(structure) :
                                  native == BOOL ? "_Bool" : emit_c_type(native);
            const char *read = emit_c_format("*%s", pointer);
            if (native == CHAR4)
                read = emit_c_format("meo_native_char4_result(%s)", read);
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
            call = emit_c_format("meo_native_int_result(%s)", call);
        else if (function->external && function->external_result == C_SIZE_T)
            call = emit_c_format("meo_native_size_result(%s)", call);
        else if (function->external && function->external_result == C_LONG)
            call = emit_c_format("meo_native_long_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_LONG)
            call = emit_c_format("meo_native_ulong_result(%s)", call);
        else if (function->external && function->external_result == C_PTRDIFF_T)
            call = emit_c_format("meo_native_ptrdiff_result(%s)", call);
        else if (function->external && function->external_result == C_INTPTR_T)
            call = emit_c_format("meo_native_intptr_result(%s)", call);
        else if (function->external && function->external_result == C_UINTPTR_T)
            call = emit_c_format("meo_native_uintptr_result(%s)", call);
        else if (function->external && function->external_result == C_CHAR)
            call = emit_c_format("meo_native_char_result(%s)", call);
        else if (function->external && function->external_result == C_SIGNED_CHAR)
            call = emit_c_format("meo_native_schar_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_CHAR)
            call = emit_c_format("meo_native_uchar_result(%s)", call);
        else if (function->external && function->external_result == C_SHORT)
            call = emit_c_format("meo_native_short_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_SHORT)
            call = emit_c_format("meo_native_ushort_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_INT)
            call = emit_c_format("meo_native_uint_result(%s)", call);
        else if (function->external && function->external_result == C_LONG_LONG)
            call = emit_c_format("meo_native_llong_result(%s)", call);
        else if (function->external && function->external_result == C_UNSIGNED_LONG_LONG)
            call = emit_c_format("meo_native_ullong_result(%s)", call);
        else if (function->external && function->external_result == C_INTMAX_T)
            call = emit_c_format("meo_native_intmax_result(%s)", call);
        else if (function->external && function->external_result == C_UINTMAX_T)
            call = emit_c_format("meo_native_uintmax_result(%s)", call);
        else if (function->external && function->external_result == CHAR4)
            call = emit_c_format("meo_native_char4_result(%s)", call);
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
        flow_invalidate_receiver();
        return emit_c_lowering_owned_result(ctx, result, NULL);
    }
    case LOGICAL_NOT: {
        Value operand = emit_c_lowering_expect(ctx, e->left, BOOL);
        return (Value){emit_c_format("(!(%s))", operand.code), BOOL};
    }
    case NEGATE:
    case BINARY:
        return emit_c_lower_operator(ctx, e, expected);
    }
    fail("invalid expression");
    return (Value){NULL, INVALID};
}

