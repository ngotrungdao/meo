#ifndef VO4_PARSER_GENERIC_INTERNAL_H
#define VO4_PARSER_GENERIC_INTERNAL_H

#include "parser_internal.h"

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

TypeParameter *parser_combined_type_parameters(TypeParameter *method, TypeParameter *outer);
TypeArgument *parser_combined_type_arguments(TypeArgument *method, TypeArgument *outer);
GenericFunction *parser_generic_method_template(Function *method);
void parser_reset_generic_constraints(void);
void parser_register_bound_declaration(TypeConstraint *constraint);
void parser_validate_type_arguments(Token use, TypeParameter *parameter, TypeArgument *arguments,
                                    TypeParameter *scope, TypeArgument *scope_arguments, int check_bounds);

#endif
