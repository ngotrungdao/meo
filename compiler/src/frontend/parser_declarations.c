#include "parser_internal.h"
#include "compiler.h"

void parser_function_parameters(Parser *p, Function *function) {
    Binding **parameter = &function->parameters;
    require(p, "(");
    if (!take(p, ")")) {
        int named = 0;
        for (;;) {
            if (!named && take(p, "{")) {
                named = 1;
                if (equal(p->token.text, "}"))
                    fail("named parameter group must contain a parameter");
            }
            if (named)
                take(p, "required");
            *parameter = allocate(sizeof(**parameter));
            if (function->c_export && take(p, "c_array"))
                (*parameter)->library_array = 1;
            else if (function->c_export && take(p, "c_array_inout"))
                (*parameter)->library_array = 2;
            else if (function->c_export && take(p, "c_array_out"))
                (*parameter)->library_array = 3;
            else if (function->c_export && take(p, "c_in"))
                (*parameter)->library_struct_pointer = 1;
            else if (function->c_export && take(p, "c_inout"))
                (*parameter)->library_struct_pointer = 2;
            (*parameter)->final_site = parser_final(p);
            (*parameter)->type_parameter = parser_inference_parameter_index(p);
            int collection_pattern = 0;
            Parser pattern = *p;
            Parser mode = *p;
            int readonly = take(&mode, "const");
            int buffer = take_runtime(&mode, RT_NATIVE_BUFFER);
            int view = readonly && !buffer && take_runtime(&mode, RT_NATIVE_VIEW);
            int resource = !view && !buffer && take_runtime(&mode, RT_NATIVE_RESOURCE) && equal(mode.token.text, "<");
            /* A release function is a fixed contract, never inference evidence. */
            if (p->generic_signature_probe && !resource && !buffer) {
                (*parameter)->type_pattern = parser_type_pattern(&pattern, 0);
                TypePattern *type = (*parameter)->type_pattern;
                if (equal(type->name.text, "List") || equal(type->name.text, "Map") ||
                    equal(type->name.text, "Set"))
                    for (TypePattern *element = type->arguments; element; element = element->next)
                        if (element->ownership)
                            collection_pattern = 1;
                locate(p->token);
            }
            if (resource) {
                Binding *b = *parameter;
                if (function->struct_owner || function->c_export ||
                    function->external || function->closure_invoke || function->abstract_method ||
                    function->type == INVALID)
                    fail("resource parameters require an internal function or concrete class method");
                b->resource_mode = readonly ? RESOURCE_READ : RESOURCE_MUT;
                *p = mode;
                require(p, "<");
                if (parser_current_type_argument(p))
                    fail("resource parameter requires a concrete release function");
                b->native_resource_contract = parser_named_type(p);
                require(p, ">");
                b->name = parser_binding_name(p, b, 0);
                if (!parser_has_prefix(b->name, 'w'))
                    fail("resource parameter requires a w_ name");
                b->type = WEAK;
                b->runtime_type = RT_NATIVE_RESOURCE;
            } else if (view) {
                if (function->external || function->c_export || function->owner || function->struct_owner)
                    fail("const NativeView requires a top-level reply handler");
                Binding *b = *parameter;
                *p = mode;
                b->type = OBJECT;
                b->runtime_type = RT_NATIVE_VIEW;
                b->buffer_mode = BUFFER_READ;
                b->native_resource_const = 1;
                b->name = parser_binding_name(p, b, 0);
                if (!parser_has_prefix(b->name, 'w')) {
                    locate(b->declaration);
                    fail("const NativeView reply parameter requires a w_ name");
                }
            } else if (buffer) {
                Binding *b = *parameter;
                if (function->c_export && readonly)
                    fail("NativeBuffer export parameters require a mutable copy");
                *p = mode;
                b->type = OBJECT;
                b->runtime_type = RT_NATIVE_BUFFER;
                if (!function->c_export)
                    b->buffer_mode = readonly ? BUFFER_READ : BUFFER_MUT;
                b->name = parser_binding_name(p, b, 0);
                if (!parser_has_prefix(b->name, function->c_export ? 's' : 'w')) {
                    locate(b->declaration);
                    fail(function->c_export ? "NativeBuffer export parameter requires an s_ name" :
                         "NativeBuffer parameter requires a w_ name for scoped access");
                }
            } else if (collection_pattern) {
                TypePattern *type = (*parameter)->type_pattern;
                if (type->arguments->ownership == WEAK &&
                    ((equal(type->name.text, "Set") && (meo_context->disabled_features & MEO_DISABLE_WEAK_SETS)) ||
                     (equal(type->name.text, "Map") && (meo_context->disabled_features & MEO_DISABLE_WEAK_MAP_KEYS))))
                    fail("%s are disabled by compiler option",
                         equal(type->name.text, "Set") ? "weak sets" : "weak map keys");
                *p = pattern;
                (*parameter)->type = WEAK;
                (*parameter)->list_type = LIST_EMBED;
                (*parameter)->name = parser_binding_name(p, *parameter, 0);
                if (!parser_has_prefix((*parameter)->name, 'w'))
                    fail("object parameter '%s' requires w_", (*parameter)->name);
            } else {
                parser_binding(p, *parameter, 0);
            }
            if ((*parameter)->final_site && (function->c_export || function->external ||
                !parser_has_prefix((*parameter)->name, 'v') || (*parameter)->buffer_mode))
                fail("final requires a Meo value parameter");
            (*parameter)->declaration.final_decl = (*parameter)->final_site != NULL;
            (*parameter)->named_parameter = named;
            parameter = &(*parameter)->next;
            if (named) {
                if (!take(p, "}")) {
                    require(p, ",");
                    if (!take(p, "}"))
                        continue;
                }
                take(p, ",");
                require(p, ")");
                break;
            }
            if (take(p, ")"))
                break;
            require(p, ",");
            if (take(p, ")"))
                break;
        }
    }
}

void parser_function_body(Parser *p, Function *function, int abstract_method) {
    parser_function_parameters(p, function);
    function->abstract_method = abstract_method;
    if (abstract_method)
        require(p, ";");
    else
        function->body = parser_block(p, 0);
}

static Function *function_header(Parser *p, Class *owner, int constructor, int c_export) {
    Function *function = allocate(sizeof(*function));
    function->c_export = c_export;
    if (constructor) {
        function->type = VOID;
        function->name = p->token;
        require(p, "constructor");
    } else {
        if (take_runtime(p, RT_NATIVE_RESOURCE)) {
            if (c_export)
                fail("NativeResource returns require an internal top-level function or concrete class method");
            function->type = OBJECT;
            require(p, "<");
            function->native_result_release = parser_named_type(p);
            require(p, ">");
        } else if (take(p, "weak")) {
            function->type = WEAK;
            function->result_class_name = parser_weak_result(p, &function->result_class);
        } else {
            function->type = parser_type(p);
        }
        function->name = parser_name(p, 0);
    }
    function->owner = owner;
    return function;
}

Function *parser_function(Parser *p, Class *owner, int constructor, int abstract_method) {
    Function *function = function_header(p, owner, constructor, 0);
    parser_function_body(p, function, abstract_method);
    return function;
}

Function *parser_top_level_function(Parser *p) {
    Function *function = function_header(p, NULL, 0, 0);
    parser_function_parameters(p, function);
    function->body = parser_block(p, 0);
    return function;
}

Function *parser_c_export_function(Parser *p) {
    Function *function = function_header(p, NULL, 0, 1);
    parser_function_body(p, function, 0);
    return function;
}

int parser_starts_method(Parser *p) {
    Parser lookahead = *p;
    if (p->token.kind != NAME)
        return 0;
    take(&lookahead, "weak");
    int valid = parser_skip_type(&lookahead) && lookahead.token.kind == NAME;
    if (valid)
        advance(&lookahead);
    locate(p->token);
    return valid && equal(lookahead.token.text, "(");
}

static int starts_enum_method(Parser *p) {
    Parser lookahead = *p;
    if (take(&lookahead, "static"))
        return parser_starts_method(&lookahead);
    return parser_starts_method(p);
}

static void parse_collection_clauses(Parser *p, Class *source) {
    if (take(p, "iterates")) {
        Token name = parser_named_type(p);
        source->iterator_name = parser_generic_suffix(p, name);
    }
    source->indexed = take(p, "indexed");
}

/* Field initializers follow the ordinary constructor assignment path.
   In particular, the owner already exists when a managed value throws. */
static void prepend_field_initializers(Binding *fields, Function **ctor, Class *owner) {
    Statement **tail = NULL;
    for (Binding *f = fields; f; f = f->next) {
        if (!f->initializer) continue;
        if (!*ctor) {
            *ctor = allocate(sizeof(Function));
            (*ctor)->name = f->declaration;
            (*ctor)->name.text = "constructor";
            (*ctor)->type = VOID;
            (*ctor)->owner = owner;
        }
        if (!tail) {
            tail = &(*ctor)->body;
            if (*tail && (*tail)->kind == SUPER) tail = &(*tail)->next;
        }
        Statement *s = allocate(sizeof(*s));
        s->kind = ASSIGN;
        s->token = f->declaration;
        s->range = s->token.range;
        s->value = f->initializer;
        f->initializer = NULL;
        Expression *dest = s->destination = allocate(sizeof(*dest));
        dest->kind = FIELD;
        dest->token = s->token;
        dest->range = s->range;
        dest->left = allocate(sizeof(*dest));
        dest->left->kind = VARIABLE;
        dest->left->token = s->token;
        dest->left->token.text = "this";
        dest->left->range = s->range;
        s->next = *tail;
        *tail = s;
        tail = &s->next;
    }
}

void parser_class_body(Parser *p, Class *class_type) {
    /* Reparse each initializer per overload. Its names and temporaries
       belong to that constructor's own semantic context. */
    typedef struct Initializer {
        Binding *field;
        Parser start;
        struct Initializer *next;
    } Initializer;
    Initializer *initializers = NULL;
    Binding **tail = &class_type->fields;
    Binding **static_tail = &class_type->static_fields;
    Function **method = &class_type->methods;
    if (take(p, "extends")) {
        if (parser_current_type_argument(p))
            fail("extending a type parameter directly is not supported");
        Token name = parser_named_type(p);
        class_type->base_name = parser_generic_suffix(p, name);
    }
    if (take(p, "implements")) {
        InterfaceLink **tail_interface = &class_type->interfaces;
        do {
            *tail_interface = allocate(sizeof(**tail_interface));
            Token name = parser_named_type(p);
            (*tail_interface)->name = parser_generic_suffix(p, name);
            tail_interface = &(*tail_interface)->next;
        } while (take(p, ","));
    }
    parse_collection_clauses(p, class_type);
    require(p, "{");
    while (!take(p, "}")) {
        Parser member_start = *p;
        int public_final = take(p, "public");
        int protected_member = !public_final && take(p, "protected");
        int abstract_method = take(p, "abstract");
        int virtual_method = !abstract_method && take(p, "virtual");
        int override_method = !virtual_method && take(p, "override");
        int static_member = take(p, "static");
        Token *final_site = parser_final(p);
        if (public_final && (!static_member || !final_site)) {
            locate(member_start.token);
            fail("public member modifier requires static final");
        }
        if (final_site && (abstract_method || virtual_method || override_method || parser_starts_method(p)))
            fail("final applies to value fields, not methods");
        if (equal(p->token.text, "constructor")) {
            if (protected_member || virtual_method || override_method || abstract_method || static_member)
                fail("these modifiers apply to fields or ordinary methods");
            Function *ctor = parser_function(p, class_type, 1, 0);
            Function **slot = &class_type->constructor;
            /* Keep the parameterless constructor first for implicit super(). */
            if (*slot && ctor->parameters) slot = &(*slot)->next_constructor;
            ctor->next_constructor = *slot;
            *slot = ctor;
            continue;
        }
        int generic_method = parser_starts_generic(p);
        if (generic_method || parser_starts_method(p)) {
            if (static_member && (abstract_method || virtual_method || override_method))
                fail("static methods cannot be abstract, virtual, or overrides");
            *method = generic_method
                ? parser_generic(p, class_type->exported, class_type, static_member, abstract_method)
                : parser_function(p, class_type, 0, abstract_method);
            (*method)->protected_member = protected_member;
            (*method)->declares_virtual = virtual_method;
            (*method)->declares_override = override_method;
            (*method)->static_method = static_member;
            method = &(*method)->next;
            continue;
        }
        if (virtual_method || override_method || abstract_method)
            fail("virtual, override and abstract require a method");
        Binding *field = allocate(sizeof(*field));
        field->final_site = final_site;
        if (static_member) {
            field->static_member = 1;
            field->protected_member = protected_member;
            if (parser_current_type(p)) {
                field->type = parser_type(p);
                field->name = parser_binding_name(p, field, 1);
                if (field->type == VOID)
                    fail("field cannot have type void");
                if (take(p, "="))
                    field->initializer = parse_expression(p, 1, 0);
            } else {
                if (equal(p->token.text, "Channel"))
                    fail("Channel<T> requires a strong local owner; pass an endpoint instead");
                p->static_map_root = 1;
                field->class_name = parser_object_type(p, &field->list_type, &field->runtime_type);
                int optional = take(p, "?");
                check_runtime_storage(field->runtime_type, 0);
                field->name = parser_binding_name(p, field, 0);
                MapType *map = map_type(field->list_type);
                if (map && map->stream_value && !parser_has_prefix(field->name, 's'))
                    fail("a TCP stream map requires a static strong property");
                if (!field->list_type && parser_has_prefix(field->name, 'v')) {
                    field->type = intern_struct(field->class_name)->type;
                    StructType *structure = struct_for_type(field->type);
                    structure->value_use = field->class_name;
                    if (structure->native_opaque)
                        fail("opaque C struct '%s' cannot be stored in a field", structure->name.text);
                    if (optional)
                        field->type = parser_nullable_named_struct(field->class_name);
                    if (take(p, "="))
                        field->initializer = parse_expression(p, 1, 0);
                } else if (optional) {
                    fail("only value types can be marked nullable");
                } else if (parser_has_prefix(field->name, 's')) {
                    field->type = OBJECT;
                    if (!take(p, "="))
                        fail("static strong property '%s' requires an initializer", field->name);
                    p->static_map_root = map && map->stream_value;
                    field->initializer = parse_expression(p, 1, 0);
                    p->static_map_root = 0;
                    if (field->initializer->kind != NEW_OBJECT)
                        fail("static strong property '%s' requires a constructor", field->name);
                    if (!field->list_type && !field->initializer->list_type && !field->initializer->runtime_type)
                        field->initializer->token = contextual_constructor(field->initializer->token, field->class_name);
                } else if (parser_has_prefix(field->name, 'w')) {
                    field->type = WEAK;
                    if (take(p, "="))
                        field->initializer = parse_expression(p, 1, 0);
                } else {
                    fail("static object property '%s' requires an s_ or w_ name", field->name);
                }
            }
        } else {
            parser_binding(p, field, 1);
            if (take(p, "=")) {
                if (!parser_has_prefix(field->name, 'v'))
                    fail("only value fields support declaration initializers");
                Initializer *init = allocate(sizeof(*init));
                *init = (Initializer){field, *p, initializers};
                initializers = init;
                field->initializer = parse_expression(p, 1, 0);
            }
            if (take(p, "dependsOn")) {
                if (!field->native_resource_contract.text)
                    fail("dependsOn requires a NativeResource field");
                field->resource_dependency = parser_name(p, 0);
            }
        }
        field->declaration.final_decl = final_site != NULL;
        if (final_site && (!parser_has_prefix(field->name, 'v') || (static_member && !field->initializer)))
            fail("final requires a v_ field and static fields require an initializer");
        field->protected_member = protected_member;
        if (field->type == VOID)
            fail("field cannot have type void");
        if (is_native_pointer(field->type))
            fail("native pointers cannot be stored in class fields");
        require(p, ";");
        for (Binding *previous = field->static_member ? class_type->static_fields : class_type->fields;
             previous; previous = previous->next)
            if (equal(previous->name, field->name))
                fail("duplicate field '%s'", field->name);
        if (field->static_member) {
            for (Binding *previous = class_type->fields; previous; previous = previous->next)
                if (equal(previous->name, field->name))
                    fail("duplicate field '%s'", field->name);
            *static_tail = field;
            static_tail = &field->next;
        } else {
            for (Binding *previous = class_type->static_fields; previous; previous = previous->next)
                if (equal(previous->name, field->name))
                    fail("duplicate field '%s'", field->name);
            *tail = field;
            tail = &field->next;
        }
    }
    prepend_field_initializers(class_type->fields, &class_type->constructor, class_type);
    if (initializers)
        for (Function *ctor = class_type->constructor->next_constructor; ctor; ctor = ctor->next_constructor) {
            for (Initializer *i = initializers; i; i = i->next) {
                Parser start = i->start;
                i->field->initializer = parse_expression(&start, 1, 0);
            }
            prepend_field_initializers(class_type->fields, &ctor, class_type);
        }
}

void parser_interface_body(Parser *p, Class *interface_type) {
    Function **method = &interface_type->methods;
    interface_type->interface_type = 1;
    parse_collection_clauses(p, interface_type);
    require(p, "{");
    while (!take(p, "}")) {
        if (parser_starts_generic(p))
            *method = parser_generic(p, interface_type->exported, interface_type, 0, 1);
        else
            *method = parser_function(p, interface_type, 0, 1);
        method = &(*method)->next;
    }
}

/* Record fields retain declaration order for positional construction. */
static Token *parser_record_field_start(Parser *p) {
    if (equal(p->token.text, "constructor"))
        fail("records cannot declare custom constructors");
    Token *final_site = parser_final(p);
    Parser probe = *p;
    int is_static = take(&probe, "static");
    if (parser_starts_method(&probe) || parser_starts_generic(&probe)) {
        locate(p->token);
        fail("records cannot declare methods");
    }
    locate(p->token);
    if (is_static)
        fail("records cannot declare static fields");
    return final_site;
}

static void parser_record_field_end(Parser *p, Token name, Token *final_site) {
    if (name.text[0] == '_') {
        locate(name);
        fail("record fields must be public. Remove the leading '_' from '%s'", name.text);
    }
    if (parser_has_prefix(name.text, 'w')) {
        locate(name);
        fail("record fields allow no weak references. Use v_ values or e_ collections");
    }
    if (final_site && !parser_has_prefix(name.text, 'v')) {
        locate(*final_site);
        fail("final requires a v_ field");
    }
    if (equal(p->token.text, "=")) {
        locate(p->token);
        fail("record fields cannot have declaration initializers. Use positional construction");
    }
    require(p, ";");
}

static void parser_record_body(Parser *p, StructType *structure) {
    Binding **tail = &structure->fields;
    structure->defined = 1;
    require(p, "{");
    while (!take(p, "}")) {
        Binding *field = allocate(sizeof(*field));
        field->final_site = parser_record_field_start(p);
        parser_binding(p, field, 1);
        field->declaration.final_decl = field->final_site != NULL;
        if (field->native_resource_contract.text)
            fail("NativeResource fields require a class");
        for (Binding *previous = structure->fields; previous; previous = previous->next)
            if (equal(previous->name, field->name))
                fail("duplicate field '%s'", field->name);
        parser_record_field_end(p, field->declaration, field->final_site);
        *tail = field;
        tail = &field->next;
    }
}

void parser_record(Parser *p, int exported) {
    Token name = parser_name(p, 0);
    require_visible(name, exported);
    StructType *structure = find_struct(name);
    if (parser_find_generic_alias(name) || (structure && structure->defined))
        fail("duplicate record '%s'", name.text);
    if (equal(p->token.text, "<")) {
        locate(name);
        fail("records cannot be generic");
    }
    structure = intern_struct(name);
    structure->exported = exported;
    structure->name = name;
    structure->boundary_record = 1;
    parser_record_body(p, structure);
}

void parser_exception(Parser *p, int exported) {
    Token name = parser_name(p, 0);
    StructType *exception = find_struct(name);
    require_visible(name, exported);
    if (parser_find_generic_alias(name) || (exception && exception->defined))
        fail("duplicate exception '%s'", name.text);
    exception = intern_struct(name);
    exception->name = name;
    exception->exported = exported;
    exception->exception_type = 1;
    exception->defined = 1;
    require(p, "{");
    while (!take(p, "}")) {
        Binding *field = allocate(sizeof(*field));
        parser_binding(p, field, 0);
        Type field_type = base_value_type(field->type);
        if (!field_value_candidate(field_type)) {
            locate(name);
            fail("exception field '%s' must be a primitive, string, or enum value", field->name);
        }
        if (!parser_has_prefix(field->name, 'v')) {
            locate(name);
            fail("exception field '%s' requires a v_ or _v_ name", field->name);
        }
        for (Binding *previous = exception->fields; previous; previous = previous->next)
            if (equal(previous->name, field->name))
                fail("duplicate exception field '%s'", field->name);
        Binding **tail = &exception->fields;
        while (*tail)
            tail = &(*tail)->next;
        *tail = field;
        require(p, ";");
    }
}

void parser_enum(Parser *p, int exported, int flags) {
    Token name = parser_name(p, 0);
    StructType *enumeration = find_struct(name);
    require_visible(name, exported);
    if (parser_find_generic_alias(name) || (enumeration && enumeration->defined))
        fail("duplicate enum '%s'", name.text);
    enumeration = intern_struct(name);
    enumeration->name = name;
    enumeration->exported = exported;
    enumeration->enum_type = 1;
    enumeration->flags_type = flags;
    enumeration->enum_backing = flags ? ENUM_U32 : ENUM_I32;
    if (take(p, ":"))
        enumeration->enum_backing = parser_enum_backing(p);
    if (flags && enumeration->enum_backing < ENUM_U8)
        fail("flags require an unsigned backing type");
    if (flags) {
        enumeration->flags_none = allocate(sizeof(*enumeration->flags_none));
        enumeration->flags_all = allocate(sizeof(*enumeration->flags_all));
        enumeration->flags_none->name = name;
        enumeration->flags_none->name.text = "none";
        enumeration->flags_all->name = name;
        enumeration->flags_all->name.text = "all";
    }

    EnumMember **tail = &enumeration->enum_members;
    int has_previous = 0;
    uint64_t previous = 0;
    require(p, "{");
    while (!take(p, "}")) {
        int is_static = take(p, "static");
        if (is_static || parser_starts_method(p)) {
            if (!parser_starts_method(p))
                fail("static enum member must be a method");
            Function *method = parser_function(p, NULL, 0, 0);
            if ((is_static && (equal(method->name.text, "count") ||
                 equal(method->name.text, "fromInt64") ||
                 equal(method->name.text, "tryFromInt64") ||
                 equal(method->name.text, "fromUInt64") ||
                 equal(method->name.text, "tryFromUInt64"))) ||
                (!is_static && (equal(method->name.text, "name") ||
                 equal(method->name.text, "toInt64") ||
                 equal(method->name.text, "tryToInt64") ||
                 equal(method->name.text, "toUInt64") ||
                 equal(method->name.text, "tryToUInt64") ||
                 (flags && equal(method->name.text, "has")))))
                fail("enum method '%s' conflicts with a built-in method", method->name.text);
            method->struct_owner = enumeration;
            method->static_method = is_static;
            Function **method_tail = &enumeration->methods;
            while (*method_tail)
                method_tail = &(*method_tail)->next;
            *method_tail = method;
            continue;
        }
        EnumMember *member = allocate(sizeof(*member));
        member->name = parser_name(p, 0);
        if (equal(member->name.text, "count") ||
            equal(member->name.text, "fromInt64") ||
            equal(member->name.text, "tryFromInt64") ||
            equal(member->name.text, "fromUInt64") ||
            equal(member->name.text, "tryFromUInt64") ||
            (flags && (equal(member->name.text, "none") || equal(member->name.text, "all")))) {
            locate(member->name);
            fail("enum member '%s' conflicts with a built-in member", member->name.text);
        }
        for (EnumMember *prior = enumeration->enum_members; prior; prior = prior->next) {
            if (equal(prior->name.text, member->name.text)) {
                locate(member->name);
                fail("duplicate enum member '%s'", member->name.text);
            }
        }
        if (flags && !equal(p->token.text, "=")) {
            unsigned bits = (unsigned[]){8, 16, 32, 64}[enumeration->enum_backing - ENUM_U8];
            if (has_previous && previous >= (UINT64_C(1) << (bits - 1)))
                fail("automatic flags member value overflows its backing type");
            member->value = has_previous ? previous << 1 : 1;
        } else {
            member->value = parser_enum_member_value(p, enumeration->enum_backing,
                                                    has_previous, previous);
        }
        if (flags && (!member->value || (member->value & (member->value - 1))))
            fail("flags member values must be nonzero powers of two");
        for (EnumMember *prior = enumeration->enum_members; prior; prior = prior->next) {
            if (prior->value == member->value) {
                locate(member->name);
                fail("duplicate enum value");
            }
        }
        *tail = member;
        tail = &member->next;
        previous = member->value;
        enumeration->flags_mask |= flags ? member->value : 0;
        has_previous = 1;
        if (take(p, ","))
            continue;
        if (!equal(p->token.text, "}") && !starts_enum_method(p))
            fail("expected ',' or '}' after enum member");
    }
    if (!enumeration->enum_members)
        fail("enum '%s' cannot be empty", name.text);
    if (flags)
        enumeration->flags_all->value = enumeration->flags_mask;
    enumeration->defined = 1;
}

void parser_callable_signature(Parser *p, StructType *callable) {
    callable->defined = 1;
    callable->callable_type = 1;
    callable->managed = 1;
    if (take(p, "weak")) {
        callable->callable_result = WEAK;
        callable->callable_result_class_name =
            parser_weak_result(p, &callable->callable_result_class);
    } else {
        callable->callable_result = parser_type(p);
    }
    require(p, "Function");
    require(p, "(");
    CallableParameter **tail = &callable->callable_parameters;
    if (!take(p, ")")) {
        do {
            CallableParameter *parameter = allocate(sizeof(*parameter));
            if (take(p, "weak")) {
                parameter->class_name = parser_collection_referent(p);
                parameter->type = WEAK;
            } else {
                parameter->type = parser_type(p);
                if (parameter->type == VOID || parameter->type == OBJECT ||
                    parameter->type == WEAK || parameter->type == EMBEDDED)
                    fail("callable parameters must be value types or weak object references");
            }
            *tail = parameter;
            tail = &parameter->next;
        } while (take(p, ","));
        require(p, ")");
    }
    if (callable->callable_result == OBJECT ||
        callable->callable_result == EMBEDDED)
        fail("callables cannot return object references");
    require(p, ";");
}
