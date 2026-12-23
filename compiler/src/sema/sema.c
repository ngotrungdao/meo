#include "sema_internal.h"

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
                    generic_class_export(name) >= 0 || generic_struct_export(name) >= 0 ||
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
                for (Function *function = vo4_context->functions; function; function = function->next) {
                    if (token_module(function->name) == entry->module && equal(function->name.text, name.text)) {
                        found = 1;
                        exported |= function->exported;
                    }
                }
                int generic_struct = generic_struct_export(name);
                found |= generic_struct >= 0;
                exported |= generic_struct == 1;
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

void bind_resource_contract(Binding *binding, Function *release) {
    Binding *parameter = release->parameters;
    binding->native_resource_release = release;
    binding->native_resource_pointee = parameter->native_pointer ? parameter->type : INVALID;
    binding->native_resource_const = parameter->native_pointer == 1;
}

/* A specialized signature needs concrete referents before its first call.
   Ordinary declarations use the same rules after all names are available. */
void resolve_parameter(Function *function, Binding *parameter) {
    if (parameter->buffer_mode) function->scoped_borrow = parameter->list_type ? "list" : "buffer";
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

void validate_return_ownership(Expression *value) {
    if (value && value->kind == LAMBDA)
        fail("capturing closures cannot be returned");
    if (value && value->kind == VARIABLE) {
        Binding *returned = find_local(value->token.text);
        if (returned && returned->closure_owner)
            fail("capturing closure owner '%s' cannot be returned", returned->name);
    }
}

void require_resource_transfer(const Binding *source, const char *diagnostic) {
    if (resource_borrowed(source))
        fail("cannot transfer a weak resource parameter");
    if (!resource_owner(source))
        fail("%s", diagnostic);
}

void require_buffer_write(const Binding *buffer) {
    if (buffer->buffer_mode == BUFFER_READ)
        fail("cannot write through a read-only NativeBuffer");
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

Binding *buffer_argument_binding(CallArgument *bound, unsigned order) {
    Binding *param = bound[order].parameter;
    Expression *input = bound[order].input;
    Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
    if (!local || local->type != OBJECT || local->runtime_type != RT_NATIVE_BUFFER)
        fail("%s argument requires a strong NativeBuffer local", type_name(param->type));
    if (local->buffer_mode && param->runtime_type == RT_NATIVE_BUFFER && !param->buffer_mode)
        fail("cannot forward a scoped buffer to a C export");
    int access = buffer_access(param);
    if (access == BUFFER_MUT) require_buffer_write(local);
    /* Existing unsafe C calls on owned locals permit explicit pointer aliases.
       Scoped forwarding must still enforce the Vo4 parameter contract. */
    if (!local->buffer_mode && !param->buffer_mode) return local;
    /* A scoped alias can only come from a direct binding. Every forwarding
       call enforces exclusivity, so distinct parameters cannot hide a writer. */
    for (unsigned i = 0; i < order; ++i) {
        int prior = buffer_access(bound[i].parameter);
        Expression *arg = bound[i].input;
        if (prior && (access == BUFFER_MUT || prior == BUFFER_MUT) &&
            arg->kind == VARIABLE && find_local(arg->token.text) == local)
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
    for (StructType *structure = vo4_context->structs; structure; structure = structure->next) {
        if (!structure->defined) {
            locate(structure->name);
            fail("unknown struct '%s'", structure->name.text);
        }
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
    }
    for (MapType *type = vo4_context->map_types; type; type = type->next) {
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
        if (type->value == WEAK || type->value == EMBEDDED)
            type->referent = reference_class(type->referent_name, type->value_collection);
        if (type->value == EMBEDDED && !type->value_collection && type->referent->interface_type)
            fail("an embedded map requires a class value type");
    }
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

static int validate_export_collection(int tag, int mutable);

static int library_abi_struct_supported(StructType *structure, int direct) {
    if (!structure || !structure->defined || structure->native_struct ||
        structure->native_opaque || structure->exception_type ||
        structure->callable_type || (structure->managed && !direct))
        return 0;
    if (structure->enum_type)
        return 1;
    if (structure->library_depth < 0)
        fail("recursive C export collection through struct '%s' requires a finite view type", structure->name.text);
    if (structure->library_depth)
        return 1;
    if (!structure->fields)
        return 0;
    structure->library_depth = -1;
    int depth = 1;
    for (Binding *field = structure->fields; field; field = field->next) {
        StructType *nested = struct_for_type(field->type);
        if (direct && field->type == TEXT)
            continue;
        if ((field->type >= NULL_INTEGER && field->type <= NULL_BOOL) || field->type == NULL_CHAR4)
            continue;
        int child = 0;
        if (direct && field->type == EMBEDDED && field->list_type) {
            child = validate_export_collection(field->list_type, 0);
        } else if (nested) {
            if (!library_abi_struct_supported(nested, direct))
                return 0;
            child = nested->library_depth;
        } else if (!(field->type >= INTEGER && field->type <= TYPE_UINT64) &&
                   field->type != FLOAT && field->type != FLOAT32 &&
                   field->type != BOOL && field->type != CHAR4) {
            return 0;
        }
        if (child >= depth)
            depth = child + 1;
    }
    structure->library_depth = depth;
    return 1;
}

static void validate_library_abi_type(Type type, const char *role, int direct) {
    StructType *structure = struct_for_type(type);
    if (!structure)
        return;
    if (!library_abi_struct_supported(structure, direct))
        fail("C export %s struct '%s' must be non-empty and contain only %s",
             role, structure->name.text, direct ?
             "supported values, strings, nested structs or owned value collections (no weak references)" :
             "fixed-width numeric, bool, char4, or nested unmanaged struct fields");
}

static int validate_array_element(Type element, int allow_managed) {
    element = base_value_type(element);
    if (!allow_managed && element == TEXT)
        fail("C export c_array_inout does not yet support string elements");
    if (!is_integer_type(element) && element != CHAR4 && element != FLOAT &&
        element != FLOAT32 && element != BOOL && element != TEXT &&
        !struct_for_type(element))
        fail("C export c_array elements must be fixed-width numeric, bool, char4, string, enum, flags, or a supported Vo4 struct");
    validate_library_abi_type(element, "array element", allow_managed);
    StructType *s = struct_for_type(element);
    return s ? s->library_depth : 0;
}

static int validate_export_collection(int tag, int mutable) {
    if (map_or_set_tag(tag)) {
        MapType *map = map_type(tag);
        if (map->key == WEAK || map->key == EMBEDDED)
            fail("C array map keys and set elements must be hashable values");
        int key = validate_array_element(map->key, !mutable);
        int value = 0;
        if (map->value_collection && map->value == EMBEDDED)
            value = validate_export_collection(map->value_collection, mutable);
        else if (map->value != VOID)
            value = validate_array_element(map->value, !mutable);
        return key > value ? key : value;
    } else if (nested_list(tag) && !weak_list(tag)) {
        return validate_export_collection(nested_list_child(tag), mutable);
    } else if (value_list(tag)) {
        return validate_array_element(list_element_type(tag), !mutable);
    } else {
        fail("C array annotations require a List<T> parameter with a value element type or an embedded collection of supported values");
        return 0;
    }
}

void validate_functions(int require_main) {
    validate_structs();
    validate_specialization_types();
    infer_struct_mutation();
    for (Class *class_type = vo4_context->classes; class_type; class_type = class_type->next)
        validate_class_members(class_type);
    validate_late_generic_structs();
    order_classes();
    validate_generic_constraints();
    for (Class *class_type = vo4_context->classes; class_type; class_type = class_type->next)
        validate_inheritance(class_type);
    for (Class *class_type = vo4_context->classes; class_type; class_type = class_type->next)
        validate_contracts(class_type);
    if (require_main && !find_function((Token){NAME, "main", 1, NULL}))
        fail("a runnable program requires void main()");
    for (Function *function = vo4_context->functions; function; function = function->next) {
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
                    fail("C export %s parameter requires an unmanaged Vo4 struct",
                         parameter->library_struct_pointer == 2 ? "c_inout" : "c_in");
                if (!is_integer_type(parameter->type) && parameter->type != CHAR4 && parameter->type != FLOAT &&
                    parameter->type != FLOAT32 && parameter->type != BOOL && parameter->type != TEXT &&
                    !(parameter->type == OBJECT && parameter->runtime_type == RT_NATIVE_BUFFER) &&
                    !struct_for_type(parameter->type))
                    fail("C export parameters must be a fixed-width integer, char4, float32, float64, bool, string, NativeBuffer, or an unmanaged Vo4 struct");
            }
        }
        if (function->external) {
            if (equal(function->name.text, "main"))
                fail("entry point 'main' cannot be external");
            if (generic_function_export(function->name) >= 0)
                fail("external function '%s' cannot be overloaded", function->name.text);
            StructType *result_struct = struct_for_type(function->external_result);
            if (result_struct && result_struct->callable_type)
                fail("a Vo4 callable cannot be returned as a C function pointer");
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
                        fail("external parameter '%s' cannot use a Vo4 callable as a C function pointer",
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
            if (token_module(function->name) == token_module(other->name))
                fail("external function '%s' cannot be overloaded or redeclared in the same module",
                     function->name.text);
            if (function->external && other->external && !same_external_signature(function, other))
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
            if (token_module(function->name) != vo4_context->entry_module)
                fail("main may only be declared in the entry module");
            if (function->type != VOID || function->parameters)
                fail("entry point must be void main()");
        }
        if (ios_lifecycle_callback_name(function->name.text)) {
            if (token_module(function->name) != vo4_context->entry_module)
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
}
