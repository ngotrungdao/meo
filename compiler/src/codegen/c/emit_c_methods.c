#include "emit_c_methods.h"
#include "emit_c_builtin.h"
#include "emit_c_callable.h"
#include "emit_c_closure.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_strings.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include <string.h>

static Value lower_struct_method(EmitCContext *ctx, Expression *e, StructType *structure, Type expected) {
    Function *method = resolve_struct_method(e, structure);
    if (method->generic_template)
        method = infer_generic_method(e, method, expected, 1);
    if (emit_c_lowering_is_struct_this(e->left) && ctx->current_function == current_struct->constructor)
        fail("constructor 'this' cannot call instance methods");
    Value weak_result = method->type == WEAK ? emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *receiver;
    if (method->mutates_receiver) {
        const char *place = emit_c_lowering_struct_place(ctx, e->left, 1);
        receiver = emit_c_format("vo_struct_address_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s *%s = &%s;\n", emit_c_type(structure->type), receiver, place);
    } else {
        Value snapshot = emit_c_lowering_is_struct_this(e->left) ? emit_c_lowering_read_storage(ctx, structure->type, emit_c_lowering_struct_this_code(ctx)) :
                         emit_c_lowering_expect(ctx, e->left, structure->type);
        receiver = emit_c_lowering_temporary(ctx, snapshot).code;
    }
    const char *arguments = emit_c_lowering_arguments(ctx, e, e->arguments, method, receiver);
    const char *call = emit_c_format("%s(%s)", emit_c_function_name(method), arguments);
    if (method->type == VOID) {
        fprintf(ctx->output, "    %s;\n", call);
        emit_c_lowering_cleanup_to(ctx, scope);
        return (Value){"(void)0", VOID};
    }
    Value result;
    if (method->type == WEAK) {
        fprintf(ctx->output, "    %s = %s;\n", weak_result.code, call);
        result = weak_result;
    } else {
        result = emit_c_lowering_temporary(ctx, (Value){call, method->type});
    }
    emit_c_lowering_cleanup_to(ctx, scope);
    return emit_c_lowering_owned_result(ctx, result, NULL);
}

static Value lower_enum_static_method(EmitCContext *ctx, Expression *e, StructType *enumeration) {
    Function *method = resolve_enum_static_method(e, enumeration);
    if (method) {
        Value weak_result = method->type == WEAK ? emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *arguments = emit_c_lowering_arguments(ctx, e, e->arguments, method, "");
        const char *call = emit_c_format("%s(%s)", emit_c_function_name(method), arguments);
        Value result = {call, method->type};
        if (method->type == VOID) {
            fprintf(ctx->output, "    %s;\n", call);
            result.code = "(void)0";
        } else if (method->type == WEAK) {
            fprintf(ctx->output, "    %s = %s;\n", weak_result.code, call);
            result = weak_result;
        } else {
            result = emit_c_lowering_temporary(ctx, result);
        }
        emit_c_lowering_cleanup_to(ctx, boundary);
        return emit_c_lowering_owned_result(ctx, result, NULL);
    }

    if (equal(e->token.text, "count")) {
        if (e->arguments)
            fail("enum count expects no arguments");
        unsigned count = 0;
        for (EnumMember *member = enumeration->enum_members; member; member = member->next)
            count++;
        return (Value){emit_c_format("INT64_C(%u)", count), INTEGER};
    }

    if (!equal(e->token.text, "fromInt64") && !equal(e->token.text, "tryFromInt64"))
        fail("enum '%s' has no static method '%s'", enumeration->name.text, e->token.text);
    if (!e->arguments || e->arguments->next || e->arguments->argument_label)
        fail("enum conversion expects one positional int64 argument");

    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
    const char *valid = emit_c_enum_valid_expression(enumeration, source.code);
    if (equal(e->token.text, "fromInt64")) {
        Token error_name = {NAME, "EnumConversionError", 0, NULL, NULL, NULL, NULL};
        StructType *error = find_struct(error_name);
        if (!error || !error->exception_type)
            fail("missing built-in EnumConversionError type");
        fprintf(ctx->output, "    if (!(%s)) %s((%s){0}, %s, %d);\n",
                valid, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                emit_c_quoted_source_path(e->token.path), e->token.line);
        Value result = emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("(%s)(%s)", emit_c_type(enumeration->type), source.code), enumeration->type
        });
        emit_c_lowering_cleanup_to(ctx, boundary);
        return result;
    }

    Type nullable_enum = nullable_type(enumeration->type);
    const char *slot = emit_c_format("vo_enum_conversion_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = {%s, (%s)(%s)};\n",
            emit_c_type(nullable_enum), slot, valid, emit_c_type(enumeration->type), source.code);
    Value result = emit_c_unpack_storage((Value){slot, nullable_enum}, NULL);
    emit_c_lowering_cleanup_to(ctx, boundary);
    return result;
}

static Value lower_class_static_method(EmitCContext *ctx, Expression *e, Class *class_type, Type expected) {
    Function *method = resolve_static_method(e, class_type);
    if (method->native_result_release.text)
        fail("NativeResource result requires an explicit transfer");
    if (method->generic_template)
        method = infer_generic_method(e, method, expected, 1);
    Value weak_result = method->type == WEAK ? emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments = emit_c_lowering_arguments(ctx, e, e->arguments, method, "");
    const char *call = emit_c_format("%s(%s)", emit_c_function_name(method), arguments);
    Value result = {call, method->type};
    if (method->type == VOID) {
        fprintf(ctx->output, "    %s;\n", call);
        result.code = "(void)0";
    } else if (method->type == WEAK) {
        fprintf(ctx->output, "    %s = %s;\n", weak_result.code, call);
        result = weak_result;
    } else {
        result = emit_c_lowering_temporary(ctx, result);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
    return emit_c_lowering_owned_result(ctx, result, NULL);
}

static Value lower_method(EmitCContext *ctx, Expression *e, Binding *receiver, Type expected) {
    Function *method = resolve_method(e, receiver);
    if (method->native_result_release.text)
        fail("NativeResource result requires an explicit transfer");
    e->exact_receiver = emit_c_exact_receiver(e, receiver);
    if (method->generic_template)
        method = infer_generic_method(e, method, expected, 1);
    const char *result = NULL, *present = NULL;
    if (method->type != VOID) {
        result = emit_c_format("vo_method_result_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s %s = {0};\n", emit_c_type(method->type), result);
        if (method->type == WEAK)
            emit_c_lowering_track_weak(ctx, result);
        if (e->weak_access && method->type != WEAK) {
            present = emit_c_format("vo_method_present_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        }
    }
    const char *outer = emit_c_lowering_cleanup_mark(ctx);
    const char *handle = emit_c_lowering_acquire_weak(ctx, e->left, receiver->class_type, 0);
    Value held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK});
    emit_c_lowering_track_weak(ctx, held.code);
    if (e->weak_access)
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held.code);
    const char *argument_scope = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments = emit_c_lowering_arguments(ctx, e, e->arguments, method, held.code);
    if (e->weak_access)
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held.code);
    if (present)
        fprintf(ctx->output, "    %s = 1;\n", present);
    if (result)
        fprintf(ctx->output, "    %s = ", result);
    else
        fputs("    ", ctx->output);
    fprintf(ctx->output, "%s(%s);\n",
            method->virtual_root ? emit_c_dispatch_name(method->virtual_root) : emit_c_function_name(method),
            arguments);
    if (e->weak_access)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, argument_scope);
    if (e->weak_access)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, outer);
    ctx->this_live = 0;
    return emit_c_lowering_owned_result(ctx, (Value){result ? result : "(void)0", method->type}, present);
}

Value emit_c_lower_index(EmitCContext *ctx, Expression *e) {
    Binding *binding = resolve_list_receiver(e);
    if (binding->list_type >= LIST_NATIVE_BUFFER && binding->list_type < LIST_VALUE_BASE)
        return emit_c_builtin_receiver(ctx, e, binding);
    return emit_c_lowering_collection_operation(ctx, e, binding);
}

static void channel_copy(FILE *out, Type type, const char *dst, const char *src, int id) {
    if (emit_c_managed_struct(type)) {
        fprintf(out, "    if (!%s(&%s, &%s)) vo_string_failure();\n",
                emit_c_struct_helper(type, "vo_struct_try_copy_"), dst, src);
    } else if (base_value_type(type) == TEXT) {
        fprintf(out, "    VoString vo_msg_text_%d = vo_string_copy(%s);\n"
                     "    vo_string_replace(&%s, vo_msg_text_%d);\n",
                id, emit_c_text_slot(src, type), emit_c_text_slot(dst, type), id);
        if (type == NULL_TEXT)
            fprintf(out, "    %s.present = %s.present;\n", dst, src);
    } else {
        fprintf(out, "    %s = %s;\n", dst, src);
    }
}

static Value lower_channel(EmitCContext *ctx, Expression *e, Binding *local, StructType *endpoint) {
    const char *method = e->token.text;
    const char *slot = emit_c_name("vo_v_", local->name);
    Type status = find_struct((Token){NAME, "ChannelStatus"})->type;
    if (e->type_arguments || e->weak_access)
        fail("channel operations require an ordinary method call");
    if (!endpoint) {
        if (local->type != OBJECT || e->arguments)
            fail("channel owner operations require a strong local and no arguments");
        if (equal(method, "close"))
            return emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_channel_close(%s)", slot), status});
        if (!equal(method, "sender") && !equal(method, "receiver"))
            fail("Channel<T> supports sender(), receiver() and close()");
        Type type = hint(e);
        return (Value){emit_c_format("(%s){%s->token}", emit_c_type(type), slot), type};
    }
    int send = endpoint->sender;
    int block = equal(method, send ? "send" : "receive");
    if (!block && !equal(method, send ? "trySend" : "tryReceive"))
        fail("invalid operation '%s' for %s endpoint", method, send ? "sender" : "receiver");
    if (block && ctx->finally_depth)
        fail("blocking channel operations are not allowed in finally");
    if (block) emit_c_note_suspension(ctx, method);
    Expression *arg = e->arguments;
    if (!arg || arg->next || arg->argument_label)
        fail("%s requires one positional argument", method);
    Type type = endpoint->endpoint_message;
    const char *ctype = emit_c_type(type);
    int id = ++ctx->temporary_id;
    const char *op = emit_c_format("vo_channel_op_%d", id);
    const char *data = emit_c_format("(*(%s *)(void *)(%s.message + 1))", ctype, op);
    const char *value;
    if (send) {
        Value source = emit_c_lowering_expect(ctx, arg, type);
        value = emit_c_format("vo_channel_input_%d", id);
        fprintf(ctx->output, "    %s %s = %s;\n", ctype, value,
                emit_c_lowering_storage_code(source, type, 0));
    } else {
        Binding *destination = arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
        if (!destination || destination->type != type || destination->exception_value ||
            equal(destination->name, "this"))
            fail("receive requires a mutable local of the exact message type");
        value = emit_c_name("vo_v_", destination->name);
    }
    fprintf(ctx->output, "    VoChannelOp %s = {0};\n    VoOwner %s_guard;\n"
                         "    vo_track_value(&%s_guard, &%s, vo_channel_cleanup, NULL);\n", op, op, op, op);
    if (send) {
        const char *drop = type == TEXT ? "vo_list_drop_text" : type == NULL_TEXT ? "vo_list_drop_maybe_text" :
                           emit_c_managed_struct(type) ? emit_c_struct_helper(type, "vo_struct_drop_") : "NULL";
        fprintf(ctx->output, "    vo_message_start(&%s, sizeof(%s), %s);\n", op, ctype, drop);
        channel_copy(ctx->output, type, data, value, id);
        fprintf(ctx->output, "    vo_message_finish(&%s);\n", op);
        if (base_value_type(type) == TEXT)
            fprintf(ctx->output, "    %s.message->bytes = %s.length;\n", op, emit_c_text_slot(data, type));
    }
    Value result = emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("vo_channel_run(&%s, %s.token, %d, %d)", op, slot, send, block), status});
    if (!send) {
        fprintf(ctx->output, "    if (%s == VO_RECEIVED) {\n", result.code);
        channel_copy(ctx->output, type, value, data, id);
        fputs("    }\n", ctx->output);
    }
    fputs("    vo_release_owner();\n", ctx->output);
    if (block)
        ctx->this_live = 0;
    return result;
}

Value emit_c_lower_method_expression(EmitCContext *ctx, Expression *e, Type result_context) {
    if (e->left->kind == VARIABLE) {
        Binding *local = find_local(e->left->token.text);
        StructType *endpoint = local ? struct_for_type(local->type) : NULL;
        if (endpoint && endpoint->endpoint_message)
            return lower_channel(ctx, e, local, endpoint);
        if (local && local->class_type && local->class_type->channel_message)
            return lower_channel(ctx, e, local, NULL);
    }
    if (equal(e->token.text, "create") && e->left->kind == FIELD) {
        Binding *field = resolve_field(e->left);
        if (field->callable_signature) {
            if (e->type_arguments)
                fail("method '%s' is not generic", e->token.text);
            return emit_c_lower_embedded_closure_create(ctx, e, field);
        }
    }
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        Class *class_type = find_class(e->left->token);
        if (class_type)
            return lower_class_static_method(ctx, e, class_type, result_context);
        StructType *enumeration = find_struct(e->left->token);
        if (enumeration && enumeration->enum_type) {
            if (e->type_arguments)
                fail("method '%s' is not generic", e->token.text);
            return lower_enum_static_method(ctx, e, enumeration);
        }
    }
    Type receiver_type = hint(e->left);
    if (is_native_pointer(receiver_type)) {
        if (equal(e->token.text, "copyToBuffer") || equal(e->token.text, "copyFromBuffer")) {
            int write = equal(e->token.text, "copyFromBuffer");
            if (e->type_arguments || e->weak_access)
                fail("%s.%s requires an ordinary method call", type_name(receiver_type), e->token.text);
            if (!e->unsafe_context)
                fail("%s.%s requires an unsafe block", type_name(receiver_type), e->token.text);
            if (write && receiver_type != NATIVE_PTR)
                fail("NativeConstPtr cannot copy into native memory");
            Expression *arg = e->arguments;
            Expression *args[5];
            for (int i = 0; i < 5; ++i) {
                if (!arg || arg->argument_label)
                    fail("%s expects buffer, buffer offset, native offset, native bound, and count", e->token.text);
                args[i] = arg;
                arg = arg->next;
            }
            if (arg)
                fail("%s expects buffer, buffer offset, native offset, native bound, and count", e->token.text);
            Binding *buffer = args[0]->kind == VARIABLE ? find_local(args[0]->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("%s requires a strong NativeBuffer local", e->token.text);
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            Value pointer = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, receiver_type));
            Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, args[1], INTEGER));
            Value native_offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, args[2], INTEGER));
            Value bound = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, args[3], INTEGER));
            Value count = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, args[4], INTEGER));
            fprintf(ctx->output, "    vo_native_pointer_copy_%s(%s, %s, %s, %s, %s, %s);\n",
                    write ? "from_buffer" : "to_buffer", pointer.code,
                    emit_c_name("vo_v_", buffer->name), offset.code, native_offset.code, bound.code, count.code);
            emit_c_lowering_cleanup_to(ctx, boundary);
            ctx->this_live = 0;
            return (Value){"(void)0", VOID};
        }
        if (e->type_arguments || e->weak_access || !equal(e->token.text, "copyUtf8Z"))
            fail("%s supports only copyUtf8Z()", type_name(receiver_type));
        if (!e->unsafe_context)
            fail("%s.copyUtf8Z requires an unsafe block", type_name(receiver_type));
        if (!e->arguments || e->arguments->next || e->arguments->argument_label)
            fail("%s.copyUtf8Z expects one positional bound", type_name(receiver_type));
        Value pointer = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, receiver_type));
        Value bound = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
        const char *result = emit_c_format("vo_native_string_result_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoNativeStringResult %s = vo_native_pointer_copy_utf8z(%s, %s);\n",
                result, pointer.code, bound.code);
        Token module_name = e->token;
        module_name.text = "native";
        Module *module = module_builtin(module_name);
        Token error_name = {NAME, "NativeStringError", 0, NULL, NULL, module};
        StructType *error = find_struct(error_name);
        if (!error || !error->exception_type)
            fail("missing built-in NativeStringError type");
        fprintf(ctx->output, "    if (%s.reason) %s((%s){vo_string_literal(%s.reason), %s.offset}, %s, %d);\n",
                result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                result, result, emit_c_quoted_source_path(e->token.path), e->token.line);
        ctx->this_live = 0;
        return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), NULL);
    }
    if (receiver_type == TEXT) {
        if (e->type_arguments)
            fail("method '%s' is not generic", e->token.text);
        return emit_c_lower_string_method(ctx, e);
    }
    if ((is_integer_type(receiver_type) || receiver_type == CHAR4 || receiver_type == FLOAT || receiver_type == FLOAT32 ||
         receiver_type == BOOL || receiver_type == INVALID) &&
        (equal(e->token.text, "toFloat64") || equal(e->token.text, "toFloat32") ||
         equal(e->token.text, "tryToFloat32") || integer_conversion_target(e->token.text) ||
         equal(e->token.text, "toString"))) {
        if (e->type_arguments)
            fail("method '%s' is not generic", e->token.text);
        if (e->weak_access || e->arguments)
            fail("numeric conversion '%s' uses '.' and takes no arguments", e->token.text);
        if (equal(e->token.text, "toString")) {
            Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_lower(ctx, e->left, INVALID));
            if (emit_c_lowering_nullable(receiver) || (!is_integer_type(receiver.type) && receiver.type != CHAR4 &&
                                       receiver.type != FLOAT && receiver.type != FLOAT32 && receiver.type != BOOL))
                fail("toString requires a non-null numeric, bool, or char4 value");
            Value result = emit_c_lowering_text_temporary(ctx, "(VoString){0}", NULL);
            if (receiver.type == CHAR4)
                fprintf(ctx->output, "    vo_string_append_char4(&%s, %s);\n", result.code, receiver.code);
            else if (receiver.type == TYPE_UINT64)
                fprintf(ctx->output, "    vo_string_append_uint(&%s, %s);\n", result.code, receiver.code);
            else if (is_integer_type(receiver.type))
                fprintf(ctx->output, "    vo_string_append_int(&%s, %s);\n", result.code, receiver.code);
            else if (receiver.type == BOOL)
                fprintf(ctx->output, "    vo_string_append(&%s, vo_string_literal(%s ? \"true\" : \"false\"));\n",
                        result.code, receiver.code);
            else
                fprintf(ctx->output, "    vo_string_append_float(&%s, %s, %d);\n", result.code,
                        receiver.code, receiver.type == FLOAT32 ? 9 : 17);
            return result;
        }
        Type target = integer_conversion_target(e->token.text);
        if (target) {
            Type source = receiver_type;
            if (source == INVALID)
                source = has_fractional_literal(e->left) ? FLOAT : INTEGER;
            if (!is_integer_type(source) && source != CHAR4 && source != FLOAT && source != FLOAT32)
                fail("integer conversion requires a numeric value");
            Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, source));
            const char *present = emit_c_format("vo_conversion_present_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    uint8_t %s = 1;\n", present);
            if (target == CHAR4) {
                const char *code = source == TYPE_UINT64 ?
                    emit_c_format("vo_char4_try_from_uint64(%s, &%s)", receiver.code, present) :
                    is_integer_type(source) || source == CHAR4 ?
                    emit_c_format("vo_char4_try_from_int64((int64_t)%s, &%s)", receiver.code, present) :
                    emit_c_format("vo_char4_try_from_float64((double)%s, &%s)", receiver.code, present);
                Value result = emit_c_lowering_temporary(ctx, (Value){code, CHAR4});
                if (!strncmp(e->token.text, "tryTo", 5))
                    result.present = present;
                else
                    emit_c_conversion_failure(ctx, e, present);
                return result;
            }
            if (target == TYPE_UINT64) {
                const char *code = source == TYPE_UINT64 ? receiver.code :
                    (is_integer_type(source) || source == CHAR4) ? emit_c_format("vo_u64_try_from_int64((int64_t)%s, &%s)", receiver.code, present) :
                    emit_c_format("vo_float64_try_uint64(%s, &%s)", receiver.code, present);
                Value result = emit_c_lowering_temporary(ctx, (Value){code, target});
                if (!strncmp(e->token.text, "tryTo", 5))
                    result.present = present;
                else
                    emit_c_conversion_failure(ctx, e, present);
                return result;
            }
            Value wide = receiver;
            if (source == TYPE_UINT64)
                wide = emit_c_lowering_temporary(ctx, (Value){emit_c_format(
                    "vo_u64_try_to_int64(%s, UINT64_C(%llu), &%s)", receiver.code,
                    (unsigned long long)emit_c_integer_max(target), present), INTEGER});
            else if (!is_integer_type(source) && source != CHAR4)
                wide = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_float64_try_int64(%s, &%s)", receiver.code, present), INTEGER});
            Value result = emit_c_lowering_temporary(ctx, (Value){emit_c_format(
                "vo_integer_try_range(%s, %s, %s, &%s)", wide.code,
                target == INTEGER ? "INT64_MIN" : emit_c_format("INT64_C(%lld)", (long long)emit_c_integer_min(target)),
                target == INTEGER ? "INT64_MAX" : emit_c_format("INT64_C(%lld)", (long long)emit_c_integer_max(target)),
                present), target});
            if (!strncmp(e->token.text, "tryTo", 5))
                result.present = present;
            else
                emit_c_conversion_failure(ctx, e, present);
            return result;
        }
        if (equal(e->token.text, "toFloat64")) {
            Type source = receiver_type == FLOAT32 ? FLOAT32 :
                          is_integer_type(receiver_type) || receiver_type == CHAR4 ? receiver_type : INTEGER;
            Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, source));
            return emit_c_lowering_temporary(ctx, (Value){is_integer_type(source) || source == CHAR4 ?
                emit_c_format(source == TYPE_UINT64 ? "vo_uint64_to_float64(%s)" : "vo_int64_to_float64((int64_t)%s)", receiver.code) :
                emit_c_format("(double)%s", receiver.code), FLOAT});
        }
        if ((equal(e->token.text, "toFloat32") || equal(e->token.text, "tryToFloat32")) &&
            (is_integer_type(receiver_type) || receiver_type == CHAR4 ||
             (receiver_type == INVALID && !has_fractional_literal(e->left)))) {
            Type source = is_integer_type(receiver_type) || receiver_type == CHAR4 ? receiver_type : INTEGER;
            Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, source));
            Value result = emit_c_lowering_temporary(ctx, (Value){emit_c_format(source == TYPE_UINT64 ? "vo_uint64_to_float32(%s)" : "vo_int64_to_float32((int64_t)%s)", receiver.code), FLOAT32});
            if (equal(e->token.text, "tryToFloat32"))
                result.present = "1";
            return result;
        }
        int to_float = equal(e->token.text, "toFloat32") || equal(e->token.text, "tryToFloat32");
        Type source = !to_float && receiver_type == FLOAT32 ? FLOAT32 : FLOAT;
        Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, source));
        const char *present = emit_c_format("vo_conversion_present_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        Value result = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s, &%s)",
            to_float ? "vo_float64_try_float32" : "vo_float64_try_int64",
            receiver.code, present), to_float ? FLOAT32 : INTEGER});
        if (equal(e->token.text, "tryToFloat32") || equal(e->token.text, "tryToInt64"))
            result.present = present;
        else
            emit_c_conversion_failure(ctx, e, present);
        return result;
    }
    StructType *structure = struct_for_type(receiver_type);
    if (structure && structure->enum_type) {
        if (e->type_arguments)
            fail("method '%s' is not generic", e->token.text);
        for (Function *method = structure->methods; method; method = method->next) {
            if (!method->static_method && equal(method->name.text, e->token.text))
                return lower_struct_method(ctx, e, structure, result_context);
        }
        if (structure->flags_type && equal(e->token.text, "has")) {
            if (e->weak_access || !e->arguments || e->arguments->next ||
                e->arguments->argument_label)
                fail("flags has expects one positional flags argument");
            Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, structure->type));
            Value requested = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, structure->type));
            return (Value){emit_c_format("((%s & %s) == %s)",
                                  receiver.code, requested.code, requested.code), BOOL};
        }
        if (e->weak_access || e->arguments)
            fail("enum value methods do not accept weak access or arguments");
        Value receiver = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, structure->type));
        if (equal(e->token.text, "toInt64")) {
            if (emit_c_enum_backing_unsigned(structure->enum_backing))
                fprintf(ctx->output, "    if ((uint64_t)%s > (uint64_t)INT64_MAX) {\n"
                                "        fputs(\"VO4 enum value does not fit int64\\n\", stderr);\n"
                                "        vo_cleanup_and_exit();\n"
                                "    }\n", receiver.code);
            return (Value){emit_c_format("(int64_t)%s", receiver.code), INTEGER};
        }
        if (equal(e->token.text, "name")) {
            if (structure->flags_type)
                fail("flags values do not support name()");
            const char *name = emit_c_format("vo_enum_name_%s_%u",
                                      emit_c_name("", structure->name.text), (unsigned)++ctx->temporary_id);
            fprintf(ctx->output, "    const char *%s = NULL;\n", name);
            for (EnumMember *member = structure->enum_members; member; member = member->next) {
                fprintf(ctx->output, "    if ((%s) == %s) %s = %s;\n",
                        receiver.code, emit_c_enum_member(structure, member), name,
                        emit_c_quoted_text(member->name.text,
                                    member->name.text + strlen(member->name.text)));
            }
            fprintf(ctx->output, "    if (!%s) {\n"
                            "        fputs(\"VO4 invalid enum value for %s\\n\", stderr);\n"
                            "        vo_cleanup_and_exit();\n"
                            "    }\n", name, structure->name.text);
            return emit_c_lowering_text_temporary(ctx, emit_c_format("vo_string_literal(%s)", name), NULL);
        }
        fail("enum '%s' has no instance method '%s'", structure->name.text, e->token.text);
    }
    if (structure)
        return lower_struct_method(ctx, e, structure, result_context);
    Binding *receiver = object_binding(e->left);
    if (receiver->list_type && e->type_arguments)
        fail("method '%s' is not generic", e->token.text);
    return receiver->list_type ? emit_c_lower_index(ctx, e) : lower_method(ctx, e, receiver, result_context);
}

