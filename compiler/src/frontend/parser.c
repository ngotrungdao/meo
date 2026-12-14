#include "compiler_internal.h"
#include "compiler.h"
#include <errno.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    VALUE_CONSTRAINT, OBJECT_CONSTRAINT, UNMANAGED_CONSTRAINT,
    NUMERIC_CONSTRAINT, INTEGER_CONSTRAINT, HASHABLE_CONSTRAINT
} Constraint;

typedef struct TypeConstraint {
    Constraint constraint;
    Parser bound;
    int named_bound;
    struct TypeConstraint *next, *next_bound;
} TypeConstraint;

struct TypeParameter {
    Token name;
    TypeParameter *next;
    TypeConstraint *constraints;
    int object_constraint;
};

typedef struct PendingConstraint {
    Token use, bound;
    Class *actual, *required;
    struct PendingConstraint *next;
} PendingConstraint;

typedef struct Specialization {
    TypeArgument *arguments;
    Function *function;
    struct Specialization *next;
} Specialization;

typedef struct GenericFunction {
    Token name;
    Parser result, body;
    TypeParameter *parameters;
    TypeParameter *outer_parameters;
    TypeArgument *outer_arguments;
    Specialization *specializations;
    GenericSignature signature;
    int exported;
    struct GenericFunction *next;
} GenericFunction;

typedef struct ClassSpecialization {
    TypeArgument *arguments;
    Class *type;
    struct ClassSpecialization *next;
} ClassSpecialization;

typedef struct GenericClass {
    Token name;
    Parser body;
    TypeParameter *parameters;
    ClassSpecialization *specializations;
    int exported, interface_type, abstract_class;
    struct GenericClass *next;
} GenericClass;

typedef struct GenericStruct {
    Token name;
    Parser body;
    TypeParameter *parameters;
    int exported, callable;
    struct GenericStruct *next;
} GenericStruct;

typedef struct StructSpecialization {
    Token name;
    TypeArgument *arguments;
    StructType *structure;
    struct StructSpecialization *next;
} StructSpecialization;

struct GenericTypeUse {
    Token name;
    TypeArgument *arguments;
    Class *type;
    StructType *structure;
    GenericTypeUse *next;
};

int same_collection_referent(Token left, Token right) {
    if (token_module(left) != token_module(right) || !equal(left.text, right.text))
        return 0;
    if (!left.generic_type || !right.generic_type)
        return left.generic_type == right.generic_type;
    TypeArgument *a = left.generic_type->arguments, *b = right.generic_type->arguments;
    while (a && b) {
        if (a->class_type && b->class_type) {
            if (a->class_type != b->class_type)
                return 0;
        } else if (a->class_type || b->class_type) {
            Class *resolved = a->class_type ? a->class_type : b->class_type;
            Token name = a->class_type ? b->unresolved_name : a->unresolved_name;
            if (!name.text || !same_collection_referent(resolved->name, name))
                return 0;
        } else if (a->unresolved_name.text || b->unresolved_name.text) {
            if (!a->unresolved_name.text || !b->unresolved_name.text ||
                !same_collection_referent(a->unresolved_name, b->unresolved_name))
                return 0;
        } else if (a->type != b->type) {
            return 0;
        }
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

static GenericClass *generic_classes;
static GenericStruct *generic_structs;
static StructSpecialization *struct_specializations;
int generic_type_parts(Type type, Class *class_type, Token *name, TypeArgument **arguments) {
    if (class_type) {
        for (GenericClass *generic = generic_classes; generic; generic = generic->next) {
            for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next) {
                if (entry->type == class_type) {
                    *name = generic->name;
                    *arguments = entry->arguments;
                    return 1;
                }
            }
        }
    } else {
        StructType *structure = struct_for_type(base_value_type(type));
        for (StructSpecialization *entry = struct_specializations; entry; entry = entry->next) {
            if (entry->structure == structure) {
                *name = entry->name;
                *arguments = entry->arguments;
                return 1;
            }
        }
    }
    return 0;
}

static unsigned struct_specialization_count;
static GenericTypeUse *type_uses;
static GenericTypeUse **type_use_tail, **next_type_use;
static unsigned class_specialization_count;
static GenericFunction *generics;
static Token parse_generic_suffix(Parser *p, Token name);
static Expression *generic_calls;
static Expression **generic_call_tail, **next_generic_call;
static unsigned specialization_count;
static unsigned lambda_count;
static PendingConstraint *pending_constraints;
static TypeConstraint *bound_declarations;
static int starts_generic(Parser *p);
static Function *parse_generic(Parser *p, int exported, Class *owner, StructType *structure,
                               int static_method, int protected_member);
static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int function_constraints);

void reset_generics(void) {
    generics = NULL;
    generic_classes = NULL;
    generic_structs = NULL;
    struct_specializations = NULL;
    struct_specialization_count = 0;
    type_uses = NULL;
    next_type_use = type_use_tail = &type_uses;
    class_specialization_count = 0;
    generic_calls = NULL;
    next_generic_call = generic_call_tail = &generic_calls;
    specialization_count = 0;
    pending_constraints = NULL;
    bound_declarations = NULL;
}

static GenericStruct *find_generic_struct(Token name);
static GenericClass *find_generic_class(Token name);
static void parse_try(Parser *p, Statement *node, int depth);
static void parse_function_body(Parser *p, Function *function, int abstract_method);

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

static unsigned inference_parameter_index(Parser *p) {
    unsigned index = type_parameter_index(p);
    if (p->generic_signature_probe && index > p->generic_inference_count)
        return 0;
    return index;
}

static TypeArgument *current_type_argument(Parser *p) {
    unsigned index = type_parameter_index(p);
    if (!index)
        return NULL;
    TypeArgument *argument = p->type_arguments;
    while (--index)
        argument = argument->next;
    return argument;
}

static Type current_type(Parser *p) {
    TypeArgument *argument = current_type_argument(p);
    if (argument)
        return argument->type == OBJECT ? INVALID : argument->type;
    Type type = type_of(p->token.text);
    if (type)
        return type;
    StructType *structure = p->token.kind == NAME ? find_struct(p->token) : NULL;
    return structure && (structure->enum_type || structure->callable_type) ? structure->type : 0;
}

static int take(Parser *p, const char *text) {
    if (!equal(p->token.text, text))
        return 0;
    advance(p);
    return 1;
}

static void require(Parser *p, const char *text) {
    if (!take(p, text))
        fail("expected '%s', got '%s'", text, p->token.text);
}

static TypePattern *parse_type_pattern(Parser *p, int object_qualifier) {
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
        pattern->owner_argument = current_type_argument(p);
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
            *tail = parse_type_pattern(p, allow_qualifier);
            tail = &(*tail)->next;
            argument++;
        } while (take(p, ","));
        require(p, ">");
        p->type_depth--;
    }
    pattern->nullable = take(p, "?");
    return pattern;
}

static int reserved_name(const char *name) {
    return type_of(name) || equal(name, "x") ||
        equal(name, "return") || equal(name, "true") || equal(name, "false") ||
        equal(name, "null") || equal(name, "if") || equal(name, "else") ||
        equal(name, "while") || equal(name, "for") || equal(name, "in") ||
        equal(name, "break") || equal(name, "continue") ||
        equal(name, "class") || equal(name, "new") || equal(name, "List") || equal(name, "NativeBuffer") ||
        equal(name, "NativeResource") || equal(name, "nativeresource") ||
        equal(name, "nativebuffer") || equal(name, "c_int") || equal(name, "c_size_t") ||
        equal(name, "Map") || equal(name, "Set") ||
        equal(name, "this") || equal(name, "constructor") || equal(name, "extends") ||
        equal(name, "super") || equal(name, "protected") || equal(name, "virtual") ||
        equal(name, "override") || equal(name, "abstract") || equal(name, "interface") ||
        equal(name, "implements") || equal(name, "struct") || equal(name, "required") ||
        equal(name, "module") || equal(name, "import") || equal(name, "public") || equal(name, "as") ||
        equal(name, "enum") || equal(name, "flags") || equal(name, "switch") || equal(name, "case") ||
        equal(name, "default") || equal(name, "static") || equal(name, "is") ||
        equal(name, "extern") || equal(name, "unsafe");
}

int vo4_valid_module_name(const char *name) {
    const unsigned char *p = (const unsigned char *)name;
    if (!*p || !valid_utf8(p) || !(*p == '_' || isalpha(*p) || *p >= 128))
        return 0;
    for (p++; *p; p++)
        if (!(*p == '_' || isalpha(*p) || isdigit(*p) || *p >= 128))
            return 0;
    return !reserved_name(name);
}

static Token parse_name(Parser *p, int primitive) {
    Token token = p->token;
    const char *name = token.text;
    if (token.kind != NAME || reserved_name(name))
        fail("expected an identifier, got '%s'", name);
    if (primitive) {
        if (*name == '_')
            name++;
        if (strncmp(name, "v_", 2) || !name[2])
            fail("value name '%s' requires v_ or _v_", token.text);
    }
    advance(p);
    return token;
}

static Token parse_named_type(Parser *p) {
    TypeArgument *argument = current_type_argument(p);
    if (argument && argument->type == OBJECT)
        fail("object type parameter '%s' requires a weak function parameter or a generic type argument",
             p->token.text);
    Token name = parse_name(p, 0);
    if (take(p, ".")) {
        Module *module = imported_module(p->unit, name.text);
        if (!module) {
            locate(name);
            fail("module '%s' is not imported in this file", name.text);
        }
        name = parse_name(p, 0);
        name.qualified = module;
    } else {
        name.qualified = selective_module(p->unit, name.text);
    }
    return name;
}

static Type nullable_named_struct(Token name) {
    if ((!name.generic_type && find_class(name)) || generic_class_export(name) >= 0)
        fail("only value types can be marked nullable");
    Type type = nullable_type(intern_struct(name)->type);
    if (!type)
        fail("only value types can be marked nullable");
    return type;
}

static Type parse_type(Parser *p) {
    Type type = current_type(p);
    if (type) {
        advance(p);
    } else {
        Token name = parse_named_type(p);
        name = parse_generic_suffix(p, name);
        type = p->generic_signature_probe && name.generic_type ? INTEGER : intern_struct(name)->type;
    }
    if (take(p, "?")) {
        if (type == NATIVE_PTR)
            fail("NativePtr is already nullable");
        type = nullable_type(type);
        if (!type)
            fail("only value types can be marked nullable");
    }
    return type;
}

static Token parse_collection_referent(Parser *p) {
    TypeArgument *argument = current_type_argument(p);
    if (!argument) {
        Token name = parse_named_type(p);
        return parse_generic_suffix(p, name);
    }
    if (argument->type != OBJECT || !argument->class_type)
        fail("collection object type must be a class");
    Token name = argument->unresolved_name.text ? argument->unresolved_name : argument->class_type->name;
    if (!argument->unresolved_name.text && argument->class_type->generic_instance) {
        for (GenericClass *generic = generic_classes; generic; generic = generic->next) {
            for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next) {
                if (entry->type == argument->class_type) {
                    GenericTypeUse *use = allocate(sizeof(*use));
                    *use = (GenericTypeUse){.name = generic->name, .arguments = entry->arguments,
                                            .type = argument->class_type};
                    name = generic->name;
                    name.generic_type = use;
                }
            }
        }
    }
    advance(p);
    return name;
}

static Token parse_weak_result(Parser *p, Class **class_type) {
    TypeArgument *argument = current_type_argument(p);
    if (argument && argument->type == OBJECT) {
        *class_type = argument->class_type;
        if (!argument->class_type && p->generic_signature_probe) {
            Token name = p->token;
            advance(p);
            return name;
        }
    }
    return parse_collection_referent(p);
}

static Token parse_object_type(Parser *p, int *list_type) {
    *list_type = LIST_NONE;
    Token declaration = p->token;
    if (take(p, "NativeBuffer")) {
        *list_type = LIST_NATIVE_BUFFER;
        return declaration;
    }
    if (take(p, "NativeResource")) {
        *list_type = LIST_NATIVE_RESOURCE;
        return declaration;
    }
    if (take(p, "Set")) {
        require(p, "<");
        Token referent = {0};
        Type key;
        if (take(p, "weak")) {
            referent = parse_collection_referent(p);
            key = WEAK;
        } else if (take(p, "embed")) {
            referent = parse_collection_referent(p);
            key = EMBEDDED;
        } else {
            key = parse_type(p);
        }
        if (key == NATIVE_PTR)
            fail("native pointers cannot be stored in collections");
        require(p, ">");
        *list_type = intern_map_type(declaration, key, VOID, referent, (Token){0});
        return declaration;
    }
    if (take(p, "Map")) {
        require(p, "<");
        Token key_referent = {0}, referent = {0};
        Type key;
        if (take(p, "weak")) {
            key_referent = parse_collection_referent(p);
            key = WEAK;
        } else if (take(p, "embed")) {
            key_referent = parse_collection_referent(p);
            key = EMBEDDED;
        } else {
            key = parse_type(p);
        }
        require(p, ",");
        Type value;
        if (take(p, "weak")) {
            referent = parse_collection_referent(p);
            value = WEAK;
        } else if (take(p, "embed")) {
            referent = parse_collection_referent(p);
            value = EMBEDDED;
        } else {
            value = parse_type(p);
        }
        if (key == NATIVE_PTR || value == NATIVE_PTR)
            fail("native pointers cannot be stored in collections");
        require(p, ">");
        if (value == VOID)
            fail("map values cannot have type void");
        *list_type = intern_map_type(declaration, key, value, key_referent, referent);
        return declaration;
    }
    if (!take(p, "List")) {
        TypeArgument *argument = current_type_argument(p);
        if (p->generic_class_body && argument && argument->type == OBJECT) {
            advance(p);
            return argument->class_type->name;
        }
        Token name = parse_named_type(p);
        if (equal(name.text, "ChildProcess") && is_builtin_process_module(name.qualified))
            *list_type = LIST_CHILD_PROCESS;
        if (equal(name.text, "Utf8Decoder") && is_builtin_native_module(name.qualified))
            *list_type = LIST_UTF8_DECODER;
        return parse_generic_suffix(p, name);
    }
    require(p, "<");
    Token element = p->token;
    if (take(p, "embed")) {
        *list_type = LIST_EMBED;
        element = parse_collection_referent(p);
    } else if (take(p, "weak")) {
        *list_type = LIST_WEAK;
        element = parse_collection_referent(p);
    } else {
        Type value_type = parse_type(p);
        if (value_type == NATIVE_PTR)
            fail("native pointers cannot be stored in collections");
        if (value_type == VOID)
            fail("list elements cannot have type void");
        *list_type = value_list_type(value_type);
    }
    require(p, ">");
    return element;
}

/* Remove the leading label and its colon from the positional parse.
   Division has the highest binary precedence and is left associative. */
static Expression *named_argument_value(Expression *expression) {
    if (equal(expression->token.text, ":") && expression->left->kind == VARIABLE)
        return expression->right;
    Expression *value = allocate(sizeof(*value));
    *value = *expression;
    value->left = named_argument_value(expression->left);
    return value;
}

static void parse_arguments(Parser *p, Expression *call, int depth) {
    Expression **tail = &call->arguments;
    if (!take(p, ")")) {
        for (;;) {
            Parser named = *p;
            const char *label = NULL;
            if (named.token.kind == NAME) {
                const char *name = named.token.text;
                advance(&named);
                if (equal(named.token.text, ":"))
                    label = name;
                locate(p->token);
            }
            *tail = parse_expression(p, 1, depth + 1);
            if (label) {
                (*tail)->argument_label = label;
                (*tail)->named_value = named_argument_value(*tail);
            }
            tail = &(*tail)->next;
            if (take(p, ")"))
                break;
            require(p, ",");
            if (take(p, ")"))
                break;
        }
    }
}

static void check_disabled_collection(Parser *p) {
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
static int skip_type(Parser *p);

static int skip_type_list(Parser *p) {
    if (++p->type_depth > 128)
        fail("generic type nesting limit exceeded");
    int valid;
    do {
        valid = skip_type(p);
    } while (valid && take(p, ","));
    valid = valid && take(p, ">");
    p->type_depth--;
    return valid;
}

static int skip_type(Parser *p) {
    if (p->token.kind != NAME)
        return 0;
    check_disabled_collection(p);
    advance(p);
    if (take(p, ".")) {
        if (p->token.kind != NAME)
            return 0;
        advance(p);
    }
    if (take(p, "<") && !skip_type_list(p))
        return 0;
    take(p, "?");
    return 1;
}

static int starts_type_arguments(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "<"))
        return 0;
    int result = skip_type_list(&probe) && equal(probe.token.text, "(");
    locate(p->token);
    return result;
}

static int starts_bound_method_type_arguments(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "<") || !skip_type_list(&probe))
        return 0;
    int result = equal(probe.token.text, ";") || equal(probe.token.text, ",") ||
                 equal(probe.token.text, ")") || equal(probe.token.text, "]");
    locate(p->token);
    return result;
}

static int starts_generic_type_receiver(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "<"))
        return 0;
    int result = skip_type_list(&probe) && equal(probe.token.text, ".");
    locate(p->token);
    return result;
}

static TypeArgument *parse_type_list(Parser *p) {
    TypeArgument *arguments = NULL;
    TypeArgument **tail = &arguments;
    require(p, "<");
    if (++p->type_depth > 128)
        fail("generic type nesting limit exceeded");
    do {
        Token name = p->token;
        TypeArgument *argument = allocate(sizeof(*argument));
        TypeArgument *forwarded = current_type_argument(p);
        if (forwarded && forwarded->type == OBJECT) {
            argument->type = OBJECT;
            argument->class_type = forwarded->class_type;
            advance(p);
        } else if (current_type(p)) {
            argument->type = parse_type(p);
        } else {
            Token unresolved = parse_named_type(p);
            argument->unresolved_name = parse_generic_suffix(p, unresolved);
            if (take(p, "?")) {
                argument->type = nullable_named_struct(argument->unresolved_name);
                argument->unresolved_name = (Token){0};
            }
        }
        if (equal(p->token.text, "?"))
            fail("only value types can be marked nullable");
        if (argument->type == VOID) {
            locate(name);
            fail("generic type arguments must be value or object types");
        }
        if (argument->type == NATIVE_PTR)
            fail("native pointers cannot be used as generic type arguments");
        *tail = argument;
        tail = &argument->next;
    } while (take(p, ","));
    require(p, ">");
    p->type_depth--;
    return arguments;
}

static Token register_generic_type(Token name, TypeArgument *arguments) {
    GenericTypeUse *use = allocate(sizeof(*use));
    use->name = name;
    use->arguments = arguments;
    *type_use_tail = use;
    type_use_tail = &use->next;
    name.generic_type = use;
    return name;
}

static Token parse_generic_suffix(Parser *p, Token name) {
    if (!equal(p->token.text, "<"))
        return name;
    TypeArgument *arguments = parse_type_list(p);
    if (p->generic_signature_probe) {
        /* A signature pattern does not instantiate a type using dummy arguments. */
        name.generic_type = allocate(sizeof(*name.generic_type));
        return name;
    }
    return register_generic_type(name, arguments);
}

static void parse_type_arguments(Parser *p, Expression *call) {
    call->type_arguments = parse_type_list(p);
    if (!p->generic_signature_probe) {
        *generic_call_tail = call;
        generic_call_tail = &call->next_generic_call;
    }
}

static void parse_interpolations(Parser *p, Expression *expression) {
    const char *cursor = expression->token.text + 1;
    const char *end = cursor + strlen(cursor) - 1;
    Expression **tail = &expression->arguments;
    while (cursor < end) {
        if (*cursor == '\\' && cursor + 1 < end) {
            cursor += 2;
        } else if (cursor[0] == '$' && cursor[1] == '{') {
            Parser embedded = *p;
            if (++embedded.interpolation_depth > 256)
                fail("interpolation nesting limit exceeded");
            embedded.rest = cursor + 2;
            embedded.line = expression->token.line;
            advance(&embedded);
            *tail = parse_expression(&embedded, 1, 0);
            if (!equal(embedded.token.text, "}"))
                fail("expected '}' after template expression");
            (*tail)->interpolation_end = embedded.rest;
            tail = &(*tail)->next;
            cursor = embedded.rest;
        } else {
            cursor++;
        }
    }
    locate(p->token);
}

static int starts_struct_pattern(Parser *p) {
    if (p->token.kind != NAME)
        return 0;
    Parser lookahead = *p;
    Token name = lookahead.token;
    advance(&lookahead);
    if (take(&lookahead, ".")) {
        Module *module = imported_module(p->unit, name.text);
        if (!module || lookahead.token.kind != NAME)
            return 0;
        name = lookahead.token;
        name.qualified = module;
        advance(&lookahead);
    }
    StructType *structure = find_struct(name);
    return structure && !structure->enum_type && equal(lookahead.token.text, "(");
}

static SwitchPattern *parse_switch_pattern_depth(Parser *p, unsigned depth) {
    if (depth > 256)
        fail("switch pattern nesting limit exceeded");
    SwitchPattern *pattern = allocate(sizeof(*pattern));
    if (take(p, "null")) {
        pattern->kind = SWITCH_NULL;
    } else if (take(p, "is")) {
        pattern->kind = SWITCH_TYPE;
        pattern->type_name = parse_named_type(p);
        if (!equal(p->token.text, ":") && !equal(p->token.text, "=>")) {
            pattern->binding = parse_name(p, 0);
            if (strncmp(pattern->binding.text, "w_", 2) ||
                !pattern->binding.text[2]) {
                locate(pattern->binding);
                fail("object pattern binding '%s' requires a w_ name",
                     pattern->binding.text);
            }
        }
    } else if (starts_struct_pattern(p)) {
        pattern->kind = SWITCH_STRUCT;
        pattern->type_name = parse_named_type(p);
        require(p, "(");
        SwitchBinding **tail = &pattern->bindings;
        if (!take(p, ")")) {
            do {
                SwitchBinding *binding = allocate(sizeof(*binding));
                if (starts_struct_pattern(p)) {
                    binding->nested = parse_switch_pattern_depth(p, depth + 1);
                } else {
                    binding->name = parse_name(p, 0);
                    if (strcmp(binding->name.text, "_") &&
                        (strncmp(binding->name.text, "v_", 2) ||
                         !binding->name.text[2])) {
                        locate(binding->name);
                        fail("struct pattern binding '%s' requires a v_ name or '_'",
                             binding->name.text);
                    }
                }
                *tail = binding;
                tail = &binding->next;
            } while (take(p, ","));
            require(p, ")");
        }
    } else {
        pattern->kind = SWITCH_CONSTANT;
        pattern->constant = parse_expression(p, 11, 0);
    }
    return pattern;
}

static SwitchPattern *parse_switch_pattern(Parser *p) {
    return parse_switch_pattern_depth(p, 0);
}

static Statement *parse_statement(Parser *p, int depth);

static SwitchArm *parse_switch_arms(Parser *p, int expression, int depth) {
    SwitchArm *arms = NULL;
    SwitchArm **tail = &arms;
    require(p, "{");
    while (!take(p, "}")) {
        SwitchArm *arm = allocate(sizeof(*arm));
        if (take(p, "case")) {
            arm->pattern = parse_switch_pattern(p);
        } else if (take(p, "default")) {
            arm->pattern = allocate(sizeof(*arm->pattern));
            arm->pattern->kind = SWITCH_DEFAULT;
        } else {
            fail("expected 'case', 'default', or '}' in switch");
        }
        if (expression) {
            require(p, "=>");
            arm->result = parse_expression(p, 1, depth + 1);
            if (!take(p, ",") && !equal(p->token.text, "}"))
                fail("expected ',' or '}' after switch expression arm");
        } else {
            require(p, ":");
            Statement **statement = &arm->body;
            while (!equal(p->token.text, "}") && !equal(p->token.text, "case") &&
                   !equal(p->token.text, "default")) {
                *statement = parse_statement(p, depth + 1);
                statement = &(*statement)->next;
            }
        }
        *tail = arm;
        tail = &arm->next;
    }
    return arms;
}

static int precedence(const char *operator) {
    if (equal(operator, "??"))
        return 1;
    if (equal(operator, "||"))
        return 2;
    if (equal(operator, "&&"))
        return 3;
    if (equal(operator, "|"))
        return 4;
    if (equal(operator, "^"))
        return 5;
    if (equal(operator, "&"))
        return 6;
    if (equal(operator, "==") || equal(operator, "!="))
        return 7;
    if (operator[0] == '<' || operator[0] == '>' || equal(operator, "as") ||
        equal(operator, "is"))
        return 8;
    if (equal(operator, "+") || equal(operator, "-"))
        return 9;
    if (equal(operator, "x") || equal(operator, ":") || equal(operator, "%"))
        return 10;
    return 0;
}

static int starts_lambda(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "("))
        return 0;
    if (!take(&probe, ")")) {
        for (;;) {
            if (!skip_type(&probe) || probe.token.kind != NAME)
                return 0;
            advance(&probe);
            if (take(&probe, ")"))
                break;
            if (!take(&probe, ","))
                return 0;
        }
    }
    locate(p->token);
    return equal(probe.token.text, "{");
}

static Function *parse_lambda(Parser *p) {
    Function *function = allocate(sizeof(*function));
    Token name = p->token;
    char *symbol = allocate(32);
    snprintf(symbol, 32, "__vo_lambda_%u", ++lambda_count);
    name.kind = NAME;
    name.text = symbol;
    function->name = name;
    function->type = INVALID;
    unsigned unsafe_depth = p->unsafe_depth;
    p->unsafe_depth = 0;
    parse_function_body(p, function, 0);
    p->unsafe_depth = unsafe_depth;
    return function;
}

Expression *parse_expression(Parser *p, int minimum, int depth) {
    Expression *expression = allocate(sizeof(*expression));
    if (depth > 256)
        fail("expression nesting limit exceeded");
    expression->token = p->token;
    if (take(p, "-") || take(p, "~")) {
        expression->kind = NEGATE;
        expression->left = parse_expression(p, 11, depth + 1);
    } else if (take(p, "switch")) {
        expression->kind = SWITCH_EXPRESSION;
        require(p, "(");
        expression->left = parse_expression(p, 1, depth + 1);
        require(p, ")");
        expression->switch_arms = parse_switch_arms(p, 1, depth);
    } else if (take(p, "new")) {
        expression->kind = NEW_OBJECT;
        expression->token = parse_object_type(p, &expression->list_type);
        require(p, "(");
        parse_arguments(p, expression, depth);
    } else if (starts_lambda(p)) {
        expression->kind = LAMBDA;
        expression->lambda = parse_lambda(p);
    } else if (take(p, "(")) {
        expression = parse_expression(p, 1, depth + 1);
        require(p, ")");
    } else if (p->token.kind == NUMBER || p->token.kind == STRING ||
               p->token.kind == TEMPLATE || equal(p->token.text, "true") ||
               equal(p->token.text, "false") || equal(p->token.text, "null")) {
        expression->kind = LITERAL;
        if (expression->token.kind == TEMPLATE)
            parse_interpolations(p, expression);
        advance(p);
    } else {
        int adjacent_type_arguments = p->rest[0] == '<';
        if (!take(p, "this")) {
            expression->token = parse_name(p, 0);
            expression->token.qualified = selective_module(p->unit, expression->token.text);
        }
        expression->kind = VARIABLE;
        if (adjacent_type_arguments && starts_generic_type_receiver(p))
            expression->token = parse_generic_suffix(p, expression->token);
        else if (adjacent_type_arguments && starts_type_arguments(p))
            parse_type_arguments(p, expression);
        if (take(p, "(")) {
            Expression *callee = expression;
            expression = allocate(sizeof(*expression));
            expression->kind = CALL;
            expression->unsafe_context = p->unsafe_depth != 0;
            expression->token = callee->token;
            expression->token.qualified = selective_module(p->unit, expression->token.text);
            expression->left = callee;
            parse_arguments(p, expression, depth);
        }
    }
    for (int operators = 0;;) {
        for (int count = 0; equal(p->token.text, ".") || equal(p->token.text, "?.") ||
                            equal(p->token.text, "["); count++) {
            Expression *field = allocate(sizeof(*field));
            if (count == 256)
                fail("field access nesting limit exceeded");
            Parser optional_call = *p;
            int is_optional_call = 0;
            if (equal(p->token.text, "?."))
                advance(&optional_call);
            is_optional_call = equal(optional_call.token.text, "(");
            if (is_optional_call && equal(p->token.text, "?.")) {
                advance(p);
                require(p, "(");
                field->kind = CALL;
                field->unsafe_context = p->unsafe_depth != 0;
                field->token = expression->token;
                field->left = expression;
                field->weak_access = 1;
                parse_arguments(p, field, depth);
                expression = field;
                continue;
            }
            field->kind = FIELD;
            field->left = expression;
            field->token = p->token;
            field->weak_access = take(p, "?.");
            if (take(p, "[")) {
                field->kind = INDEX;
                field->right = parse_expression(p, 1, depth + 1);
                require(p, "]");
            } else {
                if (!field->weak_access)
                    require(p, ".");
                int adjacent_type_arguments = p->rest[0] == '<';
                field->token = parse_name(p, 0);
                Module *module = NULL;
                if (!field->weak_access && expression->kind == VARIABLE)
                    module = imported_module(expression->token.unit, expression->token.text);
                if (adjacent_type_arguments && module && starts_generic_type_receiver(p)) {
                    field->kind = VARIABLE;
                    field->token.qualified = module;
                    field->left = NULL;
                    field->token = parse_generic_suffix(p, field->token);
                    expression = field;
                    continue;
                }
                if (adjacent_type_arguments &&
                    (starts_type_arguments(p) || (!module && starts_bound_method_type_arguments(p)))) {
                    if (module)
                        parse_type_arguments(p, field);
                    else
                        field->type_arguments = parse_type_list(p);
                }
                if (take(p, "(")) {
                    field->kind = module ? CALL : METHOD;
                    field->unsafe_context = p->unsafe_depth != 0;
                    if (module) {
                        field->token.qualified = module;
                        field->left = NULL;
                    } else if (equal(field->token.text, "copyUtf8Z") || equal(field->token.text, "writeUtf8")) {
                        Token builtin = field->token;
                        builtin.text = "native";
                        module_builtin(builtin);
                    }
                    parse_arguments(p, field, depth);
                } else if (module && !field->type_arguments && equal(p->token.text, ".")) {
                    field->kind = VARIABLE;
                    field->token.qualified = module;
                    field->left = NULL;
                } else if (field->type_arguments && module) {
                    fail("type arguments require a call");
                }
            }
            expression = field;
        }
        if (precedence(p->token.text) < minimum)
            break;
        if (operators++ == 256)
            fail("expression chain limit exceeded");
        Expression *binary;
        int level = precedence(p->token.text);
        binary = allocate(sizeof(*binary));
        binary->left = expression;
        int cast = equal(p->token.text, "as");
        int type_test = equal(p->token.text, "is");
        binary->kind = cast ? CAST : type_test ? TYPE_TEST : BINARY;
        binary->token = p->token;
        advance(p);
        if (cast || type_test) {
            Token location = binary->token;
            if (cast)
                binary->cast_nullable = take(p, "?");
            TypeArgument *argument = current_type_argument(p);
            if (argument && argument->type == OBJECT && argument->class_type) {
                binary->token = argument->class_type->name;
                advance(p);
            } else {
                binary->token = parse_object_type(p, &binary->list_type);
                if (binary->list_type)
                    fail("%s target must be a class or interface", cast ? "cast" : "type test");
            }
            binary->token.path = location.path;
            binary->token.line = location.line;
        } else {
            binary->right = parse_expression(p, level + !equal(binary->token.text, "??"), depth + 1);
        }
        expression = binary;
    }
    return expression;
}

static Statement *parse_block(Parser *p, int depth);

static int starts_owner(Parser *p) {
    Parser lookahead = *p;
    if (p->token.kind != NAME)
        return 0;
    if (equal(p->token.text, "List") || equal(p->token.text, "Map") || equal(p->token.text, "Set"))
        return 1;
    advance(&lookahead);
    if (take(&lookahead, ".")) {
        if (lookahead.token.kind != NAME) {
            locate(p->token);
            return 0;
        }
        advance(&lookahead);
    }
    int valid = !take(&lookahead, "<") || skip_type_list(&lookahead);
    take(&lookahead, "?");
    locate(p->token);
    return valid && lookahead.token.kind == NAME;
}

static int has_prefix(const char *name, char prefix) {
    if (*name == '_')
        name++;
    return name[0] == prefix && name[1] == '_' && name[2];
}

static void parse_binding(Parser *p, Binding *binding, int allow_embedded) {
    TypeArgument *argument = current_type_argument(p);
    if (argument && argument->type == OBJECT) {
        Token type_name = p->token;
        advance(p);
        Token name = parse_name(p, 0);
        int field = allow_embedded && p->generic_class_body;
        int embedded = field && has_prefix(name.text, 'e');
        if (!embedded && !has_prefix(name.text, 'w')) {
            locate(name);
            fail(field ? "object type parameter '%s' requires a w_ or e_ field" :
                        "object type parameter '%s' requires a w_ or _w_ parameter",
                 type_name.text);
        }
        binding->type = embedded ? EMBEDDED : WEAK;
        binding->name = name.text;
        binding->class_type = argument->class_type;
    } else if (current_type(p)) {
        binding->type = parse_type(p);
        StructType *structure = struct_for_type(binding->type);
        if (structure && structure->callable_type) {
            binding->name = parse_name(p, 0).text;
            if (allow_embedded && has_prefix(binding->name, 'e')) {
                binding->type = EMBEDDED;
                binding->callable_signature = structure;
            } else if (!has_prefix(binding->name, 'v')) {
                fail("callable binding '%s' requires a v_ parameter/value or e_ embedded field",
                     binding->name);
            }
        } else {
            binding->name = parse_name(p, 1).text;
        }
    } else {
        binding->type = WEAK;
        binding->class_name = parse_object_type(p, &binding->list_type);
        int optional = take(p, "?");
        if (binding->list_type == LIST_NATIVE_BUFFER)
            fail("NativeBuffer is currently supported only as a strong local");
        if (binding->list_type == LIST_NATIVE_RESOURCE)
            fail("NativeResource is currently supported only as a strong local");
        if (binding->list_type == LIST_CHILD_PROCESS)
            fail("ChildProcess is currently supported only as a strong local");
        if (binding->list_type == LIST_UTF8_DECODER)
            fail("Utf8Decoder is currently supported only as a strong local");
        binding->name = parse_name(p, 0).text;
        if (!binding->list_type && has_prefix(binding->name, 'v')) {
            binding->type = p->generic_signature_probe && binding->class_name.generic_type ?
                            INTEGER : intern_struct(binding->class_name)->type;
            if (optional)
                binding->type = p->generic_signature_probe && binding->class_name.generic_type ?
                                nullable_type(INTEGER) : nullable_named_struct(binding->class_name);
        }
        else if (optional)
            fail("only value types can be marked nullable");
        else if (allow_embedded && has_prefix(binding->name, 'e'))
            binding->type = EMBEDDED;
        else if (!has_prefix(binding->name, 'w'))
            fail("object %s '%s' requires %s", allow_embedded ? "field" : "parameter",
                 binding->name, allow_embedded ? "w_ or e_" : "w_");
    }
}

static void parse_object_local(Parser *p, Statement *node) {
    const char *name;
    node->kind = OWN;
    node->class_name = parse_object_type(p, &node->list_type);
    int optional = take(p, "?");
    node->token = parse_name(p, 0);
    name = node->token.text;
    if (node->list_type == LIST_NATIVE_BUFFER && !has_prefix(name, 's'))
        fail("NativeBuffer is currently supported only as a strong local");
    if (node->list_type == LIST_NATIVE_RESOURCE && !has_prefix(name, 's'))
        fail("NativeResource is currently supported only as a strong local");
    if (node->list_type == LIST_CHILD_PROCESS && !has_prefix(name, 's'))
        fail("ChildProcess is currently supported only as a strong local");
    if (node->list_type == LIST_UTF8_DECODER && !has_prefix(name, 's'))
        fail("Utf8Decoder is currently supported only as a strong local");
    if (!node->list_type && has_prefix(name, 'v')) {
        node->kind = DECLARE;
        node->type = intern_struct(node->class_name)->type;
        if (optional)
            node->type = nullable_named_struct(node->class_name);
        if (take(p, "="))
            node->value = parse_expression(p, 1, 0);
        return;
    }
    if (optional)
        fail("only value types can be marked nullable");
    if (has_prefix(name, 'w')) {
        node->kind = OBSERVE;
        if (take(p, "="))
            node->value = parse_expression(p, 1, 0);
        return;
    }
    if (!has_prefix(name, 's'))
        fail("object local '%s' requires s_ or w_", name);
    require(p, "=");
    if (node->class_name.generic_type && starts_lambda(p)) {
        node->type = intern_struct(node->class_name)->type;
        node->value = parse_expression(p, 1, 0);
        return;
    }
    require(p, "new");
    node->constructor = parse_object_type(p, &node->list_constructor);
    require(p, "(");
    node->value = allocate(sizeof(*node->value));
    parse_arguments(p, node->value, 0);
}

static void parse_control(Parser *p, Statement *node, int depth) {
    if (depth > 256)
        fail("control-flow nesting limit exceeded");
    node->kind = take(p, "if") ? IF : WHILE;
    if (node->kind == WHILE)
        require(p, "while");
    require(p, "(");
    node->value = parse_expression(p, 1, 0);
    require(p, ")");
    node->body = parse_block(p, depth + 1);
    if (node->kind == IF && take(p, "else")) {
        if (equal(p->token.text, "if")) {
            node->alternative = allocate(sizeof(*node->alternative));
            node->alternative->token = p->token;
            parse_control(p, node->alternative, depth + 1);
        } else {
            node->alternative = parse_block(p, depth + 1);
        }
    }
}

static void parse_iteration_binding(Parser *p, Token *name, Type *type, Token *class_name) {
    Type item_type = current_type(p);
    Token type_name = p->token;
    if (item_type)
        advance(p);
    else {
        Token named = parse_named_type(p);
        type_name = parse_generic_suffix(p, named);
    }
    int optional = take(p, "?");
    *name = parse_name(p, 0);
    if (has_prefix(name->text, 'v')) {
        *type = item_type ? item_type : intern_struct(type_name)->type;
        if (optional && !(*type = nullable_type(*type)))
            fail("only value types can be marked nullable");
    } else {
        if (item_type || optional || !has_prefix(name->text, 'w'))
            fail("for-in element requires a matching v_ or w_ binding");
        *class_name = type_name;
    }
}

static void parse_switch_statement(Parser *p, Statement *node, int depth) {
    if (depth > 256)
        fail("switch nesting limit exceeded");
    node->kind = SWITCH;
    require(p, "(");
    node->value = parse_expression(p, 1, 0);
    require(p, ")");
    node->switch_arms = parse_switch_arms(p, 0, depth);
}

static Statement *parse_statement(Parser *p, int depth) {
    Statement *node = allocate(sizeof(*node));
    node->token = p->token;
    if (take(p, "unsafe")) {
        node->kind = BLOCK;
        node->unsafe_block = 1;
        p->unsafe_depth++;
        node->body = parse_block(p, depth + 1);
        p->unsafe_depth--;
    } else if (equal(p->token.text, "{")) {
        node->kind = BLOCK;
        node->body = parse_block(p, depth + 1);
    } else if (take(p, "try")) {
        parse_try(p, node, depth);
    } else if (take(p, "switch")) {
        parse_switch_statement(p, node, depth);
    } else if (take(p, "throw")) {
        node->kind = THROW;
        node->value = parse_expression(p, 1, 0);
    } else if (take(p, "rethrow")) {
        node->kind = RETHROW;
    } else if (equal(p->token.text, "if") || equal(p->token.text, "while")) {
        parse_control(p, node, depth);
    } else if (take(p, "for")) {
        node->kind = FOR_IN;
        require(p, "(");
        parse_iteration_binding(p, &node->token, &node->type, &node->class_name);
        if (take(p, ","))
            parse_iteration_binding(p, &node->iteration_value, &node->iteration_type,
                                    &node->iteration_class);
        require(p, "in");
        node->value = parse_expression(p, 1, 0);
        require(p, ")");
        node->body = parse_block(p, depth + 1);
    } else if (take(p, "super")) {
        node->kind = SUPER;
        node->value = allocate(sizeof(*node->value));
        require(p, "(");
        parse_arguments(p, node->value, 0);
    } else if (take(p, "break")) {
        node->kind = BREAK;
    } else if (take(p, "continue")) {
        node->kind = CONTINUE;
    } else if (current_type(p)) {
        Parser lookahead = *p;
        StructType *declared_enum = struct_for_type(current_type(p));
        advance(&lookahead);
        if (declared_enum && declared_enum->enum_type &&
            equal(lookahead.token.text, ".")) {
            node->kind = INVOKE;
            node->value = parse_expression(p, 1, 0);
        } else {
            node->type = parse_type(p);
            StructType *declared = struct_for_type(node->type);
            if (declared && declared->callable_type) {
                node->token = parse_name(p, 0);
                if (has_prefix(node->token.text, 's'))
                    node->kind = OWN;
                else if (has_prefix(node->token.text, 'v') ||
                         has_prefix(node->token.text, 'w'))
                    node->kind = DECLARE;
                else
                    fail("callable local '%s' requires s_, v_, or w_ ownership",
                         node->token.text);
                if (take(p, "="))
                    node->value = parse_expression(p, 1, 0);
                if (node->kind == OWN && !node->value)
                    fail("strong callable local '%s' requires a closure initializer",
                         node->token.text);
            } else {
                node->kind = DECLARE;
                node->token = parse_name(p, 1);
                if (declared && declared->exception_type)
                    fail("exception values can only be bound in a catch clause");
                if (take(p, "="))
                    node->value = parse_expression(p, 1, 0);
            }
        }
    } else if (take(p, "return")) {
        node->kind = RETURN;
        if (!equal(p->token.text, ";"))
            node->value = parse_expression(p, 1, 0);
    } else if (starts_owner(p)) {
        parse_object_local(p, node);
    } else {
        node->kind = INVOKE;
        node->value = parse_expression(p, 1, 0);
        if ((node->value->kind == VARIABLE || node->value->kind == FIELD ||
             node->value->kind == INDEX) && take(p, "=")) {
            node->kind = ASSIGN;
            node->token = node->value->token;
            node->destination = node->value;
            node->value = parse_expression(p, 1, 0);
        }
    }
    if (node->kind != BLOCK && node->kind != IF && node->kind != WHILE &&
        node->kind != FOR_IN && node->kind != TRY && node->kind != SWITCH)
        require(p, ";");
    return node;
}

static Statement *parse_block(Parser *p, int depth) {
    Statement *body = NULL;
    Statement **statement = &body;
    if (depth > 256)
        fail("block nesting limit exceeded");
    require(p, "{");
    while (!take(p, "}")) {
        *statement = parse_statement(p, depth + 1);
        statement = &(*statement)->next;
    }
    return body;
}

static void parse_function_parameters(Parser *p, Function *function) {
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
            (*parameter)->type_parameter = inference_parameter_index(p);
            int collection_pattern = 0;
            Parser pattern = *p;
            if (p->generic_signature_probe) {
                (*parameter)->type_pattern = parse_type_pattern(&pattern, 0);
                TypePattern *type = (*parameter)->type_pattern;
                if (equal(type->name.text, "List") || equal(type->name.text, "Map") ||
                    equal(type->name.text, "Set"))
                    for (TypePattern *element = type->arguments; element; element = element->next)
                        if (element->ownership)
                            collection_pattern = 1;
                locate(p->token);
            }
            if (collection_pattern) {
                TypePattern *type = (*parameter)->type_pattern;
                if (type->arguments->ownership == WEAK &&
                    ((equal(type->name.text, "Set") && (vo4_disabled_features & VO4_DISABLE_WEAK_SETS)) ||
                     (equal(type->name.text, "Map") && (vo4_disabled_features & VO4_DISABLE_WEAK_MAP_KEYS))))
                    fail("%s are disabled by compiler option",
                         equal(type->name.text, "Set") ? "weak sets" : "weak map keys");
                *p = pattern;
                (*parameter)->type = WEAK;
                (*parameter)->list_type = LIST_EMBED;
                (*parameter)->name = parse_name(p, 0).text;
                if (!has_prefix((*parameter)->name, 'w'))
                    fail("object parameter '%s' requires w_", (*parameter)->name);
            } else {
                parse_binding(p, *parameter, 0);
            }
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

static void parse_function_body(Parser *p, Function *function, int abstract_method) {
    parse_function_parameters(p, function);
    function->abstract_method = abstract_method;
    if (abstract_method)
        require(p, ";");
    else
        function->body = parse_block(p, 0);
}

static Function *parse_function(Parser *p, Class *owner, int constructor, int abstract_method) {
    Function *function = allocate(sizeof(*function));
    if (constructor) {
        function->type = VOID;
        function->name = p->token;
        require(p, "constructor");
    } else {
        if (take(p, "weak")) {
            function->type = WEAK;
            function->result_class_name = parse_weak_result(p, &function->result_class);
        } else {
            function->type = parse_type(p);
        }
        function->name = parse_name(p, 0);
    }
    function->owner = owner;
    parse_function_body(p, function, abstract_method);
    return function;
}

static int portable_c_name(const char *name) {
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

static Type parse_external_type(Parser *p, int result) {
    if (take(p, "c_int"))
        return C_INT;
    if (take(p, "c_size_t"))
        return C_SIZE_T;
    if (!result && take(p, "const")) {
        require(p, "nativebuffer");
        return NATIVE_CONST_BUFFER_ARG;
    }
    if (!result && equal(p->token.text, "cstring")) {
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
    if (type != INTEGER && type != FLOAT && type != FLOAT32 && type != NATIVE_PTR &&
        !(result && type == VOID))
        fail("external %s type must be %s", result ? "result" : "parameter",
             result ? "int64, float32, float64, NativePtr, c_int, c_size_t, or void" :
                      "int64, float32, float64, NativePtr, c_int, c_size_t, cstring, nativebuffer, const nativebuffer, or nativeresource");
    advance(p);
    return type;
}

static Function *parse_external(Parser *p) {
    Function *function = allocate(sizeof(*function));
    function->external = 1;
    require(p, "\"C\"");
    function->external_result = parse_external_type(p, 1);
    function->type = function->external_result == C_INT || function->external_result == C_SIZE_T ?
                     INTEGER : function->external_result;
    function->name = parse_name(p, 0);
    if (!portable_c_name(function->name.text)) {
        locate(function->name);
        fail("external function name '%s' must be a portable C identifier", function->name.text);
    }
    Binding **parameter = &function->parameters;
    require(p, "(");
    if (!take(p, ")")) {
        for (;;) {
            *parameter = allocate(sizeof(**parameter));
            (*parameter)->type = parse_external_type(p, 0);
            (*parameter)->name = parse_name(p, 1).text;
            parameter = &(*parameter)->next;
            if (take(p, ")"))
                break;
            require(p, ",");
            if (take(p, ")"))
                break;
        }
    }
    require(p, ";");
    return function;
}

static int starts_method(Parser *p) {
    Parser lookahead = *p;
    if (p->token.kind != NAME)
        return 0;
    take(&lookahead, "weak");
    int valid = skip_type(&lookahead) && lookahead.token.kind == NAME;
    if (valid)
        advance(&lookahead);
    locate(p->token);
    return valid && equal(lookahead.token.text, "(");
}

static int starts_enum_method(Parser *p) {
    Parser lookahead = *p;
    if (take(&lookahead, "static"))
        return starts_method(&lookahead);
    return starts_method(p);
}

static void parse_class_body(Parser *p, Class *class_type) {
    Binding **tail = &class_type->fields;
    Binding **static_tail = &class_type->static_fields;
    Function **method = &class_type->methods;
    if (take(p, "extends")) {
        if (current_type_argument(p))
            fail("extending a type parameter directly is not supported");
        Token name = parse_named_type(p);
        class_type->base_name = parse_generic_suffix(p, name);
    }
    if (take(p, "implements")) {
        InterfaceLink **tail_interface = &class_type->interfaces;
        do {
            *tail_interface = allocate(sizeof(**tail_interface));
            Token name = parse_named_type(p);
            (*tail_interface)->name = parse_generic_suffix(p, name);
            tail_interface = &(*tail_interface)->next;
        } while (take(p, ","));
    }
    require(p, "{");
    while (!take(p, "}")) {
        int protected_member = take(p, "protected");
        int abstract_method = take(p, "abstract");
        int virtual_method = !abstract_method && take(p, "virtual");
        int override_method = !virtual_method && take(p, "override");
        int static_member = take(p, "static");
        if (equal(p->token.text, "constructor")) {
            if (protected_member || virtual_method || override_method || abstract_method || static_member)
                fail("these modifiers apply to fields or ordinary methods");
            if (class_type->constructor)
                fail("duplicate constructor");
            class_type->constructor = parse_function(p, class_type, 1, 0);
            continue;
        }
        if (starts_generic(p)) {
            if (virtual_method || override_method || abstract_method)
                fail("generic methods cannot be virtual, abstract, or overrides");
            *method = parse_generic(p, class_type->exported, class_type, NULL,
                                    static_member, protected_member);
            method = &(*method)->next;
            continue;
        }
        if (starts_method(p)) {
            if (static_member && (abstract_method || virtual_method || override_method))
                fail("static methods cannot be abstract, virtual, or overrides");
            *method = parse_function(p, class_type, 0, abstract_method);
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
        if (static_member) {
            field->static_member = 1;
            field->protected_member = protected_member;
            if (current_type(p)) {
                field->type = parse_type(p);
                field->name = parse_name(p, 1).text;
                if (field->type == VOID)
                    fail("field cannot have type void");
                if (take(p, "="))
                    field->initializer = parse_expression(p, 1, 0);
            } else {
                field->class_name = parse_object_type(p, &field->list_type);
                int optional = take(p, "?");
                if (field->list_type == LIST_NATIVE_BUFFER)
                    fail("NativeBuffer is currently supported only as a strong local");
                if (field->list_type == LIST_NATIVE_RESOURCE)
                    fail("NativeResource is currently supported only as a strong local");
                if (field->list_type == LIST_CHILD_PROCESS)
                    fail("ChildProcess is currently supported only as a strong local");
                if (field->list_type == LIST_UTF8_DECODER)
                    fail("Utf8Decoder is currently supported only as a strong local");
                field->name = parse_name(p, 0).text;
                if (!field->list_type && has_prefix(field->name, 'v')) {
                    field->type = intern_struct(field->class_name)->type;
                    if (optional)
                        field->type = nullable_named_struct(field->class_name);
                    if (take(p, "="))
                        field->initializer = parse_expression(p, 1, 0);
                } else if (optional) {
                    fail("only value types can be marked nullable");
                } else if (has_prefix(field->name, 's')) {
                    field->type = OBJECT;
                    if (!take(p, "="))
                        fail("static strong property '%s' requires an initializer", field->name);
                    field->initializer = parse_expression(p, 1, 0);
                    if (field->initializer->kind != NEW_OBJECT)
                        fail("static strong property '%s' requires a constructor", field->name);
                } else if (has_prefix(field->name, 'w')) {
                    field->type = WEAK;
                    if (take(p, "="))
                        field->initializer = parse_expression(p, 1, 0);
                } else {
                    fail("static object property '%s' requires an s_ or w_ name", field->name);
                }
            }
        } else {
            parse_binding(p, field, 1);
        }
        field->protected_member = protected_member;
        if (field->type == VOID)
            fail("field cannot have type void");
        if (field->type == NATIVE_PTR)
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
}

static void parse_interface_body(Parser *p, Class *interface_type) {
    Function **method = &interface_type->methods;
    interface_type->interface_type = 1;
    require(p, "{");
    while (!take(p, "}")) {
        if (starts_generic(p))
            *method = parse_generic(p, interface_type->exported, interface_type, NULL, 0, 0);
        else
            *method = parse_function(p, interface_type, 0, 1);
        method = &(*method)->next;
    }
}

static void parse_struct_body(Parser *p, StructType *structure) {
    Binding **tail = &structure->fields;
    Function **method = &structure->methods;
    structure->defined = 1;
    require(p, "{");
    while (!take(p, "}")) {
        if (equal(p->token.text, "constructor")) {
            if (structure->constructor)
                fail("duplicate constructor");
            structure->constructor = parse_function(p, NULL, 1, 0);
            structure->constructor->struct_owner = structure;
            continue;
        }
        if (starts_generic(p)) {
            *method = parse_generic(p, structure->exported, NULL, structure, 0, 0);
            method = &(*method)->next;
            continue;
        }
        if (starts_method(p)) {
            *method = parse_function(p, NULL, 0, 0);
            (*method)->struct_owner = structure;
            method = &(*method)->next;
            continue;
        }
        Binding *field = allocate(sizeof(*field));
        parse_binding(p, field, 1);
        for (Binding *previous = structure->fields; previous; previous = previous->next)
            if (equal(previous->name, field->name))
                fail("duplicate field '%s'", field->name);
        require(p, ";");
        *tail = field;
        tail = &field->next;
    }
}

static void parse_exception(Parser *p, int exported) {
    Token name = parse_name(p, 0);
    StructType *exception = find_struct(name);
    require_visible(name, exported);
    if (find_generic_struct(name) || (exception && exception->defined))
        fail("duplicate exception '%s'", name.text);
    exception = intern_struct(name);
    exception->name = name;
    exception->exported = exported;
    exception->exception_type = 1;
    exception->defined = 1;
    require(p, "{");
    while (!take(p, "}")) {
        Binding *field = allocate(sizeof(*field));
        parse_binding(p, field, 0);
        Type field_type = base_value_type(field->type);
        if (field_type < INTEGER || (field_type > TEXT && field_type < FIRST_STRUCT)) {
            locate(name);
            fail("exception field '%s' must be a primitive, string, or enum value", field->name);
        }
        if (!has_prefix(field->name, 'v') &&
            !(field->name[0] == '_' && field->name[1] == 'v' && field->name[2] == '_')) {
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

static int parse_enum_backing(Parser *p) {
    Token token = p->token;
    static const char *names[] = {
        "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64"
    };
    if (token.kind != NAME)
        fail("expected an integer enum backing type");
    for (int i = 0; i < (int)(sizeof names / sizeof names[0]); ++i) {
        if (equal(token.text, names[i])) {
            advance(p);
            return i;
        }
    }
    fail("unsupported enum backing type '%s'", token.text);
    return ENUM_I32;
}

static int64_t enum_signed_value(Parser *p) {
    int negative = take(p, "-");
    Token token = p->token;
    char *end;
    unsigned long long magnitude;
    if (token.kind != NUMBER || strpbrk(token.text, ".eExX"))
        fail("enum member values must be integer literals");
    errno = 0;
    magnitude = strtoull(token.text, &end, 10);
    if (errno == ERANGE || *end)
        fail("enum member value is out of range");
    advance(p);
    if (negative) {
        if (magnitude > (unsigned long long)INT64_MAX + 1)
            fail("enum member value is out of range");
        return magnitude == (unsigned long long)INT64_MAX + 1 ?
               INT64_MIN : -(int64_t)magnitude;
    }
    if (magnitude > INT64_MAX)
        fail("enum member value is out of range");
    return (int64_t)magnitude;
}

static uint64_t parse_enum_member_value(Parser *p, int backing, int has_previous,
                                        uint64_t previous) {
    unsigned bits = (unsigned[]){8, 16, 32, 64, 8, 16, 32, 64}[backing];
    int is_unsigned = backing >= ENUM_U8;
    if (take(p, "=")) {
        if (is_unsigned) {
            Token token = p->token;
            char *end;
            unsigned long long value;
            if (take(p, "-"))
                fail("unsigned enum member values cannot be negative");
            if (token.kind != NUMBER || strpbrk(token.text, ".eExX"))
                fail("enum member values must be integer literals");
            errno = 0;
            value = strtoull(token.text, &end, 10);
            if (errno == ERANGE || *end)
                fail("enum member value is out of range");
            advance(p);
            if (bits < 64 && value > (UINT64_C(1) << bits) - 1)
                fail("enum member value does not fit its backing type");
            return (uint64_t)value;
        } else {
            int64_t value = enum_signed_value(p);
            int64_t minimum = bits == 64 ? INT64_MIN :
                              -(int64_t)(UINT64_C(1) << (bits - 1));
            int64_t maximum = bits == 64 ? INT64_MAX :
                              (int64_t)((UINT64_C(1) << (bits - 1)) - 1);
            if (value < minimum || value > maximum)
                fail("enum member value does not fit its backing type");
            return (uint64_t)value;
        }
    }
    if (!has_previous)
        return 0;
    if (is_unsigned) {
        uint64_t maximum = bits == 64 ? UINT64_MAX : (UINT64_C(1) << bits) - 1;
        if (previous == maximum)
            fail("automatic enum member value overflows its backing type");
        return previous + 1;
    }
    int64_t value = (int64_t)previous;
    int64_t maximum = bits == 64 ? INT64_MAX :
                      (int64_t)((UINT64_C(1) << (bits - 1)) - 1);
    if (value == maximum)
        fail("automatic enum member value overflows its backing type");
    return (uint64_t)(value + 1);
}

static void parse_enum(Parser *p, int exported, int flags) {
    Token name = parse_name(p, 0);
    StructType *enumeration = find_struct(name);
    require_visible(name, exported);
    if (find_generic_struct(name) || (enumeration && enumeration->defined))
        fail("duplicate enum '%s'", name.text);
    enumeration = intern_struct(name);
    enumeration->name = name;
    enumeration->exported = exported;
    enumeration->enum_type = 1;
    enumeration->flags_type = flags;
    enumeration->enum_backing = flags ? ENUM_U32 : ENUM_I32;
    if (take(p, ":"))
        enumeration->enum_backing = parse_enum_backing(p);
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
        if (is_static || starts_method(p)) {
            if (!starts_method(p))
                fail("static enum member must be a method");
            Function *method = parse_function(p, NULL, 0, 0);
            if ((is_static && (equal(method->name.text, "count") ||
                 equal(method->name.text, "fromInt64") ||
                 equal(method->name.text, "tryFromInt64"))) ||
                (!is_static && (equal(method->name.text, "name") ||
                 equal(method->name.text, "toInt64") ||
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
        member->name = parse_name(p, 0);
        if (equal(member->name.text, "count") ||
            equal(member->name.text, "fromInt64") ||
            equal(member->name.text, "tryFromInt64") ||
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
            member->value = parse_enum_member_value(p, enumeration->enum_backing,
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

static void parse_callable_signature(Parser *p, StructType *callable) {
    callable->defined = 1;
    callable->callable_type = 1;
    callable->managed = 1;
    if (take(p, "weak")) {
        callable->callable_result = WEAK;
        callable->callable_result_class_name =
            parse_weak_result(p, &callable->callable_result_class);
    } else {
        callable->callable_result = parse_type(p);
    }
    require(p, "Function");
    require(p, "(");
    CallableParameter **tail = &callable->callable_parameters;
    if (!take(p, ")")) {
        do {
            CallableParameter *parameter = allocate(sizeof(*parameter));
            if (take(p, "weak")) {
                parameter->class_name = parse_collection_referent(p);
                parameter->type = WEAK;
            } else {
                parameter->type = parse_type(p);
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

static void parse_callable_alias(Parser *p, int exported) {
    Token name = parse_name(p, 0);
    require_visible(name, exported);
    StructType *callable = find_struct(name);
    if ((callable && callable->defined) || find_class(name) || find_function(name) ||
        find_generic_class(name) || find_generic_struct(name) ||
        generic_function_export(name) >= 0)
        fail("duplicate type or function '%s'", name.text);
    if (equal(p->token.text, "<")) {
        GenericStruct *generic = allocate(sizeof(*generic));
        generic->name = name;
        generic->exported = exported;
        generic->callable = 1;
        generic->parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 1);
        require(p, "=");
        generic->body = *p;
        generic->next = generic_structs;
        generic_structs = generic;
        take(p, "weak");
        if (!skip_type(p))
            fail("expected callable result type");
        require(p, "Function");
        require(p, "(");
        if (!take(p, ")")) {
            do {
                take(p, "weak");
                if (!skip_type(p))
                    fail("expected callable parameter type");
            } while (take(p, ","));
            require(p, ")");
        }
        require(p, ";");
        return;
    }
    callable = intern_struct(name);
    callable->name = name;
    callable->exported = exported;
    require(p, "=");
    parse_callable_signature(p, callable);
}

static void ensure_builtin_exception(const char *text) {
    Token name = {NAME, text, 0, NULL, NULL, NULL, NULL};
    StructType *exception = find_struct(name);
    if (exception)
        return;
    exception = intern_struct(name);
    exception->name = name;
    exception->defined = 1;
    exception->exception_type = 1;
    exception->exported = 1;
}

static void parse_try(Parser *p, Statement *node, int depth) {
    CatchClause **tail = &node->catches;
    node->kind = TRY;
    node->body = parse_block(p, depth + 1);
    while (take(p, "catch")) {
        CatchClause *clause = allocate(sizeof(*clause));
        if (take(p, "(")) {
            Token name = parse_named_type(p);
            clause->type_name = name;
            StructType *exception = intern_struct(name);
            if (exception->defined && !exception->exception_type) {
                locate(name);
                fail("catch type '%s' is not an exception", name.text);
            }
            clause->binding = parse_name(p, 0);
            if (!has_prefix(clause->binding.text, 'v')) {
                locate(clause->binding);
                fail("exception binding '%s' requires a v_ name", clause->binding.text);
            }
            require(p, ")");
        } else {
            clause->catch_all = 1;
        }
        if (*tail && (*tail)->catch_all) {
            locate(node->token);
            fail("universal catch must be the last catch clause");
        }
        clause->body = parse_block(p, depth + 1);
        *tail = clause;
        tail = &clause->next;
        if (clause->catch_all)
            break;
    }
    if (take(p, "finally"))
        node->finally_body = parse_block(p, depth + 1);
    if (!node->catches && !node->finally_body) {
        locate(node->token);
        fail("try requires at least one catch or finally block");
    }
}

static void check_import_binding(SourceUnit *unit, Token binding) {
    if (imported_module(unit, binding.text) || selective_module(unit, binding.text)) {
        locate(binding);
        fail("duplicate import binding '%s'", binding.text);
    }
}

static void parse_headers(Parser *p) {
    Token name = {NAME, "", 1, p->path, p->unit};
    if (take(p, "module")) {
        name = parse_name(p, 0);
        require(p, ";");
    }
    p->unit->module = module_named(name);
    while (take(p, "import")) {
        Token import_name = parse_name(p, 0);
        int builtin = 0;
        if (equal(import_name.text, "builtin") && take(p, ".")) {
            import_name = parse_name(p, 0);
            builtin = 1;
        }
        if (!name.text[0])
            fail("import requires a module declaration");
        if (!builtin && equal(import_name.text, name.text))
            fail("module '%s' cannot import itself", name.text);
        ModuleImport *entry = allocate(sizeof(*entry));
        entry->name = import_name;
        entry->module = builtin ? module_builtin(import_name) : module_import(import_name);
        entry->next = p->unit->imports;
        p->unit->imports = entry;
        if (take(p, "{")) {
            ImportSelection **tail = &entry->selections;
            for (;;) {
                Token selection = parse_name(p, 0);
                check_import_binding(p->unit, selection);
                *tail = allocate(sizeof(**tail));
                (*tail)->name = selection;
                tail = &(*tail)->next;
                if (take(p, "}"))
                    break;
                require(p, ",");
                if (take(p, "}"))
                    break;
            }
        } else {
            Token qualifier = take(p, "as") ? parse_name(p, 0) : import_name;
            check_import_binding(p->unit, qualifier);
            entry->qualifier = qualifier.text;
        }
        require(p, ";");
    }
}

static GenericFunction *find_generic(Token name) {
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (!generic->signature.function.generic_template &&
            token_module(generic->name) == token_module(name) &&
            equal(generic->name.text, name.text))
            return generic;
    return NULL;
}

GenericSignature *generic_signature(Token name) {
    GenericFunction *generic = find_generic(name);
    return generic ? &generic->signature : NULL;
}

int has_generic_functions(void) {
    return generics != NULL;
}

int generic_function_export(Token name) {
    GenericFunction *generic = find_generic(name);
    return generic ? generic->exported : -1;
}

static int starts_generic(Parser *p) {
    Parser probe = *p;
    take(&probe, "weak");
    int result = skip_type(&probe) && probe.token.kind == NAME;
    if (result)
        advance(&probe);
    locate(p->token);
    return result && equal(probe.token.text, "<");
}

static void skip_balanced(Parser *p, const char *open, const char *close) {
    require(p, open);
    unsigned depth = 1;
    while (depth) {
        if (p->token.kind == END)
            fail("expected '%s' in generic function", close);
        check_disabled_collection(p);
        /* Generic bodies are parsed after module loading; resources are strong locals. */
        if (equal(p->token.text, "NativeResource") || equal(p->token.text, "writeUtf8")) {
            Token builtin = p->token;
            builtin.text = "native";
            module_builtin(builtin);
        }
        if (equal(p->token.text, open))
            depth++;
        if (equal(p->token.text, close))
            depth--;
        advance(p);
    }
}

static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int function_constraints) {
    require(p, "<");
    TypeParameter *parameters = NULL;
    TypeParameter **tail = &parameters;
    do {
        Token name = parse_name(p, 0);
        for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
            if (equal(parameter->name.text, name.text)) {
                locate(name);
                fail("duplicate type parameter '%s'", name.text);
            }
        require(p, ":");
        *tail = allocate(sizeof(**tail));
        (*tail)->name = name;
        TypeConstraint **constraint_tail = &(*tail)->constraints;
        Token first = p->token;
        int has_value = 0, has_unmanaged = 0, has_plain_value = 0;
        do {
            TypeConstraint *constraint = allocate(sizeof(*constraint));
            constraint->bound = *p;
            if (take(p, "object"))
                constraint->constraint = OBJECT_CONSTRAINT;
            else if (take(p, "value"))
                constraint->constraint = VALUE_CONSTRAINT;
            else if (take(p, "unmanaged"))
                constraint->constraint = UNMANAGED_CONSTRAINT;
            else if (take(p, "numeric"))
                constraint->constraint = NUMERIC_CONSTRAINT;
            else if (take(p, "integer"))
                constraint->constraint = INTEGER_CONSTRAINT;
            else if (take(p, "hashable"))
                constraint->constraint = HASHABLE_CONSTRAINT;
            else {
                if (!skip_type(p))
                    fail("expected a class or interface constraint");
                constraint->constraint = OBJECT_CONSTRAINT;
                constraint->named_bound = 1;
                constraint->next_bound = bound_declarations;
                bound_declarations = constraint;
            }
            if (constraint->constraint == OBJECT_CONSTRAINT)
                (*tail)->object_constraint = 1;
            else {
                has_value = 1;
                if (constraint->constraint == UNMANAGED_CONSTRAINT)
                    has_unmanaged = 1;
                if (constraint->constraint == VALUE_CONSTRAINT ||
                    constraint->constraint == HASHABLE_CONSTRAINT)
                    has_plain_value = 1;
            }
            *constraint_tail = constraint;
            constraint_tail = &constraint->next;
        } while (take(p, "&"));
        if ((*tail)->object_constraint && has_value) {
            locate(name);
            fail("type parameter '%s' cannot combine object and value constraints", name.text);
        }
        if ((required == OBJECT_CONSTRAINT && !(*tail)->object_constraint) ||
            (required == UNMANAGED_CONSTRAINT && !has_unmanaged) ||
            (required == VALUE_CONSTRAINT && !function_constraints &&
             !(*tail)->object_constraint && !has_plain_value)) {
            locate(first);
            fail("expected '%s', got '%s'", required == OBJECT_CONSTRAINT ? "object" :
                 required == UNMANAGED_CONSTRAINT ? "unmanaged" : "value", first.text);
        }
        tail = &(*tail)->next;
    } while (take(p, ","));
    require(p, ">");
    return parameters;
}

static GenericClass *find_generic_class(Token name) {
    for (GenericClass *generic = generic_classes; generic; generic = generic->next)
        if (token_module(generic->name) == token_module(name) &&
            equal(generic->name.text, name.text))
            return generic;
    return NULL;
}

int generic_class_export(Token name) {
    GenericClass *generic = find_generic_class(name);
    return generic ? generic->exported : -1;
}

int generic_interface_export(Token name) {
    GenericClass *generic = find_generic_class(name);
    return generic && generic->interface_type ? generic->exported : -1;
}

static void parse_generic_class(Parser *p, Token name, int exported, int interface_type,
                                int abstract_class) {
    if (find_generic_class(name) || find_class(name))
        fail("duplicate %s '%s'", interface_type ? "interface" : "class", name.text);
    GenericClass *generic = allocate(sizeof(*generic));
    generic->name = name;
    generic->exported = exported;
    generic->interface_type = interface_type;
    generic->abstract_class = abstract_class;
    generic->parameters = parse_type_parameters(p, interface_type ? VALUE_CONSTRAINT : OBJECT_CONSTRAINT, 0);
    generic->body = *p;
    generic->next = generic_classes;
    generic_classes = generic;
    if (!interface_type && take(p, "extends") && !skip_type(p))
        fail("expected a base class type");
    if (!interface_type && take(p, "implements")) {
        do {
            if (!skip_type(p))
                fail("expected an interface type");
        } while (take(p, ","));
    }
    skip_balanced(p, "{", "}");
}

static GenericStruct *find_generic_struct(Token name) {
    for (GenericStruct *generic = generic_structs; generic; generic = generic->next)
        if (token_module(generic->name) == token_module(name) &&
            equal(generic->name.text, name.text))
            return generic;
    return NULL;
}

int generic_struct_export(Token name) {
    GenericStruct *generic = find_generic_struct(name);
    return generic ? generic->exported : -1;
}

int generic_callable_export(Token name) {
    GenericStruct *generic = find_generic_struct(name);
    return generic && generic->callable ? generic->exported : -1;
}

/* Validate ownership on the template itself. Specialized bodies still go
   through the normal struct parser and full field and layout checks. */
static void scan_generic_struct_body(Parser *p, TypeParameter *outer) {
    require(p, "{");
    while (!take(p, "}")) {
        if (take(p, "constructor")) {
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else if (starts_generic(p)) {
            take(p, "weak");
            skip_type(p);
            parse_name(p, 0);
            TypeParameter *parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 1);
            for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
                for (TypeParameter *enclosing = outer; enclosing; enclosing = enclosing->next)
                    if (equal(parameter->name.text, enclosing->name.text)) {
                        locate(parameter->name);
                        fail("method type parameter '%s' conflicts with enclosing type parameter",
                             parameter->name.text);
                    }
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else if (starts_method(p)) {
            take(p, "weak");
            skip_type(p);
            parse_name(p, 0);
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else {
            Token type = p->token;
            if (!skip_type(p))
                fail("expected a generic struct field type");
            Token field = parse_name(p, 0);
            Type primitive = type_of(type.text);
            if (!has_prefix(field.text, 'v') || primitive == VOID ||
                equal(type.text, "List") || equal(type.text, "Map") || equal(type.text, "Set")) {
                locate(field);
                fail("struct field '%s' requires a primitive, string, supported nullable, or struct value",
                     field.text);
            }
            require(p, ";");
        }
    }
}

static void parse_struct(Parser *p, int exported) {
    Token name = parse_name(p, 0);
    require_visible(name, exported);
    StructType *structure = find_struct(name);
    if (find_generic_struct(name) || (structure && structure->defined))
        fail("duplicate struct '%s'", name.text);
    if (equal(p->token.text, "<")) {
        GenericStruct *generic = allocate(sizeof(*generic));
        generic->name = name;
        generic->exported = exported;
        generic->parameters = parse_type_parameters(p, UNMANAGED_CONSTRAINT, 0);
        generic->body = *p;
        generic->next = generic_structs;
        generic_structs = generic;
        scan_generic_struct_body(p, generic->parameters);
        return;
    }
    structure = intern_struct(name);
    structure->exported = exported;
    structure->name = name;
    parse_struct_body(p, structure);
}

void validate_generic_struct_names(void) {
    for (GenericStruct *generic = generic_structs; generic; generic = generic->next) {
        Token name = generic->name;
        if (find_class(name) || find_generic_class(name) || find_function(name) ||
            find_generic(name) || equal(name.text, "print")) {
            locate(name);
            fail("generic struct '%s' conflicts with another declaration", name.text);
        }
    }
}

static TypeParameter *combined_type_parameters(TypeParameter *method, TypeParameter *outer) {
    TypeParameter *combined = NULL, **tail = &combined;
    for (TypeParameter *parameter = method; parameter; parameter = parameter->next) {
        *tail = allocate(sizeof(**tail));
        **tail = *parameter;
        (*tail)->next = NULL;
        tail = &(*tail)->next;
    }
    *tail = outer;
    return combined;
}

static TypeArgument *combined_type_arguments(TypeArgument *method, TypeArgument *outer) {
    TypeArgument *combined = NULL, **tail = &combined;
    for (TypeArgument *argument = method; argument; argument = argument->next) {
        *tail = allocate(sizeof(**tail));
        **tail = *argument;
        (*tail)->next = NULL;
        tail = &(*tail)->next;
    }
    *tail = outer;
    return combined;
}

static Function *parse_generic(Parser *p, int exported, Class *owner, StructType *structure,
                               int static_method, int protected_member) {
    GenericFunction *generic = allocate(sizeof(*generic));
    generic->outer_parameters = p->type_parameters;
    generic->outer_arguments = p->type_arguments;
    unsigned previous_inference_count = p->generic_inference_count;
    int previous_signature_probe = p->generic_signature_probe;
    generic->result = *p;
    take(p, "weak");
    skip_type(p);
    generic->name = parse_name(p, 0);
    if (!owner && !structure)
        require_visible(generic->name, exported);
    if (!owner && !structure && (equal(generic->name.text, "main") || equal(generic->name.text, "print")))
        fail("reserved generic function name '%s'", generic->name.text);
    if (!owner && !structure && find_generic(generic->name))
        fail("duplicate generic function '%s'", generic->name.text);
    generic->exported = exported;
    generic->next = generics;
    generics = generic;
    generic->parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 1);
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next) {
        for (TypeParameter *outer = generic->outer_parameters; outer; outer = outer->next)
            if (equal(parameter->name.text, outer->name.text)) {
                locate(parameter->name);
                fail("method type parameter '%s' conflicts with enclosing type parameter",
                     parameter->name.text);
            }
        generic->signature.type_count++;
    }
    generic->body = *p;
    /* Signature placeholders preserve weak bindings and nullable value
       patterns without resolving any concrete type arguments yet. */
    TypeArgument *placeholders = NULL;
    TypeArgument **placeholder_tail = &placeholders;
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next) {
        TypeArgument *argument = allocate(sizeof(*argument));
        argument->type = parameter->object_constraint ? OBJECT : INTEGER;
        *placeholder_tail = argument;
        placeholder_tail = &argument->next;
    }
    Parser result = generic->result;
    result.type_parameters = combined_type_parameters(generic->parameters, generic->outer_parameters);
    result.type_arguments = combined_type_arguments(placeholders, generic->outer_arguments);
    result.generic_signature_probe = 1;
    result.generic_inference_count = generic->signature.type_count;
    GenericSignature *signature = &generic->signature;
    signature->function.name = generic->name;
    signature->function.exported = exported;
    signature->function.owner = owner;
    signature->function.struct_owner = structure;
    signature->function.static_method = static_method;
    signature->function.protected_member = protected_member;
    signature->function.generic_template = owner || structure;
    signature->function.abstract_method = owner && owner->interface_type;
    int weak_result = take(&result, "weak");
    signature->result_parameter = inference_parameter_index(&result);
    Parser pattern = result;
    signature->result_pattern = parse_type_pattern(&pattern, 0);
    locate(result.token);
    if (weak_result) {
        signature->function.type = WEAK;
        signature->function.result_class_name =
            parse_weak_result(&result, &signature->function.result_class);
    } else {
        signature->function.type = parse_type(&result);
    }
    p->type_parameters = result.type_parameters;
    p->type_arguments = result.type_arguments;
    p->generic_signature_probe = 1;
    p->generic_inference_count = generic->signature.type_count;
    parse_function_parameters(p, &signature->function);
    if (signature->function.abstract_method)
        require(p, ";");
    else if (structure)
        signature->function.body = parse_block(p, 0);
    else
        skip_balanced(p, "{", "}");
    p->type_parameters = generic->outer_parameters;
    p->type_arguments = generic->outer_arguments;
    p->generic_signature_probe = previous_signature_probe;
    p->generic_inference_count = previous_inference_count;
    return &signature->function;
}

static int same_type_arguments(TypeArgument *left, TypeArgument *right) {
    while (left && right && left->type == right->type && left->class_type == right->class_type) {
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

static int same_struct_specialization_arguments(TypeArgument *left, TypeArgument *right) {
    while (left && right) {
        if (left->type && right->type) {
            if (left->type != right->type || left->class_type != right->class_type)
                return 0;
        } else if (left->unresolved_name.text && right->unresolved_name.text) {
            if (!same_collection_referent(left->unresolved_name, right->unresolved_name))
                return 0;
        } else {
            TypeArgument *unresolved = left->type ? right : left;
            TypeArgument *resolved = left->type ? left : right;
            if (!unresolved->unresolved_name.text)
                return 0;
            if (resolved->type == OBJECT) {
                if (!resolved->class_type)
                    return 0;
                Token name = resolved->class_type->name;
                TypeArgument *arguments = NULL;
                GenericTypeUse instance = {0};
                if (generic_type_parts(OBJECT, resolved->class_type, &name, &arguments)) {
                    instance.arguments = arguments;
                    name.generic_type = &instance;
                }
                if (!same_collection_referent(unresolved->unresolved_name, name))
                    return 0;
            } else {
                StructType *structure = find_struct(unresolved->unresolved_name);
                if (!structure || structure->type != resolved->type)
                    return 0;
            }
        }
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

static void validate_type_argument(Token use, TypeParameter *parameter, TypeConstraint *entry,
                                   TypeArgument *argument, TypeParameter *scope,
                                   TypeArgument *scope_arguments, int check_bounds) {
    if (entry->constraint == OBJECT_CONSTRAINT) {
        if (argument->unresolved_name.text) {
            argument->class_type = require_class(argument->unresolved_name);
            argument->type = OBJECT;
        }
        if (argument->type != OBJECT || !argument->class_type || argument->class_type->interface_type) {
            locate(use);
            fail("type argument for '%s' must be a class", parameter->name.text);
        }
        if (check_bounds && entry->named_bound) {
            Parser bound = entry->bound;
            bound.type_parameters = scope;
            bound.type_arguments = scope_arguments;
            bound.generic_signature_probe = 0;
            Token name = parse_named_type(&bound);
            name = parse_generic_suffix(&bound, name);
            if (equal(bound.token.text, "?")) {
                locate(bound.token);
                fail("a class or interface constraint cannot be nullable");
            }
            Class *required = require_class(name);
            PendingConstraint *pending = allocate(sizeof(*pending));
            *pending = (PendingConstraint){use, name, argument->class_type, required, pending_constraints};
            pending_constraints = pending;
        }
    } else if (entry->constraint == NUMERIC_CONSTRAINT || entry->constraint == INTEGER_CONSTRAINT) {
        Type type = argument->type;
        if (type != INTEGER &&
            (entry->constraint == INTEGER_CONSTRAINT || (type != FLOAT && type != FLOAT32))) {
            locate(use);
            fail("type argument for '%s' must be %s", parameter->name.text,
                 entry->constraint == INTEGER_CONSTRAINT ? "an integer type" : "a numeric type");
        }
    } else {
        const char *constraint = entry->constraint == UNMANAGED_CONSTRAINT ? "an unmanaged value" :
                                 entry->constraint == HASHABLE_CONSTRAINT ? "a hashable type" : "a value type";
        Token unresolved = argument->unresolved_name;
        int managed = unresolved.generic_type ? generic_class_export(unresolved) >= 0 :
                      unresolved.text && find_class(unresolved);
        if (argument->type == OBJECT ||
            (managed && (entry->constraint == UNMANAGED_CONSTRAINT ||
                         entry->constraint == HASHABLE_CONSTRAINT)) ||
            (unresolved.generic_type && managed)) {
            locate(use);
            fail("type argument for '%s' must be %s", parameter->name.text, constraint);
        }
        if (unresolved.text) {
            StructType *structure = unresolved.generic_type ? resolve_generic_struct(unresolved.generic_type) :
                                   intern_struct(unresolved);
            if (unresolved.qualified && structure->defined)
                require_visible(unresolved, structure->exported);
            argument->type = structure->type;
        }
        StructType *structure = struct_for_type(base_value_type(argument->type));
        if (structure && structure->exception_type) {
            locate(use);
            fail("exception type '%s' cannot be used as a generic argument", structure->name.text);
        }
        if (structure && !structure->defined && entry->constraint != UNMANAGED_CONSTRAINT &&
            entry->constraint != HASHABLE_CONSTRAINT)
            fail("generic type argument '%s' must be a defined value type", structure->name.text);
        if (entry->constraint == UNMANAGED_CONSTRAINT) {
            Type base = base_value_type(argument->type);
            if (structure)
                structure->unmanaged_use = use;
            if ((structure && structure->managed) || ((base < INTEGER || base > BOOL) && !structure)) {
                locate(use);
                fail("type argument for '%s' must be an unmanaged value", parameter->name.text);
            }
        }
        if (entry->constraint == HASHABLE_CONSTRAINT) {
            if (structure && !structure->ordered)
                structure->hashable_use = use;
            else if (!map_key_supported(argument->type)) {
                locate(use);
                fail("type argument for '%s' must be a hashable type", parameter->name.text);
            }
        }
    }
}

static void validate_type_arguments(Token use, TypeParameter *parameter, TypeArgument *arguments,
                                    TypeParameter *scope, TypeArgument *scope_arguments, int check_bounds) {
    TypeArgument *argument = arguments;
    for (; argument && parameter; argument = argument->next, parameter = parameter->next)
        for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next)
            validate_type_argument(use, parameter, entry, argument, scope, scope_arguments, check_bounds);
    if (argument || parameter) {
        locate(use);
        fail("wrong number of type arguments to '%s'", use.text);
    }
}

void validate_generic_constraints(void) {
    while (bound_declarations) {
        TypeConstraint *constraint = bound_declarations;
        bound_declarations = constraint->next_bound;
        Parser bound = constraint->bound;
        bound.type_parameters = NULL;
        bound.type_arguments = NULL;
        Token name = parse_named_type(&bound);
        if (equal(bound.token.text, "<")) {
            GenericClass *generic = find_generic_class(name);
            if (!generic) {
                locate(name);
                fail("unknown generic class or interface '%s'", name.text);
            }
            require_visible(name, generic->exported);
            advance(&bound);
            if (!skip_type_list(&bound))
                fail("expected generic constraint type arguments");
        } else {
            require_class(name);
        }
        if (equal(bound.token.text, "?")) {
            locate(bound.token);
            fail("a class or interface constraint cannot be nullable");
        }
    }
    while (pending_constraints) {
        PendingConstraint *pending = pending_constraints;
        pending_constraints = pending->next;
        if (!(pending->required->interface_type ?
              implements_interface(pending->actual, pending->required) :
              is_subclass(pending->actual, pending->required))) {
            locate(pending->use);
            fail("type argument '%s' must %s '%s'", pending->actual->name.text,
                 pending->required->interface_type ? "implement" : "extend",
                 pending->bound.text);
        }
    }
}

/* Reserve the value type while parsing, before its template or imported
   module is necessarily available. All spellings of the same tuple reuse it. */
StructType *intern_generic_struct(GenericTypeUse *use) {
    enum { MAX_STRUCT_SPECIALIZATIONS = 1024 };
    if (use->structure)
        return use->structure;
    Token name = use->name;
    GenericStruct *generic = find_generic_struct(name);
    TypeParameter *parameter = generic ? generic->parameters : NULL;
    for (TypeArgument *argument = use->arguments; argument; argument = argument->next) {
        if (argument->unresolved_name.text && !argument->type &&
            generic && (!generic->callable || (parameter && !parameter->object_constraint)))
            argument->type = intern_struct(argument->unresolved_name)->type;
        if (parameter)
            parameter = parameter->next;
    }
    for (StructSpecialization *entry = struct_specializations; entry; entry = entry->next)
        if (token_module(entry->name) == token_module(name) && equal(entry->name.text, name.text) &&
            same_struct_specialization_arguments(entry->arguments, use->arguments))
            return use->structure = entry->structure;

    if (struct_specialization_count == MAX_STRUCT_SPECIALIZATIONS) {
        locate(name);
        fail("generic struct specialization limit exceeded");
    }
    size_t length = strlen(name.text) + 16;
    char *symbol = allocate(length);
    snprintf(symbol, length, "%s#%u", name.text, ++struct_specialization_count);
    Token synthetic = name;
    synthetic.text = symbol;
    synthetic.qualified = token_module(name);
    StructType *structure = intern_struct(synthetic);
    structure->external_use = (Token){0};
    StructSpecialization *entry = allocate(sizeof(*entry));
    *entry = (StructSpecialization){name, use->arguments, structure, struct_specializations};
    struct_specializations = entry;
    return use->structure = structure;
}

StructType *resolve_generic_struct(GenericTypeUse *use) {
    Token name = use->name;
    GenericStruct *generic = find_generic_struct(name);
    locate(name);
    if (!generic)
        fail("unknown generic struct '%s'", name.text);
    require_visible(name, generic->exported);
    StructType *structure = intern_generic_struct(use);
    validate_type_arguments(name, generic->parameters, use->arguments, generic->parameters, use->arguments, 1);
    if (structure->defined)
        return structure;

    const char *symbol = structure->name.text;
    structure->name = generic->name;
    structure->name.text = symbol;
    structure->exported = generic->exported;
    Parser body = generic->body;
    body.type_parameters = generic->parameters;
    body.type_arguments = use->arguments;
    locate(body.token);
    if (generic->callable)
        parse_callable_signature(&body, structure);
    else
        parse_struct_body(&body, structure);
    return structure;
}

Class *resolve_generic_class(GenericTypeUse *use) {
    enum { MAX_CLASS_SPECIALIZATIONS = 1024 };
    if (use->type)
        return use->type;
    Token name = use->name;
    locate(name);
    GenericClass *generic = find_generic_class(name);
    if (!generic)
        fail("unknown generic class '%s'", name.text);
    require_visible(name, generic->exported);
    validate_type_arguments(name, generic->parameters, use->arguments, generic->parameters, use->arguments, 0);
    for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next)
        if (same_type_arguments(entry->arguments, use->arguments))
            return use->type = entry->type;
    if (class_specialization_count == MAX_CLASS_SPECIALIZATIONS)
        fail("generic class specialization limit exceeded");

    Class *class_type = allocate(sizeof(*class_type));
    ClassSpecialization *entry = allocate(sizeof(*entry));
    *entry = (ClassSpecialization){use->arguments, class_type, generic->specializations};
    generic->specializations = entry;
    class_type->name = generic->name;
    size_t length = strlen(generic->name.text) + 16;
    char *symbol = allocate(length);
    snprintf(symbol, length, "%s#%u", generic->name.text, ++class_specialization_count);
    class_type->name.text = symbol;
    class_type->generic_instance = 1;
    class_type->interface_type = generic->interface_type;
    class_type->abstract_class = generic->abstract_class;
    class_type->exported = generic->exported;
    Class **tail = &classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = use->type = class_type;

    validate_type_arguments(name, generic->parameters, use->arguments, generic->parameters, use->arguments, 1);
    Parser body = generic->body;
    body.type_parameters = generic->parameters;
    body.type_arguments = use->arguments;
    locate(body.token);
    if (generic->interface_type)
        parse_interface_body(&body, class_type);
    else {
        body.generic_class_body = 1;
        parse_class_body(&body, class_type);
    }
    return class_type;
}

static Function *specialize_generic(Expression *call, TypeArgument *arguments, GenericFunction *generic) {
    enum { MAX_SPECIALIZATIONS = 1024 };
    locate(call->token);
    if (!generic)
        fail("unknown generic function '%s'", call->token.text);
    if (!generic->signature.function.generic_template)
        require_visible(call->token, generic->exported);
    validate_type_arguments(call->token, generic->parameters, arguments, NULL, NULL, 0);
    validate_type_arguments(call->token, generic->parameters, arguments,
                            combined_type_parameters(generic->parameters, generic->outer_parameters),
                            combined_type_arguments(arguments, generic->outer_arguments), 1);
    for (Specialization *entry = generic->specializations; entry; entry = entry->next)
        if (same_type_arguments(entry->arguments, arguments))
            return call->specialization = entry->function;
    if (specialization_count == MAX_SPECIALIZATIONS)
        fail("generic specialization limit exceeded");
    Specialization *entry = allocate(sizeof(*entry));
    entry->arguments = arguments;
    entry->next = generic->specializations;
    generic->specializations = entry;
    Function *function = allocate(sizeof(*function));
    entry->function = call->specialization = function;
    function->name = generic->name;
    function->exported = generic->exported;
    function->owner = generic->signature.function.owner;
    function->struct_owner = generic->signature.function.struct_owner;
    function->static_method = generic->signature.function.static_method;
    function->protected_member = generic->signature.function.protected_member;
    function->mutates_receiver = generic->signature.function.mutates_receiver;
    function->generic_origin = &generic->signature.function;
    function->generic_arguments = arguments;
    function->abstract_method = generic->signature.function.abstract_method;
    if (function->abstract_method)
        function->virtual_root = function;
    function->specialization_id = ++specialization_count;
    Function **tail = &functions;
    while (*tail)
        tail = &(*tail)->next;
    *tail = function;

    Parser result = generic->result;
    result.type_parameters = combined_type_parameters(generic->parameters, generic->outer_parameters);
    result.type_arguments = combined_type_arguments(arguments, generic->outer_arguments);
    locate(result.token);
    if (take(&result, "weak")) {
        function->type = WEAK;
        function->result_class_name = parse_weak_result(&result, &function->result_class);
        if (!function->result_class)
            function->result_class = require_class(function->result_class_name);
    } else {
        function->type = parse_type(&result);
    }
    Parser body = generic->body;
    body.type_parameters = result.type_parameters;
    body.type_arguments = result.type_arguments;
    locate(body.token);
    parse_function_body(&body, function, function->abstract_method);
    for (Binding *binding = function->parameters; binding; binding = binding->next) {
        if (function->owner || function->struct_owner || binding->list_type) {
            if (binding->type == WEAK && !binding->class_type && binding->class_name.text)
                binding->class_type = reference_class(binding->class_name, binding->list_type);
        }
        if ((binding->type == WEAK && !binding->class_type &&
             !binding->list_type) ||
            binding->type == EMBEDDED) {
            locate(function->name);
            fail("generic function parameter '%s' must be a value", binding->name);
        }
        if (binding->type == VOID) {
            locate(function->name);
            fail("parameter '%s' cannot have type void", binding->name);
        }
    }
    return function;
}

Function *specialize_call(Expression *call, TypeArgument *arguments) {
    return specialize_generic(call, arguments, find_generic(call->token));
}

static GenericFunction *generic_method_template(Function *method) {
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (&generic->signature.function == method && method->generic_template)
            return generic;
    return NULL;
}

GenericSignature *generic_method_signature(Function *method) {
    GenericFunction *generic = generic_method_template(method);
    return generic ? &generic->signature : NULL;
}

static int same_type_pattern(TypePattern *left, TypePattern *right);

static int same_pattern_name(Token left, Token right) {
    if (!left.qualified && !right.qualified &&
        (equal(left.text, "List") || equal(left.text, "Map") ||
         equal(left.text, "Set") || equal(left.text, "NativeBuffer") ||
         equal(left.text, "NativeResource")))
        return equal(left.text, right.text);
    return equal(left.text, right.text) && token_module(left) == token_module(right);
}

static int same_concrete_pattern(TypeArgument *argument, int nullable, TypePattern *pattern);

static int same_pattern_arguments(TypeArgument *arguments, TypePattern *patterns) {
    while (arguments && patterns) {
        if (patterns->ownership || !same_concrete_pattern(arguments, 0, patterns))
            return 0;
        arguments = arguments->next;
        patterns = patterns->next;
    }
    return !arguments && !patterns;
}

static int same_concrete_pattern(TypeArgument *argument, int nullable, TypePattern *pattern) {
    if (pattern->parameter)
        return 0;
    Type type = argument->type;
    if (nullable)
        type = nullable_type(type);
    if (!type)
        return 0;
    if (pattern->owner_argument) {
        Type other = pattern->owner_argument->type;
        if (pattern->nullable)
            other = nullable_type(other);
        return type == other && argument->class_type == pattern->owner_argument->class_type;
    }
    if (pattern->nullable != has_nullable_storage(type))
        return 0;
    type = base_value_type(type);
    if (argument->class_type) {
        for (GenericClass *generic = generic_classes; generic; generic = generic->next)
            for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next)
                if (entry->type == argument->class_type)
                    return same_pattern_name(generic->name, pattern->name) &&
                           same_pattern_arguments(entry->arguments, pattern->arguments);
        return !pattern->arguments && same_pattern_name(argument->class_type->name, pattern->name);
    }
    StructType *structure = struct_for_type(type);
    if (structure) {
        for (StructSpecialization *entry = struct_specializations; entry; entry = entry->next)
            if (entry->structure == structure)
                return same_pattern_name(entry->name, pattern->name) &&
                       same_pattern_arguments(entry->arguments, pattern->arguments);
        return !pattern->arguments && same_pattern_name(structure->name, pattern->name);
    }
    return !pattern->arguments && type_of(pattern->name.text) == type;
}

static int same_type_pattern(TypePattern *left, TypePattern *right) {
    if (left->ownership != right->ownership)
        return 0;
    if (left->owner_argument)
        return same_concrete_pattern(left->owner_argument, left->nullable, right);
    if (right->owner_argument)
        return same_concrete_pattern(right->owner_argument, right->nullable, left);
    if (left->nullable != right->nullable || left->parameter != right->parameter)
        return 0;
    if (left->parameter)
        return 1;
    Type left_builtin = type_of(left->name.text), right_builtin = type_of(right->name.text);
    if ((left_builtin || right_builtin) ? left_builtin != right_builtin :
        !same_pattern_name(left->name, right->name))
        return 0;
    left = left->arguments;
    right = right->arguments;
    while (left && right) {
        if (!same_type_pattern(left, right))
            return 0;
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

int generic_method_signature_matches(Function *left, Function *right) {
    GenericSignature *a = generic_method_signature(left), *b = generic_method_signature(right);
    if (!a || !b || a->type_count != b->type_count ||
        !same_type_pattern(a->result_pattern, b->result_pattern))
        return 0;
    Binding *first = a->function.parameters, *second = b->function.parameters;
    while (first && second) {
        if ((first->type == WEAK) != (second->type == WEAK) ||
            first->named_parameter != second->named_parameter ||
            (first->named_parameter && !equal(first->name, second->name)) ||
            !same_type_pattern(first->type_pattern, second->type_pattern))
            return 0;
        first = first->next;
        second = second->next;
    }
    return !first && !second;
}

static int has_constraint(TypeParameter *parameter, Constraint constraint) {
    for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next)
        if (entry->constraint == constraint && !entry->named_bound)
            return 1;
    return 0;
}

typedef struct ConstraintEvidence {
    unsigned parameter;
    Constraint constraint;
    TypePattern *bound;
    struct ConstraintEvidence *next;
} ConstraintEvidence;

typedef struct VisitedConstraintPattern {
    TypePattern *pattern;
    struct VisitedConstraintPattern *next;
} VisitedConstraintPattern;

typedef struct {
    ConstraintEvidence *evidence;
    VisitedConstraintPattern *visited;
} ConstraintEvidenceContext;

static int has_constraint_evidence(TypeParameter *parameter, unsigned index,
                                   Constraint constraint, ConstraintEvidence *evidence) {
    if (has_constraint(parameter, constraint))
        return 1;
    for (; evidence; evidence = evidence->next)
        if (evidence->parameter == index && evidence->constraint == constraint)
            return 1;
    return 0;
}

static int implies_builtin_constraint(TypeParameter *required, unsigned index,
                                      Constraint constraint, ConstraintEvidence *evidence) {
    if (constraint == OBJECT_CONSTRAINT)
        return required->object_constraint ||
               has_constraint_evidence(required, index, OBJECT_CONSTRAINT, evidence);
    if (required->object_constraint)
        return 0;
    int integer = has_constraint_evidence(required, index, INTEGER_CONSTRAINT, evidence);
    int numeric = integer || has_constraint_evidence(required, index, NUMERIC_CONSTRAINT, evidence);
    int hashable = integer || has_constraint_evidence(required, index, HASHABLE_CONSTRAINT, evidence);
    switch (constraint) {
    case VALUE_CONSTRAINT:
        return 1;
    case UNMANAGED_CONSTRAINT:
        return numeric || has_constraint_evidence(required, index, UNMANAGED_CONSTRAINT, evidence);
    case NUMERIC_CONSTRAINT:
        return numeric;
    case INTEGER_CONSTRAINT:
        return integer || (numeric && hashable && !map_key_supported(FLOAT) &&
                           !map_key_supported(FLOAT32));
    case HASHABLE_CONSTRAINT:
        return hashable;
    case OBJECT_CONSTRAINT:
        break;
    }
    return 0;
}

static TypePattern *constraint_pattern(GenericFunction *generic, TypeConstraint *constraint) {
    TypeArgument *placeholders = NULL, **tail = &placeholders;
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next) {
        *tail = allocate(sizeof(**tail));
        tail = &(*tail)->next;
    }
    Parser bound = constraint->bound;
    bound.type_parameters = combined_type_parameters(generic->parameters, generic->outer_parameters);
    bound.type_arguments = combined_type_arguments(placeholders, generic->outer_arguments);
    bound.generic_inference_count = generic->signature.type_count;
    return parse_type_pattern(&bound, 0);
}

static Class *pattern_class(TypePattern *pattern) {
    if (pattern->parameter || pattern->owner_argument || pattern->nullable || pattern->ownership)
        return NULL;
    if (!pattern->arguments)
        return find_class(pattern->name);
    GenericClass *generic = find_generic_class(pattern->name);
    if (!generic)
        return NULL;
    for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next)
        if (same_pattern_arguments(entry->arguments, pattern->arguments))
            return entry->type;
    return NULL;
}

static TypePattern *substitute_pattern(TypePattern *pattern, TypePattern *arguments) {
    TypePattern *source = pattern;
    if (pattern->parameter) {
        unsigned index = pattern->parameter;
        while (arguments && --index)
            arguments = arguments->next;
        if (!arguments || (pattern->nullable && arguments->nullable) ||
            (pattern->ownership && arguments->ownership))
            return NULL;
        source = arguments;
    }
    TypePattern *result = allocate(sizeof(*result));
    *result = *source;
    result->next = NULL;
    if (source != pattern) {
        if (pattern->nullable)
            result->nullable = 1;
        if (pattern->ownership)
            result->ownership = pattern->ownership;
        return result;
    }
    TypePattern **tail = &result->arguments;
    for (TypePattern *child = pattern->arguments; child; child = child->next) {
        *tail = substitute_pattern(child, arguments);
        if (!*tail)
            return NULL;
        tail = &(*tail)->next;
    }
    return result;
}

static void collect_constraint_evidence(ConstraintEvidenceContext *context,
                                        TypePattern *pattern, unsigned depth) {
    if (!pattern->arguments || depth >= 128)
        return;
    for (VisitedConstraintPattern *visited = context->visited; visited; visited = visited->next)
        if (same_type_pattern(visited->pattern, pattern))
            return;
    VisitedConstraintPattern *visited = allocate(sizeof(*visited));
    *visited = (VisitedConstraintPattern){pattern, context->visited};
    context->visited = visited;
    GenericClass *generic_class = find_generic_class(pattern->name);
    GenericStruct *generic_struct = find_generic_struct(pattern->name);
    TypeParameter *parameters = generic_class ? generic_class->parameters :
                                generic_struct ? generic_struct->parameters : NULL;
    unsigned count = 0;
    for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
        count++;
    TypeParameter *parameter = parameters;
    for (TypePattern *argument = pattern->arguments; argument; argument = argument->next) {
        collect_constraint_evidence(context, argument, depth + 1);
        if (!parameter)
            continue;
        if (argument->parameter && !argument->nullable && !argument->ownership) {
            for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next) {
                TypePattern *bound = NULL;
                if (entry->named_bound) {
                    Parser parser = entry->bound;
                    parser.type_parameters = parameters;
                    parser.type_arguments = NULL;
                    parser.generic_inference_count = count;
                    bound = substitute_pattern(parse_type_pattern(&parser, 0), pattern->arguments);
                    if (!bound)
                        continue;
                }
                int duplicate = 0;
                for (ConstraintEvidence *prior = context->evidence; prior; prior = prior->next)
                    if (prior->parameter == argument->parameter &&
                        prior->constraint == entry->constraint &&
                        ((!prior->bound && !bound) ||
                         (prior->bound && bound && same_type_pattern(prior->bound, bound)))) {
                        duplicate = 1;
                        break;
                    }
                if (!duplicate) {
                    ConstraintEvidence *evidence = allocate(sizeof(*evidence));
                    *evidence = (ConstraintEvidence){argument->parameter, entry->constraint,
                                                     bound, context->evidence};
                    context->evidence = evidence;
                    if (bound)
                        collect_constraint_evidence(context, bound, depth + 1);
                }
            }
        }
        parameter = parameter->next;
    }
    if (generic_class && !generic_class->interface_type) {
        Parser header = generic_class->body;
        header.type_parameters = parameters;
        header.type_arguments = NULL;
        header.generic_inference_count = count;
        if (take(&header, "extends")) {
            TypePattern *base = substitute_pattern(parse_type_pattern(&header, 0), pattern->arguments);
            if (base)
                collect_constraint_evidence(context, base, depth + 1);
        }
        if (take(&header, "implements")) {
            do {
                TypePattern *interface = substitute_pattern(parse_type_pattern(&header, 0),
                                                            pattern->arguments);
                if (interface)
                    collect_constraint_evidence(context, interface, depth + 1);
            } while (take(&header, ","));
        }
    }
}

static int implies_named_bound_depth(TypePattern *required, TypePattern *implementation, unsigned depth) {
    if (same_type_pattern(required, implementation))
        return 1;
    Class *actual = pattern_class(required), *expected = pattern_class(implementation);
    if (actual && expected && actual->ordered && expected->ordered &&
        (expected->interface_type ? implements_interface(actual, expected) :
                                    is_subclass(actual, expected)))
        return 1;
    if (!required->arguments || depth >= 128)
        return 0;
    GenericClass *generic = find_generic_class(required->name);
    if (!generic || generic->interface_type)
        return 0;
    Parser header = generic->body;
    header.type_parameters = generic->parameters;
    header.type_arguments = NULL;
    header.generic_inference_count = 0;
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next)
        header.generic_inference_count++;
    if (take(&header, "extends")) {
        TypePattern *base = substitute_pattern(parse_type_pattern(&header, 0), required->arguments);
        if (base && implies_named_bound_depth(base, implementation, depth + 1))
            return 1;
    }
    if (take(&header, "implements")) {
        do {
            TypePattern *interface = substitute_pattern(parse_type_pattern(&header, 0),
                                                        required->arguments);
            if (interface && implies_named_bound_depth(interface, implementation, depth + 1))
                return 1;
        } while (take(&header, ","));
    }
    return 0;
}

static int implies_named_bound(TypePattern *required, TypePattern *implementation) {
    return implies_named_bound_depth(required, implementation, 0);
}

GenericConstraintRelation generic_method_constraints_relation(Function *required, Function *implementation) {
    GenericFunction *a = generic_method_template(required), *b = generic_method_template(implementation);
    if (!a || !b || a->signature.type_count != b->signature.type_count)
        return GENERIC_CONSTRAINTS_INCOMPATIBLE;
    GenericConstraintRelation relation = GENERIC_CONSTRAINTS_COMPATIBLE;
    ConstraintEvidenceContext context = {0};
    for (TypeParameter *parameter = a->parameters; parameter; parameter = parameter->next)
        for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next)
            if (entry->named_bound)
                collect_constraint_evidence(&context, constraint_pattern(a, entry), 0);
    TypeParameter *source = a->parameters, *target = b->parameters;
    unsigned index = 1;
    for (; source && target; source = source->next, target = target->next, index++) {
        for (TypeConstraint *constraint = target->constraints; constraint; constraint = constraint->next) {
            if (!constraint->named_bound) {
                if (!implies_builtin_constraint(source, index, constraint->constraint, context.evidence))
                    return GENERIC_CONSTRAINTS_INCOMPATIBLE;
                continue;
            }
            if (!source->object_constraint)
                return GENERIC_CONSTRAINTS_INCOMPATIBLE;
            TypePattern *wanted = constraint_pattern(b, constraint);
            int matched = 0;
            for (TypeConstraint *entry = source->constraints; entry; entry = entry->next) {
                if (entry->named_bound &&
                    implies_named_bound(constraint_pattern(a, entry), wanted)) {
                    matched = 1;
                    break;
                }
            }
            for (ConstraintEvidence *evidence = context.evidence; !matched && evidence; evidence = evidence->next)
                if (evidence->parameter == index && evidence->bound &&
                    implies_named_bound(evidence->bound, wanted))
                    matched = 1;
            if (!matched)
                relation = GENERIC_CONSTRAINTS_UNKNOWN;
        }
    }
    return relation;
}

Function *specialize_method_call(Expression *call, Function *method, TypeArgument *arguments) {
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (&generic->signature.function == method && method->generic_template)
            return specialize_generic(call, arguments, generic);
    fail("unknown generic method '%s'", call->token.text);
    return NULL;
}

void specialize_functions(void) {
    /* Parsing a specialization can append explicit calls to the work list. */
    while (*next_type_use || *next_generic_call) {
        if (*next_type_use) {
            GenericTypeUse *use = *next_type_use;
            next_type_use = &use->next;
            if (use->structure || find_generic_struct(use->name))
                resolve_generic_struct(use);
            else
                resolve_generic_class(use);
        } else {
            Expression *call = *next_generic_call;
            next_generic_call = &call->next_generic_call;
            if (find_generic_struct(call->token))
                call->token = register_generic_type(call->token, call->type_arguments);
            else
                specialize_call(call, call->type_arguments);
        }
    }
}

void parse_program(Parser *p) {
    ensure_builtin_exception("EnumConversionError");
    ensure_builtin_exception("ConversionError");
    ensure_builtin_exception("InvalidCastException");
    Function **tail = &functions;
    Class **class_tail = &classes;
    while (*tail)
        tail = &(*tail)->next;
    while (*class_tail)
        class_tail = &(*class_tail)->next;
    advance(p);
    parse_headers(p);
    while (p->token.kind != END) {
        int exported = take(p, "public");
        if (take(p, "extern")) {
            if (exported)
                fail("external functions are private to their module");
            *tail = parse_external(p);
            tail = &(*tail)->next;
            continue;
        }
        if (take(p, "exception")) {
            parse_exception(p, exported);
            continue;
        }
        if (take(p, "enum")) {
            parse_enum(p, exported, 0);
            continue;
        }
        if (take(p, "flags")) {
            parse_enum(p, exported, 1);
            continue;
        }
        if (take(p, "struct")) {
            parse_struct(p, exported);
            continue;
        }
        if (take(p, "alias")) {
            parse_callable_alias(p, exported);
            continue;
        }
        int abstract_class = take(p, "abstract");
        if (abstract_class || equal(p->token.text, "class")) {
            require(p, "class");
            Token name = parse_name(p, 0);
            require_visible(name, exported);
            if (equal(p->token.text, "<")) {
                parse_generic_class(p, name, exported, 0, abstract_class);
                continue;
            }
            if (find_generic_class(name))
                fail("duplicate class '%s'", name.text);
            Class *class_type = allocate(sizeof(*class_type));
            class_type->name = name;
            class_type->abstract_class = abstract_class;
            class_type->exported = exported;
            parse_class_body(p, class_type);
            *class_tail = class_type;
            class_tail = &class_type->next;
            continue;
        }
        if (take(p, "interface")) {
            Token name = parse_name(p, 0);
            require_visible(name, exported);
            if (equal(p->token.text, "<")) {
                parse_generic_class(p, name, exported, 1, 0);
                continue;
            }
            if (find_generic_class(name))
                fail("duplicate interface '%s'", name.text);
            *class_tail = allocate(sizeof(**class_tail));
            (*class_tail)->name = name;
            (*class_tail)->exported = exported;
            parse_interface_body(p, *class_tail);
            class_tail = &(*class_tail)->next;
            continue;
        }
        if (starts_generic(p)) {
            parse_generic(p, exported, NULL, NULL, 0, 0);
            continue;
        }
        *tail = parse_function(p, NULL, 0, 0);
        (*tail)->exported = exported;
        require_visible((*tail)->name, exported);
        tail = &(*tail)->next;
    }
}
