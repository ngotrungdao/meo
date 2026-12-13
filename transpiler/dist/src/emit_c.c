#include "compiler_internal.h"
#include "runtime.h"
#include "object_runtime.h"
#include "embedded_runtime.h"
#include "file_runtime.h"
#include "console_runtime.h"
#include "process_runtime.h"
#include "process_stream_runtime.h"
#include "string_runtime.h"
#include "numeric_parse_runtime.h"
#include "unicode_case_data.h"
#include "unicode_case_runtime.h"
#include "map_runtime.h"
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static FILE *output;
static int temporary_id;
static Function *current_function;
typedef struct CallableWrapper {
    StructType *callable;
    Function *function;
    struct CallableWrapper *next;
} CallableWrapper;
static CallableWrapper *callable_wrappers;
typedef struct InterfaceImplementation {
    Function *root, *method;
    Class *class_type;
    struct InterfaceImplementation *next;
} InterfaceImplementation;
static InterfaceImplementation *interface_implementations;
typedef struct InterfaceCast {
    Class *type;
    struct InterfaceCast *next;
} InterfaceCast;
static InterfaceCast *interface_casts;
typedef struct ExceptionContext {
    const char *frame;
    const char *boundary;
    Statement *finally_body;
    Binding *outer_locals;
    struct ExceptionContext *previous;
} ExceptionContext;
typedef struct LoopBoundary {
    const char *owner;
    ExceptionContext *exception_context;
    const struct LoopBoundary *parent;
    int is_loop;
    const char *break_label;
} LoopBoundary;
static ExceptionContext *active_exception_context;
static unsigned catch_depth, finally_depth;
static void drop_storage(const char *slot, Type type);
static const char *quoted_text(const char *start, const char *end);
/* Ordinary instance calls enter with a live receiver. Only track facts within this invocation. */
static int this_live;
static const char *const c_types[] = {
    "invalid", "void", "int64_t", "double", "float", "uint8_t", "VoString",
    "VoMaybeInt64", "VoMaybeFloat64", "VoMaybeFloat32", "VoMaybeBool", "VoMaybeString", "invalid",
    "VoWeakControl *", "VoObject *", "void *", "const char *", "void *", "const void *",
    "int", "size_t", "void *"
};

static const char *format(const char *pattern, ...) {
    va_list arguments;
    int length;
    char *buffer;
    va_start(arguments, pattern);
    length = vsnprintf(NULL, 0, pattern, arguments);
    va_end(arguments);
    if (length < 0)
        fail("could not format generated code");
    buffer = allocate((size_t)length + 1);
    va_start(arguments, pattern);
    vsnprintf(buffer, (size_t)length + 1, pattern, arguments);
    va_end(arguments);
    return buffer;
}

static const char *c_name(const char *prefix, const char *name) {
    const unsigned char *s = (const unsigned char *)name;
    static const char hex[] = "0123456789abcdef";
    size_t prefix_length = strlen(prefix);
    char *result = allocate(prefix_length + 2 * strlen(name) + 1);
    char *end = result + prefix_length;
    memcpy(result, prefix, prefix_length);
    while (*s) {
        *end++ = hex[*s >> 4];
        *end++ = hex[*s++ & 15];
    }
    return result;
}

static const char *c_symbol(const char *prefix, Token name) {
    Module *module = token_module(name);
    if (module && module->scope_id)
        return c_name(prefix, format("%u.%s.%s", module->scope_id, module->name, name.text));
    return c_name(prefix, module && module->name[0] ? format("%s.%s", module->name, name.text) : name.text);
}

static const char *c_type(Type type) {
    if (type <= -FIRST_STRUCT && has_nullable_storage(type)) {
        StructType *structure = struct_for_type(-type);
        if (structure->exception_type || structure->callable_type)
            fail("type '%s' cannot be marked nullable", structure->name.text);
        return format("vo_nullable_%s_%s", structure->enum_type ? "enum" : "struct",
                      c_symbol("", structure->name));
    }
    StructType *structure = struct_for_type(type);
    if (structure && structure->enum_type)
        return c_symbol("vo_enum_", structure->name);
    return structure ? c_symbol("vo_struct_", structure->name) : c_types[type];
}

static const char *enum_backing_c_type(int backing) {
    static const char *types[] = {
        "int8_t", "int16_t", "int32_t", "int64_t",
        "uint8_t", "uint16_t", "uint32_t", "uint64_t"
    };
    return types[backing];
}

static int enum_backing_unsigned(int backing) {
    return backing >= ENUM_U8;
}

static const char *enum_integer_literal(StructType *enumeration, uint64_t value) {
    if (enum_backing_unsigned(enumeration->enum_backing))
        return format("UINT64_C(0x%016llx)", (unsigned long long)value);
    int64_t signed_value = (int64_t)value;
    return signed_value == INT64_MIN ? "INT64_MIN" :
           format("INT64_C(%lld)", (long long)signed_value);
}

static const char *enum_member_code(StructType *enumeration, EnumMember *member) {
    return format("((%s)%s)", c_type(enumeration->type),
                  enum_integer_literal(enumeration, member->value));
}

static const char *enum_default_code(Type type) {
    StructType *enumeration = struct_for_type(base_value_type(type));
    if (!enumeration || !enumeration->enum_type || !enumeration->enum_members)
        fail("missing enum default value");
    if (enumeration->flags_type)
        return enum_member_code(enumeration, enumeration->flags_none);
    return enum_member_code(enumeration, enumeration->enum_members);
}

static const char *value_default_code(Type type);

static const char *struct_default_code(StructType *structure) {
    const char *fields = "";
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *value = value_default_code(field->type);
        if (value)
            fields = format("%s%s.%s = %s", fields, *fields ? ", " : "",
                            c_name("vo_field_", field->name), value);
    }
    return format("(%s){%s}", c_type(structure->type), *fields ? fields : "0");
}

static const char *value_default_code(Type type) {
    if (type <= -FIRST_STRUCT)
        return NULL;
    StructType *structure = struct_for_type(type);
    if (!structure)
        return NULL;
    return structure->enum_type ? enum_default_code(type) : struct_default_code(structure);
}

static void emit_enum_type(StructType *enumeration) {
    const char *type = c_symbol("vo_enum_", enumeration->name);
    fprintf(output, "typedef %s %s;\n", enum_backing_c_type(enumeration->enum_backing), type);
    if (has_nullable_storage(-enumeration->type))
        fprintf(output, "typedef struct { uint8_t present; %s value; } vo_nullable_enum_%s;\n",
                type, c_symbol("", enumeration->name));
    fprintf(output, "static const struct { const char *name; %s value; } %s[] = {\n",
            type, c_symbol("vo_enum_members_", enumeration->name));
    for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
        fprintf(output, "    {%s, %s}%s\n",
                quoted_text(member->name.text, member->name.text + strlen(member->name.text)),
                enum_member_code(enumeration, member), member->next ? "," : "");
    }
    fprintf(output, "};\nstatic const size_t %s_count = sizeof(%s) / sizeof(%s[0]);\n\n",
            c_symbol("vo_enum_members_", enumeration->name),
            c_symbol("vo_enum_members_", enumeration->name),
            c_symbol("vo_enum_members_", enumeration->name));
}

static int managed_struct(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return structure && structure->managed;
}

static int has_callable_weak_references(StructType *structure) {
    if (structure->callable_type)
        return 1;
    for (Binding *field = structure->fields; field; field = field->next) {
        StructType *nested = struct_for_type(base_value_type(field->type));
        if (nested && has_callable_weak_references(nested))
            return 1;
    }
    return 0;
}

static const char *struct_weak_visitor(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return structure && has_callable_weak_references(structure) ?
           c_symbol(has_nullable_storage(type) ? "vo_nullable_struct_visit_weak_refs_" :
                    "vo_struct_visit_weak_refs_", structure->name) : "NULL";
}

static int managed_value(Type type) {
    return base_value_type(type) == TEXT || managed_struct(type);
}

static const char *enum_valid_expression(StructType *enumeration, const char *value) {
    if (enumeration->flags_type)
        return format("((%s) >= 0 && (((uint64_t)(%s) & ~%s) == 0))",
                      value, value, enum_integer_literal(enumeration, enumeration->flags_mask));
    const char *valid = "0";
    for (EnumMember *member = enumeration->enum_members; member; member = member->next)
        valid = format("(%s || (%s == %s))", valid, value,
                       enum_integer_literal(enumeration, member->value));
    return valid;
}

static const char *struct_helper(Type type, const char *prefix) {
    return c_symbol(has_nullable_storage(type) ? format("vo_nullable_%s", prefix) : prefix,
                    struct_for_type(base_value_type(type))->name);
}

static const char *list_storage_arguments(int list_type) {
    if (list_type == LIST_WEAK)
        return "sizeof(VoWeakEntry *), vo_weak_entry_drop";
    Type type = list_element_type(list_type);
    const char *drop = type == TEXT ? "vo_list_drop_text" :
                       type == NULL_TEXT ? "vo_list_drop_maybe_text" :
                       managed_struct(type) ? struct_helper(type, "vo_struct_drop_") : "NULL";
    return format("sizeof(%s), %s", c_type(type), drop);
}

static const char *reference_type_name(Class *class_type, int list_type) {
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
            return format("Set<weak %s>", type->key_referent_name.text);
        if (type->value == VOID && type->key == EMBEDDED)
            return format("Set<embed %s>", type->key_referent_name.text);
        if (type->value == VOID)
            return format("Set<%s>", type_name(type->key));
        const char *value = type->value == WEAK || type->value == EMBEDDED ?
                            format("%s %s", type->value == WEAK ? "weak" : "embed", type->referent_name.text) :
                            type_name(type->value);
        const char *key = type->key == WEAK || type->key == EMBEDDED ?
                          format("%s %s", type->key == WEAK ? "weak" : "embed",
                                 type->key_referent_name.text) : type_name(type->key);
        return format("Map<%s, %s>", key, value);
    }
    if (list_type >= LIST_VALUE_BASE)
        return format("List<%s>", type_name(list_element_type(list_type)));
    if (list_type)
        return format("List<%s %s>", list_type == LIST_WEAK ? "weak" : "embed", class_type->name.text);
    return class_type->name.text;
}

static Value temporary(Value value) {
    const char *name = format("vo_tmp_%d", ++temporary_id);
    fprintf(output, "    %s %s = %s;\n", c_type(value.type), name, value.code);
    return (Value){name, value.type, value.present, 0, value.known_present};
}

static int nullable(Value value) {
    return value.present && !value.known_present;
}

static Value lower(Expression *e, Type expected);
static Value expect(Expression *e, Type type);
static Value lower_template(Expression *e);
static Type probe_value_type(Expression *input, Type expected);
static void track_weak(const char *slot);
static const char *quoted_text(const char *start, const char *end);
static const char *quoted_source_path(const char *path);
static const char *struct_place(Expression *e, int receiver);

static int is_struct_this(Expression *e) {
    return current_struct && e->kind == VARIABLE && equal(e->token.text, "this");
}

static int direct_struct_receiver(Function *function) {
    return function->mutates_receiver || function == function->struct_owner->constructor;
}

static const char *struct_this_code(void) {
    return direct_struct_receiver(current_function) ? "(*vo_struct_receiver)" : "vo_struct_receiver";
}

static const char *cleanup_mark(void) {
    const char *name = format("vo_mark_%d", ++temporary_id);
    fprintf(output, "    VoOwner *%s = vo_owners;\n", name);
    return name;
}

static void cleanup_to(const char *name) {
    fprintf(output, "    vo_cleanup_to(%s);\n", name);
}

static int lower_block(Function *function, Statement *body, LoopBoundary *loop_boundary);

static void emit_finally_inline(ExceptionContext *context, int preserve_exception,
                                const char *return_slot, Type return_type) {
    if (!context->finally_body)
        return;
    cleanup_to(context->boundary);
    ExceptionContext *saved_context = active_exception_context;
    Binding *saved_locals = locals;
    unsigned saved_catch_depth = catch_depth;
    active_exception_context = context->previous;
    locals = context->outer_locals;
    catch_depth = 0;
    finally_depth++;
    if (preserve_exception) {
        unsigned id = (unsigned)++temporary_id;
        const char *saved = format("vo_pending_exception_%u", id);
        const char *owner = format("vo_pending_exception_owner_%u", id);
        const char *frame = format("vo_finally_frame_%u", id);
        const char *boundary = format("vo_finally_boundary_%u", id);
        const char *secondary = format("vo_finally_exception_%u", id);
        fprintf(output, "    VoExceptionRecord *%s = vo_pending_exception;\n"
                        "    vo_pending_exception = NULL;\n"
                        "    VoOwner %s;\n"
                        "    vo_exception_track(&%s, &%s);\n"
                        "    VoOwner *%s = &%s;\n"
                        "    VoExceptionFrame %s;\n"
                        "    vo_exception_frame_push(&%s, %s);\n"
                        "    if (setjmp(%s.target) == 0) {\n",
                saved, owner, owner, saved, boundary, owner, frame, frame, boundary, frame);
        lower_block(current_function, context->finally_body, NULL);
        fprintf(output, "    vo_exception_frame_pop(&%s);\n"
                        "    } else {\n"
                        "        VoExceptionRecord *%s = vo_exception_take_pending();\n"
                        "        vo_exception_frame_pop(&%s);\n"
                        "        fprintf(stderr, \"VO4 secondary exception in finally: %%s\\n\", %s->name);\n"
                        "        vo_exception_record_drop(&%s);\n"
                        "    }\n"
                        "    vo_exception_untrack(&%s);\n"
                        "    vo_pending_exception = %s;\n",
                frame, secondary, frame, secondary, secondary, owner, saved);
    } else if (return_slot) {
        unsigned id = (unsigned)++temporary_id;
        const char *frame = format("vo_finally_frame_%u", id);
        const char *boundary = format("vo_finally_boundary_%u", id);
        fprintf(output, "    VoOwner *%s = vo_owners;\n"
                        "    VoExceptionFrame %s;\n"
                        "    vo_exception_frame_push(&%s, %s);\n"
                        "    if (setjmp(%s.target) == 0) {\n",
                boundary, frame, frame, boundary, frame);
        lower_block(current_function, context->finally_body, NULL);
        fprintf(output, "    vo_exception_frame_pop(&%s);\n"
                        "    } else {\n"
                        "        vo_exception_frame_pop(&%s);\n",
                frame, frame);
        drop_storage(return_slot, return_type);
        fputs("        vo_exception_forward();\n        abort();\n    }\n", output);
    } else {
        lower_block(current_function, context->finally_body, NULL);
    }
    finally_depth--;
    catch_depth = saved_catch_depth;
    locals = saved_locals;
    active_exception_context = saved_context;
}

static void emit_exception_unwind_until(ExceptionContext *boundary,
                                        const char *return_slot, Type return_type) {
    ExceptionContext *saved = active_exception_context;
    for (ExceptionContext *context = saved; context && context != boundary; context = context->previous) {
        active_exception_context = context->previous;
        fprintf(output, "    vo_exception_frame_pop(&%s);\n", context->frame);
        emit_finally_inline(context, 0, return_slot, return_type);
    }
    active_exception_context = saved;
}

static void emit_exception_unwind(void) {
    emit_exception_unwind_until(NULL, NULL, VOID);
}

static void track_text(const char *slot) {
    const char *entry = format("vo_cleanup_%d", ++temporary_id);
    fprintf(output, "    VoOwner %s;\n    vo_track_text(&%s, &%s);\n", entry, entry, slot);
}

static Value text_temporary(const char *code, const char *present) {
    Value value = temporary((Value){code, TEXT, present});
    track_text(value.code);
    value.owned = 1;
    return value;
}

static const char *take_text(Value value) {
    return value.owned ? format("vo_string_take(&%s)", value.code) : value.code;
}

static const char *text_slot(const char *slot, Type type) {
    return type == NULL_TEXT ? format("(%s).value", slot) : slot;
}

static void track_storage(const char *slot, Type type) {
    if (base_value_type(type) == TEXT) {
        track_text(text_slot(slot, type));
    } else if (managed_struct(type)) {
        const char *entry = format("vo_cleanup_%d", ++temporary_id);
        fprintf(output, "    VoOwner %s;\n"
                        "    vo_track_value(&%s, &%s, %s, %s);\n",
                entry, entry, slot, struct_helper(type, "vo_struct_drop_"),
                struct_weak_visitor(type));
    }
}

static void drop_storage(const char *slot, Type type) {
    if (base_value_type(type) == TEXT)
        fprintf(output, "    vo_string_release(&%s);\n", text_slot(slot, type));
    else if (managed_struct(type))
        fprintf(output, "    %s(&%s);\n", struct_helper(type, "vo_struct_drop_"), slot);
}

static void clear_moved_storage(const char *slot, Type type) {
    if (managed_value(type))
        fprintf(output, "    %s = (%s){0};\n", slot, c_type(type));
}

static const char *storage_code(Value value, Type type, int transfer) {
    const char *data = transfer && value.type == TEXT ? take_text(value) : value.code;
    if (transfer && managed_struct(type))
        data = value.owned ? format("%s(&%s)", struct_helper(base_value_type(type), "vo_struct_take_"), value.code) :
                             format("%s(%s)", struct_helper(base_value_type(type), "vo_struct_copy_"), value.code);
    if (!has_nullable_storage(type))
        return data;
    return format("(%s){%s, %s}", c_type(type), value.present ? value.present : "1", data);
}

static const char *take_return_storage(const char *slot, Type type) {
    if (type == TEXT)
        return format("vo_string_take(&%s)", slot);
    if (type == NULL_TEXT)
        return format("(%s){(%s).present, vo_string_take(&(%s).value)}",
                      c_type(type), slot, slot);
    if (managed_struct(type))
        return format("%s(&%s)", struct_helper(type, "vo_struct_take_"), slot);
    return slot;
}

static Value unpack_storage(Value storage, const char *guard) {
    if (!has_nullable_storage(storage.type))
        return (Value){storage.code, storage.type, guard};
    const char *present = format("(%s).present", storage.code);
    if (guard)
        present = format("(%s && %s)", guard, present);
    return (Value){format("(%s).value", storage.code), base_value_type(storage.type), present};
}

static const char *value_equality(Value left, Value right) {
    StructType *structure = struct_for_type(left.type);
    const char *same = structure && !structure->enum_type ?
                       format("%s(%s, %s)", c_symbol("vo_struct_equal_", structure->name),
                              left.code, right.code) : left.type == TEXT ?
                       format("vo_string_equal(%s, %s)", left.code, right.code) :
                       format("(%s == %s)", left.code, right.code);
    if (!left.present && !right.present)
        return same;
    const char *left_present = left.present ? left.present : "1";
    const char *right_present = right.present ? right.present : "1";
    return format("((%s) == (%s) && (!(%s) || %s))",
                  left_present, right_present, left_present, same);
}

static Value read_storage(Type type, const char *code) {
    if (has_nullable_storage(type)) {
        Value data = unpack_storage(temporary((Value){code, type}), NULL);
        if (data.type == TEXT)
            return text_temporary(format("vo_string_copy(%s)", data.code), data.present);
        if (managed_struct(data.type)) {
            Value copy = temporary((Value){format("%s(%s)", struct_helper(data.type, "vo_struct_copy_"), data.code), data.type, data.present});
            track_storage(copy.code, copy.type);
            copy.owned = 1;
            return copy;
        }
        return data;
    }
    if (type == TEXT)
        return text_temporary(format("vo_string_copy(%s)", code), NULL);
    if (managed_struct(type)) {
        Value copy = temporary((Value){format("%s(%s)", struct_helper(type, "vo_struct_copy_"), code), type});
        track_storage(copy.code, type);
        copy.owned = 1;
        return copy;
    }
    return (Value){code, type};
}

static Value owned_result(Value storage, const char *guard) {
    Value value = unpack_storage(storage, guard);
    if (managed_value(value.type)) {
        track_storage(storage.code, storage.type);
        value.owned = 1;
    }
    return value;
}

static const char *target_code(Value value) {
    return value.type == EMBEDDED ? value.code : format("vo_weak_target(%s)", value.code);
}

static const char *static_field_symbol(Binding *field) {
    return format("%s_%s", c_symbol("vo_static_", field->declaring_class->name),
                  c_name("", field->name));
}

static const char *static_field_getter(Binding *field) {
    return format("%s_%s", c_symbol("vo_get_static_", field->declaring_class->name),
                  c_name("", field->name));
}

static const char *static_field_state(Binding *field) {
    return format("%s_state", static_field_symbol(field));
}

static const char *static_field_owner(Binding *field) {
    return format("%s_owner", static_field_symbol(field));
}

static const char *static_field_storage_type(Binding *field) {
    if (field->type == OBJECT && field->list_type < 0)
        return "VoValueMap *";
    if (field->type == OBJECT && field->list_type)
        return "VoEmbeddedList *";
    if (field->type == OBJECT)
        return "VoObject *";
    return c_type(field->type);
}

static const char *field_code(Expression *e, const char *receiver) {
    Binding *field = resolve_field(e);
    if (field->static_member)
        return format("(*%s())", static_field_getter(field));
    return format("((%s *)(%s))->%s", c_symbol("vo_class_", field->declaring_class->name),
                  receiver, c_name("vo_field_", e->token.text));
}

static const char *strong_collection_receiver(Expression *expression, Binding *binding) {
    if (expression->kind == VARIABLE)
        return c_name("vo_v_", expression->token.text);
    if (expression->kind == FIELD && binding->static_member) {
        const char *target = format("vo_static_collection_%d", ++temporary_id);
        fprintf(output, "    %s *%s = %s;\n",
                binding->list_type < 0 ? "VoValueMap" : "VoEmbeddedList",
                target, field_code(expression, NULL));
        return target;
    }
    fail("expected a strong collection local or static property");
    return NULL;
}

static const char *callable_field_code(Expression *e, const char *receiver) {
    Binding *field = resolve_field(e);
    return format("((%s *)(%s))->%s",
                  c_symbol("vo_class_", field->declaring_class->name),
                  receiver, c_name("vo_callback_", field->name));
}

static Value lower_field(Expression *e) {
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        StructType *enumeration = find_struct(e->left->token);
        EnumMember *member = find_enum_member(enumeration, e->token.text);
        if (member) {
            require_visible(e->left->token, enumeration->exported);
            return (Value){enum_member_code(enumeration, member), enumeration->type};
        }
        if (enumeration && enumeration->enum_type && equal(e->token.text, "count")) {
            unsigned count = 0;
            require_visible(e->left->token, enumeration->exported);
            for (EnumMember *entry = enumeration->enum_members; entry; entry = entry->next)
                count++;
            return (Value){format("INT64_C(%u)", count), INTEGER};
        }
    }
    Binding *field = resolve_field(e);
    if (field->callable_signature) {
        const char *receiver = NULL;
        if (e->weak_access) {
            Value weak = lower(e->left, WEAK);
            receiver = format("vo_target_%d", ++temporary_id);
            fprintf(output, "    VoObject *%s = %s;\n", receiver, target_code(weak));
            const char *handle = callable_field_code(e, receiver);
            return read_storage(field->callable_signature->type,
                                format("(%s ? %s : (%s){0})", receiver, handle,
                                       c_type(field->callable_signature->type)));
        }
        Binding *local = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        Value parent = local && local->type == OBJECT ?
                       (Value){c_name("vo_v_", local->name), OBJECT} :
                       lower(e->left, OBJECT);
        receiver = parent.code;
        return read_storage(field->callable_signature->type,
                            callable_field_code(e, receiver));
    }
    if (field->static_member) {
        if (field->type == WEAK) {
            Value value = temporary((Value){format("vo_weak_copy(%s)", field_code(e, NULL)), WEAK});
            track_weak(value.code);
            return value;
        }
        Value value = read_storage(field->type, field_code(e, NULL));
        return value;
    }
    const char *receiver;
    const char *result;
    if (!field->declaring_class) {
        Value parent = is_struct_this(e->left) ? (Value){struct_this_code(), current_struct->type} :
                       lower(e->left, INVALID);
        if (nullable(parent))
            fail("use a fallback before accessing a field of a nullable struct result");
        return read_storage(field->type, format("(%s).%s", parent.code,
                                                c_name("vo_field_", field->name)));
    }
    if (!e->weak_access) {
        Binding *local = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        Value parent = local && local->type == OBJECT ?
                       (Value){c_name("vo_v_", local->name), OBJECT} :
                       lower(e->left, OBJECT);
        result = field_code(e, parent.code);
        return read_storage(field->type, result);
    }
    Value weak = lower(e->left, WEAK);
    receiver = format("vo_target_%d", ++temporary_id);
    fprintf(output, "    VoObject *%s = %s;\n", receiver, target_code(weak));
    result = field_code(e, receiver);
    if (field->type == WEAK || field->type == EMBEDDED)
        return (Value){format("(%s ? %s : NULL)", receiver, result), field->type};
    if (has_nullable_storage(field->type))
        return read_storage(field->type, format("(%s ? %s : (%s){0})", receiver, result,
                                                c_type(field->type)));
    Value present = temporary((Value){format("(%s != NULL)", receiver), BOOL});
    int known_present = this_live && e->left->kind == VARIABLE && equal(e->left->token.text, "this");
    Value value;
    if (field->type == TEXT)
        value = text_temporary(format("(%s ? vo_string_copy(%s) : (VoString){0})", receiver, result),
                               present.code);
    else {
        const char *zero = struct_for_type(field->type) ? format("(%s){0}", c_type(field->type)) : "0";
        value = read_storage(field->type, format("(%s ? %s : %s)", receiver, result, zero));
        value.present = present.code;
    }
    value.known_present = known_present;
    return value;
}

static int is_null(Expression *e) {
    return e->kind == LITERAL && equal(e->token.text, "null");
}

static Binding *reference_source(Expression *e, Class *expected, int list_type) {
    Binding *source = object_binding(e);
    if (source->list_type != list_type)
        fail("weak reference requires a matching object or embedded-list type");
    if (list_type ? source->class_type != expected :
        !is_subclass(source->class_type, expected) &&
        !(expected->interface_type && implements_interface(source->class_type, expected)))
        fail("expected weak reference to '%s', got '%s'", expected->name.text,
             source->class_type->name.text);
    return source;
}

/* The returned expression produces one owned handle. Its caller must store or release it. */
static const char *acquire_weak(Expression *e, Class *expected, int list_type) {
    if (!e || is_null(e))
        return "NULL";
    Binding *source = reference_source(e, expected, list_type);
    if (source->type == OBJECT) {
        if (equal(source->name, "this"))
            fail("constructor 'this' cannot escape");
        const char *owner = e->kind == VARIABLE ? c_name("vo_v_", e->token.text) :
                            lower(e, OBJECT).code;
        return format("vo_weak_from_owner((VoObject *)%s)", owner);
    }
    if (source->type == EMBEDDED)
        return format("vo_weak_from_owner(%s)", lower(e, EMBEDDED).code);
    return format("vo_weak_copy(%s)", lower(e, WEAK).code);
}

static void track_weak(const char *slot) {
    const char *entry = format("vo_cleanup_%d", ++temporary_id);
    fprintf(output, "    VoOwner %s;\n    vo_track_weak(&%s, &%s);\n", entry, entry, slot);
}

static const char *function_name(Function *function) {
    if (function->external)
        return function->name.text;
    if (function->specialization_id)
        return format("vo_generic_%u", function->specialization_id);
    if (function->struct_owner)
        return format("%s_%s", c_symbol("vo_sm_", function->struct_owner->name),
                      c_name("method_", function->name.text));
    if (function->owner)
        return format("%s_%s", c_symbol("vo_m_", function->owner->name),
                      c_name("method_", function->name.text));
    return format("%s_%u", c_symbol("vo_f_", function->name), parameter_count(function));
}

static int callable_matches_function(StructType *callable, Function *function) {
    if (callable->callable_result != function->type)
        return 0;
    CallableParameter *signature = callable->callable_parameters;
    Binding *parameter = function->parameters;
    for (; signature && parameter; signature = signature->next, parameter = parameter->next) {
        if (parameter->named_parameter || signature->type != parameter->type)
            return 0;
        if (signature->type == WEAK && signature->class_type != parameter->class_type)
            return 0;
    }
    return !signature && !parameter;
}

static const char *callable_wrapper_name(StructType *callable, Function *function) {
    return c_name("vo_callable_", format("%s_%s", c_symbol("", callable->name),
                                         function_name(function)));
}

static const char *register_callable_wrapper(StructType *callable, Function *function) {
    for (CallableWrapper *wrapper = callable_wrappers; wrapper; wrapper = wrapper->next)
        if (wrapper->callable == callable && wrapper->function == function)
            return callable_wrapper_name(callable, function);
    CallableWrapper *wrapper = allocate(sizeof(*wrapper));
    wrapper->callable = callable;
    wrapper->function = function;
    wrapper->next = callable_wrappers;
    callable_wrappers = wrapper;
    return callable_wrapper_name(callable, function);
}

static void emit_callable_wrappers(void) {
    for (CallableWrapper *wrapper = callable_wrappers; wrapper; wrapper = wrapper->next) {
        StructType *callable = wrapper->callable;
        Function *function = wrapper->function;
        fprintf(output, "static %s %s(VoWeakControl *vo_context",
                c_type(callable->callable_result),
                callable_wrapper_name(callable, function));
        unsigned index = 0;
        for (CallableParameter *parameter = callable->callable_parameters;
             parameter; parameter = parameter->next)
            fprintf(output, ", %s vo_callable_arg_%u", c_type(parameter->type), index++);
        fputs(") {\n    (void)vo_context;\n", output);
        if (function->builtin_console) {
            int writing = function->builtin_console != BUILTIN_CONSOLE_READ_LINE;
            Token name = {NAME, "ConsoleError", 0, NULL, NULL, token_module(function->name)};
            StructType *error = find_struct(name);
            if (!error || !error->exception_type)
                fail("missing built-in ConsoleError type");
            if (writing)
                fprintf(output, "    VoConsoleResult result = vo_console_write(vo_callable_arg_0, %d);\n",
                        function->builtin_console == BUILTIN_CONSOLE_WRITE_ERROR);
            else
                fputs("    VoConsoleResult result = vo_console_read_line();\n", output);
            fprintf(output, "    if (result.operation) %s((%s){vo_string_literal(result.operation), "
                            "result.code, result.offset}, %s, %d);\n",
                    c_symbol("vo_throw_", error->name), c_type(error->type),
                    quoted_source_path(function->name.path), function->name.line);
            if (writing)
                fputs("    return;\n}\n\n", output);
            else
                fprintf(output, "    return (%s){.present = (uint8_t)!result.eof, .value = result.text};\n}\n\n",
                        c_type(NULL_TEXT));
            continue;
        }
        if (function->builtin_process) {
            int indexed = function->builtin_process == BUILTIN_PROCESS_ARGUMENT_AT;
            int setting = function->builtin_process == BUILTIN_PROCESS_SET_EXIT_CODE;
            Token name = {NAME, "ProcessError", 0, NULL, NULL, token_module(function->name)};
            StructType *error = find_struct(name);
            if (!error || !error->exception_type)
                fail("missing built-in ProcessError type");
            fprintf(output, "    VoProcessResult result = %s;\n",
                    setting ? "vo_process_set_exit_code(vo_callable_arg_0)" :
                    indexed ? "vo_process_argument(vo_callable_arg_0)" : "vo_process_count()");
            fprintf(output, "    if (result.operation) %s((%s){vo_string_literal(result.operation), "
                            "result.code}, %s, %d);\n",
                    c_symbol("vo_throw_", error->name), c_type(error->type),
                    quoted_source_path(function->name.path), function->name.line);
            if (setting)
                fputs("    return;\n}\n\n", output);
            else if (indexed)
                fprintf(output, "    return (%s){.present = (uint8_t)result.present, .value = result.text};\n}\n\n",
                        c_type(NULL_TEXT));
            else
                fputs("    return result.count;\n}\n\n", output);
            continue;
        }
        fputs("    ", output);
        if (callable->callable_result != VOID)
            fputs("return ", output);
        fprintf(output, "%s(", function_name(function));
        for (index = 0; index < parameter_count(function); index++)
            fprintf(output, "%svo_callable_arg_%u", index ? ", " : "", index);
        fputs(");\n}\n\n", output);
    }
}

static const char *dispatch_name(Function *root) {
    return format("vo_dispatch_%s", function_name(root));
}

typedef struct {
    Expression *input;
    Binding *parameter;
    unsigned index;
} CallArgument;

static CallArgument *bind_call_arguments(Expression *argument, Function *function, unsigned count) {
    CallArgument *bound = allocate(count * sizeof(*bound));
    unsigned char *seen = allocate(count);
    Binding *positional = function->parameters;
    unsigned position = 0;
    int started_named = 0;
    for (unsigned order = 0; argument; argument = argument->next, order++) {
        Binding *parameter = NULL;
        Expression *input = argument;
        unsigned index = 0;
        if (argument->argument_label) {
            for (Binding *candidate = function->parameters; candidate; candidate = candidate->next, ++index) {
                if (candidate->named_parameter && equal(candidate->name, argument->argument_label)) {
                    parameter = candidate;
                    started_named = 1;
                    break;
                }
            }
        }
        if (!parameter) {
            if (!started_named && positional && !positional->named_parameter) {
                parameter = positional;
                index = position++;
                positional = positional->next;
            } else if (argument->argument_label && (started_named || (positional && positional->named_parameter))) {
                locate(argument->token);
                fail("unknown named argument '%s' to '%s'", argument->argument_label, function->name.text);
            } else if (started_named || (positional && positional->named_parameter)) {
                locate(argument->token);
                fail("expected a named argument to '%s'", function->name.text);
            } else {
                locate(argument->token);
                fail("too many arguments to '%s'", function->name.text);
            }
        }
        if (seen[index]) {
            locate(argument->token);
            fail("duplicate argument '%s' to '%s'", parameter->name, function->name.text);
        }
        if (parameter->named_parameter)
            input = argument->named_value;
        seen[index] = 1;
        bound[order] = (CallArgument){input, parameter, index};
    }
    unsigned index = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
        if (!seen[index]) {
            if (parameter->named_parameter)
                fail("missing named argument '%s' to '%s'", parameter->name, function->name.text);
            fail("too few arguments to '%s'", function->name.text);
        }
    }
    return bound;
}

static const char *lower_arguments(Expression *argument, Function *function, const char *arguments) {
    unsigned count = parameter_count(function);
    CallArgument *bound = bind_call_arguments(argument, function, count);
    const char **values = allocate(count * sizeof(*values));
    for (unsigned order = 0; order < count; order++) {
        Binding *parameter = bound[order].parameter;
        Expression *input = bound[order].input;
        Value value;
        if (parameter->type == CSTRING) {
            Value source = expect(input, TEXT);
            Value copy = text_temporary(format("vo_native_cstring(%s)", source.code), NULL);
            values[bound[order].index] = format("%s.bytes", copy.code);
            continue;
        } else if (parameter->type == NATIVE_BUFFER_ARG || parameter->type == NATIVE_CONST_BUFFER_ARG) {
            Binding *buffer = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("%s argument requires a strong NativeBuffer local", type_name(parameter->type));
            values[bound[order].index] = format("%s->bytes", c_name("vo_v_", buffer->name));
            continue;
        } else if (parameter->type == NATIVE_RESOURCE_ARG) {
            Binding *resource = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!resource || resource->type != OBJECT || resource->list_type != LIST_NATIVE_RESOURCE)
                fail("nativeresource argument requires a strong NativeResource local");
            value = temporary((Value){format("vo_native_resource_borrow(%s)", c_name("vo_v_", resource->name)),
                                      NATIVE_PTR});
        } else if (parameter->type == C_INT || parameter->type == C_SIZE_T) {
            Value source = temporary(expect(input, INTEGER));
            const char *helper = parameter->type == C_INT ? "vo_native_int_arg" : "vo_native_size_arg";
            value = temporary((Value){format("%s(%s)", helper, source.code), parameter->type});
        } else if (parameter->type == WEAK) {
            const char *handle = acquire_weak(input, parameter->class_type,
                                              parameter->list_type);
            value = temporary((Value){handle, WEAK});
            track_weak(value.code);
        } else {
            Value expected = expect(input, parameter->type);
            value = temporary((Value){storage_code(expected, parameter->type, 0), parameter->type});
        }
        values[bound[order].index] = value.code;
    }
    for (unsigned index = 0; index < count; index++)
        arguments = format("%s%s%s", arguments, *arguments ? ", " : "", values[index]);
    return arguments;
}

static Value lower_file_operation(Expression *call, Function *function) {
    int writing = function->builtin_file == BUILTIN_FILE_WRITE;
    int creating = function->builtin_file == BUILTIN_FILE_CREATE;
    int truncating = function->builtin_file == BUILTIN_FILE_TRUNCATE;
    int information = function->builtin_file == BUILTIN_FILE_INFO;
    int create_directory = function->builtin_file == BUILTIN_DIRECTORY_CREATE;
    int list_directory = function->builtin_file == BUILTIN_DIRECTORY_LIST;
    int remove_file = function->builtin_file == BUILTIN_FILE_REMOVE;
    int remove_directory = function->builtin_file == BUILTIN_DIRECTORY_REMOVE;
    int rename_path = function->builtin_file == BUILTIN_PATH_RENAME;
    int read_text_all = function->builtin_file == BUILTIN_FILE_READ_TEXT_ALL;
    int read_text = function->builtin_file == BUILTIN_FILE_READ_TEXT || read_text_all;
    int write_text = function->builtin_file == BUILTIN_FILE_WRITE_TEXT;
    int save_text = function->builtin_file == BUILTIN_FILE_SAVE_TEXT;
    CallArgument *arguments = bind_call_arguments(call->arguments, function,
                                                  creating || information || create_directory || remove_file || remove_directory || read_text_all ? 1 :
                                                  truncating || rename_path || read_text || write_text || save_text ? 2 : writing || list_directory ? 4 : 3);
    if (call->weak_access)
        fail("filesystem %s must be called directly", function->name.text);
    const char *boundary = cleanup_mark();
    Value path = temporary(expect(arguments[0].input, TEXT));
    const char *result = format("vo_file_result_%d", ++temporary_id);
    if (read_text) {
        Value max_bytes = read_text_all ? (Value){"INT64_MAX", INTEGER} :
                                          temporary(expect(arguments[1].input, INTEGER));
        fprintf(output, "    VoFileTextResult %s_text = vo_file_read_text(%s, %s);\n",
                result, path.code, max_bytes.code);
        fprintf(output, "    VoFileResult %s = %s_text.file;\n", result, result);
    } else if (write_text || save_text) {
        Value text = temporary(expect(arguments[1].input, TEXT));
        fprintf(output, "    VoFileResult %s = vo_file_%s_text(%s, %s);\n",
                result, save_text ? "save" : "write", path.code, text.code);
    } else if (remove_file || remove_directory) {
        fprintf(output, "    VoFileResult %s = vo_path_remove(%s, %d);\n",
                result, path.code, remove_directory);
    } else if (rename_path) {
        Value destination = temporary(expect(arguments[1].input, TEXT));
        fprintf(output, "    VoFileResult %s = vo_path_rename(%s, %s);\n",
                result, path.code, destination.code);
    } else if (creating || information || create_directory) {
        fprintf(output, "    VoFileResult %s = vo_%s(%s);\n", result,
                information ? "file_info" : create_directory ? "directory_create" : "file_create", path.code);
    } else if (truncating) {
        Value length = temporary(expect(arguments[1].input, INTEGER));
        fprintf(output, "    VoFileResult %s = vo_file_truncate(%s, %s);\n",
                result, path.code, length.code);
    } else if (list_directory) {
        Expression *input = arguments[1].input;
        Binding *list = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
        if (!list || list->type != OBJECT || list->list_type != value_list_type(TEXT))
            fail("filesystem listDirectory requires a strong local List<string>");
        Value max_entries = temporary(expect(arguments[2].input, INTEGER));
        Value max_bytes = temporary(expect(arguments[3].input, INTEGER));
        fprintf(output, "    VoFileResult %s = vo_directory_list(%s, %s, %s, %s);\n",
                result, path.code, c_name("vo_v_", list->name), max_entries.code, max_bytes.code);
    } else {
        Expression *input = arguments[1].input;
        Binding *buffer = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
        if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
            fail("filesystem %s requires a strong NativeBuffer local", function->name.text);
        Value length = {0};
        if (writing)
            length = temporary(expect(arguments[2].input, INTEGER));
        Value offset = temporary(expect(arguments[writing ? 3 : 2].input, INTEGER));
        fprintf(output, "    VoFileResult %s = vo_file_%s_at(%s, %s, %s%s%s);\n",
                result, writing ? "write" : "read", path.code, c_name("vo_v_", buffer->name),
                writing ? length.code : "", writing ? ", " : "", offset.code);
    }
    Token name = {NAME, "FileError", 0, NULL, NULL, token_module(function->name)};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing filesystem FileError type");
    fprintf(output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "(int64_t)%s.code, (uint8_t)%s.close_failed, (int64_t)%s.close_code}, %s, %d);\n",
            result, c_symbol("vo_throw_", error->name), c_type(error->type), result,
            result, result, result, quoted_source_path(call->token.path), call->token.line);
    Value value;
    if (read_text) {
        cleanup_to(boundary);
        this_live = 0;
        return owned_result(temporary((Value){format("%s_text.text", result), TEXT}), NULL);
    } else if (information) {
        StructType *info = struct_for_type(function->type);
        value = temporary((Value){format("(%s){.%s = (uint8_t)%s.exists, .%s = %s.kind, .%s = %s.size}",
                                           c_type(info->type), c_name("vo_field_", "v_exists"), result,
                                           c_name("vo_field_", "v_kind"), result,
                                           c_name("vo_field_", "v_size"), result), info->type});
    } else {
        value = creating || truncating || create_directory || list_directory ||
                remove_file || remove_directory || rename_path || write_text || save_text ? (Value){"(void)0", VOID} :
                temporary((Value){format("%s.count", result), INTEGER});
    }
    cleanup_to(boundary);
    this_live = 0;
    return value;
}

static Value lower_console_operation(Expression *call, Function *function) {
    int writing = function->builtin_console != BUILTIN_CONSOLE_READ_LINE;
    CallArgument *arguments = bind_call_arguments(call->arguments, function, writing ? 1 : 0);
    if (call->weak_access)
        fail("console %s must be called directly", function->name.text);
    const char *boundary = cleanup_mark();
    const char *result = format("vo_console_result_%d", ++temporary_id);
    if (writing) {
        Value text = temporary(expect(arguments[0].input, TEXT));
        fprintf(output, "    VoConsoleResult %s = vo_console_write(%s, %d);\n", result, text.code,
                function->builtin_console == BUILTIN_CONSOLE_WRITE_ERROR);
    } else {
        fprintf(output, "    VoConsoleResult %s = vo_console_read_line();\n", result);
    }
    Token name = {NAME, "ConsoleError", 0, NULL, NULL, token_module(function->name)};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ConsoleError type");
    fprintf(output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "%s.code, %s.offset}, %s, %d);\n",
            result, c_symbol("vo_throw_", error->name), c_type(error->type),
            result, result, result, quoted_source_path(call->token.path), call->token.line);
    cleanup_to(boundary);
    this_live = 0;
    if (writing)
        return (Value){"(void)0", VOID};
    return owned_result(temporary((Value){
        format("(%s){.present = (uint8_t)!%s.eof, .value = %s.text}",
               c_type(NULL_TEXT), result, result), NULL_TEXT
    }), NULL);
}

static Value lower_process_operation(Expression *call, Function *function) {
    int indexed = function->builtin_process == BUILTIN_PROCESS_ARGUMENT_AT;
    int setting = function->builtin_process == BUILTIN_PROCESS_SET_EXIT_CODE;
    CallArgument *arguments = bind_call_arguments(call->arguments, function, indexed || setting ? 1 : 0);
    if (call->weak_access)
        fail("process %s must be called directly", function->name.text);
    const char *boundary = cleanup_mark();
    const char *result = format("vo_process_result_%d", ++temporary_id);
    if (indexed || setting) {
        Value index = temporary(expect(arguments[0].input, INTEGER));
        fprintf(output, "    VoProcessResult %s = %s(%s);\n", result,
                setting ? "vo_process_set_exit_code" : "vo_process_argument", index.code);
    } else {
        fprintf(output, "    VoProcessResult %s = vo_process_count();\n", result);
    }
    Token name = {NAME, "ProcessError", 0, NULL, NULL, token_module(function->name)};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ProcessError type");
    fprintf(output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "%s.code}, %s, %d);\n",
            result, c_symbol("vo_throw_", error->name), c_type(error->type),
            result, result, quoted_source_path(call->token.path), call->token.line);
    cleanup_to(boundary);
    this_live = 0;
    if (setting)
        return (Value){"(void)0", VOID};
    if (!indexed)
        return temporary((Value){format("%s.count", result), INTEGER});
    return owned_result(temporary((Value){
        format("(%s){.present = (uint8_t)%s.present, .value = %s.text}",
               c_type(NULL_TEXT), result, result), NULL_TEXT
    }), NULL);
}

static void emit_child_process_error(Token token, Module *module, const char *result) {
    Token name = {NAME, "ProcessError", 0, NULL, NULL, module};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ProcessError type");
    fprintf(output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "%s.code}, %s, %d);\n",
            result, c_symbol("vo_throw_", error->name), c_type(error->type),
            result, result, quoted_source_path(token.path), token.line);
}

static void emit_utf8_error(Token token, const char *result) {
    Token module_name = token;
    module_name.text = "native";
    Module *module = module_builtin(module_name);
    Token name = {NAME, "NativeStringError", 0, NULL, NULL, module};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in NativeStringError type");
    fprintf(output, "    if (%s.reason) %s((%s){vo_string_literal(%s.reason), %s.offset}, %s, %d);\n",
            result, c_symbol("vo_throw_", error->name), c_type(error->type),
            result, result, quoted_source_path(token.path), token.line);
}

static Value lower_struct_method(Expression *e, StructType *structure, Type expected) {
    Function *method = resolve_struct_method(e, structure);
    if (method->generic_template)
        method = infer_generic_method(e, method, expected, 1);
    if (is_struct_this(e->left) && current_function == current_struct->constructor)
        fail("constructor 'this' cannot call instance methods");
    const char *scope = cleanup_mark();
    const char *receiver;
    if (method->mutates_receiver) {
        const char *place = struct_place(e->left, 1);
        receiver = format("vo_struct_address_%d", ++temporary_id);
        fprintf(output, "    %s *%s = &%s;\n", c_type(structure->type), receiver, place);
    } else {
        Value snapshot = is_struct_this(e->left) ? read_storage(structure->type, struct_this_code()) :
                         expect(e->left, structure->type);
        receiver = temporary(snapshot).code;
    }
    const char *arguments = lower_arguments(e->arguments, method, receiver);
    const char *call = format("%s(%s)", function_name(method), arguments);
    if (method->type == VOID) {
        fprintf(output, "    %s;\n", call);
        cleanup_to(scope);
        return (Value){"(void)0", VOID};
    }
    Value result = temporary((Value){call, method->type});
    cleanup_to(scope);
    return owned_result(result, NULL);
}

static Value lower_enum_static_method(Expression *e, StructType *enumeration) {
    Function *method = resolve_enum_static_method(e, enumeration);
    if (method) {
        const char *boundary = cleanup_mark();
        const char *arguments = lower_arguments(e->arguments, method, "");
        const char *call = format("%s(%s)", function_name(method), arguments);
        Value result = {call, method->type};
        if (method->type == VOID) {
            fprintf(output, "    %s;\n", call);
            result.code = "(void)0";
        } else {
            result = temporary(result);
        }
        cleanup_to(boundary);
        return owned_result(result, NULL);
    }

    if (equal(e->token.text, "count")) {
        if (e->arguments)
            fail("enum count expects no arguments");
        unsigned count = 0;
        for (EnumMember *member = enumeration->enum_members; member; member = member->next)
            count++;
        return (Value){format("INT64_C(%u)", count), INTEGER};
    }

    if (!equal(e->token.text, "fromInt64") && !equal(e->token.text, "tryFromInt64"))
        fail("enum '%s' has no static method '%s'", enumeration->name.text, e->token.text);
    if (!e->arguments || e->arguments->next || e->arguments->argument_label)
        fail("enum conversion expects one positional int64 argument");

    const char *boundary = cleanup_mark();
    Value source = temporary(expect(e->arguments, INTEGER));
    const char *valid = enum_valid_expression(enumeration, source.code);
    if (equal(e->token.text, "fromInt64")) {
        Token error_name = {NAME, "EnumConversionError", 0, NULL, NULL, NULL, NULL};
        StructType *error = find_struct(error_name);
        if (!error || !error->exception_type)
            fail("missing built-in EnumConversionError type");
        fprintf(output, "    if (!(%s)) %s((%s){0}, %s, %d);\n",
                valid, c_symbol("vo_throw_", error->name), c_type(error->type),
                quoted_source_path(e->token.path), e->token.line);
        Value result = temporary((Value){
            format("(%s)(%s)", c_type(enumeration->type), source.code), enumeration->type
        });
        cleanup_to(boundary);
        return result;
    }

    Type nullable_enum = nullable_type(enumeration->type);
    const char *slot = format("vo_enum_conversion_%u", (unsigned)++temporary_id);
    fprintf(output, "    %s %s = {%s, (%s)(%s)};\n",
            c_type(nullable_enum), slot, valid, c_type(enumeration->type), source.code);
    Value result = unpack_storage((Value){slot, nullable_enum}, NULL);
    cleanup_to(boundary);
    return result;
}

static Value lower_class_static_method(Expression *e, Class *class_type, Type expected) {
    Function *method = resolve_static_method(e, class_type);
    if (method->generic_template)
        method = infer_generic_method(e, method, expected, 1);
    const char *boundary = cleanup_mark();
    const char *arguments = lower_arguments(e->arguments, method, "");
    const char *call = format("%s(%s)", function_name(method), arguments);
    Value result = {call, method->type};
    if (method->type == VOID) {
        fprintf(output, "    %s;\n", call);
        result.code = "(void)0";
    } else {
        result = temporary(result);
    }
    cleanup_to(boundary);
    this_live = 0;
    return owned_result(result, NULL);
}

typedef struct SwitchSubject {
    Value value;
    const char *weak;
    const char *target;
    Class *class_type;
    int is_object;
} SwitchSubject;

typedef struct SwitchPlan {
    SwitchArm *arm;
    const char *condition;
    Class *class_type;
    StructType *struct_type;
} SwitchPlan;

static SwitchSubject lower_switch_subject(Expression *expression) {
    SwitchSubject subject = {0};
    Type type = hint(expression);
    if (type == OBJECT || type == WEAK || type == EMBEDDED) {
        Binding *binding = object_binding(expression);
        subject.is_object = 1;
        subject.class_type = binding->list_type ? NULL : binding->class_type;
        subject.weak = temporary((Value){
            acquire_weak(expression, binding->class_type, binding->list_type), WEAK
        }).code;
        track_weak(subject.weak);
        subject.target = format("vo_switch_target_%u", (unsigned)++temporary_id);
        fprintf(output, "    VoObject *%s = vo_weak_target(%s);\n",
                subject.target, subject.weak);
        subject.value.type = WEAK;
        return subject;
    }

    subject.value = lower(expression, INVALID);
    if (subject.value.type == INVALID || subject.value.type == VOID ||
        subject.value.type == OBJECT || subject.value.type == WEAK ||
        subject.value.type == EMBEDDED)
        fail("switch requires a typed value or object reference");
    subject.value = temporary(subject.value);
    return subject;
}

static EnumMember *enum_pattern_member(StructType *enumeration, SwitchPattern *pattern) {
    Expression *value = pattern->constant;
    if (!value || value->kind != FIELD || value->left->kind != VARIABLE)
        return NULL;
    StructType *owner = find_struct(value->left->token);
    if (owner != enumeration)
        return NULL;
    return find_enum_member(enumeration, value->token.text);
}

static int struct_pattern_irrefutable(SwitchPattern *pattern, StructType *structure) {
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        if (binding->nested &&
            (has_nullable_storage(field->type) ||
             !struct_pattern_irrefutable(binding->nested,
                                         struct_for_type(base_value_type(field->type)))))
            return 0;
    }
    return 1;
}

static int struct_pattern_covers(SwitchPattern *prior, SwitchPattern *current,
                                 StructType *structure) {
    Binding *field = structure->fields;
    SwitchBinding *left = prior->bindings, *right = current->bindings;
    for (; field && left && right; field = field->next, left = left->next, right = right->next) {
        if (!left->nested)
            continue;
        StructType *nested = struct_for_type(base_value_type(field->type));
        if (!right->nested) {
            if (has_nullable_storage(field->type) ||
                !struct_pattern_irrefutable(left->nested, nested))
                return 0;
        } else if (!struct_pattern_covers(left->nested, right->nested, nested)) {
            return 0;
        }
    }
    return 1;
}

static int switch_constant_same(StructType *enumeration, SwitchPattern *left,
                                SwitchPattern *right, StructType *structure) {
    if (left->kind != right->kind)
        return 0;
    if (left->kind == SWITCH_NULL)
        return 1;
    if (left->kind == SWITCH_TYPE)
        return token_module(left->type_name) == token_module(right->type_name) &&
               equal(left->type_name.text, right->type_name.text);
    if (left->kind == SWITCH_STRUCT) {
        StructType *a = find_struct(left->type_name);
        StructType *b = find_struct(right->type_name);
        return a && a == b && struct_pattern_covers(left, right, structure);
    }
    if (left->kind != SWITCH_CONSTANT)
        return 0;
    EnumMember *a = enum_pattern_member(enumeration, left);
    EnumMember *b = enum_pattern_member(enumeration, right);
    if (a || b)
        return a && b && a->value == b->value;
    return left->constant->kind == right->constant->kind &&
           left->constant->token.kind == right->constant->token.kind &&
           equal(left->constant->token.text, right->constant->token.text);
}

static int has_default_pattern(SwitchArm *arms) {
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        if (arm->pattern->kind == SWITCH_DEFAULT)
            return 1;
    return 0;
}

static void validate_struct_pattern(SwitchPattern *pattern, StructType *structure) {
    StructType *matched = find_struct(pattern->type_name);
    if (!structure || !matched || matched != structure || matched->enum_type)
        fail("struct pattern type does not match the switch value");
    require_visible(pattern->type_name, matched->exported);
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next)
        if (binding->nested)
            validate_struct_pattern(binding->nested, struct_for_type(base_value_type(field->type)));
    if (field || binding) {
        unsigned field_count = 0;
        for (field = structure->fields; field; field = field->next)
            field_count++;
        fail("struct pattern for '%s' must bind all %u field(s)",
             structure->name.text, field_count);
    }
}

static void validate_switch_patterns(SwitchArm *arms, SwitchSubject subject,
                                     StructType *enumeration, StructType *structure,
                                     int expression_switch) {
    int has_default = 0, has_null = 0, has_true = 0, has_false = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next) {
        SwitchPattern *pattern = arm->pattern;
        if (has_default)
            fail("switch default arm must be last");
        if (pattern->kind == SWITCH_DEFAULT) {
            has_default = 1;
            continue;
        }
        if (pattern->kind == SWITCH_NULL) {
            if (!subject.is_object && !subject.value.present)
                fail("null pattern requires a nullable value or object reference");
            if (has_null)
                fail("duplicate null pattern");
            has_null = 1;
        } else if (pattern->kind == SWITCH_TYPE) {
            if (!subject.is_object || !subject.class_type)
                fail("runtime type pattern requires a class reference");
            Class *matched = require_class(pattern->type_name);
            if (!is_subclass(matched, subject.class_type) &&
                !is_subclass(subject.class_type, matched))
                fail("type pattern '%s' cannot match '%s'",
                     matched->name.text, subject.class_type->name.text);
        } else if (pattern->kind == SWITCH_STRUCT) {
            validate_struct_pattern(pattern, structure);
        } else {
            if (subject.is_object)
                fail("constant pattern cannot match an object reference");
            if (enumeration) {
                EnumMember *member = enum_pattern_member(enumeration, pattern);
                if (!member) {
                    if (pattern->constant->kind == FIELD && pattern->constant->left->kind == VARIABLE &&
                        find_struct(pattern->constant->left->token) == enumeration)
                        fail("unknown member '%s' of enum '%s'",
                             pattern->constant->token.text, enumeration->name.text);
                    fail("enum switch patterns must name members of '%s'", enumeration->name.text);
                }
                require_visible(pattern->constant->left->token, enumeration->exported);
            } else if (pattern->constant->kind == LITERAL) {
                if (equal(pattern->constant->token.text, "true"))
                    has_true = 1;
                else if (equal(pattern->constant->token.text, "false"))
                    has_false = 1;
            }
        }
        for (SwitchArm *prior = arms; prior != arm; prior = prior->next)
            if (switch_constant_same(enumeration, prior->pattern, pattern, structure))
                fail("duplicate switch pattern");
    }

    if (enumeration && enumeration->flags_type && !has_default)
        fail("flags switch requires a default arm");
    if (expression_switch && !has_default) {
        if (enumeration) {
            for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
                int found = 0;
                for (SwitchArm *arm = arms; arm; arm = arm->next)
                    if (enum_pattern_member(enumeration, arm->pattern) == member)
                        found = 1;
                if (!found)
                    fail("non-exhaustive switch expression for enum '%s'", enumeration->name.text);
            }
            if (subject.value.present && !has_null)
                fail("nullable enum switch expression must include 'case null'");
        } else if (!subject.is_object && subject.value.type == BOOL) {
            if (!has_true || !has_false || (subject.value.present && !has_null))
                fail("non-exhaustive bool switch expression");
        } else {
            fail("switch expression requires a default arm");
        }
    } else if (!expression_switch && !has_default && enumeration) {
        for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
            int found = 0;
            for (SwitchArm *arm = arms; arm; arm = arm->next)
                if (enum_pattern_member(enumeration, arm->pattern) == member)
                    found = 1;
            if (!found)
                fail("non-exhaustive switch statement for enum '%s'", enumeration->name.text);
        }
        if (subject.value.present && !has_null)
            fail("nullable enum switch statement must include 'case null'");
    }
}

static const char *emit_type_match(const char *target, Class *matched) {
    const char *check = format("vo_type_match_%u", (unsigned)++temporary_id);
    if (matched->interface_type) {
        InterfaceCast *entry = interface_casts;
        while (entry && entry->type != matched)
            entry = entry->next;
        if (!entry) {
            entry = allocate(sizeof(*entry));
            *entry = (InterfaceCast){matched, interface_casts};
            interface_casts = entry;
        }
        fprintf(output, "    uint8_t %s = %s && %s(%s);\n", check, target,
                c_symbol("vo_cast_interface_", matched->name), target);
    } else {
        const char *type = format("vo_type_info_%u", (unsigned)++temporary_id);
        fprintf(output, "    uint8_t %s = 0;\n"
                        "    for (const VoTypeInfo *%s = %s ? %s->type : NULL; %s; %s = %s->base_type)\n"
                        "        if (%s == &%s_type) %s = 1;\n",
                check, type, target, target, type, type, type,
                type, c_symbol("vo_class_", matched->name), check);
    }
    return check;
}

static const char *struct_pattern_condition(SwitchPattern *pattern, StructType *structure,
                                            const char *value, const char *condition) {
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        if (!binding->nested)
            continue;
        const char *member = format("(%s).%s", value, c_name("vo_field_", field->name));
        if (has_nullable_storage(field->type)) {
            condition = format("(%s && (%s).present)", condition, member);
            member = format("(%s).value", member);
        }
        condition = struct_pattern_condition(binding->nested,
                                             struct_for_type(base_value_type(field->type)),
                                             member, condition);
    }
    return condition;
}

static SwitchPlan *prepare_switch(SwitchArm *arms, SwitchSubject subject,
                                  StructType *enumeration, StructType *structure) {
    size_t count = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        count++;
    SwitchPlan *plans = allocate((count ? count : 1) * sizeof(*plans));
    size_t index = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next, index++) {
        SwitchPattern *pattern = arm->pattern;
        plans[index].arm = arm;
        if (pattern->kind == SWITCH_DEFAULT)
            continue;
        if (pattern->kind == SWITCH_NULL) {
            plans[index].condition = subject.is_object ?
                format("(%s == NULL)", subject.target) :
                format("!(%s)", subject.value.present);
        } else if (pattern->kind == SWITCH_TYPE) {
            Class *matched = require_class(pattern->type_name);
            plans[index].class_type = matched;
            plans[index].condition = emit_type_match(subject.target, matched);
        } else if (pattern->kind == SWITCH_STRUCT) {
            plans[index].struct_type = structure;
            plans[index].condition = struct_pattern_condition(
                pattern, structure, subject.value.code,
                subject.value.present ? subject.value.present : "1");
        } else {
            Value value = expect(pattern->constant, subject.value.type);
            plans[index].condition = value_equality(subject.value, value);
        }
    }
    return plans;
}

static void emit_struct_pattern_bindings(SwitchPattern *pattern, StructType *structure,
                                         const char *value) {
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        const char *field_code = format("(%s).%s", value, c_name("vo_field_", field->name));
        if (binding->nested) {
            if (has_nullable_storage(field->type))
                field_code = format("(%s).value", field_code);
            emit_struct_pattern_bindings(binding->nested,
                                         struct_for_type(base_value_type(field->type)), field_code);
        } else if (!equal(binding->name.text, "_")) {
            const char *slot = c_name("vo_v_", binding->name.text);
            Value copy = read_storage(field->type, field_code);
            fprintf(output, "    %s %s = %s;\n", c_type(field->type), slot,
                    storage_code(copy, field->type, 1));
            track_storage(slot, field->type);
            bind(binding->name.text, field->type);
        }
    }
}

static void emit_switch_bindings(SwitchPlan *plan, SwitchSubject subject) {
    SwitchPattern *pattern = plan->arm->pattern;
    if (pattern->kind == SWITCH_TYPE && pattern->binding.text) {
        const char *slot = c_name("vo_v_", pattern->binding.text);
        fprintf(output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot, subject.weak);
        track_weak(slot);
        bind(pattern->binding.text, WEAK);
        locals->class_type = plan->class_type;
        return;
    }
    if (pattern->kind == SWITCH_STRUCT) {
        emit_struct_pattern_bindings(pattern, plan->struct_type, subject.value.code);
    }
}

static Type switch_result_type(SwitchArm *arms, Type expected) {
    if (expected != INVALID && expected != VOID)
        return expected;
    for (SwitchArm *arm = arms; arm; arm = arm->next) {
        Type type = probe_value_type(arm->result, INVALID);
        if (type != INVALID && type != VOID)
            return type;
    }
    fail("switch expression arms must produce a value");
    return INVALID;
}

static Value lower_switch_expression(Expression *expression, Type expected) {
    Type result_type = switch_result_type(expression->switch_arms, expected);
    const char *result = format("vo_switch_result_%u", (unsigned)++temporary_id);
    fprintf(output, "    %s %s = {0};\n", c_type(result_type), result);
    track_storage(result, result_type);

    const char *subject_scope = cleanup_mark();
    SwitchSubject subject = lower_switch_subject(expression->left);
    StructType *enumeration = subject.is_object ? NULL : struct_for_type(subject.value.type);
    if (enumeration && !enumeration->enum_type)
        enumeration = NULL;
    StructType *structure = subject.is_object ? NULL : struct_for_type(subject.value.type);
    if (structure && structure->enum_type)
        structure = NULL;
    validate_switch_patterns(expression->switch_arms, subject, enumeration, structure, 1);
    size_t count = 0;
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next)
        count++;
    SwitchPlan *plans = prepare_switch(expression->switch_arms, subject, enumeration, structure);
    int opened = 0;
    for (size_t i = 0; i < count; ++i) {
        SwitchArm *arm = plans[i].arm;
        if (arm->pattern->kind == SWITCH_DEFAULT) {
            fputs(opened ? "    else {\n" : "    {\n", output);
        } else {
            fprintf(output, opened ? "    else if (%s) {\n" : "    if (%s) {\n",
                    plans[i].condition);
        }
        opened = 1;
        const char *arm_scope = cleanup_mark();
        Binding *arm_locals = locals;
        emit_switch_bindings(&plans[i], subject);
        Value value = expect(arm->result, result_type);
        fprintf(output, "    %s = %s;\n", result, storage_code(value, result_type, 1));
        cleanup_to(arm_scope);
        locals = arm_locals;
        fputs("    }\n", output);
    }
    cleanup_to(subject_scope);
    Value output_value = unpack_storage((Value){result, result_type}, NULL);
    if (managed_value(output_value.type))
        output_value.owned = 1;
    return output_value;
}

static const char *constructor_arguments(Class *class_type, int list, Expression *argument) {
    if (!list && class_type->constructor)
        return lower_arguments(argument, class_type->constructor, "");
    if (argument)
        fail("this constructor expects no arguments");
    return "";
}

static void call_constructor(Class *class_type, const char *object, const char *arguments) {
    fprintf(output, "    %s(%s%s%s);\n", function_name(class_type->constructor), object,
            *arguments ? ", " : "", arguments);
}

static void emit_class_field_defaults(Class *class_type, const char *object) {
    if (class_type->base)
        emit_class_field_defaults(class_type->base, format("(&%s->base)", object));
    for (Binding *field = class_type->fields; field; field = field->next) {
        const char *value = value_default_code(field->type);
        if (value)
            fprintf(output, "    %s->%s = %s;\n", object,
                    c_name("vo_field_", field->name), value);
    }
}

static const char *stage_object(Class *class_type, const char **entry) {
    const char *type = c_symbol("vo_class_", class_type->name);
    const char *object = format("vo_constructed_%d", ++temporary_id);
    *entry = format("vo_staged_owner_%d", ++temporary_id);
    fprintf(output, "    VoOwner %s;\n    %s *%s = vo_new_owner(&%s, &%s_type);\n",
            *entry, type, object, *entry, type);
    emit_class_field_defaults(class_type, object);
    return object;
}

static Value lower_method(Expression *e, Binding *receiver, Type expected) {
    Function *method = resolve_method(e, receiver);
    if (method->generic_template)
        method = infer_generic_method(e, method, expected, 1);
    const char *result = NULL, *present = NULL;
    if (method->type != VOID) {
        result = format("vo_method_result_%d", ++temporary_id);
        fprintf(output, "    %s %s = {0};\n", c_type(method->type), result);
        if (e->weak_access) {
            present = format("vo_method_present_%d", ++temporary_id);
            fprintf(output, "    uint8_t %s = 0;\n", present);
        }
    }
    const char *outer = cleanup_mark();
    const char *handle = acquire_weak(e->left, receiver->class_type, 0);
    Value held = temporary((Value){handle, WEAK});
    track_weak(held.code);
    if (e->weak_access)
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held.code);
    const char *argument_scope = cleanup_mark();
    const char *arguments = lower_arguments(e->arguments, method, held.code);
    if (e->weak_access)
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held.code);
    if (present)
        fprintf(output, "    %s = 1;\n", present);
    if (result)
        fprintf(output, "    %s = ", result);
    else
        fputs("    ", output);
    fprintf(output, "%s(%s);\n",
            method->virtual_root ? dispatch_name(method->virtual_root) : function_name(method),
            arguments);
    if (e->weak_access)
        fputs("    }\n", output);
    cleanup_to(argument_scope);
    if (e->weak_access)
        fputs("    }\n", output);
    cleanup_to(outer);
    this_live = 0;
    return owned_result((Value){result ? result : "(void)0", method->type}, present);
}

static const char *map_entry_type(MapType *type) {
    return format("vo_map_entry_%d", -type->id);
}

static Value lower_set_combine(Expression *e, Binding *binding, const char *operation) {
    Expression *right = e->arguments;
    Expression *destination = right ? right->next : NULL;
    if (!destination || destination->next || right->argument_label || destination->argument_label)
        fail("%s expects a set and a destination set as positional arguments", e->token.text);
    MapType *source_type = map_type(binding->list_type);
    int embedded = source_type->key == EMBEDDED;
    int destination_type = binding->list_type;
    if (embedded && !is_null(destination)) {
        Binding *target = object_binding(destination);
        MapType *target_type = target->list_type < 0 ? map_type(target->list_type) : NULL;
        if (!target_type || target_type->key != WEAK || target_type->value != VOID ||
            target_type->key_referent != source_type->key_referent)
            fail("embedded set algebra requires a weak set destination with the same element type");
        destination_type = target->list_type;
    }
    const char *outer = cleanup_mark();
    const char *held = NULL;
    const char *left = e->weak_access ? NULL : strong_collection_receiver(e->left, binding);
    if (e->weak_access) {
        held = temporary((Value){acquire_weak(e->left, NULL, binding->list_type), WEAK}).code;
        track_weak(held);
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
        left = format("(VoValueMap *)vo_weak_target(%s)", held);
    }
    const char *arguments = cleanup_mark();
    const char *other = temporary((Value){acquire_weak(right, NULL, binding->list_type), WEAK}).code;
    track_weak(other);
    const char *target = temporary((Value){acquire_weak(destination, NULL, destination_type), WEAK}).code;
    track_weak(target);
    fprintf(output, "    if (%s && vo_weak_target(%s) && vo_weak_target(%s))\n"
                    "        vo_set_require(vo_set_combine%s(%s, (VoValueMap *)vo_weak_target(%s),\n"
                    "                                      (VoValueMap *)vo_weak_target(%s), %s));\n",
            left, other, target, embedded ? "_embedded" : "", left, other, target, operation);
    cleanup_to(arguments);
    if (held)
        fputs("    }\n", output);
    cleanup_to(outer);
    return (Value){"(void)0", VOID};
}

static void lower_map_embedded_store(MapType *map, Expression *creation, const char *receiver,
                                     const char *held, const char *staged, const char *weak_key, int replacing) {
    Class *class_type = map->referent;
    const char *check = map->key == WEAK ?
        format("vo_map_check_weak_embedded(%s, &%s, %d)", receiver, weak_key, replacing) :
        format("vo_map_check_embedded(%s, &%s.key, %d)", receiver, staged, replacing);
    if (map->key == EMBEDDED)
        fprintf(output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
    fprintf(output, "    vo_map_require(%s);\n", check);
    const char *arguments = constructor_arguments(class_type, 0, creation->arguments);
    if (held)
        fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
    if (map->key == EMBEDDED)
        fprintf(output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
    fprintf(output, "    vo_map_require(%s);\n", check);
    const char *entry;
    const char *object = stage_object(class_type, &entry);
    if (class_type->constructor) {
        const char *guard = format("vo_map_constructing_owner_%d", ++temporary_id);
        const char *weak = format("vo_map_constructing_weak_%d", ++temporary_id);
        fprintf(output, "    VoWeakControl *%s = vo_weak_from_owner((VoObject *)%s);\n"
                        "    VoOwner %s;\n"
                        "    vo_map_begin_construction(&%s, &%s);\n",
                weak, receiver, guard, guard, weak);
        call_constructor(class_type, object, arguments);
        fputs("    vo_release_owner();\n", output);
        if (held)
            fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
    }
    if (map->key == WEAK) {
        fprintf(output, "    vo_map_require(vo_map_put_weak_embedded(%s, &%s.header, offsetof(%s, weak_entry), &%s, &%s, %d));\n",
                receiver, staged, map_entry_type(map), weak_key, entry, replacing);
    } else {
        if (map->key == EMBEDDED)
            fprintf(output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
        fprintf(output, "    vo_map_require(vo_map_put_embedded(%s, &%s.key, &%s.header, &%s, %d));\n",
                receiver, staged, staged, entry, replacing);
        clear_moved_storage(format("%s.key", staged), map->key);
    }
    if (held) {
        if (class_type->constructor)
            fputs("    } else vo_release_owner();\n", output);
        fputs("    }\n", output);
    }
}

static void lower_map_embedded_key_store(MapType *map, Expression *creation, Expression *value,
                                         const char *receiver, const char *observation,
                                         const char *staged, const char *result) {
    if (!creation || creation->kind != NEW_OBJECT || creation->list_type ||
        require_class(creation->token) != map->key_referent)
        fail("embedded collection key expects new %s(...)", map->key_referent->name.text);
    require_concrete(map->key_referent);
    fprintf(output, "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_arguments = constructor_arguments(map->key_referent, 0, creation->arguments);
    fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_owner;
    const char *key_object = stage_object(map->key_referent, &key_owner);
    fprintf(output, "    %s.key = (VoObject *)%s;\n", staged, key_object);
    if (map->key_referent->constructor) {
        const char *weak = format("vo_key_construction_weak_%d", ++temporary_id);
        const char *guard = format("vo_key_construction_owner_%d", ++temporary_id);
        const char *active = format("vo_key_construction_active_%d", ++temporary_id);
        fprintf(output, "    VoWeakControl *%s = vo_weak_copy(%s);\n"
                        "    VoOwner %s = {0};\n"
                        "    int %s = vo_map_begin_construction_if_live(&%s, &%s);\n",
                weak, observation, guard, active, guard, weak);
        call_constructor(map->key_referent, key_object, key_arguments);
        fprintf(output, "    if (%s) vo_release_owner();\n", active);
    }
    fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);

    if (map->value == VOID) {
        fprintf(output, "    if (%s) vo_set_require(vo_set_add_embedded(%s, &%s.key, &%s.header, &%s, &%s));\n",
                receiver, receiver, staged, staged, key_owner, result);
        return;
    }

    if (map->value == EMBEDDED) {
        if (!value || value->kind != NEW_OBJECT || value->list_type ||
            require_class(value->token) != map->referent)
            fail("embedded map value expects new %s(...)", map->referent->name.text);
        require_concrete(map->referent);
        const char *value_arguments = constructor_arguments(map->referent, 0, value->arguments);
        fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_check_embedded_key(%s));\n",
                receiver, observation, receiver, receiver);
        const char *value_owner;
        const char *value_object = stage_object(map->referent, &value_owner);
        if (map->referent->constructor) {
            const char *weak = format("vo_value_construction_weak_%d", ++temporary_id);
            const char *guard = format("vo_value_construction_owner_%d", ++temporary_id);
            const char *active = format("vo_value_construction_active_%d", ++temporary_id);
            fprintf(output, "    VoWeakControl *%s = vo_weak_copy(%s);\n"
                            "    VoOwner %s = {0};\n"
                            "    int %s = vo_map_begin_construction_if_live(&%s, &%s);\n",
                    weak, observation, guard, active, guard, weak);
            call_constructor(map->referent, value_object, value_arguments);
            fprintf(output, "    if (%s) vo_release_owner();\n", active);
        }
        fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_put_embedded_key(%s, &%s.key, &%s.header, &%s, &%s, 1));\n",
                receiver, observation, receiver, receiver, staged, staged, key_owner, value_owner);
        return;
    }

    if (map->value == WEAK) {
        const char *weak_value = temporary((Value){acquire_weak(value, map->referent, LIST_NONE), WEAK}).code;
        track_weak(weak_value);
        fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_put_embedded_key_weak(%s, &%s.key, &%s.header, &%s, offsetof(%s, value), &%s));\n",
                receiver, observation, receiver, receiver, staged, staged, key_owner,
                map_entry_type(map), weak_value);
        return;
    }

    Value stored = expect(value, map->value);
    const char *value_slot = format("%s.value", staged);
    fprintf(output, "    %s.value = %s;\n", staged, storage_code(stored, map->value, 1));
    track_storage(value_slot, map->value);
    fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_map_require(vo_map_put_embedded_key(%s, &%s.key, &%s.header, &%s, NULL, 1));\n",
            receiver, observation, receiver, receiver, staged, staged, key_owner);
    if (managed_value(map->value))
        fprintf(output, "    if (%s) %s = (%s){0};\n",
                receiver, value_slot, c_type(map->value));
}

static Value lower_map_operation(Expression *e, Binding *binding, Expression *replacement) {
    MapType *map = map_type(binding->list_type);
    int indexed = e->kind == INDEX;
    int set = map->value == VOID;
    const char *kind = set ? "set" : "map";
    if (set) {
        if (equal(e->token.text, "union"))
            return lower_set_combine(e, binding, "VO_SET_UNION");
        if (equal(e->token.text, "intersection"))
            return lower_set_combine(e, binding, "VO_SET_INTERSECTION");
        if (equal(e->token.text, "difference"))
            return lower_set_combine(e, binding, "VO_SET_DIFFERENCE");
    }
    int adding = set && equal(e->token.text, "add");
    int reading = indexed && !replacement;
    int inserting = !set && !indexed && equal(e->token.text, "insert");
    int embedded = map->value == EMBEDDED;
    int embedded_key_store = map->key == EMBEDDED && (adding || inserting);
    int replacing = !indexed && embedded && equal(e->token.text, "replace");
    int storing = inserting || replacing || replacement;
    int removing = !indexed && equal(e->token.text, "remove");
    int checking = !indexed && equal(e->token.text, set ? "contains" : "containsKey");
    int counting = !indexed && equal(e->token.text, "count");
    int empty = !indexed && equal(e->token.text, "isEmpty");
    int clearing = !indexed && equal(e->token.text, "clear");
    int pruning = !indexed && map->value == WEAK && equal(e->token.text, "removeExpired");
    Expression *key = indexed ? e->right : e->arguments;
    if (!indexed && !storing && !removing && !checking && !counting && !empty && !clearing && !pruning && !adding)
        fail("unknown %s method '%s'", kind, e->token.text);
    if (replacement && embedded)
        fail("embedded map elements require insert or replace with a constructor");
    if (!indexed) {
        unsigned count = 0;
        for (Expression *arg = key; arg; arg = arg->next) {
            if (arg->argument_label)
                fail("%s methods use positional arguments", kind);
            ++count;
        }
        unsigned expected = storing ? 2 : removing || checking || adding ? 1 : 0;
        if (count != expected)
            fail("%s method '%s' expects %u argument(s)", kind, e->token.text, expected);
    }
    if (embedded && storing) {
        Expression *creation = key->next;
        if (creation->kind != NEW_OBJECT || creation->list_type ||
            require_class(creation->token) != map->referent)
            fail("embedded map %s expects a key and new %s(...)", e->token.text, map->referent->name.text);
        require_concrete(map->referent);
    }
    Type type = reading ? map->value : checking || removing || empty || adding ? BOOL :
                counting || pruning ? INTEGER : VOID;
    const char *result = NULL, *present = NULL;
    if (type != VOID) {
        result = format("vo_map_result_%d", ++temporary_id);
        fprintf(output, "    %s %s = {0};\n", c_type(type), result);
        if (type == WEAK)
            track_weak(result);
        else
            track_storage(result, type);
        if (type != WEAK && type != EMBEDDED && (reading || e->weak_access)) {
            present = format("vo_map_present_%d", ++temporary_id);
            fprintf(output, "    uint8_t %s = 0;\n", present);
        }
    }
    const char *scope = cleanup_mark();
    const char *held = NULL;
    const char *receiver = e->weak_access ? NULL : strong_collection_receiver(e->left, binding);
    if (e->weak_access) {
        held = temporary((Value){acquire_weak(e->left, NULL, binding->list_type), WEAK}).code;
        track_weak(held);
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
        receiver = format("vo_map_target_%d", ++temporary_id);
    }
    const char *key_scope = cleanup_mark();
    const char *entry_type = map_entry_type(map);
    const char *staged = NULL;
    const char *weak_key = NULL;
    const char *observation = NULL;
    if (embedded_key_store) {
        observation = temporary((Value){
            held ? format("vo_weak_copy(%s)", held) :
                   format("vo_weak_from_owner((VoObject *)%s)", receiver), WEAK}).code;
        track_weak(observation);
    }
    if (key) {
        staged = format("vo_map_staged_%d", ++temporary_id);
        if (map->key == WEAK) {
            weak_key = temporary((Value){acquire_weak(key, map->key_referent, LIST_NONE), WEAK}).code;
            track_weak(weak_key);
            fprintf(output, "    %s %s = {.key = %s};\n", entry_type, staged, weak_key);
        } else if (map->key == EMBEDDED && !embedded_key_store) {
            weak_key = temporary((Value){acquire_weak(key, map->key_referent, LIST_NONE), WEAK}).code;
            track_weak(weak_key);
            fprintf(output, "    %s %s = {.key = (VoObject *)vo_weak_target(%s)};\n",
                    entry_type, staged, weak_key);
        } else if (map->key == EMBEDDED) {
            fprintf(output, "    %s %s = {0};\n", entry_type, staged);
        } else {
            Value key_value = expect(key, map->key);
            fprintf(output, "    %s %s = {.key = %s};\n", entry_type, staged,
                    storage_code(key_value, map->key, 1));
            track_storage(format("%s.key", staged), map->key);
        }
    }
    if (held) {
        fprintf(output, "    VoValueMap *%s = (VoValueMap *)vo_weak_target(%s);\n", receiver, held);
        fprintf(output, "    if (%s) {\n", receiver);
    }
    const char *match_scope = cleanup_mark();
    if (embedded_key_store) {
        lower_map_embedded_key_store(map, key, inserting ? key->next : NULL,
                                     receiver, observation, staged, result);
    } else if (adding) {
        if (weak_key)
            fprintf(output, "    vo_set_require(vo_set_add_weak(%s, &%s.header, offsetof(%s, weak_entry), &%s, &%s));\n",
                    receiver, staged, entry_type, weak_key, result);
        else
            fprintf(output, "    vo_set_require(vo_set_add(%s, &%s.key, &%s.header, &%s));\n",
                    receiver, staged, staged, result);
        if (managed_value(map->key)) {
            fprintf(output, "    if (%s) {\n", result);
            clear_moved_storage(format("%s.key", staged), map->key);
            fputs("    }\n", output);
        }
    } else if (storing && embedded) {
        lower_map_embedded_store(map, key->next, receiver, held, staged, weak_key, replacing);
    } else if (storing) {
        Expression *input = inserting ? key->next : replacement;
        const char *weak = NULL;
        const char *value_slot = format("%s.value", staged);
        if (map->value == WEAK) {
            weak = temporary((Value){acquire_weak(input, map->referent, LIST_NONE), WEAK}).code;
            track_weak(weak);
        } else {
            Value value = expect(input, map->value);
            fprintf(output, "    %s.value = %s;\n", staged, storage_code(value, map->value, 1));
            track_storage(value_slot, map->value);
        }
        if (held)
            fprintf(output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
        const char *weak_live = NULL;
        if (map->key == WEAK && weak_key && weak) {
            fprintf(output, "    vo_map_require(vo_map_put_weak_pair(%s, &%s.header, %d, offsetof(%s, weak_entry), &%s, offsetof(%s, value), &%s));\n",
                    receiver, staged, inserting, entry_type, weak_key, entry_type, weak);
        } else if (map->key == WEAK && weak_key) {
            fprintf(output, "    vo_map_require(vo_map_put_weak_key(%s, &%s.header, %d, offsetof(%s, weak_entry), &%s));\n",
                    receiver, staged, inserting, entry_type, weak_key);
        } else if (map->key == EMBEDDED) {
            fprintf(output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
            fprintf(output, "    vo_map_require(vo_map_update_embedded_key(%s, &%s.key, &%s.header, %s, %s));\n",
                    receiver, staged, staged,
                    weak ? format("offsetof(%s, value)", entry_type) : "0",
                    weak ? format("&%s", weak) : "NULL");
        } else if (weak) {
            weak_live = format("vo_map_value_live_%d", ++temporary_id);
            fprintf(output, "    int %s = vo_weak_target(%s) != NULL;\n", weak_live, weak);
            fprintf(output, "    vo_map_require(vo_map_put_weak(%s, &%s.key, &%s.header, %d, offsetof(%s, value), &%s));\n",
                    receiver, staged, staged, inserting, entry_type, weak);
        } else {
            fprintf(output, "    vo_map_require(vo_map_put(%s, &%s.key, &%s.header, %d));\n",
                    receiver, staged, staged, inserting);
        }
        if (weak_live && managed_value(map->key))
            fprintf(output, "    if (%s) {\n", weak_live);
        clear_moved_storage(format("%s.key", staged), map->key);
        if (weak_live && managed_value(map->key))
            fputs("    }\n", output);
        clear_moved_storage(value_slot, map->value);
        if (held)
            fputs("    }\n", output);
    } else if (reading) {
        const char *found = format("vo_map_found_%d", ++temporary_id);
        fprintf(output, "    %s *%s = %s(%s *)vo_map_at(%s, &%s.key)%s;\n    if (%s) {\n",
                entry_type, found, weak_key ? format("vo_weak_target(%s) ? ", weak_key) : "",
                entry_type, receiver, staged, weak_key ? " : NULL" : "", found);
        if (type == WEAK) {
            fprintf(output, "    if (%s->value) %s = vo_weak_copy(%s->value->block);\n", found, result, found);
        } else if (type == EMBEDDED) {
            fprintf(output, "    %s = %s->header.owned;\n", result, found);
        } else {
            const char *read_scope = cleanup_mark();
            Value copy = read_storage(type, format("%s->value", found));
            fprintf(output, "    %s = %s;\n    %s = 1;\n", result, storage_code(copy, type, 1), present);
            cleanup_to(read_scope);
        }
        fputs("    }\n", output);
    } else if (removing) {
        fprintf(output, "    %s = %svo_map_remove(%s, &%s.key);\n", result,
                weak_key ? format("vo_weak_target(%s) && ", weak_key) : "", receiver, staged);
    } else if (checking) {
        fprintf(output, "    %s = %svo_map_at(%s, &%s.key) != NULL;\n", result,
                weak_key ? format("vo_weak_target(%s) && ", weak_key) : "", receiver, staged);
    } else if (counting || empty) {
        fprintf(output, "    %s = %s%s->count;\n", result, counting ? "(int64_t)" : "!", receiver);
    } else if (pruning) {
        fprintf(output, "    %s = vo_map_remove_expired(%s, offsetof(%s, value));\n",
                result, receiver, entry_type);
    } else {
        fprintf(output, "    vo_map_clear(%s);\n", receiver);
    }
    if (present && !reading)
        fprintf(output, "    %s = 1;\n", present);
    cleanup_to(match_scope);
    if (held)
        fputs("    }\n", output);
    cleanup_to(key_scope);
    if (held)
        fputs("    }\n", output);
    cleanup_to(scope);
    if (embedded && (storing || removing || clearing))
        this_live = 0;
    Value value = unpack_storage((Value){result ? result : "(void)0", type}, present);
    value.owned = managed_value(value.type);
    return value;
}

static Value lower_stored_list(Expression *e, Binding *binding, Expression *replacement) {
    Type type = binding->list_type == LIST_WEAK ? WEAK : list_element_type(binding->list_type);
    int reading = e->kind == INDEX && !replacement;
    int adding = e->kind == METHOD && equal(e->token.text, "add");
    int inserting = e->kind == METHOD && equal(e->token.text, "insertAt");
    int replacing = e->kind == METHOD && equal(e->token.text, "replaceAt");
    int removing = e->kind == METHOD && equal(e->token.text, "removeAt");
    int pruning = e->kind == METHOD && type == WEAK && equal(e->token.text, "removeExpired");
    int joining = e->kind == METHOD && equal(e->token.text, "join");
    int contains = e->kind == METHOD && equal(e->token.text, "contains");
    int last_index = e->kind == METHOD && equal(e->token.text, "lastIndexOf");
    int index_of = last_index || (e->kind == METHOD && equal(e->token.text, "indexOf"));
    int remove_match = e->kind == METHOD && equal(e->token.text, "remove");
    int remove_all = e->kind == METHOD && equal(e->token.text, "removeAll");
    int searching = contains || index_of || remove_match || remove_all;
    Expression *index = e->kind == INDEX ? e->right : removing || inserting || replacing ? e->arguments : NULL;
    Expression *input = adding ? e->arguments : replacement;
    if (!reading && !replacement && !adding && !removing && !pruning && !joining && !inserting && !replacing && !searching)
        fail("unknown list method '%s'", e->token.text);
    if ((adding || removing) && (!e->arguments || e->arguments->next))
        fail("'%s' expects one argument", e->token.text);
    if (pruning && e->arguments)
        fail("removeExpired expects no arguments");
    if (joining && (!e->arguments || e->arguments->next || e->arguments->argument_label))
        fail("join expects one positional string separator");
    if (searching && (!e->arguments || e->arguments->next || e->arguments->argument_label))
        fail("%s expects one positional search value", e->token.text);
    if (inserting || replacing) {
        if (!index || !index->next || index->next->next ||
            index->argument_label || index->next->argument_label)
            fail("%s expects an index and a value as positional arguments", e->token.text);
        input = index->next;
    }

    Type output_type = reading ? type : joining ? TEXT : contains || remove_match ? BOOL :
                       pruning || index_of || remove_all ? INTEGER : VOID;
    const char *result = NULL;
    const char *present = NULL;
    if (output_type != VOID) {
        result = format("vo_stored_result_%d", ++temporary_id);
        fprintf(output, "    %s %s = %s;\n", c_type(output_type), result, index_of ? "-1" : "{0}");
        if (output_type == WEAK)
            track_weak(result);
        else
            track_storage(result, output_type);
        if (e->weak_access && output_type != WEAK) {
            present = format("vo_stored_present_%d", ++temporary_id);
            fprintf(output, "    uint8_t %s = 0;\n", present);
        }
    }

    const char *scope = cleanup_mark();
    const char *list = e->weak_access ? NULL : strong_collection_receiver(e->left, binding);
    const char *held = NULL;
    if (e->weak_access) {
        held = temporary((Value){acquire_weak(e->left, binding->class_type, binding->list_type), WEAK}).code;
        track_weak(held);
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
        list = format("vo_stored_list_%d", ++temporary_id);
        fprintf(output, "    VoEmbeddedList *%s;\n", list);
    }
    const char *operands = cleanup_mark();
    const char *position = NULL;
    if (index) {
        Value offset = temporary(expect(index, INTEGER));
        if (held)
            fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        position = format("vo_position_%d", ++temporary_id);
        fprintf(output, "    size_t %s = vo_list_index(%s);\n", position, offset.code);
        if (replacement || replacing)
            fprintf(output, "    (void)vo_list_stored_at(%s, %s);\n", list, position);
        if (inserting)
            fprintf(output, "    if (%s > %s->count) vo_require_list(VO_EMBED_BOUNDS);\n", position, list);
    }
    if (input) {
        Value staged = type == WEAK ?
                       temporary((Value){acquire_weak(input, binding->class_type, LIST_NONE), WEAK}) :
                       temporary((Value){storage_code(expect(input, type), type, 1), type});
        if (type == WEAK)
            track_weak(staged.code);
        else
            track_storage(staged.code, type);
        if (held)
            fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        if (type == WEAK && inserting)
            fprintf(output, "    vo_require_list(vo_list_insert_weak(%s, %s, &%s));\n", list, position, staged.code);
        else if (type == WEAK && adding)
            fprintf(output, "    vo_require_list(vo_list_add_weak(%s, &%s));\n", list, staged.code);
        else if (type == WEAK)
            fprintf(output, "    vo_require_list(vo_list_set_weak(%s, %s, &%s));\n", list, position, staged.code);
        else if (inserting)
            fprintf(output, "    vo_require_list(vo_list_insert_stored(%s, %s, &%s));\n", list, position, staged.code);
        else if (adding)
            fprintf(output, "    vo_require_list(vo_list_add_stored(%s, &%s));\n", list, staged.code);
        else
            fprintf(output, "    vo_list_set_stored(%s, %s, &%s);\n", list, position, staged.code);
        clear_moved_storage(staged.code, type);
        if (held)
            fputs("    }\n", output);
    } else if (reading) {
        const char *slot = format("*(%s *)vo_list_stored_at(%s, %s)", c_type(type), list, position);
        if (type == WEAK)
            fprintf(output, "    %s = vo_weak_copy(vo_list_read_weak(%s, %s));\n", result, list, position);
        else if (managed_value(type)) {
            Value copy = read_storage(type, slot);
            fprintf(output, "    %s = %s;\n", result, storage_code(copy, type, 1));
        } else
            fprintf(output, "    %s = %s;\n", result, slot);
        if (present)
            fprintf(output, "    %s = 1;\n", present);
    } else if (removing) {
        fprintf(output, "    vo_require_list(vo_list_remove(%s, %s));\n", list, position);
    } else if (joining) {
        Value separator = temporary(expect(e->arguments, TEXT));
        if (held)
            fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        fprintf(output, "    vo_list_join(&%s, %s, %s);\n", result, list, separator.code);
        if (present)
            fprintf(output, "    %s = 1;\n    }\n", present);
    } else if (searching) {
        Value needle = temporary(expect(e->arguments, type));
        if (held)
            fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        const char *offset = format("vo_search_offset_%d", ++temporary_id);
        const char *i = last_index ? format("vo_search_index_%d", ++temporary_id) : offset;
        const char *kept = NULL;
        if (remove_all) {
            kept = format("vo_kept_%d", ++temporary_id);
            fprintf(output, "    size_t %s = 0;\n", kept);
        }
        fprintf(output, "    for (size_t %s = 0; %s < %s->count; ++%s) {\n", offset, offset, list, offset);
        if (last_index)
            fprintf(output, "    size_t %s = %s->count - 1 - %s;\n", i, list, offset);
        const char *slot = format("((const %s *)%s->storage)[%s]", c_type(type), list, i);
        Value item = unpack_storage(temporary((Value){slot, type}), NULL);
        const char *matches = value_equality(item, needle);
        if (remove_all) {
            fprintf(output, "    %s = vo_list_compact_slot(%s, %s, %s, %s);\n    }\n",
                    kept, list, i, kept, matches);
            fprintf(output, "    %s = vo_list_finish_compaction(%s, %s);\n", result, list, kept);
        } else {
            fprintf(output, "    if (%s) {\n", matches);
            if (remove_match)
                fprintf(output, "        vo_require_list(vo_list_remove(%s, %s));\n", list, i);
            fprintf(output, "        %s = %s;\n        break;\n    }\n    }\n",
                    result, index_of ? format("(int64_t)%s", i) : "1");
        }
        if (present)
            fprintf(output, "    %s = 1;\n    }\n", present);
    } else {
        if (held)
            fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
        fprintf(output, "    %s = vo_list_remove_expired(%s);\n", result, list);
        if (present)
            fprintf(output, "    %s = 1;\n", present);
    }
    if (index && held)
        cleanup_to(operands);
    if (index && held)
        fputs("    }\n", output);
    cleanup_to(operands);
    if (held)
        fputs("    }\n", output);
    cleanup_to(scope);
    if (!reading)
        this_live = 0;
    Value value = unpack_storage((Value){result ? result : "(void)0", output_type}, present);
    value.owned = managed_value(value.type);
    return value;
}

static Value lower_list_reserve(Expression *e, Binding *binding) {
    if (!e->arguments || e->arguments->next || e->arguments->argument_label)
        fail("reserve expects one positional capacity argument");
    const char *scope = cleanup_mark();
    const char *held = NULL;
    const char *list = e->weak_access ? NULL : strong_collection_receiver(e->left, binding);
    if (e->weak_access) {
        held = temporary((Value){acquire_weak(e->left, binding->class_type, binding->list_type), WEAK}).code;
        track_weak(held);
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *argument_scope = cleanup_mark();
    Value capacity = temporary(expect(e->arguments, INTEGER));
    if (held) {
        list = format("vo_reserve_list_%d", ++temporary_id);
        fprintf(output, "    VoEmbeddedList *%s = (VoEmbeddedList *)vo_weak_target(%s);\n"
                        "    if (%s) ", list, held, list);
    }
    fprintf(output, "    vo_require_list(vo_list_reserve(%s, %s));\n", list, capacity.code);
    cleanup_to(argument_scope);
    if (held)
        fputs("    }\n", output);
    cleanup_to(scope);
    return (Value){"(void)0", VOID};
}

static Value lower_common_list_method(Expression *e, Binding *binding, Type result) {
    if (equal(e->token.text, "reserve"))
        return lower_list_reserve(e, binding);
    if (e->arguments)
        fail("list method '%s' expects no arguments", e->token.text);

    const char *list;
    const char *present = NULL;
    if (e->weak_access) {
        Value receiver = lower(e->left, WEAK);
        list = format("vo_common_list_%d", ++temporary_id);
        fprintf(output, "    VoEmbeddedList *%s = (VoEmbeddedList *)%s;\n", list, target_code(receiver));
        present = format("(%s != NULL)", list);
    } else {
        list = strong_collection_receiver(e->left, binding);
    }
    if (result == VOID) {
        if (present)
            fprintf(output, "    if (%s) ", present);
        fprintf(output, "    vo_require_list(vo_list_clear(%s));\n", list);
        this_live = 0;
        return (Value){"(void)0", VOID};
    }
    const char *query = result == BOOL ? format("(%s->count == 0)", list) :
                        equal(e->token.text, "capacity") ? format("((int64_t)%s->capacity)", list) :
                        format("vo_list_count(%s)", list);
    return temporary((Value){present ? format("(%s ? %s : 0)", present, query) : query, result, present});
}

static Value lower_list_identity_search(Expression *e, Binding *binding) {
    Expression *argument = e->arguments;
    if (!argument || argument->next || argument->argument_label)
        fail("%s expects one positional search value", e->token.text);

    const char *position = format("vo_identity_position_%d", ++temporary_id);
    int remove_all = equal(e->token.text, "removeAll");
    fprintf(output, "    int64_t %s = %d;\n", position, remove_all ? 0 : -1);
    const char *scope = cleanup_mark();
    const char *list = e->weak_access ? NULL : strong_collection_receiver(e->left, binding);
    const char *held = NULL, *present = NULL;
    if (e->weak_access) {
        present = format("vo_identity_present_%d", ++temporary_id);
        fprintf(output, "    uint8_t %s = 0;\n", present);
        held = temporary((Value){acquire_weak(e->left, binding->class_type, binding->list_type), WEAK}).code;
        track_weak(held);
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *argument_scope = cleanup_mark();
    const char *needle = "NULL";
    if (!is_null(argument)) {
        Binding *source = reference_source(argument, binding->class_type, LIST_NONE);
        if (source->type == OBJECT && argument->kind != VARIABLE) {
            Value value = lower(argument, OBJECT);
            needle = format("vo_identity_argument_%d", ++temporary_id);
            fprintf(output, "    VoObject *%s = (VoObject *)%s;\n", needle, value.code);
        } else {
            needle = source->type == OBJECT ? format("(VoObject *)%s", c_name("vo_v_", argument->token.text)) :
                     target_code(lower(argument, WEAK));
        }
    }
    if (held) {
        list = format("vo_identity_list_%d", ++temporary_id);
        fprintf(output, "    VoEmbeddedList *%s = (VoEmbeddedList *)vo_weak_target(%s);\n"
                        "    if (%s) {\n", list, held, list);
    }
    int remove_match = equal(e->token.text, "remove");
    if (remove_all)
        fprintf(output, "    %s = vo_list_remove_all_identity(%s, %s);\n", position, list, needle);
    else
        fprintf(output, "    %s = vo_list_identity_index(%s, %s, %d);\n",
                position, list, needle, equal(e->token.text, "lastIndexOf"));
    if (remove_match) {
        fprintf(output, "    if (%s >= 0) vo_require_list(vo_list_remove(%s, (size_t)%s));\n",
                position, list, position);
    }
    if (remove_match || remove_all)
        this_live = 0;
    if (held)
        fprintf(output, "    %s = 1;\n    }\n", present);
    cleanup_to(argument_scope);
    if (held)
        fputs("    }\n", output);
    cleanup_to(scope);
    if (remove_match || equal(e->token.text, "contains"))
        return (Value){format("(%s >= 0)", position), BOOL, present};
    return (Value){position, INTEGER, present};
}

static Value lower_list_operation(Expression *e) {
    Binding *binding = resolve_list_receiver(e);
    if (binding->list_type == LIST_UTF8_DECODER) {
        const char *decoder = c_name("vo_v_", binding->name);
        const char *boundary = cleanup_mark();
        const char *result = format("vo_utf8_result_%d", ++temporary_id);
        if (equal(e->token.text, "finish")) {
            if (e->arguments) fail("Utf8Decoder.finish expects no arguments");
            fprintf(output, "    VoUtf8Result %s = vo_utf8_finish(%s);\n", result, decoder);
        } else if (equal(e->token.text, "decode")) {
            Expression *first = e->arguments;
            if (!first || !first->next || !first->next->next || first->next->next->next ||
                first->argument_label || first->next->argument_label || first->next->next->argument_label)
                fail("Utf8Decoder.decode expects a buffer, offset, and length");
            Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("Utf8Decoder.decode requires a strong NativeBuffer local");
            Value offset = temporary(expect(first->next, INTEGER));
            Value length = temporary(expect(first->next->next, INTEGER));
            fprintf(output, "    VoUtf8Result %s = vo_utf8_decode(%s, %s, %s, %s);\n",
                    result, decoder, c_name("vo_v_", buffer->name), offset.code, length.code);
        } else {
            fail("unknown Utf8Decoder method '%s'", e->token.text);
        }
        emit_utf8_error(e->token, result);
        cleanup_to(boundary);
        this_live = 0;
        if (equal(e->token.text, "finish")) return (Value){"(void)0", VOID};
        return text_temporary(format("%s.text", result), NULL);
    }
    if (binding->list_type == LIST_CHILD_PROCESS) {
        const char *child = c_name("vo_v_", binding->name);
        const char *boundary = cleanup_mark();
        const char *result = format("vo_child_result_%d", ++temporary_id);
        Expression *first = e->arguments;
        if (equal(e->token.text, "closeStdin") || equal(e->token.text, "exitCode")) {
            if (first) fail("ChildProcess.%s expects no arguments", e->token.text);
            fprintf(output, "    VoProcessResult %s = vo_child_stream_%s(%s);\n", result,
                    equal(e->token.text, "closeStdin") ? "try_close" : "exit", child);
        } else if (equal(e->token.text, "wait")) {
            if (!first || !first->next || first->next->next || first->argument_label || first->next->argument_label)
                fail("ChildProcess.wait expects readiness flags and a timeout");
            Token ready_name = binding->class_name;
            ready_name.text = "StreamReady";
            StructType *ready = find_struct(ready_name);
            if (!ready || !ready->flags_type) fail("missing built-in StreamReady type");
            Value interests = temporary(expect(first, ready->type));
            Value timeout = temporary(expect(first->next, INTEGER));
            fprintf(output, "    VoProcessResult %s = vo_child_stream_wait(%s, (int)%s, %s);\n",
                    result, child, interests.code, timeout.code);
        } else if (equal(e->token.text, "readStdout") || equal(e->token.text, "readStderr") ||
                   equal(e->token.text, "writeStdin")) {
            if (!first || !first->next || !first->next->next || first->next->next->next ||
                first->argument_label || first->next->argument_label || first->next->next->argument_label)
                fail("ChildProcess.%s expects a buffer, offset, and length", e->token.text);
            Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("ChildProcess.%s requires a strong NativeBuffer local", e->token.text);
            Value offset = temporary(expect(first->next, INTEGER));
            Value length = temporary(expect(first->next->next, INTEGER));
            if (equal(e->token.text, "writeStdin"))
                fprintf(output, "    VoProcessResult %s = vo_child_stream_write(%s, %s, %s, %s);\n",
                        result, child, c_name("vo_v_", buffer->name), offset.code, length.code);
            else
                fprintf(output, "    VoProcessResult %s = vo_child_stream_read(%s, %d, %s, %s, %s);\n",
                        result, child, equal(e->token.text, "readStdout") ? 1 : 2,
                        c_name("vo_v_", buffer->name), offset.code, length.code);
        } else {
            fail("unknown ChildProcess method '%s'", e->token.text);
        }
        emit_child_process_error(e->token, token_module(binding->class_name), result);
        Value value;
        if (equal(e->token.text, "closeStdin"))
            value = temporary((Value){format("(%s.count != 0)", result), BOOL});
        else if (equal(e->token.text, "exitCode"))
            value = unpack_storage(temporary((Value){
                format("(%s){.present = (uint8_t)%s.present, .value = %s.count}",
                       c_type(NULL_INTEGER), result, result), NULL_INTEGER}), NULL);
        else if (equal(e->token.text, "wait")) {
            Token ready_name = binding->class_name;
            ready_name.text = "StreamReady";
            StructType *ready = find_struct(ready_name);
            value = temporary((Value){format("(%s)%s.count", c_type(ready->type), result), ready->type});
        } else if (equal(e->token.text, "readStdout") || equal(e->token.text, "readStderr"))
            value = temporary((Value){format("(%s.present ? -1 : %s.count)", result, result), INTEGER});
        else
            value = temporary((Value){format("%s.count", result), INTEGER});
        cleanup_to(boundary);
        this_live = 0;
        return value;
    }
    if (binding->list_type == LIST_NATIVE_RESOURCE) {
        const char *resource = c_name("vo_v_", e->left->token.text);
        if (equal(e->token.text, "copyUtf8Z")) {
            if (!e->unsafe_context)
                fail("NativeResource.copyUtf8Z requires an unsafe block");
            if (!e->arguments || e->arguments->next || e->arguments->argument_label)
                fail("NativeResource.copyUtf8Z expects one positional bound");
            Value bound = temporary(expect(e->arguments, INTEGER));
            const char *result = format("vo_native_string_result_%d", ++temporary_id);
            fprintf(output, "    VoNativeStringResult %s = vo_native_copy_utf8z(%s, %s);\n",
                    result, resource, bound.code);
            Token module_name = e->token;
            module_name.text = "native";
            Module *module = module_builtin(module_name);
            Token error_name = {NAME, "NativeStringError", 0, NULL, NULL, module};
            StructType *error = find_struct(error_name);
            if (!error || !error->exception_type)
                fail("missing built-in NativeStringError type");
            fprintf(output, "    if (%s.reason) %s((%s){vo_string_literal(%s.reason), %s.offset}, %s, %d);\n",
                    result, c_symbol("vo_throw_", error->name), c_type(error->type),
                    result, result, quoted_source_path(e->token.path), e->token.line);
            this_live = 0;
            return text_temporary(format("%s.text", result), NULL);
        }
        if (e->arguments || (!equal(e->token.text, "isOpen") && !equal(e->token.text, "close")))
            fail("NativeResource supports only isOpen(), close(), and copyUtf8Z()");
        if (equal(e->token.text, "isOpen"))
            return (Value){format("(%s->handle != NULL)", resource), BOOL};
        fprintf(output, "    vo_native_resource_close(%s);\n", resource);
        return (Value){"(void)0", VOID};
    }
    if (binding->list_type == LIST_NATIVE_BUFFER) {
        const char *buffer = c_name("vo_v_", e->left->token.text);
        if (e->kind == METHOD) {
            if (equal(e->token.text, "writeUtf8")) {
                Expression *first = e->arguments;
                if (!first || !first->next || !first->next->next || first->next->next->next ||
                    first->argument_label || first->next->argument_label || first->next->next->argument_label)
                    fail("NativeBuffer.writeUtf8 expects text, source offset, and buffer offset");
                const char *boundary = cleanup_mark();
                Value text = temporary(expect(first, TEXT));
                Value source = temporary(expect(first->next, INTEGER));
                Value destination = temporary(expect(first->next->next, INTEGER));
                const char *result = format("vo_utf8_result_%d", ++temporary_id);
                fprintf(output, "    VoUtf8Result %s = vo_utf8_encode(%s, %s, %s, %s);\n",
                        result, buffer, text.code, source.code, destination.code);
                emit_utf8_error(e->token, result);
                Value count = temporary((Value){format("%s.count", result), INTEGER});
                cleanup_to(boundary);
                this_live = 0;
                return count;
            }
            if (equal(e->token.text, "resize")) {
                if (!e->arguments || e->arguments->next || e->arguments->argument_label)
                    fail("NativeBuffer.resize expects one positional size");
                Value size = temporary(expect(e->arguments, INTEGER));
                fprintf(output, "    vo_native_buffer_resize(%s, %s);\n", buffer, size.code);
                return (Value){"(void)0", VOID};
            }
            if (!equal(e->token.text, "count") || e->arguments)
                fail("NativeBuffer supports only count(), resize(), and indexed byte access");
            return (Value){format("(int64_t)%s->length", buffer), INTEGER};
        }
        Value index = temporary(expect(e->right, INTEGER));
        return temporary((Value){format("vo_native_buffer_get(%s, %s)", buffer, index.code), INTEGER});
    }
    if (binding->list_type < 0)
        return lower_map_operation(e, binding, NULL);
    Type common = e->kind == METHOD ? common_list_method(e->token.text) : INVALID;
    if (common)
        return lower_common_list_method(e, binding, common);
    if (e->kind == METHOD && equal(e->token.text, "join") && binding->list_type != value_list_type(TEXT))
        fail("join requires List<string>");
    if (e->kind == METHOD && binding->list_type < LIST_VALUE_BASE &&
        (equal(e->token.text, "contains") || equal(e->token.text, "indexOf") || equal(e->token.text, "lastIndexOf") ||
         equal(e->token.text, "remove") || equal(e->token.text, "removeAll")))
        return lower_list_identity_search(e, binding);
    if (binding->list_type >= LIST_WEAK)
        return lower_stored_list(e, binding, NULL);
    int indexing = e->kind == INDEX;
    int appending = !indexing && equal(e->token.text, "add");
    int replacing = !indexing && equal(e->token.text, "replaceAt");
    int indexed_creation = replacing || (!indexing && equal(e->token.text, "insertAt"));
    int removing = !indexing && equal(e->token.text, "removeAt");
    Expression *operand = indexing ? e->right : e->arguments;
    Expression *creation = operand;
    const char *list = e->weak_access ? NULL : strong_collection_receiver(e->left, binding);
    const char *held = NULL, *index = NULL, *result = NULL;
    if (!indexing && !appending && !indexed_creation && !removing)
        fail("unknown list method '%s'", e->token.text);
    if (removing && (!operand || operand->next))
        fail("removeAt expects an index");
    if (indexed_creation) {
        if (!operand || operand->argument_label)
            fail("embedded list %s expects an index and new %s(...)", e->token.text, binding->class_type->name.text);
        creation = operand->next;
    }
    if (appending || indexed_creation) {
        if (!creation || creation->next || creation->argument_label ||
            creation->kind != NEW_OBJECT || creation->list_type)
            fail("embedded list %s expects %snew %s(...)", e->token.text,
                 indexed_creation ? "an index and " : "", binding->class_type->name.text);
        if (require_class(creation->token) != binding->class_type)
            fail("embedded list %s requires a constructor for '%s'", e->token.text, binding->class_type->name.text);
        require_concrete(binding->class_type);
    }
    if (indexing) {
        result = format("vo_item_%d", ++temporary_id);
        fprintf(output, "    VoObject *%s = NULL;\n", result);
    }
    if (e->weak_access) {
        const char *handle = acquire_weak(e->left, binding->class_type, LIST_EMBED);
        held = temporary((Value){handle, WEAK}).code;
        track_weak(held);
        fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *marks = cleanup_mark();
    const char *arguments = appending ? constructor_arguments(binding->class_type, 0, creation->arguments) : "";
    if (!appending)
        index = temporary(expect(operand, INTEGER)).code;
    if (held) {
        list = format("vo_list_%d", ++temporary_id);
        fprintf(output, "    VoEmbeddedList *%s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
        fprintf(output, "    if (%s) {\n", list);
    }
    if (indexing)
        fprintf(output, "    %s = vo_list_at(%s, %s);\n", result, list, index);
    else if (appending || indexed_creation) {
        const char *argument_scope = NULL;
        const char *commit = replacing ? "vo_list_replace_embedded_prepared" :
                             indexed_creation ? "vo_list_insert_embedded_prepared" : "vo_list_append_prepared";
        if (indexed_creation) {
            const char *position = format("vo_change_position_%d", ++temporary_id);
            fprintf(output, "    size_t %s = vo_list_index(%s);\n", position, index);
            index = position;
            fprintf(output, "    vo_require_list(vo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
            argument_scope = cleanup_mark();
            arguments = constructor_arguments(binding->class_type, 0, creation->arguments);
            if (held)
                fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
            fprintf(output, "    vo_require_list(vo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
        }
        if (binding->class_type->constructor) {
            fprintf(output, "    if (%s->active_iterators) vo_require_list(VO_EMBED_ITERATING);\n", list);
            const char *entry, *object = stage_object(binding->class_type, &entry);
            call_constructor(binding->class_type, object, arguments);
            if (held) {
                fprintf(output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
                fprintf(output, "    if (%s) {\n", list);
            }
            fprintf(output, "    vo_require_list(%s(%s, %sNULL, (VoObject *)%s));\n",
                    commit, list, indexed_creation ? format("%s, ", index) : "", object);
            fprintf(output, "    vo_disarm_owner(&%s);\n", entry);
            if (held)
                fputs("    } else vo_release_owner();\n", output);
        } else if (indexed_creation) {
            fprintf(output, "    vo_require_list(%s(%s, %s, NULL, NULL));\n", commit, list, index);
        } else {
            fprintf(output, "    vo_require_list(vo_list_append(%s, NULL));\n", list);
        }
        if (argument_scope) {
            if (held)
                fputs("    }\n", output);
            cleanup_to(argument_scope);
        }
    }
    else
        fprintf(output, "    vo_require_list(vo_list_remove(%s, vo_list_index(%s)));\n", list, index);
    if (held)
        fputs("    }\n", output);
    cleanup_to(marks);
    if (held)
        fputs("    }\n    vo_release_owner();\n", output);
    if (!indexing)
        this_live = 0;
    return indexing ? (Value){result, EMBEDDED} : (Value){"(void)0", VOID};
}

static Value expect(Expression *e, Type type) {
    Type base = base_value_type(type);
    if (type == NATIVE_PTR && is_null(e))
        return (Value){"NULL", NATIVE_PTR};
    if (has_nullable_storage(type) && is_null(e))
        return (Value){base == TEXT ? "(VoString){0}" :
                       struct_for_type(base) && !struct_for_type(base)->enum_type ?
                       format("(%s){0}", c_type(base)) : "0", base, "0"};
    Value value = lower(e, type);
    if (!has_nullable_storage(type) && nullable(value))
        fail("expected non-null %s, got nullable %s", type_name(type), type_name(value.type));
    if (value.type != base)
        fail("expected %s, got %s", type_name(type), type_name(value.type));
    return value;
}

static Function *function_for_callable(Token name, StructType *callable) {
    Function *match = NULL;
    for (Function *function = functions; function; function = function->next) {
        if (function->specialization_id ||
            token_module(function->name) != token_module(name) ||
            !equal(function->name.text, name.text) ||
            !callable_matches_function(callable, function))
            continue;
        if (match)
            fail("function reference '%s' is ambiguous for callable '%s'",
                 name.text, callable->name.text);
        match = function;
    }
    if (match)
        require_visible(name, match->exported);
    if (match && match->external)
        fail("external function '%s' cannot be used as a callable value", name.text);
    return match;
}

static Value lower_callable_call(Expression *e, StructType *callable,
                                 Binding *binding) {
    const char *boundary = cleanup_mark();
    Value target = temporary(expect(e->left, callable->type));
    const char *arguments = "";
    CallableParameter *parameter = callable->callable_parameters;
    Expression *argument = e->arguments;
    unsigned index = 0;
    for (; parameter && argument; parameter = parameter->next, argument = argument->next, index++) {
        if (argument->argument_label)
            fail("callable arguments do not have names");
        Value value;
        if (parameter->type == WEAK) {
            value = temporary((Value){acquire_weak(argument, parameter->class_type, LIST_NONE), WEAK});
            track_weak(value.code);
        } else {
            Value staged = expect(argument, parameter->type);
            value = temporary((Value){storage_code(staged, parameter->type, 0), parameter->type});
        }
        arguments = format("%s%s%s", arguments, index ? ", " : "", value.code);
    }
    if (parameter || argument)
        fail("callable argument count does not match '%s'", callable->name.text);

    Type result_type = callable->callable_result;
    int nullable_result = result_type != VOID &&
                          (!binding || !binding->closure_owner || e->weak_access);
    if (nullable_result && !nullable_type(base_value_type(result_type)))
        fail("weak callable result type '%s' cannot be represented as nullable",
             type_name(result_type));
    const char *invoke = format("%s.invoke(%s.target%s%s)", target.code,
                                target.code, *arguments ? ", " : "", arguments);
    if (result_type == VOID) {
        if (nullable_result)
            fprintf(output, "    if (%s.invoke && (!%s.target || vo_weak_target(%s.target))) %s;\n",
                    target.code, target.code, target.code, invoke);
        else
            fprintf(output, "    %s;\n", invoke);
        cleanup_to(boundary);
        this_live = 0;
        return (Value){"(void)0", VOID};
    }

    const char *storage = temporary((Value){format("(%s){0}", c_type(result_type)),
                                             result_type}).code;
    const char *present = temporary((Value){"0", BOOL}).code;
    if (nullable_result) {
        fprintf(output, "    if (%s.invoke && (!%s.target || vo_weak_target(%s.target))) {\n"
                        "        %s = %s;\n        %s = 1;\n    }\n",
                target.code, target.code, target.code, storage, invoke, present);
    } else {
        fprintf(output, "    %s = %s;\n    %s = 1;\n", storage, invoke, present);
    }
    cleanup_to(boundary);
    Value result = owned_result((Value){storage, result_type},
                                nullable_result ? present : NULL);
    this_live = 0;
    return result;
}

typedef struct ClosureName {
    const char *text;
    struct ClosureName *next;
} ClosureName;

static int closure_name_contains(ClosureName *names, const char *text) {
    for (; names; names = names->next)
        if (equal(names->text, text))
            return 1;
    return 0;
}

static void closure_name_add(ClosureName **names, const char *text) {
    if (closure_name_contains(*names, text))
        return;
    ClosureName *name = allocate(sizeof(*name));
    name->text = text;
    name->next = *names;
    *names = name;
}

static void collect_closure_declarations(Statement *statement, ClosureName **names);
static void collect_closure_statement_references(Statement *statement,
                                                 ClosureName **names);

static void collect_closure_expression_declarations(Expression *expression,
                                                     ClosureName **names) {
    if (!expression)
        return;
    if (expression->kind == LAMBDA)
        fail("nested closures are not supported yet");
    collect_closure_expression_declarations(expression->left, names);
    collect_closure_expression_declarations(expression->right, names);
    collect_closure_expression_declarations(expression->arguments, names);
    collect_closure_expression_declarations(expression->named_value, names);
    for (Expression *argument = expression->next; argument; argument = argument->next)
        collect_closure_expression_declarations(argument, names);
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
        if (arm->pattern && arm->pattern->constant)
            collect_closure_expression_declarations(arm->pattern->constant, names);
        collect_closure_expression_declarations(arm->result, names);
        collect_closure_declarations(arm->body, names);
    }
}

static void collect_closure_pattern_declarations(SwitchPattern *pattern,
                                                 ClosureName **names) {
    if (!pattern)
        return;
    if (pattern->binding.text && pattern->binding.text[0])
        closure_name_add(names, pattern->binding.text);
    for (SwitchBinding *binding = pattern->bindings; binding; binding = binding->next)
        if (binding->nested)
            collect_closure_pattern_declarations(binding->nested, names);
        else if (strcmp(binding->name.text, "_"))
            closure_name_add(names, binding->name.text);
}

static void collect_closure_declarations(Statement *statement, ClosureName **names) {
    for (; statement; statement = statement->next) {
        if (statement->kind == DECLARE || statement->kind == OWN ||
            statement->kind == OBSERVE)
            closure_name_add(names, statement->token.text);
        if (statement->kind == FOR_IN) {
            closure_name_add(names, statement->token.text);
            if (statement->iteration_value.text)
                closure_name_add(names, statement->iteration_value.text);
        }
        collect_closure_expression_declarations(statement->value, names);
        collect_closure_expression_declarations(statement->destination, names);
        collect_closure_declarations(statement->body, names);
        collect_closure_declarations(statement->alternative, names);
        collect_closure_declarations(statement->finally_body, names);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
            collect_closure_pattern_declarations(arm->pattern, names);
            collect_closure_expression_declarations(arm->result, names);
            collect_closure_declarations(arm->body, names);
        }
        for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
            if (clause->binding.text)
                closure_name_add(names, clause->binding.text);
            collect_closure_declarations(clause->body, names);
        }
    }
}

static void collect_closure_references(Expression *expression, ClosureName **names) {
    if (!expression)
        return;
    if (expression->kind == LAMBDA)
        fail("nested closures are not supported yet");
    if (expression->kind == VARIABLE)
        closure_name_add(names, expression->token.text);
    collect_closure_references(expression->left, names);
    collect_closure_references(expression->right, names);
    collect_closure_references(expression->arguments, names);
    collect_closure_references(expression->named_value, names);
    for (Expression *argument = expression->next; argument; argument = argument->next)
        collect_closure_references(argument, names);
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
        if (arm->pattern)
            collect_closure_references(arm->pattern->constant, names);
        collect_closure_references(arm->result, names);
        collect_closure_statement_references(arm->body, names);
    }
}

static void collect_closure_statement_references(Statement *statement,
                                                 ClosureName **names) {
    for (; statement; statement = statement->next) {
        collect_closure_references(statement->value, names);
        collect_closure_references(statement->destination, names);
        collect_closure_statement_references(statement->body, names);
        collect_closure_statement_references(statement->alternative, names);
        collect_closure_statement_references(statement->finally_body, names);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
            if (arm->pattern)
                collect_closure_references(arm->pattern->constant, names);
            collect_closure_references(arm->result, names);
            collect_closure_statement_references(arm->body, names);
        }
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            collect_closure_statement_references(clause->body, names);
    }
}

static Binding *closure_captures(Function *lambda) {
    ClosureName *declared = NULL, *references = NULL;
    for (Binding *parameter = lambda->parameters; parameter; parameter = parameter->next)
        closure_name_add(&declared, parameter->name);
    collect_closure_declarations(lambda->body, &declared);
    collect_closure_statement_references(lambda->body, &references);
    Binding *captures = NULL;
    Binding **tail = &captures;
    for (Binding *local = locals; local; local = local->next) {
        if (!closure_name_contains(references, local->name) ||
            closure_name_contains(declared, local->name))
            continue;
        if (local->type == OBJECT)
            fail("closure cannot capture strong owner '%s'; capture a weak reference",
                 local->name);
        if (local->type == EMBEDDED)
            fail("closure cannot capture embedded object '%s'; capture a weak reference",
                 local->name);
        if (local->type == NATIVE_PTR)
            fail("closure cannot capture native pointer '%s'", local->name);
        Binding *capture = allocate(sizeof(*capture));
        *capture = *local;
        capture->next = NULL;
        capture->next_declared = NULL;
        capture->smart_class = NULL;
        capture->declaring_class = NULL;
        capture->static_member = 0;
        *tail = capture;
        tail = &capture->next;
    }
    return captures;
}

static Class *prepare_closure(Expression *expression, StructType *callable) {
    Function *lambda = expression->lambda;
    if (!lambda)
        fail("invalid closure literal");
    if (lambda->closure_type) {
        if (lambda->closure_signature != callable)
            fail("closure literal is used with incompatible callable signatures");
        return lambda->closure_type;
    }
    CallableParameter *expected = callable->callable_parameters;
    Binding *parameter = lambda->parameters;
    for (; expected && parameter; expected = expected->next, parameter = parameter->next) {
        if (parameter->named_parameter)
            fail("closure parameters cannot be named");
        if (parameter->type == WEAK) {
            parameter->class_type = reference_class(parameter->class_name, LIST_NONE);
            require_visible(parameter->class_name, parameter->class_type->exported);
        }
        if (parameter->type != expected->type ||
            (parameter->type == WEAK && parameter->class_type != expected->class_type))
            fail("closure parameter does not match callable '%s'", callable->name.text);
    }
    if (expected || parameter)
        fail("closure parameter count does not match callable '%s'", callable->name.text);
    lambda->type = callable->callable_result;
    lambda->closure_signature = callable;
    lambda->captures = closure_captures(lambda);
    lambda->closure_invoke = 1;
    lambda->static_method = 1;
    lambda->name.text = format("%s_invoke", lambda->name.text);

    Class *class_type = allocate(sizeof(*class_type));
    class_type->name = lambda->name;
    class_type->name.text = format("<closure:%s>", lambda->name.text);
    class_type->generated_closure = 1;
    class_type->fields = lambda->captures;
    class_type->methods = lambda;
    lambda->owner = class_type;
    lambda->closure_type = class_type;
    Class **tail = &classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = class_type;
    return class_type;
}

static Value lower_lambda(Expression *expression, Type expected,
                          const char *strong_owner_name,
                          const char **environment_out,
                          const char **owner_entry_out) {
    StructType *callable = struct_for_type(base_value_type(expected));
    if (!callable || !callable->callable_type)
        fail("closure literal requires an expected callable type");
    if (strong_owner_name && expression->lambda->closure_signature &&
        expression->lambda->closure_signature != callable)
        fail("closure literal is used with incompatible callable signatures");
    Class *class_type = prepare_closure(expression, callable);
    const char *owner = strong_owner_name ?
                        c_name("vo_owner_", strong_owner_name) :
                        format("vo_lambda_owner_%d", ++temporary_id);
    const char *environment = strong_owner_name ?
                              c_name("vo_closure_", strong_owner_name) :
                              format("vo_lambda_environment_%d", ++temporary_id);
    const char *environment_type = c_symbol("vo_class_", class_type->name);
    fprintf(output, "    VoOwner %s;\n"
                    "    %s *%s = vo_new_owner(&%s, &%s_type);\n",
            owner, environment_type, environment, owner, environment_type);
    if (environment_out)
        *environment_out = environment;
    if (owner_entry_out)
        *owner_entry_out = owner;
    for (Binding *capture = expression->lambda->captures; capture; capture = capture->next) {
        const char *field = format("%s->%s", environment,
                                   c_name("vo_field_", capture->name));
        const char *source = capture->exception_value ?
                             format("(*%s)", c_name("vo_v_", capture->name)) :
                             c_name("vo_v_", capture->name);
        if (capture->type == WEAK) {
            fprintf(output, "    %s = vo_weak_copy(%s);\n", field, source);
        } else {
            Value copy = read_storage(capture->type, source);
            fprintf(output, "    %s = %s;\n", field,
                    storage_code(copy, capture->type, 1));
        }
    }
    const char *slot = strong_owner_name ? c_name("vo_v_", strong_owner_name) :
                       format("vo_lambda_callable_%d", ++temporary_id);
    fprintf(output, "    %s %s = (%s){.target = vo_weak_from_owner((VoObject *)%s), "
                    ".invoke = %s};\n",
            c_type(callable->type), slot, c_type(callable->type), environment,
            function_name(expression->lambda));
    track_storage(slot, callable->type);
    return (Value){slot, callable->type};
}

static Value lower_embedded_closure_create(Expression *method, Binding *field) {
    Expression *closure = method->arguments;
    if (!field->callable_signature || field->type != EMBEDDED)
        fail("create requires an embedded callable field");
    if (!closure || closure->next || closure->kind != LAMBDA ||
        closure->argument_label)
        fail("embedded callable create requires one closure literal");
    Expression *field_expression = method->left;
    Binding *parent = object_binding(field_expression->left);
    if (!parent || !parent->class_type)
        fail("embedded callable requires a managed object parent");

    const char *boundary = cleanup_mark();
    const char *parent_target;
    const char *held = NULL;
    if (parent->type == OBJECT) {
        parent_target = format("(VoObject *)%s", c_name("vo_v_", parent->name));
    } else {
        held = temporary((Value){acquire_weak(field_expression->left,
                                              parent->class_type, parent->list_type), WEAK}).code;
        track_weak(held);
        parent_target = format("vo_target_%d", ++temporary_id);
        fprintf(output, "    VoObject *%s = vo_weak_target(%s);\n", parent_target, held);
        fprintf(output, "    if (%s) {\n", parent_target);
    }

    const char *environment = NULL, *owner = NULL;
    Value callback = lower_lambda(closure, field->callable_signature->type,
                                  NULL, &environment, &owner);
    const char *callback_slot = callback.code;
    const char *parent_field = field_code(field_expression, parent_target);
    const char *parent_handle = callable_field_code(field_expression, parent_target);
    drop_storage(parent_handle, field->callable_signature->type);
    fprintf(output, "    %s = %s(&%s);\n", parent_handle,
            struct_helper(field->callable_signature->type, "vo_struct_take_"),
            callback_slot);
    fprintf(output, "    vo_cleanup_to(&%s);\n", owner);
    fprintf(output, "    vo_disarm_owner(&%s);\n", owner);
    fprintf(output, "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
            parent_target, parent_field, environment);
    if (held)
        fputs("    }\n", output);
    cleanup_to(boundary);
    this_live = 0;
    return (Value){"(void)0", VOID};
}

/* Probe through the normal expression checker so inference sees the exact
   value type, including nullability. Rewind the staged output before emitting
   the real argument; none of the probe's operations enter the executable. */
static Type probe_value_type(Expression *input, Type expected) {
    fpos_t start;
    if (fgetpos(output, &start))
        fail("could not mark temporary C output");
    int saved_id = temporary_id, saved_liveness = this_live;
    Value value = lower(input, expected);
    if (fflush(output) || fsetpos(output, &start))
        fail("could not rewind temporary C output");
    temporary_id = saved_id;
    this_live = saved_liveness;
    return nullable(value) ? nullable_type(value.type) : value.type;
}

static int numeric_literal(Expression *input) {
    if (input->kind == NEGATE)
        input = input->left;
    return input->kind == LITERAL && input->token.kind == NUMBER;
}

static Type inference_argument_type(Expression *input, Type expected) {
    if (is_null(input))
        return INVALID;
    if (input->kind == METHOD && hint(input) == INVALID)
        return INVALID;
    if (input->kind == CALL && !find_struct(input->token) &&
        !find_function_call(input) && generic_signature(input->token) &&
        !infer_generic_call(input, expected, 0))
        return INVALID;
    return probe_value_type(input, expected);
}

static void merge_inferred_type(Type *slot, Type type, Expression *call) {
    if (type == INVALID)
        return;
    locate(call->token);
    if ((type < INTEGER && !has_nullable_storage(type)) ||
        (type > NULL_TEXT && !struct_for_type(type)))
        fail("generic type arguments must be value types");
    if (*slot && *slot != type)
        fail("conflicting inferred types %s and %s for '%s'",
             type_name(*slot), type_name(type), call->token.text);
    *slot = type;
}

static void merge_inferred_class(TypeArgument *slot, Class *type, Expression *call) {
    if (!type || type->interface_type)
        fail("weak generic parameter requires a class reference");
    if (slot->type && (slot->type != OBJECT || slot->class_type != type)) {
        locate(call->token);
        fail("conflicting inferred class types %s and %s for '%s'",
             slot->class_type ? slot->class_type->name.text : type_name(slot->type),
             type->name.text, call->token.text);
    }
    slot->type = OBJECT;
    slot->class_type = type;
}

static void infer_collection_element(TypePattern *pattern, Type type, Class *referent,
                                     TypeArgument *arguments, Expression *call) {
    if (!pattern)
        return;
    if (pattern->ownership) {
        if (type != pattern->ownership)
            fail("generic collection argument has incompatible element ownership");
        type = OBJECT;
    } else if (type == WEAK || type == EMBEDDED) {
        fail("generic collection argument requires a value element");
    }
    if (pattern->parameter) {
        TypeArgument *slot = &arguments[pattern->parameter - 1];
        if (type == OBJECT) {
            merge_inferred_class(slot, referent, call);
        } else {
            if (pattern->nullable) {
                if (!has_nullable_storage(type))
                    fail("generic collection argument requires a nullable element");
                type = base_value_type(type);
            }
            merge_inferred_type(&slot->type, type, call);
        }
        return;
    }
    if (!pattern->arguments)
        return;
    Token name = {0};
    TypeArgument *actual = NULL;
    if (!generic_type_parts(type, referent, &name, &actual) ||
        !equal(name.text, pattern->name.text) || token_module(name) != token_module(pattern->name))
        fail("generic collection argument has incompatible element type");
    TypePattern *child = pattern->arguments;
    while (child && actual) {
        infer_collection_element(child, actual->type, actual->class_type, arguments, call);
        child = child->next;
        actual = actual->next;
    }
    if (child || actual)
        fail("generic collection argument has incompatible element type");
}

static void infer_collection_argument(TypePattern *pattern, Expression *input,
                                      TypeArgument *arguments, Expression *call) {
    if (!pattern || !pattern->arguments || is_null(input))
        return;
    int list = equal(pattern->name.text, "List");
    int map = equal(pattern->name.text, "Map");
    int set = equal(pattern->name.text, "Set");
    if (!list && !map && !set)
        return;
    Binding *source = object_binding(input);
    if (list) {
        Type type = source->list_type == LIST_WEAK ? WEAK :
                    source->list_type == LIST_EMBED ? EMBEDDED :
                    source->list_type >= LIST_VALUE_BASE ? list_element_type(source->list_type) : INVALID;
        if (!type)
            fail("generic collection argument requires a list");
        infer_collection_element(pattern->arguments, type, source->class_type, arguments, call);
        return;
    }
    if (source->list_type >= 0)
        fail("generic collection argument requires a %s", set ? "set" : "map");
    MapType *actual = map_type(source->list_type);
    if (!actual || (actual->value == VOID) != set)
        fail("generic collection argument requires a %s", set ? "set" : "map");
    infer_collection_element(pattern->arguments, actual->key, actual->key_referent, arguments, call);
    if (map)
        infer_collection_element(pattern->arguments->next, actual->value, actual->referent, arguments, call);
}

static Function *infer_generic(Expression *call, Function *method, Type expected, int required) {
    if (call->specialization)
        return call->specialization;
    if (!method && call->left && call->left->specialization)
        return call->specialization = call->left->specialization;
    GenericSignature *signature = method ? generic_method_signature(method) : generic_signature(call->token);
    if (!signature)
        return NULL;
    locate(call->token);
    if (!method)
        require_visible(call->token, signature->function.exported);
    if (method && call->type_arguments) {
        Function *function = specialize_method_call(call, method, call->type_arguments);
        specialize_functions();
        validate_late_generic_structs();
        validate_specialization_types();
        validate_late_generic_classes();
        return function;
    }
    unsigned count = parameter_count(&signature->function);
    CallArgument *bound = bind_call_arguments(call->arguments, &signature->function, count);
    TypeArgument *arguments = allocate(signature->type_count * sizeof(*arguments));
    /* Collect types from already typed expressions before defaulting literals
       or using a result context to resolve an otherwise unknown parameter. */
    for (unsigned index = 0; index < count; index++) {
        Binding *parameter = bound[index].parameter;
        Expression *input = bound[index].input;
        infer_collection_argument(parameter->type_pattern, input, arguments, call);
        if (!parameter->type_parameter || is_null(input))
            continue;
        TypeArgument *slot = &arguments[parameter->type_parameter - 1];
        if (parameter->type == WEAK) {
            locate(input->token);
            Binding *source = object_binding(input);
            if (source->list_type)
                fail("weak generic parameter requires a class reference");
            merge_inferred_class(slot, source->class_type, call);
        } else if (!numeric_literal(input)) {
            Type type = inference_argument_type(input, INVALID);
            if (has_nullable_storage(parameter->type))
                type = base_value_type(type);
            merge_inferred_type(&slot->type, type, call);
        }
    }
    if (signature->result_parameter && expected != VOID && expected != INVALID) {
        Type *slot = &arguments[signature->result_parameter - 1].type;
        if (!*slot)
            *slot = has_nullable_storage(signature->function.type) ? base_value_type(expected) : expected;
    }
    for (unsigned index = 0; index < count; index++) {
        Binding *parameter = bound[index].parameter;
        Expression *input = bound[index].input;
        if (parameter->type_parameter && parameter->type != WEAK &&
            numeric_literal(input) && has_fractional_literal(input)) {
            Type *slot = &arguments[parameter->type_parameter - 1].type;
            if (!*slot)
                *slot = FLOAT;
        }
    }
    for (unsigned index = 0; index < count; index++) {
        Binding *parameter = bound[index].parameter;
        if (parameter->type_parameter && parameter->type != WEAK && numeric_literal(bound[index].input)) {
            Type *slot = &arguments[parameter->type_parameter - 1].type;
            if (!*slot)
                *slot = INTEGER;
        }
    }
    for (unsigned index = 0; index < signature->type_count; index++) {
        if (!arguments[index].type) {
            if (!required)
                return NULL;
            locate(call->token);
            fail("cannot infer type arguments for '%s'; supply them explicitly", call->token.text);
        }
        if (index + 1 < signature->type_count)
            arguments[index].next = &arguments[index + 1];
    }
    Function *function = method ? specialize_method_call(call, method, arguments) :
                                  specialize_call(call, arguments);
    specialize_functions();
    validate_late_generic_structs();
    validate_specialization_types();
    validate_late_generic_classes();
    return function;
}

Function *infer_generic_call(Expression *call, Type expected, int required) {
    return infer_generic(call, NULL, expected, required);
}

Function *infer_generic_method(Expression *call, Function *method, Type expected, int required) {
    return infer_generic(call, method, expected, required);
}

static Value lower_struct_literal(Expression *e, StructType *structure) {
    Expression *argument = e->arguments;
    if (structure->constructor || structure->managed) {
        const char *slot = format("vo_constructed_value_%d", ++temporary_id);
        fprintf(output, "    %s %s = %s;\n", c_type(structure->type), slot,
                struct_default_code(structure));
        track_storage(slot, structure->type);
        const char *scope = cleanup_mark();
        if (structure->constructor) {
            const char *args = lower_arguments(argument, structure->constructor, format("&%s", slot));
            fprintf(output, "    %s(%s);\n", function_name(structure->constructor), args);
        } else {
            for (Binding *field = structure->fields; field; field = field->next) {
                if (!argument)
                    fail("too few fields for '%s(...)'", structure->name.text);
                Value value = expect(argument, field->type);
                fprintf(output, "    %s.%s = %s;\n", slot, c_name("vo_field_", field->name),
                        storage_code(value, field->type, 1));
                argument = argument->next;
            }
            if (argument)
                fail("too many fields for '%s(...)'", structure->name.text);
        }
        cleanup_to(scope);
        return (Value){slot, structure->type, NULL, structure->managed};
    }
    const char *values = "";
    for (Binding *field = structure->fields; field; field = field->next) {
        if (!argument)
            fail("too few fields for '%s(...)'", structure->name.text);
        Value value = expect(argument, field->type);
        Value stored = temporary((Value){storage_code(value, field->type, 0), field->type});
        values = format("%s%s%s", values, *values ? ", " : "", stored.code);
        argument = argument->next;
    }
    if (argument)
        fail("too many fields for '%s(...)'", structure->name.text);
    return (Value){format("(%s){%s}", c_type(structure->type), *values ? values : "0"),
                   structure->type};
}

static Value string_operand(Expression *e) {
    /* A call cannot change a plain local value binding. Borrow its bytes for the operation. */
    if (e->kind == VARIABLE) {
        Binding *local = find_local(e->token.text);
        if (local && local->type == TEXT)
            return (Value){c_name("vo_v_", local->name), TEXT};
    }
    return temporary(expect(e, TEXT));
}

static void emit_conversion_failure(Expression *e, const char *present) {
    Token name = {NAME, "ConversionError", 0, NULL, NULL, NULL, NULL};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ConversionError type");
    fprintf(output, "    if (!%s) %s((%s){0}, %s, %d);\n", present,
            c_symbol("vo_throw_", error->name), c_type(error->type),
            quoted_source_path(e->token.path), e->token.line);
}

static Value lower_string_method(Expression *e) {
    const StringOperation *operation = string_operation(e->token);
    if (e->weak_access)
        fail("string methods use '.' on a non-null string");
    unsigned count = 0;
    for (Expression *argument = e->arguments; argument; argument = argument->next) {
        if (argument->argument_label)
            fail("string methods use positional arguments");
        ++count;
    }
    unsigned arity = 0;
    while (arity < sizeof operation->parameters / sizeof operation->parameters[0] &&
           operation->parameters[arity])
        ++arity;
    if (count != arity)
        fail("string method '%s' expects %u argument(s)", operation->name, arity);

    const char *arguments = string_operand(e->left).code;
    unsigned index = 0;
    for (Expression *argument = e->arguments; argument; argument = argument->next) {
        Type type = operation->parameters[index++];
        Value value = type == TEXT ? string_operand(argument) : temporary(expect(argument, type));
        arguments = format("%s, %s", arguments, value.code);
    }
    if (operation->result == TEXT) {
        Value result = text_temporary("(VoString){0}", NULL);
        fprintf(output, "    %s(&%s, %s);\n", operation->runtime, result.code, arguments);
        return result;
    }
    if (equal(operation->name, "tryParseInt64") || equal(operation->name, "parseInt64") ||
        equal(operation->name, "tryParseFloat32") || equal(operation->name, "parseFloat32") ||
        equal(operation->name, "tryParseFloat64") || equal(operation->name, "parseFloat64") ||
        equal(operation->name, "tryParseBool") || equal(operation->name, "parseBool")) {
        const char *present = format("vo_parse_present_%d", ++temporary_id);
        fprintf(output, "    uint8_t %s = 0;\n", present);
        Type type = base_value_type(operation->result);
        Value result = temporary((Value){format("%s(%s, &%s)", operation->runtime, arguments, present), type});
        if (operation->result != type)
            result.present = present;
        else
            emit_conversion_failure(e, present);
        return result;
    }
    return temporary((Value){format("%s(%s)", operation->runtime, arguments), operation->result});
}

static Value lower_cast(Expression *e) {
    Class *target_type = require_class(e->token);
    const char *source = "NULL";
    if (!is_null(e->left)) {
        Binding *binding = object_binding(e->left);
        if (binding->list_type || !binding->class_type)
            fail("cast source must be a class or interface reference");
        source = acquire_weak(e->left, binding->class_type, 0);
    }
    Value held = temporary((Value){source, WEAK});
    track_weak(held.code);
    const char *target = format("vo_cast_target_%u", (unsigned)++temporary_id);
    fprintf(output, "    VoObject *%s = vo_weak_target(%s);\n", target, held.code);
    const char *matches = emit_type_match(target, target_type);
    if (e->cast_nullable) {
        fprintf(output, "    if (!%s) { vo_weak_release(%s); %s = NULL; }\n",
                matches, held.code, held.code);
    } else {
        Token name = {NAME, "InvalidCastException", 0, NULL, NULL, NULL, NULL};
        StructType *error = find_struct(name);
        if (!error || !error->exception_type)
            fail("missing built-in InvalidCastException type");
        fprintf(output, "    if (!%s) %s((%s){0}, %s, %d);\n", matches,
                c_symbol("vo_throw_", error->name), c_type(error->type),
                quoted_source_path(e->token.path), e->token.line);
    }
    return held;
}

static Value lower_type_test(Expression *e) {
    Class *target_type = require_class(e->token);
    const char *source = "NULL";
    if (!is_null(e->left)) {
        Binding *binding = object_binding(e->left);
        if (binding->list_type || !binding->class_type)
            fail("type test source must be a class or interface reference");
        if (binding->type == OBJECT && e->left->kind == VARIABLE)
            source = c_name("vo_v_", binding->name);
        else {
            Value value = lower(e->left, binding->type);
            source = binding->type == WEAK ? target_code(value) : value.code;
        }
    }
    const char *target = format("vo_type_test_target_%u", (unsigned)++temporary_id);
    fprintf(output, "    VoObject *%s = (VoObject *)(%s);\n", target, source);
    return (Value){emit_type_match(target, target_type), BOOL};
}

static Value lower(Expression *e, Type expected) {
    const char *text = e->token.text;
    Type result_context = expected;
    expected = base_value_type(expected);
    locate(e->token);
    switch (e->kind) {
    case CAST:
        return lower_cast(e);
    case TYPE_TEST:
        return lower_type_test(e);
    case SWITCH_EXPRESSION:
        return lower_switch_expression(e, result_context);
    case LAMBDA:
        return lower_lambda(e, expected, NULL, NULL, NULL);
    case INDEX:
        return lower_list_operation(e);
    case METHOD: {
        if (equal(e->token.text, "create") && e->left->kind == FIELD) {
            Binding *field = resolve_field(e->left);
            if (field->callable_signature) {
                if (e->type_arguments)
                    fail("method '%s' is not generic", e->token.text);
                return lower_embedded_closure_create(e, field);
            }
        }
        if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
            Class *class_type = find_class(e->left->token);
            if (class_type)
                return lower_class_static_method(e, class_type, result_context);
            StructType *enumeration = find_struct(e->left->token);
            if (enumeration && enumeration->enum_type) {
                if (e->type_arguments)
                    fail("method '%s' is not generic", e->token.text);
                return lower_enum_static_method(e, enumeration);
            }
        }
        Type receiver_type = hint(e->left);
        if (receiver_type == TEXT) {
            if (e->type_arguments)
                fail("method '%s' is not generic", e->token.text);
            return lower_string_method(e);
        }
        if ((receiver_type == INTEGER || receiver_type == FLOAT || receiver_type == FLOAT32 ||
             receiver_type == BOOL || receiver_type == INVALID) &&
            (equal(e->token.text, "toFloat64") || equal(e->token.text, "toFloat32") ||
             equal(e->token.text, "tryToFloat32") || equal(e->token.text, "toInt64") ||
             equal(e->token.text, "tryToInt64") || equal(e->token.text, "toString"))) {
            if (e->type_arguments)
                fail("method '%s' is not generic", e->token.text);
            if (e->weak_access || e->arguments)
                fail("numeric conversion '%s' uses '.' and takes no arguments", e->token.text);
            if (equal(e->token.text, "toString")) {
                Value receiver = temporary(lower(e->left, INVALID));
                if (nullable(receiver) || (receiver.type != INTEGER && receiver.type != FLOAT &&
                                           receiver.type != FLOAT32 && receiver.type != BOOL))
                    fail("toString requires a non-null numeric or bool value");
                Value result = text_temporary("(VoString){0}", NULL);
                if (receiver.type == INTEGER)
                    fprintf(output, "    vo_string_append_int(&%s, %s);\n", result.code, receiver.code);
                else if (receiver.type == BOOL)
                    fprintf(output, "    vo_string_append(&%s, vo_string_literal(%s ? \"true\" : \"false\"));\n",
                            result.code, receiver.code);
                else
                    fprintf(output, "    vo_string_append_float(&%s, %s, %d);\n", result.code,
                            receiver.code, receiver.type == FLOAT32 ? 9 : 17);
                return result;
            }
            if (equal(e->token.text, "toFloat64")) {
                Type source = receiver_type == FLOAT32 ? FLOAT32 : INTEGER;
                Value receiver = temporary(expect(e->left, source));
                return temporary((Value){source == INTEGER ?
                    format("vo_int64_to_float64(%s)", receiver.code) :
                    format("(double)%s", receiver.code), FLOAT});
            }
            if (equal(e->token.text, "toFloat32") &&
                (receiver_type == INTEGER || (receiver_type == INVALID && !has_fractional_literal(e->left)))) {
                Value receiver = temporary(expect(e->left, INTEGER));
                return temporary((Value){format("vo_int64_to_float32(%s)", receiver.code), FLOAT32});
            }
            int to_float = equal(e->token.text, "toFloat32") || equal(e->token.text, "tryToFloat32");
            Type source = !to_float && receiver_type == FLOAT32 ? FLOAT32 : FLOAT;
            Value receiver = temporary(expect(e->left, source));
            const char *present = format("vo_conversion_present_%d", ++temporary_id);
            fprintf(output, "    uint8_t %s = 0;\n", present);
            Value result = temporary((Value){format("%s(%s, &%s)",
                to_float ? "vo_float64_try_float32" : "vo_float64_try_int64",
                receiver.code, present), to_float ? FLOAT32 : INTEGER});
            if (equal(e->token.text, "tryToFloat32") || equal(e->token.text, "tryToInt64"))
                result.present = present;
            else
                emit_conversion_failure(e, present);
            return result;
        }
        StructType *structure = struct_for_type(receiver_type);
        if (structure && structure->enum_type) {
            if (e->type_arguments)
                fail("method '%s' is not generic", e->token.text);
            for (Function *method = structure->methods; method; method = method->next) {
                if (!method->static_method && equal(method->name.text, e->token.text))
                    return lower_struct_method(e, structure, result_context);
            }
            if (structure->flags_type && equal(e->token.text, "has")) {
                if (e->weak_access || !e->arguments || e->arguments->next ||
                    e->arguments->argument_label)
                    fail("flags has expects one positional flags argument");
                Value receiver = temporary(expect(e->left, structure->type));
                Value requested = temporary(expect(e->arguments, structure->type));
                return (Value){format("((%s & %s) == %s)",
                                      receiver.code, requested.code, requested.code), BOOL};
            }
            if (e->weak_access || e->arguments)
                fail("enum value methods do not accept weak access or arguments");
            Value receiver = temporary(expect(e->left, structure->type));
            if (equal(e->token.text, "toInt64")) {
                if (enum_backing_unsigned(structure->enum_backing))
                    fprintf(output, "    if ((uint64_t)%s > (uint64_t)INT64_MAX) {\n"
                                    "        fputs(\"VO4 enum value does not fit int64\\n\", stderr);\n"
                                    "        vo_cleanup_and_exit();\n"
                                    "    }\n", receiver.code);
                return (Value){format("(int64_t)%s", receiver.code), INTEGER};
            }
            if (equal(e->token.text, "name")) {
                if (structure->flags_type)
                    fail("flags values do not support name()");
                const char *name = format("vo_enum_name_%s_%u",
                                          c_name("", structure->name.text), (unsigned)++temporary_id);
                fprintf(output, "    const char *%s = NULL;\n", name);
                for (EnumMember *member = structure->enum_members; member; member = member->next) {
                    fprintf(output, "    if ((%s) == %s) %s = %s;\n",
                            receiver.code, enum_member_code(structure, member), name,
                            quoted_text(member->name.text,
                                        member->name.text + strlen(member->name.text)));
                }
                fprintf(output, "    if (!%s) {\n"
                                "        fputs(\"VO4 invalid enum value for %s\\n\", stderr);\n"
                                "        vo_cleanup_and_exit();\n"
                                "    }\n", name, structure->name.text);
                return text_temporary(format("vo_string_literal(%s)", name), NULL);
            }
            fail("enum '%s' has no instance method '%s'", structure->name.text, e->token.text);
        }
        if (structure)
            return lower_struct_method(e, structure, result_context);
        Binding *receiver = object_binding(e->left);
        if (receiver->list_type && e->type_arguments)
            fail("method '%s' is not generic", e->token.text);
        return receiver->list_type ? lower_list_operation(e) : lower_method(e, receiver, result_context);
    }
    case NEW_OBJECT:
        fail("new requires a strong local or embedded field destination");
        break;
    case FIELD:
        return lower_field(e);
    case LITERAL:
        if (is_null(e))
            return (Value){"NULL", WEAK};
        if (equal(text, "true") || equal(text, "false"))
            return (Value){equal(text, "true") ? "1" : "0", BOOL};
        if (e->token.kind == STRING)
            return (Value){format("vo_string_literal(%s)", quoted_text(text + 1, text + strlen(text) - 1)), TEXT};
        if (e->token.kind == TEMPLATE)
            return lower_template(e);
        errno = 0;
        if (expected == FLOAT32) {
            float number = strtof(text, NULL);
            if (errno == ERANGE)
                fail("float32 literal is out of range");
            return (Value){format("%.9ef", (double)number), FLOAT32};
        }
        if (expected == FLOAT || strpbrk(text, ".eE")) {
            double number = strtod(text, NULL);
            if (errno == ERANGE)
                fail("float64 literal is out of range");
            return (Value){format("%.17e", number), FLOAT};
        } else {
            long long number = strtoll(text, NULL, 10);
            if (errno == ERANGE)
                fail("int64 literal is out of range");
            return (Value){format("INT64_C(%lld)", number), INTEGER};
        }
    case VARIABLE: {
        Binding *local = find_local(text);
        if (!local) {
            StructType *callable = struct_for_type(expected);
            if (callable && callable->callable_type) {
                Function *function = function_for_callable(e->token, callable);
                if (!function)
                    fail("function '%s' does not match callable '%s'",
                         text, callable->name.text);
                return (Value){format("(%s){.target = NULL, .invoke = %s}",
                                      c_type(callable->type),
                                      register_callable_wrapper(callable, function)),
                               callable->type};
            }
            fail("unknown variable '%s'", text);
        }
        if (is_struct_this(e) && current_struct->enum_type)
            return read_storage(current_struct->type, struct_this_code());
        if (is_struct_this(e))
            fail("struct 'this' cannot escape; use a field or method on it");
        if (local->type == OBJECT)
            fail("strong owner '%s' can only be used for field access", text);
        return read_storage(local->type, local->exception_value ?
                            format("(*%s)", c_name("vo_v_", text)) : c_name("vo_v_", text));
    }
    case CALL: {
        Binding *callee_binding = e->left && e->left->kind == VARIABLE ?
                                  find_local(e->left->token.text) : NULL;
        StructType *callee_type = struct_for_type(callee_binding ? callee_binding->type :
                                                   e->left ? hint(e->left) : INVALID);
        if (callee_type && callee_type->callable_type)
            return lower_callable_call(e, callee_type, callee_binding);
        if (callee_binding)
            fail("variable '%s' is not callable", callee_binding->name);
        Token constructor = e->left && e->left->kind == VARIABLE ?
                            e->left->token : e->token;
        StructType *structure = e->specialization ? NULL : find_struct(constructor);
        if (structure) {
            require_visible(e->token, structure->exported);
            return lower_struct_literal(e, structure);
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
            return lower_console_operation(e, function);
        if (function->builtin_process)
            return lower_process_operation(e, function);
        if (function->builtin_file)
            return lower_file_operation(e, function);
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
        const char *boundary = cleanup_mark();
        const char *arguments = lower_arguments(e->arguments, function, "");
        const char *call = format("%s(%s)", function_name(function), arguments);
        if (function->external && function->external_result == C_SIZE_T)
            call = format("vo_native_size_result(%s)", call);
        Value result = {call, function->type};
        if (result.type == VOID) {
            fprintf(output, "    %s;\n", result.code);
            result.code = "(void)0";
        } else {
            result = temporary(result);
        }
        cleanup_to(boundary);
        this_live = 0;
        return owned_result(result, NULL);
    }
    case NEGATE:
    case BINARY: {
        Value left, right;
        if (equal(text, "~") || equal(text, "|") || equal(text, "&") || equal(text, "^")) {
            Type type = hint(e->left);
            StructType *flags = struct_for_type(type);
            if (!flags || !flags->flags_type)
                fail("operator '%s' requires flags operands", text);
            left = temporary(expect(e->left, type));
            if (equal(text, "~"))
                return (Value){format("((%s)((~(uint64_t)%s) & %s))",
                                      c_type(type), left.code,
                                      enum_integer_literal(flags, flags->flags_mask)), type};
            right = temporary(expect(e->right, type));
            return (Value){format("((%s)(%s %s %s))", c_type(type), left.code,
                                  text, right.code), type};
        }
        if (equal(text, "??")) {
            left = lower(e->left, expected);
            if (!left.present)
                fail("'??' requires a nullable value on the left");
            Value result;
            if (managed_struct(left.type))
                result = owned_result(temporary((Value){storage_code(left, left.type, 1), left.type}), NULL);
            else
                result = left.type == TEXT ? text_temporary(take_text(left), NULL) :
                         temporary((Value){left.code, left.type});
            Value present = temporary((Value){left.present, BOOL});
            fprintf(output, "    if (!%s) {\n", left.present);
            const char *boundary = cleanup_mark();
            Type optional = nullable_type(left.type);
            right = expect(e->right, optional ? optional : left.type);
            if (left.type == TEXT)
                fprintf(output, "    vo_string_replace(&%s, %s);\n", result.code, take_text(right));
            else if (managed_struct(left.type)) {
                Value staged = temporary((Value){storage_code(right, left.type, 1), left.type});
                drop_storage(result.code, left.type);
                fprintf(output, "    %s = %s;\n", result.code, staged.code);
            } else
                fprintf(output, "    %s = %s;\n", result.code, right.code);
            if (nullable(right)) {
                fprintf(output, "    %s = %s;\n", present.code, right.present);
                result.present = present.code;
            }
            cleanup_to(boundary);
            fputs("    }\n", output);
            return result;
        }
        if (equal(text, "&&") || equal(text, "||")) {
            Value result = temporary(expect(e->left, BOOL));
            fprintf(output, "    if (%s%s) {\n", *text == '|' ? "!" : "", result.code);
            const char *boundary = cleanup_mark();
            right = expect(e->right, BOOL);
            fprintf(output, "    %s = %s;\n", result.code, right.code);
            cleanup_to(boundary);
            fputs("    }\n", output);
            return result;
        }
        if (comparison(text)) {
            if ((equal(text, "==") || equal(text, "!=")) &&
                (is_null(e->left) || is_null(e->right))) {
                Value value = lower(is_null(e->left) ? e->right : e->left, INVALID);
                const char *present = value.present;
                if (value.type == WEAK || value.type == EMBEDDED)
                    present = format("(%s != NULL)", target_code(value));
                if (value.type == NATIVE_PTR)
                    present = format("(%s != NULL)", value.code);
                if (!present)
                    fail("null comparison requires a nullable value");
                return (Value){format("%s%s", *text == '=' ? "!" : "", present), BOOL};
            }
            Type operand = hint(e->left);
            if (!operand)
                operand = hint(e->right);
            if (!operand && has_fractional_literal(e))
                operand = FLOAT;
            left = lower(e->left, operand);
            Type optional = nullable_type(left.type);
            StructType *structure = struct_for_type(left.type);
            if ((optional || structure) && (equal(text, "==") || equal(text, "!="))) {
                left = temporary(left);
                if (structure) {
                    right = lower(e->right, left.type);
                    if (right.type != left.type)
                        fail("struct equality requires matching types '%s' and '%s'",
                             type_name(left.type), type_name(right.type));
                } else {
                    right = expect(e->right, optional);
                }
                right = temporary(right);
                return (Value){format("%s%s", *text == '!' ? "!" : "", value_equality(left, right)), BOOL};
            }
            if (nullable(left) || left.type == VOID || left.type == WEAK || left.type == EMBEDDED ||
                left.type == TEXT || structure ||
                (left.type == NATIVE_PTR && !equal(text, "==") && !equal(text, "!=")) ||
                (left.type == BOOL && (*text == '<' || *text == '>')))
                fail("operator '%s' cannot compare %s", text, type_name(left.type));
            left = temporary(left);
            right = expect(e->right, left.type);
            if (equal(text, "==") || equal(text, "!="))
                return (Value){format("%s%s", *text == '!' ? "!" : "", value_equality(left, right)), BOOL};
            return (Value){format("(%s %s %s)", left.code, text, right.code), BOOL};
        }
        if (equal(text, "+") && (hint(e->left) == TEXT || hint(e->right) == TEXT)) {
            left = string_operand(e->left);
            right = string_operand(e->right);
            Value result = text_temporary("(VoString){0}", NULL);
            fprintf(output, "    vo_string_append(&%s, %s);\n", result.code, left.code);
            fprintf(output, "    vo_string_append(&%s, %s);\n", result.code, right.code);
            return result;
        }
        Type inferred = hint(e);
        if (inferred)
            expected = inferred;
        else if (!expected && has_fractional_literal(e))
            expected = FLOAT;
        if (e->kind == NEGATE && expected != FLOAT && expected != FLOAT32 &&
            e->left->token.kind == NUMBER &&
            e->left->kind == LITERAL && equal(e->left->token.text, "9223372036854775808"))
            return (Value){"INT64_MIN", INTEGER};
        left = lower(e->left, expected);
        if (nullable(left) || (left.type != INTEGER && left.type != FLOAT && left.type != FLOAT32))
            fail("arithmetic requires numeric operands");
        if (e->kind == NEGATE)
            return (Value){format(left.type == INTEGER ? "vo_sub(0, %s)" : "(-%s)", left.code), left.type};
        left = temporary(left);
        right = expect(e->right, left.type);
        if (left.type == INTEGER) {
            const char *helper = *text == '+' ? "add" : *text == '-' ? "sub" :
                                 *text == 'x' ? "mul" : *text == ':' ? "div" : "mod";
            return (Value){format("vo_%s(%s, %s)", helper, left.code, right.code), INTEGER};
        }
        if (*text == '%')
            fail("modulo requires integer operands");
        return (Value){format("(%s %c %s)", left.code,
                             *text == 'x' ? '*' : *text == ':' ? '/' : *text, right.code), left.type};
    }
    }
    fail("invalid expression");
    return (Value){NULL, INVALID};
}

static const char *quoted_text(const char *begin, const char *end) {
    char *quoted = allocate((size_t)(end - begin) * 4 + 3);
    char *cursor = quoted;
    *cursor++ = '"';
    while (begin < end) {
        unsigned char byte = (unsigned char)*begin++;
        if (byte == '\\' && begin < end) {
            byte = (unsigned char)*begin++;
            switch (byte) {
            case 'n': byte = '\n'; break;
            case 'r': byte = '\r'; break;
            case 't': byte = '\t'; break;
            case '"': case '\\': case '$': case 96: break;
            default: fail("unsupported string escape");
            }
        }
        *cursor++ = '\\';
        *cursor++ = '0' + (byte >> 6);
        *cursor++ = '0' + ((byte >> 3) & 7);
        *cursor++ = '0' + (byte & 7);
    }
    *cursor++ = '"';
    *cursor = 0;
    return quoted;
}

static const char *quoted_source_path(const char *path) {
    size_t length = strlen(path);
    char *normalized = allocate(length + 1);
    size_t i;
    for (i = 0; i < length; i++)
        normalized[i] = path[i] == '\\' ? '/' : path[i];
    normalized[length] = 0;
    return quoted_text(normalized, normalized + length);
}

typedef struct PrintPart {
    const char *start, *end;
    Value value;
    struct PrintPart *next;
} PrintPart;

static PrintPart **append_text(PrintPart **tail, const char *start, const char *end) {
    if (start == end)
        return tail;
    *tail = allocate(sizeof(**tail));
    (*tail)->start = start;
    (*tail)->end = end;
    return &(*tail)->next;
}

static PrintPart **prepare_print(PrintPart **tail, Expression *e, int depth) {
    const char *text = e->token.text;
    if (depth > 256)
        fail("interpolation nesting limit exceeded");
    if (e->kind == LITERAL && e->token.kind == STRING) {
        return append_text(tail, text + 1, text + strlen(text) - 1);
    } else if (e->kind == LITERAL && e->token.kind == TEMPLATE) {
        const char *cursor = text + 1, *start = cursor;
        const char *end = text + strlen(text) - 1;
        Expression *embedded = e->arguments;
        while (cursor < end) {
            if (*cursor == '\\' && cursor + 1 < end) {
                cursor += 2;
            } else if (cursor[0] == '$' && cursor[1] == '{') {
                tail = append_text(tail, start, cursor);
                tail = prepare_print(tail, embedded, depth + 1);
                start = cursor = embedded->interpolation_end;
                embedded = embedded->next;
            } else {
                cursor++;
            }
        }
        return append_text(tail, start, end);
    } else {
        Value value = lower(e, INVALID);
        if (value.type == VOID || value.type == EMBEDDED || (value.type == WEAK && !is_null(e)))
            fail("cannot print %s", type_name(value.type));
        if (is_null(e)) {
            static const char null_text[] = "null";
            return append_text(tail, null_text, null_text + 4);
        }
        *tail = allocate(sizeof(**tail));
        (*tail)->value = value.type == TEXT ? value : temporary(value);
        return &(*tail)->next;
    }
}

static Value lower_template(Expression *e) {
    PrintPart *parts = NULL;
    Value result = text_temporary("(VoString){0}", NULL);
    prepare_print(&parts, e, 0);
    for (PrintPart *part = parts; part; part = part->next) {
        Value value = part->value;
        if (part->start) {
            fprintf(output, "    vo_string_append(&%s, vo_string_literal(%s));\n",
                    result.code, quoted_text(part->start, part->end));
            continue;
        }
        if (value.present)
            fprintf(output, "    if (!%s) vo_string_append(&%s, vo_string_literal(\"null\")); else {\n",
                    value.present, result.code);
        switch (value.type) {
        case TEXT: fprintf(output, "    vo_string_append(&%s, %s);\n", result.code, value.code); break;
        case INTEGER: fprintf(output, "    vo_string_append_int(&%s, %s);\n", result.code, value.code); break;
        case FLOAT: case FLOAT32:
            fprintf(output, "    vo_string_append_float(&%s, %s, %d);\n", result.code, value.code,
                    value.type == FLOAT32 ? 9 : 17);
            break;
        case BOOL: fprintf(output, "    vo_string_append(&%s, vo_string_literal((%s) ? \"true\" : \"false\"));\n",
                           result.code, value.code); break;
        default: fail("cannot interpolate %s", type_name(value.type));
        }
        if (value.present)
            fputs("    }\n", output);
    }
    return result;
}

static void print_expression(Expression *e) {
    PrintPart *parts = NULL;
    prepare_print(&parts, e, 0);
    for (PrintPart *part = parts; part; part = part->next) {
        Value value = part->value;
        if (part->start) {
            fprintf(output, "    vo_write(%s);\n", quoted_text(part->start, part->end));
            continue;
        }
        if (value.present)
            fprintf(output, "    if (!%s) vo_write(\"null\"); else {\n", value.present);
        switch (value.type) {
        case TEXT: fprintf(output, "    vo_write_text(%s);\n", value.code); break;
        case INTEGER: fprintf(output, "    vo_print_int(%s);\n", value.code); break;
        case FLOAT: fprintf(output, "    vo_print_float(%s);\n", value.code); break;
        case FLOAT32: fprintf(output, "    vo_print_float32(%s);\n", value.code); break;
        case BOOL: fprintf(output, "    vo_write((%s) ? \"true\" : \"false\");\n", value.code); break;
        default: fail("cannot print %s", type_name(value.type));
        }
        if (value.present)
            fputs("    }\n", output);
    }
}

static int is_entry(Function *function) {
    return !function->owner && !function->struct_owner && equal(function->name.text, "main");
}

static const char *entry_return(void) {
    for (Function *function = functions; function; function = function->next)
        if (function->builtin_process)
            return "    return vo_process_return_status();\n";
    return "    return 0;\n";
}

static const char *parameter_name(Binding *parameter) {
    const char *prefix = parameter->type == WEAK || managed_value(parameter->type) ?
                         "vo_arg_" : "vo_v_";
    return c_name(prefix, parameter->name);
}

static void named_signature(Function *function, const char *name) {
    if (is_entry(function)) {
        fputs("int main(void)", output);
        return;
    }
    fprintf(output, "%s %s(", c_type(function->external ? function->external_result : function->type), name);
    if (function->closure_invoke) {
        fputs("VoWeakControl *vo_closure_arg", output);
        if (function->parameters)
            fputs(", ", output);
    } else if (function->struct_owner && !function->static_method) {
        fprintf(output, "%s %svo_struct_receiver",
                c_type(function->struct_owner->type), direct_struct_receiver(function) ? "*" : "");
        if (function->parameters)
            fputs(", ", output);
    } else if (function->owner && !function->static_method) {
        if (function == function->owner->constructor)
            fprintf(output, "%s *vo_this_arg", c_symbol("vo_class_", function->owner->name));
        else
            fputs("VoWeakControl *vo_this_arg", output);
        if (function->parameters)
            fputs(", ", output);
    }
    else if (!function->parameters)
        fputs("void", output);
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        fprintf(output, "%s %s%s", c_type(parameter->type),
                parameter_name(parameter),
                parameter->next ? ", " : "");
    }
    fputc(')', output);
}

static void signature(Function *function) {
    named_signature(function, function_name(function));
}

static Function *interface_implementation(Function *root, Class *class_type) {
    for (InterfaceImplementation *entry = interface_implementations; entry; entry = entry->next)
        if (entry->root == root && entry->class_type == class_type)
            return entry->method;
    return NULL;
}

static void emit_virtual_dispatch(Function *root) {
    const char *arguments = "vo_this_arg";
    for (Binding *parameter = root->parameters; parameter; parameter = parameter->next)
        arguments = format("%s, %s", arguments,
                           parameter_name(parameter));
    named_signature(root, dispatch_name(root));
    fputs(" {\n"
          "    VoObject *receiver = vo_weak_target(vo_this_arg);\n"
          "    if (!receiver) abort();\n"
          "    for (const VoTypeInfo *type = receiver->type; type; type = type->base_type) {\n", output);
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        Function *method = find_method(class_type, root->name.text);
        if (!method || method->static_method || method->abstract_method || class_type->interface_type)
            continue;
        if (root->owner->interface_type) {
            if (class_type->abstract_class || !implements_interface(class_type, root->owner))
                continue;
            if (root->generic_origin) {
                method = interface_implementation(root, class_type);
                if (!method)
                    fail("missing generic interface specialization for '%s'", root->name.text);
            }
        } else if (method->owner != class_type || method->virtual_root != root) {
            continue;
        }
        fprintf(output, "        if (type == &%s_type) {\n",
                c_symbol("vo_class_", class_type->name));
        fprintf(output, "            %s%s(%s);\n",
                root->type == VOID ? "" : "return ", function_name(method), arguments);
        if (root->type == VOID)
            fputs("            return;\n", output);
        fputs("        }\n", output);
    }
    fputs("    }\n    abort();\n}\n\n", output);
}

static const char *struct_place(Expression *e, int receiver) {
    if (is_struct_this(e)) {
        if (!direct_struct_receiver(current_function))
            fail("cannot mutate the receiver of a read-only struct method");
        return struct_this_code();
    }
    if (receiver) {
        Binding *binding = e->kind == VARIABLE ? find_local(e->token.text) :
                           e->kind == FIELD ? resolve_field(e) : NULL;
        if (binding && has_nullable_storage(binding->type))
            fail("use a fallback before accessing a field or method of a nullable struct");
    }
    if (e->kind == VARIABLE)
        if (find_local(e->token.text) && find_local(e->token.text)->exception_value)
            return format("(*%s)", c_name("vo_v_", e->token.text));
    if (e->kind == VARIABLE)
        return c_name("vo_v_", e->token.text);
    if (e->kind != FIELD || e->weak_access)
        fail("struct field assignment requires a mutable local or a field reached without '?.'");
    if (resolve_field(e)->declaring_class)
        return field_code(e, c_name("vo_v_", e->left->token.text));
    return format("(%s).%s", struct_place(e->left, 1), c_name("vo_field_", e->token.text));
}

static void emit_assignment(Statement *s) {
    Expression *destination = s->destination;
    Binding *binding;
    const char *slot;
    const char *held = NULL;
    const char *target = NULL;
    const char *strong_receiver = NULL;
    if (destination->kind == INDEX) {
        Binding *list = resolve_list_receiver(destination);
        if (list->list_type == LIST_NATIVE_BUFFER) {
            const char *buffer = c_name("vo_v_", destination->left->token.text);
            Value index = temporary(expect(destination->right, INTEGER));
            fprintf(output, "    vo_native_buffer_check(%s, %s);\n", buffer, index.code);
            Value value = temporary(expect(s->value, INTEGER));
            fprintf(output, "    vo_native_buffer_set(%s, %s, %s);\n", buffer, index.code, value.code);
            return;
        }
        if (list->list_type < 0) {
            lower_map_operation(destination, list, s->value);
            return;
        }
        if (list->list_type == LIST_EMBED)
            fail("embedded list elements cannot be assigned");
        lower_stored_list(destination, list, s->value);
        return;
    }
    if (destination->kind == FIELD) {
        binding = resolve_field(destination);
        if (binding->static_member && binding->type == OBJECT)
            fail("cannot reassign static strong property '%s'", binding->name);
        if (!binding->declaring_class) {
            StructType *structure = struct_for_type(hint(destination->left));
            if (structure && structure->exception_type)
                fail("exception fields are immutable");
            slot = struct_place(destination, 0);
        } else if (destination->weak_access) {
            Binding *receiver = object_binding(destination->left);
            const char *handle = acquire_weak(destination->left, receiver->class_type,
                                              receiver->list_type);
            held = temporary((Value){handle, WEAK}).code;
            track_weak(held);
            fprintf(output, "    if (vo_weak_target(%s)) {\n", held);
            target = format("vo_target_%d", ++temporary_id);
            slot = field_code(destination, target);
        } else {
            const char *receiver = c_name("vo_v_", destination->left->token.text);
            strong_receiver = format("(VoObject *)%s", receiver);
            slot = field_code(destination, receiver);
        }
    } else {
        binding = find_local(s->token.text);
        if (!binding)
            fail("unknown variable '%s'", s->token.text);
        if (equal(binding->name, "this"))
            fail("cannot reassign 'this'");
        if (binding->type == OBJECT)
            fail("cannot reassign strong owner '%s'", s->token.text);
        if (binding->exception_value)
            fail("exception values are immutable");
        slot = c_name("vo_v_", binding->name);
    }
    if (binding->type == EMBEDDED) {
        Expression *source = s->value;
        const char *boundary = cleanup_mark();
        Class *class_type = binding->class_type;
        if (!is_null(source) && (source->kind != NEW_OBJECT ||
            source->list_type != binding->list_type ||
            reference_class(source->token, source->list_type) != binding->class_type))
            fail("embedded field '%s' requires new %s() or null", binding->name,
                 reference_type_name(class_type, binding->list_type));
        const char *arguments = is_null(source) ? "" :
                                constructor_arguments(class_type, binding->list_type, source->arguments);
        if (!is_null(source) && !binding->list_type)
            require_concrete(class_type);
        if (held) {
            fprintf(output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
            fprintf(output, "    if (%s) {\n", target);
        }
        if (is_null(source)) {
            fprintf(output, "    vo_embedded_clear(&%s);\n", slot);
        } else if (!binding->list_type && class_type->constructor) {
            const char *entry, *object = stage_object(class_type, &entry);
            call_constructor(class_type, object, arguments);
            if (held) {
                fprintf(output, "    %s = vo_weak_target(%s);\n", target, held);
                fprintf(output, "    if (%s) {\n", target);
            }
            fprintf(output, "    vo_disarm_owner(&%s);\n", entry);
            fprintf(output, "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
                    held ? target : strong_receiver, slot, object);
            if (held)
                fputs("    } else vo_release_owner();\n", output);
        } else if (binding->list_type < 0) {
            fprintf(output, "    vo_map_require(vo_map_create_field(%s, &%s, &vo_map_type_%d));\n",
                    held ? target : strong_receiver, slot, -binding->list_type);
        } else if (binding->list_type >= LIST_WEAK) {
            fprintf(output, "    vo_require_list(vo_list_create_stored(%s, &%s, %s));\n",
                    held ? target : strong_receiver, slot, list_storage_arguments(binding->list_type));
        } else {
            fprintf(output, "    %s(%s(%s, &%s, &%s_type));\n",
                    binding->list_type ? "vo_require_list" : "vo_require_embedded",
                    binding->list_type ? "vo_list_create_field" : "vo_embedded_create",
                    held ? target : strong_receiver, slot,
                    c_symbol("vo_class_", binding->class_type->name));
        }
        if (held)
            fputs("    }\n", output);
        cleanup_to(boundary);
        if (held)
            fputs("    }\n    vo_release_owner();\n", output);
        this_live = 0;
        return;
    }
    const char *boundary = cleanup_mark();
    Value value;
    if (binding->type == WEAK)
        value = temporary((Value){acquire_weak(s->value, binding->class_type, binding->list_type), WEAK});
    else if (managed_value(binding->type))
        value = expect(s->value, binding->type);
    else
        value = temporary(expect(s->value, binding->type));
    if (held) {
        fprintf(output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
        fprintf(output, "    if (%s) {\n", target);
    }
    if (binding->type == WEAK)
        fprintf(output, "    vo_weak_replace(&%s, %s);\n", slot, value.code);
    else if (base_value_type(binding->type) == TEXT) {
        fprintf(output, "    vo_string_replace(&%s, %s);\n", text_slot(slot, binding->type),
                take_text(value));
        if (binding->type == NULL_TEXT)
            fprintf(output, "    (%s).present = %s;\n", slot, value.present ? value.present : "1");
    }
    else if (managed_struct(binding->type)) {
        /* Fully stage the replacement before dropping the old value. */
        Value staged = temporary((Value){storage_code(value, binding->type, 1), binding->type});
        drop_storage(slot, binding->type);
        fprintf(output, "    %s = %s;\n", slot, staged.code);
    } else
        fprintf(output, "    %s = %s;\n", slot, storage_code(value, binding->type, 1));
    if (held) {
        fputs("    }", output);
        if (binding->type == WEAK)
            fprintf(output, " else vo_weak_release(%s);", value.code);
        fputc('\n', output);
    }
    cleanup_to(boundary);
    if (held)
        fputs("    }\n    vo_release_owner();\n", output);
}

static void emit_iteration_value(const char *slot, Type type, const char *source) {
    Value copy = read_storage(type, source);
    fprintf(output, "    %s %s = %s;\n", c_type(type), slot, storage_code(copy, type, 1));
    track_storage(slot, type);
}

static int lower_try(Function *function, Statement *statement, LoopBoundary *loop_boundary) {
    unsigned id = (unsigned)++temporary_id;
    const char *boundary = format("vo_try_boundary_%u", id);
    const char *frame = format("vo_try_frame_%u", id);
    ExceptionContext context = {
        frame, boundary, statement->finally_body, locals, active_exception_context
    };
    ExceptionContext *outer_context = active_exception_context;
    Binding *outer_locals = locals;
    int body_returns, catch_returns = 1, has_catch = 0, catch_all = 0;
    fprintf(output, "    {\n    VoOwner *%s = vo_owners;\n"
                    "    VoExceptionFrame %s;\n"
                    "    vo_exception_frame_push(&%s, %s);\n"
                    "    if (setjmp(%s.target) == 0) {\n",
            boundary, frame, frame, boundary, frame);
    active_exception_context = &context;
    body_returns = lower_block(function, statement->body, loop_boundary);
    active_exception_context = outer_context;
    if (!body_returns) {
        fprintf(output, "    vo_exception_frame_pop(&%s);\n", frame);
        emit_finally_inline(&context, 0, NULL, VOID);
    }
    fputs("    } else {\n", output);
    fprintf(output, "    vo_exception_frame_pop(&%s);\n", frame);
    for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
        StructType *exception = NULL;
        const char *record = format("vo_caught_exception_%u", (unsigned)++temporary_id);
        const char *catch_boundary = format("vo_catch_boundary_%u", (unsigned)temporary_id);
        const char *catch_frame = format("vo_catch_frame_%u", (unsigned)temporary_id);
        const char *catch_context_name = format("vo_catch_context_%u", (unsigned)temporary_id);
        const char *owner = format("vo_catch_owner_%u", (unsigned)temporary_id);
        ExceptionContext catch_context;
        Binding *catch_outer = locals;
        int caught_returns;
        if (clause->catch_all) {
            if (has_catch)
                fputs("    else {\n", output);
            else
                fputs("    {\n", output);
            catch_all = 1;
        } else {
            exception = struct_for_type(intern_struct(clause->type_name)->type);
            if (!exception || !exception->exception_type) {
                locate(clause->type_name);
                fail("catch type '%s' is not a defined exception", clause->type_name.text);
            }
            fprintf(output, "    %sif (vo_exception_matches(vo_pending_exception, %u)) {\n",
                    has_catch ? "else " : "", (unsigned)exception->type);
            has_catch = 1;
        }
        fprintf(output, "    VoOwner *%s = vo_owners;\n"
                        "    VoExceptionRecord *%s = vo_exception_take_pending();\n"
                        "    VoOwner %s;\n"
                        "    vo_exception_track(&%s, &%s);\n"
                        "    VoCatchContext %s = {%s, vo_catch_context};\n"
                        "    VoExceptionFrame %s;\n"
                        "    vo_exception_frame_push(&%s, %s);\n"
                        "    if (setjmp(%s.target) == 0) {\n"
                        "        vo_catch_context = &%s;\n",
                catch_boundary, record, owner, owner, record, catch_context_name, record,
                catch_frame, catch_frame, catch_boundary, catch_frame, catch_context_name);
        if (exception) {
            const char *slot = c_name("vo_v_", clause->binding.text);
            bind(clause->binding.text, exception->type);
            locals->exception_value = 1;
            fprintf(output, "        %s *%s = (%s *)%s->payload;\n",
                    c_type(exception->type), slot, c_type(exception->type), record);
        }
        catch_context = (ExceptionContext){
            catch_frame, catch_boundary, statement->finally_body, outer_locals, outer_context
        };
        active_exception_context = &catch_context;
        catch_depth++;
        caught_returns = lower_block(function, clause->body, loop_boundary);
        catch_depth--;
        active_exception_context = outer_context;
        locals = catch_outer;
        if (!caught_returns) {
            fprintf(output, "    vo_exception_frame_pop(&%s);\n", catch_frame);
            cleanup_to(catch_boundary);
            emit_finally_inline(&catch_context, 0, NULL, VOID);
        }
        fputs("    } else {\n", output);
        fprintf(output, "        vo_exception_frame_pop(&%s);\n", catch_frame);
        emit_finally_inline(&catch_context, 1, NULL, VOID);
        fputs("        vo_exception_forward();\n        abort();\n    }\n", output);
        fputs("    }\n", output);
        catch_returns = catch_returns && caught_returns;
        if (clause->catch_all)
            break;
    }
    if (!catch_all) {
        if (has_catch)
            fputs("    else {\n", output);
        emit_finally_inline(&context, 1, NULL, VOID);
        fputs("        vo_exception_forward();\n        abort();\n", output);
        if (has_catch)
            fputs("    }\n", output);
    }
    fputs("    }\n    }\n", output);
    locals = outer_locals;
    active_exception_context = outer_context;
    return body_returns && catch_returns;
}

typedef struct SmartState {
    Binding *binding;
    Class *before, *then_type;
    struct SmartState *next;
} SmartState;

static SmartState *save_smart_states(Expression *condition) {
    SmartState *states = NULL;
    Binding *tested = condition->kind == TYPE_TEST && condition->left->kind == VARIABLE ?
                      find_local(condition->left->token.text) : NULL;
    for (Binding *binding = locals; binding; binding = binding->next) {
        if (binding->type != WEAK || binding->list_type ||
            (!binding->smart_class && binding != tested))
            continue;
        SmartState *state = allocate(sizeof(*state));
        *state = (SmartState){binding, binding->smart_class, NULL, states};
        states = state;
    }
    return states;
}

static void invalidate_assigned_smart_types(Statement *statement) {
    for (; statement; statement = statement->next) {
        if (statement->kind == ASSIGN && statement->destination->kind == VARIABLE) {
            Binding *binding = find_local(statement->destination->token.text);
            if (binding)
                binding->smart_class = NULL;
        }
        invalidate_assigned_smart_types(statement->body);
        invalidate_assigned_smart_types(statement->alternative);
        invalidate_assigned_smart_types(statement->finally_body);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            invalidate_assigned_smart_types(arm->body);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            invalidate_assigned_smart_types(clause->body);
    }
}

static void promote_type_test(Expression *condition) {
    if (condition->kind != TYPE_TEST || condition->left->kind != VARIABLE)
        return;
    Binding *binding = find_local(condition->left->token.text);
    if (!binding || binding->type != WEAK || binding->list_type || !binding->class_type)
        return;
    Class *tested = require_class(condition->token);
    Class *current = binding->smart_class ? binding->smart_class : binding->class_type;
    if (!is_subclass(current, tested) &&
        !(tested->interface_type && implements_interface(current, tested)))
        binding->smart_class = tested;
}

static int lower_block(Function *function, Statement *body, LoopBoundary *loop_boundary) {
    int returned = 0;
    int is_main = is_entry(function);
    Binding *outer = locals;
    const char *block_scope = cleanup_mark();
    for (Statement *s = body; s; s = s->next) {
        const char *name = s->token.text;
        locate(s->token);
        switch (s->kind) {
        case SUPER:
            fail("super(...) must be the first statement of a derived constructor");
            break;
        case BLOCK: {
            int block_returns;
            fputs("    {\n", output);
            block_returns = lower_block(function, s->body, loop_boundary);
            returned = returned || block_returns;
            fputs("    }\n", output);
            break;
        }
        case IF: {
            const char *boundary = cleanup_mark();
            Value condition = temporary(expect(s->value, BOOL));
            cleanup_to(boundary);
            SmartState *states = save_smart_states(s->value);
            int entry_live = this_live;
            int then_returns, else_returns = 0;
            fprintf(output, "    if (%s) {\n", condition.code);
            promote_type_test(s->value);
            then_returns = lower_block(function, s->body, loop_boundary);
            for (SmartState *state = states; state; state = state->next) {
                state->then_type = state->binding->smart_class;
                state->binding->smart_class = state->before;
            }
            int then_live = this_live;
            this_live = entry_live;
            if (s->alternative) {
                fputs("    } else {\n", output);
                else_returns = lower_block(function, s->alternative, loop_boundary);
            }
            for (SmartState *state = states; state; state = state->next)
                state->binding->smart_class =
                    state->before && state->then_type && state->binding->smart_class ?
                    state->before : NULL;
            if (!then_returns && !else_returns)
                this_live = then_live && this_live;
            else if (else_returns)
                this_live = then_live;
            fputs("    }\n", output);
            returned = returned || (then_returns && else_returns);
            break;
        }
        case SWITCH: {
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
                invalidate_assigned_smart_types(arm->body);
            const char *scope = cleanup_mark();
            SwitchSubject subject = lower_switch_subject(s->value);
            StructType *enumeration = subject.is_object ? NULL : struct_for_type(subject.value.type);
            if (enumeration && !enumeration->enum_type)
                enumeration = NULL;
            StructType *structure = subject.is_object ? NULL : struct_for_type(subject.value.type);
            if (structure && structure->enum_type)
                structure = NULL;
            validate_switch_patterns(s->switch_arms, subject, enumeration, structure, 0);
            size_t count = 0;
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
                count++;
            SwitchPlan *plans = prepare_switch(s->switch_arms, subject, enumeration, structure);
            const char *label = format("vo_switch_end_%u", (unsigned)++temporary_id);
            LoopBoundary switch_boundary = {
                scope, active_exception_context, loop_boundary, 0, label
            };
            int opened = 0;
            int all_return = count != 0;
            Binding *switch_locals = locals;
            for (size_t i = 0; i < count; ++i) {
                SwitchArm *arm = plans[i].arm;
                if (arm->pattern->kind == SWITCH_DEFAULT) {
                    fputs(opened ? "    else {\n" : "    {\n", output);
                } else {
                    fprintf(output, opened ? "    else if (%s) {\n" : "    if (%s) {\n",
                            plans[i].condition);
                }
                opened = 1;
                const char *arm_scope = cleanup_mark();
                Binding *arm_locals = locals;
                emit_switch_bindings(&plans[i], subject);
                int arm_returns = lower_block(function, arm->body, &switch_boundary);
                all_return = all_return && arm_returns;
                cleanup_to(arm_scope);
                locals = arm_locals;
                fputs("    }\n", output);
            }
            locals = switch_locals;
            fprintf(output, "%s: ;\n", label);
            cleanup_to(scope);
            this_live = 0;
            returned = returned || ((has_default_pattern(s->switch_arms) || enumeration) &&
                                    all_return);
            break;
        }
        case WHILE: {
            Value condition;
            invalidate_assigned_smart_types(s->body);
            /* A later iteration can arrive after an invalidating operation in the body. */
            this_live = 0;
            fputs("    for (;;) {\n", output);
            const char *boundary = cleanup_mark();
            condition = temporary(expect(s->value, BOOL));
            cleanup_to(boundary);
            fprintf(output, "    if (!(%s)) break;\n", condition.code);
            LoopBoundary loop = {boundary, active_exception_context, loop_boundary, 1, NULL};
            lower_block(function, s->body, &loop);
            fputs("    }\n", output);
            break;
        }
        case FOR_IN: {
            invalidate_assigned_smart_types(s->body);
            StructType *enum_iteration = s->value->kind == VARIABLE &&
                !find_local(s->value->token.text) ? find_struct(s->value->token) : NULL;
            if (enum_iteration && enum_iteration->enum_type) {
                if (s->iteration_value.text || s->type != enum_iteration->type)
                    fail("enum iteration requires one value binding of the same enum type");
                require_visible(s->value->token, enum_iteration->exported);
                const char *scope = cleanup_mark();
                const char *index = format("vo_enum_index_%d", ++temporary_id);
                const char *members = c_symbol("vo_enum_members_", enum_iteration->name);
                const char *slot = c_name("vo_v_", name);
                Binding *before_element = locals;
                fputs("    {\n", output);
                fprintf(output, "    for (size_t %s = 0; %s < %s_count; ++%s) {\n",
                        index, index, members, index);
                fprintf(output, "    %s %s = %s[%s].value;\n",
                        c_type(enum_iteration->type), slot, members, index);
                bind(name, enum_iteration->type);
                this_live = 0;
                LoopBoundary loop = {scope, active_exception_context, loop_boundary, 1, NULL};
                lower_block(function, s->body, &loop);
                locals = before_element;
                fputs("    }\n", output);
                cleanup_to(scope);
                fputs("    }\n", output);
                break;
            }
            Binding *source = object_binding(s->value);
            if (source->list_type == LIST_UTF8_DECODER)
                fail("Utf8Decoder iteration is not supported");
            if (source->list_type == LIST_CHILD_PROCESS)
                fail("ChildProcess iteration is not supported");
            if (source->list_type == LIST_NATIVE_RESOURCE)
                fail("NativeResource iteration is not supported");
            if (source->list_type == LIST_NATIVE_BUFFER)
                fail("NativeBuffer iteration is not supported");
            MapType *map = source->list_type < 0 ? map_type(source->list_type) : NULL;
            int paired = s->iteration_value.text != NULL;
            if (paired && (!map || map->value == VOID))
                fail("key/value for-in requires a map");
            if (paired) {
                if (map->value == WEAK || map->value == EMBEDDED ?
                    s->iteration_type || require_class(s->iteration_class) != map->referent :
                    s->iteration_type != map->value)
                    fail("for-in value binding must match the map value type");
            }
            Class *element = s->type ? NULL : require_class(s->class_name);
            if (map ? (map->key == WEAK || map->key == EMBEDDED ?
                       s->type || element != map->key_referent : s->type != map->key) :
                s->type ? source->list_type != value_list_type(s->type) :
                (source->list_type != LIST_WEAK && source->list_type != LIST_EMBED) ||
                source->class_type != element)
                fail("%s", map ? "for-in binding must match the map key type" :
                     "for-in binding must match the list element type");

            const char *handle = format("vo_iter_list_%d", ++temporary_id);
            const char *entry = format("vo_iter_cleanup_%d", ++temporary_id);
            const char *list = format("vo_iter_target_%d", ++temporary_id);
            const char *index = format("vo_iter_index_%d", ++temporary_id);
            const char *next_index = format("vo_iter_next_%d", ++temporary_id);
            const char *slot = c_name("vo_v_", name);
            fputs("    {\n", output);
            const char *scope = cleanup_mark();
            const char *initial = acquire_weak(s->value, map ? NULL : element, source->list_type);
            fprintf(output, "    VoWeakControl *%s = %s;\n", handle, initial);
            cleanup_to(scope);
            fprintf(output, "    size_t %s = 0;\n    VoOwner %s;\n    %s(&%s, &%s, &%s);\n",
                    next_index, entry, map ? "vo_map_begin_iteration" : "vo_list_begin_iteration", entry, handle, next_index);
            const char *iteration_scope = cleanup_mark();
            fputs("    for (;;) {\n", output);
            const char *collection = map ? "VoValueMap" : "VoEmbeddedList";
            fprintf(output, "    %s *%s = (%s *)vo_weak_target(%s);\n", collection, list, collection, handle);
            fprintf(output, "    if (!%s || %s >= %s->count) break;\n", list, next_index, list);
            fprintf(output, "    size_t %s = %s++;\n", index, next_index);
            Binding *before_element = locals;
            const char *map_entry = NULL;
            if (map) {
                map_entry = format("vo_iter_entry_%d", ++temporary_id);
                fprintf(output, "    %s *%s = (%s *)vo_map_ordered(%s)[%s];\n",
                        map_entry_type(map), map_entry, map_entry_type(map), list, index);
            }
            if (s->type) {
                const char *item = map ? format("%s->key", map_entry) :
                                         format("*(%s *)vo_list_stored_at(%s, %s)", c_type(s->type), list, index);
                emit_iteration_value(slot, s->type, item);
            } else {
                if (map && map->key == WEAK)
                    fprintf(output, "    VoWeakControl *%s = vo_weak_copy(%s->key);\n", slot, map_entry);
                else if (map && map->key == EMBEDDED)
                    fprintf(output, "    VoWeakControl *%s = vo_weak_from_owner(%s->header.owned_key);\n",
                            slot, map_entry);
                else if (source->list_type == LIST_WEAK)
                    fprintf(output, "    VoWeakControl *%s = vo_weak_copy(vo_list_read_weak(%s, %s));\n",
                            slot, list, index);
                else
                    fprintf(output, "    VoWeakControl *%s = vo_weak_from_owner(%s->items[%s]);\n", slot, list, index);
                track_weak(slot);
            }
            bind(name, s->type ? s->type : WEAK);
            locals->class_type = element;
            if (paired) {
                const char *value_slot = c_name("vo_v_", s->iteration_value.text);
                locate(s->iteration_value);
                if (map->value == WEAK || map->value == EMBEDDED) {
                    if (map->value == WEAK)
                        fprintf(output, "    VoWeakControl *%s = %s->value ? vo_weak_copy(%s->value->block) : NULL;\n",
                                value_slot, map_entry, map_entry);
                    else
                        fprintf(output, "    VoWeakControl *%s = vo_weak_from_owner(%s->header.owned);\n",
                                value_slot, map_entry);
                    track_weak(value_slot);
                    bind(s->iteration_value.text, WEAK);
                    locals->class_type = map->referent;
                } else {
                    emit_iteration_value(value_slot, map->value, format("%s->value", map_entry));
                    bind(s->iteration_value.text, map->value);
                }
            }
            this_live = 0;
            LoopBoundary loop = {iteration_scope, active_exception_context, loop_boundary, 1, NULL};
            lower_block(function, s->body, &loop);
            locals = before_element;
            cleanup_to(iteration_scope);
            fputs("    }\n", output);
            cleanup_to(scope);
            fputs("    }\n", output);
            break;
        }
        case BREAK:
        case CONTINUE:
            if (finally_depth)
                fail("break and continue cannot exit a finally block");
            {
                const LoopBoundary *target = loop_boundary;
                if (s->kind == CONTINUE)
                    while (target && !target->is_loop)
                        target = target->parent;
                if (!target)
                    fail("'%s' requires an enclosing %s", name,
                         s->kind == CONTINUE ? "loop" : "loop or switch");
                emit_exception_unwind_until(target->exception_context, NULL, VOID);
                cleanup_to(target->owner);
                if (s->kind == BREAK && !target->is_loop) {
                    fprintf(output, "    goto %s;\n", target->break_label);
                    break;
                }
            }
            fprintf(output, "    %s;\n", name);
            break;
        case TRY:
            invalidate_assigned_smart_types(s->body);
            invalidate_assigned_smart_types(s->finally_body);
            for (CatchClause *clause = s->catches; clause; clause = clause->next)
                invalidate_assigned_smart_types(clause->body);
            returned = returned || lower_try(function, s, loop_boundary);
            break;
        case THROW: {
            const char *boundary = cleanup_mark();
            Value value = lower(s->value, INVALID);
            StructType *exception = struct_for_type(value.type);
            if (!exception || !exception->exception_type)
                fail("throw requires an exception value");
            fprintf(output, "    %s(%s, %s, %d);\n",
                    c_symbol("vo_throw_", exception->name),
                    storage_code(value, exception->type, 1),
                    quoted_source_path(s->token.path), s->token.line);
            cleanup_to(boundary);
            returned = 1;
            this_live = 0;
            break;
        }
        case RETHROW:
            if (!catch_depth)
                fail("rethrow is only permitted inside a catch clause");
            fputs("    vo_exception_rethrow();\n", output);
            returned = 1;
            this_live = 0;
            break;
        case OWN: {
            StructType *owned_type = struct_for_type(s->type);
            if (owned_type && owned_type->callable_type) {
                if (!s->value || s->value->kind != LAMBDA)
                    fail("strong callable local '%s' requires a closure literal", name);
                lower_lambda(s->value, s->type, name, NULL, NULL);
                bind(name, s->type);
                locals->closure_owner = 1;
                break;
            }
            if (s->list_type == LIST_UTF8_DECODER) {
                if (s->list_constructor != LIST_UTF8_DECODER ||
                    token_module(s->constructor) != token_module(s->class_name) || s->value->arguments)
                    fail("Utf8Decoder constructor expects no arguments");
                const char *owner = c_name("vo_owner_", name);
                fprintf(output, "    VoOwner %s;\n    VoUtf8Decoder *%s = vo_utf8_decoder_new(&%s);\n",
                        owner, c_name("vo_v_", name), owner);
                bind(name, OBJECT);
                locals->list_type = LIST_UTF8_DECODER;
                locals->class_name = s->class_name;
                break;
            }
            if (s->list_type == LIST_CHILD_PROCESS) {
                Expression *executable = s->value->arguments;
                Expression *arguments = executable ? executable->next : NULL;
                if (s->list_constructor != LIST_CHILD_PROCESS ||
                    token_module(s->constructor) != token_module(s->class_name) ||
                    !executable || !arguments || arguments->next ||
                    executable->argument_label || arguments->argument_label)
                    fail("ChildProcess constructor expects an executable and a local List<string>");
                Binding *list = arguments->kind == VARIABLE ? find_local(arguments->token.text) : NULL;
                if (!list || (list->type != OBJECT && list->type != WEAK) ||
                    list->list_type != value_list_type(TEXT))
                    fail("ChildProcess constructor requires a local List<string>");
                const char *boundary = cleanup_mark();
                Value command = temporary(expect(executable, TEXT));
                const char *owner = c_name("vo_owner_", name);
                const char *child = c_name("vo_v_", name);
                const char *result = format("vo_child_result_%d", ++temporary_id);
                fprintf(output, "    VoOwner %s;\n    VoChildProcess *%s = vo_child_new(&%s);\n",
                        owner, child, owner);
                const char *list_code = c_name("vo_v_", list->name);
                if (list->type == WEAK)
                    list_code = format("(VoEmbeddedList *)vo_weak_target(%s)", list_code);
                fprintf(output, "    VoProcessResult %s = vo_child_stream_start(%s, %s, %s);\n",
                        result, child, command.code, list_code);
                emit_child_process_error(s->token, token_module(s->class_name), result);
                fprintf(output, "    vo_disarm_owner(&%s);\n", owner);
                cleanup_to(boundary);
                fprintf(output, "    vo_track_owner(&%s, (VoObject *)%s);\n", owner, child);
                bind(name, OBJECT);
                locals->list_type = LIST_CHILD_PROCESS;
                locals->class_name = s->class_name;
                this_live = 0;
                break;
            }
            if (s->list_type == LIST_NATIVE_RESOURCE) {
                Expression *factory = s->value->arguments;
                Expression *release = factory ? factory->next : NULL;
                if (s->list_constructor != LIST_NATIVE_RESOURCE || !factory || !release ||
                    release->next || factory->argument_label || release->argument_label)
                    fail("NativeResource constructor expects a factory call and release function");
                if (factory->kind != CALL || factory->weak_access || factory->type_arguments ||
                    !factory->left || factory->left->kind != VARIABLE ||
                    find_local(factory->left->token.text))
                    fail("NativeResource requires a direct external factory call");
                Function *opener = find_function_call(factory);
                if (!opener || !opener->external || opener->external_result != NATIVE_PTR)
                    fail("NativeResource requires a direct external factory call returning NativePtr");
                if (!factory->unsafe_context)
                    fail("call to external function '%s' requires an unsafe block", opener->name.text);
                for (Expression *argument = factory->arguments; argument; argument = argument->next)
                    if (argument->argument_label && !find_local(argument->argument_label))
                        fail("external function '%s' does not accept named arguments", opener->name.text);
                if (release->kind != VARIABLE || find_local(release->token.text))
                    fail("NativeResource requires an external release function");
                Function *closer = find_function(release->token);
                if (!closer || !closer->external || closer->external_result != VOID ||
                    !closer->parameters || closer->parameters->type != NATIVE_PTR ||
                    closer->parameters->next)
                    fail("NativeResource release function must have signature void (NativePtr)");
                require_visible(release->token, closer->exported);
                opener->external_called = 1;
                closer->external_called = 1;
                const char *owner = c_name("vo_owner_", name);
                const char *resource = c_name("vo_v_", name);
                fprintf(output, "    VoOwner %s;\n    VoNativeResource *%s = vo_native_resource_new(&%s, %s);\n",
                        owner, resource, owner, function_name(closer));
                const char *boundary = cleanup_mark();
                const char *arguments = lower_arguments(factory->arguments, opener, "");
                fprintf(output, "    %s->handle = %s(%s);\n", resource, function_name(opener), arguments);
                cleanup_to(boundary);
                bind(name, OBJECT);
                locals->list_type = LIST_NATIVE_RESOURCE;
                this_live = 0;
                break;
            }
            Class *class_type = reference_class(s->class_name, s->list_type);
            const char *type_name;
            const char *owner_name;
            if (!s->list_type)
                require_concrete(class_type);
            if (s->list_constructor != s->list_type ||
                reference_class(s->constructor, s->list_constructor) != class_type)
                fail("constructor must match %s '%s'", s->list_type ? "list type" : "class",
                     reference_type_name(class_type, s->list_type));
            type_name = class_type ? c_symbol("vo_class_", class_type->name) : NULL;
            owner_name = c_name("vo_owner_", name);
            const char *boundary = cleanup_mark();
            const char *arguments;
            if (s->list_type == LIST_NATIVE_BUFFER) {
                Expression *size = s->value->arguments;
                if (!size || size->next || size->argument_label)
                    fail("NativeBuffer constructor expects one positional size");
                arguments = temporary(expect(size, INTEGER)).code;
            } else {
                arguments = constructor_arguments(class_type, s->list_type, s->value->arguments);
            }
            bind(name, OBJECT);
            locals->class_type = class_type;
            locals->list_type = s->list_type;
            fprintf(output, "    VoOwner %s;\n", owner_name);
            if (s->list_type == LIST_NATIVE_BUFFER)
                fprintf(output, "    VoNativeBuffer *%s = vo_native_buffer_new(&%s, %s);\n",
                        c_name("vo_v_", name), owner_name, arguments);
            else if (s->list_type < 0)
                fprintf(output, "    VoValueMap *%s = vo_map_new_owner(&%s, &vo_map_type_%d);\n",
                        c_name("vo_v_", name), owner_name, -s->list_type);
            else if (s->list_type >= LIST_WEAK)
                fprintf(output, "    VoEmbeddedList *%s = vo_list_new_stored(&%s, %s);\n",
                        c_name("vo_v_", name), owner_name, list_storage_arguments(s->list_type));
            else
                fprintf(output, "    %s *%s = %s(&%s, &%s_type);\n",
                        s->list_type ? "VoEmbeddedList" : type_name, c_name("vo_v_", name),
                        s->list_type ? "vo_list_new_owner" : "vo_new_owner", owner_name, type_name);
            if (!s->list_type)
                emit_class_field_defaults(class_type, c_name("vo_v_", name));
            if (!s->list_type && class_type->constructor)
                call_constructor(class_type, c_name("vo_v_", name), arguments);
            if (!s->list_type && class_type->constructor)
                this_live = 0;
            fprintf(output, "    vo_disarm_owner(&%s);\n", owner_name);
            cleanup_to(boundary);
            fprintf(output, "    vo_track_owner(&%s, (VoObject *)%s);\n", owner_name, c_name("vo_v_", name));
            break;
        }
        case OBSERVE: {
            Class *class_type = reference_class(s->class_name, s->list_type);
            const char *slot = c_name("vo_v_", name);
            const char *boundary = cleanup_mark();
            const char *initial = acquire_weak(s->value, class_type, s->list_type);
            bind(name, WEAK);
            locals->class_type = class_type;
            locals->list_type = s->list_type;
            fprintf(output, "    VoWeakControl *%s = %s;\n", slot, initial);
            cleanup_to(boundary);
            track_weak(slot);
            break;
        }
        case DECLARE: {
            const char *slot = c_name("vo_v_", name);
            int owns_storage = managed_value(s->type);
            StructType *declared_type = struct_for_type(base_value_type(s->type));
            if (declared_type && declared_type->exception_type)
                fail("exception values can only be bound in a catch clause");
            if (s->value && s->value->kind == LAMBDA &&
                (!declared_type || !declared_type->callable_type))
                fail("closure literal requires a callable type");
            if (s->value && s->value->kind == LAMBDA)
                fail("capturing closure local '%s' must be declared with s_ ownership", name);
            if (s->type == VOID)
                fail("variable '%s' cannot have type void", name);
            if (owns_storage) {
                const char *initial = value_default_code(s->type);
                fprintf(output, "    %s %s = %s;\n", c_type(s->type), slot,
                        initial ? initial : "{0}");
                track_storage(slot, s->type);
            }
            const char *boundary = cleanup_mark();
            if (owns_storage) {
                if (s->value) {
                    Value value = expect(s->value, s->type);
                    fprintf(output, "    %s = %s;\n", slot, storage_code(value, s->type, 1));
                }
            } else {
                const char *initial = has_nullable_storage(s->type) || struct_for_type(s->type) ? "{0}" : "0";
                const char *default_value = value_default_code(s->type);
                if (default_value)
                    initial = default_value;
                if (s->value)
                    initial = storage_code(expect(s->value, s->type), s->type, 1);
                fprintf(output, "    %s %s = %s;\n", c_type(s->type), slot, initial);
            }
            cleanup_to(boundary);
            bind(name, s->type);
            break;
        }
        case ASSIGN:
            emit_assignment(s);
            if (s->destination->kind == VARIABLE) {
                Binding *assigned = find_local(s->destination->token.text);
                if (assigned)
                    assigned->smart_class = NULL;
            }
            break;
        case RETURN:
            if (finally_depth)
                fail("return is not permitted inside a finally block");
            if (s->value && s->value->kind == LAMBDA)
                fail("capturing closures cannot be returned");
            if (s->value && s->value->kind == VARIABLE) {
                Binding *returned = find_local(s->value->token.text);
                if (returned && returned->closure_owner)
                    fail("capturing closure owner '%s' cannot be returned", returned->name);
            }
            if (function->type == VOID && !s->value) {
                emit_exception_unwind_until(NULL, NULL, VOID);
                fputs("    vo_exception_frame_pop(&vo_function_exception);\n", output);
                cleanup_to("vo_function_scope");
                fputs(is_main ? entry_return() : "    return;\n", output);
            } else if (function->type != VOID && s->value) {
                const char *boundary = cleanup_mark();
                Value value = expect(s->value, function->type);
                value = temporary((Value){storage_code(value, function->type, 1), function->type});
                cleanup_to(boundary);
                emit_exception_unwind_until(NULL, managed_value(function->type) ? value.code : NULL,
                                            function->type);
                fputs("    vo_exception_frame_pop(&vo_function_exception);\n", output);
                cleanup_to("vo_function_scope");
                fprintf(output, "    return %s;\n", take_return_storage(value.code, function->type));
            } else {
                fail("return does not match %s", type_name(function->type));
            }
            returned = 1;
            break;
        case INVOKE: {
            const char *boundary = cleanup_mark();
            if (s->value->kind == METHOD) {
                lower(s->value, VOID);
                cleanup_to(boundary);
                break;
            }
            if (s->value->kind != CALL)
                fail("expected an assignment or function call");
            if (!s->value->token.qualified && equal(s->value->token.text, "print")) {
                Expression *argument = s->value->arguments;
                if (!argument || argument->next)
                    fail("print requires one argument");
                print_expression(argument);
                fputs("    vo_write(\"\\n\");\n", output);
            } else {
                Value value = lower(s->value, INVALID);
                fprintf(output, "    %s;\n", value.code);
            }
            cleanup_to(boundary);
            break;
        }
        }
        fputs("#ifdef VO4_RUNTIME_VALIDATE\n"
              "    vo_validate_runtime(1);\n"
              "#endif\n", output);
    }
    if (!returned)
        cleanup_to(block_scope);
    locals = outer;
    return returned;
}

static void lower_function(Function *function) {
    int returned;
    int constructing = function->owner && function == function->owner->constructor;
    Statement *body = function->body;
    reset_bindings();
    active_exception_context = NULL;
    catch_depth = 0;
    finally_depth = 0;
    current_class = function->owner;
    current_struct = function->struct_owner;
    current_function = function;
    this_live = function->owner && !constructing && !function->static_method;
    signature(function);
    fputs(" {\n", output);
    if (is_entry(function))
        fputs("    if (atexit(vo_cleanup_statics) != 0) {\n"
              "        fputs(\"VO4 could not register static cleanup\\n\", stderr);\n"
              "        vo_cleanup_and_exit();\n"
              "    }\n", output);
    fputs(
          "    VoOwner *vo_function_scope = vo_owners;\n"
          "    VoExceptionFrame vo_function_exception;\n"
          "    vo_exception_frame_push(&vo_function_exception, vo_function_scope);\n"
          "    if (setjmp(vo_function_exception.target) != 0) {\n"
          "        vo_exception_frame_pop(&vo_function_exception);\n"
          "        vo_exception_forward();\n"
          "        abort();\n"
          "    }\n", output);
    if (function->closure_invoke) {
        const char *environment = "vo_closure_environment";
        const char *type = c_symbol("vo_class_", function->closure_type->name);
        fprintf(output, "    %s *%s = (%s *)vo_weak_target(vo_closure_arg);\n"
                        "    if (!%s) abort();\n",
                type, environment, type, environment);
        for (Binding *capture = function->captures; capture; capture = capture->next) {
            const char *slot = c_name("vo_v_", capture->name);
            const char *source = format("%s->%s", environment,
                                        c_name("vo_field_", capture->name));
            bind(capture->name, capture->type);
            locals->class_type = capture->class_type;
            locals->list_type = capture->list_type;
            locals->exception_value = capture->exception_value;
            if (capture->type == WEAK) {
                fprintf(output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot, source);
                track_weak(slot);
            } else {
                Value copy = read_storage(capture->type, source);
                fprintf(output, "    %s %s = %s;\n", c_type(capture->type), slot,
                        storage_code(copy, capture->type, 1));
                track_storage(slot, capture->type);
            }
        }
    }
    if (current_struct && !function->static_method)
        bind("this", current_struct->type);
    if (function->owner && !constructing && !function->static_method) {
        const char *slot = c_name("vo_v_", "this");
        bind("this", WEAK);
        locals->class_type = function->owner;
        fprintf(output, "    VoWeakControl *%s = vo_weak_copy(vo_this_arg);\n", slot);
        track_weak(slot);
    }
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        bind(parameter->name, parameter->type);
        locals->class_type = parameter->class_type;
        locals->list_type = parameter->list_type;
        if (parameter->type == WEAK) {
            const char *slot = c_name("vo_v_", parameter->name);
            fprintf(output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot,
                    c_name("vo_arg_", parameter->name));
            track_weak(slot);
        } else if (managed_struct(parameter->type)) {
            const char *slot = c_name("vo_v_", parameter->name);
            fprintf(output, "    %s %s = %s(%s);\n", c_type(parameter->type), slot,
                    struct_helper(parameter->type, "vo_struct_copy_"), parameter_name(parameter));
            track_storage(slot, parameter->type);
        } else if (base_value_type(parameter->type) == TEXT) {
            const char *slot = c_name("vo_v_", parameter->name);
            const char *payload = text_slot(slot, parameter->type);
            fprintf(output, "    %s %s = %s;\n", c_type(parameter->type), slot,
                    parameter_name(parameter));
            fprintf(output, "    %s = vo_string_copy(%s);\n", payload, payload);
            track_text(payload);
        }
    }
    if (constructing) {
        Class *base = function->owner->base;
        const char *slot = c_name("vo_v_", "this");
        if (base) {
            Expression *arguments = NULL;
            if (body && body->kind == SUPER) {
                locate(body->token);
                arguments = body->value->arguments;
                body = body->next;
            } else if (base->constructor && base->constructor->parameters) {
                fail("derived constructor must call super(...) with arguments");
            }
            const char *boundary = cleanup_mark();
            const char *values = constructor_arguments(base, 0, arguments);
            if (base->constructor)
                call_constructor(base, "&vo_this_arg->base", values);
            cleanup_to(boundary);
        }
        bind("this", OBJECT);
        locals->class_type = function->owner;
        fprintf(output, "    %s *%s = vo_this_arg;\n",
                c_symbol("vo_class_", function->owner->name), slot);
    }
    returned = lower_block(function, body, NULL);
    if (!returned && function->type != VOID)
        fail("function '%s' must return %s", function->name.text, type_name(function->type));
    if (!returned) {
        cleanup_to("vo_function_scope");
        fputs("    vo_exception_frame_pop(&vo_function_exception);\n", output);
    }
    if (!returned && is_entry(function))
        fputs(entry_return(), output);
    fputs("}\n\n", output);
}

static const char *map_hash_code(Type type, const char *value, const char *seed) {
    if (has_nullable_storage(type)) {
        const char *present = format("(%s).present", value);
        const char *payload = format("(%s).value", value);
        const char *present_seed = format("vo_map_mix(%s, 1)", seed);
        return format("(%s ? %s : vo_map_mix(%s, 0))", present,
                      map_hash_code(base_value_type(type), payload, present_seed), seed);
    }
    StructType *structure = struct_for_type(type);
    if (structure && !structure->enum_type)
        return format("%s(%s, %s)", c_symbol("vo_struct_hash_", structure->name), value, seed);
    return type == TEXT ? format("vo_map_hash_text(%s, %s)", seed, value) :
           format("vo_map_mix(%s, (uint64_t)(%s))", seed, value);
}

static void emit_managed_struct(StructType *structure, const char *name) {
    Type type = structure->type;
    const char *drop = struct_helper(type, "vo_struct_drop_");
    const char *try_copy = struct_helper(type, "vo_struct_try_copy_");
    fprintf(output, "static void %s(void *slot) {\n    %s *value = slot;\n", drop, name);
    for (Binding *field = structure->fields; field; field = field->next)
        drop_storage(format("value->%s", c_name("vo_field_", field->name)), field->type);
    fputs("}\n\n", output);

    /* Keep both operands untouched until every field has been copied. */
    fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                    "    %s staged = {0};\n", try_copy, name, name, name);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = c_name("vo_field_", field->name);
        const char *staged = format("staged.%s", member);
        const char *source = format("source->%s", member);
        if (base_value_type(field->type) == TEXT) {
            if (field->type == NULL_TEXT)
                fprintf(output, "    %s.present = %s.present;\n", staged, source);
            fprintf(output, "    if (!vo_string_try_clone(&%s, %s)) goto failed;\n",
                    text_slot(staged, field->type), text_slot(source, field->type));
        } else if (managed_struct(field->type)) {
            fprintf(output, "    if (!%s(&%s, &%s)) goto failed;\n",
                    struct_helper(field->type, "vo_struct_try_copy_"), staged, source);
        } else {
            fprintf(output, "    %s = %s;\n", staged, source);
        }
    }
    fprintf(output, "    %s(destination);\n    *destination = staged;\n    return 1;\n"
                    "failed:\n    %s(&staged);\n    return 0;\n}\n\n", drop, drop);
    fprintf(output, "static %s %s(%s source) {\n    %s copy = {0};\n"
                    "    if (!%s(&copy, &source)) vo_string_failure();\n    return copy;\n}\n\n",
            name, struct_helper(type, "vo_struct_copy_"), name, name, try_copy);
    fprintf(output, "static %s %s(%s *slot) {\n    %s value = *slot;\n"
                    "    *slot = (%s){0};\n    return value;\n}\n\n",
            name, struct_helper(type, "vo_struct_take_"), name, name, name);
    if (has_callable_weak_references(structure)) {
        fprintf(output, "static void %s(void *payload, VoWeakReferenceVisitor visit) {\n"
                        "    %s *value = payload;\n",
                struct_weak_visitor(type), name);
        for (Binding *field = structure->fields; field; field = field->next) {
            StructType *nested = struct_for_type(base_value_type(field->type));
            if (nested && has_callable_weak_references(nested))
                fprintf(output, "    %s(&value->%s, visit);\n",
                        struct_weak_visitor(field->type), c_name("vo_field_", field->name));
        }
        fputs("}\n\n", output);
    }
}

static void emit_callable_type(StructType *callable, const char *name) {
    fprintf(output, "typedef struct %s {\n"
                    "    VoWeakControl *target;\n"
                    "    %s (*invoke)(VoWeakControl *",
            name, c_type(callable->callable_result));
    for (CallableParameter *parameter = callable->callable_parameters;
         parameter; parameter = parameter->next)
        fprintf(output, ", %s", c_type(parameter->type));
    fprintf(output, ");\n} %s;\n", name);

    fprintf(output, "static void %s(void *payload) {\n"
                    "    %s *value = payload;\n"
                    "    vo_weak_release(value->target);\n"
                    "    *value = (%s){0};\n"
                    "}\n\n",
            struct_helper(callable->type, "vo_struct_drop_"), name, name);
    fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                    "    %s staged = *source;\n"
                    "    if (staged.target && !vo_weak_retain(staged.target)) return 0;\n"
                    "    %s(destination);\n"
                    "    *destination = staged;\n"
                    "    return 1;\n"
                    "}\n\n",
            struct_helper(callable->type, "vo_struct_try_copy_"), name, name, name,
            struct_helper(callable->type, "vo_struct_drop_"));
    fprintf(output, "static %s %s(%s source) {\n"
                    "    %s copy = {0};\n"
                    "    if (!%s(&copy, &source)) vo_weak_failure();\n"
                    "    return copy;\n"
                    "}\n\n",
            name, struct_helper(callable->type, "vo_struct_copy_"), name, name,
            struct_helper(callable->type, "vo_struct_try_copy_"));
    fprintf(output, "static %s %s(%s *slot) {\n"
                    "    %s value = *slot;\n"
                    "    *slot = (%s){0};\n"
                    "    return value;\n"
                    "}\n\n",
            name, struct_helper(callable->type, "vo_struct_take_"), name, name, name);
    fprintf(output, "static int %s(%s left, %s right) {\n"
                    "    return left.target == right.target && left.invoke == right.invoke;\n"
                    "}\n\n",
            c_symbol("vo_struct_equal_", callable->name), name, name);
    fprintf(output, "static void %s(void *payload, VoWeakReferenceVisitor visit) {\n"
                    "    visit(((%s *)payload)->target);\n"
                    "}\n\n",
            struct_weak_visitor(callable->type), name);
}

static void emit_struct(StructType *structure) {
    if (structure->enum_type)
        return;
    const char *name = c_type(structure->type);
    if (structure->callable_type) {
        emit_callable_type(structure, name);
        return;
    }
    fprintf(output, "typedef struct %s {\n", name);
    if (!structure->fields)
        fputs("    uint8_t empty;\n", output);
    for (Binding *field = structure->fields; field; field = field->next)
        fprintf(output, "    %s %s;\n", c_type(field->type), c_name("vo_field_", field->name));
    fprintf(output, "} %s;\n", name);
    Type optional = nullable_type(structure->type);
    if (optional)
        fprintf(output, "typedef struct { uint8_t present; %s value; } %s;\n",
                name, c_type(optional));
    if (structure->managed)
        emit_managed_struct(structure, name);
    if (optional && structure->managed) {
        const char *nullable = c_type(optional);
        const char *drop = struct_helper(optional, "vo_struct_drop_");
        const char *copy = struct_helper(optional, "vo_struct_try_copy_");
        fprintf(output, "static void %s(void *slot) {\n"
                        "    %s *value = slot;\n"
                        "    %s(&value->value);\n"
                        "    value->present = 0;\n}\n\n",
                drop, nullable, struct_helper(structure->type, "vo_struct_drop_"));
        fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                        "    %s staged = {0};\n"
                        "    if (source->present && !%s(&staged.value, &source->value)) return 0;\n"
                        "    staged.present = source->present;\n"
                        "    %s(destination);\n"
                        "    *destination = staged;\n"
                        "    return 1;\n}\n\n",
                copy, nullable, nullable, nullable,
                struct_helper(structure->type, "vo_struct_try_copy_"), drop);
        fprintf(output, "static %s %s(%s source) {\n"
                        "    %s copy = {0};\n"
                        "    if (!%s(&copy, &source)) vo_string_failure();\n"
                        "    return copy;\n}\n\n",
                nullable, struct_helper(optional, "vo_struct_copy_"), nullable, nullable, copy);
        fprintf(output, "static %s %s(%s *slot) {\n"
                        "    %s value = *slot;\n"
                        "    *slot = (%s){0};\n"
                        "    return value;\n}\n\n",
                nullable, struct_helper(optional, "vo_struct_take_"), nullable, nullable, nullable);
        if (has_callable_weak_references(structure))
            fprintf(output, "static void %s(void *payload, VoWeakReferenceVisitor visit) {\n"
                            "    %s *value = payload;\n"
                            "    if (value->present) %s(&value->value, visit);\n}\n\n",
                    struct_weak_visitor(optional), nullable, struct_weak_visitor(structure->type));
    }

    fprintf(output, "static int %s(%s left, %s right) {\n",
            c_symbol("vo_struct_equal_", structure->name), name, name);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = c_name("vo_field_", field->name);
        Value left = unpack_storage((Value){format("left.%s", member), field->type}, NULL);
        Value right = unpack_storage((Value){format("right.%s", member), field->type}, NULL);
        fprintf(output, "    if (!(%s)) return 0;\n", value_equality(left, right));
    }
    fputs("    return 1;\n}\n\n", output);
    if (map_types && map_key_supported(structure->type)) {
        fprintf(output, "static uint64_t %s(%s key, uint64_t seed) {\n",
                c_symbol("vo_struct_hash_", structure->name), name);
        for (Binding *field = structure->fields; field; field = field->next) {
            const char *member = format("key.%s", c_name("vo_field_", field->name));
            fprintf(output, "    seed = %s;\n", map_hash_code(field->type, member, "seed"));
        }
        fputs("    return seed;\n}\n\n", output);
    }
}

static void emit_exception_type(StructType *structure) {
    const char *type = c_type(structure->type);
    const char *drop = "NULL";
    if (structure->managed) {
        drop = c_symbol("vo_exception_drop_", structure->name);
        fprintf(output, "static void %s(void *payload) {\n"
                        "    %s((%s *)payload);\n"
                        "}\n\n",
                drop, struct_helper(structure->type, "vo_struct_drop_"), type);
    }
    fprintf(output,
            "static void %s(%s value, const char *path, int line) {\n"
            "    VoExceptionRecord *record = malloc(sizeof(*record));\n"
            "    %s *payload = malloc(sizeof(*payload));\n"
            "    if (!record || !payload) {\n"
            "        free(record);\n"
            "        free(payload);\n",
            c_symbol("vo_throw_", structure->name), type, type);
    if (structure->managed)
        fprintf(output, "        %s(&value);\n", struct_helper(structure->type, "vo_struct_drop_"));
    fputs("        fputs(\"VO4 exception storage failed\\n\", stderr);\n"
          "        vo_cleanup_and_exit();\n"
          "    }\n"
          "    *payload = value;\n"
          "    *record = (VoExceptionRecord){\n",
          output);
    fprintf(output, "        .type = %u,\n"
                    "        .name = %s,\n"
                    "        .path = path,\n"
                    "        .line = line,\n"
                    "        .payload = payload,\n"
                    "        .drop_payload = %s\n"
                    "    };\n"
                    "    vo_exception_raise_record(record);\n"
                    "}\n\n",
            (unsigned)structure->type,
            quoted_text(structure->name.text, structure->name.text + strlen(structure->name.text)), drop);
}

static void emit_map_type(MapType *type) {
    int id = -type->id;
    const char *entry = map_entry_type(type);
    if (type->key == EMBEDDED) {
        fprintf(output, "typedef struct { VoMapEntry header; VoObject *key; ");
        if (type->value != EMBEDDED && type->value != VOID)
            fprintf(output, "%s value; ", type->value == WEAK ? "VoWeakEntry *" : c_type(type->value));
        fprintf(output,
                "} %s;\n"
                "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                "    return vo_map_mix(seed, (uintptr_t)*(VoObject * const *)key);\n}\n"
                "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                "    return ((const %s *)entry)->key == *(VoObject * const *)key;\n}\n"
                "static void vo_map_drop_%d(VoMapEntry *entry) {\n",
                entry, id, id, entry, id);
        if (type->value == WEAK)
            fprintf(output, "    vo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
        else
            drop_storage(format("((%s *)entry)->value", entry), type->value);
        fputs("}\n", output);
        if (type->value == VOID)
            fprintf(output, "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d, offsetof(%s, key), NULL, NULL, 1};\n\n",
                    id, entry, id, id, id, entry);
        else
            fprintf(output, "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d};\n\n",
                    id, entry, id, id, id);
        return;
    }
    if (type->key == WEAK && type->value != VOID) {
        fprintf(output, "typedef struct { VoMapEntry header; VoWeakControl *key; VoWeakEntry *weak_entry; %s } %s;\n"
                        "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                        "    return vo_map_mix(seed, (uintptr_t)*(VoWeakControl * const *)key);\n}\n"
                        "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                        "    return ((const %s *)entry)->key == *(VoWeakControl * const *)key;\n}\n"
                        "static void vo_map_drop_%d(VoMapEntry *entry) {\n"
                        "    vo_weak_entry_drop(&((%s *)entry)->weak_entry);\n",
                type->value == EMBEDDED ? "" :
                format("%s value;", type->value == WEAK ? "VoWeakEntry *" : c_type(type->value)),
                entry, id, id, entry, id, entry);
        if (type->value == WEAK)
            fprintf(output, "    vo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
        else
            drop_storage(format("((%s *)entry)->value", entry), type->value);
        fprintf(output, "}\nstatic const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d};\n\n",
                id, entry, id, id, id);
        return;
    }
    if (type->key == WEAK) {
        fprintf(output, "typedef struct { VoMapEntry header; VoWeakControl *key; VoWeakEntry *weak_entry; } %s;\n"
                        "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                        "    return vo_map_mix(seed, (uintptr_t)*(VoWeakControl * const *)key);\n}\n"
                        "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                        "    return ((const %s *)entry)->key == *(VoWeakControl * const *)key;\n}\n"
                        "static void vo_map_drop_%d(VoMapEntry *entry) {\n"
                        "    vo_weak_entry_drop(&((%s *)entry)->weak_entry);\n}\n"
                        "static VoEmbedStatus vo_set_copy_%d(VoValueMap *set, const VoMapEntry *source) {\n"
                        "    VoOwner *scope = vo_owners;\n"
                        "    VoWeakControl *weak = vo_weak_copy(((const %s *)source)->key);\n"
                        "    VoOwner owner;\n"
                        "    vo_track_weak(&owner, &weak);\n"
                        "    %s staged = {.key = weak};\n"
                        "    uint8_t added;\n"
                        "    VoEmbedStatus status = vo_set_add_weak(set, &staged.header, offsetof(%s, weak_entry), &weak, &added);\n"
                        "    vo_cleanup_to(scope);\n"
                        "    return status;\n}\n"
                        "static VoEmbedStatus vo_set_observe_%d(VoValueMap *set, VoObject *object) {\n"
                        "    VoOwner *scope = vo_owners;\n"
                        "    VoWeakControl *weak = vo_weak_from_owner(object);\n"
                        "    VoOwner owner;\n"
                        "    vo_track_weak(&owner, &weak);\n"
                        "    %s staged = {.key = weak};\n"
                        "    uint8_t added;\n"
                        "    VoEmbedStatus status = vo_set_add_weak(set, &staged.header, offsetof(%s, weak_entry), &weak, &added);\n"
                        "    vo_cleanup_to(scope);\n"
                        "    return status;\n}\n"
                        "static void vo_set_rehome_%d(VoValueMap *set, VoMapEntry *entry) {\n"
                        "    ((%s *)entry)->weak_entry->collection = set;\n}\n"
                        "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d,"
                        " offsetof(%s, key), vo_set_copy_%d, vo_set_rehome_%d, 1, vo_set_observe_%d};\n\n",
                entry, id, id, entry, id, entry, id, entry, entry, entry,
                id, entry, entry, id, entry, id, entry, id, id, id, entry, id, id, id);
        return;
    }
    const char *key = format("*(const %s *)key", c_type(type->key));
    fprintf(output, "typedef struct { VoMapEntry header; %s key; ", c_type(type->key));
    if (type->value != EMBEDDED && type->value != VOID)
        fprintf(output, "%s value; ", type->value == WEAK ? "VoWeakEntry *" : c_type(type->value));
    fprintf(output, "} %s;\n", entry);
    fprintf(output, "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                    "    return %s;\n}\n", id, map_hash_code(type->key, key, "seed"));
    Value left = unpack_storage((Value){format("((const %s *)entry)->key", entry), type->key}, NULL);
    Value right = unpack_storage((Value){key, type->key}, NULL);
    fprintf(output, "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                    "    return %s;\n}\n", id, value_equality(left, right));
    fprintf(output, "static void vo_map_drop_%d(VoMapEntry *entry) {\n", id);
    drop_storage(format("((%s *)entry)->key", entry), type->key);
    if (type->value == WEAK)
        fprintf(output, "    vo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
    drop_storage(format("((%s *)entry)->value", entry), type->value);
    fputs("}\n", output);
    if (type->value == VOID) {
        fprintf(output, "static VoEmbedStatus vo_set_copy_%d(VoValueMap *set, const VoMapEntry *source) {\n", id);
        if (managed_value(type->key))
            fputs("    VoOwner *scope = vo_owners;\n", output);
        const char *key_value = format("((const %s *)source)->key", entry);
        if (managed_struct(type->key)) {
            fprintf(output, "    %s staged = {0};\n"
                            "    if (!%s(&staged.key, &%s)) return VO_EMBED_NO_MEMORY;\n", entry,
                    struct_helper(type->key, "vo_struct_try_copy_"), key_value);
        } else {
            fprintf(output, "    %s staged = {.key = %s};\n", entry,
                    type->key == TEXT ? format("vo_string_copy(%s)", key_value) : key_value);
            if (type->key == NULL_TEXT)
                fprintf(output, "    staged.key.value = vo_string_copy((%s).value);\n", key_value);
        }
        track_storage("staged.key", type->key);
        fputs("    uint8_t added;\n"
              "    VoEmbedStatus status = vo_set_add(set, &staged.key, &staged.header, &added);\n", output);
        if (managed_value(type->key)) {
            fputs("    if (added) {\n", output);
            clear_moved_storage("staged.key", type->key);
            fputs("    }\n    vo_cleanup_to(scope);\n", output);
        }
        fputs("    return status;\n}\n", output);
    }
    fprintf(output, "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d",
            id, entry, id, id, id);
    if (type->value == VOID)
        fprintf(output, ", offsetof(%s, key), vo_set_copy_%d, NULL, 1", entry, id);
    fputs("};\n\n", output);
}

static void emit_static_declarations(void) {
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            const char *storage = static_field_storage_type(field);
            fprintf(output, "static %s %s;\n"
                            "static uint8_t %s;\n"
                            "static %s *%s(void);\n",
                    storage, static_field_symbol(field), static_field_state(field),
                    storage, static_field_getter(field));
            if (field->type == OBJECT || field->type == WEAK || managed_value(field->type))
                fprintf(output, "static VoOwner %s;\n", static_field_owner(field));
        }
    }
    fputc('\n', output);
}

static void emit_static_initializer(Binding *field) {
    const char *storage = static_field_symbol(field);
    const char *state = static_field_state(field);
    const char *owner = static_field_owner(field);
    fprintf(output, "static %s *%s(void) {\n"
                    "    if (%s == 2) return &%s;\n"
                    "    if (%s) {\n"
    "        if (%s == 1)\n"
    "            fputs(\"VO4 static property initialization cycle: %s.%s\\n\", stderr);\n"
    "        else\n"
    "            fputs(\"VO4 static property initialization previously failed: %s.%s\\n\", stderr);\n"
                    "        vo_cleanup_and_exit();\n"
                    "    }\n"
                    "    %s = 1;\n"
                    "    VoOwner *vo_static_boundary = vo_owners;\n"
                    "    VoExceptionFrame vo_static_exception;\n"
                    "    vo_exception_frame_push(&vo_static_exception, vo_static_boundary);\n"
                    "    if (setjmp(vo_static_exception.target) != 0) {\n"
                    "        %s = 3;\n"
                    "        vo_exception_frame_pop(&vo_static_exception);\n"
                    "        vo_exception_forward();\n"
                    "        abort();\n"
                    "    }\n",
            static_field_storage_type(field), static_field_getter(field),
            state, storage, state, state, field->declaring_class->name.text, field->name,
            field->declaring_class->name.text, field->name, state, state);

    if (field->type == OBJECT) {
        Expression *initial = field->initializer;
        if (field->list_type && initial->arguments)
            fail("this constructor expects no arguments");
        const char *object = format("vo_static_object_%u", (unsigned)++temporary_id);
        const char *constructor_scope = cleanup_mark();
        fprintf(output, "    VoOwner vo_static_staged_owner;\n");
        if (field->list_type < 0) {
            fprintf(output, "    VoValueMap *%s = vo_map_new_owner(&vo_static_staged_owner, &vo_map_type_%d);\n",
                    object, -field->list_type);
        } else if (field->list_type >= LIST_WEAK) {
            fprintf(output, "    VoEmbeddedList *%s = vo_list_new_stored(&vo_static_staged_owner, %s);\n",
                    object, list_storage_arguments(field->list_type));
        } else if (field->list_type) {
            fprintf(output, "    VoEmbeddedList *%s = vo_list_new_owner(&vo_static_staged_owner, &%s_type);\n",
                    object, c_symbol("vo_class_", field->class_type->name));
        } else {
            Class *actual = reference_class(initial->token, initial->list_type);
            fprintf(output, "    VoObject *%s = vo_new_owner(&vo_static_staged_owner, &%s_type);\n",
                    object, c_symbol("vo_class_", actual->name));
            emit_class_field_defaults(actual, format("((%s *)%s)",
                                     c_symbol("vo_class_", actual->name), object));
            if (actual->constructor) {
                const char *arguments = constructor_arguments(actual, 0, initial->arguments);
                call_constructor(actual, format("(%s *)%s", c_symbol("vo_class_", actual->name), object),
                                 arguments);
            } else if (initial->arguments) {
                fail("this constructor expects no arguments");
            }
        }
        fprintf(output, "    %s = %s;\n"
                        "    vo_disarm_owner(&vo_static_staged_owner);\n"
                        "    vo_track_static_owner(&%s, (VoObject *)%s);\n",
                storage, object, owner, object);
        cleanup_to(constructor_scope);
    } else {
        if (field->type == WEAK) {
            fprintf(output, "    vo_track_static_weak(&%s, &%s);\n", owner, storage);
        } else if (base_value_type(field->type) == TEXT) {
            fprintf(output, "    vo_track_static_text(&%s, &(%s));\n", owner,
                    text_slot(storage, field->type));
        } else if (managed_struct(field->type)) {
            fprintf(output, "    vo_track_static_value(&%s, &%s, %s, %s);\n", owner, storage,
                    struct_helper(field->type, "vo_struct_drop_"),
                    struct_weak_visitor(field->type));
        }

        if (field->initializer) {
            const char *boundary = cleanup_mark();
            if (field->type == WEAK) {
                const char *initial = acquire_weak(field->initializer, field->class_type,
                                                   field->list_type);
                fprintf(output, "    %s = %s;\n", storage, initial);
            } else {
                Value initial = expect(field->initializer, field->type);
                fprintf(output, "    %s = %s;\n", storage,
                        storage_code(initial, field->type, 1));
            }
            cleanup_to(boundary);
        } else if (value_default_code(field->type)) {
            fprintf(output, "    %s = %s;\n", storage, value_default_code(field->type));
        }
    }

    fprintf(output, "    %s = 2;\n"
                    "    vo_exception_frame_pop(&vo_static_exception);\n"
                    "    return &%s;\n"
                    "}\n\n",
            state, storage);
}

static int prepare_generic_interface_dispatches(void) {
    int added = 0;
    for (Function *root = functions; root; root = root->next) {
        if (!root->abstract_method || !root->generic_origin || !root->owner ||
            !root->owner->interface_type)
            continue;
        for (Class *class_type = classes; class_type; class_type = class_type->next) {
            if (class_type->interface_type || class_type->abstract_class ||
                !implements_interface(class_type, root->owner) ||
                interface_implementation(root, class_type))
                continue;
            Function *template = find_method(class_type, root->name.text);
            if (!template || !template->generic_template) {
                locate(root->name);
                fail("missing generic implementation of interface method '%s'", root->name.text);
            }
            Expression call = {0};
            call.token = root->name;
            Function *method = specialize_method_call(&call, template, root->generic_arguments);
            specialize_functions();
            validate_late_generic_structs();
            validate_specialization_types();
            validate_late_generic_classes();
            if (!same_function_signature(root, method)) {
                locate(root->name);
                fail("specialization of '%s' must match its interface signature", root->name.text);
            }
            InterfaceImplementation *entry = allocate(sizeof(*entry));
            *entry = (InterfaceImplementation){root, method, class_type, interface_implementations};
            interface_implementations = entry;
            added = 1;
        }
    }
    return added;
}

static void lower_program_functions(void) {
    StructType **next_struct = &struct_layouts;
    Class **next_class = &classes;
    Function **next_function = &functions;
    /* Inference can append declarations while lowering any function body. */
    for (;;) {
        if (!*next_struct && !*next_class && !*next_function) {
            if (!prepare_generic_interface_dispatches())
                break;
            continue;
        }
        if (*next_struct) {
            StructType *structure = *next_struct;
            if (structure->constructor) {
                locate(structure->constructor->name);
                lower_function(structure->constructor);
            }
            for (Function *method = structure->methods; method; method = method->next) {
                if (method->generic_template)
                    continue;
                locate(method->name);
                lower_function(method);
            }
            next_struct = &structure->layout_next;
            continue;
        }
        if (!*next_class) {
            Function *function = *next_function;
            locate(function->name);
            if (!function->external && !function->builtin_file && !function->builtin_console && !function->builtin_process &&
                !function->abstract_method)
                lower_function(function);
            next_function = &function->next;
            continue;
        }
        Class *class_type = *next_class;
        current_class = class_type;
        current_struct = NULL;
        current_function = NULL;
        reset_bindings();
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            locate(field->class_name.text ? field->class_name : class_type->name);
            emit_static_initializer(field);
        }
        if (class_type->constructor) {
            locate(class_type->constructor->name);
            lower_function(class_type->constructor);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            locate(method->name);
            lower_function(method);
        }
        next_class = &class_type->next;
    }
    current_class = NULL;
    current_struct = NULL;
    current_function = NULL;
}

void emit_program(FILE *destination, FILE *external_declarations, FILE *external_symbols) {
    /* Lowering can discover closure classes, callback adapters, and generic
       specializations; all are needed by the declaration section. */
    FILE *bodies;
    long body_size = 0;
    temporary_id = 0;
    callable_wrappers = NULL;
    interface_implementations = NULL;
    interface_casts = NULL;
    bodies = open_function_output();
    output = bodies;
    lower_program_functions();
    for (Function *function = functions; function; function = function->next) {
        if (function->external && !external_declarations) {
            locate(function->name);
            fail("external functions are not available until C header and library validation is implemented");
        }
        if (function->external) {
            output = external_declarations;
            fputs("extern ", output);
            signature(function);
            fputs(";\n", output);
            fprintf(external_symbols, "%s %u %d\n", function->name.text,
                    parameter_count(function), function->external_called);
        }
    }
    if (external_declarations && (fflush(external_declarations) || ferror(external_declarations) ||
                                  fflush(external_symbols) || ferror(external_symbols)))
        fail("could not write external declarations");
    output = bodies;
    body_size = ftell(bodies);
    if (body_size < 0 || fflush(bodies) || ferror(bodies))
        fail("could not write temporary C output");
    output = destination;
    fputs(vo4_object_runtime, output);
    fputs(vo4_string_runtime, output);
    fputs(vo4_numeric_parse_runtime, output);
    for (size_t i = 0; i < sizeof vo4_unicode_case_data / sizeof vo4_unicode_case_data[0]; ++i)
        fputs(vo4_unicode_case_data[i], output);
    fputs(vo4_unicode_case_runtime, output);
    for (StructType *structure = struct_layouts; structure; structure = structure->layout_next)
        if (structure->enum_type)
            emit_enum_type(structure);
    for (Type type = NULL_INTEGER; type <= NULL_TEXT; type++) {
        Type base = base_value_type(type);
        const char *base_c = c_type(base);
        const char *nullable_c = c_type(type);
        fprintf(output, "typedef struct { uint8_t present; %s value; } %s;\n",
                base_c, nullable_c);
    }
    fputc('\n', output);
    fputs(vo4_embedded_runtime, output);
    fputs(vo4_runtime, output);
    for (Function *function = functions; function; function = function->next)
        if (function->builtin_file) {
            fputs(vo4_file_runtime, output);
            break;
        }
    for (Function *function = functions; function; function = function->next)
        if (function->builtin_console) {
            fputs(vo4_console_runtime, output);
            break;
        }
    for (Function *function = functions; function; function = function->next)
        if (function->builtin_process) {
            fputs(vo4_process_runtime, output);
            fputs(vo4_process_stream_runtime, output);
            break;
        }
    if (map_types)
        fputs(vo4_map_runtime, output);
    for (StructType *structure = struct_layouts; structure; structure = structure->layout_next) {
        emit_struct(structure);
        if (structure->exception_type)
            emit_exception_type(structure);
    }
    for (MapType *type = map_types; type; type = type->next)
        emit_map_type(type);
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        if (class_type->interface_type)
            continue;
        const char *name = c_symbol("vo_class_", class_type->name);
        const char *release = "NULL";
        const char *base = class_type->base ? c_symbol("vo_class_", class_type->base->name) : NULL;
        fprintf(output, "typedef struct %s {\n", name);
        if (base)
            fprintf(output, "    %s base;\n", base);
        else
            fputs("    VoObject header;\n", output);
        for (Binding *field = class_type->fields; field; field = field->next) {
            fprintf(output, "    %s %s;\n", c_type(field->type), c_name("vo_field_", field->name));
            if (field->callable_signature)
                fprintf(output, "    %s %s;\n",
                        c_type(field->callable_signature->type),
                        c_name("vo_callback_", field->name));
        }
        fprintf(output, "} %s;\n", name);
        for (Binding *field = class_type->fields; field; field = field->next) {
            if (field->type != WEAK && !managed_value(field->type) &&
                !field->callable_signature)
                continue;
            if (equal(release, "NULL")) {
                release = c_symbol("vo_release_fields_", class_type->name);
                fprintf(output, "static void %s(VoObject *header) {\n    %s *object = (%s *)header;\n",
                        release, name, name);
            }
            const char *slot = format("object->%s", c_name("vo_field_", field->name));
            if (field->type == WEAK)
                fprintf(output, "    vo_weak_release(%s);\n", slot);
            else if (field->callable_signature)
                drop_storage(format("object->%s", c_name("vo_callback_", field->name)),
                             field->callable_signature->type);
            else
                drop_storage(slot, field->type);
        }
        if (!equal(release, "NULL"))
            fputs("}\n", output);
        const char *visit = "NULL";
        for (Binding *field = class_type->fields; field; field = field->next)
            if (field->type == WEAK || field->callable_signature ||
                !equal(struct_weak_visitor(field->type), "NULL")) {
                visit = c_symbol("vo_visit_weak_refs_", class_type->name);
                fprintf(output, "#ifdef VO4_RUNTIME_VALIDATE\n"
                                "static void %s(VoObject *header, VoWeakReferenceVisitor visit) {\n"
                                "    %s *object = (%s *)header;\n",
                        visit, name, name);
                for (Binding *weak_field = class_type->fields; weak_field; weak_field = weak_field->next) {
                    if (weak_field->type == WEAK)
                        fprintf(output, "    visit(object->%s);\n",
                                c_name("vo_field_", weak_field->name));
                    else if (weak_field->callable_signature)
                        fprintf(output, "    visit(object->%s.target);\n",
                                c_name("vo_callback_", weak_field->name));
                    else if (!equal(struct_weak_visitor(weak_field->type), "NULL"))
                        fprintf(output, "    %s(&object->%s, visit);\n",
                                struct_weak_visitor(weak_field->type),
                                c_name("vo_field_", weak_field->name));
                }
                fputs("}\n#endif\n", output);
                break;
            }
        fputs("#ifdef VO4_RUNTIME_VALIDATE\n", output);
        fprintf(output, "static const VoTypeInfo %s_type = {sizeof(%s), %s, %s, %s};\n",
                name, name, release, base ? format("&%s_type", base) : "NULL", visit);
        fputs("#else\n", output);
        fprintf(output, "static const VoTypeInfo %s_type = {sizeof(%s), %s, %s};\n"
                        "#endif\n\n",
                name, name, release, base ? format("&%s_type", base) : "NULL");
    }
    /* Lowering can discover more implementing specializations after a cast. */
    for (InterfaceCast *entry = interface_casts; entry; entry = entry->next) {
        Class *interface_type = entry->type;
        fprintf(output, "static int %s(VoObject *object) {\n",
                c_symbol("vo_cast_interface_", interface_type->name));
        for (Class *class_type = classes; class_type; class_type = class_type->next)
            if (!class_type->interface_type && implements_interface(class_type, interface_type))
                fprintf(output, "    if (object->type == &%s_type) return 1;\n",
                        c_symbol("vo_class_", class_type->name));
        fputs("    return 0;\n}\n", output);
    }
    emit_static_declarations();
    for (Function *function = functions; function; function = function->next) {
        if (function->builtin_file || function->builtin_console || function->builtin_process || function->abstract_method)
            continue;
        signature(function);
        fputs(";\n", output);
    }
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (structure->constructor) {
            signature(structure->constructor);
            fputs(";\n", output);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            if (method->generic_template)
                continue;
            signature(method);
            fputs(";\n", output);
        }
    }
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        if (class_type->constructor) {
            signature(class_type->constructor);
            fputs(";\n", output);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            signature(method);
            fputs(";\n", output);
        }
    }
    emit_callable_wrappers();
    fputc('\n', output);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        for (Function *method = class_type->methods; method; method = method->next)
            if (method->virtual_root == method && !method->generic_template)
                emit_virtual_dispatch(method);
    for (Function *function = functions; function; function = function->next)
        if (function->abstract_method && function->generic_origin && function->owner &&
            function->owner->interface_type)
            emit_virtual_dispatch(function);
    if (fseek(bodies, 0, SEEK_SET))
        fail("could not read temporary C output");
    char buffer[8192];
    while (body_size) {
        size_t size = body_size > (long)sizeof(buffer) ? sizeof(buffer) : (size_t)body_size;
        if (fread(buffer, 1, size, bodies) != size || fwrite(buffer, 1, size, output) != size)
            fail("could not copy generated C function bodies");
        body_size -= (long)size;
    }

    if (fflush(output) || ferror(output))
        fail("could not write generated C");
}
