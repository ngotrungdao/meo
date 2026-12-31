#include "parser_generic_internal.h"
#include "compiler.h"

static unsigned type_parameter_index(Parser *p) {
    unsigned index = 1;
    for (TypeParameter *parameter = p->type_parameters; parameter; parameter = parameter->next, index++) {
        if (equal(parameter->name.text, p->token.text)) {
            Parser probe = *p;
            advance(&probe);
            locate(p->token);
            return equal(probe.token.text, ".") ? 0 : index;
        }
    }
    return 0;
}

unsigned parser_inference_parameter_index(Parser *p) {
    unsigned index = type_parameter_index(p);
    if (p->generic_signature_probe && index > p->generic_inference_count)
        return 0;
    return index;
}

TypeArgument *parser_current_type_argument(Parser *p) {
    unsigned index = type_parameter_index(p);
    if (!index)
        return NULL;
    TypeArgument *argument = p->type_arguments;
    /* An unspecialized template has names but no concrete arguments. */
    while (argument && --index)
        argument = argument->next;
    return argument;
}

Type parser_current_type(Parser *p) {
    TypeArgument *argument = parser_current_type_argument(p);
    if (argument)
        return argument->type == OBJECT ? INVALID : argument->type;
    Type type = type_of(p->token.text);
    if (type)
        return type;
    Token name = p->token;
    if (!name.qualified) name.qualified = selective_module(p->unit, name.text);
    StructType *structure = name.kind == NAME ? find_struct(name) : NULL;
    return structure && (structure->enum_type || structure->callable_type) ? structure->type : 0;
}

TypePattern *parser_type_pattern(Parser *p, int object_qualifier) {
    TypePattern *pattern = allocate(sizeof(*pattern));
    if (object_qualifier && take(p, "weak"))
        pattern->ownership = WEAK;
    else if (object_qualifier && take(p, "embed"))
        pattern->ownership = EMBEDDED;
    if (p->token.kind != NAME)
        fail("expected a type, got '%s'", p->token.text);
    unsigned index = type_parameter_index(p);
    if (index && index <= p->generic_inference_count)
        pattern->parameter = index;
    else if (index)
        pattern->owner_argument = parser_current_type_argument(p);
    pattern->name = p->token;
    advance(p);
    if (take(p, ".")) {
        Module *module = resolve_import_qualifier(p->unit, pattern->name);
        if (!module) {
            locate(pattern->name);
            fail("module '%s' is not imported in this file", pattern->name.text);
        }
        if (p->token.kind != NAME)
            fail("expected a type, got '%s'", p->token.text);
        pattern->name = p->token;
        pattern->name.qualified = module;
        advance(p);
    } else if (!index) {
        pattern->name.qualified = selective_module(p->unit, pattern->name.text);
    }
    if (take(p, "<")) {
        if (++p->type_depth > 128)
            fail("generic type nesting limit exceeded");
        TypePattern **tail = &pattern->arguments;
        unsigned argument = 0;
        do {
            int allow_qualifier = (equal(pattern->name.text, "List") && argument == 0) ||
                                  (equal(pattern->name.text, "Set") && argument == 0) ||
                                  (equal(pattern->name.text, "Map") && argument < 2);
            *tail = parser_type_pattern(p, allow_qualifier);
            tail = &(*tail)->next;
            argument++;
        } while (take(p, ","));
        require(p, ">");
        p->type_depth--;
    }
    pattern->nullable = take(p, "?");
    return pattern;
}

static Token reference_name(Parser *p, RuntimeType *runtime) {
    Token name = p->token;
    *runtime = runtime_type_named(name.text, NULL);
    if (*runtime) {
        advance(p);
        return name;
    }
    TypeArgument *argument = parser_current_type_argument(p);
    if (argument && argument->type == OBJECT)
        fail("object type parameter '%s' requires a weak function parameter or a generic type argument",
             p->token.text);
    name = parser_symbol(p);
    if (take(p, ".")) {
        Module *module = resolve_import_qualifier(p->unit, name);
        if (!module) {
            locate(name);
            fail("module '%s' is not imported in this file", name.text);
        }
        name = parser_symbol(p);
        name.qualified = module;
    } else {
        name.qualified = selective_module(p->unit, name.text);
    }
    *runtime = runtime_type_named(name.text, token_module(name));
    return name;
}

Token parser_named_type(Parser *p) {
    RuntimeType runtime;
    Token name = reference_name(p, &runtime);
    if (runtime) {
        locate(name);
        check_runtime_storage(runtime, 0);
    }
    return name;
}

Type parser_nullable_named_struct(Token name) {
    if ((!name.generic_type && find_class(name)) || generic_class_export(name) >= 0)
        fail("only value types can be marked nullable");
    StructType *structure = intern_struct(name);
    structure->value_use = name;
    if (structure->native_opaque)
        fail("opaque C struct '%s' cannot be a nullable value", name.text);
    Type type = nullable_type(structure->type);
    if (!type)
        fail("only value types can be marked nullable");
    return type;
}

static StructType *receive_result(Type message, Token use) {
    char *symbol = allocate(48);
    snprintf(symbol, 48, "<ReceiveResult:%u>", (unsigned)message);
    use.text = symbol;
    StructType *result = intern_struct(use);
    if (!result->defined) {
        result->defined = result->exported = 1;
        result->receive_payload = message;
        Binding *status = allocate(sizeof(*status)), *value = allocate(sizeof(*value));
        status->type = find_struct((Token){NAME, "ChannelStatus"})->type;
        status->name = "status";
        value->type = message;
        value->name = "value";
        status->next = value;
        result->fields = status;
    }
    return result;
}

static StructType *endpoint_type(Type message, int sender, Token use) {
    char *symbol = allocate(48);
    snprintf(symbol, 48, "<%s:%u>", sender ? "Sender" : "Receiver", (unsigned)message);
    StructType *endpoint = intern_struct((Token){NAME, symbol});
    endpoint->name.line = use.line;
    endpoint->name.path = use.path;
    endpoint->name.range = use.range;
    endpoint->defined = endpoint->exported = 1;
    if (!endpoint->endpoint_message) {
        endpoint->endpoint_message = allocate(sizeof(TypeArgument));
        endpoint->endpoint_message->type = message;
    }
    endpoint->sender = sender;
    if (!sender) endpoint->receive_result = receive_result(message, use)->type;
    return endpoint;
}

static Type parse_message_type(Parser *p) {
    require(p, "<");
    if (++p->type_depth > 128)
        fail("channel type nesting limit exceeded");
    Type message = parser_type(p);
    --p->type_depth;
    require(p, ">");
    if (message == VOID || is_native_pointer(message))
        fail("invalid channel message type");
    return message;
}

Type parser_receive_result(Parser *p) {
    Token use = p->token;
    require(p, "ReceiveResult");
    return receive_result(parse_message_type(p), use)->type;
}

static StructType *parse_endpoint(Parser *p) {
    Token use = p->token;
    advance(p);
    return endpoint_type(parse_message_type(p), equal(use.text, "Sender"), use);
}

Type parser_type(Parser *p) {
    if (equal(p->token.text, "Sender") || equal(p->token.text, "Receiver"))
        return parse_endpoint(p)->type;
    Token use = p->token;
    Type type = parser_current_type(p);
    if (type) {
        advance(p);
    } else {
        Token name = parser_named_type(p);
        name = parser_generic_suffix(p, name);
        type = p->generic_signature_probe && name.generic_type ? INTEGER : intern_struct(name)->type;
    }
    StructType *structure = struct_for_type(base_value_type(type));
    if (structure) {
        if (!use.qualified) use.qualified = selective_module(p->unit, use.text);
        if (use.qualified) structure->external_use = use;
        structure->value_use = use;
        if (structure->native_opaque)
            fail("opaque C struct '%s' cannot be used as a value or collection element", structure->name.text);
    }
    if (take(p, "?")) {
        if (is_native_pointer(type))
            fail("%s is already nullable", type_name(type));
        type = nullable_type(type);
        if (!type)
            fail("only value types can be marked nullable");
    }
    return type;
}

Token parser_weak_result(Parser *p, Class **class_type) {
    TypeArgument *argument = parser_current_type_argument(p);
    if (argument && argument->type == OBJECT) {
        *class_type = argument->class_type;
        if (!argument->class_type && p->generic_signature_probe) {
            Token name = p->token;
            advance(p);
            return name;
        }
    }
    return parser_collection_referent(p);
}

int parser_starts_collection(Parser *p) {
    return equal(p->token.text, "List") || equal(p->token.text, "Map") || equal(p->token.text, "Set");
}

static Token parse_object_type(Parser *p, int *list_type, RuntimeType *runtime, unsigned depth);

static Type collection_member(Parser *p, Token *name, int *tag, unsigned depth) {
    Type kind = take(p, "weak") ? WEAK : take(p, "embed") ? EMBEDDED : INVALID;
    if (kind) {
        *name = parser_starts_collection(p) ? parse_object_type(p, tag, &(RuntimeType){0}, depth + 1) :
                                             parser_collection_referent(p);
        return kind;
    }
    if (parser_starts_collection(p))
        fail("nested collections require explicit ownership");
    Type type = parser_type(p);
    if (is_native_pointer(type))
        fail("native pointers cannot be stored in collections");
    return type;
}

/* Interned names carry the spelling of this use, even on cache hits. */
static Token at_type_use(Token name, Token site) {
    name.range = site.range;
    return name;
}

static Token parse_object_type(Parser *p, int *list_type, RuntimeType *runtime, unsigned depth) {
    int static_root = p->static_map_root && !depth;
    p->static_map_root = 0;
    if (depth > 256)
        fail("collection type nesting limit exceeded");
    *runtime = RT_NONE;
    *list_type = LIST_NONE;
    Token declaration = p->token;
    if (equal(p->token.text, "ReceiveResult"))
        fail("ReceiveResult requires an initialized local");
    if (equal(p->token.text, "Sender") || equal(p->token.text, "Receiver"))
        return at_type_use(parse_endpoint(p)->name, declaration);
    if (take(p, "Channel")) {
        Type message = parse_message_type(p);
        Class **tail = &meo_context->classes;
        while (*tail) {
            if ((*tail)->channel_message == message)
                return at_type_use((*tail)->name, declaration);
            tail = &(*tail)->next;
        }
        char *name = allocate(48);
        snprintf(name, 48, "<Channel:%u>", (unsigned)message);
        Class *channel = allocate(sizeof(*channel));
        channel->name = (Token){NAME, name, declaration.line, declaration.path};
        channel->name.range = declaration.range;
        channel->channel_message = message;
        endpoint_type(message, 1, declaration);
        endpoint_type(message, 0, declaration);
        channel->exported = 1;
        *tail = channel;
        return channel->name;
    }
    int isolate = take(p, "Isolate");
    if (isolate || take(p, "Task")) {
        require(p, "<");
        Type result = parser_type(p);
        require(p, ">");
        if (is_native_pointer(result))
            fail("task results cannot be native pointers");
        Class **tail = &meo_context->classes;
        while (*tail) {
            if ((*tail)->task_result == result && (*tail)->isolate == isolate)
                return at_type_use((*tail)->name, declaration);
            tail = &(*tail)->next;
        }
        char *name = allocate(40);
        snprintf(name, 40, "<%s:%u>", isolate ? "Isolate" : "Task", (unsigned)result);
        Class *task = allocate(sizeof(*task));
        task->name = (Token){NAME, name, declaration.line, declaration.path};
        task->name.range = declaration.range;
        task->task_result = result;
        task->isolate = isolate;
        task->exported = 1;
        *tail = task;
        return task->name;
    }
    if (take(p, "Set") || take(p, "Map")) {
        require(p, "<");
        MapType spec = {.declaration = declaration, .value = VOID};
        spec.key = collection_member(p, &spec.key_referent_name, &spec.key_collection, depth);
        if (equal(declaration.text, "Map")) {
            require(p, ",");
            /* Only a direct static Map value may name the standard stream.
               Never grant a general collection or weak-reference capability. */
            if (static_root && spec.key == INTEGER && equal(p->token.text, "embed")) {
                Parser probe = *p;
                advance(&probe);
                if (probe.token.kind == NAME && !parser_current_type_argument(&probe) &&
                    !parser_starts_collection(&probe)) {
                    RuntimeType candidate;
                    Token name = reference_name(&probe, &candidate);
                    Module *module = token_module(name);
                    if (ready_owner(candidate) && module && module->standard_provider &&
                        equal(module->name, "net") && equal(name.text, "TcpStream")) {
                        spec.stream_value = candidate;
                        spec.referent_name = name;
                        spec.value = EMBEDDED;
                        *p = probe;
                    }
                }
            }
            if (!spec.stream_value)
                spec.value = collection_member(p, &spec.referent_name, &spec.value_collection, depth);
            if (spec.value == VOID)
                fail("map values cannot have type void");
        }
        require(p, ">");
        *list_type = intern_map_type(spec);
        return declaration;
    }
    if (!take(p, "List")) {
        TypeArgument *argument = parser_current_type_argument(p);
        if (p->generic_class_body && argument && argument->type == OBJECT) {
            advance(p);
            return at_type_use(argument->class_type->name, declaration);
        }
        Token name = reference_name(p, runtime);
        return *runtime ? name : parser_generic_suffix(p, name);
    }
    require(p, "<");
    Token element = p->token;
    if (parser_starts_collection(p))
        fail("nested lists require explicit embed or weak");
    int child = LIST_NONE;
    Type member = collection_member(p, &element, &child, depth);
    if (member == WEAK || member == EMBEDDED) {
        *list_type = reference_list_type(member, child);
    } else {
        if (member == VOID)
            fail("list elements cannot have type void");
        *list_type = value_list_type(member);
    }
    require(p, ">");
    return element;
}

Token parser_object_type(Parser *p, int *list_type, RuntimeType *runtime) {
    return parse_object_type(p, list_type, runtime, 0);
}

void parser_require_nonchannel(Token use) {
    if (equal(use.text, "Channel"))
        fail("Channel<T> requires a strong local owner; pass an endpoint instead");
}

void parser_check_disabled_collection(Parser *p) {
    int set;
    const char *message;
    if (p->token.kind != NAME)
        return;
    if (equal(p->token.text, "Set")) {
        set = 1;
        message = "weak sets are disabled by compiler option";
    } else if (equal(p->token.text, "Map")) {
        set = 0;
        message = "weak map keys are disabled by compiler option";
    } else {
        return;
    }
    if (!weak_collection_disabled(set))
        return;
    Parser probe = *p;
    advance(&probe);
    if (take(&probe, "<") && equal(probe.token.text, "weak")) {
        locate(p->token);
        fail("%s", message);
    }
    locate(p->token);
}

/* Probe a type's token shape without looking it up. Only collections store
   their arguments directly. An endpoint, for example, holds no message. */
static int skip_type(Parser *p, int observe, DeferredFieldType **fields);

static int skip_type_list(Parser *p, int observe, DeferredFieldType **fields) {
    if (++p->type_depth > 128)
        fail("generic type nesting limit exceeded");
    int valid;
    do {
        if (!take(p, "weak")) take(p, "embed");
        valid = skip_type(p, observe, fields);
    } while (valid && take(p, ","));
    valid = valid && take(p, ">");
    p->type_depth--;
    return valid;
}

static int skip_type(Parser *p, int observe, DeferredFieldType **fields) {
    if (p->token.kind != NAME)
        return 0;
    parser_check_disabled_collection(p);
    Token name = p->token;
    int collection = fields && parser_starts_collection(p);
    if (fields && type_parameter_index(p)) fields = NULL;
    advance(p);
    if (take(p, ".")) {
        if (observe) resolve_import_qualifier(p->unit, name);
        if (p->token.kind != NAME)
            return 0;
        if (fields) {
            Module *module = imported_module(p->unit, name.text);
            if (!module) fields = NULL;
            name = p->token;
            name.qualified = module;
        }
        advance(p);
    } else if (fields) {
        name.qualified = selective_module(p->unit, name.text);
    }
    if (take(p, "<")) {
        if (!skip_type_list(p, observe, collection ? fields : NULL))
            return 0;
    } else if (fields && !type_of(name.text)) {
        DeferredFieldType *field = allocate(sizeof(*field));
        *field = (DeferredFieldType){name, *fields};
        *fields = field;
    }
    take(p, "?");
    return 1;
}

int parser_skip_type(Parser *p) { return skip_type(p, 0, NULL); }
int parser_skip_type_list(Parser *p) { return skip_type_list(p, 0, NULL); }
int parser_deferred_type(Parser *p) { return skip_type(p, 1, NULL); }

/* Retain only concrete storage names in a field declaration. Method results,
   parameters and initializers stay deferred until specialization. */
void parser_deferred_field(Parser *p, GenericClass *owner) {
    Parser type = *p;
    if (!take(&type, "public")) take(&type, "protected");
    take(&type, "static");
    parser_final(&type);
    type.type_parameters = owner->parameters;
    DeferredFieldType *fields = owner->field_types;
    if (skip_type(&type, 0, &fields) && type.token.kind == NAME) {
        advance(&type);
        if (equal(type.token.text, ";") || equal(type.token.text, "="))
            owner->field_types = fields;
    }
    locate(p->token);
}

int parser_starts_type_arguments(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "<"))
        return 0;
    int result = parser_skip_type_list(&probe) && equal(probe.token.text, "(");
    locate(p->token);
    return result;
}

int parser_starts_bound_method_type_arguments(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "<") || !parser_skip_type_list(&probe))
        return 0;
    int result = equal(probe.token.text, ";") || equal(probe.token.text, ",") ||
                 equal(probe.token.text, ")") || equal(probe.token.text, "]");
    locate(p->token);
    return result;
}

int parser_starts_generic_type_receiver(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "<"))
        return 0;
    int result = parser_skip_type_list(&probe) && equal(probe.token.text, ".");
    locate(p->token);
    return result;
}

TypeArgument *parser_type_list(Parser *p, int call) {
    TypeArgument *arguments = NULL;
    TypeArgument **tail = &arguments;
    require(p, "<");
    if (++p->type_depth > 128)
        fail("generic type nesting limit exceeded");
    do {
        Token name = p->token;
        TypeArgument *argument = allocate(sizeof(*argument));
        TypeArgument *forwarded = parser_current_type_argument(p);
        if (call && parser_starts_collection(p)) {
            argument->type = OBJECT;
            argument->unresolved_name = parser_object_type(p, &argument->list_type, &(RuntimeType){0});
        } else if (parser_starts_collection(p) || equal(name.text, "Task") ||
            equal(name.text, "Isolate") || equal(name.text, "Channel"))
            reject_owner_argument(name, name.text);
        else if (forwarded && forwarded->type == OBJECT) {
            check_generic_reference(name, RT_NONE, forwarded->class_type, forwarded->list_type, call);
            argument->type = OBJECT;
            argument->class_type = forwarded->class_type;
            argument->list_type = forwarded->list_type;
            advance(p);
        } else if (parser_current_type(p) || equal(name.text, "Sender") || equal(name.text, "Receiver")) {
            argument->type = parser_type(p);
        } else {
            RuntimeType runtime;
            Token unresolved = reference_name(p, &runtime);
            check_generic_reference(unresolved, runtime, NULL, LIST_NONE, 0);
            argument->unresolved_name = parser_generic_suffix(p, unresolved);
            if (take(p, "?")) {
                argument->type = parser_nullable_named_struct(argument->unresolved_name);
                argument->unresolved_name = (Token){0};
            }
        }
        if (equal(p->token.text, "?"))
            fail("only value types can be marked nullable");
        if (argument->type && argument->type != OBJECT && !value_type_candidate(argument->type)) {
            locate(name);
            require_generic_pointer_free(argument->type);
            fail("generic type arguments must be value or object types");
        }
        *tail = argument;
        tail = &argument->next;
    } while (take(p, ","));
    require(p, ">");
    p->type_depth--;
    return arguments;
}

