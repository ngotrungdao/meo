#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_map.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_strings.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

Value emit_c_lowering_stored_list(EmitCContext *ctx, Expression *e, Binding *binding, Expression *replacement, BuiltinMethod method) {
    Type type = weak_list(binding->list_type) ? WEAK : list_element_type(binding->list_type);
    int reading = e->kind == INDEX && !replacement;
    BuiltinOperation op = method.operation;
    int adding = op == COLLECTION_ADD;
    int inserting = op == COLLECTION_INSERT;
    int replacing = op == COLLECTION_REPLACE;
    int removing = op == COLLECTION_REMOVE_AT;
    int joining = op == COLLECTION_JOIN;
    int contains = op == COLLECTION_CONTAINS;
    int last_index = op == COLLECTION_LAST_INDEX_OF;
    int index_of = last_index || op == COLLECTION_INDEX_OF;
    int remove_match = op == COLLECTION_REMOVE;
    int remove_all = op == COLLECTION_REMOVE_ALL;
    int searching = contains || index_of || remove_match || remove_all;
    Expression *index = e->kind == INDEX ? e->right : removing || inserting || replacing ? e->arguments : NULL;
    Expression *input = adding ? e->arguments : replacement;
    if (inserting || replacing) {
        input = index->next;
    }

    Type output_type = reading ? type : method.result;
    const char *result = NULL;
    const char *present = NULL;
    if (output_type != VOID) {
        result = emit_c_format("meo_stored_result_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(output_type), result, index_of ? "-1" : "{0}");
        if (output_type == WEAK)
            emit_c_lowering_track_weak(ctx, result);
        else
            emit_c_track_storage(ctx->output, &ctx->temporary_id, result, output_type);
        if (e->weak_access && output_type != WEAK) {
            present = emit_c_format("meo_stored_present_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        }
    }

    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *list = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    const char *held = NULL;
    if (e->weak_access) {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, binding->class_type, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        emit_c_guard_weak(ctx, held);
        list = emit_c_format("meo_stored_list_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoEmbeddedList *%s;\n", list);
    }
    const char *operands = emit_c_lowering_cleanup_mark(ctx);
    const char *position = NULL;
    if (index) {
        Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, index, INTEGER));
        if (held)
            emit_c_revalidate_collection(ctx, list, "MeoEmbeddedList", held);
        position = emit_c_format("meo_position_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    size_t %s = meo_list_index(%s);\n", position, offset.code);
        if (replacement || replacing)
            fprintf(ctx->output, "    (void)meo_list_stored_at(%s, %s);\n", list, position);
        if (inserting)
            fprintf(ctx->output, "    if (%s > %s->count) meo_require_list(MEO_EMBED_BOUNDS);\n", position, list);
    }
    if (input) {
        Value staged = type == WEAK ?
                       emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, input, binding->class_type,
                                                                                         nested_list_child(binding->list_type)), WEAK}) :
                       emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(emit_c_lowering_expect(ctx, input, type), type, 1), type});
        if (type == WEAK)
            emit_c_lowering_track_weak(ctx, staged.code);
        else
            emit_c_track_storage(ctx->output, &ctx->temporary_id, staged.code, type);
        if (held)
            emit_c_revalidate_collection(ctx, list, "MeoEmbeddedList", held);
        if (type == WEAK && inserting)
            fprintf(ctx->output, "    meo_require_list(meo_list_insert_weak(%s, %s, &%s));\n", list, position, staged.code);
        else if (type == WEAK && adding)
            fprintf(ctx->output, "    meo_require_list(meo_list_add_weak(%s, &%s));\n", list, staged.code);
        else if (type == WEAK)
            fprintf(ctx->output, "    meo_require_list(meo_list_set_weak(%s, %s, &%s));\n", list, position, staged.code);
        else if (inserting)
            fprintf(ctx->output, "    meo_require_list(meo_list_insert_stored(%s, %s, &%s));\n", list, position, staged.code);
        else if (adding)
            fprintf(ctx->output, "    meo_require_list(meo_list_add_stored(%s, &%s));\n", list, staged.code);
        else
            fprintf(ctx->output, "    meo_list_set_stored(%s, %s, &%s);\n", list, position, staged.code);
        emit_c_clear_moved_storage(ctx->output, staged.code, type);
        if (held)
            fputs("    }\n", ctx->output);
    } else if (reading) {
        const char *slot = emit_c_format("*(%s *)meo_list_stored_at(%s, %s)", emit_c_type(type), list, position);
        if (type == WEAK)
            fprintf(ctx->output, "    %s = meo_weak_copy(meo_list_read_weak(%s, %s));\n", result, list, position);
        else if (emit_c_managed_value(type)) {
            Value copy = emit_c_lowering_read_storage(ctx, type, slot);
            fprintf(ctx->output, "    %s = %s;\n", result, emit_c_lowering_storage_code(copy, type, 1));
        } else
            fprintf(ctx->output, "    %s = %s;\n", result, slot);
        if (present)
            fprintf(ctx->output, "    %s = 1;\n", present);
    } else if (removing) {
        fprintf(ctx->output, "    meo_require_list(meo_list_remove(%s, %s));\n", list, position);
    } else if (joining) {
        Value separator = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, TEXT));
        if (held)
            emit_c_revalidate_collection(ctx, list, "MeoEmbeddedList", held);
        /* No storage is borrowed while evaluating the separator. Output
           ownership predates the borrow and survives its cleanup boundary. */
        Function *target = compiler_default_binding(EMBEDDED, e->token);
        if (!target) fail("missing string list operation '%s'", e->token.text);
        target->external_called = 1;
        emit_c_reference(ctx, target);
        ctx->features |= USE_STRING_LIST_VIEW;
        fprintf(ctx->output,
                "    {\n"
                "        MeoOwner meo_view_owner;\n"
                "        uint64_t meo_view = meo_string_list_begin(&meo_view_owner, %s);\n"
                "        MEO_SINK_CALL(&%s, %s(&meo_sink, meo_view, meo_string_span(%s)));\n"
                "        meo_cleanup_to(meo_view_owner.previous);\n"
                "    }\n", list, result, emit_c_function_name(target), separator.code);
        if (present)
            fprintf(ctx->output, "    %s = 1;\n    }\n", present);
    } else if (searching) {
        Value needle = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, type));
        if (held)
            emit_c_revalidate_collection(ctx, list, "MeoEmbeddedList", held);
        const char *offset = emit_c_format("meo_search_offset_%d", ++ctx->temporary_id);
        const char *i = last_index ? emit_c_format("meo_search_index_%d", ++ctx->temporary_id) : offset;
        const char *kept = NULL;
        if (remove_all) {
            kept = emit_c_format("meo_kept_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    size_t %s = 0;\n", kept);
        }
        fprintf(ctx->output, "    for (size_t %s = 0; %s < %s->count; ++%s) {\n", offset, offset, list, offset);
        if (last_index)
            fprintf(ctx->output, "    size_t %s = %s->count - 1 - %s;\n", i, list, offset);
        const char *slot = emit_c_format("((const %s *)%s->storage)[%s]", emit_c_type(type), list, i);
        Value item = emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){slot, type}), NULL);
        const char *matches = emit_c_value_equality(item, needle);
        if (remove_all) {
            fprintf(ctx->output, "    %s = meo_list_compact_slot(%s, %s, %s, %s);\n    }\n",
                    kept, list, i, kept, matches);
            fprintf(ctx->output, "    %s = meo_list_finish_compaction(%s, %s);\n", result, list, kept);
        } else {
            fprintf(ctx->output, "    if (%s) {\n", matches);
            if (remove_match)
                fprintf(ctx->output, "        meo_require_list(meo_list_remove(%s, %s));\n", list, i);
            fprintf(ctx->output, "        %s = %s;\n        break;\n    }\n    }\n",
                    result, index_of ? emit_c_format("(int64_t)%s", i) : "1");
        }
        if (present)
            fprintf(ctx->output, "    %s = 1;\n    }\n", present);
    } else {
        if (held)
            fprintf(ctx->output, "    %s = (MeoEmbeddedList *)meo_weak_target(%s);\n", list, held);
        fprintf(ctx->output, "    %s = meo_list_remove_expired(%s);\n", result, list);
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
        flow_invalidate_receiver();
    Value value = emit_c_unpack_storage((Value){result ? result : "(void)0", output_type}, present);
    value.owned = emit_c_managed_value(value.type);
    return value;
}
