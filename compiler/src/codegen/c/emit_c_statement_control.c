#include "emit_c_statement_internal.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static void emit_iteration_value(EmitCContext *ctx, const char *slot, Type type, const char *source) {
    Value copy = emit_c_lowering_read_storage(ctx, type, source);
    fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(type), slot, emit_c_lowering_storage_code(copy, type, 1));
    emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, type);
}

FlowRoutes emit_c_statement_if(EmitCContext *ctx, Function *function, Statement *s, LoopBoundary *loop_boundary) {
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value condition = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, BOOL));
    emit_c_lowering_cleanup_to(ctx, boundary);
    FlowBranch branch = flow_begin_if(s->value);
    FlowRoutes no = FLOW_NEXT;
    fprintf(ctx->output, "    if (%s) {\n", condition.code);
    FlowRoutes yes = emit_c_lower_sequence(ctx, function, s->body, loop_boundary);
    flow_begin_else(&branch);
    if (s->alternative) {
        fputs("    } else {\n", ctx->output);
        no = emit_c_lower_sequence(ctx, function, s->alternative, loop_boundary);
    }
    fputs("    }\n", ctx->output);
    return flow_end_if(branch, yes, no);
}

FlowRoutes emit_c_statement_while(EmitCContext *ctx, Function *function, Statement *s, LoopBoundary *loop_boundary) {
    Value condition;
    FlowPlan plan = flow_plan_control(s);
    fputs("    for (;;) {\n", ctx->output);
    fprintf(ctx->output, "    vo_source_line = %d;\n", s->token.line);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    condition = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, BOOL));
    emit_c_lowering_cleanup_to(ctx, boundary);
    fprintf(ctx->output, "    if (!(%s)) break;\n", condition.code);
    LoopBoundary loop = {boundary, ctx->active_exception_context, loop_boundary, 1, NULL};
    flow_enter_region(plan.body);
    emit_c_lower_block(ctx, function, s->body, &loop);
    fputs("    }\n", ctx->output);
    return flow_finish_control(plan);
}

FlowRoutes emit_c_statement_for(EmitCContext *ctx, Function *function, Statement *s, LoopBoundary *loop_boundary) {
    const char *name = s->token.text;
    FlowPlan plan = flow_plan_control(s);
    StructType *enum_iteration = s->value->kind == VARIABLE &&
        !find_local(s->value->token.text) ? find_struct(s->value->token) : NULL;
    if (enum_iteration && enum_iteration->enum_type) {
        if (s->iteration_value.text || s->type != enum_iteration->type)
            fail("enum iteration requires one value binding of the same enum type");
        require_visible(s->value->token, enum_iteration->exported);
        const char *scope = emit_c_lowering_cleanup_mark(ctx);
        const char *index = emit_c_format("vo_enum_index_%d", ++ctx->temporary_id);
        const char *members = emit_c_symbol("vo_enum_members_", enum_iteration->name);
        const char *slot = emit_c_name("vo_v_", name);
        Binding *before_element = locals;
        fputs("    {\n", ctx->output);
        fprintf(ctx->output, "    for (size_t %s = 0; %s < %s_count; ++%s) {\n",
                index, index, members, index);
        fprintf(ctx->output, "    %s %s = %s[%s].value;\n",
                emit_c_type(enum_iteration->type), slot, members, index);
        bind_iteration(s);
        flow_enter_region(plan.body);
        LoopBoundary loop = {scope, ctx->active_exception_context, loop_boundary, 1, NULL};
        emit_c_lower_block(ctx, function, s->body, &loop);
        flow_pop_locals(before_element);
        fputs("    }\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, scope);
        fputs("    }\n", ctx->output);
        return flow_finish_control(plan);
    }
    Binding *source = object_binding(s->value);
    if (source->list_type == LIST_NATIVE_VIEW)
        fail("NativeView iteration is not supported");
    if (source->list_type == LIST_UTF8_DECODER)
        fail("Utf8Decoder iteration is not supported");
    if (tcp_type(source->list_type) || source->list_type == LIST_NATIVE_CALLBACK)
        fail("%s iteration is not supported", source->class_name.text);
    if (source->list_type == LIST_CHILD_PROCESS)
        fail("ChildProcess iteration is not supported");
    if (source->list_type == LIST_NATIVE_RESOURCE)
        fail("NativeResource iteration is not supported");
    if (source->list_type == LIST_NATIVE_BUFFER)
        fail("NativeBuffer iteration is not supported");
    MapType *map = source->list_type < 0 ? map_type(source->list_type) : NULL;
    int paired = s->iteration_value.text != NULL;
    if (paired && (!map || map->value == VOID))
        fail("key/value for-in requires a map");
    if (paired) {
        if (map->value == WEAK || map->value == EMBEDDED ?
            s->iteration_type || s->iteration_collection != map->value_collection ||
            reference_class(s->iteration_class, s->iteration_collection) != map->referent :
            s->iteration_type != map->value)
            fail("for-in value binding must match the map value type");
    }
    if ((map ? map->key_collection : nested_list_child(source->list_type)) != s->list_type)
        fail("%s", map ? "for-in binding must match the map key type" :
             "for-in binding must match the list element type");
    Class *element = s->type ? NULL : reference_class(s->class_name, s->list_type);
    if (map ? (map->key == WEAK || map->key == EMBEDDED ?
               s->type || element != map->key_referent : s->type != map->key) :
        s->type ? source->list_type != value_list_type(s->type) :
        (source->list_type != LIST_WEAK && source->list_type != LIST_EMBED && !s->list_type) ||
        source->class_type != element)
        fail("%s", map ? "for-in binding must match the map key type" :
             "for-in binding must match the list element type");

    const char *handle = emit_c_format("vo_iter_list_%d", ++ctx->temporary_id);
    const char *entry = emit_c_format("vo_iter_cleanup_%d", ++ctx->temporary_id);
    const char *list = emit_c_format("vo_iter_target_%d", ++ctx->temporary_id);
    const char *index = emit_c_format("vo_iter_index_%d", ++ctx->temporary_id);
    const char *next_index = emit_c_format("vo_iter_next_%d", ++ctx->temporary_id);
    const char *slot = emit_c_name("vo_v_", name);
    fputs("    {\n", ctx->output);
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *initial = emit_c_lowering_acquire_weak(ctx, s->value, map ? NULL : element, source->list_type);
    fprintf(ctx->output, "    VoWeakControl *%s = %s;\n", handle, initial);
    emit_c_lowering_cleanup_to(ctx, scope);
    fprintf(ctx->output, "    size_t %s = 0;\n    VoOwner %s;\n    %s(&%s, &%s, &%s);\n",
            next_index, entry, map ? "vo_map_begin_iteration" : "vo_list_begin_iteration", entry, handle, next_index);
    const char *iteration_scope = emit_c_lowering_cleanup_mark(ctx);
    fputs("    for (;;) {\n", ctx->output);
    const char *collection = map ? "VoValueMap" : "VoEmbeddedList";
    fprintf(ctx->output, "    %s *%s = (%s *)vo_weak_target(%s);\n", collection, list, collection, handle);
    fprintf(ctx->output, "    if (!%s || %s >= %s->count) break;\n", list, next_index, list);
    fprintf(ctx->output, "    size_t %s = %s++;\n", index, next_index);
    Binding *before_element = locals;
    const char *map_entry = NULL;
    if (map) {
        map_entry = emit_c_format("vo_iter_entry_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s *%s = (%s *)vo_map_ordered(%s)[%s];\n",
                emit_c_map_entry_type(map), map_entry, emit_c_map_entry_type(map), list, index);
    }
    if (s->type) {
        const char *item = map ? emit_c_format("%s->key", map_entry) :
                                 emit_c_format("*(%s *)vo_list_stored_at(%s, %s)", emit_c_type(s->type), list, index);
        emit_iteration_value(ctx, slot, s->type, item);
    } else {
        if (map && map->key == WEAK)
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s->key);\n", slot, map_entry);
        else if (map && map->key == EMBEDDED)
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_from_owner(%s->header.owned_key);\n",
                    slot, map_entry);
        else if (weak_list(source->list_type))
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(vo_list_read_weak(%s, %s));\n",
                    slot, list, index);
        else
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_from_owner(%s->items[%s]);\n", slot, list, index);
        emit_c_lowering_track_weak(ctx, slot);
    }
    bind_iteration(s);
    if (paired) {
        const char *value_slot = emit_c_name("vo_v_", s->iteration_value.text);
        locate(s->iteration_value);
        if (map->value == WEAK || map->value == EMBEDDED) {
            if (map->value == WEAK)
                fprintf(ctx->output, "    VoWeakControl *%s = %s->value ? vo_weak_copy(%s->value->block) : NULL;\n",
                        value_slot, map_entry, map_entry);
            else
                fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_from_owner(%s->header.owned);\n",
                        value_slot, map_entry);
            emit_c_lowering_track_weak(ctx, value_slot);
        } else {
            emit_iteration_value(ctx, value_slot, map->value, emit_c_format("%s->value", map_entry));
        }
    }
    flow_enter_region(plan.body);
    LoopBoundary loop = {iteration_scope, ctx->active_exception_context, loop_boundary, 1, NULL};
    emit_c_lower_block(ctx, function, s->body, &loop);
    flow_pop_locals(before_element);
    emit_c_lowering_cleanup_to(ctx, iteration_scope);
    fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, scope);
    fputs("    }\n", ctx->output);
    return flow_finish_control(plan);
}

