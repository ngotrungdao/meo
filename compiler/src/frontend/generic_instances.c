#include "parser_generic_internal.h"
#include <stdio.h>
#include <string.h>

static int same_type_arguments(TypeArgument *left, TypeArgument *right);

int same_collection_referent(Token left, Token right) {
    if (!same_declaration_name(left, right))
        return 0;
    if (left.generic_type == right.generic_type)
        return 1;
    if (!left.generic_type || !right.generic_type)
        return 0;
    return same_type_arguments(left.generic_type->arguments, right.generic_type->arguments);
}


int generic_type_parts(Type type, Class *class_type, Token *name, TypeArgument **arguments) {
    StructType *structure = class_type ? NULL : struct_for_type(base_value_type(type));
    if (structure && structure->endpoint_message) {
        *name = (Token){NAME, structure->sender ? "Sender" : "Receiver"};
        *arguments = structure->endpoint_message;
        return 1;
    }
    Specialization *entry = class_type ? class_type->generic_instance :
                            structure ? structure->generic_instance : NULL;
    if (!entry)
        return 0;
    *name = entry->name;
    *arguments = entry->arguments;
    return 1;
}

/* Structs and callable aliases share a budget, as do classes and
   interfaces, and functions and methods. Cache hits never consume it. */
enum { SPECIALIZATION_LIMIT = 1024 };
typedef struct PendingCall {
    Expression *call;
    Specialization *parent;
    struct PendingCall *next;
} PendingCall;


Specialization *set_specialization_context(Specialization *entry) {
    Specialization *previous = meo_context->active;
    meo_context->active = entry;
    return previous;
}

void seal_specializations(void) {
    meo_context->specializations_sealed = 1;
}

Token inferred_type_use(Token name, TypeArgument *arguments) {
    GenericTypeUse *use = allocate(sizeof(*use));
    use->name = name;
    use->arguments = arguments;
    use->parent = meo_context->active;
    name.generic_type = use;
    return name;
}

Token register_generic_type(Token name, TypeArgument *arguments) {
    name = inferred_type_use(name, arguments);
    *meo_context->type_use_tail = name.generic_type;
    meo_context->type_use_tail = &name.generic_type->next;
    return name;
}

void queue_generic_call(Expression *call) {
    PendingCall *pending = allocate(sizeof(*pending));
    pending->call = call;
    pending->parent = meo_context->active;
    *meo_context->generic_call_tail = pending;
    meo_context->generic_call_tail = &pending->next;
}

/* A value type can be reserved before its argument names resolve. */
static int same_type_arguments(TypeArgument *left, TypeArgument *right) {
    while (left && right) {
        if (left->type && right->type) {
            if (!argument_matches(left, right->type, right->class_type, right->list_type))
                return 0;
        } else if (left->unresolved_name.text && right->unresolved_name.text) {
            if (!same_collection_referent(left->unresolved_name, right->unresolved_name))
                return 0;
        } else {
            TypeArgument *unresolved = left->type ? right : left;
            TypeArgument *resolved = left->type ? left : right;
            if (resolved->list_type || !unresolved->unresolved_name.text)
                return 0;
            /* Comparing keys must never intern another specialization. */
            StructType *value = struct_for_type(resolved->type);
            if (!value && !resolved->class_type)
                return 0;
            Token name = value ? value->name : resolved->class_type->name;
            GenericTypeUse instance = {0};
            if (generic_type_parts(resolved->type, resolved->class_type, &name, &instance.arguments))
                name.generic_type = &instance;
            if (!same_collection_referent(unresolved->unresolved_name, name))
                return 0;
        }
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

/* The parent is the first request that created this instance. Walk
   backwards without allocating even when the compiler budget is exhausted. */
static void specialization_limit(InstanceKind kind, Token use, Specialization *parent) {
    static const char *const labels[] = {"generic struct", "generic class", "generic"};
    char chain[512] = "";
    size_t used = 0;
    for (unsigned i = 0; parent && i < 8; ++i, parent = parent->parent) {
        int n = snprintf(chain + used, sizeof chain - used, " <- %.36s#%u",
                         parent->name.text, parent->id);
        if (n < 0 || (size_t)n >= sizeof chain - used)
            break;
        used += (size_t)n;
    }
    locate(use);
    fail("%s specialization limit exceeded (%d) while expanding '%s'%s%s",
         labels[kind], SPECIALIZATION_LIMIT, use.text, chain, parent ? " <- ..." : "");
}

/* Classes and functions have declaration-local caches. Forward struct
   references share a module-qualified cache until their templates exist. */
static Specialization *specialization(Specialization **entries, InstanceKind kind,
                                      Token name, Token use, TypeArgument *arguments,
                                      Specialization *parent) {
    for (Specialization *entry = *entries; entry; entry = entry->next)
        if (same_declaration_name(entry->name, name) &&
            same_type_arguments(entry->arguments, arguments))
            return entry;
    if (meo_context->specializations_sealed)
        fatal_error("internal error: late specialization of '%s'", name.text);
    if (meo_context->counts[kind] >= SPECIALIZATION_LIMIT)
        specialization_limit(kind, use, parent);
    Specialization *entry = allocate(sizeof(*entry));
    entry->name = name;
    entry->first_use = use.range;
    entry->arguments = arguments;
    entry->id = ++meo_context->counts[kind];
    entry->parent = parent;
    entry->next = *entries;
    *entries = entry;
    return entry;
}

static Token specialization_name(Token name, unsigned id) {
    size_t length = strlen(name.text) + 16;
    char *symbol = allocate(length);
    snprintf(symbol, length, "%s#%u", name.text, id);
    name.text = symbol;
    return name;
}

/* Reserve the value type while parsing, before its template or imported
   module is necessarily available. All spellings of the same tuple reuse it. */
StructType *intern_generic_struct(GenericTypeUse *use) {
    if (use->structure)
        return use->structure;
    Token name = use->name;
    GenericStruct *generic = parser_find_generic_struct(name);
    TypeParameter *parameter = generic ? generic->parameters : NULL;
    for (TypeArgument *argument = use->arguments; argument; argument = argument->next) {
        if (argument->unresolved_name.text && !argument->type &&
            generic && (!generic->callable || (parameter && !(parameter->capabilities & OBJECT_CONSTRAINT))))
            argument->type = intern_struct(argument->unresolved_name)->type;
        if (parameter)
            parameter = parameter->next;
    }
    Specialization *entry = specialization(&meo_context->struct_specializations, VALUE_INSTANCE,
                                            name, name, use->arguments, use->parent);
    if (entry->result.structure)
        return use->structure = entry->result.structure;
    Token synthetic = specialization_name(name, entry->id);
    synthetic.qualified = token_module(name);
    StructType *structure = intern_struct(synthetic);
    structure->external_use = (Token){0};
    entry->result.structure = structure;
    structure->generic_instance = entry;
    return use->structure = structure;
}

StructType *resolve_generic_struct(GenericTypeUse *use) {
    Token name = use->name;
    GenericStruct *generic = parser_find_generic_struct(name);
    locate(name);
    if (!generic)
        fail("unknown generic struct '%s'", name.text);
    require_visible(name, generic->exported);
    StructType *structure = intern_generic_struct(use);
    parser_validate_type_arguments(name, generic->parameters, use->arguments);
    if (structure->defined)
        return structure;

    Specialization *previous = set_specialization_context(structure->generic_instance);
    parser_check_named_bounds(name, generic->parameters, use->arguments, NULL, NULL);
    const char *symbol = structure->name.text;
    structure->name = generic->name;
    structure->name.text = symbol;
    structure->exported = generic->exported;
    Parser body = generic->body;
    body.type_parameters = generic->parameters;
    body.type_arguments = use->arguments;
    locate(body.token);
    if (generic->callable)
        parser_callable_signature(&body, structure);
    else
        parser_struct_body(&body, structure);
    meo_context->active = previous;
    return structure;
}

Class *resolve_generic_class(GenericTypeUse *use) {
    if (use->type)
        return use->type;
    Token name = use->name;
    locate(name);
    GenericClass *generic = parser_find_generic_class(name);
    if (!generic)
        fail("unknown generic class '%s'", name.text);
    require_visible(name, generic->exported);
    parser_validate_type_arguments(name, generic->parameters, use->arguments);
    Specialization *entry = specialization(&generic->specializations, CLASS_INSTANCE,
                                            generic->name, name, use->arguments, use->parent);
    if (entry->result.class_type)
        return use->type = entry->result.class_type;
    Class *class_type = allocate(sizeof(*class_type));
    entry->result.class_type = class_type;
    class_type->name = specialization_name(generic->name, entry->id);
    class_type->generic_instance = entry;
    class_type->interface_type = generic->interface_type;
    class_type->abstract_class = generic->abstract_class;
    class_type->exported = generic->exported;
    Class **tail = &meo_context->classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = use->type = class_type;
    Specialization *previous = set_specialization_context(entry);

    parser_check_named_bounds(name, generic->parameters, use->arguments, NULL, NULL);
    Parser body = generic->body;
    body.type_parameters = generic->parameters;
    body.type_arguments = use->arguments;
    locate(body.token);
    if (generic->interface_type)
        parser_interface_body(&body, class_type);
    else {
        body.generic_class_body = 1;
        parser_class_body(&body, class_type);
    }
    meo_context->active = previous;
    return class_type;
}

static Function *specialize_generic(Expression *call, TypeArgument *arguments, GenericFunction *generic) {
    locate(call->token);
    if (!generic)
        fail("unknown generic function '%s'", call->token.text);
    if (meo_context->specializations_sealed)
        fatal_error("internal error: unresolved generic call '%s' during lowering", call->token.text);
    if (!generic->signature.function.generic_template)
        require_visible(call->token, generic->exported);
    parser_validate_type_arguments(call->token, generic->parameters, arguments);
    Specialization *entry = specialization(&generic->specializations, FUNCTION_INSTANCE,
                                            generic->name, call->token, arguments, meo_context->active);
    if (entry->result.function)
        return call->specialization = entry->result.function;
    Function *function = allocate(sizeof(*function));
    entry->result.function = call->specialization = function;
    function->name = generic->name;
    function->exported = generic->exported;
    function->owner = generic->signature.function.owner;
    function->struct_owner = generic->signature.function.struct_owner;
    function->static_method = generic->signature.function.static_method;
    function->protected_member = generic->signature.function.protected_member;
    function->mutates_receiver = generic->signature.function.mutates_receiver;
    function->generic_origin = &generic->signature.function;
    function->generic_instance = entry;
    function->abstract_method = generic->signature.function.abstract_method;
    if (function->abstract_method || function->generic_origin->declares_virtual ||
        function->generic_origin->declares_override)
        function->virtual_root = function;
    Function **tail = &meo_context->functions;
    while (*tail)
        tail = &(*tail)->next;
    *tail = function;
    Specialization *previous = set_specialization_context(entry);
    parser_check_named_bounds(call->token, generic->parameters, arguments,
                              generic->outer_parameters, generic->outer_arguments);

    Parser result = generic->result;
    result.type_parameters = parser_combined_type_parameters(generic->parameters, generic->outer_parameters);
    result.type_arguments = parser_combined_type_arguments(arguments, generic->outer_arguments);
    locate(result.token);
    if (take(&result, "weak")) {
        function->type = WEAK;
        function->result_class_name = parser_weak_result(&result, &function->result_class);
        if (!function->result_class)
            function->result_class = require_class(function->result_class_name);
    } else {
        function->type = parser_type(&result);
    }
    Parser body = generic->body;
    body.type_parameters = result.type_parameters;
    body.type_arguments = result.type_arguments;
    locate(body.token);
    parser_function_body(&body, function, function->abstract_method);
    locate(function->name);
    for (Binding *binding = function->parameters; binding; binding = binding->next)
        resolve_parameter(function, binding);
    meo_context->active = previous;
    return function;
}

Function *specialize_call(Expression *call, TypeArgument *arguments) {
    return specialize_generic(call, arguments, parser_find_generic_function(call->token));
}

GenericFunction *parser_generic_method_template(Function *method) {
    for (GenericFunction *generic = meo_context->generics; generic; generic = generic->next)
        if (&generic->signature.function == method && method->generic_template)
            return generic;
    return NULL;
}

GenericSignature *generic_method_signature(Function *method) {
    GenericFunction *generic = parser_generic_method_template(method);
    return generic ? &generic->signature : NULL;
}

Function *specialize_method_call(Expression *call, Function *method, TypeArgument *arguments) {
    GenericFunction *generic = parser_generic_method_template(method);
    if (generic)
        return specialize_generic(call, arguments, generic);
    fail("unknown generic method '%s'", call->token.text);
    return NULL;
}

void specialize_functions(void) {
    /* Parsing a specialization can append explicit calls to the work list. */
    while (*meo_context->next_type_use || *meo_context->next_generic_call) {
        if (*meo_context->next_type_use) {
            GenericTypeUse *use = *meo_context->next_type_use;
            meo_context->next_type_use = &use->next;
            if (use->structure || parser_find_generic_struct(use->name))
                resolve_generic_struct(use);
            else
                resolve_generic_class(use);
        } else {
            PendingCall *pending = *meo_context->next_generic_call;
            meo_context->next_generic_call = &pending->next;
            Expression *call = pending->call;
            Specialization *previous = set_specialization_context(pending->parent);
            if (parser_find_generic_struct(call->token))
                call->token = register_generic_type(call->token, call->type_arguments);
            else
                specialize_call(call, call->type_arguments);
            meo_context->active = previous;
        }
    }
}

