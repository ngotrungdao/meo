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
    while (--index)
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
    StructType *structure = p->token.kind == NAME ? find_struct(p->token) : NULL;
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
        Module *module = imported_module(p->unit, pattern->name.text);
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

Token parser_named_type(Parser *p) {
    if (equal(p->token.text, "NativeCallback"))
        fail("NativeCallback is currently supported only as a strong local");
    if (equal(p->token.text, "NativeView"))
        fail("NativeView is currently supported only as a strong local");
    TypeArgument *argument = parser_current_type_argument(p);
    if (argument && argument->type == OBJECT)
        fail("object type parameter '%s' requires a weak function parameter or a generic type argument",
             p->token.text);
    Token name = parser_symbol(p);
    if (take(p, ".")) {
        Module *module = imported_module(p->unit, name.text);
        if (!module) {
            locate(name);
            fail("module '%s' is not imported in this file", name.text);
        }
        name = parser_symbol(p);
        name.qualified = module;
    } else {
        name.qualified = selective_module(p->unit, name.text);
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

static StructType *endpoint_type(Type message, int sender, Token use) {
    char *symbol = allocate(48);
    snprintf(symbol, 48, "<%s:%u>", sender ? "Sender" : "Receiver", (unsigned)message);
    StructType *endpoint = intern_struct((Token){NAME, symbol});
    endpoint->name.line = use.line;
    endpoint->name.path = use.path;
    endpoint->defined = endpoint->exported = 1;
    if (!endpoint->endpoint_message) {
        endpoint->endpoint_message = allocate(sizeof(TypeArgument));
        endpoint->endpoint_message->type = message;
    }
    endpoint->sender = sender;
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

static int builtin_handle(Token name) {
    if (is_builtin_net_module(name.qualified)) {
        if (equal(name.text, "TcpListener")) return LIST_TCP_LISTENER;
        if (equal(name.text, "TcpStream")) return LIST_TCP_STREAM;
    }
    if (equal(name.text, "ChildProcess") && is_builtin_process_module(name.qualified))
        return LIST_CHILD_PROCESS;
    if (equal(name.text, "Utf8Decoder") && is_builtin_native_module(name.qualified))
        return LIST_UTF8_DECODER;
    return LIST_NONE;
}

static Token parse_object_type(Parser *p, int *list_type, unsigned depth);

static Type collection_member(Parser *p, Token *name, int *tag, unsigned depth) {
    Type kind = take(p, "weak") ? WEAK : take(p, "embed") ? EMBEDDED : INVALID;
    if (kind) {
        *name = parser_starts_collection(p) ? parse_object_type(p, tag, depth + 1) :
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

static Token parse_object_type(Parser *p, int *list_type, unsigned depth) {
    if (depth > 256)
        fail("collection type nesting limit exceeded");
    *list_type = LIST_NONE;
    Token declaration = p->token;
    if (equal(p->token.text, "Sender") || equal(p->token.text, "Receiver"))
        return parse_endpoint(p)->name;
    if (take(p, "Channel")) {
        Type message = parse_message_type(p);
        Class **tail = &classes;
        while (*tail) {
            if ((*tail)->channel_message == message)
                return (*tail)->name;
            tail = &(*tail)->next;
        }
        char *name = allocate(48);
        snprintf(name, 48, "<Channel:%u>", (unsigned)message);
        Class *channel = allocate(sizeof(*channel));
        channel->name = (Token){NAME, name, declaration.line, declaration.path};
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
        Class **tail = &classes;
        while (*tail) {
            if ((*tail)->task_result == result && (*tail)->isolate == isolate)
                return (*tail)->name;
            tail = &(*tail)->next;
        }
        char *name = allocate(40);
        snprintf(name, 40, "<%s:%u>", isolate ? "Isolate" : "Task", (unsigned)result);
        Class *task = allocate(sizeof(*task));
        task->name = (Token){NAME, name, declaration.line, declaration.path};
        task->task_result = result;
        task->isolate = isolate;
        task->exported = 1;
        *tail = task;
        return task->name;
    }
    if (take(p, "NativeCallback")) {
        *list_type = LIST_NATIVE_CALLBACK;
        return declaration;
    }
    if (take(p, "NativeView")) {
        *list_type = LIST_NATIVE_VIEW;
        return declaration;
    }
    if (take(p, "NativeBuffer")) {
        *list_type = LIST_NATIVE_BUFFER;
        return declaration;
    }
    if (take(p, "NativeResource")) {
        *list_type = LIST_NATIVE_RESOURCE;
        return declaration;
    }
    if (take(p, "Set") || take(p, "Map")) {
        require(p, "<");
        MapType spec = {.declaration = declaration, .value = VOID};
        spec.key = collection_member(p, &spec.key_referent_name, &spec.key_collection, depth);
        if (equal(declaration.text, "Map")) {
            require(p, ",");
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
            return argument->class_type->name;
        }
        Token name = parser_named_type(p);
        *list_type = builtin_handle(name);
        if (*list_type != LIST_NONE)
            return name;
        return parser_generic_suffix(p, name);
    }
    require(p, "<");
    Token element = p->token;
    if (parser_starts_collection(p))
        fail("nested lists require explicit embed or weak");
    int child = LIST_NONE;
    Type member = collection_member(p, &element, &child, depth);
    if (member == WEAK || member == EMBEDDED) {
        *list_type = child ? intern_nested_list(child) + (member == WEAK ? LIST_WEAK : 0) :
                             member == WEAK ? LIST_WEAK : LIST_EMBED;
    } else {
        if (member == VOID)
            fail("list elements cannot have type void");
        *list_type = value_list_type(member);
    }
    require(p, ">");
    return element;
}

Token parser_object_type(Parser *p, int *list_type) {
    return parse_object_type(p, list_type, 0);
}

void parser_check_disabled_collection(Parser *p) {
    unsigned feature;
    const char *message;
    if (p->token.kind != NAME)
        return;
    if (equal(p->token.text, "Set")) {
        feature = VO4_DISABLE_WEAK_SETS;
        message = "weak sets are disabled by compiler option";
    } else if (equal(p->token.text, "Map")) {
        feature = VO4_DISABLE_WEAK_MAP_KEYS;
        message = "weak map keys are disabled by compiler option";
    } else {
        return;
    }
    if (!(vo4_disabled_features & feature))
        return;
    Parser probe = *p;
    advance(&probe);
    if (take(&probe, "<") && equal(probe.token.text, "weak")) {
        locate(p->token);
        fail("%s", message);
    }
    locate(p->token);
}

/* Probe a type's token shape without looking it up. */
int parser_skip_type(Parser *p);

int parser_skip_type_list(Parser *p) {
    if (++p->type_depth > 128)
        fail("generic type nesting limit exceeded");
    int valid;
    do {
        if (!take(p, "weak")) take(p, "embed");
        valid = parser_skip_type(p);
    } while (valid && take(p, ","));
    valid = valid && take(p, ">");
    p->type_depth--;
    return valid;
}

int parser_skip_type(Parser *p) {
    if (p->token.kind != NAME)
        return 0;
    parser_check_disabled_collection(p);
    advance(p);
    if (take(p, ".")) {
        if (p->token.kind != NAME)
            return 0;
        advance(p);
    }
    if (take(p, "<") && !parser_skip_type_list(p))
        return 0;
    take(p, "?");
    return 1;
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

static void reject_owner_argument(Token name) {
    locate(name);
    fail("owner type '%s' cannot be used as a generic type argument", name.text);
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
            argument->unresolved_name = parser_object_type(p, &argument->list_type);
            argument->collection_name = name.text;
        } else if (parser_starts_collection(p) || equal(name.text, "Task") ||
            equal(name.text, "Isolate") || equal(name.text, "Channel") ||
            equal(name.text, "NativeResource") || equal(name.text, "NativeBuffer") ||
            equal(name.text, "NativeCallback") || equal(name.text, "NativeView"))
            reject_owner_argument(name);
        else if (forwarded && forwarded->type == OBJECT) {
            if (forwarded->list_type && !call) reject_owner_argument(name);
            argument->collection_name = forwarded->collection_name;
            argument->type = OBJECT;
            argument->class_type = forwarded->class_type;
            argument->list_type = forwarded->list_type;
            advance(p);
        } else if (parser_current_type(p) || equal(name.text, "Sender") || equal(name.text, "Receiver")) {
            argument->type = parser_type(p);
        } else {
            Token unresolved = parser_named_type(p);
            if (builtin_handle(unresolved) != LIST_NONE)
                reject_owner_argument(unresolved);
            argument->unresolved_name = parser_generic_suffix(p, unresolved);
            if (take(p, "?")) {
                argument->type = parser_nullable_named_struct(argument->unresolved_name);
                argument->unresolved_name = (Token){0};
            }
        }
        if (equal(p->token.text, "?"))
            fail("only value types can be marked nullable");
        if (argument->type == VOID) {
            locate(name);
            fail("generic type arguments must be value or object types");
        }
        if (is_native_pointer(argument->type))
            fail("native pointers cannot be used as generic type arguments");
        *tail = argument;
        tail = &argument->next;
    } while (take(p, ","));
    require(p, ">");
    p->type_depth--;
    return arguments;
}

