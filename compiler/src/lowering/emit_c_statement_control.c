#include "../codegen/c/emit_c_debug.h"
#include "../codegen/c/emit_c_statement_internal.h"
#include "../codegen/c/emit_c_map.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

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

static LoopBoundary loop_target(EmitCContext *ctx, Statement *s,
                                const char *owner, LoopBoundary *parent) {
    LoopBoundary loop = {owner, ctx->active_exception_context, parent, 1, NULL,
                         s->loop_label, NULL};
    if (s->loop_label) {
        /* A finally body can be emitted more than once in the same function. */
        unsigned id = (unsigned)++ctx->temporary_id;
        loop.break_label = emit_c_format("meo_loop_end_%u", id);
        loop.continue_label = emit_c_format("meo_loop_next_%u", id);
    }
    return loop;
}

static void close_loop(FILE *output, const LoopBoundary *loop) {
    /* Named jumps have already unwound to the iteration mark. Continuing
       goes through the C loop increment, breaking still runs outer cleanup. */
    if (loop->continue_label) fprintf(output, "%s: ;\n", loop->continue_label);
    fputs("    }\n", output);
    if (loop->break_label) fprintf(output, "%s: ;\n", loop->break_label);
}

FlowRoutes emit_c_statement_while(EmitCContext *ctx, Function *function, Statement *s, LoopBoundary *loop_boundary) {
    Value condition;
    FlowPlan plan = flow_plan_control(s);
    fputs("    for (;;) {\n", ctx->output);
    emit_c_debug_loop_test(ctx);
    fprintf(ctx->output, "    meo_source_line = %d;\n", s->token.line);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    condition = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, BOOL));
    emit_c_lowering_cleanup_to(ctx, boundary);
    fprintf(ctx->output, "    if (!(%s)) break;\n", condition.code);
    LoopBoundary loop = loop_target(ctx, s, boundary, loop_boundary);
    flow_enter_region(plan.body);
    emit_c_lower_block(ctx, function, s->body, &loop);
    close_loop(ctx->output, &loop);
    return flow_finish_control(plan);
}

/* The collection registration survives continue. Each item is tracked
   before the next copy can fail. Enum metadata needs no registration. */
typedef struct {
    const char *outer;
    const char *step;
} IterationScope;

static void emit_iteration_item(EmitCContext *ctx, Token name, Type type, const char *source) {
    const char *slot = emit_c_name("meo_v_", name.text);
    if (type == WEAK || type == EMBEDDED) {
        fprintf(ctx->output, "    MeoWeakControl *%s = %s;\n", slot, source);
        emit_c_lowering_track_weak(ctx, slot);
        return;
    }
    Value copy = emit_c_lowering_read_storage(ctx, type, source);
    fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(type), slot, emit_c_lowering_storage_code(copy, type, 1));
    emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, type);
}

static void emit_list_item(EmitCContext *ctx, Statement *s, const char *list, const char *index) {
    Type type = s->iteration->items[0].type;
    const char *source;
    if (type == WEAK)
        source = emit_c_format("meo_weak_copy(meo_list_read_weak(%s, %s))", list, index);
    else if (type == EMBEDDED)
        source = emit_c_format("meo_weak_from_owner(%s->items[%s])", list, index);
    else
        source = emit_c_format("*(%s *)meo_list_stored_at(%s, %s)", emit_c_type(type), list, index);
    emit_iteration_item(ctx, s->token, type, source);
}

/* Sets and key-only loops read just the first member of the ordered entry. */
static void emit_map_items(EmitCContext *ctx, Statement *s, const char *list, const char *index) {
    const Iteration *iteration = s->iteration;
    const char *entry = emit_c_format("meo_iter_entry_%d", ++ctx->temporary_id);
    const char *entry_type = emit_c_map_entry_type(iteration->map);
    fprintf(ctx->output, "    %s *%s = (%s *)meo_map_ordered(%s)[%s];\n",
            entry_type, entry, entry_type, list, index);
    for (unsigned i = 0; i < iteration->count; ++i) {
        Token name = i ? s->iteration_value : s->token;
        locate(name);
        Type type = iteration->items[i].type;
        const char *source;
        if (type == WEAK)
            source = i ? emit_c_format("%s->value ? meo_weak_copy(%s->value->block) : NULL", entry, entry)
                       : emit_c_format("meo_weak_copy(%s->key)", entry);
        else if (type == EMBEDDED)
            source = emit_c_format("meo_weak_from_owner(%s->header.%s)", entry, i ? "owned" : "owned_key");
        else
            source = emit_c_format("%s->%s", entry, i ? "value" : "key");
        emit_iteration_item(ctx, name, type, source);
    }
}

static IterationScope begin_enum_iteration(EmitCContext *ctx, Statement *s) {
    StructType *type = s->iteration->enumeration;
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *index = emit_c_format("meo_enum_index_%d", ++ctx->temporary_id);
    const char *members = emit_c_symbol("meo_enum_members_", type->name);
    fputs("    {\n", ctx->output);
    fprintf(ctx->output, "    for (size_t %s = 0; %s < %s_count; ++%s) {\n",
            index, index, members, index);
    emit_iteration_item(ctx, s->token, type->type, emit_c_format("%s[%s].value", members, index));
    return (IterationScope){scope, scope};
}

static IterationScope begin_collection_iteration(EmitCContext *ctx, Statement *s) {
    const Iteration *iteration = s->iteration;
    MapType *map = iteration->map;
    const char *handle = emit_c_format("meo_iter_list_%d", ++ctx->temporary_id);
    const char *entry = emit_c_format("meo_iter_cleanup_%d", ++ctx->temporary_id);
    const char *list = emit_c_format("meo_iter_target_%d", ++ctx->temporary_id);
    const char *index = emit_c_format("meo_iter_index_%d", ++ctx->temporary_id);
    const char *next_index = emit_c_format("meo_iter_next_%d", ++ctx->temporary_id);
    fputs("    {\n", ctx->output);
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    Class *element = map ? NULL : iteration->items[0].referent;
    const char *initial = emit_c_lowering_acquire_weak(ctx, s->value, element, iteration->collection);
    fprintf(ctx->output, "    MeoWeakControl *%s = %s;\n", handle, initial);
    emit_c_lowering_cleanup_to(ctx, scope);
    fprintf(ctx->output, "    size_t %s = 0;\n    MeoOwner %s;\n    %s(&%s, &%s, &%s);\n",
            next_index, entry, map ? "meo_map_begin_iteration" : "meo_list_begin_iteration", entry, handle, next_index);
    const char *iteration_scope = emit_c_lowering_cleanup_mark(ctx);
    fputs("    for (;;) {\n", ctx->output);
    const char *collection = map ? "MeoValueMap" : "MeoEmbeddedList";
    fprintf(ctx->output, "    %s *%s = (%s *)meo_weak_target(%s);\n", collection, list, collection, handle);
    fprintf(ctx->output, "    if (!%s || %s >= %s->count) break;\n", list, next_index, list);
    fprintf(ctx->output, "    size_t %s = %s++;\n", index, next_index);
    if (map)
        emit_map_items(ctx, s, list, index);
    else
        emit_list_item(ctx, s, list, index);
    return (IterationScope){scope, iteration_scope};
}

FlowRoutes emit_c_statement_for(EmitCContext *ctx, Function *function, Statement *s, LoopBoundary *loop_boundary) {
    FlowPlan plan = flow_plan_control(s);
    if (!s->iteration) fatal_error("internal error: unresolved for-in source");
    Binding *outer = meo_context->locals;
    IterationScope scope = s->iteration->enumeration ? begin_enum_iteration(ctx, s)
                                                    : begin_collection_iteration(ctx, s);
    bind_iteration(s);
    flow_enter_region(plan.body);
    LoopBoundary loop = loop_target(ctx, s, scope.step, loop_boundary);
    emit_c_lower_block(ctx, function, s->body, &loop);
    flow_pop_locals(outer);
    if (!s->iteration->enumeration)
        emit_c_lowering_cleanup_to(ctx, scope.step);
    close_loop(ctx->output, &loop);
    emit_c_lowering_cleanup_to(ctx, scope.outer);
    fputs("    }\n", ctx->output);
    return flow_finish_control(plan);
}
