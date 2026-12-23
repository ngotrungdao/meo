#include "emit_c_lowering.h"
#include "emit_c_callable.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static Value lower_list_reserve(EmitCContext *ctx, Expression *e, Binding *binding) {
    if (!e->arguments || e->arguments->next)
        fail("reserve expects one positional capacity argument");
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *held = NULL;
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    if (e->weak_access) {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *argument_scope = emit_c_lowering_cleanup_mark(ctx);
    Value capacity = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
    if (held) {
        list = emit_c_format("vo_reserve_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoEmbeddedList *%s = (VoEmbeddedList *)vo_weak_target(%s);\n"
                        "    if (%s) ", list, held, list);
    }
    fprintf(ctx->output, "    vo_require_list(vo_list_reserve(%s, %s));\n", list, capacity.code);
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
    if (e->arguments)
        fail("list method '%s' expects no arguments", e->token.text);

    const char *list;
    const char *present = NULL;
    if (e->weak_access) {
        Value receiver = emit_c_lowering_lower(ctx, e->left, WEAK);
        list = emit_c_format("vo_common_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoEmbeddedList *%s = (VoEmbeddedList *)%s;\n", list, emit_c_lowering_target_code(receiver));
        present = emit_c_format("(%s != NULL)", list);
    } else {
        list = emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    }
    if (result == VOID) {
        if (present)
            fprintf(ctx->output, "    if (%s) ", present);
        fprintf(ctx->output, "    vo_require_list(vo_list_clear(%s));\n", list);
        vo4_context->current_this_live = 0;
        return (Value){"(void)0", VOID};
    }
    const char *query = result == BOOL ? emit_c_format("(%s->count == 0)", list) :
                        method.operation == COLLECTION_CAPACITY ? emit_c_format("((int64_t)%s->capacity)", list) :
                        emit_c_format("vo_list_count(%s)", list);
    return emit_c_lowering_temporary(ctx, (Value){present ? emit_c_format("(%s ? %s : 0)", present, query) : query, result, present});
}

static Value lower_list_identity_search(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinOperation op) {
    Expression *argument = e->arguments;
    if (!argument || argument->next)
        fail("%s expects one positional search value", e->token.text);

    const char *position = emit_c_format("vo_identity_position_%d", ++ctx->temporary_id);
    int remove_all = op == COLLECTION_REMOVE_ALL;
    fprintf(ctx->output, "    int64_t %s = %d;\n", position, remove_all ? 0 : -1);
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    const char *held = NULL, *present = NULL;
    if (e->weak_access) {
        present = emit_c_format("vo_identity_present_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *argument_scope = emit_c_lowering_cleanup_mark(ctx);
    const char *needle = "NULL";
    if (!emit_c_is_null(argument)) {
        Binding *source = checked_reference_source(argument, binding->class_type, nested_list_child(binding->list_type));
        if (source->type == OBJECT && argument->kind != VARIABLE) {
            Value value = emit_c_lowering_lower(ctx, argument, OBJECT);
            needle = emit_c_format("vo_identity_argument_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoObject *%s = (VoObject *)%s;\n", needle, value.code);
        } else {
            needle = source->type == OBJECT ? emit_c_format("(VoObject *)%s", emit_c_name("vo_v_", argument->token.text)) :
                     emit_c_lowering_target_code(emit_c_lowering_lower(ctx, argument, WEAK));
        }
    }
    if (held) {
        list = emit_c_format("vo_identity_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoEmbeddedList *%s = (VoEmbeddedList *)vo_weak_target(%s);\n"
                        "    if (%s) {\n", list, held, list);
    }
    int remove_match = op == COLLECTION_REMOVE;
    if (remove_all)
        fprintf(ctx->output, "    %s = vo_list_remove_all_identity(%s, %s);\n", position, list, needle);
    else
        fprintf(ctx->output, "    %s = vo_list_identity_index(%s, %s, %d);\n",
                position, list, needle, op == COLLECTION_LAST_INDEX_OF);
    if (remove_match) {
        fprintf(ctx->output, "    if (%s >= 0) vo_require_list(vo_list_remove(%s, (size_t)%s));\n",
                position, list, position);
    }
    if (remove_match || remove_all)
        vo4_context->current_this_live = 0;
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
    if (op == COLLECTION_SWAP) {
        Expression *arg = e->arguments;
        Binding *other = arg && arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
        if (!value_list(binding->list_type) || binding->type != OBJECT || e->left->kind != VARIABLE ||
            e->weak_access || !other || arg->next || other->type != OBJECT || other->list_type != binding->list_type)
            fail("swapContents requires two matching strong local value lists");
        fprintf(ctx->output, "    vo_list_swap_values(%s, %s);\n",
                emit_c_name("vo_v_", binding->name), emit_c_name("vo_v_", other->name));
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
    if (appending || indexed_creation) {
        if (!creation || creation->next ||
            creation->kind != NEW_OBJECT || creation->runtime_type || creation->list_type != child)
            fail("embedded list %s expects %snew %s(...)", e->token.text,
                 indexed_creation ? "an index and " : "", child_name);
        if (reference_class(creation->token, child) != binding->class_type)
            fail("embedded list %s requires a constructor for '%s'", e->token.text, child_name);
        if (!child)
            require_concrete(binding->class_type);
    }
    if (indexing) {
        result = emit_c_format("vo_item_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoObject *%s = NULL;\n", result);
    }
    if (e->weak_access) {
        const char *handle = emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type);
        held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *marks = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments = appending ? emit_c_lowering_constructor_arguments(ctx, binding->class_type, child, creation->arguments) : "";
    if (!appending)
        index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, operand, INTEGER)).code;
    if (held) {
        list = emit_c_format("vo_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoEmbeddedList *%s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
        fprintf(ctx->output, "    if (%s) {\n", list);
    }
    if (indexing)
        fprintf(ctx->output, "    %s = vo_list_at(%s, %s);\n", result, list, index);
    else if (appending || indexed_creation) {
        const char *argument_scope = NULL;
        const char *commit = replacing ? "vo_list_replace_embedded_prepared" :
                             indexed_creation ? "vo_list_insert_embedded_prepared" : "vo_list_append_prepared";
        if (indexed_creation) {
            const char *position = emit_c_format("vo_change_position_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    size_t %s = vo_list_index(%s);\n", position, index);
            index = position;
            fprintf(ctx->output, "    vo_require_list(vo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
            argument_scope = emit_c_lowering_cleanup_mark(ctx);
            arguments = emit_c_lowering_constructor_arguments(ctx, binding->class_type, child, creation->arguments);
            if (held)
                fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
            fprintf(ctx->output, "    vo_require_list(vo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
        }
        if (!indexed_creation)
            fprintf(ctx->output, "    if (vo_list_iterating(%s)) vo_require_list(VO_EMBED_ITERATING);\n", list);
        const char *entry, *object = emit_c_stage_child(ctx, binding->class_type, child, &entry);
        int constructing = !child && binding->class_type->constructor;
        if (constructing)
            emit_c_lowering_call_constructor(ctx, binding->class_type, object, arguments);
        if (held && constructing) {
            fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
            fprintf(ctx->output, "    if (%s) {\n", list);
        }
        fprintf(ctx->output, "    vo_require_list(%s(%s, %sNULL, (VoObject *)%s));\n",
                commit, list, indexed_creation ? emit_c_format("%s, ", index) : "", object);
        fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", entry);
        if (held && constructing)
            fputs("    } else vo_release_owner();\n", ctx->output);
        if (argument_scope) {
            if (held)
                fputs("    }\n", ctx->output);
            emit_c_lowering_cleanup_to(ctx, argument_scope);
        }
    }
    else
        fprintf(ctx->output, "    vo_require_list(vo_list_remove(%s, vo_list_index(%s)));\n", list, index);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, marks);
    if (held)
        fputs("    }\n    vo_release_owner();\n", ctx->output);
    if (!indexing)
        vo4_context->current_this_live = 0;
    return indexing ? (Value){result, EMBEDDED} : (Value){"(void)0", VOID};
}
