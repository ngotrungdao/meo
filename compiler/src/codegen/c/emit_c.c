#include "compiler_internal.h"
#include "emit_c_builtin.h"
#include "emit_c_callable.h"
#include "emit_c_class.h"
#include "emit_c_closure.h"
#include "emit_c_lowering.h"
#include "emit_c_dispatch.h"
#include "emit_c_inference.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_methods.h"
#include "emit_c_names.h"
#include "emit_c_operators.h"
#include "emit_c_runtime.h"
#include "emit_c_struct.h"
#include "emit_c_strings.h"
#include "emit_c_statements.h"
#include "emit_c_statics.h"
#include "emit_c_switch.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* Inference can call the emitter through the existing compiler-wide API. */
static EmitCContext emitter;
const char *emit_c_lowering_reference_type_name(Class *class_type, int list_type) {
    if (list_type == LIST_NATIVE_BUFFER)
        return "NativeBuffer";
    if (list_type == LIST_NATIVE_RESOURCE)
        return "NativeResource";
    if (list_type == LIST_CHILD_PROCESS)
        return "ChildProcess";
    if (list_type == LIST_UTF8_DECODER)
        return "Utf8Decoder";
    if (list_type < 0) {
        MapType *type = map_type(list_type);
        if (type->value == VOID && type->key == WEAK)
            return emit_c_format("Set<weak %s>", type->key_referent_name.text);
        if (type->value == VOID && type->key == EMBEDDED)
            return emit_c_format("Set<embed %s>", type->key_referent_name.text);
        if (type->value == VOID)
            return emit_c_format("Set<%s>", type_name(type->key));
        const char *value = type->value == WEAK || type->value == EMBEDDED ?
                            emit_c_format("%s %s", type->value == WEAK ? "weak" : "embed", type->referent_name.text) :
                            type_name(type->value);
        const char *key = type->key == WEAK || type->key == EMBEDDED ?
                          emit_c_format("%s %s", type->key == WEAK ? "weak" : "embed",
                                 type->key_referent_name.text) : type_name(type->key);
        return emit_c_format("Map<%s, %s>", key, value);
    }
    if (list_type >= LIST_VALUE_BASE)
        return emit_c_format("List<%s>", type_name(list_element_type(list_type)));
    if (list_type)
        return emit_c_format("List<%s %s>", list_type == LIST_WEAK ? "weak" : "embed", class_type->name.text);
    return class_type->name.text;
}

Value emit_c_lowering_lower(EmitCContext *ctx, Expression *e, Type expected);
Value emit_c_lowering_expect(EmitCContext *ctx, Expression *e, Type type);
const char *emit_c_lowering_struct_place(EmitCContext *ctx, Expression *e, int receiver);

int emit_c_lowering_is_struct_this(Expression *e) {
    return current_struct && e->kind == VARIABLE && equal(e->token.text, "this");
}

const char *emit_c_lowering_struct_this_code(EmitCContext *ctx) {
    return emit_c_direct_struct_receiver(ctx->current_function) ? "(*vo_struct_receiver)" : "vo_struct_receiver";
}

const char *emit_c_lowering_field_code(Expression *e, const char *receiver) {
    Binding *field = resolve_field(e);
    if (field->static_member)
        return emit_c_format("(*%s())", emit_c_static_field_getter(field));
    return emit_c_format("((%s *)(%s))->%s", emit_c_symbol("vo_class_", field->declaring_class->name),
                  receiver, emit_c_name("vo_field_", e->token.text));
}

const char *emit_c_lowering_strong_collection_receiver(EmitCContext *ctx, Expression *expression, Binding *binding) {
    if (expression->kind == VARIABLE)
        return emit_c_name("vo_v_", expression->token.text);
    if (expression->kind == FIELD && binding->static_member) {
        const char *target = emit_c_format("vo_static_collection_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s *%s = %s;\n",
                binding->list_type < 0 ? "VoValueMap" : "VoEmbeddedList",
                target, emit_c_lowering_field_code(expression, NULL));
        return target;
    }
    fail("expected a strong collection local or static property");
    return NULL;
}

const char *emit_c_lowering_callable_field_code(Expression *e, const char *receiver) {
    Binding *field = resolve_field(e);
    return emit_c_format("((%s *)(%s))->%s",
                  emit_c_symbol("vo_class_", field->declaring_class->name),
                  receiver, emit_c_name("vo_callback_", field->name));
}

static Value lower_field(EmitCContext *ctx, Expression *e) {
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        StructType *enumeration = find_struct(e->left->token);
        EnumMember *member = find_enum_member(enumeration, e->token.text);
        if (member) {
            require_visible(e->left->token, enumeration->exported);
            return (Value){emit_c_enum_member(enumeration, member), enumeration->type};
        }
        if (enumeration && enumeration->enum_type && equal(e->token.text, "count")) {
            unsigned count = 0;
            require_visible(e->left->token, enumeration->exported);
            for (EnumMember *entry = enumeration->enum_members; entry; entry = entry->next)
                count++;
            return (Value){emit_c_format("INT64_C(%u)", count), INTEGER};
        }
    }
    Binding *field = resolve_field(e);
    if (field->callable_signature) {
        const char *receiver = NULL;
        if (e->weak_access) {
            Value weak = emit_c_lowering_lower(ctx, e->left, WEAK);
            receiver = emit_c_format("vo_target_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoObject *%s = %s;\n", receiver, emit_c_lowering_target_code(weak));
            const char *handle = emit_c_lowering_callable_field_code(e, receiver);
            return emit_c_lowering_read_storage(ctx, field->callable_signature->type,
                                emit_c_format("(%s ? %s : (%s){0})", receiver, handle,
                                       emit_c_type(field->callable_signature->type)));
        }
        Binding *local = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        Value parent = local && local->type == OBJECT ?
                       (Value){emit_c_name("vo_v_", local->name), OBJECT} :
                       emit_c_lowering_lower(ctx, e->left, OBJECT);
        receiver = parent.code;
        return emit_c_lowering_read_storage(ctx, field->callable_signature->type,
                            emit_c_lowering_callable_field_code(e, receiver));
    }
    if (field->static_member) {
        if (field->type == WEAK) {
            Value value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_weak_copy(%s)", emit_c_lowering_field_code(e, NULL)), WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
            return value;
        }
        Value value = emit_c_lowering_read_storage(ctx, field->type, emit_c_lowering_field_code(e, NULL));
        return value;
    }
    const char *receiver;
    const char *result;
    if (!field->declaring_class) {
        Value parent = emit_c_lowering_is_struct_this(e->left) ? (Value){emit_c_lowering_struct_this_code(ctx), current_struct->type} :
                       emit_c_lowering_lower(ctx, e->left, INVALID);
        if (emit_c_lowering_nullable(parent))
            fail("use a fallback before accessing a field of a nullable struct result");
        return emit_c_lowering_read_storage(ctx, field->type, emit_c_format("(%s).%s", parent.code,
                                                emit_c_name("vo_field_", field->name)));
    }
    if (!e->weak_access) {
        Binding *local = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        Value parent = local && local->type == OBJECT ?
                       (Value){emit_c_name("vo_v_", local->name), OBJECT} :
                       emit_c_lowering_lower(ctx, e->left, OBJECT);
        result = emit_c_lowering_field_code(e, parent.code);
        return emit_c_lowering_read_storage(ctx, field->type, result);
    }
    Value weak = emit_c_lowering_lower(ctx, e->left, WEAK);
    receiver = emit_c_format("vo_target_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoObject *%s = %s;\n", receiver, emit_c_lowering_target_code(weak));
    result = emit_c_lowering_field_code(e, receiver);
    if (field->type == WEAK || field->type == EMBEDDED)
        return (Value){emit_c_format("(%s ? %s : NULL)", receiver, result), field->type};
    if (has_nullable_storage(field->type))
        return emit_c_lowering_read_storage(ctx, field->type, emit_c_format("(%s ? %s : (%s){0})", receiver, result,
                                                emit_c_type(field->type)));
    Value present = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s != NULL)", receiver), BOOL});
    int known_present = ctx->this_live && e->left->kind == VARIABLE && equal(e->left->token.text, "this");
    Value value;
    if (field->type == TEXT)
        value = emit_c_lowering_text_temporary(ctx, emit_c_format("(%s ? vo_string_copy(%s) : (VoString){0})", receiver, result),
                               present.code);
    else {
        const char *zero = struct_for_type(field->type) ? emit_c_format("(%s){0}", emit_c_type(field->type)) : "0";
        value = emit_c_lowering_read_storage(ctx, field->type, emit_c_format("(%s ? %s : %s)", receiver, result, zero));
        value.present = present.code;
    }
    value.known_present = known_present;
    return value;
}

const char *emit_c_lowering_arguments(EmitCContext *ctx, Expression *argument, Function *function, const char *arguments) {
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    const char **values = allocate(count * sizeof(*values));
    for (unsigned order = 0; order < count; order++) {
        Binding *parameter = bound[order].parameter;
        Expression *input = bound[order].input;
        Value value;
        if (parameter->type == CSTRING) {
            Value source = emit_c_lowering_expect(ctx, input, TEXT);
            Value copy = emit_c_lowering_text_temporary(ctx, emit_c_format("vo_native_cstring(%s)", source.code), NULL);
            values[bound[order].index] = emit_c_format("%s.bytes", copy.code);
            continue;
        } else if (parameter->type == NATIVE_BUFFER_ARG || parameter->type == NATIVE_CONST_BUFFER_ARG) {
            Binding *buffer = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("%s argument requires a strong NativeBuffer local", type_name(parameter->type));
            values[bound[order].index] = emit_c_format("%s->bytes", emit_c_name("vo_v_", buffer->name));
            continue;
        } else if (parameter->type == NATIVE_RESOURCE_ARG) {
            Binding *resource = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!resource || resource->type != OBJECT || resource->list_type != LIST_NATIVE_RESOURCE)
                fail("nativeresource argument requires a strong NativeResource local");
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_native_resource_borrow(%s)", emit_c_name("vo_v_", resource->name)),
                                      NATIVE_PTR});
        } else if (parameter->type == C_INT || parameter->type == C_SIZE_T) {
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input, INTEGER));
            const char *helper = parameter->type == C_INT ? "vo_native_int_arg" : "vo_native_size_arg";
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", helper, source.code), parameter->type});
        } else if (parameter->type == WEAK) {
            const char *handle = emit_c_lowering_acquire_weak(ctx, input, parameter->class_type,
                                              parameter->list_type);
            value = emit_c_lowering_temporary(ctx, (Value){handle, WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
        } else {
            Value expected = emit_c_lowering_expect(ctx, input, parameter->type);
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(expected, parameter->type, 0), parameter->type});
        }
        values[bound[order].index] = value.code;
    }
    for (unsigned index = 0; index < count; index++)
        arguments = emit_c_format("%s%s%s", arguments, *arguments ? ", " : "", values[index]);
    return arguments;
}

const char *emit_c_lowering_constructor_arguments(EmitCContext *ctx, Class *class_type, int list, Expression *argument) {
    if (!list && class_type->constructor)
        return emit_c_lowering_arguments(ctx, argument, class_type->constructor, "");
    if (argument)
        fail("this constructor expects no arguments");
    return "";
}

void emit_c_lowering_call_constructor(EmitCContext *ctx, Class *class_type, const char *object, const char *arguments) {
    fprintf(ctx->output, "    %s(%s%s%s);\n", emit_c_function_name(class_type->constructor), object,
            *arguments ? ", " : "", arguments);
}

void emit_c_lowering_class_field_defaults(EmitCContext *ctx, Class *class_type, const char *object) {
    if (class_type->base)
        emit_c_lowering_class_field_defaults(ctx, class_type->base, emit_c_format("(&%s->base)", object));
    for (Binding *field = class_type->fields; field; field = field->next) {
        const char *value = emit_c_value_default(field->type);
        if (value)
            fprintf(ctx->output, "    %s->%s = %s;\n", object,
                    emit_c_name("vo_field_", field->name), value);
    }
}

const char *emit_c_lowering_stage_object(EmitCContext *ctx, Class *class_type, const char **entry) {
    const char *type = emit_c_symbol("vo_class_", class_type->name);
    const char *object = emit_c_format("vo_constructed_%d", ++ctx->temporary_id);
    *entry = emit_c_format("vo_staged_owner_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoOwner %s;\n    %s *%s = vo_new_owner(&%s, &%s_type);\n",
            *entry, type, object, *entry, type);
    emit_c_lowering_class_field_defaults(ctx, class_type, object);
    return object;
}

Value emit_c_lowering_expect(EmitCContext *ctx, Expression *e, Type type) {
    Type base = base_value_type(type);
    if (type == NATIVE_PTR && emit_c_is_null(e))
        return (Value){"NULL", NATIVE_PTR};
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

Type emit_c_probe_value_type(Expression *input, Type expected) {
    return emit_c_lowering_probe_value_type(&emitter, input, expected);
}

static Value lower_struct_literal(EmitCContext *ctx, Expression *e, StructType *structure) {
    Expression *argument = e->arguments;
    if (structure->constructor || structure->managed) {
        const char *slot = emit_c_format("vo_constructed_value_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(structure->type), slot,
                emit_c_struct_default(structure));
        emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, structure->type);
        const char *scope = emit_c_lowering_cleanup_mark(ctx);
        if (structure->constructor) {
            const char *args = emit_c_lowering_arguments(ctx, argument, structure->constructor, emit_c_format("&%s", slot));
            fprintf(ctx->output, "    %s(%s);\n", emit_c_function_name(structure->constructor), args);
        } else {
            for (Binding *field = structure->fields; field; field = field->next) {
                if (!argument)
                    fail("too few fields for '%s(...)'", structure->name.text);
                Value value = emit_c_lowering_expect(ctx, argument, field->type);
                fprintf(ctx->output, "    %s.%s = %s;\n", slot, emit_c_name("vo_field_", field->name),
                        emit_c_lowering_storage_code(value, field->type, 1));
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
        Value value = emit_c_lowering_expect(ctx, argument, field->type);
        Value stored = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(value, field->type, 0), field->type});
        values = emit_c_format("%s%s%s", values, *values ? ", " : "", stored.code);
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
            return lower_field(ctx, e);
        }
        if (method->generic_template)
            method = e->type_arguments ? infer_generic_method(e, method, INVALID, 1) :
                                         emit_c_specialize_bound_method(e, method, callable);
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
        if (e->token.kind == STRING)
            return (Value){emit_c_format("vo_string_literal(%s)", emit_c_quoted_text(text + 1, text + strlen(text) - 1)), TEXT};
        if (e->token.kind == TEMPLATE)
            return emit_c_lower_template(ctx, e);
        errno = 0;
        if (expected == FLOAT32) {
            float number = strtof(text, NULL);
            if (errno == ERANGE)
                fail("float32 literal is out of range");
            return (Value){emit_c_format("%.9ef", (double)number), FLOAT32};
        }
        if (expected == FLOAT || strpbrk(text, ".eE")) {
            double number = strtod(text, NULL);
            if (errno == ERANGE)
                fail("float64 literal is out of range");
            return (Value){emit_c_format("%.17e", number), FLOAT};
        } else {
            long long number = strtoll(text, NULL, 10);
            if (errno == ERANGE)
                fail("int64 literal is out of range");
            return (Value){emit_c_format("INT64_C(%lld)", number), INTEGER};
        }
    case VARIABLE: {
        Binding *local = find_local(text);
        if (!local) {
            StructType *callable = struct_for_type(expected);
            if (callable && callable->callable_type) {
                Function *function = emit_c_function_for_callable(e->token, callable);
                if (!function)
                    fail("function '%s' does not match callable '%s'",
                         text, callable->name.text);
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
        if (function->builtin_console)
            return emit_c_builtin_console(ctx, e, function);
        if (function->builtin_process)
            return emit_c_builtin_process(ctx, e, function);
        if (function->builtin_file)
            return emit_c_builtin_file(ctx, e, function);
        if (function->external) {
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
        const char *arguments = emit_c_lowering_arguments(ctx, e->arguments, function, "");
        const char *call = emit_c_format("%s(%s)", emit_c_function_name(function), arguments);
        if (function->external && function->external_result == C_SIZE_T)
            call = emit_c_format("vo_native_size_result(%s)", call);
        Value result = {call, function->type};
        if (result.type == VOID) {
            fprintf(ctx->output, "    %s;\n", result.code);
            result.code = "(void)0";
        } else if (function->type == WEAK) {
            fprintf(ctx->output, "    %s = %s;\n", weak_result.code, call);
            result = weak_result;
        } else {
            result = emit_c_lowering_temporary(ctx, result);
        }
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

const char *emit_c_lowering_struct_place(EmitCContext *ctx, Expression *e, int receiver) {
    if (emit_c_lowering_is_struct_this(e)) {
        if (!emit_c_direct_struct_receiver(ctx->current_function))
            fail("cannot mutate the receiver of a read-only struct method");
        return emit_c_lowering_struct_this_code(ctx);
    }
    if (receiver) {
        Binding *binding = e->kind == VARIABLE ? find_local(e->token.text) :
                           e->kind == FIELD ? resolve_field(e) : NULL;
        if (binding && has_nullable_storage(binding->type))
            fail("use a fallback before accessing a field or method of a nullable struct");
    }
    if (e->kind == VARIABLE)
        if (find_local(e->token.text) && find_local(e->token.text)->exception_value)
            return emit_c_format("(*%s)", emit_c_name("vo_v_", e->token.text));
    if (e->kind == VARIABLE)
        return emit_c_name("vo_v_", e->token.text);
    if (e->kind != FIELD || e->weak_access)
        fail("struct field assignment requires a mutable local or a field reached without '?.'");
    if (resolve_field(e)->declaring_class)
        return emit_c_lowering_field_code(e, emit_c_name("vo_v_", e->left->token.text));
    return emit_c_format("(%s).%s", emit_c_lowering_struct_place(ctx, e->left, 1), emit_c_name("vo_field_", e->token.text));
}

static void lower_function(EmitCContext *ctx, Function *function) {
    int returned;
    int constructing = function->owner && function == function->owner->constructor;
    Statement *body = function->body;
    reset_bindings();
    ctx->active_exception_context = NULL;
    ctx->catch_depth = 0;
    ctx->finally_depth = 0;
    current_class = function->owner;
    current_struct = function->struct_owner;
    ctx->current_function = function;
    ctx->this_live = function->owner && !constructing && !function->static_method;
    emit_c_signature(ctx->output, function);
    fputs(" {\n", ctx->output);
    if (emit_c_is_entry(function))
        fputs("    if (atexit(vo_cleanup_statics) != 0) {\n"
              "        fputs(\"VO4 could not register static cleanup\\n\", stderr);\n"
              "        vo_cleanup_and_exit();\n"
              "    }\n", ctx->output);
    fputs(
          "    VoOwner *vo_function_scope = vo_owners;\n"
          "    VoExceptionFrame vo_function_exception;\n"
          "    vo_exception_frame_push(&vo_function_exception, vo_function_scope);\n"
          "    if (setjmp(vo_function_exception.target) != 0) {\n"
          "        vo_exception_frame_pop(&vo_function_exception);\n"
          "        vo_exception_forward();\n"
          "        abort();\n"
          "    }\n", ctx->output);
    if (function->type == WEAK) {
        /* A finally exception can longjmp to a catch in this same function. */
        fputs("    VoWeakControl *volatile vo_return_weak = NULL;\n", ctx->output);
        emit_c_lowering_track_weak(ctx, "vo_return_weak");
    }
    if (function->closure_invoke) {
        const char *environment = "vo_closure_environment";
        const char *type = emit_c_symbol("vo_class_", function->closure_type->name);
        fprintf(ctx->output, "    %s *%s = (%s *)vo_weak_target(vo_closure_arg);\n"
                        "    if (!%s) abort();\n",
                type, environment, type, environment);
        for (Binding *capture = function->captures; capture; capture = capture->next) {
            const char *slot = emit_c_name("vo_v_", capture->name);
            const char *source = emit_c_format("%s->%s", environment,
                                        emit_c_name("vo_field_", capture->name));
            bind(capture->name, capture->type);
            locals->class_type = capture->class_type;
            locals->list_type = capture->list_type;
            locals->exception_value = capture->exception_value;
            if (capture->type == WEAK) {
                fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot, source);
                emit_c_lowering_track_weak(ctx, slot);
            } else {
                Value copy = emit_c_lowering_read_storage(ctx, capture->type, source);
                fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(capture->type), slot,
                        emit_c_lowering_storage_code(copy, capture->type, 1));
                emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, capture->type);
            }
        }
    }
    if (current_struct && !function->static_method)
        bind("this", current_struct->type);
    if (function->owner && !constructing && !function->static_method) {
        const char *slot = emit_c_name("vo_v_", "this");
        bind("this", WEAK);
        locals->class_type = function->owner;
        fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(vo_this_arg);\n", slot);
        emit_c_lowering_track_weak(ctx, slot);
    }
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        bind(parameter->name, parameter->type);
        locals->class_type = parameter->class_type;
        locals->list_type = parameter->list_type;
        if (parameter->type == WEAK) {
            const char *slot = emit_c_name("vo_v_", parameter->name);
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot,
                    emit_c_name("vo_arg_", parameter->name));
            emit_c_lowering_track_weak(ctx, slot);
        } else if (emit_c_managed_struct(parameter->type)) {
            const char *slot = emit_c_name("vo_v_", parameter->name);
            fprintf(ctx->output, "    %s %s = %s(%s);\n", emit_c_type(parameter->type), slot,
                    emit_c_struct_helper(parameter->type, "vo_struct_copy_"), emit_c_parameter_name(parameter));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, parameter->type);
        } else if (base_value_type(parameter->type) == TEXT) {
            const char *slot = emit_c_name("vo_v_", parameter->name);
            const char *payload = emit_c_text_slot(slot, parameter->type);
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(parameter->type), slot,
                    emit_c_parameter_name(parameter));
            fprintf(ctx->output, "    %s = vo_string_copy(%s);\n", payload, payload);
            emit_c_track_text(ctx->output, &ctx->temporary_id, payload);
        }
    }
    if (constructing) {
        Class *base = function->owner->base;
        const char *slot = emit_c_name("vo_v_", "this");
        if (base) {
            Expression *arguments = NULL;
            if (body && body->kind == SUPER) {
                locate(body->token);
                arguments = body->value->arguments;
                body = body->next;
            } else if (base->constructor && base->constructor->parameters) {
                fail("derived constructor must call super(...) with arguments");
            }
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            const char *values = emit_c_lowering_constructor_arguments(ctx, base, 0, arguments);
            if (base->constructor)
                emit_c_lowering_call_constructor(ctx, base, "&vo_this_arg->base", values);
            emit_c_lowering_cleanup_to(ctx, boundary);
        }
        bind("this", OBJECT);
        locals->class_type = function->owner;
        fprintf(ctx->output, "    %s *%s = vo_this_arg;\n",
                emit_c_symbol("vo_class_", function->owner->name), slot);
    }
    returned = emit_c_lower_statements(ctx, function, body);
    if (!returned && function->type != VOID)
        fail("function '%s' must return %s", function->name.text, type_name(function->type));
    if (!returned) {
        emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
        fputs("    vo_exception_frame_pop(&vo_function_exception);\n", ctx->output);
    }
    if (!returned && emit_c_is_entry(function))
        fputs(emit_c_entry_return(), ctx->output);
    fputs("}\n\n", ctx->output);
}

static void lower_program_functions(EmitCContext *ctx) {
    StructType **next_struct = &struct_layouts;
    Class **next_class = &classes;
    Function **next_function = &functions;
    /* Inference can append declarations while lowering any function body. */
    for (;;) {
        if (!*next_struct && !*next_class && !*next_function) {
            if (!emit_c_prepare_generic_interface_dispatches(&ctx->interface_implementations))
                break;
            continue;
        }
        if (*next_struct) {
            StructType *structure = *next_struct;
            if (structure->constructor) {
                locate(structure->constructor->name);
                lower_function(ctx, structure->constructor);
            }
            for (Function *method = structure->methods; method; method = method->next) {
                if (method->generic_template)
                    continue;
                locate(method->name);
                lower_function(ctx, method);
            }
            next_struct = &structure->layout_next;
            continue;
        }
        if (!*next_class) {
            Function *function = *next_function;
            locate(function->name);
            if (!function->external && !function->builtin_file && !function->builtin_console && !function->builtin_process &&
                !function->abstract_method)
                lower_function(ctx, function);
            next_function = &function->next;
            continue;
        }
        Class *class_type = *next_class;
        current_class = class_type;
        current_struct = NULL;
        ctx->current_function = NULL;
        reset_bindings();
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            locate(field->class_name.text ? field->class_name : class_type->name);
            emit_c_static_initializer(ctx, field);
        }
        if (class_type->constructor) {
            locate(class_type->constructor->name);
            lower_function(ctx, class_type->constructor);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            locate(method->name);
            lower_function(ctx, method);
        }
        next_class = &class_type->next;
    }
    current_class = NULL;
    current_struct = NULL;
    ctx->current_function = NULL;
}

void emit_program(FILE *destination, FILE *external_declarations, FILE *external_symbols) {
    EmitCContext *ctx = &emitter;
    /* Lowering can discover closure classes, callback adapters, and generic
       specializations; all are needed by the declaration section. */
    FILE *bodies;
    long body_size = 0;
    ctx->temporary_id = 0;
    ctx->callable_wrappers = NULL;
    ctx->interface_implementations = NULL;
    ctx->interface_casts = NULL;
    bodies = open_function_output();
    ctx->output = bodies;
    lower_program_functions(ctx);
    for (Function *function = functions; function; function = function->next) {
        if (function->external && !external_declarations) {
            locate(function->name);
            fail("external functions are not available until C header and library validation is implemented");
        }
        if (function->external) {
            ctx->output = external_declarations;
            fputs("extern ", ctx->output);
            emit_c_signature(ctx->output, function);
            fputs(";\n", ctx->output);
            fprintf(external_symbols, "%s %u %d\n", function->name.text,
                    parameter_count(function), function->external_called);
        }
    }
    if (external_declarations && (fflush(external_declarations) || ferror(external_declarations) ||
                                  fflush(external_symbols) || ferror(external_symbols)))
        fail("could not write external declarations");
    ctx->output = bodies;
    body_size = ftell(bodies);
    if (body_size < 0 || fflush(bodies) || ferror(bodies))
        fail("could not write temporary C output");
    ctx->output = destination;
    emit_c_runtime_prefix(ctx->output);
    for (StructType *structure = struct_layouts; structure; structure = structure->layout_next)
        if (structure->enum_type)
            emit_c_enum_type(ctx->output, structure);
    for (Type type = NULL_INTEGER; type <= NULL_TEXT; type++) {
        Type base = base_value_type(type);
        const char *base_c = emit_c_type(base);
        const char *nullable_c = emit_c_type(type);
        fprintf(ctx->output, "typedef struct { uint8_t present; %s value; } %s;\n",
                base_c, nullable_c);
    }
    fputc('\n', ctx->output);
    emit_c_runtime_after_types(ctx->output);
    for (StructType *structure = struct_layouts; structure; structure = structure->layout_next) {
        emit_c_struct(ctx->output, structure);
        if (structure->exception_type)
            emit_c_exception_type(ctx->output, structure);
    }
    for (MapType *type = map_types; type; type = type->next)
        emit_c_map_type(ctx->output, &ctx->temporary_id, type);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        emit_c_class(ctx->output, class_type);
    /* Lowering can discover more implementing specializations after a cast. */
    emit_c_interface_casts(ctx->output, ctx->interface_casts);
    emit_c_static_declarations(ctx);
    for (Function *function = functions; function; function = function->next) {
        if (function->builtin_file || function->builtin_console || function->builtin_process || function->abstract_method)
            continue;
        emit_c_signature(ctx->output, function);
        fputs(";\n", ctx->output);
    }
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (structure->constructor) {
            emit_c_signature(ctx->output, structure->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            if (method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
        }
    }
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        if (class_type->constructor) {
            emit_c_signature(ctx->output, class_type->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
        }
    }
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        for (Function *method = class_type->methods; method; method = method->next)
            if (method->virtual_root == method && !method->generic_template)
                emit_c_virtual_dispatch(ctx->output, ctx->interface_implementations, method);
    for (Function *function = functions; function; function = function->next)
        if (function->abstract_method && function->generic_origin && function->owner &&
            function->owner->interface_type)
            emit_c_virtual_dispatch(ctx->output, ctx->interface_implementations, function);
    emit_c_callable_wrappers(ctx->output, ctx->callable_wrappers);
    fputc('\n', ctx->output);
    if (fseek(bodies, 0, SEEK_SET))
        fail("could not read temporary C output");
    char buffer[8192];
    while (body_size) {
        size_t size = body_size > (long)sizeof(buffer) ? sizeof(buffer) : (size_t)body_size;
        if (fread(buffer, 1, size, bodies) != size || fwrite(buffer, 1, size, ctx->output) != size)
            fail("could not copy generated C function bodies");
        body_size -= (long)size;
    }

    if (fflush(ctx->output) || ferror(ctx->output))
        fail("could not write generated C");
}
