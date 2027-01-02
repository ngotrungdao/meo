#include "sema_internal.h"
#include "flow.h"

/* Source policy reused at lexical resolution and at lowering boundaries.
   A resolved label's identity is a separate representation invariant. */
void require_jump_scope(StatementKind kind, int target, int handlers, int cleanup, const Token *use) {
    if ((kind == BREAK || kind == CONTINUE) && !target) {
        if (use) locate(*use);
        if (cleanup) fail("break and continue cannot exit a finally block");
        fail("'%s' requires an enclosing %s", kind == CONTINUE ? "continue" : "break",
             kind == CONTINUE ? "loop" : "loop or switch");
    }
    if (kind == RETHROW && !handlers) {
        if (use) locate(*use);
        fail("rethrow is only permitted inside a catch clause");
    }
    if (kind == RETURN && cleanup) {
        if (use) locate(*use);
        fail("return is not permitted inside a finally block");
    }
}

void require_return_shape(Expression *value, Type type, Function *release) {
    validate_return_ownership(value);
    if (release) {
        if (!value || value->kind != TRANSFER)
            fail("NativeResource return requires explicit transfer");
        Expression *input = value->left;
        if (input->kind != VARIABLE && input->kind != FIELD && input->kind != CALL && input->kind != METHOD)
            fail("NativeResource return requires a local or direct resource call");
        Function *actual = transfer_release(input, "NativeResource return requires a strong resource local");
        if (actual) require_release_match(actual, release);
    } else if (type && (type == VOID) != (value == NULL)) {
        fail("return does not match %s", type_name(type));
    }
}

void require_function_exit(Function *function, int falls_through) {
    if (function->type != VOID && falls_through) {
        locate(function->name);
        fail("function '%s' must return %s", function->name.text, type_name(function->type));
    }
}

void require_implicit_super(Function *function) {
    if (class_initializer(function) && function->owner->base &&
        (!function->body || function->body->kind != SUPER)) {
        Function *parent = function->owner->base->constructor;
        if (parent && parent->parameters) {
            locate(function->name);
            fail("derived constructor must call super(...) with arguments");
        }
    }
}

int function_borrow_eligible(Function *function) {
    return !(function->c_export || function->external || function->closure_invoke ||
             function->abstract_method || function->declares_virtual || function->declares_override ||
             (function->owner && function->owner->interface_type));
}

int function_resource_eligible(Function *function) {
    return function_borrow_eligible(function) && !function->struct_owner;
}

void require_member_name_available(Function *method, Binding *fields, const char *kind) {
    for (Binding *field = fields; field; field = field->next)
        if (equal(field->name, method->name.text)) {
            if (equal(kind, "property")) fail("method '%s' conflicts with a property", method->name.text);
            else fail("method '%s' conflicts with a field", method->name.text);
        }
}

void require_exception_field(Binding *field, int resolved) {
    Type type = base_value_type(field->type);
    StructType *layout = struct_for_type(type);
    if (!field_value_candidate(type) || (resolved && type >= FIRST_STRUCT && (!layout || !layout->enum_type)))
        fail("exception field '%s' must be a primitive, string, or enum value", field->name);
}

void require_no_exception_field(StructType *type) {
    if (type && type->exception_type) fail("exception values cannot be stored in fields");
}

void require_nonopaque_array(StructType *type) {
    if (type && type->native_opaque)
        fail("opaque C struct '%s' cannot be an array element", type->name.text);
}

void require_super_position(Function *function, Statement *statement) {
    if (!function || !class_initializer(function) || !function->owner->base || function->body != statement)
        fail("super(...) must be the first statement of a derived constructor");
}

StructType *require_exception_type(Type type) {
    StructType *exception = struct_for_type(type);
    if (!exception || !exception->exception_type) fail("throw requires an exception value");
    return exception;
}

void require_static_constructor(Binding *field) {
    if (!field->initializer || field->initializer->kind != NEW_OBJECT)
        fail("static strong property '%s' requires a constructor", field->name);
}

void require_nonexception_local(Type type) {
    StructType *layout = struct_for_type(base_value_type(type));
    if (layout && layout->exception_type)
        fail("exception values can only be bound in a catch clause");
}

void require_defined_value_type(StructType *type) {
    if (!type->defined) fail("unknown value type '%s'", type->name.text);
}

void require_catch_type(StructType *type, int complete) {
    if ((complete || type->defined) && !type->exception_type)
        fail("catch type '%s' is not an exception", type->name.text);
}

/* An index has no assignable optional slot, even for an optional element. */
void require_conditional_target(const Binding *binding) {
    if (!binding || binding->native_resource_contract.text ||
        (!has_nullable_storage(binding->type) && binding->type != WEAK))
        fail("conditional assignment requires a nullable variable or field");
}

/* The caller supplies resolved facts, never a C expression or output stream.
   Keep check points separate where V1 evaluates an argument before checking
   the following slot. */
void require_variable(const Binding *binding, const char *name) {
    if (!binding) fail("unknown variable '%s'", name);
}

Binding *assignment_local(Statement *s) {
    Binding *binding = find_local(s->token.text);
    require_variable(binding, s->token.text);
    if (equal(binding->name, "this"))
        fail("cannot reassign 'this'");
    require_resource_replaceable(binding);
    if (s->assign_if_absent && binding->type == OBJECT)
        fail("conditional assignment cannot replace a strong owner");
    return binding;
}

/* Each bit represents a possible assignment count on a live path.
   A terminated path contributes nothing at the next join. */
enum { FINAL_EMPTY = 1, FINAL_SET = 2 };

static int final_self(Expression *e) {
    return e && e->kind == VARIABLE && equal(e->token.text, "this");
}

/* A native resource slot has its own checked open/close protocol. Managed
   children must instead be present on every successful constructor exit. */
static int required_child(const Binding *field) {
    return field->type == EMBEDDED && field->runtime_type != RT_NATIVE_RESOURCE &&
           field->declaring_class;
}

static const char *init_role(const Binding *field) {
    return field->final_site ? "final" : "embedded field";
}

static void check_final_read(Expression *e, Binding *field) {
    for (; e; e = e->next) {
        if (e->kind == FIELD && final_self(e->left)) {
            if (equal(e->token.text, field->name)) {
                locate(e->token);
                fail("read before initialization of %s '%s'", init_role(field), field->name);
            }
        } else {
            if (final_self(e)) {
                locate(e->token);
                fail("initialize %s '%s' before exposing this", init_role(field), field->name);
            }
            /* Closure bodies have their own bindings. An actual capture of
               constructor this is forbidden by the ordinary capture checks. */
            for (Binding *p = e->lambda ? e->lambda->captures : NULL; p; p = p->next)
                if (equal(p->name, "this")) {
                    locate(e->token);
                    fail("initialize %s '%s' before exposing this", init_role(field), field->name);
                }
            check_final_read(e->left, field);
        }
        check_final_read(e->right, field);
        check_final_read(e->arguments, field);
        for (SwitchArm *a = e->switch_arms; a; a = a->next) check_final_read(a->result, field);
    }
}

/* Only direct constructor assignments in permitted regions can initialize
   a final. Mark them before resolving writes. Actual path validation follows
   specialization, once switch coverage and closure captures are known. */
static int final_write(Statement *s, Binding *field) {
    Expression *d = s->destination;
    return s->kind == ASSIGN && d && d->kind == FIELD && final_self(d->left) &&
           equal(d->token.text, field->name);
}

static void mark_writes(Statement *s, Binding *field, int restricted) {
    for (; s; s = s->next) {
        if (final_write(s, field)) {
            if (restricted || s->assign_if_absent) {
                locate(s->token);
                fail("cannot reinitialize final '%s' declared on line %d", field->name, field->final_site->line);
            }
            s->destination->final_init = 1;
        }
        mark_writes(s->body, field, restricted || s->kind == WHILE || s->kind == FOR_IN || s->catches);
        mark_writes(s->alternative, field, restricted);
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            mark_writes(arm->body, field, restricted);
        for (CatchClause *c = s->catches; c; c = c->next)
            mark_writes(c->body, field, restricted);
        mark_writes(s->finally_body, field, 1);
    }
}

void prepare_final_fields(Function *ctor) {
    for (Binding *f = ctor->owner->fields; f; f = f->next)
        if (f->final_site) mark_writes(ctor->body, f, 0);
}

static int merge_finals(void *to, const void *from, size_t width) {
    (void)width;
    unsigned before = *(unsigned *)to;
    *(unsigned *)to |= *(const unsigned *)from;
    return before != *(unsigned *)to;
}

static FlowPath final_expression(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    if (*(unsigned *)path & FINAL_EMPTY) check_final_read(e, a->context);
    /* A failed evaluation cannot commit the destination write. */
    if (e) flow_join(a, errors, path);
    return path;
}

static FlowTest final_condition(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    final_expression(a, path, e, errors);
    return (FlowTest){flow_copy(a, path), path};
}

static FlowPath final_arm(FlowAnalysis *a, FlowPath path, Expression *subject,
                          SwitchArm *arms, SwitchPattern *pattern) {
    (void)subject;
    (void)arms;
    (void)pattern;
    return flow_copy(a, path);
}

static void final_return(FlowAnalysis *a, FlowPath path, Statement *s) {
    Binding *field = a->context;
    if (*(unsigned *)path & FINAL_EMPTY) {
        locate(s->token);
        fail("constructor returns before initializing %s '%s'", init_role(field), field->name);
    }
}

int callable_create_syntax(Expression *e) {
    return e->kind == METHOD && equal(e->token.text, "create") && e->left->kind == FIELD;
}

Binding *callable_create_candidate(Expression *e) {
    if (!callable_create_syntax(e)) return NULL;
    Binding *field = resolve_field(e->left);
    return field->callable_signature ? field : NULL;
}

static FlowPath final_statement(FlowAnalysis *a, FlowPath path, Statement *s, FlowPath *errors) {
    Binding *field = a->context;
    Expression *call = s->kind == INVOKE ? s->value : NULL;
    int create = field->callable_signature && required_child(field) && call &&
                 callable_create_syntax(call) && final_self(call->left->left) &&
                 equal(call->left->token.text, field->name);
    int write = create || final_write(s, field);
    final_expression(a, path, create ? call->arguments : s->value, errors);
    final_expression(a, path, s->copy_fallback, errors);
    if (!write) final_expression(a, path, s->destination, errors);
    if (write) {
        if (field->final_site && (*(unsigned *)path & FINAL_SET)) {
            locate(s->token);
            fail("cannot reinitialize final '%s' declared on line %d", field->name, field->final_site->line);
        }
        *(unsigned *)path = FINAL_SET;
    }
    return path;
}

void verify_final_fields(Binding *fields, Function *ctor) {
    for (Binding *f = fields; f; f = f->next) {
        if (!f->final_site && !required_child(f)) continue;
        unsigned state = FINAL_EMPTY;
        FlowAnalysis analysis = {
            .context = f, .width = sizeof(state), .merge = merge_finals,
            .condition = final_condition, .expression = final_expression,
            .statement = final_statement, .arm = final_arm, .returning = final_return
        };
        FlowExits exits = {0};
        flow_sequence(&analysis, &state, ctor ? ctor->body : NULL, &exits);
        unsigned *after = exits.path[FLOW_NORMAL];
        if (after && (*after & FINAL_EMPTY)) {
            locate(f->final_site ? *f->final_site : f->declaration);
            fail("constructor must initialize %s '%s' on every successful path", init_role(f), f->name);
        }
    }
}

static void reject_final(Binding *binding) {
    if (binding && binding->captured_snapshot && !binding->final_site)
        fail("cannot modify captured binding '%s'; copy it into a local first", binding->name);
    if (binding && binding->final_site)
        fail("cannot modify final '%s' declared at %s:%d", binding->name,
             binding->final_site->path, binding->final_site->line);
}

void require_mutable_path(Expression *dest) {
    while (dest) {
        if (dest->final_read)
            fail("cannot modify module final '%s'", dest->token.text);
        if (dest->kind == INDEX) {
            dest = dest->left;
            continue;
        }
        if (dest->kind != FIELD) break;
        Binding *field = resolve_field(dest);
        if (!field) return;
        reject_final(field);
        if (field->static_member || field->declaring_class) return;
        dest = dest->left;
    }
    if (dest && dest->kind == VARIABLE) reject_final(find_local(dest->token.text));
}

void require_local_write(Binding *binding) {
    reject_final(binding);
    require_reassignable(binding);
    if (binding->exception_value)
        fail("exception values are immutable");
}

void require_field_write(Expression *dest, Binding *binding) {
    if (!dest->final_init) reject_final(binding);
    if (binding->native_resource_contract.text) require_resource_field(dest);
    if (!binding->static_member && !binding->declaring_class) {
        require_mutable_path(dest->left);
        require_struct_place(dest->left, 1);
    }
    require_reassignable(binding);
    if (!binding->native_resource_contract.text && !binding->static_member && !binding->declaring_class) {
        StructType *structure = struct_for_type(hint(dest->left));
        if (structure && structure->exception_type)
            fail("exception fields are immutable");
    }
}

/* Addressability is a source property. Producing the actual address belongs
   to lowering, including static initialization and receiver revalidation. */
void require_struct_place(Expression *place, int receiver) {
    if (receiver) {
        Binding *binding = place->kind == VARIABLE ? find_local(place->token.text) :
                           place->kind == FIELD ? resolve_field(place) : NULL;
        if (binding && has_nullable_storage(binding->type) &&
            !(place->kind == VARIABLE && flow_read_type(binding) != binding->type))
            fail("use a fallback before accessing a field of a nullable struct");
    }
    if (place->kind == VARIABLE) return;
    if (place->kind != FIELD || place->weak_access)
        fail("struct field assignment requires a mutable local or a field reached without '?.'");
    Binding *field = resolve_field(place);
    if (!field->static_member && !field->declaring_class)
        require_struct_place(place->left, 1);
}

Class *require_constructor_identity(Statement *s) {
    Class *expected = s->runtime_type ? NULL : reference_class(s->class_name, s->list_type);
    Class *actual = s->runtime_type ? NULL : reference_class(s->constructor, s->list_constructor);
    locate(s->constructor);
    if (!s->list_type && !s->runtime_type) require_concrete(actual);
    if (s->runtime_constructor != s->runtime_type || s->list_constructor != s->list_type ||
        (!s->runtime_type && (s->list_type ? actual != expected : !is_subclass(actual, expected))))
        fail("constructor must match %s '%s'", s->list_type ? "list type" : "class",
             s->runtime_type ? reference_traits(0, s->runtime_type).name :
             reference_type_name(expected, s->list_type));
    return actual;
}

void require_template_value(Expression *value, Type type) {
    if (is_null_literal(value)) return;
    locate(value->token);
    if (type == VOID || type == EMBEDDED || type == WEAK)
        fail("cannot print %s", type_name(type));
    if (type != TEXT) require_interpolatable_scalar(type);
}

void require_interpolatable_scalar(Type type) {
    if (!is_primitive_scalar(type)) fail("cannot interpolate %s", type_name(type));
}

Function *require_scalar_formatter(Type type, Function *target) {
    if (!target) fail("missing scalar formatter for %s", type_name(type));
    return target;
}

Function *resolve_template_operation(Token site, const char *role) {
    site.text = role;
    locate(site);
    Function *target = compiler_default_binding(VOID, site);
    if (!target) fail("missing template operation '%s'", role);
    return target;
}

/* Index updates have their own operation contract. Local and field
   assignments share this gate across analysis and storage lowering. */
AssignmentTarget checked_assignment_target(Statement *s) {
    Expression *dest = s->destination;
    Binding *binding;
    if (dest->kind == FIELD) {
        binding = resolve_field(dest);
        require_field_write(dest, binding);
        if (required_child(binding) && is_null_literal(s->value)) {
            locate(s->value->token);
            fail("embedded field '%s' cannot be cleared; replace it with a fresh child", binding->name);
        }
    } else {
        binding = assignment_local(s);
        if (!(resource_owner(binding) && s->value->kind == TRANSFER))
            require_local_write(binding);
    }
    if (s->assign_if_absent) require_conditional_target(binding);
    return (AssignmentTarget){binding, s->value,
        binding->type == EMBEDDED && !binding->runtime_type &&
        !binding->callable_signature && (binding->class_type || binding->list_type)};
}

/* These checks receive the effective operand type. Presence comparisons
   with the literal null are handled separately using declared storage. */
void require_comparison(Type type, const char *op, int optional) {
    if (equal(op, "==") || equal(op, "!=")) {
        if (nullable_type(type) || struct_for_type(type) || is_native_pointer(type)) return;
    }
    if (optional || type == VOID || type == WEAK || type == EMBEDDED || type == TEXT ||
        struct_for_type(type) || is_native_pointer(type) || type == BOOL || type == CHAR4)
        fail("operator '%s' cannot compare %s", op, type_name(type));
}

void require_equal_layout(Type left, Type right) {
    if (left != right)
        fail("struct equality requires matching types '%s' and '%s'", type_name(left), type_name(right));
}

void require_arithmetic(Type type, const char *op, int optional) {
    if (optional || !is_numeric_type(type)) fail("arithmetic requires numeric operands");
    if (*op == '%' && !is_integer_type(type)) fail("modulo requires integer operands");
}

BitLayout bit_layout(Type type, const char *op) {
    if (is_integer_type(type)) return integer_layout(type);
    if (shift_operator(op)) fail("operator '%s' requires integer operands", op);
    StructType *flags = struct_for_type(type);
    if (!flags || !flags->flags_type)
        fail("operator '%s' requires flags operands or matching integers", op);
    return (BitLayout){64, 0, flags->flags_mask};
}

void require_destination_type(Type expected, Type actual, int optional, const char *role) {
    const char *prefix = role ? role : "";
    const char *separator = role ? ": " : "";
    ValueRelation relation = value_relation(expected, actual, optional);
    if (relation == VALUE_NEEDS_PRESENCE)
        fail("%s%sexpected non-null %s, got nullable %s", prefix, separator, type_name(expected), type_name(actual));
    if (relation == VALUE_WRONG_TYPE)
        fail("%s%sexpected %s, got %s", prefix, separator, type_name(expected), type_name(actual));
}

void require_value_type(Type expected, Type actual, int optional) {
    require_destination_type(expected, actual, optional, NULL);
}

/* Generic methods belong to classes. Enum explicit type arguments were
   already rejected by the writer; resolve that decision before lowering. */
void require_method_generics(Expression *call, Function *method) {
    if (call->type_arguments && (!method || !method->generic_template || method->struct_owner))
        fail("method '%s' is not generic", call->token.text);
}

Type require_enum_static_intrinsic(Expression *e, StructType *enumeration) {
    locate(e->token);
    require_method_generics(e, NULL);
    if (equal(e->token.text, "count")) {
        if (e->arguments) fail("enum count expects no arguments");
        return INTEGER;
    }
    Type input = enum_integer_input(e);
    if (!input)
        fail("enum '%s' has no static method '%s'", enumeration->name.text, e->token.text);
    return !strncmp(e->token.text, "tryFrom", 7) ? nullable_type(enumeration->type) : enumeration->type;
}

Binding *require_ready_buffer(Expression *first, const char *method, int writes) {
    Binding *buffer = first && first->kind == VARIABLE ? find_local(first->token.text) : NULL;
    if (!buffer || buffer->type != OBJECT || buffer->runtime_type != RT_NATIVE_BUFFER)
        fail("%s requires a strong NativeBuffer local", method);
    if (writes) require_buffer_write(buffer);
    return buffer;
}

void require_ready_timeout(Expression *timeout, const char *name) {
    if (timeout && timeout->next) fail("%s expects at most one positional timeout", name);
}

void require_ready_range(Expression *call, int indexed) {
    unsigned count = 0;
    for (Expression *a = call->arguments; a; a = a->next) ++count;
    if (count < 3 || (indexed && count > 4))
        fail("%s expects a buffer, offset, length and optional timeout", call->token.text);
    require_ready_timeout(call->arguments->next->next->next, call->token.text);
}

void require_enum_intrinsic(Expression *e, StructType *structure) {
    require_method_generics(e, NULL);
    if (structure->flags_type && equal(e->token.text, "has")) {
        if (e->weak_access || !e->arguments || e->arguments->next || e->arguments->argument_label)
            fail("flags has expects one positional flags argument");
        return;
    }
    if (e->weak_access || e->arguments)
        fail("enum value methods do not accept weak access or arguments");
    if (equal(e->token.text, "name")) {
        if (structure->flags_type) fail("flags values do not support name()");
        return;
    }
    if (!enum_integer_result(e))
        fail("enum '%s' has no instance method '%s'", structure->name.text, e->token.text);
}

PointerCopy pointer_copy_operation(Type receiver, const char *name) {
    if (!is_native_pointer(receiver)) return POINTER_COPY_NONE;
    if (equal(name, "copyToBuffer")) return POINTER_COPY_TO_BUFFER;
    if (equal(name, "copyFromBuffer")) return POINTER_COPY_FROM_BUFFER;
    return POINTER_COPY_NONE;
}

Binding *require_pointer_copy(Expression *e, Type receiver_type, PointerCopy operation, Expression **args) {
    int write = operation == POINTER_COPY_FROM_BUFFER;
    if (e->type_arguments || e->weak_access)
        fail("%s.%s requires an ordinary method call", type_name(receiver_type), e->token.text);
    if (!e->unsafe_context)
        fail("%s.%s requires an unsafe block", type_name(receiver_type), e->token.text);
    if (write && receiver_type != NATIVE_PTR)
        fail("NativeConstPtr cannot copy into native memory");
    Expression *arg = e->arguments;
    for (int i = 0; i < 5; ++i) {
        if (!arg || arg->argument_label)
            fail("%s expects buffer, buffer offset, native offset, native bound, and count", e->token.text);
        args[i] = arg;
        arg = arg->next;
    }
    if (arg)
        fail("%s expects buffer, buffer offset, native offset, native bound, and count", e->token.text);
    return require_ready_buffer(args[0], e->token.text, !write);
}

void require_bounded_copy(Expression *e, const char *name) {
    if (!e->unsafe_context)
        fail("%s.copyUtf8Z requires an unsafe block", name);
    if (!e->arguments || e->arguments->next || e->arguments->argument_label)
        fail("%s.copyUtf8Z expects one positional bound", name);
}

/* The result query and discovery share operation shape. Typed argument
   discovery happens only in the semantic walk, never in speculative hints. */
void require_runtime_arguments(Expression *e, Binding *receiver, BuiltinMethod *method) {
    locate(e->token);
    const char *name = e->token.text;
    unsigned count = 0;
    for (Expression *a = e->arguments; a; a = a->next) ++count;
    if (receiver->runtime_type == RT_NATIVE_BUFFER) {
        if (equal(name, "runAsync")) return; /* Dedicated adapter contract. */
        method->arity = e->conversion == NATIVE_BUFFER_READ ? 2 :
                        e->conversion == NATIVE_BUFFER_WRITE ? 3 : equal(name, "resize") ? 1 : 0;
        for (unsigned i = 0; i < method->arity; ++i)
            method->arguments[i] = i == 0 && e->conversion == NATIVE_BUFFER_WRITE ? TEXT : INTEGER;
        if (count != method->arity) {
            if (equal(name, "resize")) fail("NativeBuffer.resize expects one positional size");
            if (e->conversion == NATIVE_BUFFER_READ) fail("NativeBuffer.readUtf8 expects offset and length");
            if (e->conversion == NATIVE_BUFFER_WRITE) fail("NativeBuffer.writeUtf8 expects text, source offset, and buffer offset");
            fail("NativeBuffer supports only count(), resize(), and indexed byte access");
        }
    } else if (receiver->runtime_type == RT_NATIVE_VIEW) {
        if (count) fail("NativeView supports only count() and indexed byte access");
    } else if (receiver->runtime_type == RT_NATIVE_CALLBACK) {
        if (e->kind != METHOD || e->weak_access || e->type_arguments ||
            e->left->kind != VARIABLE || receiver->type != OBJECT)
            fail("%s requires a direct call on a strong NativeCallback local", name);
        if (count) fail("%s expects no arguments", name);
    } else if (receiver->runtime_type == RT_NATIVE_RESOURCE) {
        if (equal(name, "waitReady")) return;
        if (e->conversion == NATIVE_BOUNDED_COPY) {
            require_bounded_copy(e, "NativeResource");
            method->arity = 1;
            method->arguments[0] = INTEGER;
        } else {
            if (count) fail("NativeResource supports only isOpen(), close(), copyUtf8Z() and waitReady()");
            if (equal(name, "close") && resource_borrowed(receiver))
                fail("cannot close a weak resource parameter");
        }
    } else if (ready_owner(receiver->runtime_type)) {
        if (e->kind != METHOD || e->weak_access || e->left->kind != VARIABLE || receiver->type != OBJECT)
            fail("%s requires a direct call on a strong local", name);
        if (method->result == INVALID) {
            if (e->ready_initializer == method->ready) return;
            fail("%s requires a strong local initializer", name);
        }
        if (method->operation == RUNTIME_METHOD) {
            if (count) fail("%s expects no arguments", name);
        } else {
            require_ready_range(e, 0);
            Expression *first = e->arguments;
            require_ready_buffer(first, name, method->writes_buffer);
        }
    }
}

void require_conversion_syntax(Expression *e) {
    require_method_generics(e, NULL);
    if (e->weak_access || e->arguments)
        fail("numeric conversion '%s' uses '.' and takes no arguments", e->token.text);
}

void require_default_constructor(Expression *argument) {
    if (argument)
        fail("this constructor expects no arguments");
}

void require_constructible(StructType *structure) {
    if (structure->native_opaque)
        fail("opaque C struct '%s' cannot be constructed", structure->name.text);
}

/* During inference the field has a pattern but no concrete collection tag yet. */
void require_struct_collection(Binding *field, Expression *arg) {
    locate(arg->token);
    if (arg->kind != NEW_OBJECT || !arg->list_type || arg->arguments ||
        (field->list_type && !matches_embedded_constructor(arg, field->class_type, field->list_type)))
        fail("embedded struct field '%s' requires a matching new collection or null", field->name);
}

void require_field_argument(StructType *structure, Binding *field, Expression *arg) {
    if (structure->native_array_fields) {
        if (arg) fail("C structs with inline arrays require zero-argument construction");
        return;
    }
    if (field && !arg)
        fail("too few fields for '%s(...)'", structure->name.text);
    if (!field && arg)
        fail("too many fields for '%s(...)'", structure->name.text);
    if (field && field->type == EMBEDDED && !is_null_literal(arg))
        require_struct_collection(field, arg);
}

void require_callable_local(Binding *local) {
    if (local) fail("variable '%s' is not callable", local->name);
}

Function *require_function_target(Expression *e, Function *target) {
    if (target && !equal(e->token.text, "main")) return target;
    target = find_function(e->token);
    if (equal(e->token.text, "main") || !target)
        fail("unknown callable function '%s'", e->token.text);
    require_visible(e->token, target->exported);
    return target;
}

void require_callable_slot(StructType *callable, CallableParameter *parameter, Expression *argument) {
    if ((parameter == NULL) != (argument == NULL))
        fail("callable argument count does not match '%s'", callable->name.text);
    if (argument && argument->argument_label) {
        locate(argument->argument_label_token ? *argument->argument_label_token : argument->token);
        fail("callable arguments do not have names");
    }
}

/* Built-in yield can be shadowed. A user-defined call retains its own
   argument contract and participates in ordinary effect analysis. */
int builtin_yield(Expression *call) {
    if (!call || call->kind != CALL || !equal(call->token.text, "yield") ||
        call->token.qualified || find_function(call->token) || find_local("yield")) return 0;
    Expression *delay = call->arguments;
    if (delay && (delay->next || delay->argument_label))
        fail("yield expects at most one positional delay in milliseconds");
    return 1;
}

Binding *require_await_target(Expression *value) {
    Binding *task = object_binding(value);
    if (!task->class_type || !task->class_type->task_result || task->list_type)
        fail("await requires a Task<T> or Isolate<T>");
    return task;
}

int channel_blocks(StructType *endpoint, const char *method) {
    return endpoint && endpoint->endpoint_message &&
           equal(method, endpoint->sender ? "send" : "receive");
}

void require_embedded_callable_create(Expression *e, Binding *field) {
    locate(e->token);
    if (!field->callable_signature || field->type != EMBEDDED)
        fail("create requires an embedded callable field");
    Expression *closure = e->arguments;
    if (e->type_arguments || !closure || closure->next || closure->kind != LAMBDA ||
        closure->argument_label || e->weak_access)
        fail("embedded callable create requires one closure literal");
    Binding *parent = object_binding(e->left->left);
    if (!parent || !parent->class_type || field->static_member)
        fail("embedded callable requires a managed object parent");
}

Binding *require_native_constructor(Statement *s) {
    locate(s->constructor);
    Expression *source = s->value ? s->value->arguments : NULL;
    if (s->runtime_type == RT_NATIVE_BUFFER) {
        if (s->runtime_constructor != RT_NATIVE_BUFFER || s->list_constructor != s->list_type)
            fail("constructor must match class 'NativeBuffer'");
        if (!source || source->next || source->argument_label)
            fail("NativeBuffer constructor expects one positional size");
        return NULL;
    }
    Expression *offset = source ? source->next : NULL;
    Expression *count = offset ? offset->next : NULL;
    if (s->runtime_constructor != RT_NATIVE_VIEW || !source || !offset || !count ||
        count->next || source->argument_label || offset->argument_label || count->argument_label)
        fail("NativeView constructor expects a strong buffer/resource local, offset, and count");
    Binding *backing = source->kind == VARIABLE ? find_local(source->token.text) : NULL;
    if (!resource_accessible(backing) &&
        !(backing && backing->type == OBJECT && backing->runtime_type == RT_NATIVE_BUFFER))
        fail("NativeView requires a strong NativeBuffer or NativeResource local");
    if (backing->runtime_type == RT_NATIVE_RESOURCE && !s->value->unsafe_context)
        fail("NativeView of NativeResource requires an unsafe block and a native extent/lifetime contract");
    return backing;
}

void require_local_initializer(Statement *s, Type type) {
    StructType *layout = struct_for_type(base_value_type(type));
    int literal = s->value && s->value->kind == LAMBDA;
    if (s->kind == OWN) {
        if (layout && layout->callable_type && !literal)
            fail("strong callable local '%s' requires a closure literal", s->token.text);
        return;
    }
    require_variable_type(type, s->token.text);
    require_nonexception_local(type);
    if (literal && (!layout || !layout->callable_type))
        fail("closure literal requires a callable type");
    if (literal)
        fail("capturing closure local '%s' must be declared with 'own'", s->token.text);
}

void require_callback_constructor(Statement *s) {
    locate(s->token);
    Expression *first = s->value->arguments;
    Expression *second = first ? first->next : NULL;
    Expression *third = second ? second->next : NULL;
    if (!s->value->unsafe_context)
        fail("NativeCallback construction requires an unsafe block");
    if (s->runtime_constructor != RT_NATIVE_CALLBACK || !third || third->next ||
        first->argument_label || second->argument_label || third->argument_label)
        fail("NativeCallback constructor expects start, stop and handler functions");
}

static void require_non_task(Expression *e) {
    if (e->lambda->isolate_body)
        fail("isolate requires a strong or embedded Isolate<T> owner");
    if (e->lambda->task_body)
        fail("async requires a strong or embedded Task<T> owner");
}

StructType *require_closure_context(Expression *e, Type expected) {
    require_non_task(e);
    StructType *signature = struct_for_type(base_value_type(expected));
    if (!signature || !signature->callable_type)
        fail("closure literal requires an expected callable type");
    return signature;
}

void require_invocation(Expression *e) {
    if (e->kind == LAMBDA) require_non_task(e);
    if (e->kind != CALL && e->kind != METHOD && e->kind != AWAIT)
        fail("expected an assignment or function call");
}

void require_channel_limits(Expression *limits) {
    if (!limits || !limits->next || limits->next->next ||
        limits->argument_label || limits->next->argument_label)
        fail("Channel<T> requires message and byte limits");
}

void require_channel_operation(Expression *call, Binding *local, StructType *endpoint) {
    const char *method = call->token.text;
    Expression *arg = call->arguments;
    if (call->type_arguments || call->weak_access)
        fail("channel operations require an ordinary method call");
    if (!endpoint) {
        if (local->type != OBJECT || arg)
            fail("channel owner operations require a strong local and no arguments");
        if (!equal(method, "sender") && !equal(method, "receiver") && !equal(method, "close"))
            fail("Channel<T> supports sender(), receiver() and close()");
        return;
    }
    int send = endpoint->sender;
    if (!channel_blocks(endpoint, method) && !equal(method, send ? "trySend" : "tryReceive"))
        fail("invalid operation '%s' for %s endpoint", method, send ? "sender" : "receiver");
    if (!send && access_class())
        check_class_record(endpoint->endpoint_message->type, LIST_NONE, call->token);
    if (!send && arg)
        fail("receive() and tryReceive() take no arguments; initialize a ReceiveResult<T> local");
    if (send && (!arg || arg->next || arg->argument_label))
        fail("%s requires one positional argument", method);
}

/* Set algebra returns observers of embedded identities. A null destination
   skips the operation and needs no handle conversion. */
int embedded_set_destination(int tag, Expression *destination) {
    if (is_null_literal(destination)) return tag;
    locate(destination->token);
    MapType *set = map_type(tag);
    Binding *target = object_binding(destination);
    MapType *result = map_or_set_tag(target->list_type) ? map_type(target->list_type) : NULL;
    if (!result || result->key != WEAK || result->value != VOID ||
        result->key_collection != set->key_collection || result->key_referent != set->key_referent)
        fail("embedded set algebra requires a weak set destination with the same element type");
    return target->list_type;
}

int set_algebra(BuiltinOperation op) {
    return op == COLLECTION_UNION || op == COLLECTION_INTERSECTION || op == COLLECTION_DIFFERENCE;
}

void require_collection_arguments(Expression *e, int tag, BuiltinOperation op) {
    if (op == COLLECTION_INDEX || op == COLLECTION_SWAP) return;
    Expression *args = e->arguments;
    if (set_algebra(op)) {
        if (!args || !args->next || args->next->next)
            fail("%s expects a set and a destination set as positional arguments", e->token.text);
        return;
    }
    if (map_or_set_tag(tag)) {
        unsigned count = 0;
        for (Expression *arg = args; arg; arg = arg->next) ++count;
        unsigned expected = op == COLLECTION_INSERT || op == COLLECTION_REPLACE ? 2 :
            op == COLLECTION_REMOVE || op == COLLECTION_CONTAINS || op == COLLECTION_ADD ? 1 : 0;
        if (count != expected)
            fail("%s method '%s' expects %u argument(s)", map_type(tag)->value == VOID ? "set" : "map",
                 e->token.text, expected);
        return;
    }
    int one = args && !args->next;
    if (op == COLLECTION_RESERVE && !one)
        fail("reserve expects one positional capacity argument");
    if ((op == COLLECTION_COUNT || op == COLLECTION_EMPTY || op == COLLECTION_CAPACITY ||
         op == COLLECTION_CLEAR) && args)
        fail("list method '%s' expects no arguments", e->token.text);
    if ((op == COLLECTION_CONTAINS || op == COLLECTION_INDEX_OF || op == COLLECTION_LAST_INDEX_OF ||
         op == COLLECTION_REMOVE || op == COLLECTION_REMOVE_ALL) && !one)
        fail("%s expects one positional search value", e->token.text);
    if ((op == COLLECTION_ADD || op == COLLECTION_REMOVE_AT) && !one)
        fail("'%s' expects one argument", e->token.text);
    if (op == COLLECTION_PRUNE && args)
        fail("removeExpired expects no arguments");
    if (op == COLLECTION_JOIN && !one)
        fail("join expects one positional string separator");
    if ((op == COLLECTION_INSERT || op == COLLECTION_REPLACE) &&
        (!args || !args->next || args->next->next))
        fail("%s expects an index and a value as positional arguments", e->token.text);
}

/* Only a checked target may reach construction. Required children
   rejected null before RHS discovery. Record slots retain their own rules. */
Class *checked_child_source(AssignmentTarget target) {
    Binding *binding = target.binding;
    Expression *source = target.source;
    Class *leaf = binding->class_type;
    if (is_null_literal(source)) return leaf;
    if (leaf && leaf->task_result) {
        if (!binding->declaring_class)
            fail("embedded tasks require a class owner");
        return leaf;
    }
    if (!matches_embedded_constructor(source, leaf, binding->list_type))
        fail("embedded field '%s' requires new %s()", binding->name,
             reference_type_name(leaf, binding->list_type));
    return construction_type(source, leaf, binding->list_type);
}
