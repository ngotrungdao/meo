#include "../../debug/source_stamp.h"
#include "emit_c_debug.h"
#include "../../debug/task_layout.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_dispatch.h"
#include "emit_c_types.h"
#include "../../debug/debug_map.h"
#include "../../standard_packages.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t statement_id;
    uint32_t begin_line;
} MeoDebugCopiedStatement;

typedef struct EmitCDebug EmitCDebug;
struct EmitCDebug {
    MeoDebugMap *map;
    struct DebugTaskType *task_types, *task_tail;
    size_t task_type_count, task_edge_count;
    char *generated_path;
    SourceFile **source_files;
    uint32_t *source_ids;
    size_t source_count, source_capacity, source_id_capacity;
    Function **functions;
    uint32_t *function_ids;
    size_t function_count, function_capacity, function_id_capacity;
    uint32_t current_function_id;
    int in_function;
    uint32_t *statement_stack;
    size_t statement_depth, statement_capacity;
    const void **binding_ids;
    size_t binding_count, binding_capacity;
    char *active_user_path;
    uint64_t active_user_line;
    MeoDebugCopiedStatement *copied;
    size_t copied_depth, copied_capacity;
    uint64_t generated_line;
    int generated_line_initialized;
};

static void emit_c_debug_cleanup(void *data) {
    EmitCDebug *debug = data;
    if (!debug)
        return;
    meo_debug_map_destroy(debug->map);
    free(debug->generated_path);
    free(debug->source_files);
    free(debug->source_ids);
    free(debug->functions);
    free(debug->function_ids);
    free(debug->statement_stack);
    free(debug->binding_ids);
    free(debug->active_user_path);
    free(debug->copied);
    free(debug);
}

static int reserve_items(void **items, size_t *capacity, size_t desired, size_t item_size) {
    if (desired <= *capacity)
        return 1;
    size_t next = *capacity ? *capacity : 8;
    while (next < desired) {
        if (next > SIZE_MAX / 2)
            return 0;
        next *= 2;
    }
    if (next > SIZE_MAX / item_size)
        return 0;
    void *grown = realloc(*items, next * item_size);
    if (!grown)
        return 0;
    *items = grown;
    *capacity = next;
    return 1;
}

static uint32_t debug_source_id(EmitCDebug *debug, SourceFile *file, const char *path) {
    for (size_t i = 0; i < debug->source_count; ++i)
        if ((file && debug->source_files[i] == file) ||
            (!file && path && debug->source_files[i] &&
             debug->source_files[i]->path && !strcmp(debug->source_files[i]->path, path)))
            return debug->source_ids[i];
    if (path)
        for (size_t i = 0; i < debug->source_count; ++i)
            if (debug->source_files[i] && debug->source_files[i]->path &&
                !strcmp(debug->source_files[i]->path, path))
                return debug->source_ids[i];
    return MEO_DEBUG_MAP_NO_ID;
}

static const char *debug_display_name(Function *function) {
    if (function->owner)
        return emit_c_format("%s.%s", function->owner->name.text, function->name.text);
    if (function->struct_owner)
        return emit_c_format("%s.%s", function->struct_owner->name.text, function->name.text);
    if (function->task_body)
        return emit_c_format("%s", function->isolate_body ? "<isolate>" : "<async>");
    if (function->closure_invoke)
        return emit_c_format("<lambda>");
    return function->name.text;
}

static const char *debug_qualified_name(Function *function) {
    const char *display = debug_display_name(function);
    Module *module = token_module(function->name);
    return module && module->name && *module->name
        ? emit_c_format("%s.%s", module->name, display) : display;
}

static uint32_t debug_function_id(EmitCContext *ctx, Function *function) {
    EmitCDebug *debug = ctx->debug;
    for (size_t i = 0; i < debug->function_count; ++i)
        if (debug->functions[i] == function)
            return debug->function_ids[i];
    uint32_t source_id = debug_source_id(debug, function->name.range.file, function->name.path);
    if (source_id == MEO_DEBUG_MAP_NO_ID)
        fail("debug map cannot identify the source of function '%s'",
             function->name.text ? function->name.text : "<unknown>");
    MeoDebugFunction record = {0};
    record.name = debug_display_name(function);
    record.qualified_name = debug_qualified_name(function);
    record.c_symbol = emit_c_function_name(function);
    record.source_id = source_id;
    record.begin = function->name.range.begin;
    record.end = function->name.range.end;
    record.synthetic = function->closure_invoke || function->task_body;
    const char **arguments = NULL;
    if (function->generic_origin) {
        record.generic_origin = debug_qualified_name(function->generic_origin);
        record.specialization_id = function->generic_instance ? function->generic_instance->id : 0;
        size_t count = 0;
        for (TypeArgument *argument = function->generic_instance
                 ? function->generic_instance->arguments : NULL;
             argument; argument = argument->next)
            ++count;
        if (count) {
            arguments = allocate(count * sizeof(*arguments));
            size_t index = 0;
            for (TypeArgument *argument = function->generic_instance->arguments;
                 argument; argument = argument->next)
                arguments[index++] = type_name(argument->type);
            record.generic_argument_count = count;
            record.generic_arguments = arguments;
        }
    }
    if (!reserve_items((void **)&debug->functions, &debug->function_capacity,
                       debug->function_count + 1, sizeof(*debug->functions)) ||
        !reserve_items((void **)&debug->function_ids, &debug->function_id_capacity,
                       debug->function_count + 1, sizeof(*debug->function_ids)))
        fail("cannot allocate compiler debug function map");
    uint32_t id = meo_debug_map_add_function(debug->map, &record);
    if (id == MEO_DEBUG_MAP_NO_ID)
        fail("cannot add compiler debug function record");
    debug->functions[debug->function_count] = function;
    debug->function_ids[debug->function_count] = id;
    ++debug->function_count;
    return id;
}

static int debug_path_valid(const char *path) {
    return path && *path && !strchr(path, '\n') && !strchr(path, '\r');
}

static void debug_marker(EmitCContext *ctx, char kind, uint32_t id, unsigned line,
                         const char *path) {
    FILE *output = ctx->output;
    fprintf(output, "/*MEODBG:%c %u %u ", kind, id, line);
    if (path) {
        for (const unsigned char *cursor = (const unsigned char *)path; *cursor; ++cursor)
            fprintf(output, "%02x", *cursor);
    } else {
        fputs("-", output);
    }
    fputs(" */\n", output);
}

void emit_c_debug_program_begin(EmitCContext *ctx, FILE *debug_stream,
                                const char *generated_source_path) {
    if (!debug_stream)
        return;
    EmitCDebug *debug = calloc(1, sizeof(*debug));
    if (!debug)
        fail("cannot allocate compiler debug state");
    debug->generated_line = 1;
    debug->current_function_id = MEO_DEBUG_MAP_NO_ID;
    debug->generated_path = meo_debug_map_duplicate(generated_source_path
                                                    ? generated_source_path : "meo-generated.c");
    if (!debug->generated_path) {
        free(debug);
        fail("cannot allocate compiler debug generated path");
    }
    debug->map = meo_debug_map_create();
    if (!debug->map) {
        free(debug->generated_path);
        free(debug);
        fail("cannot create compiler debug map");
    }
    ctx->debug = debug;
    /* Register before the first operation that can fail: compiler recovery
       frees the builder even when a later semantic/emission error unwinds. */
    meo_context->debug_cleanup = emit_c_debug_cleanup;
    meo_context->debug_cleanup_data = debug;
    if (!meo_debug_map_set_compiler(debug->map, "meo", "development", MEO_STDLIB_REVISION) ||
        !meo_debug_map_set_source_root(debug->map, ".", "source-paths-as-compiled"))
        fail("cannot write compiler debug map metadata");
    for (SourceFile *source = meo_context->sources; source; source = source->next) {
        uint32_t id = meo_debug_map_add_source(debug->map, source->path ? source->path : "<unknown>",
                                               "utf-8");
        if (id == MEO_DEBUG_MAP_NO_ID ||
            !meo_map_stamp_source(debug->map, id, meo_source_stamp(source->text, source->length)) ||
            !reserve_items((void **)&debug->source_files, &debug->source_capacity,
                           debug->source_count + 1, sizeof(*debug->source_files)) ||
            !reserve_items((void **)&debug->source_ids, &debug->source_id_capacity,
                           debug->source_count + 1, sizeof(*debug->source_ids)))
            fail("cannot add compiler debug source");
        debug->source_files[debug->source_count] = source;
        debug->source_ids[debug->source_count] = id;
        ++debug->source_count;
    }
}

void emit_c_debug_set_generated_path(EmitCContext *ctx, const char *generated_source_path) {
    if (!ctx->debug || !generated_source_path || !*generated_source_path)
        return;
    char *copy = meo_debug_map_duplicate(generated_source_path);
    if (!copy)
        fail("cannot allocate compiler debug generated path");
    free(ctx->debug->generated_path);
    ctx->debug->generated_path = copy;
}

void emit_c_debug_function_begin(EmitCContext *ctx, Function *function) {
    if (!ctx->debug || !function)
        return;
    EmitCDebug *debug = ctx->debug;
    debug->current_function_id = debug_function_id(ctx, function);
    debug->in_function = 1;
    /* Function entry is represented by the first executable statement's
       begin marker. Mapping the entire prologue to the declaration line
       would make its physical lines look like successive user lines. */
}

void emit_c_debug_function_end(EmitCContext *ctx) {
    if (!ctx->debug)
        return;
    EmitCDebug *debug = ctx->debug;
    if (debug->in_function)
        debug_marker(ctx, 'R', 0, 0, NULL);
    debug->in_function = 0;
    debug->current_function_id = MEO_DEBUG_MAP_NO_ID;
}

static void debug_statement_push(EmitCDebug *debug, uint32_t id) {
    if (!reserve_items((void **)&debug->statement_stack, &debug->statement_capacity,
                       debug->statement_depth + 1, sizeof(*debug->statement_stack)))
        fail("cannot allocate compiler debug statement stack");
    debug->statement_stack[debug->statement_depth++] = id;
}

static void debug_body_range(Statement *body, uint64_t *begin, uint64_t *end) {
    if (!body) {
        *begin = *end = 0;
        return;
    }
    *begin = body->range.begin;
    *end = body->range.end;
    for (Statement *statement = body->next; statement; statement = statement->next)
        if (statement->range.end > *end)
            *end = statement->range.end;
    if (*begin > *end)
        *begin = *end = 0;
}

static MeoDebugOwnership debug_binding_ownership(Binding *binding);

/* Slot declarations follow binding declarations. Select the newest slot
   still in lexical scope, including on loop re-entry and after a catch. */
static size_t debug_task_head(EmitCDebug *debug) {
    const MeoDebugLocal *locals = meo_debug_map_locals(debug->map);
    for (size_t i = debug->binding_count; i; --i) {
        if (locals[i-1].function_id != debug->current_function_id) break;
        for (Binding *b = meo_context->locals; b; b = b->next)
            if (b->id == debug->binding_ids[i-1]) return i;
    }
    return 0;
}

static void debug_task_site(EmitCContext *ctx, uint32_t id) {
    size_t head = debug_task_head(ctx->debug);
    fprintf(ctx->output, "#ifdef MEO_DEBUG_TASKS\n"
            "    meo_function_exception.debug_frame[0] = %u;\n"
            "    meo_function_exception.debug_frame[2] = %s;\n"
            "    meo_debug_task_refresh(meo_debug_graph);\n#endif\n", id + 1,
            head ? emit_c_format("(uintptr_t)meo_debug_slot_%zu", head) : "0");
}

void emit_c_debug_loop_test(EmitCContext *ctx) {
    EmitCDebug *debug = ctx->debug;
    if (!ctx->debug_tasks || !debug || !debug->statement_depth) return;
    /* A condition can suspend again after continue. Never carry storage
       from the previous iteration into that call. */
    uint32_t id = debug->statement_stack[debug->statement_depth-1];
    if (id != MEO_DEBUG_MAP_NO_ID) debug_task_site(ctx, id);
}

void emit_c_debug_statement_begin(EmitCContext *ctx, Statement *statement) {
    if (!ctx->debug)
        return;
    EmitCDebug *debug = ctx->debug;
    uint32_t id = MEO_DEBUG_MAP_NO_ID;
    const char *path = statement && statement->range.file && statement->range.file->path
        ? statement->range.file->path : statement ? statement->token.path : NULL;
    if (statement && debug->in_function && debug->current_function_id != MEO_DEBUG_MAP_NO_ID &&
        statement->token.line > 0 && debug_path_valid(path)) {
        uint32_t source_id = debug_source_id(debug, statement->range.file, path);
        if (source_id == MEO_DEBUG_MAP_NO_ID)
            source_id = debug_source_id(debug, statement->token.range.file, path);
        if (source_id != MEO_DEBUG_MAP_NO_ID) {
            for (size_t i = 0; i < debug->source_count; ++i)
                if (debug->source_ids[i] == source_id && debug->source_files[i] &&
                    debug_path_valid(debug->source_files[i]->path)) {
                    path = debug->source_files[i]->path;
                    break;
                }
            MeoDebugStatement record = {0};
            record.function_id = debug->current_function_id;
            record.source_id = source_id;
            record.begin = statement->range.begin;
            record.end = statement->range.end;
            if (record.begin > record.end) {
                record.begin = statement->token.range.begin;
                record.end = statement->token.range.end;
            }
            id = meo_debug_map_add_statement(debug->map, &record);
            if (id == MEO_DEBUG_MAP_NO_ID)
                fail("cannot add compiler debug statement record");
            if (statement->kind == TRY) {
                uint64_t try_begin = 0, try_end = 0;
                debug_body_range(statement->body, &try_begin, &try_end);
                if (try_begin <= try_end && try_end) {
                    for (CatchClause *clause = statement->catches; clause;
                         clause = clause->next) {
                        uint64_t begin = 0, end = 0;
                        debug_body_range(clause->body, &begin, &end);
                        if (!end)
                            continue;
                        MeoDebugHandler handler = {
                            debug->current_function_id, source_id,
                            MEO_DEBUG_HANDLER_CATCH, try_begin, try_end, begin, end
                        };
                        if (meo_debug_map_add_handler(debug->map, &handler) ==
                            MEO_DEBUG_MAP_NO_ID)
                            fail("cannot add compiler debug catch handler record");
                    }
                    uint64_t begin = 0, end = 0;
                    debug_body_range(statement->finally_body, &begin, &end);
                    if (end) {
                        MeoDebugHandler handler = {
                            debug->current_function_id, source_id,
                            MEO_DEBUG_HANDLER_FINALLY, try_begin, try_end, begin, end
                        };
                        if (meo_debug_map_add_handler(debug->map, &handler) ==
                            MEO_DEBUG_MAP_NO_ID)
                            fail("cannot add compiler debug finally handler record");
                    }
                }
            }
            if (statement->kind == THROW || statement->kind == RETHROW) {
                const char *exception_type = NULL;
                StructType *exception_struct = NULL;
                if (statement->kind == THROW && statement->value) {
                    const char *name = statement->value->token.text;
                    if (name)
                        for (StructType *candidate = meo_context->structs; candidate;
                             candidate = candidate->next)
                            if (candidate->exception_type && candidate->name.text &&
                                !strcmp(candidate->name.text, name)) {
                                exception_type = candidate->name.text;
                                exception_struct = candidate;
                                break;
                            }
                }
                MeoDebugField *throw_fields = NULL;
                size_t throw_field_count = 0;
                if (exception_struct) {
                    for (Binding *field = exception_struct->fields; field; field = field->next)
                        if (field->name && *field->name)
                            ++throw_field_count;
                    if (throw_field_count) {
                        throw_fields = calloc(throw_field_count, sizeof(*throw_fields));
                        if (!throw_fields)
                            fail("cannot allocate compiler exception field metadata");
                        size_t field_index = 0;
                        for (Binding *field = exception_struct->fields; field;
                             field = field->next) {
                            if (!field->name || !*field->name)
                                continue;
                            throw_fields[field_index].name = field->name;
                            throw_fields[field_index].c_name =
                                emit_c_name("meo_field_", field->name);
                            throw_fields[field_index].type = field->class_type
                                ? emit_c_lowering_reference_type_name(
                                      field->class_type, field->list_type)
                                : type_name(field->type);
                            throw_fields[field_index].ownership =
                                debug_binding_ownership(field);
                            ++field_index;
                        }
                    }
                }
                const char *literal_message = NULL;
                if (exception_struct && statement->value) {
                    size_t message_index = 0, index = 0;
                    Binding *message_field = NULL;
                    for (Binding *field = exception_struct->fields; field; field = field->next) {
                        if (field == exception_struct->message_field) {
                            message_field = field;
                            break;
                        }
                        ++message_index;
                    }
                    Expression *argument = statement->value->arguments;
                    while (argument && index < message_index) {
                        argument = argument->next;
                        ++index;
                    }
                    if (message_field && strcmp(type_name(message_field->type), "string") == 0 &&
                        argument && argument->kind == LITERAL &&
                        argument->token.kind == STRING)
                        literal_message = argument->token.text;
                }
                MeoDebugThrowSite site = {
                    debug->current_function_id, source_id,
                    statement->kind == RETHROW ? MEO_DEBUG_THROW_SITE_RETHROW
                                               : MEO_DEBUG_THROW_SITE_THROW,
                    record.begin, record.end, exception_type, literal_message,
                    throw_field_count, throw_fields
                };
                uint32_t throw_id = meo_debug_map_add_throw_site(debug->map, &site);
                free(throw_fields);
                if (throw_id == MEO_DEBUG_MAP_NO_ID)
                    fail("cannot add compiler debug throw site record");
            }
            fputs("#ifdef MEO_RUNTIME_VALIDATE\n    meo_debug_refresh();\n#endif\n", ctx->output);
            if (ctx->debug_tasks) debug_task_site(ctx, id);
            debug_marker(ctx, 'B', id, (unsigned)statement->token.line, path);
        }
    }
    debug_statement_push(debug, id);
}

void emit_c_debug_statement_end(EmitCContext *ctx) {
    if (!ctx->debug)
        return;
    EmitCDebug *debug = ctx->debug;
    if (!debug->statement_depth)
        fail("compiler debug statement stack underflow");
    uint32_t id = debug->statement_stack[--debug->statement_depth];
    if (id != MEO_DEBUG_MAP_NO_ID)
        debug_marker(ctx, 'E', id, 0, NULL);
}

static int debug_binding_seen(EmitCDebug *debug, BindingId id) {
    for (size_t i = 0; i < debug->binding_count; ++i)
        if (debug->binding_ids[i] == id)
            return 1;
    return 0;
}

static Binding *debug_parameter_for(Function *function, BindingId id) {
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->id == id)
            return parameter;
    return NULL;
}

static MeoDebugOwnership debug_binding_ownership(Binding *binding) {
    if (binding->closure_owner) return MEO_DEBUG_OWNERSHIP_STRONG;
    if (binding->runtime_type == RT_NATIVE_RESOURCE || binding->type == NATIVE_RESOURCE_ARG)
        return MEO_DEBUG_OWNERSHIP_NATIVE;
    if (binding->type == WEAK)
        return MEO_DEBUG_OWNERSHIP_WEAK;
    if (binding->type == EMBEDDED)
        return MEO_DEBUG_OWNERSHIP_EMBEDDED;
    if (binding->type == OBJECT ||
        binding->class_type || binding->list_type)
        return MEO_DEBUG_OWNERSHIP_STRONG;
    if (is_native_pointer(binding->type) || binding->type == CSTRING ||
        binding->type == NATIVE_BUFFER_ARG || binding->type == NATIVE_CONST_BUFFER_ARG)
        return MEO_DEBUG_OWNERSHIP_NATIVE;
    StructType *st = struct_for_type(binding->type);
    if (st && st->native_struct)
        return MEO_DEBUG_OWNERSHIP_UNKNOWN;
    return MEO_DEBUG_OWNERSHIP_VALUE;
}

/* Private, read-only layout words. Let the target C compiler determine
   offsets and padding. No user operation or conversion is emitted. */
#include "../../debug/scalar_facts.h"

static unsigned debug_scalar_kind(Type type) {
#define MEO_SCALAR_KIND(storage, spelling, kind, primitive, width) if (type == storage) return kind;
    MEO_DEBUG_SCALARS(MEO_SCALAR_KIND)
#undef MEO_SCALAR_KIND
    StructType *st = struct_for_type(type);
    if (!st || st->native_struct || st->callable_type || st->exception_type) return MEO_TASK_OPAQUE;
    if (st->enum_type) return emit_c_enum_backing_unsigned(st->enum_backing) ?
        MEO_TASK_UNSIGNED_ENUM : MEO_TASK_ENUM;
    return MEO_TASK_STRUCT;
}

#include "emit_c_task_graph.h"

/* Store bounded paths in the existing field table. Embedded members
   use MeoObject *, so a nested access also needs its concrete C tag. */
static void debug_fields_for(Binding *owner, const char *prefix, unsigned depth,
                             MeoDebugField *rows, size_t *count, int tasks) {
    if (depth == 6 || *count >= 128)
        return;
    /* A collection's class describes the leaf, never the list header.
       Mark an element hop explicitly so a field cannot bypass indexing. */
    if (owner->list_type && (!tasks || owner->class_type)) {
        int tag = owner->list_type;
        if (map_or_set_tag(tag) || value_list(tag) || weak_list(tag) ||
            nested_list(tag) || !owner->class_type) return;
        Binding item = {.type = EMBEDDED, .class_type = owner->class_type};
        debug_fields_for(&item, prefix ? emit_c_format("%s.[]", prefix) : "[]",
                         depth + 1, rows, count, tasks);
        return;
    }
    Binding *fields = NULL;
    Type storage = owner->type;
    if (tasks) {
        if (owner->list_type && value_list(owner->list_type))
            storage = list_element_type(owner->list_type);
        storage = base_value_type(storage);
    }
    if (owner->class_type)
        fields = owner->class_type->fields;
    else {
        StructType *st = struct_for_type(storage);
        if (st && st->callable_type && !tasks) {
            MeoDebugField *row = &rows[(*count)++];
            row->name = prefix ? emit_c_format("%s.target", prefix) : "target";
            row->c_name = "target";
            row->type = "callable target";
            row->ownership = MEO_DEBUG_OWNERSHIP_WEAK;
            return;
        }
        if (st && !st->native_struct && !st->enum_type && !st->flags_type && !st->callable_type)
            fields = st->fields;
    }
    size_t start = *count;
    for (Binding *f = fields; f && *count < 128; f = f->next) {
        if (!f->name || !*f->name)
            continue;
        MeoDebugField *row = &rows[(*count)++];
        row->name = prefix ? emit_c_format("%s.%s", prefix, f->name) : f->name;
        row->c_name = emit_c_name("meo_field_", f->name);
        if (owner->class_type && (owner->type == WEAK || (prefix && owner->type == EMBEDDED)))
            row->c_name = emit_c_format("%s:%s", emit_c_symbol("meo_class_", owner->class_type->name), row->c_name);
        row->type = f->class_type || f->list_type
            ? emit_c_lowering_reference_type_name(f->class_type, f->list_type)
            : type_name(f->type);
        row->ownership = debug_binding_ownership(f);
    }
    for (Binding *f = fields; f && *count < 128; f = f->next)
        if (f->name && *f->name)
            debug_fields_for(f, rows[start++].name, depth + 1, rows, count, tasks);
}

void emit_c_debug_locals_sync(EmitCContext *ctx, Statement *scope, Statement *last, int entering) {
    EmitCDebug *debug = ctx->debug;
    Function *function = ctx->current_function;
    if (!debug || !function || !debug->in_function)
        return;
    uint32_t source_id = scope
        ? debug_source_id(debug, scope->range.file, scope->token.path)
        : MEO_DEBUG_MAP_NO_ID;
    if (source_id == MEO_DEBUG_MAP_NO_ID)
        source_id = debug_source_id(debug, function->name.range.file, function->name.path);
    for (Binding *binding = meo_context->locals; binding; binding = binding->next) {
        if (!binding->id || !binding->name || !*binding->name ||
            debug_binding_seen(debug, binding->id))
            continue;
        Binding *parameter = debug_parameter_for(function, binding->id);
        const char *type_text = binding->class_type || binding->list_type
            ? emit_c_lowering_reference_type_name(binding->class_type, binding->list_type)
            : type_name(binding->type);
        MeoDebugField debug_fields[128];
        size_t field_count = 0;
        size_t number = debug->binding_count + 1;
        Function *closure = binding->closure_owner && binding->local_owner &&
            binding->local_owner->value ? binding->local_owner->value->lambda : NULL;
        Binding visible = *binding;
        if (closure && closure->closure_type) {
            visible.type = OBJECT;
            visible.class_type = closure->closure_type;
        }
        debug_fields_for(&visible, NULL, 0, debug_fields, &field_count, ctx->debug_tasks);
        if (ctx->debug_tasks) {
            size_t type_id = debug_task_type(debug, binding);
            size_t head = debug_task_head(debug);
            int named = (parameter || binding->declaration.range.file ||
                         (!strcmp(binding->name, "this") && binding->type == WEAK)) &&
                         !binding->native_pointer &&
                         !binding->static_member && !binding->exception_value;
            fprintf(ctx->output, "#ifdef MEO_DEBUG_TASKS\n"
                    "    const uint64_t meo_debug_slot_%zu[4] __attribute__((nodebug)) = "
                    "{%zu, %s, %s, %zu};\n#endif\n",
                    number, number, named ? emit_c_format("(uintptr_t)&%s", emit_c_name("meo_v_", binding->name)) : "0",
                    head ? emit_c_format("(uintptr_t)meo_debug_slot_%zu", head) : "0", type_id);
        }
        MeoDebugLocal local = {0};
        local.function_id = debug->current_function_id;
        local.source_id = source_id;
        local.name = binding->name;
        local.c_name = parameter ? emit_c_parameter_name(parameter)
                                 : emit_c_name("meo_v_", binding->name);
        if (closure && closure->closure_type)
            local.c_name = emit_c_name("meo_closure_", binding->name);
        if (parameter ? parameter->exception_frame_storage : binding->exception_frame_storage)
            local.c_name = emit_c_name("meo_frame_", binding->name);
        StructType *layout = struct_for_type(binding->type);
        local.type = layout && layout->receive_payload
            ? emit_c_format(MEO_DEBUG_RECEIVE_PREFIX "%s>", type_name(layout->receive_payload))
            : type_text;
        local.ownership = debug_binding_ownership(binding);
        local.parameter = parameter != NULL;
        local.field_count = field_count;
        local.fields = debug_fields;
        if (scope && scope->range.begin <= scope->range.end) {
            local.has_scope = 1;
            local.scope_begin = entering ? scope->range.begin : scope->range.end;
            local.scope_end = last->range.end > local.scope_begin ? last->range.end : local.scope_begin;
        }
        uint32_t local_id = meo_debug_map_add_local(debug->map, &local);

        if (local_id == MEO_DEBUG_MAP_NO_ID)
            fail("cannot add compiler debug local record");
        if (!reserve_items((void **)&debug->binding_ids, &debug->binding_capacity,
                           debug->binding_count + 1, sizeof(*debug->binding_ids)))
            fail("cannot allocate compiler debug binding map");
        debug->binding_ids[debug->binding_count++] = binding->id;
    }
}

static int count_newlines(FILE *file, uint64_t *lines) {
    long position = ftell(file);
    if (position < 0 || fseek(file, 0, SEEK_SET))
        return 0;
    unsigned char buffer[8192];
    uint64_t count = 0;
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), file)) != 0)
        for (size_t i = 0; i < read; ++i)
            count += buffer[i] == '\n';
    if (ferror(file) || fseek(file, position, SEEK_SET))
        return 0;
    *lines = count + 1;
    return 1;
}

void emit_c_debug_prepare_copy(EmitCContext *ctx, FILE *destination) {
    if (!ctx->debug || ctx->debug->generated_line_initialized)
        return;
    if (ctx->debug_tasks) debug_task_graph(ctx->debug, destination);
    if (!count_newlines(destination, &ctx->debug->generated_line))
        fail("cannot count generated C lines for the debug map");
    ctx->debug->generated_line_initialized = 1;
}

static int debug_hexadecimal(char character) {
    if (character >= '0' && character <= '9')
        return character - '0';
    if (character >= 'a' && character <= 'f')
        return character - 'a' + 10;
    if (character >= 'A' && character <= 'F')
        return character - 'A' + 10;
    return -1;
}

static char *debug_decode_hex(const char *hex) {
    size_t length = strlen(hex);
    if (length % 2)
        return NULL;
    char *result = malloc(length / 2 + 1);
    if (!result)
        return NULL;
    for (size_t i = 0; i < length; i += 2) {
        int high = debug_hexadecimal(hex[i]), low = debug_hexadecimal(hex[i + 1]);
        if (high < 0 || low < 0) {
            free(result);
            return NULL;
        }
        result[i / 2] = (char)((high << 4) | low);
    }
    result[length / 2] = '\0';
    return result;
}

static int debug_directive(EmitCDebug *debug, FILE *output, uint64_t logical_line,
                           const char *path) {
    fprintf(output, "#line %llu ", (unsigned long long)logical_line);
    emit_c_directive_path(output, path);
    fputc('\n', output);
    ++debug->generated_line;
    return !ferror(output);
}

static int debug_copied_push(EmitCDebug *debug, uint32_t id, uint32_t begin_line) {
    if (!reserve_items((void **)&debug->copied, &debug->copied_capacity,
                       debug->copied_depth + 1, sizeof(*debug->copied)))
        return 0;
    debug->copied[debug->copied_depth++] =
        (MeoDebugCopiedStatement){id, begin_line};
    return 1;
}

static int debug_process_marker(EmitCDebug *debug, FILE *output, char *line) {
    if (strncmp(line, "/*MEODBG:", 9)) {
        if (debug->active_user_path) {
            if (!debug_directive(debug, output, debug->active_user_line,
                                 debug->active_user_path))
                return 0;
            if (debug->copied_depth && !debug->copied[debug->copied_depth - 1].begin_line)
                debug->copied[debug->copied_depth - 1].begin_line =
                    (uint32_t)debug->generated_line;
        }
        fwrite(line, 1, strlen(line), output);
        for (char *cursor = line; *cursor; ++cursor)
            if (*cursor == '\n')
                ++debug->generated_line;
        return !ferror(output);
    }
    char kind = line[9];
    char *cursor = line + 10;
    char *end = NULL;
    unsigned long id = strtoul(cursor, &end, 10);
    if (end == cursor)
        return 0;
    cursor = end;
    unsigned long source_line = strtoul(cursor, &end, 10);
    if (end == cursor)
        return 0;
    cursor = end;
    while (*cursor == ' ')
        ++cursor;
    char *path_hex = cursor;
    char *suffix = strstr(path_hex, " */");
    if (!suffix)
        return 0;
    *suffix = '\0';
    char *path = strcmp(path_hex, "-") ? debug_decode_hex(path_hex) : NULL;
    if (strcmp(path_hex, "-") && !path)
        return 0;
    uint64_t next_generated = debug->generated_line + 1;
    int result = 0;
    if (kind == 'F') {
        if (!path || !source_line || !debug_directive(debug, output, source_line, path))
            goto done;
        result = 1;
    } else if (kind == 'B') {
        if (!path || !source_line || !debug_copied_push(debug, (uint32_t)id, 0)) {
            result = 0;
            goto done;
        }
        free(debug->active_user_path);
        debug->active_user_path = path;
        debug->active_user_line = source_line;
        path = NULL;
        result = 1;
    } else if (kind == 'E') {
        if (!debug->copied_depth) {
            result = 0;
            goto done;
        }
        MeoDebugCopiedStatement statement = debug->copied[--debug->copied_depth];
        if (statement.statement_id != (uint32_t)id) {
            result = 0;
            goto done;
        }
        uint64_t end_line = debug->generated_line - 1;
        if (statement.begin_line && end_line >= statement.begin_line &&
            !meo_debug_map_set_generated(debug->map, statement.statement_id,
                                         statement.begin_line, (uint32_t)end_line)) {
            result = 0;
            goto done;
        }
        free(debug->active_user_path);
        debug->active_user_path = NULL;
        if (!debug_directive(debug, output, next_generated, debug->generated_path)) {
            result = 0;
            goto done;
        }
        result = 1;
    } else if (kind == 'R') {
        free(debug->active_user_path);
        debug->active_user_path = NULL;
        if (!debug_directive(debug, output, next_generated, debug->generated_path))
            goto done;
        result = 1;
    }
done:
    free(path);
    return result;
}

int emit_c_debug_copy_range(EmitCContext *ctx, FILE *bodies, FILE *destination,
                            long begin, long end) {
    EmitCDebug *debug = ctx->debug;
    if (begin == end)
        return 1;
    if (begin > end || fseek(bodies, begin, SEEK_SET))
        return 0;
    size_t length = (size_t)(end - begin);
    char *data = malloc(length + 1);
    if (!data)
        return 0;
    if (fread(data, 1, length, bodies) != length) {
        free(data);
        return 0;
    }
    data[length] = '\0';
    size_t offset = 0;
    int ok = 1;
    while (offset < length && ok) {
        size_t consumed = 0;
        while (offset + consumed < length && data[offset + consumed] != '\n')
            ++consumed;
        if (offset + consumed < length)
            ++consumed;
        if (offset + consumed > length)
            consumed = length - offset;
        char saved = data[offset + consumed];
        data[offset + consumed] = '\0';
        ok = debug_process_marker(debug, destination, data + offset);
        if (!ok)
            fprintf(stderr, "invalid compiler debug marker: %.240s\n", data + offset);
        data[offset + consumed] = saved;
        offset += consumed;
    }
    free(data);
    return ok;
}

void emit_c_debug_program_finish(EmitCContext *ctx, FILE *debug_stream) {
    EmitCDebug *debug = ctx->debug;
    if (!debug)
        return;
    if (!meo_debug_map_write(debug->map, debug_stream))
        fail("cannot write compiler debug map");
    ctx->debug = NULL;
    if (meo_context) {
        meo_context->debug_cleanup = NULL;
        meo_context->debug_cleanup_data = NULL;
    }
    emit_c_debug_cleanup(debug);
}
