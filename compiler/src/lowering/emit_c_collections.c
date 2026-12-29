#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_map.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

static Value lower_list_reserve(EmitCContext *ctx, Expression *e, Binding *binding) {
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *held = NULL;
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    if (e->weak_access) {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        emit_c_guard_weak(ctx, held);
    }
    const char *argument_scope = emit_c_lowering_cleanup_mark(ctx);
    Value capacity = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
    if (held) {
        list = emit_c_format("meo_reserve_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoEmbeddedList *%s = (MeoEmbeddedList *)meo_weak_target(%s);\n"
                        "    if (%s) ", list, held, list);
    }
    fprintf(ctx->output, "    meo_require_list(meo_list_reserve(%s, %s));\n", list, capacity.code);
    emit_c_lowering_cleanup_to(ctx, argument_scope);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, scope);
    return (Value){"(void)0", VOID};
}

static Value lower_common_list_method(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinMethod method) {
    Type result = method.result;
    if (method.operation == COLLECTION_RESERVE)
        return lower_list_reserve(ctx, e, binding);

    const char *list;
    const char *present = NULL;
    if (e->weak_access) {
        Value receiver = emit_c_lowering_lower(ctx, e->left, WEAK);
        list = emit_c_format("meo_common_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoEmbeddedList *%s = (MeoEmbeddedList *)%s;\n", list, emit_c_lowering_target_code(receiver));
        present = emit_c_format("(%s != NULL)", list);
    } else {
        list = emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    }
    if (result == VOID) {
        if (present)
            fprintf(ctx->output, "    if (%s) ", present);
        fprintf(ctx->output, "    meo_require_list(meo_list_clear(%s));\n", list);
        flow_invalidate_receiver();
        return (Value){"(void)0", VOID};
    }
    const char *query = result == BOOL ? emit_c_format("(%s->count == 0)", list) :
                        method.operation == COLLECTION_CAPACITY ? emit_c_format("((int64_t)%s->capacity)", list) :
                        emit_c_format("meo_list_count(%s)", list);
    return emit_c_lowering_temporary(ctx, (Value){present ? emit_c_format("(%s ? %s : 0)", present, query) : query, result, present});
}

static Value lower_list_identity_search(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinOperation op) {
    Expression *argument = e->arguments;

    const char *position = emit_c_format("meo_identity_position_%d", ++ctx->temporary_id);
    int remove_all = op == COLLECTION_REMOVE_ALL;
    fprintf(ctx->output, "    int64_t %s = %d;\n", position, remove_all ? 0 : -1);
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    const char *held = NULL, *present = NULL;
    if (e->weak_access) {
        present = emit_c_format("meo_identity_present_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        emit_c_guard_weak(ctx, held);
    }
    const char *argument_scope = emit_c_lowering_cleanup_mark(ctx);
    const char *needle = "NULL";
    if (!emit_c_is_null(argument)) {
        Binding *source = checked_reference_source(argument, binding->class_type, nested_list_child(binding->list_type));
        if (source->type == OBJECT && argument->kind != VARIABLE) {
            Value value = emit_c_lowering_lower(ctx, argument, OBJECT);
            needle = emit_c_format("meo_identity_argument_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    MeoObject *%s = (MeoObject *)%s;\n", needle, value.code);
        } else {
            needle = source->type == OBJECT ? emit_c_format("(MeoObject *)%s", emit_c_name("meo_v_", argument->token.text)) :
                     emit_c_lowering_target_code(emit_c_lowering_lower(ctx, argument, WEAK));
        }
    }
    if (held) {
        list = emit_c_format("meo_identity_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoEmbeddedList *%s = (MeoEmbeddedList *)meo_weak_target(%s);\n"
                        "    if (%s) {\n", list, held, list);
    }
    int remove_match = op == COLLECTION_REMOVE;
    if (remove_all)
        fprintf(ctx->output, "    %s = meo_list_remove_all_identity(%s, %s);\n", position, list, needle);
    else
        fprintf(ctx->output, "    %s = meo_list_identity_index(%s, %s, %d);\n",
                position, list, needle, op == COLLECTION_LAST_INDEX_OF);
    if (remove_match) {
        fprintf(ctx->output, "    if (%s >= 0) meo_require_list(meo_list_remove(%s, (size_t)%s));\n",
                position, list, position);
    }
    if (remove_match || remove_all)
        flow_invalidate_receiver();
    if (held)
        fprintf(ctx->output, "    %s = 1;\n    }\n", present);
    emit_c_lowering_cleanup_to(ctx, argument_scope);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, scope);
    if (remove_match || op == COLLECTION_CONTAINS)
        return (Value){emit_c_format("(%s >= 0)", position), BOOL, present};
    return (Value){position, INTEGER, present};
}

Value emit_c_lowering_collection_operation(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinMethod method) {
    if (map_or_set_tag(binding->list_type))
        return emit_c_lowering_map_operation(ctx, e, binding, NULL, method);
    BuiltinOperation op = method.operation;
    require_collection_arguments(e, binding->list_type, op);
    if (op == COLLECTION_SWAP) {
        Expression *arg = e->arguments;
        Binding *other = arg && arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
        if (!value_list(binding->list_type) || binding->type != OBJECT || e->left->kind != VARIABLE ||
            e->weak_access || !other || arg->next || other->type != OBJECT || other->list_type != binding->list_type)
            fail("swapContents requires two matching strong local value lists");
        fprintf(ctx->output, "    meo_list_swap_values(%s, %s);\n",
                emit_c_name("meo_v_", binding->name), emit_c_name("meo_v_", other->name));
        return (Value){"(void)0", VOID};
    }
    if (op == COLLECTION_COUNT || op == COLLECTION_CAPACITY || op == COLLECTION_EMPTY ||
        op == COLLECTION_CLEAR || op == COLLECTION_RESERVE)
        return lower_common_list_method(ctx, e, binding, method);
    if (!value_list(binding->list_type) &&
        (op == COLLECTION_CONTAINS || op == COLLECTION_INDEX_OF || op == COLLECTION_LAST_INDEX_OF ||
         op == COLLECTION_REMOVE || op == COLLECTION_REMOVE_ALL))
        return lower_list_identity_search(ctx, e, binding, op);
    if (stored_list(binding->list_type))
        return emit_c_lowering_stored_list(ctx, e, binding, NULL, method);
    int indexing = op == COLLECTION_INDEX;
    int appending = op == COLLECTION_ADD;
    int replacing = op == COLLECTION_REPLACE;
    int indexed_creation = replacing || op == COLLECTION_INSERT;
    int removing = op == COLLECTION_REMOVE_AT;
    Expression *operand = indexing ? e->right : e->arguments;
    Expression *creation = operand;
    int child = nested_list_child(binding->list_type);
    const char *child_name = emit_c_lowering_reference_type_name(binding->class_type, child);
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    const char *held = NULL, *index = NULL, *result = NULL;
    if (!indexing && !appending && !indexed_creation && !removing)
        fail("unknown list method '%s'", e->token.text);
    if (removing && (!operand || operand->next))
        fail("removeAt expects an index");
    if (indexed_creation) {
        if (!operand)
            fail("embedded list %s expects an index and new %s(...)", e->token.text, child_name);
        creation = operand->next;
    }
    Class *actual = binding->class_type;
    if (appending || indexed_creation) {
        if (!creation || creation->next ||
            creation->kind != NEW_OBJECT || creation->runtime_type || creation->list_type != child)
            fail("embedded list %s expects %snew %s(...)", e->token.text,
                 indexed_creation ? "an index and " : "", child_name);
        if (!matches_embedded_constructor(creation, binding->class_type, child))
            fail("embedded list %s requires a constructor for '%s'", e->token.text, child_name);
        actual = construction_type(creation, binding->class_type, child);
    }
    if (indexing) {
        result = emit_c_format("meo_item_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoObject *%s = NULL;\n", result);
    }
    if (e->weak_access) {
        const char *handle = emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type);
        held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        emit_c_guard_weak(ctx, held);
    }
    const char *marks = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments = appending ? emit_c_lowering_constructor_arguments(ctx, actual, child, creation->arguments) : "";
    if (!appending)
        index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, operand, INTEGER)).code;
    if (held) {
        list = emit_c_format("meo_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoEmbeddedList *%s = (MeoEmbeddedList *)meo_weak_target(%s);\n", list, held);
        fprintf(ctx->output, "    if (%s) {\n", list);
    }
    if (indexing)
        fprintf(ctx->output, "    %s = meo_list_at(%s, %s);\n", result, list, index);
    else if (appending || indexed_creation) {
        const char *argument_scope = NULL;
        const char *commit = replacing ? "meo_list_replace_embedded_prepared" :
                             indexed_creation ? "meo_list_insert_embedded_prepared" : "meo_list_append_prepared";
        if (indexed_creation) {
            const char *position = emit_c_format("meo_change_position_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    size_t %s = meo_list_index(%s);\n", position, index);
            index = position;
            fprintf(ctx->output, "    meo_require_list(meo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
            argument_scope = emit_c_lowering_cleanup_mark(ctx);
            arguments = emit_c_lowering_constructor_arguments(ctx, actual, child, creation->arguments);
            if (held)
                emit_c_revalidate_collection(ctx, list, "MeoEmbeddedList", held);
            fprintf(ctx->output, "    meo_require_list(meo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
        }
        if (!indexed_creation)
            fprintf(ctx->output, "    if (meo_list_iterating(%s)) meo_require_list(MEO_EMBED_ITERATING);\n", list);
        const char *entry, *object = emit_c_stage_child(ctx, actual, child, &entry);
        int constructing = !child && actual->constructor;
        if (constructing)
            emit_c_lowering_call_constructor(ctx, class_constructor(actual, creation->arguments), object, arguments);
        if (held && constructing) {
            fprintf(ctx->output, "    %s = (MeoEmbeddedList *)meo_weak_target(%s);\n", list, held);
            fprintf(ctx->output, "    if (%s) {\n", list);
        }
        fprintf(ctx->output, "    meo_require_list(%s(%s, %sNULL, (MeoObject *)%s));\n",
                commit, list, indexed_creation ? emit_c_format("%s, ", index) : "", object);
        fprintf(ctx->output, "    meo_disarm_owner(&%s);\n", entry);
        if (held && constructing)
            fputs("    } else meo_release_owner();\n", ctx->output);
        if (argument_scope) {
            if (held)
                fputs("    }\n", ctx->output);
            emit_c_lowering_cleanup_to(ctx, argument_scope);
        }
    }
    else
        fprintf(ctx->output, "    meo_require_list(meo_list_remove(%s, meo_list_index(%s)));\n", list, index);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, marks);
    if (held)
        fputs("    }\n    meo_release_owner();\n", ctx->output);
    if (!indexing)
        flow_invalidate_receiver();
    return indexing ? (Value){result, EMBEDDED} : (Value){"(void)0", VOID};
}
