#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif
#endif
#include "debug_view.h"
#include "dap_json.h"
#include "../../compiler/include/vo4_debug_map.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned long long sequence;
    uint64_t reference;
    int kind;
    unsigned long long length;
    char *fallback;
    const Vo4DebugLocal *local;
} Vo4PendingQuery;

typedef struct {
    Vo4Json *root;
    Vo4PendingQuery *queries;
    size_t count;
} Vo4PendingPrefetch;

typedef struct {
    uint64_t reference;
    const Vo4DebugLocal *local;
} Vo4StructRef;

typedef struct {
    char *path;
    char *arguments;
} Vo4BreakpointSet;

typedef struct {
    char *path;
    unsigned long long line;
} Vo4FrameLocation;

enum {
    VO4_STEP_NONE = 0,
    VO4_STEP_NEXT = 1,
    VO4_STEP_IN = 2,
    VO4_STEP_OUT = 3
};

struct Vo4DebugView {
    Vo4DebugMap *map;
    int raw_c;
    volatile uint32_t current_function_id;
    volatile int have_current_function;
    uint64_t *frame_ids;
    uint32_t *frame_functions;
    size_t frame_count, frame_capacity;
    Vo4DebugViewWriter writer;
    void *writer_context;
    Vo4PendingPrefetch *pending;
    unsigned long long next_sequence;
    Vo4StructRef *struct_refs;
    size_t struct_ref_count, struct_ref_capacity;
    volatile unsigned long long active_variables_reference;
    volatile int have_active_reference;
    volatile int step_request_kind;
    unsigned long long step_thread_id;
    int step_filtering;
    int step_wait_stage;
    unsigned long long step_wait_sequence;
    char *step_event;
    size_t step_event_length;
    unsigned long long last_visible_line;
    char *last_visible_source;
    unsigned long long last_caller_line;
    char *last_caller_source;
    Vo4BreakpointSet *breakpoint_sets;
    size_t breakpoint_count, breakpoint_capacity;
    int throw_state; /* 1=set temp, 2=wait handler, 3=restore temp */
    unsigned long long throw_wait_sequence;
    char *throw_event;
    size_t throw_event_length;
    char *throw_source_path;
    char *throw_restore_args;
    Vo4FrameLocation *last_frames;
    size_t last_frame_count, last_frame_capacity;
};

static void view_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || !capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}

static int json_unsigned(const Vo4Json *value, unsigned long long *number);

static char *read_map_file(const char *path, size_t *length) {
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    if (fseek(file, 0, SEEK_END)) {
        fclose(file);
        return NULL;
    }
    long end = ftell(file);
    if (end < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)end + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    size_t got = fread(text, 1, (size_t)end, file);
    if (got != (size_t)end || fclose(file)) {
        free(text);
        return NULL;
    }
    text[got] = '\0';
    *length = got;
    return text;
}

Vo4DebugView *vo4_debug_view_create(const char *map_path, char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    Vo4DebugView *view = calloc(1, sizeof(*view));
    if (!view)
        return NULL;
    const char *raw = getenv("VO4_DEBUG_RAW_C");
    view->raw_c = raw && *raw && strcmp(raw, "0");
    if (view->raw_c)
        return view;
    size_t length = 0;
    char *text = map_path ? read_map_file(map_path, &length) : NULL;
    if (!text) {
        view_error(error, error_capacity, "cannot read debug map");
        free(view);
        return NULL;
    }
    view->map = vo4_debug_map_read(text, length, error, error_capacity);
    free(text);
    if (!view->map) {
        free(view);
        return NULL;
    }
    return view;
}

void vo4_debug_view_destroy(Vo4DebugView *view) {
    if (!view)
        return;
    vo4_debug_map_destroy(view->map);
    free(view->frame_ids);
    free(view->frame_functions);
    free(view->struct_refs);
    free(view->step_event);
    free(view->last_visible_source);
    free(view->last_caller_source);
    for (size_t i = 0; i < view->breakpoint_count; ++i) {
        free(view->breakpoint_sets[i].path);
        free(view->breakpoint_sets[i].arguments);
    }
    free(view->breakpoint_sets);
    free(view->throw_event);
    free(view->throw_source_path);
    free(view->throw_restore_args);
    for (size_t i = 0; i < view->last_frame_count; ++i)
        free(view->last_frames[i].path);
    free(view->last_frames);
    if (view->pending) {
        vo4_json_free(view->pending->root);
        for (size_t i = 0; i < view->pending->count; ++i)
            free(view->pending->queries[i].fallback);
        free(view->pending->queries);
        free(view->pending);
    }
    free(view);
}

void vo4_debug_view_set_writer(Vo4DebugView *view, Vo4DebugViewWriter writer,
                               void *context) {
    if (!view)
        return;
    view->writer = writer;
    view->writer_context = context;
    view->next_sequence = 0x40000000ULL;
}

static const Vo4DebugFunction *find_frame_function(const Vo4DebugMap *map, const char *name) {
    if (!map || !name)
        return NULL;
    for (size_t i = 0; i < vo4_debug_map_function_count(map); ++i) {
        const Vo4DebugFunction *function = &vo4_debug_map_functions(map)[i];
        if (function->c_symbol && !strcmp(function->c_symbol, name))
            return function;
    }
    for (size_t i = 0; i < vo4_debug_map_function_count(map); ++i) {
        const Vo4DebugFunction *function = &vo4_debug_map_functions(map)[i];
        if ((function->name && !strcmp(function->name, name)) ||
            (function->qualified_name && !strcmp(function->qualified_name, name)))
            return function;
    }
    for (size_t i = 0; i < vo4_debug_map_function_count(map); ++i) {
        const Vo4DebugFunction *function = &vo4_debug_map_functions(map)[i];
        if (function->name && !strncmp(function->name, name, strlen(function->name)) &&
            name[strlen(function->name)] == '<')
            return function;
    }
    return NULL;
}

static char *function_display_name(const Vo4DebugFunction *function) {
    const char *base = function->qualified_name ? function->qualified_name :
                       function->name ? function->name : function->c_symbol;
    if (!function->generic_origin || !function->generic_argument_count)
        return base ? strdup(base) : NULL;
    size_t length = strlen(base) + 2;
    for (size_t i = 0; i < function->generic_argument_count; ++i)
        length += strlen(function->generic_arguments[i]) + 2;
    char *result = malloc(length + 1);
    if (!result)
        return NULL;
    strcpy(result, base);
    strcat(result, "<");
    for (size_t i = 0; i < function->generic_argument_count; ++i) {
        if (i)
            strcat(result, ",");
        strcat(result, function->generic_arguments[i]);
    }
    strcat(result, ">");
    return result;
}

static int function_has_user_statement(const Vo4DebugView *view, uint32_t function_id) {
    for (size_t i = 0; i < vo4_debug_map_statement_count(view->map); ++i) {
        const Vo4DebugStatement *statement = &vo4_debug_map_statements(view->map)[i];
        if (statement->function_id == function_id && !statement->synthetic)
            return 1;
    }
    return 0;
}

static int translate_stack_trace(Vo4DebugView *view, Vo4Json *root) {
    Vo4Json *body = vo4_json_member(root, "body");
    Vo4Json *frames = vo4_json_member(body, "stackFrames");
    if (!frames || frames->kind != VO4_JSON_ARRAY)
        return 0;
    view->have_current_function = 0;
    size_t kept = 0;
    for (size_t i = 0; i < frames->u.array.count;) {
        Vo4Json *frame = frames->u.array.items[i];
        Vo4Json *name = vo4_json_member(frame, "name");
        const Vo4DebugFunction *function = name && name->kind == VO4_JSON_STRING
            ? find_frame_function(view->map, name->u.text) : NULL;
        if (!function || (function->synthetic &&
                          !function_has_user_statement(
                              view, (uint32_t)(function - vo4_debug_map_functions(view->map))))) {
            vo4_json_array_remove(frames, i);
            continue;
        }
        char *display = function_display_name(function);
        if (!display)
            return 1;
        Vo4Json *replacement = vo4_json_new_string(display);
        free(display);
        if (!replacement)
            return 1;
        vo4_json_free(name);
        for (size_t j = 0; j < frame->u.object.count; ++j)
            if (!strcmp(frame->u.object.keys[j], "name")) {
                frame->u.object.values[j] = replacement;
                break;
            }
        uint32_t function_id = (uint32_t)(function - vo4_debug_map_functions(view->map));
        uint64_t frame_id = 0;
        Vo4Json *id = vo4_json_member(frame, "id");
        if (id && id->kind == VO4_JSON_NUMBER)
            frame_id = strtoull(id->u.text, NULL, 10);
        if (kept == view->frame_capacity) {
            size_t next = view->frame_capacity ? view->frame_capacity * 2 : 16;
            uint64_t *ids = realloc(view->frame_ids, next * sizeof(*ids));
            uint32_t *functions = realloc(view->frame_functions, next * sizeof(*functions));
            if (ids && functions) {
                view->frame_ids = ids;
                view->frame_functions = functions;
                view->frame_capacity = next;
            }
        }
        if (kept < view->frame_capacity) {
            view->frame_ids[kept] = frame_id;
            view->frame_functions[kept] = function_id;
        }
        if (!kept) {
            view->current_function_id = function_id;
            view->have_current_function = 1;
        }
        ++kept;
        ++i;
    }
    view->frame_count = kept < view->frame_capacity ? kept : view->frame_capacity;
    vo4_json_set(body, "totalFrames", vo4_json_new_number_unsigned(kept));
    if (kept && frames->kind == VO4_JSON_ARRAY && frames->u.array.count) {
        Vo4Json *top = frames->u.array.items[0];
        Vo4Json *line = vo4_json_member(top, "line");
        Vo4Json *source = vo4_json_member(top, "source");
        Vo4Json *path = vo4_json_member(source, "path");
        unsigned long long number;
        if (line && json_unsigned(line, &number) && path && path->kind == VO4_JSON_STRING) {
            char *copy = strdup(path->u.text);
            if (copy) {
                free(view->last_visible_source);
                view->last_visible_source = copy;
                view->last_visible_line = number;
            }
        }
        if (frames->u.array.count > 1) {
            Vo4Json *caller = frames->u.array.items[1];
            Vo4Json *caller_line = vo4_json_member(caller, "line");
            Vo4Json *caller_source = vo4_json_member(caller, "source");
            Vo4Json *caller_path = vo4_json_member(caller_source, "path");
            if (caller_line && json_unsigned(caller_line, &number) &&
                caller_path && caller_path->kind == VO4_JSON_STRING) {
                char *copy = strdup(caller_path->u.text);
                if (copy) {
                    free(view->last_caller_source);
                    view->last_caller_source = copy;
                    view->last_caller_line = number;
                }
            }
        }
    }
    for (size_t i = 0; i < view->last_frame_count; ++i)
        free(view->last_frames[i].path);
    view->last_frame_count = 0;
    for (size_t i = 0; i < frames->u.array.count; ++i) {
        Vo4Json *frame = frames->u.array.items[i];
        Vo4Json *source = vo4_json_member(frame, "source");
        Vo4Json *path = vo4_json_member(source, "path");
        Vo4Json *line = vo4_json_member(frame, "line");
        unsigned long long number;
        if (!path || path->kind != VO4_JSON_STRING || !line ||
            !json_unsigned(line, &number))
            continue;
        if (view->last_frame_count == view->last_frame_capacity) {
            size_t capacity = view->last_frame_capacity
                ? view->last_frame_capacity * 2 : 8;
            Vo4FrameLocation *locations = realloc(
                view->last_frames, capacity * sizeof(*locations));
            if (!locations)
                break;
            view->last_frames = locations;
            view->last_frame_capacity = capacity;
        }
        char *copy = strdup(path->u.text);
        if (!copy)
            break;
        view->last_frames[view->last_frame_count++] =
            (Vo4FrameLocation){copy, number};
    }
    return 1;
}

void vo4_debug_view_observe_request(Vo4DebugView *view, const char *body, size_t length) {
    if (!view || view->raw_c || !body)
        return;
    char error[256];
    Vo4Json *root = vo4_json_parse(body, length, error, sizeof(error));
    if (!root)
        return;
    Vo4Json *type = vo4_json_member(root, "type");
    Vo4Json *command = vo4_json_member(root, "command");
    Vo4Json *arguments = vo4_json_member(root, "arguments");
    if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == VO4_JSON_STRING && !strcmp(command->u.text, "scopes") &&
        arguments && arguments->kind == VO4_JSON_OBJECT) {
        Vo4Json *id = vo4_json_member(arguments, "frameId");
        if (id && id->kind == VO4_JSON_NUMBER) {
            uint64_t frame_id = strtoull(id->u.text, NULL, 10);
            for (size_t i = 0; i < view->frame_count; ++i)
                if (view->frame_ids[i] == frame_id) {
                    view->current_function_id = view->frame_functions[i];
                    view->have_current_function = 1;
                    break;
                }
        }
    }
    if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == VO4_JSON_STRING && !strcmp(command->u.text, "variables") &&
        arguments && arguments->kind == VO4_JSON_OBJECT) {
        Vo4Json *reference = vo4_json_member(arguments, "variablesReference");
        if (reference && (reference->kind == VO4_JSON_NUMBER ||
                          reference->kind == VO4_JSON_STRING)) {
            char *end = NULL;
            unsigned long long number = strtoull(reference->u.text, &end, 10);
            if (end != reference->u.text && !*end) {
                view->active_variables_reference = number;
                view->have_active_reference = 1;
            }
        }
    }
    if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == VO4_JSON_STRING) {
        int step_kind = 0;
        if (!strcmp(command->u.text, "next"))
            step_kind = VO4_STEP_NEXT;
        else if (!strcmp(command->u.text, "stepIn"))
            step_kind = VO4_STEP_IN;
        else if (!strcmp(command->u.text, "stepOut"))
            step_kind = VO4_STEP_OUT;
        if (step_kind) {
            view->step_request_kind = step_kind;
            Vo4Json *thread = arguments && arguments->kind == VO4_JSON_OBJECT
                ? vo4_json_member(arguments, "threadId") : NULL;
            if (thread && thread->kind == VO4_JSON_NUMBER)
                view->step_thread_id = strtoull(thread->u.text, NULL, 10);
        } else if (!strcmp(command->u.text, "continue") ||
                   !strcmp(command->u.text, "disconnect")) {
            view->step_request_kind = VO4_STEP_NONE;
            view->step_filtering = 0;
        }
    }
    if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == VO4_JSON_STRING &&
        !strcmp(command->u.text, "setBreakpoints") && arguments &&
        arguments->kind == VO4_JSON_OBJECT) {
        Vo4Json *source = vo4_json_member(arguments, "source");
        Vo4Json *path = vo4_json_member(source, "path");
        if (path && path->kind == VO4_JSON_STRING) {
            char *arguments_text = NULL;
            size_t arguments_length = 0;
            if (vo4_json_serialize(arguments, &arguments_text, &arguments_length)) {
                size_t index = view->breakpoint_count;
                for (size_t i = 0; i < view->breakpoint_count; ++i)
                    if (!strcmp(view->breakpoint_sets[i].path, path->u.text)) {
                        index = i;
                        break;
                    }
                if (index == view->breakpoint_count) {
                    if (view->breakpoint_count == view->breakpoint_capacity) {
                        size_t capacity = view->breakpoint_capacity
                            ? view->breakpoint_capacity * 2 : 4;
                        Vo4BreakpointSet *sets = realloc(
                            view->breakpoint_sets, capacity * sizeof(*sets));
                        if (!sets) {
                            free(arguments_text);
                            vo4_json_free(root);
                            return;
                        }
                        view->breakpoint_sets = sets;
                        view->breakpoint_capacity = capacity;
                    }
                    view->breakpoint_sets[index].path = strdup(path->u.text);
                    view->breakpoint_sets[index].arguments = NULL;
                    if (!view->breakpoint_sets[index].path) {
                        free(arguments_text);
                        vo4_json_free(root);
                        return;
                    }
                    ++view->breakpoint_count;
                }
                free(view->breakpoint_sets[index].arguments);
                view->breakpoint_sets[index].arguments = arguments_text;
            }
        }
    }
    vo4_json_free(root);
}

static const Vo4DebugLocal *find_local(const Vo4DebugView *view, const char *c_name) {
    if (!view->map || !view->have_current_function || !c_name)
        return NULL;
    for (size_t i = 0; i < vo4_debug_map_local_count(view->map); ++i) {
        const Vo4DebugLocal *local = &vo4_debug_map_locals(view->map)[i];
        if (local->function_id == view->current_function_id && local->c_name &&
            !strcmp(local->c_name, c_name))
            return local;
    }
    return NULL;
}

static void remember_struct_ref(Vo4DebugView *view, uint64_t reference,
                                const Vo4DebugLocal *local) {
    if (!reference || !local || !local->field_count)
        return;
    for (size_t i = 0; i < view->struct_ref_count; ++i)
        if (view->struct_refs[i].reference == reference)
            return;
    if (view->struct_ref_count == view->struct_ref_capacity) {
        size_t capacity = view->struct_ref_capacity ? view->struct_ref_capacity * 2 : 8;
        Vo4StructRef *refs = realloc(view->struct_refs, capacity * sizeof(*refs));
        if (!refs)
            return;
        view->struct_refs = refs;
        view->struct_ref_capacity = capacity;
    }
    view->struct_refs[view->struct_ref_count++] =
        (Vo4StructRef){reference, local};
}

static int local_is_boolean(const Vo4DebugLocal *local) {
    return local->type && !strcmp(local->type, "bool");
}

static int primitive_local_type(const char *type) {
    static const char *const names[] = {
        "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64",
        "float", "float32", "bool", "char4", "byte", "uint", "int"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (!strcmp(type, names[i]))
            return 1;
    return 0;
}

static int enum_literal_number(const char *text, long long *number) {
    while (*text == ' ')
        ++text;
    if (*text == '\'') {
        ++text;
        if (*text != '\\') {
            *number = (unsigned char)*text;
            return *text && text[1] == '\'';
        }
        ++text;
        if (*text == 'x' || *text == 'X') {
            ++text;
            char *end = NULL;
            *number = strtoll(text, &end, 16);
            return end != text && *end == '\'';
        }
        if (*text >= '0' && *text <= '7') {
            char *end = NULL;
            *number = strtoll(text, &end, 8);
            return end != text && *end == '\'';
        }
        *number = *text == '0' ? 0 : (unsigned char)*text;
        return *text && text[1] == '\'';
    }
    char *end = NULL;
    *number = strtoll(text, &end, 0);
    return end != text && (*end == '\0' || *end == ' ');
}

static int json_unsigned(const Vo4Json *value, unsigned long long *number) {
    if (!value)
        return 0;
    const char *text = value->kind == VO4_JSON_NUMBER || value->kind == VO4_JSON_STRING
        ? value->u.text : NULL;
    if (!text || !*text)
        return 0;
    char *end = NULL;
    unsigned long long parsed = strtoull(text, &end, 10);
    if (end == text || *end)
        return 0;
    *number = parsed;
    return 1;
}

static int variable_needs_prefetch(const char *type) {
    if (!type)
        return 0;
    if (!strcmp(type, "string"))
        return 1;
    if (strchr(type, '?')) {
        char base[128];
        size_t length = strlen(type);
        if (length < sizeof(base)) {
            memcpy(base, type, length + 1);
            base[length - 1] = '\0';
            return primitive_local_type(base);
        }
    }
    return 0;
}

static int translate_variables(Vo4DebugView *view, Vo4Json *root, int *is_locals_out) {
    if (!view->map || !view->have_current_function)
        return 0;
    Vo4Json *body = vo4_json_member(root, "body");
    Vo4Json *variables = vo4_json_member(body, "variables");
    if (!variables || variables->kind != VO4_JSON_ARRAY)
        return 0;
    int is_locals = 0;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        Vo4Json *name = vo4_json_member(variables->u.array.items[i], "name");
        if (name && name->kind == VO4_JSON_STRING && find_local(view, name->u.text)) {
            is_locals = 1;
            break;
        }
    }
    if (!is_locals)
        return 0;
    if (is_locals_out)
        *is_locals_out = 1;
    view->struct_ref_count = 0;
    for (size_t i = 0; i < variables->u.array.count;) {
        Vo4Json *variable = variables->u.array.items[i];
        Vo4Json *name = vo4_json_member(variable, "name");
        const Vo4DebugLocal *local = name && name->kind == VO4_JSON_STRING
            ? find_local(view, name->u.text) : NULL;
        if (!local) {
            vo4_json_array_remove(variables, i);
            continue;
        }
        Vo4Json *reference_value = vo4_json_member(variable, "variablesReference");
        unsigned long long reference = 0;
        if (local->field_count && reference_value &&
            json_unsigned(reference_value, &reference) && reference)
            remember_struct_ref(view, reference, local);
        Vo4Json *raw_type = vo4_json_member(variable, "type");
        int enum_value = raw_type && raw_type->kind == VO4_JSON_STRING &&
                         !strncmp(raw_type->u.text, "vo_enum_", 8);
        vo4_json_set(variable, "name", vo4_json_new_string(local->name));
        if (local->type)
            vo4_json_set(variable, "type", vo4_json_new_string(local->type));
        if (local_is_boolean(local)) {
            Vo4Json *value = vo4_json_member(variable, "value");
            const char *text = value && value->kind == VO4_JSON_STRING ? value->u.text : "";
            int truth = !strcmp(text, "true") || !strcmp(text, "1") ||
                        !strcmp(text, "'\\x01'") || !strcmp(text, "yes");
            vo4_json_set(variable, "value", vo4_json_new_string(truth ? "true" : "false"));
            vo4_json_set(variable, "variablesReference", vo4_json_new_number_unsigned(0));
        } else if (enum_value && local->type) {
            Vo4Json *value = vo4_json_member(variable, "value");
            long long number = 0;
            if (value && value->kind == VO4_JSON_STRING &&
                enum_literal_number(value->u.text, &number)) {
                char text[128];
                snprintf(text, sizeof(text), "%s(%lld)", local->type, number);
                vo4_json_set(variable, "value", vo4_json_new_string(text));
            }
            vo4_json_set(variable, "variablesReference", vo4_json_new_number_unsigned(0));
        } else if (local->type && primitive_local_type(local->type)) {
            vo4_json_set(variable, "variablesReference", vo4_json_new_number_unsigned(0));
        } else if (local->field_count && local->type) {
            vo4_json_set(variable, "value", vo4_json_new_string(local->type));
        }
        ++i;
    }
    return 1;
}

static Vo4Json *find_variable_by_reference(Vo4Json *root, unsigned long long reference) {
    Vo4Json *body = vo4_json_member(root, "body");
    Vo4Json *variables = vo4_json_member(body, "variables");
    if (!variables || variables->kind != VO4_JSON_ARRAY)
        return NULL;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        Vo4Json *variable = variables->u.array.items[i];
        Vo4Json *reference_value = vo4_json_member(variable, "variablesReference");
        unsigned long long value;
        if (reference_value && json_unsigned(reference_value, &value) && value == reference)
            return variable;
    }
    return NULL;
}

static int child_is_true(const char *text) {
    return !strcmp(text, "true") || !strcmp(text, "1") || !strcmp(text, "yes") ||
           !strcmp(text, "'\\x01'") || !strcmp(text, "'\\1'");
}

static int enrich_prefetched_variable(Vo4Json *target, Vo4Json *child_root) {
    Vo4Json *type = vo4_json_member(target, "type");
    Vo4Json *target_value = vo4_json_member(target, "value");
    Vo4Json *body = vo4_json_member(child_root, "body");
    Vo4Json *children = vo4_json_member(body, "variables");
    if (!type || type->kind != VO4_JSON_STRING || !children ||
        children->kind != VO4_JSON_ARRAY)
        return 0;
    const char *type_name = type->u.text;
    if (!strcmp(type_name, "string")) {
        const char *preview = NULL, *length = NULL;
        for (size_t i = 0; i < children->u.array.count; ++i) {
            Vo4Json *child = children->u.array.items[i];
            Vo4Json *name = vo4_json_member(child, "name");
            Vo4Json *value = vo4_json_member(child, "value");
            if (!name || name->kind != VO4_JSON_STRING || !value ||
                value->kind != VO4_JSON_STRING)
                continue;
            if (!strcmp(name->u.text, "bytes"))
                preview = value->u.text;
            else if (!strcmp(name->u.text, "length"))
                length = value->u.text;
        }
        if (!preview)
            return 0;
        const char *first = strchr(preview, '"');
        const char *last = strrchr(preview, '"');
        char *quoted = NULL;
        if (first && last && last > first) {
            size_t quoted_length = (size_t)(last - first + 1);
            quoted = malloc(quoted_length + 1);
            if (quoted) {
                memcpy(quoted, first, quoted_length);
                quoted[quoted_length] = '\0';
            }
        } else {
            quoted = strdup(preview);
        }
        if (!quoted)
            return 0;
        char *display = NULL;
        if (length) {
            size_t display_length = strlen(quoted) + strlen(length) + 12;
            display = malloc(display_length);
            if (display)
                snprintf(display, display_length, "%s [%s bytes]", quoted, length);
        } else {
            display = strdup(quoted);
        }
        free(quoted);
        if (!display)
            return 0;
        vo4_json_set(target, "value", vo4_json_new_string(display));
        free(display);
        vo4_json_set(target, "variablesReference", vo4_json_new_number_unsigned(0));
        return 1;
    }
    if (strchr(type_name, '?')) {
        int present = 0, have_present = 0;
        const char *present_value = NULL;
        const char *inner_value = NULL;
        for (size_t i = 0; i < children->u.array.count; ++i) {
            Vo4Json *child = children->u.array.items[i];
            Vo4Json *name = vo4_json_member(child, "name");
            Vo4Json *value = vo4_json_member(child, "value");
            if (!name || name->kind != VO4_JSON_STRING || !value ||
                value->kind != VO4_JSON_STRING)
                continue;
            if (!strcmp(name->u.text, "present")) {
                present_value = value->u.text;
                present = child_is_true(present_value);
                have_present = 1;
            } else if (!strcmp(name->u.text, "value")) {
                inner_value = value->u.text;
            }
        }
        if (!have_present)
            return 0;
        vo4_json_set(target, "value",
                     vo4_json_new_string(present ? (inner_value ? inner_value : "") : "null"));
        vo4_json_set(target, "variablesReference", vo4_json_new_number_unsigned(0));
        (void)target_value;
        return 1;
    }
    return 0;
}

static char *quoted_preview_display(const char *preview, const char *length) {
    const char *first = strchr(preview, '"');
    const char *last = strrchr(preview, '"');
    char *quoted = NULL;
    if (first && last && last > first) {
        size_t quoted_length = (size_t)(last - first + 1);
        quoted = malloc(quoted_length + 1);
        if (quoted) {
            memcpy(quoted, first, quoted_length);
            quoted[quoted_length] = '\0';
        }
    } else {
        quoted = strdup(preview);
    }
    if (!quoted)
        return NULL;
    char *display = NULL;
    if (length) {
        size_t display_length = strlen(quoted) + strlen(length) + 12;
        display = malloc(display_length);
        if (display)
            snprintf(display, display_length, "%s [%s bytes]", quoted, length);
    } else {
        display = strdup(quoted);
    }
    free(quoted);
    return display;
}

static int parse_string_children(Vo4Json *children, unsigned long long *length,
                                 unsigned long long *pointer, char **fallback) {
    const char *preview = NULL, *length_text = NULL;
    for (size_t i = 0; i < children->u.array.count; ++i) {
        Vo4Json *child = children->u.array.items[i];
        Vo4Json *name = vo4_json_member(child, "name");
        Vo4Json *value = vo4_json_member(child, "value");
        if (!name || name->kind != VO4_JSON_STRING || !value ||
            value->kind != VO4_JSON_STRING)
            continue;
        if (!strcmp(name->u.text, "bytes"))
            preview = value->u.text;
        else if (!strcmp(name->u.text, "length"))
            length_text = value->u.text;
    }
    if (!preview || !length_text)
        return 0;
    char *end = NULL;
    *length = strtoull(length_text, &end, 10);
    if (end == length_text || *end)
        return 0;
    end = NULL;
    *pointer = strtoull(preview, &end, 0);
    if (end == preview)
        *pointer = 0;
    *fallback = quoted_preview_display(preview, length_text);
    return *fallback != NULL;
}

static int valid_utf8(const unsigned char *text, size_t length) {
    size_t i = 0;
    while (i < length) {
        unsigned char c = text[i++];
        unsigned need, minimum;
        unsigned codepoint;
        if (c < 0x80)
            continue;
        if ((c & 0xe0) == 0xc0) {
            need = 1; codepoint = c & 0x1f; minimum = 0x80;
        } else if ((c & 0xf0) == 0xe0) {
            need = 2; codepoint = c & 0x0f; minimum = 0x800;
        } else if ((c & 0xf8) == 0xf0) {
            need = 3; codepoint = c & 0x07; minimum = 0x10000;
        } else {
            return 0;
        }
        if (i + need > length)
            return 0;
        for (unsigned j = 0; j < need; ++j) {
            unsigned char continuation = text[i++];
            if ((continuation & 0xc0) != 0x80)
                return 0;
            codepoint = (codepoint << 6) | (continuation & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff))
            return 0;
    }
    return 1;
}

static char *render_string_bytes(const unsigned char *data, size_t count,
                                 unsigned long long full_length) {
    int utf8 = valid_utf8(data, count);
    size_t capacity = count * 4 + 80;
    char *result = malloc(capacity);
    if (!result)
        return NULL;
    size_t used = 0;
    result[used++] = '"';
    for (size_t i = 0; i < count; ++i) {
        unsigned char c = data[i];
        if (utf8 && c >= 0x80) {
            if (used + 2 >= capacity) {
                free(result);
                return NULL;
            }
            result[used++] = (char)c;
        } else if (c == '"' || c == '\\') {
            result[used++] = '\\';
            result[used++] = (char)c;
        } else if (c == '\n') {
            result[used++] = '\\'; result[used++] = 'n';
        } else if (c == '\r') {
            result[used++] = '\\'; result[used++] = 'r';
        } else if (c == '\t') {
            result[used++] = '\\'; result[used++] = 't';
        } else if (c >= 0x20 && c <= 0x7e) {
            result[used++] = (char)c;
        } else {
            if (used + 4 >= capacity) {
                free(result);
                return NULL;
            }
            int written = snprintf(result + used, capacity - used, "\\x%02x", c);
            if (written < 0)
                return NULL;
            used += (size_t)written;
        }
    }
    result[used++] = '"';
    snprintf(result + used, capacity - used, " [%llu bytes%s]", full_length,
             utf8 ? "" : ", escaped");
    return result;
}

static int base64_value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static unsigned char *decode_base64(const char *text, size_t *output_length) {
    size_t length = strlen(text);
    if (length % 4)
        return NULL;
    unsigned char *output = malloc(length / 4 * 3 + 1);
    if (!output)
        return NULL;
    size_t used = 0;
    for (size_t i = 0; i < length; i += 4) {
        int values[4];
        for (int j = 0; j < 4; ++j) {
            char c = text[i + (size_t)j];
            values[j] = c == '=' ? -2 : base64_value(c);
            if (values[j] < 0 && !(c == '=' && j >= 2))
                goto fail;
            if (values[j] == -2 && j < 2)
                goto fail;
        }
        unsigned triple = ((unsigned)values[0] << 18) | ((unsigned)values[1] << 12);
        if (values[2] >= 0) triple |= (unsigned)values[2] << 6;
        if (values[3] >= 0) triple |= (unsigned)values[3];
        output[used++] = (unsigned char)(triple >> 16);
        if (values[2] >= 0) output[used++] = (unsigned char)(triple >> 8);
        if (values[3] >= 0) output[used++] = (unsigned char)triple;
    }
    *output_length = used;
    return output;
fail:
    free(output);
    return NULL;
}

static int enrich_struct_variable(Vo4Json *child_root, const Vo4DebugLocal *local) {
    Vo4Json *body = vo4_json_member(child_root, "body");
    Vo4Json *children = vo4_json_member(body, "variables");
    if (!children || children->kind != VO4_JSON_ARRAY)
        return 0;
    for (size_t i = 0; i < children->u.array.count;) {
        Vo4Json *child = children->u.array.items[i];
        Vo4Json *name = vo4_json_member(child, "name");
        const Vo4DebugField *field = NULL;
        if (name && name->kind == VO4_JSON_STRING) {
            for (size_t j = 0; j < local->field_count; ++j)
                if (local->fields[j].c_name &&
                    !strcmp(local->fields[j].c_name, name->u.text)) {
                    field = &local->fields[j];
                    break;
                }
        }
        if (!field) {
            vo4_json_array_remove(children, i);
            continue;
        }
        vo4_json_set(child, "name", vo4_json_new_string(field->name));
        vo4_json_set(child, "type", vo4_json_new_string(field->type));
        if (primitive_local_type(field->type))
            vo4_json_set(child, "variablesReference", vo4_json_new_number_unsigned(0));
        ++i;
    }
    return 1;
}

static int start_prefetch(Vo4DebugView *view, Vo4Json *root, char *error,
                          size_t error_capacity) {
    if (!view->writer || view->pending)
        return 0;
    Vo4Json *body = vo4_json_member(root, "body");
    Vo4Json *variables = vo4_json_member(body, "variables");
    if (!variables || variables->kind != VO4_JSON_ARRAY)
        return 0;
    size_t needed = 0;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        Vo4Json *variable = variables->u.array.items[i];
        Vo4Json *type = vo4_json_member(variable, "type");
        Vo4Json *reference = vo4_json_member(variable, "variablesReference");
        unsigned long long number;
        if (type && type->kind == VO4_JSON_STRING &&
            variable_needs_prefetch(type->u.text) && reference &&
            json_unsigned(reference, &number) && number)
            ++needed;
    }
    if (!needed)
        return 0;
    Vo4PendingPrefetch *pending = calloc(1, sizeof(*pending));
    if (!pending)
        return -1;
    pending->queries = calloc(needed, sizeof(*pending->queries));
    if (!pending->queries) {
        free(pending);
        return -1;
    }
    pending->root = root;
    view->pending = pending;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        Vo4Json *variable = variables->u.array.items[i];
        Vo4Json *type = vo4_json_member(variable, "type");
        Vo4Json *reference = vo4_json_member(variable, "variablesReference");
        unsigned long long number;
        if (!type || type->kind != VO4_JSON_STRING ||
            !variable_needs_prefetch(type->u.text) || !reference ||
            !json_unsigned(reference, &number) || !number)
            continue;
        unsigned long long sequence = view->next_sequence++;
        pending->queries[pending->count++] = (Vo4PendingQuery){sequence, number};
        char request[256];
        int length = snprintf(request, sizeof(request),
                              "{\"seq\":%llu,\"type\":\"request\",\"command\":\"variables\","
                              "\"arguments\":{\"variablesReference\":%llu}}",
                              sequence, number);
        if (length < 0 || (size_t)length >= sizeof(request) ||
            !view->writer(view->writer_context, request, (size_t)length)) {
            view_error(error, error_capacity, "cannot query debugger child values");
            view->pending = NULL;
            pending->root = NULL;
            free(pending->queries);
            free(pending);
            return -1;
        }
    }
    return 1;
}

static int consume_prefetch(Vo4DebugView *view, Vo4Json *root, Vo4Json **completed,
                            char *error, size_t error_capacity) {
    if (!view->pending)
        return 0;
    Vo4Json *request_seq = vo4_json_member(root, "request_seq");
    unsigned long long sequence;
    if (!json_unsigned(request_seq, &sequence))
        return 0;
    size_t index = 0;
    while (index < view->pending->count &&
           view->pending->queries[index].sequence != sequence)
        ++index;
    if (index == view->pending->count)
        return 0;
    Vo4PendingQuery *query = &view->pending->queries[index];
    Vo4Json *target = find_variable_by_reference(view->pending->root, query->reference);
    if (!target) {
        view_error(error, error_capacity, "missing debugger variable for child query");
        return -1;
    }
    int resolved = 0;
    if (query->kind == 2) {
        if (!query->local || !enrich_struct_variable(root, query->local)) {
            view_error(error, error_capacity, "unsupported debugger aggregate layout");
            return -1;
        }
        resolved = 1;
    } else if (query->kind == 0) {
        Vo4Json *type = vo4_json_member(target, "type");
        Vo4Json *body = vo4_json_member(root, "body");
        Vo4Json *children = vo4_json_member(body, "variables");
        if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "string") &&
            children && children->kind == VO4_JSON_ARRAY) {
            unsigned long long length = 0, pointer = 0;
            char *fallback = NULL;
            if (parse_string_children(children, &length, &pointer, &fallback)) {
                unsigned long long read_count = length > 65536 ? 65536 : length;
                if (length == 0) {
                    vo4_json_set(target, "value", vo4_json_new_string("\"\" [0 bytes]"));
                    vo4_json_set(target, "variablesReference", vo4_json_new_number_unsigned(0));
                    free(fallback);
                    resolved = 1;
                } else if (pointer && read_count) {
                    unsigned long long next = view->next_sequence++;
                    query->kind = 1;
                    query->sequence = next;
                    query->length = length;
                    query->fallback = fallback;
                    char request[320];
                    int written = snprintf(request, sizeof(request),
                        "{\"seq\":%llu,\"type\":\"request\",\"command\":\"readMemory\","
                        "\"arguments\":{\"memoryReference\":\"0x%llx\",\"count\":%llu}}",
                        next, pointer, read_count);
                    if (written < 0 || (size_t)written >= sizeof(request) ||
                        !view->writer(view->writer_context, request, (size_t)written)) {
                        view_error(error, error_capacity, "cannot query debugger string bytes");
                        return -1;
                    }
                    return 1;
                } else {
                    vo4_json_set(target, "value", vo4_json_new_string(fallback));
                    vo4_json_set(target, "variablesReference", vo4_json_new_number_unsigned(0));
                    free(fallback);
                    resolved = 1;
                }
            }
        }
        if (!resolved) {
            if (!enrich_prefetched_variable(target, root)) {
                view_error(error, error_capacity, "unsupported debugger child value layout");
                return -1;
            }
            resolved = 1;
        }
    } else {
        const char *data = NULL;
        Vo4Json *success = vo4_json_member(root, "success");
        Vo4Json *body = vo4_json_member(root, "body");
        Vo4Json *bytes_json = vo4_json_member(body, "data");
        unsigned long long expected = query->length > 65536 ? 65536 : query->length;
        unsigned char *decoded = NULL;
        size_t decoded_length = 0;
        if ((!success || success->kind != VO4_JSON_BOOL || success->u.boolean) &&
            bytes_json && bytes_json->kind == VO4_JSON_STRING) {
            data = bytes_json->u.text;
            decoded = decode_base64(data, &decoded_length);
        }
        char *display = NULL;
        if (decoded && decoded_length == expected)
            display = render_string_bytes(decoded, decoded_length, query->length);
        else if (query->fallback)
            display = strdup(query->fallback);
        free(decoded);
        if (!display) {
            view_error(error, error_capacity, "could not decode debugger string bytes");
            return -1;
        }
        vo4_json_set(target, "value", vo4_json_new_string(display));
        vo4_json_set(target, "variablesReference", vo4_json_new_number_unsigned(0));
        free(display);
        resolved = 1;
    }
    if (resolved) {
        free(query->fallback);
        for (size_t i = index + 1; i < view->pending->count; ++i)
            view->pending->queries[i - 1] = view->pending->queries[i];
        --view->pending->count;
    }
    if (view->pending->count)
        return 1;
    *completed = view->pending->root;
    free(view->pending->queries);
    free(view->pending);
    view->pending = NULL;
    return 2;
}

static int source_paths_equal(const char *left, const char *right) {
    while (*left && *right) {
        char a = *left == '\\' ? '/' : *left;
        char b = *right == '\\' ? '/' : *right;
#ifdef _WIN32
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
#endif
        if (a != b)
            return 0;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static int frame_is_source_visible(Vo4DebugView *view, Vo4Json *frame) {
    Vo4Json *source = vo4_json_member(frame, "source");
    Vo4Json *path = vo4_json_member(source, "path");
    Vo4Json *line_value = vo4_json_member(frame, "line");
    unsigned long long line;
    if (!path || path->kind != VO4_JSON_STRING || !line_value ||
        !json_unsigned(line_value, &line) || !line)
        return 0;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < vo4_debug_map_source_count(view->map); ++i)
        if (vo4_debug_map_sources(view->map)[i].path &&
            source_paths_equal(vo4_debug_map_sources(view->map)[i].path, path->u.text)) {
            source_id = i;
            break;
        }
    if (source_id == (size_t)-1)
        return 0;
    FILE *file = fopen(path->u.text, "rb");
    if (!file)
        return 1;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size < 0) {
        fclose(file);
        return 1;
    }
    char *text = malloc((size_t)size + 1);
    if (!text || fread(text, 1, (size_t)size, file) != (size_t)size) {
        free(text);
        fclose(file);
        return 1;
    }
    fclose(file);
    int visible = 0;
    for (size_t i = 0; i < vo4_debug_map_statement_count(view->map); ++i) {
        const Vo4DebugStatement *statement = &vo4_debug_map_statements(view->map)[i];
        if (statement->source_id != source_id || statement->synthetic)
            continue;
        size_t begin = statement->begin <= (uint64_t)size ? (size_t)statement->begin : (size_t)size;
        size_t end = statement->end <= (uint64_t)size ? (size_t)statement->end : (size_t)size;
        unsigned long long begin_line = 1, end_line = 1;
        for (size_t j = 0; j < begin; ++j)
            begin_line += text[j] == '\n';
        for (size_t j = 0; j < end; ++j)
            end_line += text[j] == '\n';
        if (line >= begin_line && line <= end_line) {
            visible = 1;
            break;
        }
    }
    free(text);
    return visible;
}

static int frame_same_as_previous_origin(Vo4DebugView *view, Vo4Json *frame) {
    const char *source_path = view->step_request_kind == VO4_STEP_OUT &&
        view->last_caller_source ? view->last_caller_source : view->last_visible_source;
    unsigned long long origin_line = view->step_request_kind == VO4_STEP_OUT &&
        view->last_caller_source ? view->last_caller_line : view->last_visible_line;
    if (!source_path)
        return 0;
    Vo4Json *line_value = vo4_json_member(frame, "line");
    Vo4Json *source = vo4_json_member(frame, "source");
    Vo4Json *path = vo4_json_member(source, "path");
    unsigned long long line;
    return line_value && json_unsigned(line_value, &line) &&
           line == origin_line && path &&
           path->kind == VO4_JSON_STRING &&
           source_paths_equal(source_path, path->u.text);
}

static char *read_source_file(const char *path, size_t *length) {
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size < 0) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)size + 1);
    if (!text || fread(text, 1, (size_t)size, file) != (size_t)size) {
        free(text);
        fclose(file);
        return NULL;
    }
    fclose(file);
    text[size] = '\0';
    *length = (size_t)size;
    return text;
}

static unsigned long long line_at_offset(const char *text, size_t length,
                                         unsigned long long offset) {
    if (offset > length)
        offset = length;
    unsigned long long line = 1;
    for (size_t i = 0; i < offset; ++i)
        line += text[i] == '\n';
    return line;
}

static int view_current_line_is_throw(Vo4DebugView *view) {
    if (!view->last_visible_source || !view->last_visible_line)
        return 0;
    size_t length = 0;
    char *text = read_source_file(view->last_visible_source, &length);
    if (!text)
        return 0;
    size_t start = 0;
    unsigned long long line = 1;
    while (line < view->last_visible_line && start < length) {
        if (text[start++] == '\n')
            ++line;
    }
    size_t end = start;
    while (end < length && text[end] != '\n')
        ++end;
    int is_throw = 0;
    for (size_t i = start; i + 5 <= end; ++i)
        if (!memcmp(text + i, "throw", 5)) {
            is_throw = 1;
            break;
        }
    free(text);
    return is_throw;
}

static int collect_throw_handler_lines(Vo4DebugView *view, unsigned long long **lines_out) {
    if (!view->last_visible_source)
        return 0;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < vo4_debug_map_source_count(view->map); ++i)
        if (vo4_debug_map_sources(view->map)[i].path &&
            source_paths_equal(vo4_debug_map_sources(view->map)[i].path,
                               view->last_visible_source)) {
            source_id = i;
            break;
        }
    if (source_id == (size_t)-1)
        return 0;
    size_t length = 0;
    char *text = read_source_file(view->last_visible_source, &length);
    if (!text)
        return 0;
    unsigned long long *lines = calloc(vo4_debug_map_handler_count(view->map), sizeof(*lines));
    if (!lines) {
        free(text);
        return 0;
    }
    size_t count = 0;
    for (size_t i = 0; i < vo4_debug_map_handler_count(view->map); ++i) {
        const Vo4DebugHandler *handler = &vo4_debug_map_handlers(view->map)[i];
        if (handler->source_id != source_id)
            continue;
        unsigned long long try_begin = line_at_offset(text, length, handler->try_begin);
        unsigned long long try_end = line_at_offset(text, length, handler->try_end);
        int enclosed = 0;
        for (size_t f = 0; f < view->last_frame_count; ++f) {
            if (!source_paths_equal(view->last_visible_source,
                                    view->last_frames[f].path))
                continue;
            if (view->last_frames[f].line >= try_begin &&
                view->last_frames[f].line <= try_end) {
                enclosed = 1;
                break;
            }
        }
        if (!enclosed)
            continue;
        unsigned long long begin = line_at_offset(text, length, handler->begin);
        if (!begin)
            continue;
        int duplicate = 0;
        for (size_t j = 0; j < count; ++j)
            if (lines[j] == begin)
                duplicate = 1;
        if (!duplicate)
            lines[count++] = begin;
    }
    free(text);
    if (!count) {
        free(lines);
        return 0;
    }
    *lines_out = lines;
    return (int)count;
}

static Vo4BreakpointSet *find_breakpoint_set(Vo4DebugView *view, const char *path) {
    for (size_t i = 0; i < view->breakpoint_count; ++i)
        if (source_paths_equal(view->breakpoint_sets[i].path, path))
            return &view->breakpoint_sets[i];
    return NULL;
}

static int send_set_breakpoints(Vo4DebugView *view, const char *path,
                                const char *breakpoints, int replace_user_set,
                                unsigned long long *sequence_out,
                                char *error, size_t error_capacity) {
    char request[2048];
    int length;
    unsigned long long sequence = view->next_sequence++;
    if (replace_user_set) {
        length = snprintf(request, sizeof(request),
            "{\"seq\":%llu,\"type\":\"request\",\"command\":\"setBreakpoints\","
            "\"arguments\":%s}", sequence, breakpoints);
    } else {
        Vo4Json *path_value = vo4_json_new_string(path);
        char *path_json = NULL;
        size_t path_length = 0;
        int ok = path_value && vo4_json_serialize(path_value, &path_json, &path_length);
        vo4_json_free(path_value);
        if (!ok || path_length + strlen(breakpoints) + 200 >= sizeof(request)) {
            free(path_json);
            view_error(error, error_capacity, "cannot build temporary breakpoint request");
            return 0;
        }
        length = snprintf(request, sizeof(request),
            "{\"seq\":%llu,\"type\":\"request\",\"command\":\"setBreakpoints\","
            "\"arguments\":{\"source\":{\"path\":%s},\"breakpoints\":%s}}",
            sequence, path_json, breakpoints);
        free(path_json);
    }
    if (length < 0 || (size_t)length >= sizeof(request) ||
        !view->writer(view->writer_context, request, (size_t)length)) {
        view_error(error, error_capacity, "cannot send temporary breakpoint request");
        return 0;
    }
    *sequence_out = sequence;
    return 1;
}

int vo4_debug_view_redirect_step_request(Vo4DebugView *view, const char *body,
                                         size_t length, char **rewritten,
                                         size_t *rewritten_length,
                                         char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || view->raw_c || view->throw_state || !body)
        return 0;
    char parse_error[128];
    Vo4Json *root = vo4_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return 0;
    Vo4Json *command = vo4_json_member(root, "command");
    int is_step = command && command->kind == VO4_JSON_STRING &&
        (!strcmp(command->u.text, "next") || !strcmp(command->u.text, "stepIn") ||
         !strcmp(command->u.text, "stepOut"));
    if (!is_step || !view_current_line_is_throw(view)) {
        vo4_json_free(root);
        return 0;
    }
    unsigned long long *handlers = NULL;
    int handler_count = collect_throw_handler_lines(view, &handlers);
    if (!handler_count) {
        vo4_json_free(root);
        return 0;
    }
    Vo4BreakpointSet *stored = find_breakpoint_set(view, view->last_visible_source);
    char *original_breakpoints = NULL;
    char *stored_path_json = NULL;
    if (stored) {
        Vo4Json *args = vo4_json_parse(stored->arguments, strlen(stored->arguments),
                                       parse_error, sizeof(parse_error));
        Vo4Json *points = args ? vo4_json_member(args, "breakpoints") : NULL;
        if (points) {
            size_t ignored = 0;
            vo4_json_serialize(points, &original_breakpoints, &ignored);
        }
        if (!original_breakpoints)
            original_breakpoints = strdup("[]");
        vo4_json_free(args);
    } else {
        original_breakpoints = strdup("[]");
    }
    if (!original_breakpoints) {
        free(handlers);
        vo4_json_free(root);
        return -1;
    }
    size_t base_length = strlen(original_breakpoints);
    if (base_length < 2 || original_breakpoints[base_length - 1] != ']') {
        free(original_breakpoints);
        free(handlers);
        vo4_json_free(root);
        return -1;
    }
    int had_original = 0;
    for (size_t i = 1; i + 1 < base_length; ++i)
        if (original_breakpoints[i] != ' ' && original_breakpoints[i] != '\t' &&
            original_breakpoints[i] != '\n' && original_breakpoints[i] != '\r') {
            had_original = 1;
            break;
        }
    size_t merged_capacity = base_length + (size_t)handler_count * 48 + 16;
    char *merged = malloc(merged_capacity);
    if (!merged) {
        free(original_breakpoints);
        free(handlers);
        vo4_json_free(root);
        return -1;
    }
    memcpy(merged, original_breakpoints, base_length - 1);
    size_t used = base_length - 1;
    if (had_original)
        merged[used++] = ',';
    for (int i = 0; i < handler_count; ++i) {
        int written = snprintf(merged + used, merged_capacity - used,
                               "%s{\"line\":%llu}", i ? "," : "", handlers[i]);
        if (written < 0 || (size_t)written >= merged_capacity - used) {
            free(merged);
            free(original_breakpoints);
            free(handlers);
            vo4_json_free(root);
            return -1;
        }
        used += (size_t)written;
    }
    merged[used++] = ']';
    merged[used] = '\0';
    free(original_breakpoints);
    free(handlers);
    const char *breakpoint_path = stored ? stored->path : view->last_visible_source;
    (void)stored_path_json;
    unsigned long long sequence = 0;
    if (!send_set_breakpoints(view, breakpoint_path, merged, 0,
                              &sequence, error, error_capacity)) {
        free(merged);
        vo4_json_free(root);
        return -1;
    }
    free(merged);
    free(view->throw_source_path);
    free(view->throw_restore_args);
    view->throw_source_path = strdup(breakpoint_path);
    view->throw_restore_args = stored ? strdup(stored->arguments) : NULL;
    if (!view->throw_source_path) {
        vo4_json_free(root);
        return -1;
    }
    view->throw_wait_sequence = sequence;
    view->throw_state = 1;
    vo4_json_set(root, "command", vo4_json_new_string("continue"));
    char *continue_text = NULL;
    size_t continue_length = 0;
    if (!vo4_json_serialize(root, &continue_text, &continue_length)) {
        vo4_json_free(root);
        return -1;
    }
    vo4_json_free(root);
    *rewritten = continue_text;
    *rewritten_length = continue_length;
    return 1;
}

static int send_step_request(Vo4DebugView *view, const char *command,
                             int with_frame, unsigned long long *sequence_out,
                             char *error, size_t error_capacity) {
    unsigned long long sequence = view->next_sequence++;
    char request[320];
    int length;
    if (with_frame)
        length = snprintf(request, sizeof(request),
            "{\"seq\":%llu,\"type\":\"request\",\"command\":\"%s\","
            "\"arguments\":{\"threadId\":%llu,\"startFrame\":0,\"levels\":1}}",
            sequence, command, view->step_thread_id);
    else
        length = snprintf(request, sizeof(request),
            "{\"seq\":%llu,\"type\":\"request\",\"command\":\"%s\","
            "\"arguments\":{\"threadId\":%llu}}",
            sequence, command, view->step_thread_id);
    if (length < 0 || (size_t)length >= sizeof(request) ||
        !view->writer(view->writer_context, request, (size_t)length)) {
        view_error(error, error_capacity, "cannot issue debugger step query");
        return 0;
    }
    *sequence_out = sequence;
    return 1;
}

int vo4_debug_view_translate(Vo4DebugView *view, const char *body, size_t length,
                             char **rewritten, size_t *rewritten_length,
                             char *error, size_t error_capacity) {
    if (!view || !body || !rewritten || !rewritten_length) {
        view_error(error, error_capacity, "invalid debug-view input");
        return -1;
    }
    *rewritten = NULL;
    *rewritten_length = 0;
    if (view->raw_c)
        return 0;
    Vo4Json *root = vo4_json_parse(body, length, error, error_capacity);
    if (!root)
        return -1;
    if (view->throw_wait_sequence) {
        Vo4Json *request_seq = vo4_json_member(root, "request_seq");
        unsigned long long sequence;
        if (request_seq && json_unsigned(request_seq, &sequence) &&
            sequence == view->throw_wait_sequence) {
            view->throw_wait_sequence = 0;
            int stage = view->throw_state;
            if (stage == 1) {
                view->throw_state = 2;
                vo4_json_free(root);
                return 2;
            }
            if (stage == 3) {
                view->throw_state = 0;
                view->step_request_kind = VO4_STEP_NONE;
                view->step_filtering = 0;
                char *event_text = view->throw_event;
                size_t event_length = view->throw_event_length;
                view->throw_event = NULL;
                view->throw_event_length = 0;
                vo4_json_free(root);
                if (!event_text) {
                    view_error(error, error_capacity, "missing throw handler stop event");
                    return -1;
                }
                *rewritten = event_text;
                *rewritten_length = event_length;
                return 1;
            }
        }
    }
    if (view->step_wait_sequence) {
        Vo4Json *request_seq = vo4_json_member(root, "request_seq");
        unsigned long long sequence;
        if (request_seq && json_unsigned(request_seq, &sequence) &&
            sequence == view->step_wait_sequence) {
            view->step_wait_sequence = 0;
            int stage = view->step_wait_stage;
            view->step_wait_stage = 0;
            if (stage == 2) {
                vo4_json_free(root);
                return 2;
            }
            if (stage == 1) {
                Vo4Json *body = vo4_json_member(root, "body");
                Vo4Json *frames = vo4_json_member(body, "stackFrames");
                Vo4Json *top = frames && frames->kind == VO4_JSON_ARRAY &&
                    frames->u.array.count ? frames->u.array.items[0] : NULL;
                int visible = top && frame_is_source_visible(view, top);
                int same_origin_out = visible &&
                    view->step_request_kind == VO4_STEP_OUT &&
                    frame_same_as_previous_origin(view, top);
                int same_origin_in = visible &&
                    view->step_request_kind == VO4_STEP_IN &&
                    frame_same_as_previous_origin(view, top);
                if (visible && !same_origin_out && !same_origin_in) {
                    view->step_request_kind = VO4_STEP_NONE;
                    view->step_filtering = 0;
                    char *event_text = view->step_event;
                    size_t event_length = view->step_event_length;
                    view->step_event = NULL;
                    view->step_event_length = 0;
                    vo4_json_free(root);
                    if (!event_text) {
                        view_error(error, error_capacity, "missing held step event");
                        return -1;
                    }
                    *rewritten = event_text;
                    *rewritten_length = event_length;
                    return 1;
                }
                unsigned long long next_sequence = 0;
                const char *auto_command = view->step_request_kind == VO4_STEP_IN
                    ? "stepIn" : "next";
                if (!send_step_request(view, auto_command, 0, &next_sequence,
                                       error, error_capacity)) {
                    vo4_json_free(root);
                    return -1;
                }
                view->step_wait_sequence = next_sequence;
                view->step_wait_stage = 2;
                vo4_json_free(root);
                return 2;
            }
        }
    }
    if (view->pending) {
        Vo4Json *completed = NULL;
        int consumed = consume_prefetch(view, root, &completed, error, error_capacity);
        if (consumed < 0) {
            vo4_json_free(root);
            return -1;
        }
        if (consumed == 1) {
            vo4_json_free(root);
            return 2;
        }
        if (consumed == 2) {
            vo4_json_free(root);
            char *text = NULL;
            size_t text_length = 0;
            int serialized = vo4_json_serialize(completed, &text, &text_length);
            vo4_json_free(completed);
            if (!serialized) {
                view_error(error, error_capacity, "cannot serialize translated DAP response");
                return -1;
            }
            *rewritten = text;
            *rewritten_length = text_length;
            return 1;
        }
    }
    Vo4Json *type = vo4_json_member(root, "type");
    Vo4Json *command = vo4_json_member(root, "command");
    Vo4Json *event = vo4_json_member(root, "event");
    if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "event") &&
        event && event->kind == VO4_JSON_STRING && !strcmp(event->u.text, "stopped") &&
        view->throw_state == 2) {
        Vo4Json *body = vo4_json_member(root, "body");
        vo4_json_set(body, "reason", vo4_json_new_string("step"));
        char *event_text = NULL;
        size_t event_length = 0;
        if (!vo4_json_serialize(root, &event_text, &event_length)) {
            view_error(error, error_capacity, "cannot hold throw handler stop event");
            vo4_json_free(root);
            return -1;
        }
        free(view->throw_event);
        view->throw_event = event_text;
        view->throw_event_length = event_length;
        unsigned long long restore_sequence = 0;
        int sent = view->throw_restore_args
            ? send_set_breakpoints(view, view->throw_source_path,
                                   view->throw_restore_args, 1, &restore_sequence,
                                   error, error_capacity)
            : send_set_breakpoints(view, view->throw_source_path, "[]", 0,
                                   &restore_sequence, error, error_capacity);
        if (!sent) {
            vo4_json_free(root);
            return -1;
        }
        view->throw_state = 3;
        view->throw_wait_sequence = restore_sequence;
        vo4_json_free(root);
        return 2;
    }
    if (type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "event") &&
        event && event->kind == VO4_JSON_STRING && !strcmp(event->u.text, "stopped") &&
        view->step_request_kind != VO4_STEP_NONE) {
        Vo4Json *body = vo4_json_member(root, "body");
        Vo4Json *reason = vo4_json_member(body, "reason");
        if (reason && reason->kind == VO4_JSON_STRING && !strcmp(reason->u.text, "step")) {
            char *event_text = NULL;
            size_t event_length = 0;
            if (!vo4_json_serialize(root, &event_text, &event_length)) {
                view_error(error, error_capacity, "cannot hold translated DAP step event");
                vo4_json_free(root);
                return -1;
            }
            free(view->step_event);
            view->step_event = event_text;
            view->step_event_length = event_length;
            Vo4Json *thread = vo4_json_member(body, "threadId");
            if (thread && json_unsigned(thread, &view->step_thread_id)) {
                /* Keep the thread chosen by the stopped event. */
            }
            unsigned long long query_sequence = 0;
            if (!send_step_request(view, "stackTrace", 1, &query_sequence,
                                   error, error_capacity)) {
                vo4_json_free(root);
                return -1;
            }
            view->step_wait_sequence = query_sequence;
            view->step_wait_stage = 1;
            view->step_filtering = 1;
            vo4_json_free(root);
            return 2;
        }
        view->step_request_kind = VO4_STEP_NONE;
        view->step_filtering = 0;
    }
    int changed = 0;
    if (view->have_active_reference && type && type->kind == VO4_JSON_STRING &&
        !strcmp(type->u.text, "response") && command &&
        command->kind == VO4_JSON_STRING && !strcmp(command->u.text, "variables")) {
        const Vo4DebugLocal *struct_local = NULL;
        for (size_t i = 0; i < view->struct_ref_count; ++i)
            if (view->struct_refs[i].reference == view->active_variables_reference) {
                struct_local = view->struct_refs[i].local;
                break;
            }
        view->have_active_reference = 0;
        if (struct_local && enrich_struct_variable(root, struct_local))
            changed = 1;
    }
    int locals = 0;
    if (!changed && type && type->kind == VO4_JSON_STRING && !strcmp(type->u.text, "response") &&
        command && command->kind == VO4_JSON_STRING) {
        if (!strcmp(command->u.text, "stackTrace"))
            changed = translate_stack_trace(view, root);
        else if (!strcmp(command->u.text, "variables"))
            changed = translate_variables(view, root, &locals);
    }
    if (changed && locals) {
        int prefetched = start_prefetch(view, root, error, error_capacity);
        if (prefetched < 0) {
            vo4_json_free(root);
            return -1;
        }
        if (prefetched == 1)
            return 2;
    }
    if (!changed) {
        vo4_json_free(root);
        return 0;
    }
    char *text = NULL;
    size_t text_length = 0;
    int serialized = vo4_json_serialize(root, &text, &text_length);
    vo4_json_free(root);
    if (!serialized) {
        view_error(error, error_capacity, "cannot serialize translated DAP response");
        return -1;
    }
    *rewritten = text;
    *rewritten_length = text_length;
    return 1;
}
