#include "parser_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static void parse_native_take_literal(Parser *p, Binding *parameter) {
    char *end;
    require(p, "(");
    int negative = take(p, "-");
    if (p->token.kind != NUMBER || strpbrk(p->token.text, ".eExX"))
        fail("native transfer predicate requires an integer literal");
    errno = 0;
    unsigned long long magnitude = strtoull(p->token.text, &end, 10);
    if (errno == ERANGE || *end || magnitude > UINT64_MAX ||
        (negative && magnitude > (uint64_t)INT64_MAX + 1))
        fail("native transfer predicate literal is out of range");
    parameter->native_take_magnitude = (uint64_t)magnitude;
    parameter->native_take_negative = negative && magnitude != 0;
    advance(p);
    require(p, ")");
}

static int parse_native_owned_out_predicate(Parser *p, Binding *parameter, int is_const) {
    static const struct {
        const char *name;
        int policy;
    } predicates[] = {
        {"c_owned_out_if_true", 1}, {"c_owned_out_if_false", 2},
        {"c_owned_out_if_null", 4}, {"c_owned_out_if_nonnull", 5},
        {"c_owned_out_if_zero", 6}, {"c_owned_out_if_nonzero", 7},
        {"c_owned_out_if_eq", 8}, {"c_owned_out_if_ne", 9}
    };
    for (size_t i = 0; i < sizeof(predicates) / sizeof(predicates[0]); ++i) {
        if (!take(p, predicates[i].name))
            continue;
        parameter->native_owned_out = 1;
        parameter->native_owned_out_conditional = 1;
        parameter->native_owned_out_policy = predicates[i].policy;
        parameter->native_pointer = 2;
        parameter->native_erased_pointer = is_const ? 2 : 1;
        if (parameter->native_owned_out_policy == 8 ||
            parameter->native_owned_out_policy == 9)
            parse_native_take_literal(p, parameter);
        return 1;
    }
    return 0;
}

int parser_portable_c_name(const char *name) {
    static const char *keywords[] = {
        "auto", "break", "case", "char", "const", "continue", "default", "do", "double",
        "else", "enum", "extern", "float", "for", "goto", "if", "inline", "int", "long",
        "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct",
        "switch", "typedef", "union", "unsigned", "void", "volatile", "while",
        "_Bool", "_Complex", "_Imaginary"
    };
    for (const unsigned char *c = (const unsigned char *)name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || *c == '_'))
            return 0;
    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++)
        if (equal(name, keywords[i]))
            return 0;
    return 1;
}

static Type native_struct_integer_alias(Parser *p) {
    static const struct {
        const char *name;
        Type type;
    } aliases[] = {
        {"c_char", C_CHAR}, {"c_signed_char", C_SIGNED_CHAR},
        {"c_unsigned_char", C_UNSIGNED_CHAR}, {"c_short", C_SHORT},
        {"c_unsigned_short", C_UNSIGNED_SHORT}, {"c_int", C_INT},
        {"c_unsigned_int", C_UNSIGNED_INT}, {"c_long", C_LONG},
        {"c_unsigned_long", C_UNSIGNED_LONG}, {"c_long_long", C_LONG_LONG},
        {"c_unsigned_long_long", C_UNSIGNED_LONG_LONG}, {"c_size_t", C_SIZE_T},
        {"c_ptrdiff_t", C_PTRDIFF_T}, {"c_intptr_t", C_INTPTR_T},
        {"c_uintptr_t", C_UINTPTR_T}, {"c_intmax_t", C_INTMAX_T},
        {"c_uintmax_t", C_UINTMAX_T}
    };
    for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i)
        if (take(p, aliases[i].name))
            return aliases[i].type;
    return INVALID;
}

/* The only multi-token spelling allowed here is a named C struct tag.
   Do not unescape or interpolate C source from a binding. */
static const char *native_alias(Parser *p, int record) {
    if (!take(p, "as")) return NULL;
    if (p->token.kind != STRING)
        fail("C alias requires a quoted C identifier");
    size_t length = strlen(p->token.text);
    char *name = allocate(length - 1);
    memcpy(name, p->token.text + 1, length - 2);
    name[length - 2] = 0;
    const char *id = record && !strncmp(name, "struct ", 7) ? name + 7 : name;
    if (!*id || (*id >= '0' && *id <= '9') || !parser_portable_c_name(id))
        fail("C alias must be a portable C identifier%s", record ? " or a named struct tag" : "");
    advance(p);
    return name;
}

void parser_native_struct(Parser *p) {
    require(p, "\"C\"");
    require(p, "struct");
    Token name = parser_symbol(p);
    const char *alias = native_alias(p, 1);
    if (!alias && !parser_portable_c_name(name.text))
        fail("C struct tag must be a portable C identifier");
    StructType *structure = intern_struct(name);
    if (structure->defined)
        fail("duplicate struct '%s'", name.text);
    structure->name = name;
    structure->defined = 1;
    structure->native_struct = 1;
    structure->native_alias = alias;
    if (take(p, ";")) {
        structure->native_opaque = 1;
        return;
    }
    require(p, "{");
    Binding **tail = &structure->fields;
    while (!take(p, "}")) {
        Binding *field = allocate(sizeof(*field));
        Type native_type = native_struct_integer_alias(p);
        if (native_type != INVALID) {
            field->native_field_type = native_type;
            field->type = native_unsigned_integer_type(native_type) ? TYPE_UINT64 : INTEGER;
        } else if (take(p, "cstring")) {
            /* Unlike a cstring parameter, a field is a borrowed pointer value. */
            field->native_field_type = CSTRING;
            field->type = NATIVE_CONST_PTR;
        } else {
            Type type = type_of(p->token.text);
            StructType *nested = p->token.kind == NAME ? find_struct(p->token) : NULL;
            if (nested) {
                if (nested->native_opaque)
                    fail("opaque C struct '%s' cannot be stored in a field", nested->name.text);
                if (!nested->defined || !nested->native_struct)
                    fail("nested C struct fields require an already-defined C struct type");
                field->type = field->native_field_type = nested->type;
                advance(p);
            } else if (is_integer_type(type) || type == CHAR4 || type == BOOL ||
                       type == FLOAT || type == FLOAT32 || is_native_pointer(type)) {
                field->type = field->native_field_type = type;
                advance(p);
            } else {
                fail("C struct fields must be a supported scalar, pointer, or already-defined native C struct type");
            }
        }
        if (equal(p->token.text, "?"))
            fail("C struct fields cannot be nullable");
        if (take(p, "[")) {
            if (field->native_field_type != C_INT && field->native_field_type != TYPE_UINT8)
                fail("C struct array fields require uint8 or c_int elements");
            size_t width = field->native_field_type == C_INT ? sizeof(int) : sizeof(uint8_t);
            unsigned long long count = 1;
            if (p->token.kind == NAME) {
                field->final_bound = allocate(sizeof(Token));
                *field->final_bound = parser_named_type(p);
            } else {
                char *end = NULL;
                errno = 0;
                count = p->token.kind == NUMBER ? strtoull(p->token.text, &end, 10) : 0;
                if (!count || errno == ERANGE || *end || count > PTRDIFF_MAX / width)
                    fail("C struct array bound requires a positive representable integer literal");
                advance(p);
            }
            require(p, "]");
            if (equal(p->token.text, "["))
                fail("multidimensional C struct arrays require a checked native adapter");
            field->native_field_count = (size_t)count;
            structure->native_array_fields = 1;
        }
        field->name = parser_binding_name(p, field, 1);
        if (equal(p->token.text, "["))
            fail("C struct array fields require a checked native adapter");
        require(p, "as");
        if (p->token.kind != STRING)
            fail("C struct field mapping requires a quoted C identifier");
        size_t length = strlen(p->token.text);
        char *native = allocate(length - 1);
        memcpy(native, p->token.text + 1, length - 2);
        native[length - 2] = 0;
        if (!((*native >= 'a' && *native <= 'z') || (*native >= 'A' && *native <= 'Z') ||
              *native == '_') || !parser_portable_c_name(native))
            fail("C struct field mapping must be a portable C identifier");
        field->native_field_name = native;
        advance(p);
        require(p, ";");
        for (Binding *previous = structure->fields; previous; previous = previous->next)
            if (equal(previous->name, field->name) ||
                equal(previous->native_field_name, field->native_field_name))
                fail("duplicate C struct field");
        *tail = field;
        tail = &field->next;
    }
    if (!structure->fields)
        fail("C struct must have at least one field");
}

static Type reply_scalar(Parser *p) {
    Type type = type_of(p->token.text);
    if (!is_primitive_scalar(type))
        syntax_error(p->token, "c_reply requires fixed-width integer, bool, float32, float64 or char4 types");
    advance(p);
    if (equal(p->token.text, "?"))
        syntax_error(p->token, "c_reply types cannot be nullable");
    return type;
}

/* Keep weak and copy contextual. A native record named weak can still
   appear before an ordinary v_ parameter, or alone in a reply slot. */
static int reply_modifier(Parser *p, const char *word, int provider) {
    if (!equal(p->token.text, word)) return 0;
    Parser probe = *p;
    advance(&probe);
    if (probe.token.kind != NAME) return 0;
    if (provider) {
        Parser after = probe;
        advance(&after);
        if (after.token.kind != NAME && !equal(after.token.text, ".") && !equal(after.token.text, "<")) return 0;
    }
    *p = probe;
    return 1;
}

static Binding *reply_slot(Parser *p, int output) {
    Binding *slot = allocate(sizeof(*slot));
    slot->declaration = p->token;
    if (!output && reply_modifier(p, "borrow", 0)) {
        require(p, "bytes");
        slot->type = OBJECT;
        slot->runtime_type = RT_NATIVE_VIEW;
    } else if (reply_modifier(p, "copy", 0)) {
        if (take(p, "string")) slot->type = TEXT;
        else {
            if (!parser_starts_collection(p))
                fail("c_reply copy requires string or a collection");
            slot->type = WEAK;
            slot->class_name = parser_object_type(p, &slot->list_type, &slot->runtime_type);
            /* Eligibility is checked after all record declarations resolve. */
        }
    } else if (!output && reply_modifier(p, "weak", 0)) {
        slot->type = WEAK;
        slot->class_name = parser_named_type(p);
    } else if (p->token.kind == NAME && !type_of(p->token.text)) {
        Token name = parser_named_type(p);
        slot->type = intern_struct(name)->type;
    } else {
        slot->type = reply_scalar(p);
    }
    if (equal(p->token.text, "?")) syntax_error(p->token, "c_reply types cannot be nullable");
    return slot;
}

static unsigned reply_limit(Parser *p, unsigned maximum) {
    char *end;
    errno = 0;
    unsigned long long n = p->token.kind == NUMBER ? strtoull(p->token.text, &end, 10) : 0;
    if (!n || errno == ERANGE || *end || n > maximum)
        syntax_error(p->token, "c_reply limit must be a positive integer at most %u", maximum);
    advance(p);
    return (unsigned)n;
}

/* Keep c_reply contextual so an existing C record with this name still works. */
static int parse_reply_parameter(Parser *p, Binding *parameter) {
    SourceRange start = p->token.range;
    if (take(p, "c_reply_int64")) {
        parameter->reply_input = parameter->reply_output = INTEGER;
    } else {
        if (!equal(p->token.text, "c_reply")) return 0;
        Parser probe = *p;
        advance(&probe);
        if (!take(&probe, "<")) return 0;
        *p = probe;
        if (take(p, "(")) {
            Binding **tail = &parameter->reply_inputs;
            unsigned count = 0;
            do {
                if (++count > 30 || equal(p->token.text, ")"))
                    syntax_error(p->token, "c_reply requires one to 30 positional inputs within 32 C parameters");
                *tail = reply_slot(p, 0);
                tail = &(*tail)->next;
            } while (take(p, ","));
            require(p, ")");
            require(p, ",");
            parameter->reply_result = reply_slot(p, 1);
            parameter->reply_output = parameter->reply_result->type;
        } else {
            parameter->reply_input = reply_scalar(p);
            require(p, ",");
            parameter->reply_output = reply_scalar(p);
        }
        require(p, ">");
        if (parameter->reply_inputs && take(p, "limits")) {
            require(p, "(");
            parameter->reply_bytes = reply_limit(p, 16777216);
            require(p, ",");
            parameter->reply_entries = reply_limit(p, 65536);
            require(p, ")");
        }
    }
    parameter->reply_span = allocate(sizeof(*parameter->reply_span));
    *parameter->reply_span = consumed(p, start);
    parameter->type = C_REPLY;
    return 1;
}

static Type parse_external_type(Parser *p, int result) {
    if (!result && take(p, "c_callback_int64"))
        return C_CALLBACK_INT64;
    if (!result && take(p, "c_callback_done"))
        return C_CALLBACK_DONE;
    if (take(p, "c_int"))
        return C_INT;
    if (take(p, "c_size_t"))
        return C_SIZE_T;
    if (take(p, "c_long"))
        return C_LONG;
    if (take(p, "c_unsigned_long"))
        return C_UNSIGNED_LONG;
    if (take(p, "c_ptrdiff_t"))
        return C_PTRDIFF_T;
    if (take(p, "c_intptr_t"))
        return C_INTPTR_T;
    if (take(p, "c_uintptr_t"))
        return C_UINTPTR_T;
    if (take(p, "c_char"))
        return C_CHAR;
    if (take(p, "c_signed_char"))
        return C_SIGNED_CHAR;
    if (take(p, "c_unsigned_char"))
        return C_UNSIGNED_CHAR;
    if (take(p, "c_short"))
        return C_SHORT;
    if (take(p, "c_unsigned_short"))
        return C_UNSIGNED_SHORT;
    if (take(p, "c_unsigned_int"))
        return C_UNSIGNED_INT;
    if (take(p, "c_long_long"))
        return C_LONG_LONG;
    if (take(p, "c_unsigned_long_long"))
        return C_UNSIGNED_LONG_LONG;
    if (take(p, "c_intmax_t"))
        return C_INTMAX_T;
    if (take(p, "c_uintmax_t"))
        return C_UINTMAX_T;
    if (!result && take(p, "const")) {
        require(p, "nativebuffer");
        return NATIVE_CONST_BUFFER_ARG;
    }
    if (equal(p->token.text, "cstring")) {
        advance(p);
        return CSTRING;
    }
    if (!result && equal(p->token.text, "nativebuffer")) {
        advance(p);
        return NATIVE_BUFFER_ARG;
    }
    if (!result && take(p, "nativeresource"))
        return NATIVE_RESOURCE_ARG;
    Type type = type_of(p->token.text);
    if (!type && p->token.kind == NAME) {
        Token name = parser_named_type(p);
        Type named = intern_struct(name)->type;
        if (equal(p->token.text, "?"))
            fail("external C struct types cannot be nullable");
        return named;
    }
    if (!is_integer_type(type) && type != CHAR4 && type != BOOL && type != FLOAT && type != FLOAT32 && !is_native_pointer(type) &&
        !(result && type == VOID))
        fail("external %s type must be %s", result ? "result" : "parameter",
             result ? "a fixed-width integer, char4, bool, float32, float64, NativePtr, NativeConstPtr, C integer alias, cstring, or void" :
                      "a fixed-width integer, char4, bool, float32, float64, NativePtr, NativeConstPtr, C integer alias, cstring, nativebuffer, const nativebuffer, or nativeresource");
    advance(p);
    if (type == CHAR4 && equal(p->token.text, "?"))
        fail("external char4 types cannot be nullable");
    return type;
}

Function *parser_external(Parser *p) {
    Function *function = allocate(sizeof(*function));
    function->external = 1;
    require(p, "\"C\"");
    function->atomic_safe = take(p, "atomic_safe");
    /* A c_borrow result is copied immediately and never freed.  A c_owned
       result instead transfers a nullable pointer to a NativeResource. */
    if (take(p, "const")) {
        if (take(p, "c_owned"))
            function->external_owned_result = 2;
        else if (take(p, "c_ptr"))
            function->external_erased_result = 2;
        else {
            require(p, "c_borrow");
            function->external_borrowed_result = 2;
        }
    } else if (take(p, "c_owned")) {
        function->external_owned_result = 1;
    } else if (take(p, "c_borrow")) {
        function->external_borrowed_result = 1;
    } else if (take(p, "c_ptr")) {
        function->external_erased_result = 1;
    }
    if (function->external_borrowed_result || function->external_owned_result || function->external_erased_result) {
        Type type = type_of(p->token.text);
        Type alias = native_struct_integer_alias(p);
        if (alias != INVALID)
            function->external_result = alias;
        else if (is_integer_type(type) || type == FLOAT || type == FLOAT32 ||
                 type == CHAR4 || type == BOOL) {
            function->external_result = type;
            advance(p);
        } else if (!type && p->token.kind == NAME) {
            Token name = parser_named_type(p);
            StructType *structure = intern_struct(name);
            if ((function->external_owned_result || function->external_erased_result) &&
                (!structure->defined || !structure->native_struct))
                fail("owned C struct pointer result requires an already-defined C struct type");
            function->external_result = intern_struct(name)->type;
        } else
            fail("C pointer result requires a supported scalar or C struct type");
        if (equal(p->token.text, "?"))
            fail("borrowed C result type cannot be marked nullable");
    } else if (take(p, "c_out")) {
        require(p, "string");
        function->external_result = TEXT;
    } else
        function->external_result = parse_external_type(p, 1);
    function->type = function->external_result == CSTRING ? NATIVE_CONST_PTR :
                     function->external_result == C_INT || function->external_result == C_CHAR ||
                     function->external_result == C_SIGNED_CHAR || function->external_result == C_SHORT ||
                     function->external_result == C_LONG_LONG || function->external_result == C_LONG ||
                     function->external_result == C_PTRDIFF_T || function->external_result == C_INTPTR_T ? INTEGER :
                     function->external_result == C_SIZE_T || function->external_result == C_UNSIGNED_LONG ||
                     function->external_result == C_UINTPTR_T || function->external_result == C_UNSIGNED_CHAR ||
                     function->external_result == C_UNSIGNED_SHORT || function->external_result == C_UNSIGNED_INT ||
                     function->external_result == C_UNSIGNED_LONG_LONG ||
                     function->external_result == C_UINTMAX_T ? TYPE_UINT64 :
                     function->external_result == C_INTMAX_T ? INTEGER : function->external_result;
    if (function->external_borrowed_result)
        function->type = nullable_type(function->type);
    if (function->external_owned_result)
        function->type = function->external_owned_result == 2 ? NATIVE_CONST_PTR : NATIVE_PTR;
    if (function->external_erased_result)
        function->type = function->external_erased_result == 2 ? NATIVE_CONST_PTR : NATIVE_PTR;
    function->name = parser_symbol(p);
    Binding **parameter = &function->parameters;
    require(p, "(");
    if (!take(p, ")")) {
        for (;;) {
            *parameter = allocate(sizeof(**parameter));
            if (take(p, "c_release_if_nonzero")) {
                (*parameter)->native_release_nonzero = 1;
                if (take(p, "c_in"))
                    (*parameter)->native_pointer = 1;
                else if (take(p, "c_inout"))
                    (*parameter)->native_pointer = 2;
            } else if (!strncmp(p->token.text, "c_release_", 10))
                fail("unsupported native release policy '%s'; only c_release_if_nonzero is implemented", p->token.text);
            if (take(p, "c_take_if_true")) {
                (*parameter)->native_take_policy = 1;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_if_false")) {
                (*parameter)->native_take_policy = 2;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_always")) {
                (*parameter)->native_take_policy = 3;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_if_null")) {
                (*parameter)->native_take_policy = 4;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_if_nonnull")) {
                (*parameter)->native_take_policy = 5;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_if_zero")) {
                (*parameter)->native_take_policy = 6;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_if_nonzero")) {
                (*parameter)->native_take_policy = 7;
                (*parameter)->native_pointer = 2;
            } else if (take(p, "c_take_if_eq")) {
                (*parameter)->native_take_policy = 8;
                (*parameter)->native_pointer = 2;
                parse_native_take_literal(p, *parameter);
            } else if (take(p, "c_take_if_ne")) {
                (*parameter)->native_take_policy = 9;
                (*parameter)->native_pointer = 2;
                parse_native_take_literal(p, *parameter);
            } else if (parse_native_owned_out_predicate(p, *parameter, 0)) {
                /* The predicate is evaluated against the raw C result. */
            } else if (take(p, "c_owned_out")) {
                (*parameter)->native_owned_out = 1;
                (*parameter)->native_pointer = 2;
                (*parameter)->native_erased_pointer = 1;
            } else if (take(p, "c_in"))
                (*parameter)->native_pointer = 1;
            else if (take(p, "c_inout"))
                (*parameter)->native_pointer = 2;
            else if (take(p, "c_ptr"))
                (*parameter)->native_erased_pointer = 1;
            else if (equal(p->token.text, "const")) {
                advance(p);
                if (take(p, "c_take_if_true")) {
                    (*parameter)->native_take_policy = 1;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_if_false")) {
                    (*parameter)->native_take_policy = 2;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_always")) {
                    (*parameter)->native_take_policy = 3;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_if_null")) {
                    (*parameter)->native_take_policy = 4;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_if_nonnull")) {
                    (*parameter)->native_take_policy = 5;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_if_zero")) {
                    (*parameter)->native_take_policy = 6;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_if_nonzero")) {
                    (*parameter)->native_take_policy = 7;
                    (*parameter)->native_pointer = 1;
                } else if (take(p, "c_take_if_eq")) {
                    (*parameter)->native_take_policy = 8;
                    (*parameter)->native_pointer = 1;
                    parse_native_take_literal(p, *parameter);
                } else if (take(p, "c_take_if_ne")) {
                    (*parameter)->native_take_policy = 9;
                    (*parameter)->native_pointer = 1;
                    parse_native_take_literal(p, *parameter);
                } else if (parse_native_owned_out_predicate(p, *parameter, 1)) {
                    /* The predicate is evaluated against the raw C result. */
                } else if (take(p, "c_owned_out")) {
                    (*parameter)->native_owned_out = 1;
                    (*parameter)->native_pointer = 2;
                    (*parameter)->native_erased_pointer = 2;
                } else if (take(p, "c_ptr"))
                    (*parameter)->native_erased_pointer = 2;
                else {
                    require(p, "nativebuffer");
                    (*parameter)->type = NATIVE_CONST_BUFFER_ARG;
                }
            }
            /* c_in/c_inout qualifies the pointer slot; the optional const
               before c_ptr independently qualifies its pointee. */
            if ((*parameter)->native_pointer && !(*parameter)->native_owned_out &&
                !(*parameter)->native_take_policy) {
                if (take(p, "const")) {
                    require(p, "c_ptr");
                    (*parameter)->native_erased_pointer = 2;
                } else if (take(p, "c_ptr"))
                    (*parameter)->native_erased_pointer = 1;
            }
            if ((*parameter)->native_pointer == 1 && !(*parameter)->native_erased_pointer &&
                !(*parameter)->native_take_policy && !(*parameter)->native_release_nonzero &&
                (equal(p->token.text, "cstring") || equal(p->token.text, "string"))) {
                int terminated = equal(p->token.text, "cstring");
                advance(p);
                if (!terminated && !equal(p->token.text, "[")) {
                    (*parameter)->native_pointer = 0;
                    (*parameter)->type = TEXT;
                } else {
                    require(p, "[");
                    require(p, "]");
                    int depth = 1;
                    while (take(p, "[")) {
                        if (terminated)
                            fail("c_in cstring[] requires a flat list; use string[][] for nested views");
                        if (++depth > 257)
                            fail("native string array exceeds 256 nested collection edges");
                        require(p, "]");
                    }
                    (*parameter)->native_pointer = 0;
                    (*parameter)->type = CSTRING;
                    (*parameter)->native_string_depth = terminated ? -1 : depth;
                    (*parameter)->native_nullable = take(p, "?");
                }
            } else if ((*parameter)->native_pointer || (*parameter)->native_erased_pointer) {
                Type type = type_of(p->token.text);
                Type alias = native_struct_integer_alias(p);
                if (alias != INVALID) {
                    (*parameter)->type = alias;
                } else if (is_integer_type(type) || type == FLOAT || type == FLOAT32 || type == CHAR4 || type == BOOL) {
                    (*parameter)->type = type;
                    advance(p);
                } else if (type) {
                    fail("C pointer parameter requires a C struct or supported scalar type");
                } else {
                    Token name = parser_named_type(p);
                    (*parameter)->type = intern_struct(name)->type;
                }
                if ((*parameter)->native_erased_pointer && !(*parameter)->native_pointer &&
                    (equal(p->token.text, "?") || equal(p->token.text, "[")))
                    fail("c_ptr pointee cannot be nullable or an array");
                if ((*parameter)->native_take_policy &&
                    (equal(p->token.text, "?") || equal(p->token.text, "[")))
                    fail("native transfer pointee cannot be nullable or an array");
                if (take(p, "?")) {
                    if ((*parameter)->native_owned_out)
                        fail("owned output slot cannot be nullable");
                    (*parameter)->native_nullable = 1;
                }
                if ((*parameter)->native_erased_pointer && (*parameter)->native_pointer &&
                    equal(p->token.text, "["))
                    fail("pointer-to-pointer argument cannot be an array");
                if (take(p, "[")) {
                    StructType *pointee = struct_for_type((*parameter)->type);
                    if (pointee && pointee->native_opaque)
                        fail("opaque C struct '%s' cannot be an array element", pointee->name.text);
                    if ((*parameter)->native_nullable)
                        fail("C array pointer parameter cannot be nullable");
                    Type array = native_array_kind((*parameter)->type, (*parameter)->native_pointer == 1);
                    if (!array) {
                        StructType *structure = struct_for_type((*parameter)->type);
                        if (!structure || !structure->defined || !structure->native_struct)
                            fail("C array parameter requires a supported scalar or already-defined C struct type");
                        (*parameter)->native_struct_array = 1;
                    }
                    require(p, "]");
                    if (array) {
                        (*parameter)->type = array;
                        (*parameter)->native_pointer = 0;
                    }
                    (*parameter)->native_nullable = take(p, "?");
                }
            } else if (!(*parameter)->type && reply_modifier(p, "weak", 1)) {
                (*parameter)->type = WEAK;
                if (parser_starts_collection(p)) {
                    (*parameter)->class_name = parser_object_type(p, &(*parameter)->list_type,
                                                                   &(*parameter)->runtime_type);
                    if ((*parameter)->list_type != LIST_EMBED && (*parameter)->list_type != LIST_WEAK)
                        fail("c_reply ID source requires a weak or embedded class list");
                } else (*parameter)->class_name = parser_named_type(p);
            } else if ((*parameter)->type != NATIVE_CONST_BUFFER_ARG && !parse_reply_parameter(p, *parameter)) {
                (*parameter)->type = parse_external_type(p, 0);
            }
            (*parameter)->name = parser_binding_name(p, *parameter, (*parameter)->type != WEAK);
            if ((*parameter)->type == WEAK && !parser_has_prefix((*parameter)->name, 'w'))
                fail("c_reply weak parameter requires a w_ name");
            parameter = &(*parameter)->next;
            if (take(p, ")"))
                break;
            require(p, ",");
            if (take(p, ")"))
                break;
        }
    }
    function->native_alias = native_alias(p, 0);
    if (!function->native_alias && !parser_portable_c_name(function->name.text)) {
        locate(function->name);
        fail("external function name '%s' must be a portable C identifier", function->name.text);
    }
    require(p, ";");
    return function;
}
