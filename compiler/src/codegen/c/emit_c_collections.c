#include "emit_c_lowering.h"
#include "emit_c_callable.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

Value emit_c_lowering_stored_list(EmitCContext *ctx, Expression *e, Binding *binding, Expression *replacement) {
    Type type = binding->list_type == LIST_WEAK ? WEAK : list_element_type(binding->list_type);
    int reading = e->kind == INDEX && !replacement;
    int adding = e->kind == METHOD && equal(e->token.text, "add");
    int inserting = e->kind == METHOD && equal(e->token.text, "insertAt");
    int replacing = e->kind == METHOD && equal(e->token.text, "replaceAt");
    int removing = e->kind == METHOD && equal(e->token.text, "removeAt");
    int pruning = e->kind == METHOD && type == WEAK && equal(e->token.text, "removeExpired");
    int joining = e->kind == METHOD && equal(e->token.text, "join");
    int contains = e->kind == METHOD && equal(e->token.text, "contains");
    int last_index = e->kind == METHOD && equal(e->token.text, "lastIndexOf");
    int index_of = last_index || (e->kind == METHOD && equal(e->token.text, "indexOf"));
    int remove_match = e->kind == METHOD && equal(e->token.text, "remove");
    int remove_all = e->kind == METHOD && equal(e->token.text, "removeAll");
    int searching = contains || index_of || remove_match || remove_all;
    Expression *index = e->kind == INDEX ? e->right : removing || inserting || replacing ? e->arguments : NULL;
    Expression *input = adding ? e->arguments : replacement;
    if (!reading && !replacement && !adding && !removing && !pruning && !joining && !inserting && !replacing && !searching)
        fail("unknown list method '%s'", e->token.text);
    if ((adding || removing) && (!e->arguments || e->arguments->next))
        fail("'%s' expects one argument", e->token.text);
    if (pruning && e->arguments)
        fail("removeExpired expects no arguments");
    if (joining && (!e->arguments || e->arguments->next || e->arguments->argument_label))
        fail("join expects one positional string separator");
    if (searching && (!e->arguments || e->arguments->next || e->arguments->argument_label))
        fail("%s expects one positional search value", e->token.text);
    if (inserting || replacing) {
        if (!index || !index->next || index->next->next ||
            index->argument_label || index->next->argument_label)
            fail("%s expects an index and a value as positional arguments", e->token.text);
        input = index->next;
    }

    Type output_type = reading ? type : joining ? TEXT : contains || remove_match ? BOOL :
                       pruning || index_of || remove_all ? INTEGER : VOID;
    const char *result = NULL;
    const char *present = NULL;
    if (output_type != VOID) {
        result = emit_c_format("vo_stored_result_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(output_type), result, index_of ? "-1" : "{0}");
        if (output_type == WEAK)
            emit_c_lowering_track_weak(ctx, result);
        else
            emit_c_track_storage(ctx->output, &ctx->temporary_id, result, output_type);
        if (e->weak_access && output_type != WEAK) {
            present = emit_c_format("vo_stored_present_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        }
    }

    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    const char *held = NULL;
    if (e->weak_access) {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
        list = emit_c_format("vo_stored_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoEmbeddedList *%s;\n", list);
    }
    const char *operands = emit_c_lowering_cleanup_mark(ctx);
    const char *position = NULL;
    if (index) {
        Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, index, INTEGER));
        if (held)
            fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        position = emit_c_format("vo_position_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    size_t %s = vo_list_index(%s);\n", position, offset.code);
        if (replacement || replacing)
            fprintf(ctx->output, "    (void)vo_list_stored_at(%s, %s);\n", list, position);
        if (inserting)
            fprintf(ctx->output, "    if (%s > %s->count) vo_require_list(VO_EMBED_BOUNDS);\n", position, list);
    }
    if (input) {
        Value staged = type == WEAK ?
                       emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, input, binding->class_type, LIST_NONE), WEAK}) :
                       emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(emit_c_lowering_expect(ctx, input, type), type, 1), type});
        if (type == WEAK)
            emit_c_lowering_track_weak(ctx, staged.code);
        else
            emit_c_track_storage(ctx->output, &ctx->temporary_id, staged.code, type);
        if (held)
            fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        if (type == WEAK && inserting)
            fprintf(ctx->output, "    vo_require_list(vo_list_insert_weak(%s, %s, &%s));\n", list, position, staged.code);
        else if (type == WEAK && adding)
            fprintf(ctx->output, "    vo_require_list(vo_list_add_weak(%s, &%s));\n", list, staged.code);
        else if (type == WEAK)
            fprintf(ctx->output, "    vo_require_list(vo_list_set_weak(%s, %s, &%s));\n", list, position, staged.code);
        else if (inserting)
            fprintf(ctx->output, "    vo_require_list(vo_list_insert_stored(%s, %s, &%s));\n", list, position, staged.code);
        else if (adding)
            fprintf(ctx->output, "    vo_require_list(vo_list_add_stored(%s, &%s));\n", list, staged.code);
        else
            fprintf(ctx->output, "    vo_list_set_stored(%s, %s, &%s);\n", list, position, staged.code);
        emit_c_clear_moved_storage(ctx->output, staged.code, type);
        if (held)
            fputs("    }\n", ctx->output);
    } else if (reading) {
        const char *slot = emit_c_format("*(%s *)vo_list_stored_at(%s, %s)", emit_c_type(type), list, position);
        if (type == WEAK)
            fprintf(ctx->output, "    %s = vo_weak_copy(vo_list_read_weak(%s, %s));\n", result, list, position);
        else if (emit_c_managed_value(type)) {
            Value copy = emit_c_lowering_read_storage(ctx, type, slot);
            fprintf(ctx->output, "    %s = %s;\n", result, emit_c_lowering_storage_code(copy, type, 1));
        } else
            fprintf(ctx->output, "    %s = %s;\n", result, slot);
        if (present)
            fprintf(ctx->output, "    %s = 1;\n", present);
    } else if (removing) {
        fprintf(ctx->output, "    vo_require_list(vo_list_remove(%s, %s));\n", list, position);
    } else if (joining) {
        Value separator = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, TEXT));
        if (held)
            fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        fprintf(ctx->output, "    vo_list_join(&%s, %s, %s);\n", result, list, separator.code);
        if (present)
            fprintf(ctx->output, "    %s = 1;\n    }\n", present);
    } else if (searching) {
        Value needle = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, type));
        if (held)
            fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
        const char *offset = emit_c_format("vo_search_offset_%d", ++ctx->temporary_id);
        const char *i = last_index ? emit_c_format("vo_search_index_%d", ++ctx->temporary_id) : offset;
        const char *kept = NULL;
        if (remove_all) {
            kept = emit_c_format("vo_kept_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    size_t %s = 0;\n", kept);
        }
        fprintf(ctx->output, "    for (size_t %s = 0; %s < %s->count; ++%s) {\n", offset, offset, list, offset);
        if (last_index)
            fprintf(ctx->output, "    size_t %s = %s->count - 1 - %s;\n", i, list, offset);
        const char *slot = emit_c_format("((const %s *)%s->storage)[%s]", emit_c_type(type), list, i);
        Value item = emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){slot, type}), NULL);
        const char *matches = emit_c_value_equality(item, needle);
        if (remove_all) {
            fprintf(ctx->output, "    %s = vo_list_compact_slot(%s, %s, %s, %s);\n    }\n",
                    kept, list, i, kept, matches);
            fprintf(ctx->output, "    %s = vo_list_finish_compaction(%s, %s);\n", result, list, kept);
        } else {
            fprintf(ctx->output, "    if (%s) {\n", matches);
            if (remove_match)
                fprintf(ctx->output, "        vo_require_list(vo_list_remove(%s, %s));\n", list, i);
            fprintf(ctx->output, "        %s = %s;\n        break;\n    }\n    }\n",
                    result, index_of ? emit_c_format("(int64_t)%s", i) : "1");
        }
        if (present)
            fprintf(ctx->output, "    %s = 1;\n    }\n", present);
    } else {
        if (held)
            fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
        fprintf(ctx->output, "    %s = vo_list_remove_expired(%s);\n", result, list);
        if (present)
            fprintf(ctx->output, "    %s = 1;\n", present);
    }
    if (index && held)
        emit_c_lowering_cleanup_to(ctx, operands);
    if (index && held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, operands);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, scope);
    if (!reading)
        ctx->this_live = 0;
    Value value = emit_c_unpack_storage((Value){result ? result : "(void)0", output_type}, present);
    value.owned = emit_c_managed_value(value.type);
    return value;
}

static Value lower_list_reserve(EmitCContext *ctx, Expression *e, Binding *binding) {
    if (!e->arguments || e->arguments->next || e->arguments->argument_label)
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

static Value lower_common_list_method(EmitCContext *ctx, Expression *e, Binding *binding, Type result) {
    if (equal(e->token.text, "reserve"))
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
        ctx->this_live = 0;
        return (Value){"(void)0", VOID};
    }
    const char *query = result == BOOL ? emit_c_format("(%s->count == 0)", list) :
                        equal(e->token.text, "capacity") ? emit_c_format("((int64_t)%s->capacity)", list) :
                        emit_c_format("vo_list_count(%s)", list);
    return emit_c_lowering_temporary(ctx, (Value){present ? emit_c_format("(%s ? %s : 0)", present, query) : query, result, present});
}

static Value lower_list_identity_search(EmitCContext *ctx, Expression *e, Binding *binding) {
    Expression *argument = e->arguments;
    if (!argument || argument->next || argument->argument_label)
        fail("%s expects one positional search value", e->token.text);

    const char *position = emit_c_format("vo_identity_position_%d", ++ctx->temporary_id);
    int remove_all = equal(e->token.text, "removeAll");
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
        Binding *source = emit_c_lowering_reference_source(argument, binding->class_type, LIST_NONE);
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
    int remove_match = equal(e->token.text, "remove");
    if (remove_all)
        fprintf(ctx->output, "    %s = vo_list_remove_all_identity(%s, %s);\n", position, list, needle);
    else
        fprintf(ctx->output, "    %s = vo_list_identity_index(%s, %s, %d);\n",
                position, list, needle, equal(e->token.text, "lastIndexOf"));
    if (remove_match) {
        fprintf(ctx->output, "    if (%s >= 0) vo_require_list(vo_list_remove(%s, (size_t)%s));\n",
                position, list, position);
    }
    if (remove_match || remove_all)
        ctx->this_live = 0;
    if (held)
        fprintf(ctx->output, "    %s = 1;\n    }\n", present);
    emit_c_lowering_cleanup_to(ctx, argument_scope);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, scope);
    if (remove_match || equal(e->token.text, "contains"))
        return (Value){emit_c_format("(%s >= 0)", position), BOOL, present};
    return (Value){position, INTEGER, present};
}

Value emit_c_lowering_collection_operation(EmitCContext *ctx, Expression *e, Binding *binding) {
    if (binding->list_type < 0)
        return emit_c_lowering_map_operation(ctx, e, binding, NULL);
    Type common = e->kind == METHOD ? common_list_method(e->token.text) : INVALID;
    if (common)
        return lower_common_list_method(ctx, e, binding, common);
    if (e->kind == METHOD && equal(e->token.text, "join") && binding->list_type != value_list_type(TEXT))
        fail("join requires List<string>");
    if (e->kind == METHOD && binding->list_type < LIST_VALUE_BASE &&
        (equal(e->token.text, "contains") || equal(e->token.text, "indexOf") || equal(e->token.text, "lastIndexOf") ||
         equal(e->token.text, "remove") || equal(e->token.text, "removeAll")))
        return lower_list_identity_search(ctx, e, binding);
    if (binding->list_type >= LIST_WEAK)
        return emit_c_lowering_stored_list(ctx, e, binding, NULL);
    int indexing = e->kind == INDEX;
    int appending = !indexing && equal(e->token.text, "add");
    int replacing = !indexing && equal(e->token.text, "replaceAt");
    int indexed_creation = replacing || (!indexing && equal(e->token.text, "insertAt"));
    int removing = !indexing && equal(e->token.text, "removeAt");
    Expression *operand = indexing ? e->right : e->arguments;
    Expression *creation = operand;
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    const char *held = NULL, *index = NULL, *result = NULL;
    if (!indexing && !appending && !indexed_creation && !removing)
        fail("unknown list method '%s'", e->token.text);
    if (removing && (!operand || operand->next))
        fail("removeAt expects an index");
    if (indexed_creation) {
        if (!operand || operand->argument_label)
            fail("embedded list %s expects an index and new %s(...)", e->token.text, binding->class_type->name.text);
        creation = operand->next;
    }
    if (appending || indexed_creation) {
        if (!creation || creation->next || creation->argument_label ||
            creation->kind != NEW_OBJECT || creation->list_type)
            fail("embedded list %s expects %snew %s(...)", e->token.text,
                 indexed_creation ? "an index and " : "", binding->class_type->name.text);
        if (require_class(creation->token) != binding->class_type)
            fail("embedded list %s requires a constructor for '%s'", e->token.text, binding->class_type->name.text);
        require_concrete(binding->class_type);
    }
    if (indexing) {
        result = emit_c_format("vo_item_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoObject *%s = NULL;\n", result);
    }
    if (e->weak_access) {
        const char *handle = emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, LIST_EMBED);
        held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
    }
    const char *marks = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments = appending ? emit_c_lowering_constructor_arguments(ctx, binding->class_type, 0, creation->arguments) : "";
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
            arguments = emit_c_lowering_constructor_arguments(ctx, binding->class_type, 0, creation->arguments);
            if (held)
                fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n    if (%s) {\n", list, held, list);
            fprintf(ctx->output, "    vo_require_list(vo_list_check_embedded_change(%s, %s, %d));\n", list, index, replacing);
        }
        if (binding->class_type->constructor) {
            fprintf(ctx->output, "    if (%s->active_iterators) vo_require_list(VO_EMBED_ITERATING);\n", list);
            const char *entry, *object = emit_c_lowering_stage_object(ctx, binding->class_type, &entry);
            emit_c_lowering_call_constructor(ctx, binding->class_type, object, arguments);
            if (held) {
                fprintf(ctx->output, "    %s = (VoEmbeddedList *)vo_weak_target(%s);\n", list, held);
                fprintf(ctx->output, "    if (%s) {\n", list);
            }
            fprintf(ctx->output, "    vo_require_list(%s(%s, %sNULL, (VoObject *)%s));\n",
                    commit, list, indexed_creation ? emit_c_format("%s, ", index) : "", object);
            fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", entry);
            if (held)
                fputs("    } else vo_release_owner();\n", ctx->output);
        } else if (indexed_creation) {
            fprintf(ctx->output, "    vo_require_list(%s(%s, %s, NULL, NULL));\n", commit, list, index);
        } else {
            fprintf(ctx->output, "    vo_require_list(vo_list_append(%s, NULL));\n", list);
        }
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
        ctx->this_live = 0;
    return indexing ? (Value){result, EMBEDDED} : (Value){"(void)0", VOID};
}
