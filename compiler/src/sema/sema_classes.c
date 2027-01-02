#include "sema_internal.h"
#include <string.h>

/* A List or Map may be empty. Only direct child fields force construction.
   Resolve leaves first so a cycle cannot exhaust the compiler's C stack. */
static void check_child_graph(Class *classes) {
    for (;;) {
        int progress = 0;
        Class *blocked = NULL;
        for (Class *c = classes; c; c = c->next) {
            if (c->finite_children) continue;
            int ready = !c->base || c->base->finite_children;
            for (Binding *f = c->fields; ready && f; f = f->next)
                if (f->type == EMBEDDED && !f->list_type && f->class_type &&
                    !f->class_type->finite_children)
                    ready = 0;
            if (ready) {
                c->finite_children = 1;
                progress = 1;
            } else blocked = c;
        }
        if (!blocked) return;
        if (!progress) {
            locate(blocked->name);
            fail("class '%s' requires an embedded ownership cycle", blocked->name.text);
        }
    }
}

static void append_ordered_classes(Class *remaining, Class **tail, int late) {
    while (remaining) {
        int progress = 0;
        for (Class **link = &remaining; *link;) {
            Class *class_type = *link;
            if (class_type->base && !class_type->base->ordered) {
                link = &class_type->next;
                continue;
            }
            *link = class_type->next;
            class_type->next = NULL;
            if (late) {
                validate_inheritance(class_type);
                validate_contracts(class_type);
            }
            class_type->ordered = 1;
            *tail = class_type;
            tail = &class_type->next;
            progress = 1;
        }
        if (!progress) {
            locate(remaining->name);
            fail("inheritance cycle involving '%s'", remaining->name.text);
        }
    }
}

void order_classes(void) {
    append_ordered_classes(meo_context->classes, &meo_context->classes, 0);
    check_child_graph(meo_context->classes);
}

int same_function_signature(Function *method, Function *inherited) {
    Binding *left = method->parameters, *right = inherited->parameters;
    if (!same_signature_type(method->type, method->result_class, inherited->type, inherited->result_class))
        return 0;
    for (; left && right; left = left->next, right = right->next)
        if (left->type != right->type || left->runtime_type != right->runtime_type ||
            !same_reference_shape(left->class_type, left->list_type, right->class_type, right->list_type) ||
            left->named_parameter != right->named_parameter ||
            (left->named_parameter && !equal(left->name, right->name)))
            return 0;
    return !left && !right;
}

static void validate_field_name(Class *base, Binding *field, const char *kind) {
    const char *name = field->name;
    if (field->protected_member && name[0] == '_')
        fail("protected %s '%s' cannot use the private prefix", kind, name);
    if (name[0] == '_') return;
    if (find_field(base, name) || find_static_field(base, name) || find_method(base, name))
        fail("%s '%s' conflicts with an inherited member", kind, name);
}

static int matching_method_signature(Function *method, Function *required) {
    if (method->generic_template != required->generic_template)
        return 0;
    return required->generic_template ? generic_method_signature_matches(method, required) :
                                        same_function_signature(method, required);
}

void validate_inheritance(Class *class_type) {
    Class *base = class_type->base;
    locate(class_type->name);
    for (Binding *field = class_type->fields; field; field = field->next)
        validate_field_name(base, field, "field");
    for (Binding *field = class_type->static_fields; field; field = field->next)
        validate_field_name(base, field, "static property");
    for (Function *method = class_type->methods; method; method = method->next) {
        int private_name = method->name.text[0] == '_';
        Function *inherited = private_name ? NULL :
            method_at_arity(base, method->name.text, parameter_count(method));
        locate(method->name);
        if (method->protected_member && method->name.text[0] == '_')
            fail("protected method '%s' cannot use the private prefix", method->name.text);
        if ((method->declares_virtual || method->abstract_method) && method->name.text[0] == '_')
            fail("virtual method '%s' cannot be private", method->name.text);
        if (method->abstract_method && !class_type->abstract_class && !class_type->interface_type)
            fail("abstract method '%s' requires an abstract class", method->name.text);
        if (!private_name && find_field(base, method->name.text))
            fail("method '%s' conflicts with an inherited member", method->name.text);
        if (!private_name && find_static_field(base, method->name.text))
            fail("method '%s' conflicts with an inherited static property", method->name.text);
        if (method->declares_override) {
            if (!inherited || !inherited->virtual_root)
                fail("method '%s' has no virtual base method to override", method->name.text);
            if (!matching_method_signature(method, inherited))
                fail("override '%s' must match the base signature", method->name.text);
            if (method->generic_template &&
                generic_method_constraints_relation(inherited, method) != GENERIC_CONSTRAINTS_COMPATIBLE)
                fail("override '%s' must accept all base constraints", method->name.text);
            if (method->protected_member && !inherited->protected_member)
                fail("override '%s' must preserve base visibility", method->name.text);
            method->virtual_root = inherited->virtual_root;
        } else {
            if (inherited)
                fail("method '%s' conflicts with an inherited member; virtual overrides require override",
                     method->name.text);
            if (method->declares_virtual || method->abstract_method)
                method->virtual_root = method;
        }
    }
    if (base && !class_type->constructor && base->constructor) {
        locate(class_type->name);
        if (base->constructor->parameters)
            fail("class '%s' requires a constructor that calls super(...)",
                 class_type->name.text);
        Function *constructor = allocate(sizeof(*constructor));
        constructor->name = (Token){NAME, "constructor", class_type->name.line, class_type->name.path,
                                    class_type->name.unit};
        constructor->name.range = class_type->name.range;
        constructor->type = VOID;
        constructor->owner = class_type;
        class_type->constructor = constructor;
    }
}

/* Without an implementation, compare each new requirement with the remaining
   interfaces and inherited ones. A future method may accept broader constraints. */
static void validate_deferred_method(Class *owner, InterfaceLink *link, Function *required) {
    const char *name = required->name.text;
    for (Class *type = owner; type; type = type->base) {
        InterfaceLink *other = type == owner ? link->next : type->interfaces;
        for (; other; other = other->next) {
            Function *peer = method_at_arity(other->type, name, parameter_count(required));
            if (peer && !matching_method_signature(peer, required))
                fail("interfaces '%s' and '%s' require incompatible signatures for '%s'",
                     link->type->name.text, other->type->name.text, name);
        }
    }
}

void validate_contracts(Class *class_type) {
    if (class_type->iterator_name.text) validate_iterator(class_type);
    if (class_type->indexed) validate_indexed(class_type);
    if (class_type->interface_type)
        return;
    locate(class_type->name);
    for (Class *ancestor = class_type; ancestor; ancestor = ancestor->base) {
        if (!class_type->abstract_class) {
            for (Function *method = ancestor->methods; method; method = method->next)
                if (method->abstract_method && method_at_arity(class_type, method->name.text, parameter_count(method))->abstract_method)
                    fail("class '%s' must implement abstract method '%s'", class_type->name.text,
                         method->name.text);
        }
        for (InterfaceLink *link = ancestor->interfaces; link; link = link->next) {
            for (Function *required = link->type->methods; required; required = required->next) {
                Function *implementation = method_at_arity(class_type, required->name.text, parameter_count(required));
                if (!implementation && class_type->abstract_class && ancestor == class_type)
                    validate_deferred_method(class_type, link, required);
                if (implementation) {
                    if (implementation->static_method || implementation->protected_member ||
                        !matching_method_signature(implementation, required))
                        fail("method '%s' must be public and match interface '%s'", required->name.text,
                             link->type->name.text);
                    if (required->generic_template) {
                        GenericConstraintRelation relation =
                            generic_method_constraints_relation(required, implementation);
                        locate(class_type->name);
                        if (relation == GENERIC_CONSTRAINTS_INCOMPATIBLE)
                            fail("method '%s' has constraints incompatible with interface '%s'",
                                 required->name.text, link->type->name.text);
                        if (relation == GENERIC_CONSTRAINTS_UNKNOWN)
                            fail("cannot prove method '%s' accepts all constraints of interface '%s'",
                                 required->name.text, link->type->name.text);
                    }
                }
                if ((!implementation || implementation->abstract_method) && !class_type->abstract_class)
                    fail("class '%s' must implement '%s.%s'", class_type->name.text,
                         link->type->name.text, required->name.text);
            }
        }
    }
}

/* Keep the conversion between objects and boundary data in free functions.
   Check signatures even when a body is abstract or is a generic template. */
void check_class_record(Type type, int tag, Token site) {
    StructType *layout = struct_for_type(base_value_type(type));
    if (layout && layout->receive_payload) type = layout->receive_payload;
    StructType *record = stored_record(type, tag);
    if (record) {
        locate(site);
        fail("record '%s' cannot be used inside a class. Use a top-level function",
             record->name.text);
    }
}

void check_method_records(Function *method) {
    check_class_record(method->type, LIST_NONE, method->name);
    for (Binding *p = method->parameters; p; p = p->next)
        check_class_record(p->type, p->list_type, p->declaration);
}

void require_class_field_storage(Type type, int tag, Token use) {
    StructType *record = stored_record(type, tag);
    if (record) {
        locate(use);
        fail("record '%s' cannot be stored in a class field. Use an embedded class",
             record->name.text);
    }
}

static void check_layout_field(Binding *field) {
    require_class_field_storage(field->type, field->list_type, field->declaration);
}

void validate_class_members(Class *class_type) {
    locate(class_type->name);
    if (class_type->task_result)
        require_task_result(class_type->task_result, class_type->isolate);
    if (find_class(class_type->name) != class_type)
        fail("duplicate class '%s'", class_type->name.text);
    /* Resolve a parameterized cursor before ordering and validating classes. */
    if (class_type->iterator_name.text) require_class(class_type->iterator_name);
    if (class_type->base_name.text) {
        class_type->base = require_class(class_type->base_name);
        if (class_type->base->interface_type)
            fail("extends requires a base class");
        Class *slow = class_type, *fast = class_type;
        do {
            slow = slow ? slow->base : NULL;
            fast = fast && fast->base ? fast->base->base : NULL;
            if (slow && slow == fast) {
                locate(class_type->name);
                fail("inheritance cycle involving '%s'", class_type->name.text);
            }
        } while (slow && fast);
    }
    for (InterfaceLink *link = class_type->interfaces; link; link = link->next) {
        link->type = require_class(link->name);
        locate(link->name);
        if (!link->type->interface_type)
            fail("implements requires an interface");
        for (InterfaceLink *previous = class_type->interfaces; previous != link; previous = previous->next)
            if (previous->type == link->type)
                fail("duplicate interface '%s'", link->name.text);
    }
    for (Binding *field = class_type->fields; field; field = field->next) {
        StructType *field_type = struct_for_type(base_value_type(field->type));
        check_layout_field(field);
        require_no_exception_field(field_type);
        field->declaring_class = class_type;
        if (field->native_resource_contract.text)
            bind_resource_contract(field, resolve_resource_release(field->native_resource_contract,
                                                                   RESOURCE_NAMED, NULL));
        if (field->resource_dependency.text) {
            /* Base fields and earlier siblings form an acyclic order. */
            Binding *provider = find_field(class_type->base, field->resource_dependency.text);
            for (Binding *b = class_type->fields; b != field; b = b->next)
                if (equal(b->name, field->resource_dependency.text)) provider = b;
            if (!provider || !provider->native_resource_contract.text)
                fail("resource dependency '%s' must name an earlier NativeResource field",
                     field->resource_dependency.text);
            field->resource_provider = provider;
        }
        if (field->type == EMBEDDED && field->class_name.generic_type && !field->list_type) {
            StructType *signature = find_struct(field->class_name);
            if (signature && signature->callable_type)
                field->callable_signature = signature;
        }
        if ((field->type == WEAK || field->type == EMBEDDED) &&
            !field->runtime_type && !field->class_type && !field->callable_signature)
            field->class_type = reference_class(field->class_name, field->list_type);
        if (field->class_type && field->class_type->interface_type &&
            field->type == EMBEDDED && !field->list_type)
            fail("interface references must be weak");
    }
    for (Binding *field = class_type->static_fields; field; field = field->next) {
        StructType *field_type = struct_for_type(base_value_type(field->type));
        check_layout_field(field);
        if (field_type && field_type->exception_type)
            fail("exception values cannot be stored in static properties");
        field->declaring_class = class_type;
        if ((field->type == WEAK || field->type == OBJECT) && !field->class_type)
            field->class_type = reference_class(field->class_name, field->list_type);
        if (field->type == OBJECT) {
            Expression *initial = field->initializer;
            require_static_constructor(field);
            if (!matches_embedded_constructor(initial, field->class_type, field->list_type))
                fail("static strong property '%s' requires a matching constructor", field->name);
            construction_type(initial, field->class_type, field->list_type);
        }
        if (field->type == WEAK && field->initializer &&
            !(field->initializer->kind == LITERAL &&
              equal(field->initializer->token.text, "null"))) {
            Binding *source = object_binding_expected(field->initializer, field->class_type);
            if (!weak_source_compatible(source, field->class_type, field->list_type))
                fail("static weak property '%s' requires a compatible object reference", field->name);
        }
    }
    for (Function *method = class_type->methods; method; method = method->next) {
        locate(method->name);
        if (method_at_arity(class_type, method->name.text, parameter_count(method)) != method)
            fail("duplicate method '%s'", method->name.text);
        require_member_name_available(method, class_type->fields, "field");
        require_member_name_available(method, class_type->static_fields, "property");
        validate_parameters(method);
    }
    if (!class_type->constructor) verify_final_fields(class_type->fields, NULL);
    for (Function *ctor = class_type->constructor; ctor; ctor = ctor->next_constructor) {
        locate(ctor->name);
        for (Function *other = ctor->next_constructor; other; other = other->next_constructor)
            if (parameter_count(ctor) == parameter_count(other))
                fail("duplicate constructor with %u parameters", parameter_count(ctor));
        /* Constructor path checks need resolved switch coverage and captures. */
        validate_parameters(ctor);
    }
}

void validate_late_generic_classes(void) {
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        if (!class_type->generic_instance || class_type->ordered)
            continue;
        validate_class_members(class_type);
    }
    Class *pending = NULL, **pending_tail = &pending, **tail = &meo_context->classes;
    while (*tail) {
        Class *class_type = *tail;
        if (!class_type->generic_instance || class_type->ordered) {
            tail = &class_type->next;
            continue;
        }
        *tail = class_type->next;
        class_type->next = NULL;
        *pending_tail = class_type;
        pending_tail = &class_type->next;
    }
    append_ordered_classes(pending, tail, 1);
    check_child_graph(meo_context->classes);
    validate_pending_layouts();
    validate_generic_constraints();
}

