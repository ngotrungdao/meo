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
                int builtin_child = is_builtin_process_module(entry->module) && equal(name.text, "ChildProcess");
                int builtin_decoder = is_builtin_native_module(entry->module) && equal(name.text, "Utf8Decoder");
                int found = builtin_child || builtin_decoder || class_type || (structure && structure->defined);
                int exported = (class_type && class_type->exported) ||
                               (structure && structure->defined && structure->exported) || builtin_child || builtin_decoder;
                for (Function *function = functions; function; function = function->next) {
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

void validate_parameters(Function *function) {
    if (function->generic_template)
        return;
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
        if (parameter->type == VOID)
            fail("parameter '%s' cannot have type void", parameter->name);
        StructType *parameter_type = struct_for_type(base_value_type(parameter->type));
        if (parameter_type && parameter_type->native_opaque &&
            !parameter->native_pointer && !parameter->native_erased_pointer)
            fail("opaque C struct '%s' cannot be passed by value", parameter_type->name.text);
        if (parameter_type && parameter_type->exception_type) {
            locate(function->name);
            fail("functions cannot accept exception values");
        }
        if (parameter->type == WEAK && !parameter->class_type) {
            parameter->class_type = reference_class(parameter->class_name, parameter->list_type);
        }
    }
}

void validate_specialization_types(void) {
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (!structure->defined) {
            locate(structure->name);
            fail("unknown struct '%s'", structure->name.text);
        }
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
    }
    for (MapType *type = map_types; type; type = type->next) {
        if (type->key == WEAK || type->key == EMBEDDED) {
            type->key_referent = require_class(type->key_referent_name);
            if (type->key == EMBEDDED && type->key_referent->interface_type)
                fail("an embedded collection key requires a class type");
        } else if (!map_key_supported(type->key)) {
            locate(type->declaration);
            if (type->value == VOID)
                fail("type '%s' is not a supported set element", type_name(type->key));
            fail("type '%s' is not a supported map key", type_name(type->key));
        }
        if (type->value == WEAK || type->value == EMBEDDED)
            type->referent = require_class(type->referent_name);
        if (type->value == EMBEDDED && type->referent->interface_type)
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
            a->native_take_policy != b->native_take_policy ||
            a->native_struct_array != b->native_struct_array ||
            a->native_nullable != b->native_nullable)
            return 0;
    return !a && !b;
}

void validate_functions(int require_main) {
    validate_structs();
    validate_specialization_types();
    infer_struct_mutation();
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        validate_class_members(class_type);
    validate_late_generic_structs();
    validate_generic_constraints();
    order_classes();
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        validate_inheritance(class_type);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        validate_contracts(class_type);
    if (require_main && !find_function((Token){NAME, "main", 1, NULL}))
        fail("a runnable program requires void main()");
    for (Function *function = functions; function; function = function->next) {
        locate(function->name);
        if (function->c_export) {
            if (equal(function->name.text, "main") || equal(function->name.text, "context_create") ||
                equal(function->name.text, "context_destroy") ||
                equal(function->name.text, "last_error") || equal(function->name.text, "last_error_message") ||
                equal(function->name.text, "buffer_release") || equal(function->name.text, "abi_version"))
                fail("reserved C export name '%s'", function->name.text);
            if (function->type != VOID && !is_integer_type(function->type) && function->type != CHAR4 && function->type != FLOAT &&
                function->type != FLOAT32 && function->type != BOOL && function->type != TEXT)
                fail("C export result must be void, a fixed-width integer, char4, float32, float64, bool, or string");
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (!is_integer_type(parameter->type) && parameter->type != CHAR4 && parameter->type != FLOAT &&
                    parameter->type != FLOAT32 && parameter->type != BOOL && parameter->type != TEXT &&
                    !(parameter->type == OBJECT && parameter->list_type == LIST_NATIVE_BUFFER))
                    fail("C export parameters must be a fixed-width integer, char4, float32, float64, bool, string, or NativeBuffer");
        }
        if (function->external) {
            if (equal(function->name.text, "main"))
                fail("entry point 'main' cannot be external");
            if (generic_function_export(function->name) >= 0)
                fail("external function '%s' cannot be overloaded", function->name.text);
            StructType *result_struct = struct_for_type(function->external_result);
            if (result_struct && result_struct->native_opaque &&
                (!function->external_owned_result && !function->external_erased_result))
                fail("opaque C struct '%s' cannot be returned by value or copied with c_borrow",
                     result_struct->name.text);
            if (result_struct && !result_struct->native_struct)
                fail("external struct result requires a C struct type");
            int transfer_count = 0;
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                transfer_count += parameter->native_take_policy != 0;
            if (transfer_count > 1)
                fail("native transfer supports only one transfer parameter");
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
                if (parameter->native_take_policy) {
                    int pointer_policy = parameter->native_take_policy == 4 ||
                                         parameter->native_take_policy == 5;
                    int integer_policy = parameter->native_take_policy == 6 ||
                                         parameter->native_take_policy == 7;
                    int pointer_result =
                        (function->external_owned_result || function->external_borrowed_result ||
                         function->external_erased_result ||
                         function->external_result == NATIVE_PTR ||
                         function->external_result == NATIVE_CONST_PTR ||
                         function->external_result == CSTRING);
                    int bool_result = function->external_result == BOOL &&
                                      !function->external_borrowed_result &&
                                      !function->external_owned_result &&
                                      !function->external_erased_result;
                    int void_result = parameter->native_take_policy == 3 &&
                                      function->external_result == VOID;
                    int integer_result = !function->external_borrowed_result &&
                                         !function->external_owned_result &&
                                         !function->external_erased_result &&
                                         (is_integer_type(function->external_result) ||
                                          (function->external_result >= C_INT &&
                                           function->external_result <= C_UINTMAX_T));
                    if (pointer_policy && !pointer_result)
                        fail("c_take_if_null and c_take_if_nonnull require a C pointer result");
                    if (integer_policy && !integer_result)
                        fail("c_take_if_zero and c_take_if_nonzero require an integer result (use true/false for bool)");
                    if (!pointer_policy && !integer_policy && !bool_result && !void_result)
                        fail("c_take_if_true and c_take_if_false require a bool (_Bool) result; "
                             "c_take_always supports void or bool (_Bool) result only");
                }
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
        for (Function *other = functions; other != function; other = other->next) {
            if (other->specialization_id || function->specialization_id ||
                !equal(function->name.text, other->name.text) ||
                (!function->external && !other->external))
                continue;
            if (token_module(function->name) == token_module(other->name))
                fail("external function '%s' cannot be overloaded or redeclared in the same module",
                     function->name.text);
            if (function->external && other->external && !same_external_signature(function, other))
                fail("conflicting external declarations for '%s'", function->name.text);
        }
        if (equal(function->name.text, "print"))
            fail("reserved function name '%s'", function->name.text);
        if (!function->specialization_id &&
            find_function_with_arity(function->name, parameter_count(function)) != function)
            fail("duplicate function '%s' with %u parameters", function->name.text,
                 parameter_count(function));
        if (equal(function->name.text, "main")) {
            if (token_module(function->name) != entry_module)
                fail("main may only be declared in the entry module");
            if (function->type != VOID || function->parameters)
                fail("entry point must be void main()");
        }
        if (ios_lifecycle_callback_name(function->name.text)) {
            if (token_module(function->name) != entry_module)
                fail("iOS application lifecycle callback '%s' must be in the entry module",
                     function->name.text);
            if (function->external || function->owner || function->struct_owner ||
                function->generic_template || function->specialization_id ||
                function->type != VOID || function->parameters)
                fail("iOS application lifecycle callback '%s' must be a non-generic top-level void function with no parameters",
                     function->name.text);
        }
        validate_parameters(function);
    }
}
