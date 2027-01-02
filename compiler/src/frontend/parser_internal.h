#ifndef MEO_PARSER_INTERNAL_H
#define MEO_PARSER_INTERNAL_H

#include "core/compiler_internal.h"

/* Exclude trivia skipped while obtaining the next lookahead token. */
static inline SourceRange consumed(Parser *p, SourceRange first) {
    first.end = p->previous_end;
    return first;
}

enum { COALESCE_PRECEDENCE = 1, PREFIX_PRECEDENCE = 12 };
const char *infix_shift(Parser *p);
int infix_precedence(const char *spelling);
int advance_header(Parser *p);
const char *identifier_end(const char *start);

/* Ordinary non-owner bindings cannot store runtime owners. Resource fields
   also require the exact contract and embed checks in parser_binding. */
static inline void check_runtime_storage(RuntimeType runtime, int has_contract) {
    ReferenceTraits traits = reference_traits(LIST_NONE, runtime);
    if (traits.kind == REF_RUNTIME && !(has_contract && (traits.capabilities & REF_RESOURCE_FIELD)))
        fail("%s is currently supported only as a strong local", traits.name);
}

static inline int take(Parser *p, const char *text) {
    if (!equal(p->token.text, text))
        return 0;
    Token consumed_token = p->token;
    advance(p);
    /* Every list production, including generic replay, consumes commas here. */
    if (text[0] == ',' && !text[1] &&
        (equal(p->token.text, ")") || equal(p->token.text, "}") ||
         equal(p->token.text, "]") || equal(p->token.text, ">")))
        syntax_error(consumed_token, "trailing comma is not allowed");
    return 1;
}

static inline int take_runtime(Parser *p, RuntimeType expected) {
    return take(p, runtime_traits(expected).name);
}

static inline void require(Parser *p, const char *text) {
    if (equal(text, "{") && equal(p->token.text, "=>"))
        syntax_error(p->token, "use a braced body, '=>' is for switch expressions");
    if (!take(p, text))
        syntax_error(p->token, "expected '%s', got '%s'", text, p->token.text);
}

Token parser_symbol(Parser *p);
static inline const char *parser_binding_name(Parser *p, Binding *binding) {
    Token name = parser_symbol(p);
    binding->declaration = name;
    return name.text;
}
Token parser_named_type(Parser *p);
Type parser_type(Parser *p);
Type parser_receive_result(Parser *p);
void parser_check_value_suffix(Parser *p);
Token contextual_constructor(Token name, Token destination);
static inline void parser_require_constructible_name(Parser *p) {
    if (equal(p->token.text, "Isolate"))
        fail("Isolate<T> requires an isolate initializer");
    if (equal(p->token.text, "Task"))
        fail("Task<T> requires an async initializer");
}

Token parser_object_type(Parser *p, int *list_type, RuntimeType *runtime);
Token parser_weak_result(Parser *p, Class **class_type);
Token parser_collection_referent(Parser *p);
TypeArgument *parser_current_type_argument(Parser *p);
Type parser_current_type(Parser *p);
unsigned parser_inference_parameter_index(Parser *p);
TypePattern *parser_type_pattern(Parser *p, int object_qualifier);
int parser_skip_type(Parser *p);
int parser_deferred_type(Parser *p);
int parser_skip_type_list(Parser *p);
void parser_check_disabled_collection(Parser *p);
int parser_starts_collection(Parser *p);
TypeArgument *parser_type_list(Parser *p, int call);
Token parser_generic_suffix(Parser *p, Token name);
void parser_type_arguments(Parser *p, Expression *call);
int parser_starts_type_arguments(Parser *p);
int parser_starts_bound_method_type_arguments(Parser *p);
int parser_starts_generic_type_receiver(Parser *p);
void parser_arguments(Parser *p, Expression *call, int depth);
int parser_starts_lambda(Parser *p);
void parser_function_body(Parser *p, Function *function, int abstract_method);
char parser_role(Parser *p);
void parser_binding(Parser *p, Binding *binding, int allow_embedded, char role);
Statement *parser_statement(Parser *p, int depth);
Statement *parser_block(Parser *p, int depth);
SwitchArm *parser_switch_arms(Parser *p, int expression, int depth);
void parser_function_parameters(Parser *p, Function *function);
Function *parser_function(Parser *p, Class *owner, int constructor, int abstract_method);
Function *parser_top_level_function(Parser *p);
Function *parser_c_export_function(Parser *p);
int parser_starts_method(Parser *p);
void parser_class_body(Parser *p, Class *class_type);
void parser_interface_body(Parser *p, Class *interface_type);
void parser_exception(Parser *p, int exported);
void parser_enum(Parser *p, int exported, int flags);
void parser_callable_signature(Parser *p, StructType *callable);
int parser_starts_generic(Parser *p);
Function *parser_generic(Parser *p, int exported, Class *owner,
                         int static_method, int abstract_method);
struct GenericAlias *parser_find_generic_alias(Token name);
struct GenericClass *parser_find_generic_class(Token name);
void parser_generic_class(Parser *p, Token name, int exported, int interface_type,
                          int abstract_class, int noncopyable);
Token *parser_final(Parser *p);
void parser_record(Parser *p, int exported);
void parser_native_struct(Parser *p);
void parser_callable_alias(Parser *p, int exported);
Function *parser_external(Parser *p);
int parser_portable_c_name(const char *name);
void parser_headers(Parser *p);
void parser_predeclare_callables(Parser parser);
void parser_declarations(Parser *p);
int parser_enum_backing(Parser *p);
void parser_require_type_arity(Token use, unsigned arguments, unsigned parameters);
void parser_require_nonnullable_bound(Token use, int nullable);
void parser_require_nonchannel(Token use);
uint64_t parser_enum_member_value(Parser *p, int backing, int has_previous, uint64_t previous);

#endif
