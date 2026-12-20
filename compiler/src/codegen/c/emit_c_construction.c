#include "emit_c_lowering.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

struct NativeBorrow {
    Binding *local;
    Type type;
    const char *temporary;
    int mutable;
    int nullable;
    int array;
    int erased_pointer;
    int owned_out;
    Binding *owned_out_parameter;
    const char *owned_out_eligible;
    NativeBorrow *next;
};

static Binding *resource_argument(EmitCContext *ctx, Expression *input) {
    if (input->kind == VARIABLE) {
        Binding *local = find_local(input->token.text);
        if (!resource_borrowed(local)) return local;
        /* Native argument lowering uses the checked target, never the weak slot. */
        Binding *target = allocate(sizeof(*target));
        *target = *local;
        target->type = OBJECT;
        return target;
    }
    if (input->kind != FIELD)
        return NULL;
    if (input->resource_argument) return input->resource_argument;
    Binding *field = resolve_field(input);
    if (!field->native_resource_contract.text)
        return NULL;
    const char *parent, *slot;
    field = emit_c_resource_field(ctx, input, &parent, &slot);
    Binding *binding = allocate(sizeof(*binding));
    *binding = *field;
    binding->type = OBJECT;
    binding->native_resource_parent = parent;
    binding->native_resource_slot = slot;
    binding->native_resource_code = emit_c_format("((VoNativeResource *)%s)", slot);
    input->resource_argument = binding;
    return binding;
}

static const char *resource_code(Binding *binding) {
    return binding->native_resource_code ? binding->native_resource_code :
           emit_c_name("vo_v_", binding->name);
}

static const char *native_policy_condition(Function *function, Binding *parameter,
                                           int policy, const char *raw) {
    if (policy == 1)
        return raw;
    if (policy == 5)
        return emit_c_format("(%s != NULL)", raw);
    if (policy == 2 || policy == 4)
        return emit_c_format("!(%s)", raw);
    if (policy == 6 || policy == 7)
        return emit_c_format("(%s %s 0)", raw, policy == 6 ? "==" : "!=");
    if (policy == 8 || policy == 9)
        return emit_c_format("(%s %s (%s)%s)", raw, policy == 8 ? "==" : "!=",
                             emit_c_type(function->external_result),
                             emit_c_native_transfer_literal(parameter));
    return "1";
}

/* Capture the raw ABI result and disown before ANY fallible postcall work.
   Never infer consumption from an output address: C can free then reuse it. */
const char *emit_c_commit_native_transfer(EmitCContext *ctx, Expression *argument, Function *function,
                                          const char *call) {
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    int has_transfer = 0;
    for (unsigned order = 0; order < count; ++order)
        has_transfer |= bound[order].parameter->native_take_policy != 0;
    if (!has_transfer)
        return call;
    const char *raw = "(void)0";
    if (function->external_result == VOID) {
        fprintf(ctx->output, "    %s;\n", call);
    } else {
        raw = emit_c_format("vo_native_take_result_%d", ++ctx->temporary_id);
        StructType *structure = struct_for_type(function->external_result);
        const char *type = structure ? emit_c_format("struct %s", structure->name.text) :
                           function->external_result == BOOL ? "_Bool" :
                           emit_c_type(function->external_result);
        fprintf(ctx->output, "    %s%s%s %s = %s;\n",
                (function->external_owned_result == 2 ||
                 function->external_borrowed_result == 2 ||
                 function->external_erased_result == 2) ? "const " : "",
                type, (function->external_owned_result || function->external_borrowed_result ||
                       function->external_erased_result) ? " *" : "", raw, call);
    }
    for (unsigned order = 0; order < count; ++order) {
        int policy = bound[order].parameter->native_take_policy;
        if (!policy)
            continue;
        Binding *owner = resource_argument(ctx, bound[order].input->left);
        const char *resource = resource_code(owner);
        fprintf(ctx->output, "    if (%s) vo_native_resource_consumed(%s);\n",
                native_policy_condition(function, bound[order].parameter, policy, raw),
                resource);
    }
    return raw;
}

/* Commit ALL distinct eligible outputs without allocating, converting,
   validating, or failing. An alias is never registered twice. Defer the fatal
   until any independently owned direct factory result has also been
   registered. The unsafe binding promises unique ownership on each eligible
   return. Compare current owner slots only: a consumed input's old address can
   be a new allocation, not evidence of aliasing (nor can we detect C secretly
   retaining it). */
const char *emit_c_acquire_native_outputs(EmitCContext *ctx, Expression *argument, Function *function,
                                         NativeBorrow *borrows, const char *raw_result) {
    const char *error = NULL;
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    /* Compute only result predicates here. In particular, a nonmatching slot
       is not read even for alias checks or later validation. */
    for (NativeBorrow *borrow = borrows; borrow; borrow = borrow->next) {
        if (!borrow->owned_out)
            continue;
        borrow->owned_out_eligible =
            emit_c_format("vo_native_owned_output_eligible_%d", ++ctx->temporary_id);
        const char *condition = borrow->owned_out_parameter->native_owned_out_conditional ?
            native_policy_condition(function, borrow->owned_out_parameter,
                                    borrow->owned_out_parameter->native_owned_out_policy,
                                    raw_result) : "1";
        fprintf(ctx->output, "    int %s = %s;\n", borrow->owned_out_eligible, condition);
    }
    for (NativeBorrow *borrow = borrows; borrow; borrow = borrow->next) {
        if (!borrow->owned_out)
            continue;
        if (!error) {
            error = emit_c_format("vo_native_output_error_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    int %s = 0;\n", error);
        }
        const char *alias = emit_c_format("vo_native_output_alias_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    if (%s) {\n    int %s = 0;\n",
                borrow->owned_out_eligible, alias);
        for (unsigned order = 0; order < count; ++order) {
            Binding *parameter = bound[order].parameter;
            Expression *input = bound[order].input;
            if (parameter->native_take_policy)
                input = input->left;
            if ((!parameter->native_pointer || parameter->native_struct_array) &&
                parameter->type != NATIVE_RESOURCE_ARG)
                continue;
            Binding *local = resource_argument(ctx, input);
            if (!local || local->type != OBJECT || local->list_type != LIST_NATIVE_RESOURCE)
                continue;
            fprintf(ctx->output, "        if (%s && (const void *)%s == %s->handle) %s = 1;\n",
                    borrow->temporary, borrow->temporary, resource_code(local), alias);
        }
        fprintf(ctx->output, "        if (%s) %s = 1; else vo_native_resource_acquire(%s, (void *)%s);\n"
                             "    }\n",
                alias, error, resource_code(borrow->local), borrow->temporary);
        if (borrow->local->resource_provider)
            fprintf(ctx->output, "    if (%s) vo_native_resource_attach((VoObject *)%s, %s);\n",
                    borrow->owned_out_eligible, resource_code(borrow->local),
                    emit_c_resource_provider(borrow->local, borrow->local->native_resource_parent));
    }
    return error;
}

static int staged_borrow(Type type) {
    return type == BOOL || (type >= C_INT && type <= C_UINTMAX_T);
}

/* Only detect an owned result aliasing an owner borrowed or acquired by this call. This
   does not establish ownership of arbitrary C pointers. Argument lowering has
   already checked these owners after evaluating all arguments; synchronous C
   borrows cannot change the Vo4 owner slots. Do not register or release an
   alias: fatal cleanup must leave its release to the existing owner. The
   caller registers a distinct result before reporting ANY contract error. */
const char *emit_c_guard_native_factory_result(EmitCContext *ctx, Expression *argument, Function *function,
                                        const char *result) {
    const char *alias = emit_c_format("vo_native_factory_alias_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    int %s = 0;\n", alias);
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    for (unsigned order = 0; order < count; ++order) {
        Binding *parameter = bound[order].parameter;
        Expression *input = bound[order].input;
        if (parameter->native_take_policy)
            input = input->left;
        if ((!parameter->native_pointer || parameter->native_struct_array) && parameter->type != NATIVE_RESOURCE_ARG)
            continue;
        Binding *local = resource_argument(ctx, input);
        if (!local || local->type != OBJECT || local->list_type != LIST_NATIVE_RESOURCE)
            continue;
        fprintf(ctx->output,
                "    if (%s && %s == %s->handle) %s = 1;\n",
                result, result, resource_code(local), alias);
    }
    return alias;
}

void emit_c_validate_native_struct(EmitCContext *ctx, StructType *structure, const char *value) {
    if (!structure || !structure->native_struct || structure->native_opaque)
        return;
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = emit_c_format("%s.%s", value, emit_c_field_name(field));
        StructType *nested = struct_for_type(base_value_type(field->type));
        if (nested && nested->native_struct)
            emit_c_validate_native_struct(ctx, nested, member);
        else if (field->type == CHAR4)
            fprintf(ctx->output, "    (void)vo_native_char4_result(%s);\n", member);
        else if (field->native_field_type >= C_INT && field->native_field_type <= C_UINTMAX_T)
            fprintf(ctx->output, "    (void)%s;\n",
                    emit_c_native_field_read(field->native_field_type, member));
    }
}

/* Arguments have already been checked and lowered. Native borrows are
   restricted to locals, so these refer to the same storage used by the call.
   Check every mutable parameter, even when several parameters alias. */
void emit_c_validate_native_borrows(EmitCContext *ctx, Expression *argument, Function *function,
                                    NativeBorrow *borrows) {
    for (NativeBorrow *borrow = borrows; borrow; borrow = borrow->next)
        if (borrow->owned_out) {
            fprintf(ctx->output, "    if (%s && %s) {\n",
                    borrow->owned_out_eligible, borrow->temporary);
            if (borrow->type == CHAR4)
                fprintf(ctx->output, "    (void)vo_native_char4_result(*%s);\n", borrow->temporary);
            emit_c_validate_native_struct(ctx, struct_for_type(borrow->type),
                                         emit_c_format("(*%s)", borrow->temporary));
            fputs("    }\n", ctx->output);
        } else if (!borrow->array && borrow->mutable) {
            const char *local = emit_c_name("vo_v_", borrow->local->name);
            if (borrow->erased_pointer) {
                fprintf(ctx->output, "    %s = %s;\n", local, borrow->temporary);
                continue;
            }
            StructType *structure = struct_for_type(borrow->type);
            if (structure) {
                fprintf(ctx->output, "    if (%s_present) {\n", borrow->temporary);
                emit_c_validate_native_struct(ctx, structure, borrow->temporary);
                fprintf(ctx->output, "        if (%s.present) %s.value = %s;\n    }\n",
                        local, local, borrow->temporary);
                continue;
            }
            const char *value = borrow->type == BOOL ? emit_c_format("!!%s", borrow->temporary) :
                                borrow->type == CHAR4 ? emit_c_format("vo_native_char4_result(%s)", borrow->temporary) :
                                staged_borrow(borrow->type) ? emit_c_native_field_read(borrow->type, borrow->temporary) :
                                borrow->temporary;
            if (borrow->nullable)
                fprintf(ctx->output, "    if (%s.present) %s.value = %s;\n", local, local, value);
            else
                fprintf(ctx->output, "    %s = %s;\n", local, value);
        }
    for (NativeBorrow *borrow = borrows; borrow; borrow = borrow->next) {
        StructType *structure = borrow->array ? struct_for_type(borrow->type) : NULL;
        if (!structure || !borrow->mutable)
            continue;
        const char *list = emit_c_name("vo_v_", borrow->local->name);
        int id = ++ctx->temporary_id;
        fprintf(ctx->output, "    for (size_t vo_struct_index_%d = 0; vo_struct_index_%d < %s->count; ++vo_struct_index_%d) {\n",
                id, id, list, id);
        emit_c_validate_native_struct(ctx, structure,
            emit_c_format("((%s *)(void *)%s->storage)[vo_struct_index_%d]",
                          emit_c_type(borrow->type), list, id));
        fputs("    }\n", ctx->output);
    }
    /* Check every staged result before committing any staged list. */
    for (int commit = 0; commit != 2; ++commit)
        for (NativeBorrow *borrow = borrows; borrow; borrow = borrow->next) {
            if (!borrow->array || !staged_borrow(borrow->type))
                continue;
            const char *list = emit_c_name("vo_v_", borrow->local->name);
            const char *mutable = borrow->mutable ? "1" : "0";
            for (NativeBorrow *other = borrows; other; other = other->next)
                if (other != borrow && other->array && other->type == borrow->type && other->mutable)
                    mutable = emit_c_format("(%s || %s == %s)", mutable, list,
                                            emit_c_name("vo_v_", other->local->name));
            const char *item = emit_c_format("%s[vo_array_i]", borrow->temporary);
            const char *value = borrow->type == BOOL ? emit_c_format("!!%s", item) :
                                emit_c_native_field_read(borrow->type, item);
            const char *stored = borrow->type == BOOL ? "uint8_t" :
                                 emit_c_native_field_unsigned(borrow->type) ? "uint64_t" : "int64_t";
            fprintf(ctx->output, "    if (%s_leader && %s) for (size_t vo_array_i = 0; vo_array_i < %s->count; ++vo_array_i) ",
                    borrow->temporary, mutable, list);
            if (commit)
                fprintf(ctx->output, "((%s *)(void *)%s->storage)[vo_array_i] = %s;\n", stored, list, value);
            else
                fprintf(ctx->output, "(void)(%s);\n", value);
        }
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    for (unsigned order = 0; order < count; ++order) {
        Binding *parameter = bound[order].parameter;
        if (!parameter->native_take_policy || parameter->native_take_policy == 3)
            continue;
        Binding *owner = resource_argument(ctx, bound[order].input->left);
        const char *resource = resource_code(owner);
        /* A policy's retained outcome still owns the pointee, so validate
           mutations just as for typed resource borrows. The transferred
           outcome may already have freed it and is represented by NULL. */
        fprintf(ctx->output, "    if (%s->handle) {\n", resource);
        if (parameter->type == CHAR4)
            fprintf(ctx->output, "    (void)vo_native_char4_result(*(const uint32_t *)%s->handle);\n", resource);
        StructType *structure = struct_for_type(parameter->type);
        if (structure)
            emit_c_validate_native_struct(ctx, structure,
                emit_c_format("(*(const struct %s *)%s->handle)", structure->name.text, resource));
        fputs("    }\n", ctx->output);
    }
    int needs_validation = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->type == NATIVE_CHAR4_ARRAY_ARG ||
            (!parameter->native_erased_pointer && !parameter->native_struct_array && parameter->native_pointer == 2 &&
             (parameter->type == CHAR4 || struct_for_type(parameter->type)))) {
            needs_validation = 1;
            break;
        }
    if (!needs_validation)
        return;
    for (unsigned order = 0; order < count; ++order) {
        Binding *parameter = bound[order].parameter;
        if (parameter->native_take_policy)
            continue;
        if (parameter->type == NATIVE_CHAR4_ARRAY_ARG) {
            if (emit_c_is_null(bound[order].input))
                continue;
            const char *list = emit_c_name("vo_v_", bound[order].input->token.text);
            int id = ++ctx->temporary_id;
            fprintf(ctx->output,
                    "    for (size_t vo_char4_index_%d = 0; vo_char4_index_%d < %s->count; ++vo_char4_index_%d)\n"
                    "        (void)vo_native_char4_result(((uint32_t *)(void *)%s->storage)[vo_char4_index_%d]);\n",
                    id, id, list, id, list, id);
            continue;
        }
        if (parameter->native_erased_pointer || parameter->native_struct_array ||
            parameter->native_pointer != 2 || emit_c_is_null(bound[order].input))
            continue;
        StructType *structure = struct_for_type(parameter->type);
        Binding *binding = resource_argument(ctx, bound[order].input);
        if (binding && binding->type == OBJECT && binding->list_type == LIST_NATIVE_RESOURCE) {
            if (parameter->type == CHAR4)
                fprintf(ctx->output, "    (void)vo_native_char4_result(*(uint32_t *)vo_native_resource_borrow(%s));\n",
                        resource_code(binding));
            else if (structure)
                emit_c_validate_native_struct(ctx, structure,
                    emit_c_format("(*(const struct %s *)vo_native_resource_borrow(%s))",
                                  structure->name.text,                                   resource_code(binding)));
            continue;
        }
        /* Nullable scalar locals were staged and validated during copyback. */
        if (parameter->native_nullable && binding &&
            binding->type == nullable_type(parameter->type))
            continue;
        const char *local = emit_c_name("vo_v_", bound[order].input->token.text);
        if (parameter->type == CHAR4)
            fprintf(ctx->output, "    (void)vo_native_char4_result(%s);\n", local);
        if (structure)
            emit_c_validate_native_struct(ctx, structure, local);
    }
}

static void stage_string_array(FILE *out, const char *slot, Binding *list, int depth) {
    const char *source = emit_c_name("vo_v_", list->name);
    fprintf(out, "    void *%s = NULL; VoOwner %s_owner;\n"
                 "    vo_track_value(&%s_owner, &%s, vo_native_array_drop, NULL);\n",
            slot, slot, slot, slot);
    if (depth < 0) {
        fprintf(out, "    %s = vo_native_cstring_vector(%s);\n", slot, source);
        return;
    }
    fprintf(out, "    {\n"
                 "        size_t total = 0, used = 0;\n"
                 "        if (!vo_native_utf8_%d_pack((VoObject *)%s, NULL, SIZE_MAX, &total, NULL, NULL)) vo_string_failure();\n"
                 "        %s = malloc(total ? total : sizeof(struct vo4_utf8_view_%d));\n"
                 "        if (!%s) vo_string_failure();\n"
                 "        if (!vo_native_utf8_%d_pack((VoObject *)%s, %s, total, &used, NULL, NULL) || used != total)\n"
                 "            vo_string_failure();\n"
                 "    }\n", depth, source, slot, depth, slot, depth, source, slot);
}

const char *emit_c_lowering_native_arguments(EmitCContext *ctx, Expression *result, Expression *argument, Function *function,
                                            const char *arguments, NativeBorrow **borrows) {
    if (callback_start(function))
        fail("callback start function '%s' is only usable by NativeCallback", function->name.text);
    if (function->parameters && function->parameters->native_release_nonzero)
        fail("status release function is only usable by NativeResource");
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    emit_c_note_call(ctx, function, bound, result);
    const char **values = allocate(count * sizeof(*values));
    Binding **resources = allocate(count * sizeof(*resources));
    int *transfers = allocate(count * sizeof(*transfers));
    for (unsigned index = 0; index < count; ++index)
        transfers[index] = 0;
    for (unsigned order = 0; order < count; ++order)
        if (bound[order].parameter->native_take_policy) {
            Expression *input = bound[order].input;
            if (input->kind == TRANSFER)
                transfers[bound[order].index] = 1;
            if (input->kind == TRANSFER && input->left->kind == VARIABLE) {
                Binding *owner = find_local(input->left->token.text);
                if (owner)
                    for (unsigned other = 0; other < count; ++other) {
                        if (other == order)
                            continue;
                        Expression *value = bound[other].input;
                        if (bound[other].parameter->native_take_policy && value->kind == TRANSFER)
                            value = value->left;
                        if (value->kind == VARIABLE && find_local(value->token.text) == owner)
                            fail("native transfer owner cannot also be passed as another argument");
                    }
            }
        }
    for (unsigned index = 0; index < count; ++index)
        resources[index] = NULL;
    for (unsigned order = 0; order < count; order++) {
        Binding *parameter = bound[order].parameter;
        Expression *input = bound[order].input;
        if (function->external) {
            Expression *arg = input->kind == TRANSFER ? input->left : input;
            arg->resource_argument = NULL;
        }
        Value value;
        if (parameter->resource_mode) {
            if (emit_c_is_null(input)) {
                values[bound[order].index] = "NULL";
                continue;
            }
            if (input->kind == TRANSFER)
                fail("weak resource parameter cannot accept transfer");
            Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!local || local->list_type != LIST_NATIVE_RESOURCE ||
                (local->type != OBJECT && !resource_borrowed(local)))
                fail("resource parameter requires a NativeResource local or weak parameter");
            if (parameter->resource_mode == RESOURCE_MUT && local->native_resource_const)
                fail("cannot mutably borrow a read-only resource");
            if (local->native_resource_release != emit_c_resource_contract(ctx, parameter->native_resource_contract))
                fail("NativeResource release contracts do not match");
            for (unsigned j = 0; j < order; ++j) {
                Binding *other = bound[j].parameter;
                if (!other->resource_mode) continue;
                Expression *prior = bound[j].input;
                if (prior->kind == VARIABLE && equal(prior->token.text, local->name) &&
                    (other->resource_mode != RESOURCE_READ || parameter->resource_mode != RESOURCE_READ))
                    fail("conflicting resource arguments for '%s'", local->name);
            }
            values[bound[order].index] = resource_code(local);
            continue;
        }
        if (function->external && (parameter->native_pointer || parameter->type == NATIVE_RESOURCE_ARG))
            input->resource_parameter = parameter;
        if (parameter->native_take_policy) {
            if (input->kind != TRANSFER)
                fail("native transfer requires explicit transfer of a strong NativeResource local");
            Expression *owner = input->left;
            Binding *local = resource_argument(ctx, owner);
            if (local) emit_c_require_transferable_field(local);
            if (resource_borrowed(local)) fail("cannot transfer a weak resource parameter");
            if (!local || local->type != OBJECT || local->list_type != LIST_NATIVE_RESOURCE)
                fail("transfer requires a strong NativeResource local");
            if (local->native_resource_pointee != parameter->type ||
                local->native_resource_const != (parameter->native_pointer == 1))
                fail("transfer requires identical native pointee type and constness");
            resources[bound[order].index] = local;
            values[bound[order].index] = emit_c_format("vo_native_transfer_arg_%d", ++ctx->temporary_id);
            continue;
        }
        if (input->kind == TRANSFER)
            fail("transfer is only supported for a native transfer parameter");
        if (parameter->native_owned_out) {
            Binding *local = resource_argument(ctx, input);
            if (resource_borrowed(local)) fail("cannot replace a weak resource parameter");
            if (!local || local->type != OBJECT || local->list_type != LIST_NATIVE_RESOURCE)
                fail("owned output requires a strong NativeResource local");
            if (function == local->native_resource_release)
                fail("NativeResource release function cannot acquire its owned resource");
            emit_c_note_native(ctx, local->native_resource_release);
            if (local->native_resource_pointee != parameter->type ||
                local->native_resource_const != (parameter->native_erased_pointer == 2))
                fail("owned output requires identical native pointee type and constness");
            for (unsigned previous = 0; previous < order; ++previous) {
                Expression *other = bound[previous].input;
                if (other->kind == VARIABLE && find_local(other->token.text) == local)
                    fail("owned output owner cannot appear more than once in a call");
            }
            NativeBorrow *borrow = allocate(sizeof(*borrow));
            borrow->local = local;
            borrow->type = parameter->type;
            borrow->erased_pointer = parameter->native_erased_pointer;
            borrow->owned_out = 1;
            borrow->owned_out_parameter = parameter;
            borrow->temporary = emit_c_format("vo_native_owned_output_%d", ++ctx->temporary_id);
            borrow->next = *borrows;
            *borrows = borrow;
            values[bound[order].index] = emit_c_format("&%s", borrow->temporary);
            continue;
        }
        for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next)
            if (borrow->owned_out && input->kind == VARIABLE &&
                find_local(input->token.text) == borrow->local)
                fail("owned output owner cannot appear more than once in a call");
        if (parameter->native_erased_pointer && parameter->native_pointer) {
            /* Stage an exact T* object, never a void** cast. Its address is
               call-scoped, while the value copied back is non-owning: the
               provider must retain ownership and ensure its lifetime. Erased
               locals give no assurance of type, validity, or alignment.
               Differently qualified T* objects cannot safely share storage
               under C's aliasing rules, even for an input-only view. */
            if (parameter->native_nullable && emit_c_is_null(input)) {
                values[bound[order].index] = "NULL";
                continue;
            }
            Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            Type expected = parameter->native_erased_pointer == 2 ? NATIVE_CONST_PTR : NATIVE_PTR;
            if (!local || local->exception_value ||
                (local->type != expected &&
                 !(parameter->native_pointer == 1 && expected == NATIVE_CONST_PTR &&
                   local->type == NATIVE_PTR)))
                fail("C pointer-to-pointer argument requires a matching NativePtr or NativeConstPtr local");
            NativeBorrow *borrow = *borrows;
            while (borrow && (borrow->array || borrow->local != local))
                borrow = borrow->next;
            if (borrow && (!borrow->erased_pointer || borrow->type != parameter->type ||
                           borrow->erased_pointer != parameter->native_erased_pointer))
                fail("C pointer-to-pointer aliases require identical native pointee types and constness");
            if (!borrow) {
                borrow = allocate(sizeof(*borrow));
                borrow->local = local;
                borrow->type = parameter->type;
                borrow->erased_pointer = parameter->native_erased_pointer;
                borrow->temporary = emit_c_format("vo_native_borrow_%d", ++ctx->temporary_id);
                borrow->next = *borrows;
                *borrows = borrow;
            }
            if (parameter->native_pointer == 2)
                borrow->mutable = 1;
            values[bound[order].index] = emit_c_format("&%s", borrow->temporary);
            continue;
        }
        if (parameter->native_erased_pointer) {
            /* The declaration supplies the C type; erasure means the unsafe
               caller must guarantee the exact pointee type, constness,
               alignment, bounds and provider lifetime. Native callees must
               not retain or free the argument, and Vo4 must not free it.
               Never use call-scoped staging as an escaping result. No
               ownership or cleanup is implied. */
            Type erased = parameter->native_erased_pointer == 2 ? NATIVE_CONST_PTR : NATIVE_PTR;
            if (erased == NATIVE_CONST_PTR && hint(input) == NATIVE_PTR)
                erased = NATIVE_PTR;
            value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input, erased));
            values[bound[order].index] = value.code;
            continue;
        }
        if ((native_array_element(parameter->type) || parameter->native_struct_array ||
             parameter->native_string_depth) && parameter->native_nullable &&
            emit_c_is_null(input)) {
            values[bound[order].index] = "NULL";
            continue;
        }
        if (parameter->native_string_depth) {
            Binding *list = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            int tag = list ? list->list_type : LIST_NONE;
            for (int d = parameter->native_string_depth; d > 1; --d)
                tag = nested_list(tag) && !weak_list(tag) ? nested_list_child(tag) : LIST_NONE;
            if (!list || list->type != OBJECT || tag != value_list_type(TEXT))
                fail("C string array requires a strong local with matching embedded List<string> dimensions");
            values[bound[order].index] = emit_c_format("vo_string_array_%d", ++ctx->temporary_id);
            continue;
        }
        if (parameter->native_struct_array) {
            Binding *list = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!list || list->type != OBJECT || list->list_type != value_list_type(parameter->type))
                fail("C %s array argument requires a strong List<%s> local",
                     type_name(parameter->type), type_name(parameter->type));
            NativeBorrow *borrow = *borrows;
            while (borrow && (!borrow->array || borrow->local != list))
                borrow = borrow->next;
            if (!borrow) {
                borrow = allocate(sizeof(*borrow));
                borrow->local = list;
                borrow->type = parameter->type;
                borrow->array = 1;
                borrow->next = *borrows;
                *borrows = borrow;
            }
            if (parameter->native_pointer == 2)
                borrow->mutable = 1;
            /* Evaluate storage at the call, after all argument side effects.
               List slots are populated from actual header-backed struct values;
               malloc and bytewise moves preserve their alignment and effective type.
               As for scalar arrays, the caller supplies the correct length; C
               must not retain, free, or structurally mutate this storage. */
            values[bound[order].index] =
                emit_c_format("(%s *)(void *)%s->storage", emit_c_type(parameter->type),
                              emit_c_name("vo_v_", list->name));
            continue;
        }
        if (parameter->native_pointer) {
            if (parameter->native_nullable && emit_c_is_null(input)) {
                values[bound[order].index] = "NULL";
                continue;
            }
            Binding *local = resource_argument(ctx, input);
            if (local && local->type == OBJECT && local->list_type == LIST_NATIVE_RESOURCE) {
                if (function == local->native_resource_release)
                    fail("NativeResource release function cannot borrow its owned resource");
                if (local->native_resource_pointee != parameter->type)
                    fail("NativeResource C pointer argument requires an identical native pointee type");
                if (local->native_resource_const && parameter->native_pointer == 2)
                    fail("const NativeResource cannot be passed to mutable C pointer");
                resources[bound[order].index] = local;
                values[bound[order].index] = emit_c_format("vo_native_resource_arg_%d", ++ctx->temporary_id);
                continue;
            }
            Type expected = parameter->type >= C_INT && parameter->type <= C_UINTMAX_T ?
                            (emit_c_native_field_unsigned(parameter->type) ? TYPE_UINT64 : INTEGER) :
                            parameter->type;
            int nullable_local = local && parameter->native_nullable &&
                                 local->type == nullable_type(expected);
            if (!local || (local->type != expected && !nullable_local) || local->exception_value ||
                equal(local->name, "this"))
                fail(parameter->native_nullable ?
                     "nullable C pointer argument requires null or a matching local" :
                     "C pointer argument requires a matching non-null local");
            for (unsigned previous = 0; previous < order; ++previous) {
                Binding *other = bound[previous].parameter;
                Expression *other_input = bound[previous].input;
                if (other->native_pointer && other_input->kind == VARIABLE &&
                    find_local(other_input->token.text) == local &&
                    other->type != parameter->type)
                    fail("C pointer arguments borrowing the same local require identical native pointee types");
            }
            /* Nullable values always use call-scoped storage: C cannot
               alter the presence bit, and invalid char4 never enters Vo4. */
            if (nullable_local || staged_borrow(parameter->type)) {
                NativeBorrow *borrow = *borrows;
                while (borrow && borrow->local != local)
                    borrow = borrow->next;
                if (!borrow) {
                    borrow = allocate(sizeof(*borrow));
                    borrow->local = local;
                    borrow->type = parameter->type;
                    borrow->nullable = nullable_local;
                    borrow->temporary = emit_c_format("vo_native_borrow_%d", ++ctx->temporary_id);
                    borrow->next = *borrows;
                    *borrows = borrow;
                }
                if (parameter->native_pointer == 2)
                    borrow->mutable = 1;
                values[bound[order].index] = nullable_local ?
                    emit_c_format(struct_for_type(parameter->type) ?
                                  "(%s_present ? &%s : NULL)" : "(%s.present ? &%s : NULL)",
                                  struct_for_type(parameter->type) ? borrow->temporary : emit_c_name("vo_v_", local->name),
                                  borrow->temporary) :
                    emit_c_format("&%s", borrow->temporary);
            } else
                values[bound[order].index] = emit_c_format("&%s", emit_c_name("vo_v_", local->name));
            continue;
        } else if (native_array_element(parameter->type) &&
                   !(native_array_element(parameter->type) == TYPE_UINT8 &&
                     input->kind == VARIABLE && find_local(input->token.text) &&
                     find_local(input->token.text)->list_type == LIST_NATIVE_BUFFER)) {
            Type element = native_array_element(parameter->type);
            Type stored = element >= C_INT && element <= C_UINTMAX_T ?
                          (emit_c_native_field_unsigned(element) ? TYPE_UINT64 : INTEGER) : element;
            Binding *list = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!list || list->type != OBJECT || list->list_type != value_list_type(stored)) {
                if (element == TYPE_UINT8)
                    fail("C uint8 array argument requires a strong NativeBuffer local or strong List<uint8> local");
                fail("C %s array argument requires a strong List<%s> local", type_name(element), type_name(stored));
            }
            NativeBorrow *borrow = *borrows;
            while (borrow && (!borrow->array || borrow->local != list))
                borrow = borrow->next;
            if (borrow && borrow->type != element)
                fail("C array arguments borrowing the same list require identical native element types");
            if (!borrow) {
                borrow = allocate(sizeof(*borrow));
                borrow->local = list;
                borrow->type = element;
                borrow->array = 1;
                borrow->temporary = emit_c_format("vo_native_array_%d", ++ctx->temporary_id);
                borrow->next = *borrows;
                *borrows = borrow;
            }
            if ((parameter->type - NATIVE_BYTE_ARRAY_ARG) % 2 == 0)
                borrow->mutable = 1;
            /* Caller must supply the bounds separately; no size is inferred
               or checked. Native code must not retain, return, or free this
               pointer, write through a const pointer, exceed count, or
               structurally mutate the list (including via a callback) before
               the call returns. Compatible parameters may alias. Empty lists
               supply a non-NULL pointer; no elements may be accessed.
               Storage is obtained only at the call, after all argument evaluation.
               For directly borrowed types, malloc provides alignment; each live slot is
               populated by memcpy from an exact element-type temporary, and
               growth/moves copy live slots with that effective type. In particular,
               char4 list slots use emit_c_type(CHAR4), i.e. uint32_t. */
            values[bound[order].index] = staged_borrow(element) ? borrow->temporary :
                emit_c_format("(%s *)(void *)%s->storage", emit_c_type(element), emit_c_name("vo_v_", list->name));
            continue;
        } else if (parameter->type == CSTRING) {
            Value source = emit_c_lowering_expect(ctx, input, TEXT);
            Value copy = emit_c_lowering_text_temporary(ctx, emit_c_format("vo_native_cstring(%s)", source.code), NULL);
            values[bound[order].index] = emit_c_format("%s.bytes", copy.code);
            continue;
        } else if ((parameter->type == OBJECT && parameter->list_type == LIST_NATIVE_BUFFER) ||
                   parameter->type == NATIVE_BUFFER_ARG || parameter->type == NATIVE_CONST_BUFFER_ARG ||
                   parameter->type == NATIVE_BYTE_ARRAY_ARG || parameter->type == NATIVE_CONST_BYTE_ARRAY_ARG) {
            Binding *buffer = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("%s argument requires a strong NativeBuffer local", type_name(parameter->type));
            /* Dereference only at the eventual call, after all argument evaluation:
               a later argument may resize this same buffer. */
            values[bound[order].index] = parameter->type == OBJECT ?
                emit_c_name("vo_v_", buffer->name) :
                emit_c_format("%s->bytes", emit_c_name("vo_v_", buffer->name));
            continue;
        } else if (parameter->type == NATIVE_RESOURCE_ARG) {
            Binding *resource = resource_argument(ctx, input);
            if (!resource || resource->type != OBJECT || resource->list_type != LIST_NATIVE_RESOURCE)
                fail("nativeresource argument requires a strong NativeResource local");
            if (resource->native_resource_const)
                fail("const NativeResource cannot be passed as mutable nativeresource");
            if (function == resource->native_resource_release)
                fail("NativeResource release function cannot borrow its owned resource");
            resources[bound[order].index] = resource;
            values[bound[order].index] = emit_c_format("vo_native_resource_arg_%d", ++ctx->temporary_id);
            continue;
        } else if (parameter->type == C_INT) {
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input, INTEGER));
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_native_int_arg(%s)", source.code), C_INT});
        } else if (parameter->type == C_SIZE_T) {
            /* Preserve checked signed int64 arguments, while context-typing
               untyped nonnegative expressions as the ordinary uint64 value. */
            Type inferred = hint(input);
            int signed_input = inferred == INTEGER || (!inferred && input->kind == NEGATE);
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input,
                                                       signed_input ? INTEGER : TYPE_UINT64));
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)",
                signed_input ? "vo_native_size_signed_arg" : "vo_native_size_arg", source.code), C_SIZE_T});
        } else if (parameter->type == C_LONG || parameter->type == C_PTRDIFF_T ||
                   parameter->type == C_INTPTR_T || parameter->type == C_CHAR ||
                   parameter->type == C_SIGNED_CHAR || parameter->type == C_SHORT ||
                   parameter->type == C_LONG_LONG || parameter->type == C_INTMAX_T) {
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input, INTEGER));
            const char *helper = parameter->type == C_LONG ? "vo_native_long_arg" :
                                 parameter->type == C_PTRDIFF_T ? "vo_native_ptrdiff_arg" :
                                 parameter->type == C_INTPTR_T ? "vo_native_intptr_arg" :
                                 parameter->type == C_CHAR ? "vo_native_char_arg" :
                                 parameter->type == C_SIGNED_CHAR ? "vo_native_schar_arg" :
                                 parameter->type == C_SHORT ? "vo_native_short_arg" :
                                 parameter->type == C_INTMAX_T ? "vo_native_intmax_arg" : "vo_native_llong_arg";
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", helper, source.code),
                                                            parameter->type});
        } else if (parameter->type == C_UNSIGNED_LONG || parameter->type == C_UINTPTR_T ||
                   parameter->type == C_UNSIGNED_CHAR || parameter->type == C_UNSIGNED_SHORT ||
                   parameter->type == C_UNSIGNED_INT || parameter->type == C_UNSIGNED_LONG_LONG ||
                   parameter->type == C_UINTMAX_T) {
            Type inferred = hint(input);
            int signed_input = inferred == INTEGER || (!inferred && input->kind == NEGATE);
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input,
                                                       signed_input ? INTEGER : TYPE_UINT64));
            const char *helper = parameter->type == C_UNSIGNED_LONG ? "vo_native_ulong_arg" :
                                 parameter->type == C_UINTPTR_T ? "vo_native_uintptr_arg" :
                                 parameter->type == C_UNSIGNED_CHAR ? "vo_native_uchar_arg" :
                                 parameter->type == C_UNSIGNED_SHORT ? "vo_native_ushort_arg" :
                                 parameter->type == C_UNSIGNED_INT ? "vo_native_uint_arg" :
                                 parameter->type == C_UINTMAX_T ? "vo_native_uintmax_arg" : "vo_native_ullong_arg";
            const char *signed_helper = parameter->type == C_UNSIGNED_LONG ? "vo_native_ulong_signed_arg" :
                                        parameter->type == C_UINTPTR_T ? "vo_native_uintptr_signed_arg" :
                                        parameter->type == C_UNSIGNED_CHAR ? "vo_native_uchar_signed_arg" :
                                        parameter->type == C_UNSIGNED_SHORT ? "vo_native_ushort_signed_arg" :
                                        parameter->type == C_UNSIGNED_INT ? "vo_native_uint_signed_arg" :
                                        parameter->type == C_UINTMAX_T ? "vo_native_uintmax_signed_arg" :
                                        "vo_native_ullong_signed_arg";
            const char *checked = signed_input ? signed_helper : helper;
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", checked, source.code),
                                                            parameter->type});
        } else if (parameter->type == WEAK) {
            const char *handle = emit_c_lowering_acquire_weak(ctx, input, parameter->class_type,
                                              parameter->list_type);
            value = emit_c_lowering_temporary(ctx, (Value){handle, WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
        } else {
            Value expected = emit_c_lowering_expect(ctx, input, parameter->type);
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(expected, parameter->type, 0), parameter->type});
        }
        values[bound[order].index] = value.code;
    }
    /* Prepare initially empty field slots only after all argument evaluation.
       Weak parents are checked again when resolving the staged slot. */
    for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next) {
        if (!borrow->owned_out || !borrow->local->native_resource_code)
            continue;
        Function *release = borrow->local->native_resource_release;
        const char *callback = emit_c_resource_callback(release);
        int status = release->parameters->native_release_nonzero;
        fprintf(ctx->output, "    vo_native_resource_prepare_field((VoObject *)%s, &%s, %s, %s);\n",
                borrow->local->native_resource_parent, borrow->local->native_resource_slot,
                status ? "NULL" : callback, status ? callback : "NULL");
    }
    for (unsigned index = 0; index < count; ++index)
        if (resources[index] && resources[index]->native_resource_code)
            fprintf(ctx->output, "    if (!%s) { fputs(\"VO4 native resource is closed\\n\", stderr); vo_cleanup_and_exit(); }\n",
                    resource_code(resources[index]));
    /* Validate after argument effects, before any native consumption. */
    for (unsigned i = 0; i < count; ++i)
        if (transfers[i] && resources[i]) {
            fprintf(ctx->output, "    vo_native_resource_require_idle((VoObject *)%s);\n",
                    resource_code(resources[i]));
            if (resources[i]->native_resource_slot)
                fprintf(ctx->output, "    vo_native_resource_require_free((VoObject *)%s);\n",
                        resource_code(resources[i]));
        }
    for (NativeBorrow *b = *borrows; b; b = b->next) {
        if (!b->owned_out || !b->local->resource_provider) continue;
        const char *provider = emit_c_resource_provider(b->local, b->local->native_resource_parent);
        fprintf(ctx->output, "    vo_native_resource_require_provider(%s, NULL);\n", provider);
        for (unsigned i = 0; i < count; ++i)
            if (transfers[i] && resources[i])
                fprintf(ctx->output, "    vo_native_resource_require_provider(%s, (VoObject *)%s);\n",
                        provider, resource_code(resources[i]));
    }
    /* No output may designate the same resource object as another output or
       input. Field expressions can name the same slot through separate ASTs. */
    for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next) {
        if (!borrow->owned_out)
            continue;
        for (NativeBorrow *other = *borrows; other != borrow; other = other->next)
            if (other->owned_out)
                fprintf(ctx->output, "    if (%s == %s) { fputs(\"VO4 native owned output aliases another resource\\n\", stderr); vo_cleanup_and_exit(); }\n",
                        resource_code(borrow->local), resource_code(other->local));
        for (unsigned index = 0; index < count; ++index)
            if (resources[index])
                fprintf(ctx->output, "    if (%s == %s) { fputs(\"VO4 native owned output aliases another resource\\n\", stderr); vo_cleanup_and_exit(); }\n",
                        resource_code(borrow->local), resource_code(resources[index]));
    }
    /* Check aliases before staging or pointee validation can fail. A broken
       provider may have given several owners the same live handle. */
    for (unsigned index = 0; index < count; ++index)
        for (unsigned other = 0; other < index; ++other)
            if (resources[index] && resources[other] && (transfers[index] || transfers[other])) {
                const char *keeper = resource_code(resources[index]);
                const char *peer = resource_code(resources[other]);
                fprintf(ctx->output, "    if (%s == %s) { fputs(\"VO4 native transfer aliases another resource\\n\", stderr); vo_cleanup_and_exit(); }\n",
                        keeper, peer);
                fprintf(ctx->output, "    if (%s->handle && %s->handle == %s->handle) {\n",
                        keeper, keeper, peer);
                for (unsigned item = 0; item < count; ++item)
                    for (unsigned earlier = 0; earlier < item; ++earlier)
                        if (resources[item] && resources[earlier] &&
                            resources[item] != resources[earlier]) {
                            const char *owner = resource_code(resources[item]);
                            const char *first = resource_code(resources[earlier]);
                            fprintf(ctx->output, "        if (%s != %s && %s->handle && %s->handle == %s->handle) vo_native_resource_consumed(%s);\n",
                                    owner, first, owner, owner, first, owner);
                        }
                fputs("        fputs(\"VO4 native transfer aliases another resource\\n\", stderr); vo_cleanup_and_exit();\n    }\n", ctx->output);
            }
    /* Stage only after every argument has been evaluated: later arguments
       may call native code which mutates one of these same locals. */
    for (unsigned order = 0; order < count; ++order) {
        int depth = bound[order].parameter->native_string_depth;
        Expression *input = bound[order].input;
        if (!depth || emit_c_is_null(input))
            continue;
        unsigned previous = 0;
        while (previous < order &&
               (bound[previous].parameter->native_string_depth != depth ||
                !equal(bound[previous].input->token.text, input->token.text)))
            ++previous;
        if (previous < order)
            values[bound[order].index] = values[bound[previous].index];
        else
            stage_string_array(ctx->output, values[bound[order].index], find_local(input->token.text), depth);
    }
    for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next) {
        if (borrow->array)
            continue;
        const char *local = borrow->owned_out ? resource_code(borrow->local) :
                            emit_c_name("vo_v_", borrow->local->name);
        if (borrow->erased_pointer) {
            StructType *structure = struct_for_type(borrow->type);
            const char *native = structure ? emit_c_format("struct %s", structure->name.text) :
                                 borrow->type == BOOL ? "_Bool" : emit_c_type(borrow->type);
            fprintf(ctx->output, "    %s%s *%s = %s;\n",
                    borrow->erased_pointer == 2 ? "const " : "", native,
                    borrow->temporary, borrow->owned_out ? "NULL" : local);
            if (borrow->owned_out)
                fprintf(ctx->output, "    if (%s->handle) { fputs(\"VO4 native owned output resource is already open\\n\", stderr); vo_cleanup_and_exit(); }\n", local);
            continue;
        }
        if (borrow->nullable && struct_for_type(borrow->type)) {
            fprintf(ctx->output, "    int %s_present = %s.present;\n"
                                 "    %s %s = {0};\n"
                                 "    if (%s_present) %s = %s.value;\n",
                    borrow->temporary, local, emit_c_type(borrow->type), borrow->temporary,
                    borrow->temporary, borrow->temporary, local);
            continue;
        }
        const char *source = borrow->nullable ? emit_c_format("%s.value", local) : local;
        const char *value = borrow->type == BOOL ? emit_c_format("!!%s", source) :
                            borrow->type == C_INT ? emit_c_format("vo_native_int_arg(%s)", source) :
                            staged_borrow(borrow->type) ? emit_c_native_field_write(borrow->type, source, 0) : source;
        if (borrow->nullable)
            value = emit_c_format("(%s.present ? %s : 0)", local, value);
        fprintf(ctx->output, "    %s %s = %s;\n",
                borrow->type == BOOL ? "_Bool" : emit_c_type(borrow->type),
                borrow->temporary, value);
    }
    /* Detect incompatible representations even if two distinct bindings
       happen to denote the same list at runtime. */
    for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next)
        if (borrow->array)
            for (NativeBorrow *other = *borrows; other != borrow; other = other->next)
                if (other->array && other->type != borrow->type)
                    fprintf(ctx->output, "    if ((void *)%s == (void *)%s) { fputs(\"VO4 incompatible native array aliases\\n\", stderr); vo_cleanup_and_exit(); }\n",
                            emit_c_name("vo_v_", borrow->local->name), emit_c_name("vo_v_", other->local->name));
    /* Reserve only after all argument side effects, and before obtaining any
       direct storage pointer. This does not change count or iterator versions.
       Distinct bindings to the same list naturally share the resulting storage. */
    for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next)
        if (borrow->array && !staged_borrow(borrow->type))
            fprintf(ctx->output, "    vo_require_list(vo_list_reserve(%s, 1));\n",
                    emit_c_name("vo_v_", borrow->local->name));
    for (NativeBorrow *borrow = *borrows; borrow; borrow = borrow->next) {
        if (!borrow->array || !staged_borrow(borrow->type))
            continue;
        const char *list = emit_c_name("vo_v_", borrow->local->name);
        const char *native = borrow->type == BOOL ? "_Bool" : emit_c_type(borrow->type);
        const char *stored = borrow->type == BOOL ? "uint8_t" :
                             emit_c_native_field_unsigned(borrow->type) ? "uint64_t" : "int64_t";
        const char *source = emit_c_format("((%s *)(void *)%s->storage)[vo_array_i]", stored, list);
        const char *value = borrow->type == BOOL ? emit_c_format("!!(%s)", source) :
                            borrow->type == C_INT ? emit_c_format("vo_native_int_arg(%s)", source) :
                            emit_c_native_field_write(borrow->type, source, 0);
        fprintf(ctx->output, "    void *%s_owned = NULL; VoOwner %s_owner;\n"
                "    vo_track_value(&%s_owner, &%s_owned, vo_native_array_drop, NULL);\n"
                "    %s *%s = NULL; int %s_leader = 1;\n",
                borrow->temporary, borrow->temporary, borrow->temporary, borrow->temporary,
                native, borrow->temporary, borrow->temporary);
        for (NativeBorrow *other = *borrows; other != borrow; other = other->next)
            if (other->array && other->type == borrow->type)
                fprintf(ctx->output, "    if (%s == %s) { %s = %s; %s_leader = 0; }\n",
                        list, emit_c_name("vo_v_", other->local->name), borrow->temporary,
                        other->temporary, borrow->temporary);
        fprintf(ctx->output,
                "    if (%s_leader) {\n"
                "        if (%s->count > SIZE_MAX / sizeof(*%s)) { vo_out_of_memory(\"VO4 native array allocation failed\\n\"); }\n"
                "        %s_owned = malloc((%s->count ? %s->count : 1) * sizeof(*%s));\n"
                "        if (!%s_owned) { vo_out_of_memory(\"VO4 native array allocation failed\\n\"); }\n"
                "        %s = %s_owned;\n"
                "        for (size_t vo_array_i = 0; vo_array_i < %s->count; ++vo_array_i) %s[vo_array_i] = %s;\n"
                "    }\n", borrow->temporary, list, borrow->temporary,
                borrow->temporary, list, list, borrow->temporary, borrow->temporary,
                borrow->temporary, borrow->temporary, list, borrow->temporary, value);
    }
    /* Check every resource after all argument evaluation, not when its
       argument is encountered: a later expression may close it. */
    for (unsigned index = 0; index < count; ++index)
        if (resources[index]) {
            fprintf(ctx->output, "    void *%s = vo_native_resource_borrow(%s);\n",
                    values[index], resource_code(resources[index]));
            if (resources[index]->native_resource_pointee == CHAR4 &&
                function->parameters) {
                /* Typed char4 inputs must be valid just as Vo4 locals are.
                   Void-resource borrows make no pointee guarantee. */
                Binding *parameter = function->parameters;
                for (unsigned i = 0; i < index; ++i)
                    parameter = parameter->next;
                if (parameter->native_pointer)
                    fprintf(ctx->output, "    (void)vo_native_char4_result(*(const uint32_t *)%s);\n",
                            values[index]);
            }
            StructType *structure = struct_for_type(resources[index]->native_resource_pointee);
            Binding *parameter = function->parameters;
            for (unsigned i = 0; i < index; ++i)
                parameter = parameter->next;
            if (structure && parameter->native_pointer)
                emit_c_validate_native_struct(ctx, structure,
                    emit_c_format("(*(const struct %s *)%s)", structure->name.text, values[index]));
        }
    for (unsigned index = 0; index < count; index++)
        arguments = emit_c_format("%s%s%s", arguments, *arguments ? ", " : "", values[index]);
    return arguments;
}

const char *emit_c_lowering_arguments(EmitCContext *ctx, Expression *result, Expression *argument, Function *function, const char *arguments) {
    NativeBorrow *borrows = NULL;
    return emit_c_lowering_native_arguments(ctx, result, argument, function, arguments, &borrows);
}

const char *emit_c_lowering_constructor_arguments(EmitCContext *ctx, Class *class_type, int list, Expression *argument) {
    if (!list && class_type->constructor)
        return emit_c_lowering_arguments(ctx, NULL, argument, class_type->constructor, "");
    if (argument)
        fail("this constructor expects no arguments");
    return "";
}

void emit_c_lowering_call_constructor(EmitCContext *ctx, Class *class_type, const char *object, const char *arguments) {
    fprintf(ctx->output, "    %s(%s%s%s);\n", emit_c_function_name(class_type->constructor), object,
            *arguments ? ", " : "", arguments);
}

void emit_c_lowering_class_field_defaults(EmitCContext *ctx, Class *class_type, const char *object) {
    if (class_type->base)
        emit_c_lowering_class_field_defaults(ctx, class_type->base, emit_c_format("(&%s->base)", object));
    for (Binding *field = class_type->fields; field; field = field->next) {
        const char *value = emit_c_value_default(field->type);
        if (value)
            fprintf(ctx->output, "    %s->%s = %s;\n", object,
                    emit_c_name("vo_field_", field->name), value);
    }
}

const char *emit_c_child_symbol(Class *type, int tag) {
    int child = nested_list_child(tag);
    if (child)
        return child < 0 ? "vo_value_map" : "vo_embedded_list";
    return emit_c_symbol("vo_class_", type->name);
}

const char *emit_c_stage_child(EmitCContext *ctx, Class *type, int tag, const char **owner) {
    if (!tag)
        return emit_c_lowering_stage_object(ctx, type, owner);
    *owner = emit_c_format("vo_child_owner_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoOwner %s;\n", *owner);
    if (tag < 0)
        fprintf(ctx->output, "    vo_map_new_owner(&%s, &vo_map_type_%d);\n", *owner, -tag);
    else if (tag >= LIST_WEAK)
        fprintf(ctx->output, "    vo_list_new_stored(&%s, %s);\n", *owner, emit_c_lowering_list_storage_arguments(tag));
    else
        fprintf(ctx->output, "    vo_list_new_owner(&%s, &%s_type);\n", *owner, emit_c_child_symbol(type, tag));
    return emit_c_format("%s.object", *owner);
}

const char *emit_c_lowering_stage_object(EmitCContext *ctx, Class *class_type, const char **entry) {
    const char *type = emit_c_symbol("vo_class_", class_type->name);
    const char *object = emit_c_format("vo_constructed_%d", ++ctx->temporary_id);
    *entry = emit_c_format("vo_staged_owner_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoOwner %s;\n    %s *%s = vo_new_owner(&%s, &%s_type);\n",
            *entry, type, object, *entry, type);
    emit_c_lowering_class_field_defaults(ctx, class_type, object);
    return object;
}

