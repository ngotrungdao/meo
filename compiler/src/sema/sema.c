#include "sema_internal.h"
#include <string.h>

static int ios_lifecycle_callback_name(const char *name) {
    static const char *callbacks[] = {
        "application_did_become_active",
        "application_will_resign_active",
        "application_did_enter_background",
        "application_will_enter_foreground",
        "application_will_terminate"
    };
    for (size_t i = 0; i < sizeof(callbacks) / sizeof(callbacks[0]); ++i)
        if (equal(name, callbacks[i]))
            return 1;
    return 0;
}

void validate_selective_imports(SourceUnit *units) {
    for (SourceUnit *unit = units; unit; unit = unit->next) {
        for (ModuleImport *entry = unit->imports; entry; entry = entry->next) {
            for (ImportSelection *selection = entry->selections; selection; selection = selection->next) {
                Token name = selection->name;
                StructType *local_struct = find_struct(name);
                if (find_function(name) || generic_function_export(name) >= 0 ||
                    generic_class_export(name) >= 0 || generic_alias_export(name) >= 0 ||
                    find_class(name) || (local_struct && local_struct->defined)) {
                    locate(name);
                    fail("imported name '%s' conflicts with a declaration in module '%s'", name.text, unit->module->name);
                }

                name.qualified = entry->module;
                Class *class_type = find_class(name);
                StructType *structure = find_struct(name);
                int builtin = runtime_type_named(name.text, entry->module) || ready_operation(entry->module, RT_NONE, name.text);
                int found = builtin || class_type || (structure && structure->defined);
                int exported = builtin || (class_type && class_type->exported) ||
                               (structure && structure->defined && structure->exported);
                for (Function *function = meo_context->functions; function; function = function->next) {
                    if (same_declaration_name(function->name, name)) {
                        found = 1;
                        exported |= function->exported;
                        /* Shared overload selectors must remain ambiguous. */
                        if (function->exported)
                            semantic_observe(MEO_SEMANTIC_FUNCTION_REFERENCE, &name,
                                             INVALID, function, NULL);
                    }
                }
                int generic_alias = generic_alias_export(name);
                found |= generic_alias >= 0;
                exported |= generic_alias == 1;
                int generic_class = generic_class_export(name);
                found |= generic_class >= 0;
                exported |= generic_class == 1;
                int generic = generic_function_export(name);
                found |= generic >= 0;
                exported |= generic == 1;
                if (!found) {
                    locate(name);
                    fail("module '%s' has no declaration '%s'", entry->module->name, name.text);
                }
                require_visible(name, exported);
                if (class_type)
                    semantic_observe(MEO_SEMANTIC_CLASS_REFERENCE, &name, INVALID, class_type, NULL);
                if (structure)
                    semantic_observe(MEO_SEMANTIC_STRUCT_REFERENCE, &name, INVALID, structure, NULL);
            }
        }
    }
}

Function *resolve_resource_release(Token name, ResourceContractKind kind, Function *factory) {
    Function *release = find_function(name);
    if (!release || !release->external || !release->parameters ||
        release->parameters->next || release->external_owned_result ||
        release->external_borrowed_result ||
        (release->external_result != VOID &&
         !(release->external_result == C_INT && release->parameters->native_release_nonzero)))
        fail(kind == RESOURCE_NAMED ? "NativeResource contract requires an external release function" :
                                      "NativeResource release function must have a matching pointer signature");

    Binding *parameter = release->parameters;
    int status = parameter->native_release_nonzero;
    int raw = parameter->type == NATIVE_PTR && !parameter->native_pointer;
    int typed = (parameter->native_pointer == 1 || parameter->native_pointer == 2) &&
                !parameter->native_erased_pointer && !parameter->native_owned_out &&
                !parameter->native_struct_array;
    if (kind == RESOURCE_FACTORY) {
        if (factory->external_owned_result) {
            if (!typed || parameter->type != factory->external_result ||
                parameter->native_pointer != (factory->external_owned_result == 2 ? 1 : 2))
                fail("NativeResource release function must have a matching pointer signature");
        } else if (!raw) {
            fail("NativeResource release function must have signature void (NativePtr)");
        }
    } else if (kind == RESOURCE_NAMED && (!typed || parameter->native_nullable)) {
        fail("NativeResource contract requires an exact typed release pointer");
    } else if (kind == RESOURCE_CLOSED && !(raw && status) && (!typed || parameter->native_nullable)) {
        fail("closed NativeResource release function must have an exact typed pointer signature");
    }
    require_visible(name, release->exported);
    return release;
}

/* Compare stable slots without evaluating either expression. Distinct weak
   receivers and computed parents still require runtime identity checks. */
int same_resource_place(Expression *a, Expression *b) {
    if (a->kind == FIELD && b->kind == FIELD) {
        if (!equal(a->token.text, b->token.text)) return 0;
        a = a->left;
        b = b->left;
    }
    if (a->kind != VARIABLE || b->kind != VARIABLE) return 0;
    Binding *owner = find_local(a->token.text);
    return owner && owner == find_local(b->token.text);
}

static int async_adapter(Function *fn) {
    return fn && fn->external && fn->external_result == INTEGER &&
           !fn->external_owned_result && !fn->external_borrowed_result && !fn->external_erased_result;
}

int native_async_pointer(Binding *p) {
    return p && p->native_pointer && !p->native_owned_out && !p->native_take_policy &&
           !p->native_release_nonzero && !p->native_erased_pointer && !p->native_nullable &&
           !p->native_struct_array && !p->native_string_depth;
}

/* A worker borrows an existing owner. Dependency links stay on the isolate
   and cannot be retained by a worker after the parent has been destroyed. */
static Binding *worker_resource(Expression *arg) {
    if (arg && arg->next) {
        if (arg->kind == FIELD) {
            Binding *field = resolve_field(arg);
            if (field->resource_provider)
                fail("runAsync requires an independent NativeResource field");
            if (field->native_resource_contract.text && field->declaring_class && !field->static_member)
                return field;
        } else if (arg->kind == VARIABLE) {
            Binding *local = find_local(arg->token.text);
            if (resource_owner(local) && !local->native_resource_contract.text)
                return local;
        }
    }
    fail("runAsync requires a strong local NativeResource or an independent resource field");
    return NULL;
}

BufferWorkerCall resolve_buffer_worker(Expression *call, Binding *binding) {
    if (!call->unsafe_context)
        fail("NativeBuffer.runAsync requires an unsafe block");
    if (binding->type != OBJECT || call->left->kind != VARIABLE || call->weak_access)
        fail("runAsync requires a strong local NativeBuffer");
    Expression *adapter = call->arguments;
    if (!adapter || adapter->kind != VARIABLE || !adapter->next || call->type_arguments ||
        find_local(adapter->token.text))
        fail("runAsync expects a native adapter, optional resources, optional error buffer and timeout");
    Function *fn = find_function(adapter->token);
    Binding *bytes = async_adapter(fn) ? fn->parameters : NULL;
    Binding *length = bytes ? bytes->next : NULL;
    if (!native_async_pointer(bytes) || bytes->native_pointer != 2 || bytes->type != TYPE_UINT8 ||
        !length || length->type != INTEGER || length->native_pointer || length->native_erased_pointer)
        fail("runAsync requires an extern C int64 adapter with c_inout uint8 and int64 parameters");
    Expression *timeout = adapter->next, *errors = NULL;
    unsigned count = 0;
    Binding *p = length->next;
    /* A lone NativePtr retains the streaming ABI. After handles or
       diagnostics it supplies a cancellation probe for fixed output. */
    int stream = p && p->type == NATIVE_PTR && !p->native_pointer;
    for (; p && p->native_pointer == 1; p = p->next) {
        Binding *owner = worker_resource(timeout);
        if (!native_async_pointer(p) || owner->native_resource_pointee != p->type)
            fail("runAsync resource does not match the adapter pointer");
        for (Expression *arg = adapter->next; arg != timeout; arg = arg->next)
            if (same_resource_place(arg, timeout))
                fail("runAsync requires distinct resource owners");
        timeout->resource_parameter = p;
        ++count;
        timeout = timeout->next;
    }
    int diagnostics = p && p->native_pointer == 2;
    if (diagnostics) {
        Binding *size = p->next;
        if (!native_async_pointer(p) || p->type != TYPE_UINT8 || !size || size->type != INTEGER ||
            size->native_pointer || size->native_erased_pointer)
            fail("runAsync expects c_inout uint8 and int64 for error data");
        p = size->next;
    }
    if (p && (p->type != NATIVE_PTR || p->native_pointer || p->next ||
              p->native_erased_pointer || p->native_nullable || p->native_take_policy))
        fail("runAsync requires a plain final NativePtr context");
    if (diagnostics || (stream && timeout->next)) {
        Binding *out = timeout->kind == VARIABLE ? find_local(timeout->token.text) : NULL;
        if (!out || out == binding || out->type != OBJECT || out->runtime_type != RT_NATIVE_BUFFER ||
            out->buffer_mode || !timeout->next)
            fail("runAsync requires a distinct strong local NativeBuffer for errors");
        errors = timeout;
        timeout = timeout->next;
    }
    if (timeout->next)
        fail("runAsync expects one positional timeout");
    return (BufferWorkerCall){fn, timeout, errors, count, stream};
}

Function *resolve_resource_wait(Expression *e, Binding *binding, int indirect) {
    if (!e->unsafe_context || e->weak_access || e->type_arguments || indirect ||
        !resource_owner(binding) || e->left->kind != VARIABLE || binding->native_resource_pointee != TYPE_UINT8)
        fail("waitReady requires an unsafe block and a strong local uint8 NativeResource");
    if (binding->native_resource_const)
        fail("waitReady requires a mutable NativeResource");
    require_positional_arguments(e);
    Expression *adapter = e->arguments;
    if (!adapter || adapter->kind != VARIABLE || find_local(adapter->token.text) ||
        !adapter->next || adapter->next->next)
        fail("waitReady expects a native adapter and timeout");
    Function *fn = find_function(adapter->token);
    Binding *state = async_adapter(fn) ? fn->parameters : NULL;
    Binding *id = state ? state->next : NULL;
    if (!native_async_pointer(state) || state->native_pointer != 2 || state->type != TYPE_UINT8 ||
        !id || id->type != TYPE_UINT64 || id->native_pointer || id->native_erased_pointer || id->next)
        fail("waitReady requires an extern C int64 adapter with c_inout uint8 and uint64 parameters");
    return fn;
}

static Expression *native_owner_input(CallArgument arg) {
    return arg.input->kind == TRANSFER ? arg.input->left : arg.input;
}

/* c_in and c_inout borrow the actual local. Alias integers use their
   Meo storage type, while record identity must match exactly. */
int validate_native_local(Binding *parameter, Binding *local, Token site) {
    if (parameter->native_pointer == 2 && local && (local->final_site || local->captured_snapshot)) {
        locate(site);
        require_local_write(local);
    }
    Type expected = parameter->type;
    if (expected >= C_INT && expected <= C_UINTMAX_T)
        expected = native_unsigned_integer_type(expected) ? TYPE_UINT64 : INTEGER;
    int optional = local && parameter->native_nullable && local->type == nullable_type(expected);
    if (!local || (local->type != expected && !optional) || local->exception_value ||
        equal(local->name, "this")) {
        locate(site);
        fail(parameter->native_nullable ?
             "nullable C pointer argument requires null or a matching local" :
             "C pointer argument requires a matching non-null local");
    }
    return optional;
}

CallArgument *bind_native_arguments(Expression *argument, Function *function, unsigned count) {
    if (callback_start(function))
        fail("callback start function '%s' is only usable by NativeCallback", function->name.text);
    if (function->parameters && function->parameters->native_release_nonzero)
        fail("status release function is only usable by NativeResource");
    CallArgument *bound = bind_call_arguments(argument, function, count);
    for (unsigned i = 0; i < count; ++i) {
        Binding *p = bound[i].parameter;
        if (p->native_pointer == 2 && bound[i].input && bound[i].input->kind == VARIABLE) {
            locate(bound[i].input->token);
            Binding *input = find_local(bound[i].input->token.text);
            if (input && (input->final_site || input->captured_snapshot)) require_local_write(input);
        }
        if (function->external && (p->native_pointer || p->type == NATIVE_RESOURCE_ARG))
            bound[i].input->resource_parameter = p;
        if (!p->native_take_policy && !p->native_owned_out) continue;
        if (p->native_take_policy && bound[i].input->kind != TRANSFER)
            fail("native transfer requires explicit transfer of a strong NativeResource local");
        Expression *owner = native_owner_input(bound[i]);
        for (unsigned j = 0; j < count; ++j) {
            if (i == j || !same_resource_place(owner, native_owner_input(bound[j]))) continue;
            if (p->native_take_policy || bound[j].parameter->native_take_policy)
                fail("native transfer owner cannot also be passed as another argument");
            fail("owned output owner cannot appear more than once in a call");
        }
    }
    return bound;
}

void validate_external_call(Expression *call) {
    const char *name = call->token.text;
    if (!call->unsafe_context)
        fail("call to external function '%s' requires an unsafe block", name);
    if (call->weak_access)
        fail("external function '%s' must be called directly", name);
    for (Expression *argument = call->arguments; argument; argument = argument->next)
        if (argument->argument_label)
            fail("external function '%s' does not accept named arguments", name);
}

Function *resolve_resource_factory(Statement *s, Function **opener_out) {
    Expression *factory = s->value->arguments;
    Expression *release = factory ? factory->next : NULL;
    if (s->runtime_constructor != RT_NATIVE_RESOURCE || !factory || !release ||
        release->next || factory->argument_label || release->argument_label)
        fail("NativeResource constructor expects a factory call and release function");
    int closed = is_null_literal(factory);
    if (!closed && (factory->kind != CALL || factory->weak_access || factory->type_arguments ||
        !factory->left || factory->left->kind != VARIABLE ||
        find_local(factory->left->token.text)))
        fail("NativeResource requires a direct external factory call");
    Function *opener = closed ? NULL : find_function_call(factory);
    if (!closed && (!opener || !opener->external ||
        (!opener->external_owned_result &&
         (opener->external_result != NATIVE_PTR || opener->external_borrowed_result))))
        fail("NativeResource requires a direct external factory call returning NativePtr or c_owned pointer");
    if (!closed)
        validate_external_call(factory);
    if (release->kind != VARIABLE || find_local(release->token.text))
        fail("NativeResource requires an external release function");
    *opener_out = opener;
    return resolve_resource_release(release->token, closed ? RESOURCE_CLOSED : RESOURCE_FACTORY, opener);
}

Function *resolve_resource_field_factory(Expression *source, Binding *field) {
    locate(source->token);
    if (source->kind != NEW_OBJECT || source->runtime_type != RT_NATIVE_RESOURCE ||
        !field->native_resource_contract.text || field->static_member || !field->declaring_class)
        fail("expected new NativeResource for an owning resource field");
    if (!source->unsafe_context)
        fail("NativeResource field construction requires an unsafe block");
    if (field->resource_provider)
        fail("cannot directly construct a dependent resource field");
    Statement init = {.value = source, .runtime_constructor = source->runtime_type};
    Function *opener;
    Function *release = resolve_resource_factory(&init, &opener);
    if (!opener)
        fail("NativeResource field construction requires a direct external factory call");
    if (release != field->native_resource_release)
        fail("NativeResource release contracts do not match");
    /* A field is the only output. No callback can re-enter Meo between
       checking the closed slot and registering the factory result. */
    if (reply_provider(opener) || callback_start(opener))
        fail("NativeResource field factory cannot register a callback");
    for (Binding *p = opener->parameters; p; p = p->next)
        if (p->native_take_policy || p->native_owned_out)
            fail("NativeResource field factory cannot consume resources or use owned outputs");
    return opener;
}

void bind_resource_contract(Binding *binding, Function *release) {
    Binding *parameter = release->parameters;
    binding->native_resource_release = release;
    binding->native_resource_pointee = parameter->native_pointer ? parameter->type : INVALID;
    binding->native_resource_const = parameter->native_pointer == 1;
}

/* A specialized signature needs concrete referents before its first call.
   Ordinary declarations use the same rules after all names are available. */
void resolve_parameter(Function *function, Binding *parameter) {
    if (parameter->buffer_mode) function->scoped_borrow = "buffer";
    if (parameter->type == VOID)
        fail("parameter '%s' cannot have type void", parameter->name);
    if (parameter->resource_mode) {
        function->scoped_borrow = "resource";
        if (!parameter->native_resource_release) {
            Function *release = resolve_resource_release(parameter->native_resource_contract, RESOURCE_NAMED, NULL);
            bind_resource_contract(parameter, release);
            if (parameter->resource_mode == RESOURCE_MUT && parameter->native_resource_const)
                fail("mutable borrow requires a mutable release contract");
            if (parameter->resource_mode == RESOURCE_READ)
                parameter->native_resource_const = 1;
        }
    } else if (parameter->type == WEAK && !parameter->class_type && parameter->class_name.text) {
        parameter->class_type = reference_class(parameter->class_name, parameter->list_type);
    }
    if (function->generic_origin && (parameter->type == EMBEDDED ||
        (parameter->type == WEAK && !parameter->class_type && !parameter->list_type && !parameter->runtime_type)))
        fail("generic parameter '%s' requires a value or weak reference", parameter->name);
}

Binding *list_swap_argument(Expression *call, Binding *receiver) {
    Expression *arg = call->arguments;
    Binding *other = arg && arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
    if (!value_list(receiver->list_type) || call->left->kind != VARIABLE ||
        (receiver->type != OBJECT && receiver->type != WEAK) ||
        !other || arg->next || arg->argument_label || other->type != WEAK ||
        other->list_type != receiver->list_type) {
        if (arg) locate(arg->token);
        fail("swapContents requires two matching value lists and an explicit w_ argument");
    }
    return other;
}

int native_view_readonly(const Binding *backing) {
    return backing->runtime_type == RT_NATIVE_RESOURCE ? backing->native_resource_const :
           backing->buffer_mode == BUFFER_READ;
}

static int buffer_access(const Binding *parameter) {
    if (parameter->runtime_type == RT_NATIVE_BUFFER)
        return parameter->buffer_mode ? parameter->buffer_mode : BUFFER_MUT;
    switch (parameter->type) {
    case NATIVE_CONST_BUFFER_ARG: case NATIVE_CONST_BYTE_ARRAY_ARG: return BUFFER_READ;
    case NATIVE_BUFFER_ARG: case NATIVE_BYTE_ARRAY_ARG: return BUFFER_MUT;
    default: return BUFFER_LOCAL;
    }
}

static Binding *buffer_root(Binding *b) {
    return b && b->borrow_root ? b->borrow_root : b;
}

Binding *buffer_argument_binding(CallArgument *bound, unsigned order) {
    Binding *param = bound[order].parameter;
    Expression *input = bound[order].input;
    if (param->runtime_type == RT_NATIVE_VIEW) fail("borrowed view requires c_reply dispatch");
    Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
    if (!local || local->type != OBJECT || local->runtime_type != RT_NATIVE_BUFFER)
        fail("%s argument requires a strong NativeBuffer local", type_name(param->type));
    if (local->buffer_mode && param->runtime_type == RT_NATIVE_BUFFER && !param->buffer_mode)
        fail("cannot forward a scoped buffer to a C export");
    int access = buffer_access(param);
    if (access == BUFFER_MUT) require_buffer_write(local);
    /* Existing unsafe C calls on owned locals permit explicit pointer aliases.
       Scoped forwarding must still enforce the Meo parameter contract. */
    /* Collapse local alias chains to the original binding. Forwarding
       enforces exclusivity again at every call boundary. */
    for (unsigned i = 0; i < order; ++i) {
        int prior = buffer_access(bound[i].parameter);
        Expression *arg = bound[i].input;
        Binding *previous = arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
        if (!local->buffer_mode && !param->buffer_mode &&
            previous && !previous->buffer_mode && !bound[i].parameter->buffer_mode)
            continue;
        if (prior && (access == BUFFER_MUT || prior == BUFFER_MUT) &&
            arg->kind == VARIABLE && buffer_root(find_local(arg->token.text)) == buffer_root(local))
            fail("conflicting buffer arguments for '%s'", local->name);
    }
    return local;
}

Binding *resource_argument_binding(CallArgument *bound, unsigned order) {
    Binding *parameter = bound[order].parameter;
    Expression *input = bound[order].input;
    if (is_null_literal(input))
        return NULL;
    if (input->kind == TRANSFER)
        fail("weak resource parameter cannot accept transfer");
    Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
    if (!resource_accessible(local))
        fail("resource parameter requires a NativeResource local or weak parameter");
    if (parameter->resource_mode == RESOURCE_MUT && local->native_resource_const)
        fail("cannot mutably borrow a read-only resource");
    if (local->native_resource_release != parameter->native_resource_release)
        fail("NativeResource release contracts do not match");
    for (unsigned j = 0; j < order; ++j) {
        Binding *other = bound[j].parameter;
        if (!other->resource_mode) continue;
        Expression *prior = bound[j].input;
        if (prior->kind == VARIABLE && equal(prior->token.text, local->name) &&
            (other->resource_mode != RESOURCE_READ || parameter->resource_mode != RESOURCE_READ))
            fail("conflicting resource arguments for '%s'", local->name);
    }
    return local;
}

void validate_parameters(Function *function) {
    if (function->owner)
        check_method_records(function);
    if (function->generic_template)
        return;
    int unsupported_borrow = function->c_export ||
        function->external || function->closure_invoke || function->abstract_method ||
        function->declares_virtual || function->declares_override ||
        (function->owner && function->owner->interface_type);
    int unsupported_resource = unsupported_borrow || function->struct_owner;
    if (function->native_result_release.text && unsupported_resource)
        fail("NativeResource returns require an internal top-level function or concrete class method");
    if (function->native_result_release.text)
        function->result_release = resolve_resource_release(function->native_result_release, RESOURCE_NAMED, NULL);
    if (function->type == WEAK)
        weak_result_class(function);
    StructType *result = struct_for_type(base_value_type(function->type));
    if (!function->external && result && result->native_opaque)
        fail("opaque C struct '%s' cannot be returned by value", result->name.text);
    if (result && result->exception_type) {
        locate(function->name);
        fail("functions cannot return exception values");
    }
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        if (parameter->buffer_mode && unsupported_borrow)
            fail("buffer parameters require an internal function or concrete method");
        if (parameter->resource_mode && unsupported_resource)
            fail("resource parameters require an internal function or concrete class method");
        resolve_parameter(function, parameter);
        StructType *parameter_type = struct_for_type(base_value_type(parameter->type));
        if (parameter_type && parameter_type->native_opaque &&
            !parameter->native_pointer && !parameter->native_erased_pointer)
            fail("opaque C struct '%s' cannot be passed by value", parameter_type->name.text);
        if (parameter_type && parameter_type->exception_type) {
            locate(function->name);
            fail("functions cannot accept exception values");
        }
    }
}

void validate_specialization_types(void) {
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        if (!structure->defined) {
            locate(structure->name);
            fail("unknown value type '%s'", structure->name.text);
        }
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
    }
    for (MapType *type = meo_context->map_types; type; type = type->next) {
        if (type->key == WEAK || type->key == EMBEDDED) {
            type->key_referent = reference_class(type->key_referent_name, type->key_collection);
            if (type->key == EMBEDDED && !type->key_collection && type->key_referent->interface_type)
                fail("an embedded collection key requires a class type");
        } else if (!map_key_supported(type->key)) {
            locate(type->declaration);
            if (type->value == VOID)
                fail("type '%s' is not a supported set element", type_name(type->key));
            fail("type '%s' is not a supported map key", type_name(type->key));
        }
        if (type->stream_value) continue;
        if (type->value == WEAK || type->value == EMBEDDED)
            type->referent = reference_class(type->referent_name, type->value_collection);
        if (type->value == EMBEDDED && !type->value_collection && type->referent->interface_type)
            fail("an embedded map requires a class value type");
    }
}

static int same_reply_inputs(Binding *a, Binding *b) {
    for (; a && b; a = a->next, b = b->next) {
        if (a->type != b->type || a->list_type != b->list_type || a->runtime_type != b->runtime_type) return 0;
        if (a->type == WEAK && (!a->list_type || weak_list(a->list_type)) &&
            reference_class(a->class_name, 0) != reference_class(b->class_name, 0)) return 0;
    }
    return !a && !b;
}

/* Native fields are declared in dependency order. Avoid expanding repeated
   subtrees of a nested record more than once. Clang checks the final size. */
static void check_reply_record(StructType *record, const char *path) {
    if (!record->native_struct || record->native_opaque || record->managed)
        fail("c_reply requires a complete pointer-free extern C struct at %s", path);
    if (record->reply_checked) return;
    for (Binding *f = record->fields; f; f = f->next) {
        locate(f->declaration);
        StructType *nested = struct_for_type(f->type);
        if (nested) {
            size_t n = strlen(path) + strlen(f->name) + 2;
            char *child = allocate(n);
            snprintf(child, n, "%s.%s", path, f->name);
            check_reply_record(nested, child);
        } else if (!is_primitive_scalar(f->type) || f->native_field_count > 8192)
            fail("c_reply ineligible record field %s.%s", path, f->name);
    }
    record->reply_checked = 1;
}

/* This is a list-only encoding. Never set reply_checked for a managed
   record: its Meo representation cannot be used as a C value. */
static void check_reply_text_row(StructType *row) {
    if (row->reply_text_fields) return;
    if (!row->boundary_record || !row->fields || row->exception_type || row->enum_type ||
        row->callable_type || row->contains_native_pointer)
        fail("c_reply requires a record of non-null string fields");
    unsigned count = 0;
    for (Binding *field = row->fields; field; field = field->next) {
        locate(field->declaration);
        if (field->type != TEXT)
            fail("c_reply requires a non-null string field at %s.%s", row->name.text, field->name);
        ++count;
    }
    row->reply_text_fields = count;
}

static void check_reply_shape(Function *fn, Binding *reply) {
    locate(reply->declaration);
    if (reply->next || fn->atomic_safe || !is_primitive_scalar(fn->external_result) ||
        fn->external_owned_result || fn->external_borrowed_result || fn->external_erased_result)
        fail("c_reply requires a final marker and ordinary scalar provider result");
    Binding *sink = reply->reply_result;
    MapType *output_map = map_type(sink->list_type);
    if (sink->list_type) {
        locate(sink->declaration);
        if (output_map) {
            if (!is_primitive_scalar(output_map->key) || output_map->key == FLOAT ||
                output_map->key == FLOAT32 ||
                (output_map->value != VOID && !is_primitive_scalar(output_map->value)))
                fail("c_reply output requires scalar keys and values");
        } else if (value_list(sink->list_type)) {
            Type type = list_element_type(sink->list_type);
            StructType *record = struct_for_type(type);
            if (record) check_reply_record(record, record->name.text);
            else if (!is_primitive_scalar(type)) fail("c_reply output requires a scalar or verified record list");
        } else if (sink->list_type == LIST_WEAK) {
            sink->class_type = reference_class(sink->class_name, LIST_WEAK);
            Binding *q = fn->parameters;
            while (q != reply && (q->type != WEAK || q->list_type ||
                   reference_class(q->class_name, 0) != sink->class_type)) q = q->next;
            if (q == reply) fail("c_reply weak output requires a matching individual provider ID");
        } else fail("c_reply requires a flat output collection");
    }
    unsigned count = 0;
    for (Binding *p = fn->parameters; p != reply; p = p->next) {
        locate(p->declaration);
        count += p->list_type ? 2 : 1;
        if (count > 30 || (!is_primitive_scalar(p->type) && p->type != WEAK) ||
            p->native_pointer || p->native_erased_pointer || p->native_string_depth ||
            p->native_nullable || p->native_take_policy || p->native_release_nonzero)
            fail("c_reply requires zero to 30 provider scalars or weak class IDs within 32 C parameters");
        if (p->type == WEAK) {
            if (!is_primitive_scalar(reply->reply_output) && !sink->list_type)
                fail("c_reply weak class IDs require a scalar answer");
            resolve_parameter(fn, p);
            if (!p->class_type || p->class_type->interface_type || p->class_type->task_result ||
                p->class_type->channel_message || p->class_type->generic_instance)
                fail("c_reply weak ID requires a concrete class");
        }
    }
    /* Ticket first, then logical inputs, then one answer group. */
    unsigned expanded = sink->list_type ? (output_map && output_map->value != VOID ? 6 : 4) :
                        reply->reply_output == TEXT ? 4 : 2;
    for (Binding *p = reply->reply_inputs; p; p = p->next) {
        locate(p->declaration);
        MapType *map = map_type(p->list_type);
        if (p->runtime_type == RT_NATIVE_VIEW) {
            if (p != reply->reply_inputs || p->next || !is_primitive_scalar(reply->reply_output) || sink->list_type)
                fail("borrow bytes requires one input and a scalar answer");
            expanded += 2;
            continue;
        }
        expanded += (map && map->value != VOID) || nested_list(p->list_type) ? 4 : (p->type == TEXT || p->list_type ? 2 : 1);
        if (expanded > 32) fail("c_reply inputs exceed 32 expanded C parameters");
        StructType *record = struct_for_type(p->type);
        if (record) check_reply_record(record, record->name.text);
        if (p->type != WEAK) continue;
        if (!is_primitive_scalar(reply->reply_output) && !sink->list_type)
            fail("c_reply snapshots and weak class IDs require a scalar answer");
        if (p->list_type) {
            if (map) {
                if (!is_primitive_scalar(map->key) || map->key == FLOAT || map->key == FLOAT32 ||
                    (map->value != VOID && !is_primitive_scalar(map->value)))
                    fail("c_reply map and set snapshots require hashable scalar keys and scalar values");
            } else if (nested_list(p->list_type)) {
                int child = nested_list_child(p->list_type);
                if (weak_list(p->list_type) || !value_list(child) ||
                    !is_primitive_scalar(list_element_type(child)))
                    fail("c_reply rows require one level of embedded scalar lists");
            } else if (value_list(p->list_type)) {
                Type element = list_element_type(p->list_type);
                StructType *row = struct_for_type(element);
                if (row && !row->native_struct) check_reply_text_row(row);
                else if (row) check_reply_record(row, row->name.text);
                else if (!is_primitive_scalar(element) && element != TEXT)
                    fail("c_reply list snapshots require scalars, strings or verified records");
            } else if (p->list_type == LIST_WEAK) {
                p->class_type = reference_class(p->class_name, p->list_type);
                Binding *source = fn->parameters;
                while (source != reply && (!source->list_type || source->class_type != p->class_type))
                    source = source->next;
                if (source == reply) fail("c_reply ID array requires a matching provider list");
            } else fail("c_reply requires a supported snapshot element type");
            continue;
        }
        p->class_type = reference_class(p->class_name, 0);
        Binding *source = fn->parameters;
        while (source != reply && (source->type != WEAK || source->list_type || source->class_type != p->class_type))
            source = source->next;
        if (source == reply) fail("c_reply weak ID requires a matching provider class");
    }
    locate(reply->reply_result->declaration);
    StructType *result = struct_for_type(reply->reply_output);
    if (result) check_reply_record(result, result->name.text);
}

static int same_external_signature(Function *left, Function *right) {
    Binding *a = left->parameters, *b = right->parameters;
    if (left->external_result != right->external_result ||
        left->external_borrowed_result != right->external_borrowed_result ||
        left->external_owned_result != right->external_owned_result ||
        left->external_erased_result != right->external_erased_result)
        return 0;
    for (; a && b; a = a->next, b = b->next)
        if (a->type != b->type || a->native_pointer != b->native_pointer ||
            a->native_erased_pointer != b->native_erased_pointer ||
            a->native_owned_out != b->native_owned_out ||
            a->native_owned_out_conditional != b->native_owned_out_conditional ||
            a->native_owned_out_policy != b->native_owned_out_policy ||
            a->native_take_policy != b->native_take_policy ||
            a->native_release_nonzero != b->native_release_nonzero ||
            a->native_take_magnitude != b->native_take_magnitude ||
            a->native_take_negative != b->native_take_negative ||
            a->native_struct_array != b->native_struct_array ||
            a->native_string_depth != b->native_string_depth ||
            a->reply_input != b->reply_input || a->reply_output != b->reply_output ||
            a->reply_bytes != b->reply_bytes || a->reply_entries != b->reply_entries ||
            !same_reply_inputs(a->reply_inputs, b->reply_inputs) ||
            !same_reply_inputs(a->reply_result, b->reply_result) ||
            (a->type == WEAK && (a->list_type != b->list_type ||
             reference_class(a->class_name, a->list_type) != reference_class(b->class_name, b->list_type))) ||
            a->native_nullable != b->native_nullable)
            return 0;
    return !a && !b;
}

static void validate_native_result_policy(Function *function, int policy, int owned_output) {
    int pointer_policy = policy == 4 || policy == 5;
    int integer_policy = policy >= 6 && policy <= 9;
    int pointer_result =
        function->external_owned_result || function->external_borrowed_result ||
        function->external_erased_result || function->external_result == NATIVE_PTR ||
        function->external_result == NATIVE_CONST_PTR ||
        function->external_result == CSTRING;
    int bool_result = function->external_result == BOOL &&
                      !function->external_borrowed_result &&
                      !function->external_owned_result &&
                      !function->external_erased_result;
    int integer_result = !function->external_borrowed_result &&
                         !function->external_owned_result &&
                         !function->external_erased_result &&
                         (is_integer_type(function->external_result) ||
                          (function->external_result >= C_INT &&
                           function->external_result <= C_UINTMAX_T));
    if (pointer_policy && !pointer_result) {
        if (owned_output)
            fail("conditional owned outputs using nullness require a C pointer result");
        fail("c_take_if_null and c_take_if_nonnull require a C pointer result");
    }
    if (integer_policy && !integer_result) {
        if (owned_output)
            fail("conditional owned outputs using integer predicates require an integer result (use true/false for bool)");
        if (policy <= 7)
            fail("c_take_if_zero and c_take_if_nonzero require an integer result (use true/false for bool)");
        fail("c_take_if_eq and c_take_if_ne require an integer result (use true/false for bool)");
    }
    if ((policy == 1 || policy == 2) && !bool_result) {
        if (owned_output)
            fail("c_owned_out_if_true and c_owned_out_if_false require a bool (_Bool) result");
        fail("c_take_if_true and c_take_if_false require a bool (_Bool) result");
    }
}

void validate_functions(int require_main) {
    validate_structs();
    validate_specialization_types();
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        validate_class_members(class_type);
    validate_pending_layouts();
    order_classes();
    validate_generic_constraints();
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        validate_inheritance(class_type);
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        validate_contracts(class_type);
    if (require_main && !find_function((Token){NAME, "main", 1, NULL}))
        fail("a runnable program requires void main()");
    for (Function *function = meo_context->functions; function; function = function->next) {
        locate(function->name);
        if (function->c_export) {
            if (equal(function->name.text, "main") || equal(function->name.text, "context_create") ||
                equal(function->name.text, "context_destroy") ||
                equal(function->name.text, "last_error") || equal(function->name.text, "last_error_message") ||
                equal(function->name.text, "buffer_release") ||
                equal(function->name.text, "abi_version"))
                fail("reserved C export name '%s'", function->name.text);
            validate_library_abi_type(function->type, "result", 1);
            if (function->type != VOID && !is_integer_type(function->type) && function->type != CHAR4 && function->type != FLOAT &&
                function->type != FLOAT32 && function->type != BOOL && function->type != TEXT)
                if (!struct_for_type(function->type))
                    fail("C export result must be void, a fixed-width integer, char4, float32, float64, bool, or string");
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
                if (parameter->library_array) {
                    if (parameter->library_struct_pointer || parameter->type != WEAK)
                        fail("C array annotations require a List<T> parameter with a value element type");
                    validate_export_collection(parameter->list_type, parameter->library_array == 2);
                    continue;
                }
                validate_library_abi_type(parameter->type, "parameter", parameter->library_struct_pointer != 2);
                if (parameter->library_struct_pointer && !struct_for_type(parameter->type))
                    fail("C export %s parameter requires an unmanaged Meo struct",
                         parameter->library_struct_pointer == 2 ? "c_inout" : "c_in");
                if (!is_integer_type(parameter->type) && parameter->type != CHAR4 && parameter->type != FLOAT &&
                    parameter->type != FLOAT32 && parameter->type != BOOL && parameter->type != TEXT &&
                    !(parameter->type == OBJECT && parameter->runtime_type == RT_NATIVE_BUFFER) &&
                    !struct_for_type(parameter->type))
                    fail("C export parameters must be a fixed-width integer, char4, float32, float64, bool, string, NativeBuffer, or an unmanaged Meo struct");
            }
        }
        if (function->external) {
            if (equal(function->name.text, "main") || equal(native_symbol(function), "main"))
                fail("entry point 'main' cannot be external");
            for (StructType *s = meo_context->structs; s; s = s->next)
                if (s->native_struct && !native_tag(s) && equal(s->native_alias, native_symbol(function)))
                    fail("C symbol '%s' conflicts with a C typedef", native_symbol(function));
            /* Local overload buckets do not index C spellings. Check aliased
               imports independently, including ownership and transfer policy. */
            if (function->native_alias) {
                for (Function *other = meo_context->functions; other; other = other->next) {
                    if (!other->external || other == function ||
                        !equal(native_symbol(other), native_symbol(function))) continue;
                    if (!same_external_signature(function, other))
                        fail("conflicting external declarations for '%s'", native_symbol(function));
                    Module *a = token_module(function->name), *b = token_module(other->name);
                    if (a == b || !a || !b || a->package != b->package)
                        fail("ambiguous C symbol '%s' in external bindings", native_symbol(function));
                }
            }
            if (generic_function_export(function->name) >= 0)
                fail("external function '%s' cannot be overloaded", function->name.text);
            StructType *result_struct = struct_for_type(function->external_result);
            if (result_struct && result_struct->callable_type)
                fail("a Meo callable cannot be returned as a C function pointer");
            if (result_struct && result_struct->native_opaque &&
                (!function->external_owned_result && !function->external_erased_result))
                fail("opaque C struct '%s' cannot be returned by value or copied with c_borrow",
                     result_struct->name.text);
            if (result_struct && !result_struct->native_struct)
                fail("external struct result requires a C struct type");
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
                if (string_sink_result(function) &&
                    (parameter->native_pointer || parameter->native_erased_pointer ||
                     parameter->native_string_depth || parameter->native_struct_array ||
                     !(parameter->type == TEXT || is_integer_type(parameter->type) ||
                       parameter->type == BOOL || parameter->type == CHAR4 ||
                       parameter->type == FLOAT || parameter->type == FLOAT32)))
                    fail("c_out string requires scalar or c_in string inputs");
                if (parameter->type == WEAK && (!reply_provider(function) ||
                    !reply_parameter(function)->reply_inputs)) {
                    locate(parameter->declaration);
                    fail("weak class IDs require a parenthesized c_reply");
                }
                if (parameter->type == C_REPLY && parameter->reply_inputs) {
                    check_reply_shape(function, parameter);
                } else if (parameter->type == C_REPLY) {
                    Binding *seed = function->parameters;
                    if (parameter != seed->next || parameter->next || seed->type != parameter->reply_input ||
                        seed->native_pointer || seed->native_erased_pointer || seed->native_string_depth ||
                        function->external_result != parameter->reply_output || function->external_owned_result ||
                        function->external_borrowed_result || function->external_erased_result ||
                        function->atomic_safe) {
                        locate(parameter->declaration);
                        fail("c_reply requires an ordinary extern C %s (%s, c_reply<%s, %s>)",
                             type_name(parameter->reply_output), type_name(parameter->reply_input),
                             type_name(parameter->reply_input), type_name(parameter->reply_output));
                    }
                }
                if (parameter->type == C_CALLBACK_INT64 || parameter->type == C_CALLBACK_DONE) {
                    Binding *context = function->parameters->next;
                    Binding *done = context ? context->next : NULL;
                    if (!callback_start(function) || function->external_result != NATIVE_PTR ||
                        !done || context->type != NATIVE_PTR || done->type != C_CALLBACK_DONE || done->next)
                        fail("callback parameters require a NativeCallback start signature "
                             "NativePtr (c_callback_int64, NativePtr, c_callback_done)");
                }
                if (parameter->native_release_nonzero) {
                    if (function->parameters != parameter || parameter->next ||
                        function->external_result != C_INT ||
                        function->external_owned_result || function->external_borrowed_result ||
                        function->external_erased_result || parameter->native_take_policy ||
                        parameter->native_owned_out || parameter->native_erased_pointer ||
                        parameter->native_nullable || parameter->native_struct_array ||
                        (!parameter->native_pointer && parameter->type != NATIVE_PTR))
                        fail("c_release_if_nonzero requires c_int result and exactly one non-nullable NativePtr or typed c_in/c_inout pointer");
                }
                if (parameter->native_take_policy)
                    validate_native_result_policy(function, parameter->native_take_policy, 0);
                if (parameter->native_owned_out_conditional)
                    validate_native_result_policy(function, parameter->native_owned_out_policy, 1);
                if (parameter->native_pointer || parameter->native_erased_pointer) {
                    StructType *structure = struct_for_type(parameter->type);
                    if (structure && structure->native_opaque && parameter->native_struct_array)
                        fail("opaque C struct '%s' cannot be an array element", structure->name.text);
                    if (structure && !structure->native_struct)
                        fail("C pointer parameter '%s' requires a C struct type", parameter->name);
                    if (!structure &&
                        !is_integer_type(parameter->type) && parameter->type != FLOAT &&
                        parameter->type != FLOAT32 && parameter->type != CHAR4 &&
                        parameter->type != BOOL &&
                        !(parameter->type >= C_INT && parameter->type <= C_UINTMAX_T))
                        fail("C pointer parameter '%s' requires a C struct or supported scalar type", parameter->name);
                } else {
                    StructType *structure = struct_for_type(parameter->type);
                    if (structure && structure->callable_type)
                        fail("external parameter '%s' cannot use a Meo callable as a C function pointer",
                             parameter->name);
                    if (structure && structure->native_opaque)
                        fail("opaque C struct '%s' cannot be passed by value", structure->name.text);
                    if (structure && !structure->native_struct)
                        fail("external struct parameter '%s' requires a C struct type", parameter->name);
                }
                for (Binding *previous = function->parameters; previous != parameter; previous = previous->next)
                    if (equal(parameter->name, previous->name))
                        fail("duplicate parameter '%s'", parameter->name);
            }
        }
        for (Function *other = function_bucket(function->name.text); other != function; other = other->next_in_bucket) {
            if (other->generic_instance || function->generic_instance ||
                !equal(function->name.text, other->name.text) ||
                (!function->external && !other->external))
                continue;
            if (same_declaration_name(function->name, other->name))
                fail("external function '%s' cannot be overloaded or redeclared in the same module",
                     function->name.text);
            if (function->external && other->external && !function->native_alias && !other->native_alias &&
                !same_external_signature(function, other))
                fail("conflicting external declarations for '%s'", function->name.text);
        }
        if (!function->generic_instance) {
            Function *first = find_function_with_arity(function->name, parameter_count(function));
            if (first != function)
                declaration_error(function->name, first ? first->name : (Token){0},
                                  "duplicate function '%s' with %u parameters", function->name.text,
                                  parameter_count(function));
        }
        if (equal(function->name.text, "main")) {
            if (!meo_context->allow_non_entry_main &&
                token_module(function->name) != meo_context->entry_module)
                fail("main may only be declared in the entry module");
            if (function->type != VOID || function->parameters)
                fail("entry point must be void main()");
        }
        if (ios_lifecycle_callback_name(function->name.text)) {
            if (token_module(function->name) != meo_context->entry_module)
                fail("iOS application lifecycle callback '%s' must be in the entry module",
                     function->name.text);
            if (function->external || function->owner || function->struct_owner ||
                function->generic_template || function->generic_instance ||
                function->type != VOID || function->parameters)
                fail("iOS application lifecycle callback '%s' must be a non-generic top-level void function with no parameters",
                     function->name.text);
        }
        validate_parameters(function);
    }
    /* Check participation after resolving all channel and ABI signatures,
       including indirect uses through fields and collection elements. */
    for (StructType *s = meo_context->structs; s; s = s->next) {
        if (s->boundary_record && !s->channel_payload && !s->library_depth && !s->reply_text_fields) {
            locate(s->name);
            fail("record '%s' must be used by a channel, C export or c_reply text row", s->name.text);
        }
    }
    unsigned next_reply = 0;
    for (Function *fn = meo_context->functions; fn; fn = fn->next) {
        if (!reply_provider(fn)) continue;
        Binding *reply = reply_parameter(fn);
        if (!reply->reply_inputs) continue;
        reply->reply_id = 0;
        for (Function *other = meo_context->functions; other != fn; other = other->next) {
            if (reply_provider(other) && same_external_signature(fn, other)) {
                reply->reply_id = reply_parameter(other)->reply_id;
                break;
            }
        }
        if (!reply->reply_id) reply->reply_id = ++next_reply;
    }
}
