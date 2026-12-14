#include "emit_c_statements.h"
#include "emit_c_assignment.h"
#include "emit_c_exceptions.h"
#include "emit_c_builtin.h"
#include "emit_c_callable.h"
#include "emit_c_closure.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_strings.h"
#include "emit_c_switch.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static const char *take_return_storage(const char *slot, Type type) {
    if (type == TEXT)
        return emit_c_format("vo_string_take(&%s)", slot);
    if (type == NULL_TEXT)
        return emit_c_format("(%s){(%s).present, vo_string_take(&(%s).value)}",
                      emit_c_type(type), slot, slot);
    if (emit_c_managed_struct(type))
        return emit_c_format("%s(&%s)", emit_c_struct_helper(type, "vo_struct_take_"), slot);
    return slot;
}

static void emit_iteration_value(EmitCContext *ctx, const char *slot, Type type, const char *source) {
    Value copy = emit_c_lowering_read_storage(ctx, type, source);
    fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(type), slot, emit_c_lowering_storage_code(copy, type, 1));
    emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, type);
}

typedef struct SmartState {
    Binding *binding;
    Class *before, *then_type;
    struct SmartState *next;
} SmartState;

static SmartState *save_smart_states(Expression *condition) {
    SmartState *states = NULL;
    Binding *tested = condition->kind == TYPE_TEST && condition->left->kind == VARIABLE ?
                      find_local(condition->left->token.text) : NULL;
    for (Binding *binding = locals; binding; binding = binding->next) {
        if (binding->type != WEAK || binding->list_type ||
            (!binding->smart_class && binding != tested))
            continue;
        SmartState *state = allocate(sizeof(*state));
        *state = (SmartState){binding, binding->smart_class, NULL, states};
        states = state;
    }
    return states;
}

static void invalidate_assigned_smart_types(Statement *statement) {
    for (; statement; statement = statement->next) {
        if (statement->kind == ASSIGN && statement->destination->kind == VARIABLE) {
            Binding *binding = find_local(statement->destination->token.text);
            if (binding)
                binding->smart_class = NULL;
        }
        invalidate_assigned_smart_types(statement->body);
        invalidate_assigned_smart_types(statement->alternative);
        invalidate_assigned_smart_types(statement->finally_body);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            invalidate_assigned_smart_types(arm->body);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            invalidate_assigned_smart_types(clause->body);
    }
}

static void promote_type_test(Expression *condition) {
    if (condition->kind != TYPE_TEST || condition->left->kind != VARIABLE)
        return;
    Binding *binding = find_local(condition->left->token.text);
    if (!binding || binding->type != WEAK || binding->list_type || !binding->class_type)
        return;
    Class *tested = require_class(condition->token);
    Class *current = binding->smart_class ? binding->smart_class : binding->class_type;
    if (!is_subclass(current, tested) &&
        !(tested->interface_type && implements_interface(current, tested)))
        binding->smart_class = tested;
}

int emit_c_lower_block(EmitCContext *ctx, Function *function, Statement *body, LoopBoundary *loop_boundary) {
    int returned = 0;
    int is_main = emit_c_is_entry(function);
    Binding *outer = locals;
    const char *block_scope = emit_c_lowering_cleanup_mark(ctx);
    for (Statement *s = body; s; s = s->next) {
        const char *name = s->token.text;
        locate(s->token);
        StatementKind kind = s->kind;
        if (kind == OBSERVE && !s->list_type && s->class_name.generic_type) {
            StructType *signature = find_struct(s->class_name);
            if (signature && signature->callable_type) {
                kind = DECLARE;
                s->type = signature->type;
            }
        }
        switch (kind) {
        case SUPER:
            fail("super(...) must be the first statement of a derived constructor");
            break;
        case BLOCK: {
            int block_returns;
            fputs("    {\n", ctx->output);
            block_returns = emit_c_lower_block(ctx, function, s->body, loop_boundary);
            returned = returned || block_returns;
            fputs("    }\n", ctx->output);
            break;
        }
        case IF: {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            Value condition = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, BOOL));
            emit_c_lowering_cleanup_to(ctx, boundary);
            SmartState *states = save_smart_states(s->value);
            int entry_live = ctx->this_live;
            int then_returns, else_returns = 0;
            fprintf(ctx->output, "    if (%s) {\n", condition.code);
            promote_type_test(s->value);
            then_returns = emit_c_lower_block(ctx, function, s->body, loop_boundary);
            for (SmartState *state = states; state; state = state->next) {
                state->then_type = state->binding->smart_class;
                state->binding->smart_class = state->before;
            }
            int then_live = ctx->this_live;
            ctx->this_live = entry_live;
            if (s->alternative) {
                fputs("    } else {\n", ctx->output);
                else_returns = emit_c_lower_block(ctx, function, s->alternative, loop_boundary);
            }
            for (SmartState *state = states; state; state = state->next)
                state->binding->smart_class =
                    state->before && state->then_type && state->binding->smart_class ?
                    state->before : NULL;
            if (!then_returns && !else_returns)
                ctx->this_live = then_live && ctx->this_live;
            else if (else_returns)
                ctx->this_live = then_live;
            fputs("    }\n", ctx->output);
            returned = returned || (then_returns && else_returns);
            break;
        }
        case SWITCH: {
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
                invalidate_assigned_smart_types(arm->body);
            const char *scope = emit_c_lowering_cleanup_mark(ctx);
            SwitchSubject subject = emit_c_switch_subject(ctx, s->value);
            StructType *enumeration = subject.is_object ? NULL : struct_for_type(subject.value.type);
            if (enumeration && !enumeration->enum_type)
                enumeration = NULL;
            StructType *structure = subject.is_object ? NULL : struct_for_type(subject.value.type);
            if (structure && structure->enum_type)
                structure = NULL;
            emit_c_validate_switch_patterns(s->switch_arms, subject, enumeration, structure, 0);
            size_t count = 0;
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
                count++;
            SwitchPlan *plans = emit_c_prepare_switch(ctx, s->switch_arms, subject, enumeration, structure);
            const char *label = emit_c_format("vo_switch_end_%u", (unsigned)++ctx->temporary_id);
            LoopBoundary switch_boundary = {
                scope, ctx->active_exception_context, loop_boundary, 0, label
            };
            int opened = 0;
            int all_return = count != 0;
            Binding *switch_locals = locals;
            for (size_t i = 0; i < count; ++i) {
                SwitchArm *arm = plans[i].arm;
                if (arm->pattern->kind == SWITCH_DEFAULT) {
                    fputs(opened ? "    else {\n" : "    {\n", ctx->output);
                } else {
                    fprintf(ctx->output, opened ? "    else if (%s) {\n" : "    if (%s) {\n",
                            plans[i].condition);
                }
                opened = 1;
                const char *arm_scope = emit_c_lowering_cleanup_mark(ctx);
                Binding *arm_locals = locals;
                emit_c_switch_bindings(ctx, &plans[i], subject);
                int arm_returns = emit_c_lower_block(ctx, function, arm->body, &switch_boundary);
                all_return = all_return && arm_returns;
                emit_c_lowering_cleanup_to(ctx, arm_scope);
                locals = arm_locals;
                fputs("    }\n", ctx->output);
            }
            locals = switch_locals;
            fprintf(ctx->output, "%s: ;\n", label);
            emit_c_lowering_cleanup_to(ctx, scope);
            ctx->this_live = 0;
            returned = returned || ((emit_c_has_default_pattern(s->switch_arms) || enumeration) &&
                                    all_return);
            break;
        }
        case WHILE: {
            Value condition;
            invalidate_assigned_smart_types(s->body);
            /* A later iteration can arrive after an invalidating operation in the body. */
            ctx->this_live = 0;
            fputs("    for (;;) {\n", ctx->output);
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            condition = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, BOOL));
            emit_c_lowering_cleanup_to(ctx, boundary);
            fprintf(ctx->output, "    if (!(%s)) break;\n", condition.code);
            LoopBoundary loop = {boundary, ctx->active_exception_context, loop_boundary, 1, NULL};
            emit_c_lower_block(ctx, function, s->body, &loop);
            fputs("    }\n", ctx->output);
            break;
        }
        case FOR_IN: {
            invalidate_assigned_smart_types(s->body);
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
                bind(name, enum_iteration->type);
                ctx->this_live = 0;
                LoopBoundary loop = {scope, ctx->active_exception_context, loop_boundary, 1, NULL};
                emit_c_lower_block(ctx, function, s->body, &loop);
                locals = before_element;
                fputs("    }\n", ctx->output);
                emit_c_lowering_cleanup_to(ctx, scope);
                fputs("    }\n", ctx->output);
                break;
            }
            Binding *source = object_binding(s->value);
            if (source->list_type == LIST_UTF8_DECODER)
                fail("Utf8Decoder iteration is not supported");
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
                    s->iteration_type || require_class(s->iteration_class) != map->referent :
                    s->iteration_type != map->value)
                    fail("for-in value binding must match the map value type");
            }
            Class *element = s->type ? NULL : require_class(s->class_name);
            if (map ? (map->key == WEAK || map->key == EMBEDDED ?
                       s->type || element != map->key_referent : s->type != map->key) :
                s->type ? source->list_type != value_list_type(s->type) :
                (source->list_type != LIST_WEAK && source->list_type != LIST_EMBED) ||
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
                else if (source->list_type == LIST_WEAK)
                    fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(vo_list_read_weak(%s, %s));\n",
                            slot, list, index);
                else
                    fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_from_owner(%s->items[%s]);\n", slot, list, index);
                emit_c_lowering_track_weak(ctx, slot);
            }
            bind(name, s->type ? s->type : WEAK);
            locals->class_type = element;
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
                    bind(s->iteration_value.text, WEAK);
                    locals->class_type = map->referent;
                } else {
                    emit_iteration_value(ctx, value_slot, map->value, emit_c_format("%s->value", map_entry));
                    bind(s->iteration_value.text, map->value);
                }
            }
            ctx->this_live = 0;
            LoopBoundary loop = {iteration_scope, ctx->active_exception_context, loop_boundary, 1, NULL};
            emit_c_lower_block(ctx, function, s->body, &loop);
            locals = before_element;
            emit_c_lowering_cleanup_to(ctx, iteration_scope);
            fputs("    }\n", ctx->output);
            emit_c_lowering_cleanup_to(ctx, scope);
            fputs("    }\n", ctx->output);
            break;
        }
        case BREAK:
        case CONTINUE:
            if (ctx->finally_depth)
                fail("break and continue cannot exit a finally block");
            {
                const LoopBoundary *target = loop_boundary;
                if (s->kind == CONTINUE)
                    while (target && !target->is_loop)
                        target = target->parent;
                if (!target)
                    fail("'%s' requires an enclosing %s", name,
                         s->kind == CONTINUE ? "loop" : "loop or switch");
                emit_c_exception_unwind_until(ctx, target->exception_context, NULL, VOID);
                emit_c_lowering_cleanup_to(ctx, target->owner);
                if (s->kind == BREAK && !target->is_loop) {
                    fprintf(ctx->output, "    goto %s;\n", target->break_label);
                    break;
                }
            }
            fprintf(ctx->output, "    %s;\n", name);
            break;
        case TRY:
            invalidate_assigned_smart_types(s->body);
            invalidate_assigned_smart_types(s->finally_body);
            for (CatchClause *clause = s->catches; clause; clause = clause->next)
                invalidate_assigned_smart_types(clause->body);
            returned = returned || emit_c_lower_try(ctx, function, s, loop_boundary);
            break;
        case THROW: {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            Value value = emit_c_lowering_lower(ctx, s->value, INVALID);
            StructType *exception = struct_for_type(value.type);
            if (!exception || !exception->exception_type)
                fail("throw requires an exception value");
            fprintf(ctx->output, "    %s(%s, %s, %d);\n",
                    emit_c_symbol("vo_throw_", exception->name),
                    emit_c_lowering_storage_code(value, exception->type, 1),
                    emit_c_quoted_source_path(s->token.path), s->token.line);
            emit_c_lowering_cleanup_to(ctx, boundary);
            returned = 1;
            ctx->this_live = 0;
            break;
        }
        case RETHROW:
            if (!ctx->catch_depth)
                fail("rethrow is only permitted inside a catch clause");
            fputs("    vo_exception_rethrow();\n", ctx->output);
            returned = 1;
            ctx->this_live = 0;
            break;
        case OWN: {
            StructType *owned_type = struct_for_type(s->type);
            if (owned_type && owned_type->callable_type) {
                if (!s->value || s->value->kind != LAMBDA)
                    fail("strong callable local '%s' requires a closure literal", name);
                emit_c_lower_lambda(ctx, s->value, s->type, name, NULL, NULL);
                bind(name, s->type);
                locals->closure_owner = 1;
                break;
            }
            if (s->list_type == LIST_UTF8_DECODER) {
                if (s->list_constructor != LIST_UTF8_DECODER ||
                    token_module(s->constructor) != token_module(s->class_name) || s->value->arguments)
                    fail("Utf8Decoder constructor expects no arguments");
                const char *owner = emit_c_name("vo_owner_", name);
                fprintf(ctx->output, "    VoOwner %s;\n    VoUtf8Decoder *%s = vo_utf8_decoder_new(&%s);\n",
                        owner, emit_c_name("vo_v_", name), owner);
                bind(name, OBJECT);
                locals->list_type = LIST_UTF8_DECODER;
                locals->class_name = s->class_name;
                break;
            }
            if (s->list_type == LIST_CHILD_PROCESS) {
                Expression *executable = s->value->arguments;
                Expression *arguments = executable ? executable->next : NULL;
                if (s->list_constructor != LIST_CHILD_PROCESS ||
                    token_module(s->constructor) != token_module(s->class_name) ||
                    !executable || !arguments || arguments->next ||
                    executable->argument_label || arguments->argument_label)
                    fail("ChildProcess constructor expects an executable and a local List<string>");
                Binding *list = arguments->kind == VARIABLE ? find_local(arguments->token.text) : NULL;
                if (!list || (list->type != OBJECT && list->type != WEAK) ||
                    list->list_type != value_list_type(TEXT))
                    fail("ChildProcess constructor requires a local List<string>");
                const char *boundary = emit_c_lowering_cleanup_mark(ctx);
                Value command = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, executable, TEXT));
                const char *owner = emit_c_name("vo_owner_", name);
                const char *child = emit_c_name("vo_v_", name);
                const char *result = emit_c_format("vo_child_result_%d", ++ctx->temporary_id);
                fprintf(ctx->output, "    VoOwner %s;\n    VoChildProcess *%s = vo_child_new(&%s);\n",
                        owner, child, owner);
                const char *list_code = emit_c_name("vo_v_", list->name);
                if (list->type == WEAK)
                    list_code = emit_c_format("(VoEmbeddedList *)vo_weak_target(%s)", list_code);
                fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_start(%s, %s, %s);\n",
                        result, child, command.code, list_code);
                emit_c_builtin_process_error(ctx, s->token, token_module(s->class_name), result);
                fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", owner);
                emit_c_lowering_cleanup_to(ctx, boundary);
                fprintf(ctx->output, "    vo_track_owner(&%s, (VoObject *)%s);\n", owner, child);
                bind(name, OBJECT);
                locals->list_type = LIST_CHILD_PROCESS;
                locals->class_name = s->class_name;
                ctx->this_live = 0;
                break;
            }
            if (s->list_type == LIST_NATIVE_RESOURCE) {
                Expression *factory = s->value->arguments;
                Expression *release = factory ? factory->next : NULL;
                if (s->list_constructor != LIST_NATIVE_RESOURCE || !factory || !release ||
                    release->next || factory->argument_label || release->argument_label)
                    fail("NativeResource constructor expects a factory call and release function");
                if (factory->kind != CALL || factory->weak_access || factory->type_arguments ||
                    !factory->left || factory->left->kind != VARIABLE ||
                    find_local(factory->left->token.text))
                    fail("NativeResource requires a direct external factory call");
                Function *opener = find_function_call(factory);
                if (!opener || !opener->external || opener->external_result != NATIVE_PTR)
                    fail("NativeResource requires a direct external factory call returning NativePtr");
                if (!factory->unsafe_context)
                    fail("call to external function '%s' requires an unsafe block", opener->name.text);
                for (Expression *argument = factory->arguments; argument; argument = argument->next)
                    if (argument->argument_label && !find_local(argument->argument_label))
                        fail("external function '%s' does not accept named arguments", opener->name.text);
                if (release->kind != VARIABLE || find_local(release->token.text))
                    fail("NativeResource requires an external release function");
                Function *closer = find_function(release->token);
                if (!closer || !closer->external || closer->external_result != VOID ||
                    !closer->parameters || closer->parameters->type != NATIVE_PTR ||
                    closer->parameters->next)
                    fail("NativeResource release function must have signature void (NativePtr)");
                require_visible(release->token, closer->exported);
                opener->external_called = 1;
                closer->external_called = 1;
                const char *owner = emit_c_name("vo_owner_", name);
                const char *resource = emit_c_name("vo_v_", name);
                fprintf(ctx->output, "    VoOwner %s;\n    VoNativeResource *%s = vo_native_resource_new(&%s, %s);\n",
                        owner, resource, owner, emit_c_function_name(closer));
                const char *boundary = emit_c_lowering_cleanup_mark(ctx);
                const char *arguments = emit_c_lowering_arguments(ctx, factory->arguments, opener, "");
                fprintf(ctx->output, "    %s->handle = %s(%s);\n", resource, emit_c_function_name(opener), arguments);
                emit_c_lowering_cleanup_to(ctx, boundary);
                bind(name, OBJECT);
                locals->list_type = LIST_NATIVE_RESOURCE;
                ctx->this_live = 0;
                break;
            }
            Class *class_type = reference_class(s->class_name, s->list_type);
            const char *type_name;
            const char *owner_name;
            if (!s->list_type)
                require_concrete(class_type);
            if (s->list_constructor != s->list_type ||
                reference_class(s->constructor, s->list_constructor) != class_type)
                fail("constructor must match %s '%s'", s->list_type ? "list type" : "class",
                     emit_c_lowering_reference_type_name(class_type, s->list_type));
            type_name = class_type ? emit_c_symbol("vo_class_", class_type->name) : NULL;
            owner_name = emit_c_name("vo_owner_", name);
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            const char *arguments;
            if (s->list_type == LIST_NATIVE_BUFFER) {
                Expression *size = s->value->arguments;
                if (!size || size->next || size->argument_label)
                    fail("NativeBuffer constructor expects one positional size");
                arguments = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, size, INTEGER)).code;
            } else {
                arguments = emit_c_lowering_constructor_arguments(ctx, class_type, s->list_type, s->value->arguments);
            }
            bind(name, OBJECT);
            locals->class_type = class_type;
            locals->list_type = s->list_type;
            fprintf(ctx->output, "    VoOwner %s;\n", owner_name);
            if (s->list_type == LIST_NATIVE_BUFFER)
                fprintf(ctx->output, "    VoNativeBuffer *%s = vo_native_buffer_new(&%s, %s);\n",
                        emit_c_name("vo_v_", name), owner_name, arguments);
            else if (s->list_type < 0)
                fprintf(ctx->output, "    VoValueMap *%s = vo_map_new_owner(&%s, &vo_map_type_%d);\n",
                        emit_c_name("vo_v_", name), owner_name, -s->list_type);
            else if (s->list_type >= LIST_WEAK)
                fprintf(ctx->output, "    VoEmbeddedList *%s = vo_list_new_stored(&%s, %s);\n",
                        emit_c_name("vo_v_", name), owner_name, emit_c_lowering_list_storage_arguments(s->list_type));
            else
                fprintf(ctx->output, "    %s *%s = %s(&%s, &%s_type);\n",
                        s->list_type ? "VoEmbeddedList" : type_name, emit_c_name("vo_v_", name),
                        s->list_type ? "vo_list_new_owner" : "vo_new_owner", owner_name, type_name);
            if (!s->list_type)
                emit_c_lowering_class_field_defaults(ctx, class_type, emit_c_name("vo_v_", name));
            if (!s->list_type && class_type->constructor)
                emit_c_lowering_call_constructor(ctx, class_type, emit_c_name("vo_v_", name), arguments);
            if (!s->list_type && class_type->constructor)
                ctx->this_live = 0;
            fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", owner_name);
            emit_c_lowering_cleanup_to(ctx, boundary);
            fprintf(ctx->output, "    vo_track_owner(&%s, (VoObject *)%s);\n", owner_name, emit_c_name("vo_v_", name));
            break;
        }
        case OBSERVE: {
            Class *class_type = reference_class(s->class_name, s->list_type);
            const char *slot = emit_c_name("vo_v_", name);
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            const char *initial = emit_c_lowering_acquire_weak(ctx, s->value, class_type, s->list_type);
            bind(name, WEAK);
            locals->class_type = class_type;
            locals->list_type = s->list_type;
            fprintf(ctx->output, "    VoWeakControl *%s = %s;\n", slot, initial);
            emit_c_lowering_cleanup_to(ctx, boundary);
            emit_c_lowering_track_weak(ctx, slot);
            break;
        }
        case DECLARE: {
            const char *slot = emit_c_name("vo_v_", name);
            int owns_storage = emit_c_managed_value(s->type);
            StructType *declared_type = struct_for_type(base_value_type(s->type));
            if (declared_type && declared_type->exception_type)
                fail("exception values can only be bound in a catch clause");
            if (s->value && s->value->kind == LAMBDA &&
                (!declared_type || !declared_type->callable_type))
                fail("closure literal requires a callable type");
            if (s->value && s->value->kind == LAMBDA)
                fail("capturing closure local '%s' must be declared with s_ ownership", name);
            if (s->type == VOID)
                fail("variable '%s' cannot have type void", name);
            if (owns_storage) {
                const char *initial = emit_c_value_default(s->type);
                fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(s->type), slot,
                        initial ? initial : "{0}");
                emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, s->type);
            }
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            if (owns_storage) {
                if (s->value) {
                    Value value = emit_c_lowering_expect(ctx, s->value, s->type);
                    fprintf(ctx->output, "    %s = %s;\n", slot, emit_c_lowering_storage_code(value, s->type, 1));
                }
            } else {
                const char *initial = has_nullable_storage(s->type) || struct_for_type(s->type) ? "{0}" : "0";
                const char *default_value = emit_c_value_default(s->type);
                if (default_value)
                    initial = default_value;
                if (s->value)
                    initial = emit_c_lowering_storage_code(emit_c_lowering_expect(ctx, s->value, s->type), s->type, 1);
                fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(s->type), slot, initial);
            }
            emit_c_lowering_cleanup_to(ctx, boundary);
            bind(name, s->type);
            break;
        }
        case ASSIGN:
            emit_c_assignment(ctx, s);
            if (s->destination->kind == VARIABLE) {
                Binding *assigned = find_local(s->destination->token.text);
                if (assigned)
                    assigned->smart_class = NULL;
            }
            break;
        case RETURN:
            if (ctx->finally_depth)
                fail("return is not permitted inside a finally block");
            if (s->value && s->value->kind == LAMBDA)
                fail("capturing closures cannot be returned");
            if (s->value && s->value->kind == VARIABLE) {
                Binding *returned = find_local(s->value->token.text);
                if (returned && returned->closure_owner)
                    fail("capturing closure owner '%s' cannot be returned", returned->name);
            }
            if (function->type == VOID && !s->value) {
                emit_c_exception_unwind_until(ctx, NULL, NULL, VOID);
                fputs("    vo_exception_frame_pop(&vo_function_exception);\n", ctx->output);
                emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
                fputs(is_main ? emit_c_entry_return() : "    return;\n", ctx->output);
            } else if (function->type == WEAK && s->value) {
                const char *boundary = emit_c_lowering_cleanup_mark(ctx);
                const char *value = emit_c_lowering_acquire_weak(ctx, s->value, function->result_class, LIST_NONE);
                fprintf(ctx->output, "    vo_weak_replace(&vo_return_weak, %s);\n", value);
                emit_c_lowering_cleanup_to(ctx, boundary);
                emit_c_exception_unwind_until(ctx, NULL, NULL, VOID);
                const char *returned_weak = emit_c_format("vo_return_value_%d", ++ctx->temporary_id);
                fprintf(ctx->output, "    vo_exception_frame_pop(&vo_function_exception);\n"
                                "    VoWeakControl *%s = vo_return_weak;\n"
                                "    vo_return_weak = NULL;\n", returned_weak);
                emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
                fprintf(ctx->output, "    return %s;\n", returned_weak);
            } else if (function->type != VOID && s->value) {
                const char *boundary = emit_c_lowering_cleanup_mark(ctx);
                Value value = emit_c_lowering_expect(ctx, s->value, function->type);
                value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(value, function->type, 1), function->type});
                emit_c_lowering_cleanup_to(ctx, boundary);
                emit_c_exception_unwind_until(ctx, NULL, emit_c_managed_value(function->type) ? value.code : NULL,
                                            function->type);
                fputs("    vo_exception_frame_pop(&vo_function_exception);\n", ctx->output);
                emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
                fprintf(ctx->output, "    return %s;\n", take_return_storage(value.code, function->type));
            } else {
                fail("return does not match %s", type_name(function->type));
            }
            returned = 1;
            break;
        case INVOKE: {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            if (s->value->kind == METHOD) {
                emit_c_lowering_lower(ctx, s->value, VOID);
                emit_c_lowering_cleanup_to(ctx, boundary);
                break;
            }
            if (s->value->kind != CALL)
                fail("expected an assignment or function call");
            if (!s->value->token.qualified && equal(s->value->token.text, "print")) {
                Expression *argument = s->value->arguments;
                if (!argument || argument->next)
                    fail("print requires one argument");
                emit_c_lowering_print_expression(ctx, argument);
                fputs("    vo_write(\"\\n\");\n", ctx->output);
            } else {
                Value value = emit_c_lowering_lower(ctx, s->value, INVALID);
                fprintf(ctx->output, "    %s;\n", value.code);
            }
            emit_c_lowering_cleanup_to(ctx, boundary);
            break;
        }
        }
        fputs("#ifdef VO4_RUNTIME_VALIDATE\n"
              "    vo_validate_runtime(1);\n"
              "#endif\n", ctx->output);
    }
    if (!returned)
        emit_c_lowering_cleanup_to(ctx, block_scope);
    locals = outer;
    return returned;
}

int emit_c_lower_statements(EmitCContext *ctx, Function *function, Statement *body) {
    return emit_c_lower_block(ctx, function, body, NULL);
}
