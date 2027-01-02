#include "core/compiler_internal.h"
#include <stdio.h>
#include <string.h>

static int check(int condition, const char *description) {
    if (!condition)
        fprintf(stderr, "generic pattern: %s\n", description);
    return condition;
}

static int check_patterns(void) {
    const char *source =
        "module app; import other; "
        "class Node {} class WeakItem {} interface Mark<T : value> {} "
        "interface Readable {} class Parent {} class Child extends Parent implements Readable {} "
        "interface GenericReader<X : object> {} "
        "class GenericParent<X : object> {} "
        "class GenericChild<X : object> extends GenericParent<X> implements GenericReader<X> {} "
        "class GenericGrandchild<X : object> extends GenericChild<X> {} "
        "class Owner<X : object> { "
        "Pair<U, V> apply<U : value, V : value>("
        "Pair<U, V> pairValue, weak List<U> listView, weak Map<U, V> mapView, "
        "weak X ownerView, U optionalValue, {V namedValue}) { return pairValue; } "
        "Pair<Pair<U, V>, V> nested<U : value, V : value>("
        "Pair<Pair<V, U>, V> pairValue) { return pairValue; } "
        "void bound<T : GenericReader<X>>() {} "
        "int64 inspect<U : object>(weak List<weak Node> listView, "
        "weak Map<int64, embed Node> mapView, weak other.Item itemView, weak U objectView) { return 0; } "
        "} "
        "class Compare<X : object> { "
        "Pair<A, B> apply<A : value, B : value>("
        "Pair<A, B> pairValue, weak List<A> listView, weak Map<A, B> mapView, "
        "weak Node ownerView, A optionalValue, {B namedValue}) { return pairValue; } "
        "Pair<A, B> swapped<A : value, B : value>("
        "Pair<B, A> pairValue, weak List<A> listView, weak Map<A, B> mapView, "
        "weak Node ownerView, A optionalValue, {B namedValue}) { return pairValue; } "
        "Pair<A, B> wrongParameter<A : value, B : value>("
        "Pair<A, B> pairValue, weak List<A> listView, weak Map<A, B> mapView, "
        "weak Node ownerView, B optionalValue, {B namedValue}) { return pairValue; } "
        "Pair<A, B> renamed<A : value, B : value>("
        "Pair<A, B> pairValue, weak List<A> listView, weak Map<A, B> mapView, "
        "weak Node ownerView, A optionalValue, {B otherValue}) { return pairValue; } "
        "Pair<B, A> result<A : value, B : value>("
        "Pair<A, B> pairValue, weak List<A> listView, weak Map<A, B> mapView, "
        "weak Node ownerView, A optionalValue, {B namedValue}) { return pairValue; } "
        "void bound<U : GenericReader<Node>>() {} "
        "int64 objectList<U : object>(weak List<embed Node> listView, "
        "weak Map<int64, embed Node> mapView, weak other.Item itemView, weak U objectView) { return 0; } "
        "} "
        "class Holder<X : unmanaged> { "
        "X fieldValue; X value<T : value>(X inputValue, T otherValue) { return inputValue; } "
        "} "
        "alias Inner<X : unmanaged> = X Function(); "
        "class NestedHolder<X : value> { "
        "X fieldValue; X value<T : value>(X inputValue, T otherValue) { return inputValue; } "
        "} "
        "class GenericObject<X : object> { "
        "void use<T : value>(weak X inputView, T otherValue) {} } "
        "class ObjectRef { void use<T : value>(weak GenericParent<Node> inputView, T otherValue) {} } "
        "class ValueRef { "
        "Inner<int64> value<T : value>(Inner<int64> inputValue, T otherValue) { return inputValue; } } "
        "class Concrete { int64 value<T : value>(int64 inputValue, T otherValue) { return inputValue; } } "
        "class Bounds { "
        "void integer<T : integer>() {} void numeric<T : numeric>() {} "
        "void unmanaged<T : unmanaged>() {} void hashable<T : hashable>() {} "
        "void value<T : value>() {} void object<T : object>() {} "
        "void numericHash<T : numeric & hashable>() {} "
        "void list<T : value>(weak List<T> listView) {} "
        "void node<T : value>(weak Node itemView) {} "
        "void named<T : Node>() {} void renamed<U : Node>() {} "
        "void child<T : Child>() {} void parent<T : Parent>() {} void reader<T : Readable>() {} "
        "void grandchild<T : GenericGrandchild<U>, U : object>() {} "
        "void genericParent<A : GenericParent<B>, B : object>() {} "
        "void genericReader<A : GenericReader<B>, B : object>() {} "
        "void genericDifferent<A : GenericParent<Node>, B : object>() {} "
        "void dependent<T : Mark<U>, U : value>() {} "
        "void dependentRenamed<A : Mark<B>, B : value>() {} "
        "void dependentDifferent<A : Mark<int64>, B : value>() {} "
        "} "
        "T optional<T : value>(T itemValue) { return itemValue; } "
        "T named<T : value>(WeakItem itemView, T itemValue) { return itemValue; } "
        "void main() { own Owner<Node> ownerData = new Owner<Node>(); "
        "own Compare<Node> compareOwner = new Compare<Node>(); "
        "own Holder<int64> holder = new Holder<int64>(); "
        "own NestedHolder<Inner<int64>> innerOwner = new NestedHolder<Inner<int64>>(); "
        "own GenericObject<GenericParent<Node>> nestedOwner = new GenericObject<GenericParent<Node>>(); }";
    SourceUnit unit = {0};
    Parser parser = {0};
    unit.path = "generic-pattern.meo";
    parser.path = unit.path;
    parser.unit = &unit;
    parser.rest = source;
    parser.line = 1;
    parse_program(&parser);
    meo_context->entry_module = unit.module;
    SourceUnit other_unit = {0};
    Parser other_parser = {0};
    other_unit.path = "generic-pattern-other.meo";
    other_parser.path = other_unit.path;
    other_parser.unit = &other_unit;
    other_parser.rest = "module lib; import app; class Node {} class Check { "
                        "void list<U : value>(weak List<U> listView) {} "
                        "void node<U : value>(weak Node itemView) {} "
                        "void imported<U : value>(weak app.Node itemView) {} }";
    other_parser.line = 1;
    parse_program(&other_parser);
    specialize_functions();

    Class *owner = NULL, *compare = NULL, *concrete = NULL, *bounds = NULL, *cross_module = NULL;
    Class *parent = NULL, *child = NULL, *readable = NULL;
    Class *generic_object = NULL, *object_ref = NULL, *value_ref = NULL;
    Class *holder = NULL, *nested_holder = NULL;
    for (Class *candidate = meo_context->classes; candidate; candidate = candidate->next)
        if (candidate->generic_instance && !strncmp(candidate->name.text, "Owner#", 6))
            owner = candidate;
        else if (candidate->generic_instance && !strncmp(candidate->name.text, "Compare#", 8))
            compare = candidate;
        else if (candidate->generic_instance && !strncmp(candidate->name.text, "Holder#", 7))
            holder = candidate;
        else if (candidate->generic_instance && !strncmp(candidate->name.text, "NestedHolder#", 13))
            nested_holder = candidate;
        else if (!strcmp(candidate->name.text, "Concrete"))
            concrete = candidate;
        else if (!strcmp(candidate->name.text, "Bounds"))
            bounds = candidate;
        else if (!strcmp(candidate->name.text, "Check"))
            cross_module = candidate;
        else if (!strcmp(candidate->name.text, "Parent"))
            parent = candidate;
        else if (!strcmp(candidate->name.text, "Child"))
            child = candidate;
        else if (!strcmp(candidate->name.text, "Readable"))
            readable = candidate;
        else if (candidate->generic_instance && !strncmp(candidate->name.text, "GenericObject#", 14))
            generic_object = candidate;
        else if (!strcmp(candidate->name.text, "ObjectRef"))
            object_ref = candidate;
        else if (!strcmp(candidate->name.text, "ValueRef"))
            value_ref = candidate;
    if (!check(owner && compare && concrete && bounds && cross_module &&
               parent && child && readable && child->interfaces &&
               generic_object && object_ref && value_ref,
               "missing class or specialization"))
        return 1;
    child->base = parent;
    child->interfaces->type = readable;
    child->ordered = parent->ordered = readable->ordered = 1;
    GenericSignature *signature = generic_method_signature(find_method(owner, "apply"));
    if (!check(signature != NULL, "missing method signature"))
        return 1;
    TypePattern *result = signature->result_pattern;
    if (!check(result && !strcmp(result->name.text, "Pair") &&
               result->arguments && result->arguments->parameter == 1 &&
               result->arguments->next && result->arguments->next->parameter == 2 &&
               !result->arguments->next->next, "result type arguments"))
        return 1;
    Binding *parameter = signature->function.parameters;
    TypePattern *pattern = parameter->type_pattern;
    if (!check(pattern && pattern->arguments && pattern->arguments->parameter == 1 &&
               pattern->arguments->next && pattern->arguments->next->parameter == 2,
               "generic type parameter"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && !strcmp(pattern->name.text, "List") && pattern->arguments &&
               pattern->arguments->parameter == 1, "list element parameter"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && !strcmp(pattern->name.text, "Map") && pattern->arguments &&
               pattern->arguments->parameter == 1 && pattern->arguments->next &&
               pattern->arguments->next->parameter == 2, "map argument positions"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->owner_argument && pattern->owner_argument->class_type &&
               !strcmp(pattern->owner_argument->class_type->name.text, "Node"),
               "enclosing type argument"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->parameter == 1 && !pattern->nullable,
               "plain value type parameter"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->parameter == 2 && parameter->named_parameter &&
               !parameter->next, "named parameter"))
        return 1;

    signature = generic_method_signature(find_method(owner, "nested"));
    if (!check(signature && signature->result_pattern &&
               signature->result_pattern->arguments &&
               signature->result_pattern->arguments->arguments &&
               signature->result_pattern->arguments->arguments->parameter == 1 &&
               signature->result_pattern->arguments->arguments->next &&
               signature->result_pattern->arguments->arguments->next->parameter == 2,
               "nested result parameter positions"))
        return 1;
    pattern = signature->function.parameters->type_pattern;
    if (!check(pattern && pattern->arguments && pattern->arguments->arguments &&
               pattern->arguments->arguments->parameter == 2 &&
               pattern->arguments->arguments->next &&
               pattern->arguments->arguments->next->parameter == 1,
               "nested parameter positions"))
        return 1;

    signature = generic_method_signature(find_method(owner, "inspect"));
    if (!check(signature != NULL, "missing object method signature"))
        return 1;
    parameter = signature->function.parameters;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->arguments && pattern->arguments->ownership == WEAK &&
               !strcmp(pattern->arguments->name.text, "Node"), "weak list element"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->arguments && pattern->arguments->next &&
               pattern->arguments->next->ownership == EMBEDDED, "embedded map value"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->name.qualified == imported_module(&unit, "other") &&
               !strcmp(pattern->name.text, "Item"), "qualified type identity"))
        return 1;
    parameter = parameter->next;
    pattern = parameter->type_pattern;
    if (!check(pattern && pattern->parameter == 1 && !parameter->next,
               "object type parameter"))
        return 1;
    Token optional = {NAME, "optional", 1, unit.path, &unit};
    signature = generic_signature(optional);
    if (!check(signature && signature->result_pattern &&
               signature->result_pattern->parameter == 1 &&
               !signature->result_pattern->nullable &&
               !signature->function.parameters->type_pattern->nullable,
               "top-level generic signature"))
        return 1;
    Token named = {NAME, "named", 1, unit.path, &unit};
    signature = generic_signature(named);
    pattern = signature ? signature->function.parameters->type_pattern : NULL;
    if (!check(pattern && !pattern->ownership && !strcmp(pattern->name.text, "WeakItem"),
               "ordinary type without a role"))
        return 1;
    Function *required = find_method(owner, "apply");
    if (!check(generic_method_signature_matches(required, find_method(compare, "apply")),
               "alpha-renamed signature and enclosing class argument"))
        return 1;
    if (!check(!generic_method_signature_matches(required, find_method(compare, "swapped")) &&
               !generic_method_signature_matches(required, find_method(compare, "wrongParameter")) &&
               !generic_method_signature_matches(required, find_method(compare, "renamed")) &&
               !generic_method_signature_matches(required, find_method(compare, "result")),
               "incompatible nested, positional, named, or result type"))
        return 1;
    if (!check(!generic_method_signature_matches(find_method(owner, "inspect"),
                                                  find_method(compare, "objectList")),
               "weak versus embedded collection element"))
        return 1;
    if (!check(holder && generic_method_signature_matches(find_method(holder, "value"),
                                                          find_method(concrete, "value")),
               "enclosing value argument"))
        return 1;
    if (!check(nested_holder &&
               generic_method_signature_matches(find_method(nested_holder, "value"), find_method(value_ref, "value")) &&
               generic_method_signature_matches(find_method(generic_object, "use"),
                                                find_method(object_ref, "use")),
               "enclosing specialized alias and class arguments"))
        return 1;
    if (!check(generic_method_signature_matches(find_method(bounds, "list"),
                                                find_method(cross_module, "list")),
               "cross-module collection type"))
        return 1;
    if (!check(!generic_method_signature_matches(find_method(bounds, "node"),
                                                 find_method(cross_module, "node")) &&
               generic_method_signature_matches(find_method(bounds, "node"),
                                                find_method(cross_module, "imported")),
               "cross-module named type identity"))
        return 1;
    Function *integer = find_method(bounds, "integer"), *numeric = find_method(bounds, "numeric");
    Function *unmanaged = find_method(bounds, "unmanaged"), *hashable = find_method(bounds, "hashable");
    Function *value = find_method(bounds, "value"), *object = find_method(bounds, "object");
    Function *named_bound = find_method(bounds, "named");
    if (!check(generic_method_constraints_relation(integer, numeric) == GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(integer, unmanaged) == GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(integer, hashable) == GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(hashable, value) == GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(numeric, unmanaged) == GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "numericHash"), integer) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE,
               "broader built-in constraints"))
        return 1;
    if (!check(generic_method_constraints_relation(numeric, integer) == GENERIC_CONSTRAINTS_INCOMPATIBLE &&
               generic_method_constraints_relation(value, unmanaged) == GENERIC_CONSTRAINTS_INCOMPATIBLE &&
               generic_method_constraints_relation(hashable, unmanaged) == GENERIC_CONSTRAINTS_INCOMPATIBLE &&
               generic_method_constraints_relation(unmanaged, hashable) == GENERIC_CONSTRAINTS_INCOMPATIBLE &&
               generic_method_constraints_relation(object, value) == GENERIC_CONSTRAINTS_INCOMPATIBLE,
               "narrower or incompatible built-in constraints"))
        return 1;
    if (!check(generic_method_constraints_relation(named_bound, object) == GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(named_bound, find_method(bounds, "renamed")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(owner, "bound"),
                                                   find_method(compare, "bound")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "dependent"),
                                                   find_method(bounds, "dependentRenamed")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "dependent"),
                                                   find_method(bounds, "dependentDifferent")) ==
                   GENERIC_CONSTRAINTS_UNKNOWN &&
               generic_method_constraints_relation(find_method(bounds, "child"),
                                                   find_method(bounds, "parent")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "child"),
                                                   find_method(bounds, "reader")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "parent"),
                                                   find_method(bounds, "child")) ==
                   GENERIC_CONSTRAINTS_UNKNOWN &&
               generic_method_constraints_relation(find_method(bounds, "grandchild"),
                                                   find_method(bounds, "genericParent")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "grandchild"),
                                                   find_method(bounds, "genericReader")) ==
                   GENERIC_CONSTRAINTS_COMPATIBLE &&
               generic_method_constraints_relation(find_method(bounds, "grandchild"),
                                                   find_method(bounds, "genericDifferent")) ==
                   GENERIC_CONSTRAINTS_UNKNOWN &&
               generic_method_constraints_relation(object, named_bound) == GENERIC_CONSTRAINTS_UNKNOWN,
               "named and dependent bounds"))
        return 1;
    return 0;
}

static int check_in_context(void *unused) {
    (void)unused;
    return !check_patterns();
}

int main(void) { return !compiler_with_context(check_in_context, NULL); }
