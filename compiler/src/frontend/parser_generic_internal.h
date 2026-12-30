#ifndef MEO_PARSER_GENERIC_INTERNAL_H
#define MEO_PARSER_GENERIC_INTERNAL_H

#include "parser_internal.h"

typedef enum {
    ANY_CONSTRAINT = 0,
    VALUE_CONSTRAINT = 1 << 0,
    OBJECT_CONSTRAINT = 1 << 1,
    UNMANAGED_CONSTRAINT = 1 << 2,
    NUMERIC_CONSTRAINT = 1 << 3,
    INTEGER_CONSTRAINT = 1 << 4,
    HASHABLE_CONSTRAINT = 1 << 5,
    MESSAGE_CONSTRAINT = 1 << 6
} Constraint;

typedef struct TypeConstraint {
    Constraint constraint;
    Parser bound;
    int named_bound;
    struct TypeConstraint *next;
    TypePattern *pattern;
} TypeConstraint;

struct TypeParameter {
    Token name;
    TypeParameter *next;
    TypeConstraint *constraints;
    unsigned capabilities, iterable_items[2];
    Token item_names[2];
};

unsigned implied_constraints(unsigned constraints);
Constraint take_builtin_constraint(Parser *p);
typedef struct {
    Constraint kind;
    const char *name, *requirement;
} BuiltinConstraint;
const BuiltinConstraint *builtin_constraint(Constraint kind);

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

typedef struct DeferredFieldType {
    Token name;
    struct DeferredFieldType *next;
} DeferredFieldType;

typedef struct GenericClass {
    Token name;
    Parser body;
    TypeParameter *parameters;
    DeferredFieldType *field_types;
    Specialization *specializations;
    int exported, interface_type, abstract_class, noncopyable;
    struct GenericClass *next;
} GenericClass;

void parser_deferred_field(Parser *p, GenericClass *owner);

/* Callable aliases use the shared value type specialization table. */
typedef struct GenericAlias {
    Token name;
    Parser body;
    TypeParameter *parameters;
    int exported;
    struct GenericAlias *next;
} GenericAlias;

struct GenericTypeUse {
    Token name;
    TypeArgument *arguments;
    Class *type;
    StructType *structure;
    Specialization *parent;
    GenericTypeUse *next;
};

/* Declaration lookup and the two submission points for parsed uses. */
GenericFunction *parser_find_generic_function(Token name);
Token register_generic_type(Token name, TypeArgument *arguments);
void queue_generic_call(Expression *call);

TypeParameter *parser_combined_type_parameters(TypeParameter *method, TypeParameter *outer);
TypeArgument *parser_combined_type_arguments(TypeArgument *method, TypeArgument *outer);
GenericFunction *parser_generic_method_template(Function *method);
void check_named_constraint(Token use, Token bound, Class *actual, Class *required);
void normalize_constraints(TypeParameter *parameter);
void parser_register_bounds(TypeParameter *parameters, TypeParameter *outer);
void validate_bound_patterns(TypeParameter *parameters, TypeParameter *outer);
void parser_validate_type_arguments(Token use, TypeParameter *parameters, TypeArgument *arguments);
void parser_check_named_bounds(Token use, TypeParameter *parameters, TypeArgument *arguments,
                               TypeParameter *outer, TypeArgument *outer_arguments);

#endif
