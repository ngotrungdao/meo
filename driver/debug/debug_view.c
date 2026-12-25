#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif
#endif
#include "debug_view.h"
#include "debug_evaluate.h"
#include "../common/json.h"
#include "../../compiler/include/meo_debug_map.h"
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
    const MeoDebugLocal *local;
} MeoPendingQuery;

typedef struct {
    MeoJson *root;
    MeoPendingQuery *queries;
    size_t count;
} MeoPendingPrefetch;

typedef struct {
    uint64_t reference;
    const MeoDebugLocal *local;
} MeoStructRef;

typedef struct {
    unsigned long long sequence;
    const MeoDebugLocal *local;
    const MeoDebugField *field;
    char *source_expression;
    char *rejection;
} MeoEvaluatePending;

typedef struct {
    char *path;
    char *arguments;
} MeoBreakpointSet;

typedef struct {
    char *path;
    unsigned long long line;
} MeoFrameLocation;

enum {
    MEO_STEP_NONE = 0,
    MEO_STEP_NEXT = 1,
    MEO_STEP_IN = 2,
    MEO_STEP_OUT = 3
};

struct MeoDebugView {
    MeoDebugMap *map;
    int raw_c;
    volatile uint32_t current_function_id;
    volatile int have_current_function;
    uint64_t *frame_ids;
    uint32_t *frame_functions;
    size_t frame_count, frame_capacity;
    MeoDebugViewWriter writer;
    void *writer_context;
    MeoPendingPrefetch *pending;
    unsigned long long next_sequence;
    MeoStructRef *struct_refs;
    size_t struct_ref_count, struct_ref_capacity;
    MeoEvaluatePending *evaluations;
    size_t evaluation_count, evaluation_capacity;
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
    MeoBreakpointSet *breakpoint_sets;
    size_t breakpoint_count, breakpoint_capacity;
    int throw_state; /* 1=set temp, 2=wait handler, 3=restore temp */
    unsigned long long throw_wait_sequence;
    char *throw_event;
    size_t throw_event_length;
    char *throw_source_path;
    char *throw_restore_args;
    MeoFrameLocation *last_frames;
    size_t last_frame_count, last_frame_capacity;
    int stop_on_throw;
    int stop_on_uncaught;
    unsigned long long exception_check_sequence;
    char *exception_event;
    size_t exception_event_length;
    int has_last_exception;
    char *last_exception_type;
    char *last_exception_path;
    char *last_exception_message;
    unsigned long long last_exception_line;
    unsigned long long exception_info_request_seq;
    char *last_exception_frames;
    char *last_exception_awaits;
    char *last_exception_runtime_trace;
    int exception_hook_dirty;
    int pending_exception_valid;
    char *pending_exception_type;
    char *pending_exception_path;
    unsigned long long pending_exception_line;
    char *pending_exception_message;
    char *pending_exception_awaits;
    char *pending_exception_runtime_trace;
    char *debug_output_buffer;
    size_t debug_output_length, debug_output_capacity;
};

static void view_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || !capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}

static int json_unsigned(const MeoJson *value, unsigned long long *number);
static char *read_source_file(const char *path, size_t *length);
static unsigned long long line_at_offset(const char *text, size_t length,
                                         unsigned long long offset);
static int source_paths_equal(const char *left, const char *right);
static const char *canonical_source_path(MeoDebugView *view, const char *path);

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

MeoDebugView *meo_debug_view_create(const char *map_path, char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    MeoDebugView *view = calloc(1, sizeof(*view));
    if (!view)
        return NULL;
    const char *raw = getenv("MEO_DEBUG_RAW_C");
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
    view->map = meo_debug_map_read(text, length, error, error_capacity);
    free(text);
    if (!view->map) {
        free(view);
        return NULL;
    }
    return view;
}

void meo_debug_view_destroy(MeoDebugView *view) {
    if (!view)
        return;
    meo_debug_map_destroy(view->map);
    free(view->frame_ids);
    free(view->frame_functions);
    for (size_t i = 0; i < view->evaluation_count; ++i) {
        free(view->evaluations[i].source_expression);
        free(view->evaluations[i].rejection);
    }
    free(view->evaluations);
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
    free(view->exception_event);
    free(view->last_exception_type);
    free(view->last_exception_path);
    free(view->last_exception_message);
    free(view->last_exception_frames);
    free(view->last_exception_awaits);
    free(view->last_exception_runtime_trace);
    free(view->pending_exception_type);
    free(view->pending_exception_path);
    free(view->pending_exception_message);
    free(view->pending_exception_awaits);
    free(view->pending_exception_runtime_trace);
    free(view->debug_output_buffer);
    if (view->pending) {
        meo_json_free(view->pending->root);
        for (size_t i = 0; i < view->pending->count; ++i)
            free(view->pending->queries[i].fallback);
        free(view->pending->queries);
        free(view->pending);
    }
    free(view);
}

void meo_debug_view_set_writer(MeoDebugView *view, MeoDebugViewWriter writer,
                               void *context) {
    if (!view)
        return;
    view->writer = writer;
    view->writer_context = context;
    view->next_sequence = 0x40000000ULL;
}

static const MeoDebugFunction *find_frame_function(const MeoDebugMap *map, const char *name) {
    if (!map || !name)
        return NULL;
    for (size_t i = 0; i < meo_debug_map_function_count(map); ++i) {
        const MeoDebugFunction *function = &meo_debug_map_functions(map)[i];
        if (function->c_symbol && !strcmp(function->c_symbol, name))
            return function;
    }
    for (size_t i = 0; i < meo_debug_map_function_count(map); ++i) {
        const MeoDebugFunction *function = &meo_debug_map_functions(map)[i];
        if ((function->name && !strcmp(function->name, name)) ||
            (function->qualified_name && !strcmp(function->qualified_name, name)))
            return function;
    }
    for (size_t i = 0; i < meo_debug_map_function_count(map); ++i) {
        const MeoDebugFunction *function = &meo_debug_map_functions(map)[i];
        if (function->name && !strncmp(function->name, name, strlen(function->name)) &&
            name[strlen(function->name)] == '<')
            return function;
    }
    return NULL;
}

static char *function_display_name(const MeoDebugFunction *function) {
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

static const MeoDebugFunction *find_frame_function_at_location(
    MeoDebugView *view, MeoJson *frame) {
    MeoJson *source = meo_json_member(frame, "source");
    MeoJson *path = meo_json_member(source, "path");
    MeoJson *line_value = meo_json_member(frame, "line");
    unsigned long long line;
    if (!path || path->kind != MEO_JSON_STRING || !line_value ||
        !json_unsigned(line_value, &line))
        return NULL;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path,
                               path->u.text)) {
            source_id = i;
            break;
        }
    if (source_id == (size_t)-1)
        return NULL;
    size_t length = 0;
    char *text = read_source_file(path->u.text, &length);
    if (!text)
        return NULL;
    const MeoDebugFunction *found = NULL;
    for (size_t i = 0; i < meo_debug_map_function_count(view->map); ++i) {
        const MeoDebugFunction *function = &meo_debug_map_functions(view->map)[i];
        if (function->source_id != source_id)
            continue;
        unsigned long long begin = line_at_offset(text, length, function->begin);
        unsigned long long end = line_at_offset(text, length, function->end);
        if (line >= begin && line <= end) {
            found = function;
            break;
        }
    }
    free(text);
    return found;
}

static int function_has_user_statement(const MeoDebugView *view, uint32_t function_id) {
    for (size_t i = 0; i < meo_debug_map_statement_count(view->map); ++i) {
        const MeoDebugStatement *statement = &meo_debug_map_statements(view->map)[i];
        if (statement->function_id == function_id && !statement->synthetic)
            return 1;
    }
    return 0;
}

static int translate_stack_trace(MeoDebugView *view, MeoJson *root) {
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *frames = meo_json_member(body, "stackFrames");
    if (!frames || frames->kind != MEO_JSON_ARRAY)
        return 0;
    view->have_current_function = 0;
    size_t kept = 0;
    for (size_t i = 0; i < frames->u.array.count;) {
        MeoJson *frame = frames->u.array.items[i];
        MeoJson *name = meo_json_member(frame, "name");
        const MeoDebugFunction *function = name && name->kind == MEO_JSON_STRING
            ? find_frame_function(view->map, name->u.text) : NULL;
        if (!function)
            function = find_frame_function_at_location(view, frame);
        if (!function || (function->synthetic &&
                          !function_has_user_statement(
                              view, (uint32_t)(function - meo_debug_map_functions(view->map))))) {
            meo_json_array_remove(frames, i);
            continue;
        }
        char *display = function_display_name(function);
        if (!display)
            return 1;
        MeoJson *replacement = meo_json_new_string(display);
        free(display);
        if (!replacement)
            return 1;
        meo_json_free(name);
        for (size_t j = 0; j < frame->u.object.count; ++j)
            if (!strcmp(frame->u.object.keys[j], "name")) {
                frame->u.object.values[j] = replacement;
                break;
            }
        uint32_t function_id = (uint32_t)(function - meo_debug_map_functions(view->map));
        uint64_t frame_id = 0;
        MeoJson *id = meo_json_member(frame, "id");
        if (id && id->kind == MEO_JSON_NUMBER)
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
    meo_json_set(body, "totalFrames", meo_json_new_number_unsigned(kept));
    if (kept && frames->kind == MEO_JSON_ARRAY && frames->u.array.count) {
        MeoJson *top = frames->u.array.items[0];
        MeoJson *line = meo_json_member(top, "line");
        MeoJson *source = meo_json_member(top, "source");
        MeoJson *path = meo_json_member(source, "path");
        unsigned long long number;
        if (line && json_unsigned(line, &number) && path && path->kind == MEO_JSON_STRING) {
            char *copy = strdup(path->u.text);
            if (copy) {
                free(view->last_visible_source);
                view->last_visible_source = copy;
                view->last_visible_line = number;
            }
        }
        if (frames->u.array.count > 1) {
            MeoJson *caller = frames->u.array.items[1];
            MeoJson *caller_line = meo_json_member(caller, "line");
            MeoJson *caller_source = meo_json_member(caller, "source");
            MeoJson *caller_path = meo_json_member(caller_source, "path");
            if (caller_line && json_unsigned(caller_line, &number) &&
                caller_path && caller_path->kind == MEO_JSON_STRING) {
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
        MeoJson *frame = frames->u.array.items[i];
        MeoJson *source = meo_json_member(frame, "source");
        MeoJson *path = meo_json_member(source, "path");
        MeoJson *line = meo_json_member(frame, "line");
        unsigned long long number;
        if (!path || path->kind != MEO_JSON_STRING || !line ||
            !json_unsigned(line, &number))
            continue;
        if (view->last_frame_count == view->last_frame_capacity) {
            size_t capacity = view->last_frame_capacity
                ? view->last_frame_capacity * 2 : 8;
            MeoFrameLocation *locations = realloc(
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
            (MeoFrameLocation){copy, number};
    }
    return 1;
}

void meo_debug_view_observe_request(MeoDebugView *view, const char *body, size_t length) {
    if (!view || view->raw_c || !body)
        return;
    char error[256];
    MeoJson *root = meo_json_parse(body, length, error, sizeof(error));
    if (!root)
        return;
    MeoJson *type = meo_json_member(root, "type");
    MeoJson *command = meo_json_member(root, "command");
    MeoJson *arguments = meo_json_member(root, "arguments");
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == MEO_JSON_STRING && !strcmp(command->u.text, "scopes") &&
        arguments && arguments->kind == MEO_JSON_OBJECT) {
        MeoJson *id = meo_json_member(arguments, "frameId");
        if (id && id->kind == MEO_JSON_NUMBER) {
            uint64_t frame_id = strtoull(id->u.text, NULL, 10);
            for (size_t i = 0; i < view->frame_count; ++i)
                if (view->frame_ids[i] == frame_id) {
                    view->current_function_id = view->frame_functions[i];
                    view->have_current_function = 1;
                    break;
                }
        }
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == MEO_JSON_STRING && !strcmp(command->u.text, "variables") &&
        arguments && arguments->kind == MEO_JSON_OBJECT) {
        MeoJson *reference = meo_json_member(arguments, "variablesReference");
        if (reference && (reference->kind == MEO_JSON_NUMBER ||
                          reference->kind == MEO_JSON_STRING)) {
            char *end = NULL;
            unsigned long long number = strtoull(reference->u.text, &end, 10);
            if (end != reference->u.text && !*end) {
                view->active_variables_reference = number;
                view->have_active_reference = 1;
            }
        }
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == MEO_JSON_STRING) {
        int step_kind = 0;
        if (!strcmp(command->u.text, "next"))
            step_kind = MEO_STEP_NEXT;
        else if (!strcmp(command->u.text, "stepIn"))
            step_kind = MEO_STEP_IN;
        else if (!strcmp(command->u.text, "stepOut"))
            step_kind = MEO_STEP_OUT;
        if (step_kind) {
            view->step_request_kind = step_kind;
            view->has_last_exception = 0;
            MeoJson *thread = arguments && arguments->kind == MEO_JSON_OBJECT
                ? meo_json_member(arguments, "threadId") : NULL;
            if (thread && thread->kind == MEO_JSON_NUMBER)
                view->step_thread_id = strtoull(thread->u.text, NULL, 10);
        } else if (!strcmp(command->u.text, "continue") ||
                   !strcmp(command->u.text, "disconnect")) {
            view->step_request_kind = MEO_STEP_NONE;
            view->step_filtering = 0;
            view->has_last_exception = 0;
        }
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == MEO_JSON_STRING &&
        !strcmp(command->u.text, "setBreakpoints") && arguments &&
        arguments->kind == MEO_JSON_OBJECT) {
        MeoJson *source = meo_json_member(arguments, "source");
        MeoJson *path = meo_json_member(source, "path");
        if (path && path->kind == MEO_JSON_STRING) {
            const char *canonical = canonical_source_path(view, path->u.text);
            if (canonical && strcmp(canonical, path->u.text)) {
                char *replacement = strdup(canonical);
                if (!replacement) {
                    meo_json_free(root);
                    return;
                }
                free(path->u.text);
                path->u.text = replacement;
            }
            char *arguments_text = NULL;
            size_t arguments_length = 0;
            if (meo_json_serialize(arguments, &arguments_text, &arguments_length)) {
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
                        MeoBreakpointSet *sets = realloc(
                            view->breakpoint_sets, capacity * sizeof(*sets));
                        if (!sets) {
                            free(arguments_text);
                            meo_json_free(root);
                            return;
                        }
                        view->breakpoint_sets = sets;
                        view->breakpoint_capacity = capacity;
                    }
                    view->breakpoint_sets[index].path = strdup(path->u.text);
                    view->breakpoint_sets[index].arguments = NULL;
                    if (!view->breakpoint_sets[index].path) {
                        free(arguments_text);
                        meo_json_free(root);
                        return;
                    }
                    ++view->breakpoint_count;
                }
                free(view->breakpoint_sets[index].arguments);
                view->breakpoint_sets[index].arguments = arguments_text;
            }
        }
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "request") &&
        command && command->kind == MEO_JSON_STRING &&
        !strcmp(command->u.text, "setExceptionBreakpoints") && arguments &&
        arguments->kind == MEO_JSON_OBJECT) {
        int enabled = 0;
        int enabled_uncaught = 0;
        MeoJson *filters = meo_json_member(arguments, "filters");
        if (filters && filters->kind == MEO_JSON_ARRAY) {
            for (size_t i = 0; i < filters->u.array.count; ++i) {
                MeoJson *filter = filters->u.array.items[i];
                if (filter && filter->kind == MEO_JSON_STRING &&
                    !strcmp(filter->u.text, "meo-throw"))
                    enabled = 1;
                else if (filter && filter->kind == MEO_JSON_STRING &&
                         !strcmp(filter->u.text, "meo-uncaught"))
                    enabled_uncaught = 1;
            }
        }
        view->stop_on_throw = enabled;
        view->stop_on_uncaught = enabled_uncaught;
        view->exception_hook_dirty = 1;
    }
    meo_json_free(root);
}

int meo_debug_view_sync_exception_hook(MeoDebugView *view, char *error,
                                       size_t error_capacity) {
    if (!view || !view->exception_hook_dirty)
        return 0;
    view->exception_hook_dirty = 0;
    if (!view->writer)
        return 0;
    unsigned long long sequence = view->next_sequence++;
    int enabled = view->stop_on_throw || view->stop_on_uncaught;
    char request[384];
    int length = snprintf(request, sizeof(request),
        "{\"seq\":%llu,\"type\":\"request\",\"command\":\"setFunctionBreakpoints\","
        "\"arguments\":{\"breakpoints\":[%s]}}",
        sequence,
        enabled ? "{\"name\":\"meo_debug_exception_breakpoint\"}" : "");
    if (length < 0 || (size_t)length >= sizeof(request) ||
        !view->writer(view->writer_context, request, (size_t)length)) {
        view_error(error, error_capacity, "cannot set Meo exception hook breakpoint");
        return -1;
    }
    return 1;
}

static const MeoDebugLocal *find_local(const MeoDebugView *view, const char *c_name) {
    if (!view->map || !view->have_current_function || !c_name)
        return NULL;
    for (size_t i = 0; i < meo_debug_map_local_count(view->map); ++i) {
        const MeoDebugLocal *local = &meo_debug_map_locals(view->map)[i];
        if (local->function_id == view->current_function_id && local->c_name &&
            !strcmp(local->c_name, c_name))
            return local;
    }
    return NULL;
}

static void remember_struct_ref(MeoDebugView *view, uint64_t reference,
                                const MeoDebugLocal *local) {
    if (!reference || !local || !local->field_count)
        return;
    for (size_t i = 0; i < view->struct_ref_count; ++i)
        if (view->struct_refs[i].reference == reference)
            return;
    if (view->struct_ref_count == view->struct_ref_capacity) {
        size_t capacity = view->struct_ref_capacity ? view->struct_ref_capacity * 2 : 8;
        MeoStructRef *refs = realloc(view->struct_refs, capacity * sizeof(*refs));
        if (!refs)
            return;
        view->struct_refs = refs;
        view->struct_ref_capacity = capacity;
    }
    view->struct_refs[view->struct_ref_count++] =
        (MeoStructRef){reference, local};
}

static int local_is_boolean(const MeoDebugLocal *local) {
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

static int json_unsigned(const MeoJson *value, unsigned long long *number) {
    if (!value)
        return 0;
    const char *text = value->kind == MEO_JSON_NUMBER || value->kind == MEO_JSON_STRING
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

static int translate_variables(MeoDebugView *view, MeoJson *root, int *is_locals_out) {
    if (!view->map || !view->have_current_function)
        return 0;
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *variables = meo_json_member(body, "variables");
    if (!variables || variables->kind != MEO_JSON_ARRAY)
        return 0;
    int is_locals = 0;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        MeoJson *name = meo_json_member(variables->u.array.items[i], "name");
        if (name && name->kind == MEO_JSON_STRING && find_local(view, name->u.text)) {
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
        MeoJson *variable = variables->u.array.items[i];
        MeoJson *name = meo_json_member(variable, "name");
        const MeoDebugLocal *local = name && name->kind == MEO_JSON_STRING
            ? find_local(view, name->u.text) : NULL;
        if (!local) {
            meo_json_array_remove(variables, i);
            continue;
        }
        MeoJson *reference_value = meo_json_member(variable, "variablesReference");
        unsigned long long reference = 0;
        if (local->field_count && reference_value &&
            json_unsigned(reference_value, &reference) && reference)
            remember_struct_ref(view, reference, local);
        MeoJson *raw_type = meo_json_member(variable, "type");
        int enum_value = raw_type && raw_type->kind == MEO_JSON_STRING &&
                         !strncmp(raw_type->u.text, "meo_enum_", 8);
        meo_json_set(variable, "name", meo_json_new_string(local->name));
        if (local->type)
            meo_json_set(variable, "type", meo_json_new_string(local->type));
        if (local_is_boolean(local)) {
            MeoJson *value = meo_json_member(variable, "value");
            const char *text = value && value->kind == MEO_JSON_STRING ? value->u.text : "";
            int truth = !strcmp(text, "true") || !strcmp(text, "1") ||
                        !strcmp(text, "'\\x01'") || !strcmp(text, "yes");
            meo_json_set(variable, "value", meo_json_new_string(truth ? "true" : "false"));
            meo_json_set(variable, "variablesReference", meo_json_new_number_unsigned(0));
        } else if (enum_value && local->type) {
            MeoJson *value = meo_json_member(variable, "value");
            long long number = 0;
            if (value && value->kind == MEO_JSON_STRING &&
                enum_literal_number(value->u.text, &number)) {
                char text[128];
                snprintf(text, sizeof(text), "%s(%lld)", local->type, number);
                meo_json_set(variable, "value", meo_json_new_string(text));
            }
            meo_json_set(variable, "variablesReference", meo_json_new_number_unsigned(0));
        } else if (local->type && primitive_local_type(local->type)) {
            meo_json_set(variable, "variablesReference", meo_json_new_number_unsigned(0));
        } else if (local->field_count && local->type) {
            meo_json_set(variable, "value", meo_json_new_string(local->type));
        }
        ++i;
    }
    return 1;
}

static int find_frame_function_for_id(const MeoDebugView *view,
                                      unsigned long long frame_id,
                                      uint32_t *function_id) {
    for (size_t i = 0; i < view->frame_count; ++i)
        if (view->frame_ids[i] == frame_id) {
            if (function_id)
                *function_id = view->frame_functions[i];
            return 1;
        }
    return 0;
}


static int append_evaluate_pending(MeoDebugView *view,
                                   unsigned long long sequence,
                                   const MeoDebugLocal *local,
                                   const MeoDebugField *field,
                                   const char *source_expression,
                                   const char *rejection) {
    if (view->evaluation_count == view->evaluation_capacity) {
        size_t capacity = view->evaluation_capacity ?
            view->evaluation_capacity * 2 : 4;
        MeoEvaluatePending *evaluations = realloc(view->evaluations,
            capacity * sizeof(*evaluations));
        if (!evaluations)
            return 0;
        view->evaluations = evaluations;
        view->evaluation_capacity = capacity;
    }
    MeoEvaluatePending pending = {sequence, local, field, NULL, NULL};
    pending.source_expression = strdup(source_expression ? source_expression : "");
    pending.rejection = rejection ? strdup(rejection) : NULL;
    if (!pending.source_expression || (rejection && !pending.rejection)) {
        free(pending.source_expression);
        free(pending.rejection);
        return 0;
    }
    view->evaluations[view->evaluation_count++] = pending;
    return 1;
}


static void discard_last_evaluate_pending(MeoDebugView *view) {
    if (!view->evaluation_count)
        return;
    --view->evaluation_count;
    free(view->evaluations[view->evaluation_count].source_expression);
    free(view->evaluations[view->evaluation_count].rejection);
    view->evaluations[view->evaluation_count] = (MeoEvaluatePending){0};
}


int meo_debug_view_rewrite_evaluate_request(
    MeoDebugView *view, const char *body, size_t length, char **rewritten,
    size_t *rewritten_length, char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || view->raw_c || !body)
        return 0;
    char parse_error[128];
    MeoJson *root = meo_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return 0;
    MeoJson *type = meo_json_member(root, "type");
    MeoJson *command = meo_json_member(root, "command");
    if (!type || type->kind != MEO_JSON_STRING || strcmp(type->u.text, "request") ||
        !command || command->kind != MEO_JSON_STRING ||
        strcmp(command->u.text, "evaluate")) {
        meo_json_free(root);
        return 0;
    }
    MeoJson *arguments = meo_json_member(root, "arguments");
    MeoJson *sequence_value = meo_json_member(root, "seq");
    unsigned long long sequence = 0;
    MeoJson *expression = arguments && arguments->kind == MEO_JSON_OBJECT
        ? meo_json_member(arguments, "expression") : NULL;
    MeoJson *frame_value = arguments && arguments->kind == MEO_JSON_OBJECT
        ? meo_json_member(arguments, "frameId") : NULL;
    if (!json_unsigned(sequence_value, &sequence) ||
        !expression || expression->kind != MEO_JSON_STRING) {
        meo_json_free(root);
        return 0;
    }
    const char *rejection = NULL;
    char evaluation_error[256] = {0};
    MeoDebugEvaluation evaluation = {0};
    unsigned long long frame_id = 0;
    if (!json_unsigned(frame_value, &frame_id)) {
        rejection = "Meo debug hover: selected frame is no longer available.";
    } else {
        uint32_t function_id = 0;
        if (!find_frame_function_for_id(view, frame_id, &function_id)) {
            rejection = "Meo debug hover: selected frame is no longer available.";
        } else {
            int prepared = meo_debug_evaluate_prepare(view->map, function_id,
                expression->u.text, &evaluation, evaluation_error,
                sizeof(evaluation_error));
            if (prepared < 0) {
                meo_debug_evaluate_dispose(&evaluation);
                meo_json_free(root);
                view_error(error, error_capacity, "cannot allocate debugger evaluation");
                return -1;
            }
            if (!prepared) {
                rejection = evaluation_error[0] ? evaluation_error :
                    "Meo debug hover: expression is not supported while paused.";
            }
        }
    }
    if (!append_evaluate_pending(view, sequence, evaluation.local,
                                 evaluation.field, expression->u.text, rejection)) {
        meo_debug_evaluate_dispose(&evaluation);
        meo_json_free(root);
        view_error(error, error_capacity, "cannot allocate debugger evaluation");
        return -1;
    }
    const char *replacement = rejection ? "meo_debug_evaluate_rejected" :
        evaluation.expression;
    if (!meo_json_set(arguments, "expression",
                      meo_json_new_string(replacement))) {
        discard_last_evaluate_pending(view);
        meo_debug_evaluate_dispose(&evaluation);
        meo_json_free(root);
        view_error(error, error_capacity, "cannot rewrite debugger evaluation");
        return -1;
    }
    meo_debug_evaluate_dispose(&evaluation);
    int serialized = meo_json_serialize(root, rewritten, rewritten_length);
    meo_json_free(root);
    if (!serialized) {
        discard_last_evaluate_pending(view);
        view_error(error, error_capacity, "cannot serialize debugger evaluation");
        return -1;
    }
    return 1;
}


static int translate_evaluate_response(MeoDebugView *view, MeoJson *root) {
    MeoJson *type = meo_json_member(root, "type");
    MeoJson *sequence_value = meo_json_member(root, "request_seq");
    unsigned long long sequence = 0;
    if (!type || type->kind != MEO_JSON_STRING || strcmp(type->u.text, "response") ||
        !json_unsigned(sequence_value, &sequence))
        return 0;
    size_t index = 0;
    while (index < view->evaluation_count &&
           view->evaluations[index].sequence != sequence)
        ++index;
    if (index == view->evaluation_count)
        return 0;
    MeoEvaluatePending pending = view->evaluations[index];
    for (size_t i = index + 1; i < view->evaluation_count; ++i)
        view->evaluations[i - 1] = view->evaluations[i];
    --view->evaluation_count;
    if (pending.rejection) {
        char parse_error[32];
        MeoJson *failure = meo_json_parse("false", 5, parse_error,
                                          sizeof(parse_error));
        if (failure)
            meo_json_set(root, "success", failure);
        meo_json_set(root, "message", meo_json_new_string(pending.rejection));
        meo_json_remove(root, "body");
        free(pending.source_expression);
        free(pending.rejection);
        return 1;
    }
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *success = meo_json_member(root, "success");
    if (success && success->kind == MEO_JSON_BOOL && success->u.boolean && body &&
        body->kind == MEO_JSON_OBJECT) {
        const char *display_type = pending.field ? pending.field->type :
            pending.local ? pending.local->type : NULL;
        MeoJson *raw_type = meo_json_member(body, "type");
        int raw_enum = raw_type && raw_type->kind == MEO_JSON_STRING &&
            !strncmp(raw_type->u.text, "meo_enum_", 9);
        MeoJson *result = meo_json_member(body, "result");
        if (display_type)
            meo_json_set(body, "type", meo_json_new_string(display_type));
        if (result && result->kind == MEO_JSON_STRING && display_type) {
            if (!strcmp(display_type, "bool")) {
                int truth = !strcmp(result->u.text, "true") ||
                    !strcmp(result->u.text, "1") ||
                    !strcmp(result->u.text, "'\\x01'") ||
                    !strcmp(result->u.text, "yes");
                meo_json_set(body, "result",
                    meo_json_new_string(truth ? "true" : "false"));
            } else if (raw_enum) {
                long long number = 0;
                if (enum_literal_number(result->u.text, &number)) {
                    char text[160];
                    snprintf(text, sizeof(text), "%s(%lld)", display_type, number);
                    meo_json_set(body, "result", meo_json_new_string(text));
                }
            }
        }
        if (!pending.field) {
            meo_json_set(body, "variablesReference",
                         meo_json_new_number_unsigned(0));
        }
    } else if (pending.source_expression) {
        char message[384];
        snprintf(message, sizeof(message),
                 "Meo debug hover: cannot read '%s' in the selected frame.",
                 pending.source_expression);
        meo_json_set(root, "message", meo_json_new_string(message));
        meo_json_remove(root, "body");
    }
    free(pending.source_expression);
    free(pending.rejection);
    return 1;
}


static MeoJson *find_variable_by_reference(MeoJson *root, unsigned long long reference) {
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *variables = meo_json_member(body, "variables");
    if (!variables || variables->kind != MEO_JSON_ARRAY)
        return NULL;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        MeoJson *variable = variables->u.array.items[i];
        MeoJson *reference_value = meo_json_member(variable, "variablesReference");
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

static int enrich_prefetched_variable(MeoJson *target, MeoJson *child_root) {
    MeoJson *type = meo_json_member(target, "type");
    MeoJson *target_value = meo_json_member(target, "value");
    MeoJson *body = meo_json_member(child_root, "body");
    MeoJson *children = meo_json_member(body, "variables");
    if (!type || type->kind != MEO_JSON_STRING || !children ||
        children->kind != MEO_JSON_ARRAY)
        return 0;
    const char *type_name = type->u.text;
    if (!strcmp(type_name, "string")) {
        const char *preview = NULL, *length = NULL;
        for (size_t i = 0; i < children->u.array.count; ++i) {
            MeoJson *child = children->u.array.items[i];
            MeoJson *name = meo_json_member(child, "name");
            MeoJson *value = meo_json_member(child, "value");
            if (!name || name->kind != MEO_JSON_STRING || !value ||
                value->kind != MEO_JSON_STRING)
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
        meo_json_set(target, "value", meo_json_new_string(display));
        free(display);
        meo_json_set(target, "variablesReference", meo_json_new_number_unsigned(0));
        return 1;
    }
    if (strchr(type_name, '?')) {
        int present = 0, have_present = 0;
        const char *present_value = NULL;
        const char *inner_value = NULL;
        for (size_t i = 0; i < children->u.array.count; ++i) {
            MeoJson *child = children->u.array.items[i];
            MeoJson *name = meo_json_member(child, "name");
            MeoJson *value = meo_json_member(child, "value");
            if (!name || name->kind != MEO_JSON_STRING || !value ||
                value->kind != MEO_JSON_STRING)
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
        meo_json_set(target, "value",
                     meo_json_new_string(present ? (inner_value ? inner_value : "") : "null"));
        meo_json_set(target, "variablesReference", meo_json_new_number_unsigned(0));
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

static int parse_string_children(MeoJson *children, unsigned long long *length,
                                 unsigned long long *pointer, char **fallback) {
    const char *preview = NULL, *length_text = NULL;
    for (size_t i = 0; i < children->u.array.count; ++i) {
        MeoJson *child = children->u.array.items[i];
        MeoJson *name = meo_json_member(child, "name");
        MeoJson *value = meo_json_member(child, "value");
        if (!name || name->kind != MEO_JSON_STRING || !value ||
            value->kind != MEO_JSON_STRING)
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

static int enrich_struct_variable(MeoJson *child_root, const MeoDebugLocal *local) {
    MeoJson *body = meo_json_member(child_root, "body");
    MeoJson *children = meo_json_member(body, "variables");
    if (!children || children->kind != MEO_JSON_ARRAY)
        return 0;
    for (size_t i = 0; i < children->u.array.count;) {
        MeoJson *child = children->u.array.items[i];
        MeoJson *name = meo_json_member(child, "name");
        const MeoDebugField *field = NULL;
        if (name && name->kind == MEO_JSON_STRING) {
            for (size_t j = 0; j < local->field_count; ++j)
                if (local->fields[j].c_name &&
                    !strcmp(local->fields[j].c_name, name->u.text)) {
                    field = &local->fields[j];
                    break;
                }
        }
        if (!field) {
            meo_json_array_remove(children, i);
            continue;
        }
        meo_json_set(child, "name", meo_json_new_string(field->name));
        meo_json_set(child, "type", meo_json_new_string(field->type));
        if (primitive_local_type(field->type))
            meo_json_set(child, "variablesReference", meo_json_new_number_unsigned(0));
        ++i;
    }
    return 1;
}

static int start_prefetch(MeoDebugView *view, MeoJson *root, char *error,
                          size_t error_capacity) {
    if (!view->writer || view->pending)
        return 0;
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *variables = meo_json_member(body, "variables");
    if (!variables || variables->kind != MEO_JSON_ARRAY)
        return 0;
    size_t needed = 0;
    for (size_t i = 0; i < variables->u.array.count; ++i) {
        MeoJson *variable = variables->u.array.items[i];
        MeoJson *type = meo_json_member(variable, "type");
        MeoJson *reference = meo_json_member(variable, "variablesReference");
        unsigned long long number;
        if (type && type->kind == MEO_JSON_STRING &&
            variable_needs_prefetch(type->u.text) && reference &&
            json_unsigned(reference, &number) && number)
            ++needed;
    }
    if (!needed)
        return 0;
    MeoPendingPrefetch *pending = calloc(1, sizeof(*pending));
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
        MeoJson *variable = variables->u.array.items[i];
        MeoJson *type = meo_json_member(variable, "type");
        MeoJson *reference = meo_json_member(variable, "variablesReference");
        unsigned long long number;
        if (!type || type->kind != MEO_JSON_STRING ||
            !variable_needs_prefetch(type->u.text) || !reference ||
            !json_unsigned(reference, &number) || !number)
            continue;
        unsigned long long sequence = view->next_sequence++;
        pending->queries[pending->count++] = (MeoPendingQuery){sequence, number};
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

static int consume_prefetch(MeoDebugView *view, MeoJson *root, MeoJson **completed,
                            char *error, size_t error_capacity) {
    if (!view->pending)
        return 0;
    MeoJson *request_seq = meo_json_member(root, "request_seq");
    unsigned long long sequence;
    if (!json_unsigned(request_seq, &sequence))
        return 0;
    size_t index = 0;
    while (index < view->pending->count &&
           view->pending->queries[index].sequence != sequence)
        ++index;
    if (index == view->pending->count)
        return 0;
    MeoPendingQuery *query = &view->pending->queries[index];
    MeoJson *target = find_variable_by_reference(view->pending->root, query->reference);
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
        MeoJson *type = meo_json_member(target, "type");
        MeoJson *body = meo_json_member(root, "body");
        MeoJson *children = meo_json_member(body, "variables");
        if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "string") &&
            children && children->kind == MEO_JSON_ARRAY) {
            unsigned long long length = 0, pointer = 0;
            char *fallback = NULL;
            if (parse_string_children(children, &length, &pointer, &fallback)) {
                unsigned long long read_count = length > 65536 ? 65536 : length;
                if (length == 0) {
                    meo_json_set(target, "value", meo_json_new_string("\"\" [0 bytes]"));
                    meo_json_set(target, "variablesReference", meo_json_new_number_unsigned(0));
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
                    meo_json_set(target, "value", meo_json_new_string(fallback));
                    meo_json_set(target, "variablesReference", meo_json_new_number_unsigned(0));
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
        MeoJson *success = meo_json_member(root, "success");
        MeoJson *body = meo_json_member(root, "body");
        MeoJson *bytes_json = meo_json_member(body, "data");
        unsigned long long expected = query->length > 65536 ? 65536 : query->length;
        unsigned char *decoded = NULL;
        size_t decoded_length = 0;
        if ((!success || success->kind != MEO_JSON_BOOL || success->u.boolean) &&
            bytes_json && bytes_json->kind == MEO_JSON_STRING) {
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
        meo_json_set(target, "value", meo_json_new_string(display));
        meo_json_set(target, "variablesReference", meo_json_new_number_unsigned(0));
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

static const char *canonical_source_path(MeoDebugView *view, const char *path) {
    if (!view || !path)
        return NULL;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path, path))
            return meo_debug_map_sources(view->map)[i].path;
    return NULL;
}

int meo_debug_view_rewrite_set_breakpoints_path(
    MeoDebugView *view, const char *body, size_t length, char **rewritten,
    size_t *rewritten_length, char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || view->raw_c || !body)
        return 0;
    char parse_error[128];
    MeoJson *root = meo_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return 0;
    MeoJson *command = meo_json_member(root, "command");
    MeoJson *arguments = meo_json_member(root, "arguments");
    MeoJson *source = arguments && arguments->kind == MEO_JSON_OBJECT
        ? meo_json_member(arguments, "source") : NULL;
    MeoJson *path = source && source->kind == MEO_JSON_OBJECT
        ? meo_json_member(source, "path") : NULL;
    if (!command || command->kind != MEO_JSON_STRING ||
        strcmp(command->u.text, "setBreakpoints") || !path ||
        path->kind != MEO_JSON_STRING) {
        meo_json_free(root);
        return 0;
    }
    const char *canonical = canonical_source_path(view, path->u.text);
    if (!canonical || !strcmp(canonical, path->u.text)) {
        meo_json_free(root);
        return 0;
    }
    meo_json_set(source, "path", meo_json_new_string(canonical));
    char *text = NULL;
    size_t text_length = 0;
    int serialized = meo_json_serialize(root, &text, &text_length);
    meo_json_free(root);
    if (!serialized) {
        view_error(error, error_capacity,
                   "cannot serialize canonical breakpoint source path");
        return -1;
    }
    *rewritten = text;
    *rewritten_length = text_length;
    return 1;
}

static int frame_is_source_visible(MeoDebugView *view, MeoJson *frame) {
    MeoJson *source = meo_json_member(frame, "source");
    MeoJson *path = meo_json_member(source, "path");
    MeoJson *line_value = meo_json_member(frame, "line");
    unsigned long long line;
    if (!path || path->kind != MEO_JSON_STRING || !line_value ||
        !json_unsigned(line_value, &line) || !line)
        return 0;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path, path->u.text)) {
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
    for (size_t i = 0; i < meo_debug_map_statement_count(view->map); ++i) {
        const MeoDebugStatement *statement = &meo_debug_map_statements(view->map)[i];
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

static int frame_same_as_previous_origin(MeoDebugView *view, MeoJson *frame) {
    const char *source_path = view->step_request_kind == MEO_STEP_OUT &&
        view->last_caller_source ? view->last_caller_source : view->last_visible_source;
    unsigned long long origin_line = view->step_request_kind == MEO_STEP_OUT &&
        view->last_caller_source ? view->last_caller_line : view->last_visible_line;
    if (!source_path)
        return 0;
    MeoJson *line_value = meo_json_member(frame, "line");
    MeoJson *source = meo_json_member(frame, "source");
    MeoJson *path = meo_json_member(source, "path");
    unsigned long long line;
    return line_value && json_unsigned(line_value, &line) &&
           line == origin_line && path &&
           path->kind == MEO_JSON_STRING &&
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

static int view_current_line_is_throw(MeoDebugView *view) {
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

static int collect_throw_handler_lines(MeoDebugView *view, unsigned long long **lines_out) {
    if (!view->last_visible_source)
        return 0;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path,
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
    unsigned long long *lines = calloc(meo_debug_map_handler_count(view->map), sizeof(*lines));
    if (!lines) {
        free(text);
        return 0;
    }
    size_t count = 0;
    for (size_t i = 0; i < meo_debug_map_handler_count(view->map); ++i) {
        const MeoDebugHandler *handler = &meo_debug_map_handlers(view->map)[i];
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

static MeoBreakpointSet *find_breakpoint_set(MeoDebugView *view, const char *path) {
    for (size_t i = 0; i < view->breakpoint_count; ++i)
        if (source_paths_equal(view->breakpoint_sets[i].path, path))
            return &view->breakpoint_sets[i];
    return NULL;
}

static int send_set_breakpoints(MeoDebugView *view, const char *path,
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
        MeoJson *path_value = meo_json_new_string(path);
        char *path_json = NULL;
        size_t path_length = 0;
        int ok = path_value && meo_json_serialize(path_value, &path_json, &path_length);
        meo_json_free(path_value);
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

int meo_debug_view_redirect_step_request(MeoDebugView *view, const char *body,
                                         size_t length, char **rewritten,
                                         size_t *rewritten_length,
                                         char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || view->raw_c || view->throw_state || !body)
        return 0;
    char parse_error[128];
    MeoJson *root = meo_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return 0;
    MeoJson *command = meo_json_member(root, "command");
    int is_step = command && command->kind == MEO_JSON_STRING &&
        (!strcmp(command->u.text, "next") || !strcmp(command->u.text, "stepIn") ||
         !strcmp(command->u.text, "stepOut"));
    if (!is_step || !view_current_line_is_throw(view)) {
        meo_json_free(root);
        return 0;
    }
    unsigned long long *handlers = NULL;
    int handler_count = collect_throw_handler_lines(view, &handlers);
    if (!handler_count) {
        meo_json_free(root);
        return 0;
    }
    MeoBreakpointSet *stored = find_breakpoint_set(view, view->last_visible_source);
    char *original_breakpoints = NULL;
    char *stored_path_json = NULL;
    if (stored) {
        MeoJson *args = meo_json_parse(stored->arguments, strlen(stored->arguments),
                                       parse_error, sizeof(parse_error));
        MeoJson *points = args ? meo_json_member(args, "breakpoints") : NULL;
        if (points) {
            size_t ignored = 0;
            meo_json_serialize(points, &original_breakpoints, &ignored);
        }
        if (!original_breakpoints)
            original_breakpoints = strdup("[]");
        meo_json_free(args);
    } else {
        original_breakpoints = strdup("[]");
    }
    if (!original_breakpoints) {
        free(handlers);
        meo_json_free(root);
        return -1;
    }
    size_t base_length = strlen(original_breakpoints);
    if (base_length < 2 || original_breakpoints[base_length - 1] != ']') {
        free(original_breakpoints);
        free(handlers);
        meo_json_free(root);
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
        meo_json_free(root);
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
            meo_json_free(root);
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
        meo_json_free(root);
        return -1;
    }
    free(merged);
    free(view->throw_source_path);
    free(view->throw_restore_args);
    view->throw_source_path = strdup(breakpoint_path);
    view->throw_restore_args = stored ? strdup(stored->arguments) : NULL;
    if (!view->throw_source_path) {
        meo_json_free(root);
        return -1;
    }
    view->throw_wait_sequence = sequence;
    view->throw_state = 1;
    meo_json_set(root, "command", meo_json_new_string("continue"));
    char *continue_text = NULL;
    size_t continue_length = 0;
    if (!meo_json_serialize(root, &continue_text, &continue_length)) {
        meo_json_free(root);
        return -1;
    }
    meo_json_free(root);
    *rewritten = continue_text;
    *rewritten_length = continue_length;
    return 1;
}

int meo_debug_view_rewrite_set_breakpoints(MeoDebugView *view, const char *body,
                                           size_t length, char **rewritten,
                                           size_t *rewritten_length,
                                           char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || (!view->stop_on_throw && !view->stop_on_uncaught) || !body)
        return 0;
    char parse_error[128];
    MeoJson *root = meo_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return 0;
    MeoJson *command = meo_json_member(root, "command");
    MeoJson *arguments = meo_json_member(root, "arguments");
    MeoJson *source = arguments && arguments->kind == MEO_JSON_OBJECT
        ? meo_json_member(arguments, "source") : NULL;
    MeoJson *path = source && source->kind == MEO_JSON_OBJECT
        ? meo_json_member(source, "path") : NULL;
    if (!command || command->kind != MEO_JSON_STRING ||
        strcmp(command->u.text, "setBreakpoints") || !path ||
        path->kind != MEO_JSON_STRING) {
        meo_json_free(root);
        return 0;
    }
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path, path->u.text)) {
            source_id = i;
            break;
        }
    if (source_id == (size_t)-1) {
        meo_json_free(root);
        return 0;
    }
    size_t source_length = 0;
    char *source_text = read_source_file(path->u.text, &source_length);
    if (!source_text) {
        meo_json_free(root);
        return 0;
    }
    size_t throw_count = 0;
    unsigned long long *throw_lines = calloc(
        meo_debug_map_throw_site_count(view->map), sizeof(*throw_lines));
    if (!throw_lines) {
        free(source_text);
        meo_json_free(root);
        return -1;
    }
    for (size_t i = 0; i < meo_debug_map_throw_site_count(view->map); ++i) {
        const MeoDebugThrowSite *site = &meo_debug_map_throw_sites(view->map)[i];
        if (site->source_id != source_id)
            continue;
        unsigned long long line = line_at_offset(source_text, source_length, site->begin);
        int duplicate = 0;
        for (size_t j = 0; j < throw_count; ++j)
            if (throw_lines[j] == line)
                duplicate = 1;
        if (!duplicate && line)
            throw_lines[throw_count++] = line;
    }
    free(source_text);
    if (!throw_count) {
        free(throw_lines);
        meo_json_free(root);
        return 0;
    }
    MeoJson *points = meo_json_member(arguments, "breakpoints");
    char *points_text = NULL;
    size_t points_length = 0;
    if (!points)
        points_text = strdup("[]");
    else
        meo_json_serialize(points, &points_text, &points_length);
    if (!points_text) {
        free(throw_lines);
        meo_json_free(root);
        return -1;
    }
    unsigned long long *existing = calloc(points && points->kind == MEO_JSON_ARRAY
        ? points->u.array.count : 0, sizeof(*existing));
    size_t existing_count = 0;
    if (points && points->kind == MEO_JSON_ARRAY) {
        for (size_t i = 0; i < points->u.array.count; ++i) {
            MeoJson *line_value = meo_json_member(points->u.array.items[i], "line");
            unsigned long long line;
            if (line_value && json_unsigned(line_value, &line))
                existing[existing_count++] = line;
        }
    }
    size_t points_size = strlen(points_text);
    size_t capacity = points_size + throw_count * 48 + 16;
    char *merged = malloc(capacity);
    if (!merged) {
        free(existing);
        free(points_text);
        free(throw_lines);
        meo_json_free(root);
        return -1;
    }
    size_t used = 0;
    memcpy(merged, points_text, points_size - 1);
    used = points_size - 1;
    int had_items = 0;
    for (size_t i = 1; i + 1 < points_size; ++i)
        if (points_text[i] != ' ' && points_text[i] != '\t' &&
            points_text[i] != '\n' && points_text[i] != '\r') {
            had_items = 1;
            break;
        }
    for (size_t i = 0; i < throw_count; ++i) {
        int already = 0;
        for (size_t j = 0; j < existing_count; ++j)
            if (existing[j] == throw_lines[i])
                already = 1;
        if (already)
            continue;
        int written = snprintf(merged + used, capacity - used,
                               "%s{\"line\":%llu}", had_items || used > 1 ? "," : "",
                               throw_lines[i]);
        if (written < 0 || (size_t)written >= capacity - used) {
            free(merged);
            free(existing);
            free(points_text);
            free(throw_lines);
            meo_json_free(root);
            return -1;
        }
        used += (size_t)written;
        had_items = 1;
    }
    merged[used++] = ']';
    merged[used] = '\0';
    MeoJson *path_value = meo_json_new_string(path->u.text);
    char *path_text = NULL;
    size_t path_length = 0;
    if (!meo_json_serialize(path_value, &path_text, &path_length)) {
        free(merged);
        free(existing);
        free(points_text);
        free(throw_lines);
        free(path_value);
        meo_json_free(root);
        return -1;
    }
    meo_json_free(path_value);
    MeoJson *seq = meo_json_member(root, "seq");
    char *output = malloc(used + path_length + 256);
    if (!output) {
        free(merged);
        free(path_text);
        free(existing);
        free(points_text);
        free(throw_lines);
        meo_json_free(root);
        return -1;
    }
    int written = snprintf(output, used + path_length + 256,
        "{\"seq\":%s,\"type\":\"request\",\"command\":\"setBreakpoints\","
        "\"arguments\":{\"source\":{\"path\":%s},\"breakpoints\":%s}}",
        seq && seq->kind == MEO_JSON_NUMBER ? seq->u.text : "0", path_text, merged);
    free(merged);
    free(path_text);
    free(existing);
    free(points_text);
    free(throw_lines);
    meo_json_free(root);
    if (written < 0) {
        free(output);
        return -1;
    }
    *rewritten = output;
    *rewritten_length = (size_t)written;
    return 1;
}

int meo_debug_view_redirect_exception_info(MeoDebugView *view, const char *body,
                                           size_t length, char **rewritten,
                                           size_t *rewritten_length,
                                           char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || !view->has_last_exception || !body)
        return 0;
    char parse_error[128];
    MeoJson *root = meo_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return 0;
    MeoJson *command = meo_json_member(root, "command");
    if (!command || command->kind != MEO_JSON_STRING ||
        strcmp(command->u.text, "exceptionInfo")) {
        meo_json_free(root);
        return 0;
    }
    MeoJson *seq = meo_json_member(root, "seq");
    char *output = NULL;
    if (seq && seq->kind == MEO_JSON_NUMBER) {
        size_t capacity = strlen(seq->u.text) + 64;
        output = malloc(capacity);
        if (output) {
            snprintf(output, capacity,
                     "{\"seq\":%s,\"type\":\"request\",\"command\":\"threads\"}",
                     seq->u.text);
        }
        view->exception_info_request_seq = strtoull(seq->u.text, NULL, 10);
    }
    meo_json_free(root);
    if (!output) {
        view_error(error, error_capacity, "cannot build exceptionInfo query");
        return -1;
    }
    *rewritten = output;
    *rewritten_length = strlen(output);
    return 1;
}

static int send_step_request(MeoDebugView *view, const char *command,
                             int with_frame, unsigned long long *sequence_out,
                             char *error, size_t error_capacity) {
    unsigned long long sequence = view->next_sequence++;
    char request[320];
    int length;
    if (with_frame)
        length = snprintf(request, sizeof(request),
            "{\"seq\":%llu,\"type\":\"request\",\"command\":\"%s\","
            "\"arguments\":{\"threadId\":%llu,\"startFrame\":0,\"levels\":64}}",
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

static int translate_initialize_response(MeoJson *root) {
    MeoJson *body = meo_json_member(root, "body");
    if (!body || body->kind != MEO_JSON_OBJECT)
        return 0;
    char error[128];
    static const char filters_json[] =
        "[{\"filter\":\"meo-throw\",\"label\":\"On Meo Throw\",\"default\":false},"
        "{\"filter\":\"meo-uncaught\",\"label\":\"On Meo Uncaught Exception\","
        "\"default\":false}]";
    MeoJson *filters = meo_json_parse(filters_json, sizeof(filters_json) - 1,
                                      error, sizeof(error));
    if (!filters)
        return 0;
    return meo_json_set(body, "exceptionBreakpointFilters", filters) ? 1 : 0;
}

static char *copy_text_range(const char *start, size_t length) {
    char *copy = malloc(length + 1);
    if (!copy)
        return NULL;
    memcpy(copy, start, length);
    copy[length] = '\0';
    return copy;
}

static int parse_debug_exception_marker(MeoDebugView *view, const char *output) {
    static const char begin_token[] = "__MEO_DEBUG_EXCEPTION_BEGIN__\n";
    static const char end_token[] = "\n__MEO_DEBUG_EXCEPTION_END__";
    const char *begin = strstr(output, begin_token);
    if (!begin)
        return 0;
    const char *p = begin + sizeof(begin_token) - 1;
    const char *name_end = strchr(p, '\n');
    if (!name_end)
        return 2;
    const char *path_start = name_end + 1;
    const char *path_end = strchr(path_start, '\n');
    if (!path_end)
        return 2;
    const char *line_start = path_end + 1;
    char *line_end = NULL;
    unsigned long long line = strtoull(line_start, &line_end, 10);
    if (!line_end || *line_end != '\n')
        return 2;
    const char *length_start = line_end + 1;
    char *length_end = NULL;
    unsigned long long message_length = strtoull(length_start, &length_end, 10);
    if (!length_end || *length_end != '\n')
        return 2;
    const char *message_start = length_end + 1;
    const char *rest = message_start + message_length;
    char *awaits_copy = NULL;
    char *runtime_trace_copy = NULL;
    static const char awaits_token[] = "__MEO_DEBUG_EXCEPTION_AWAITS__\n";
    const char *awaits_marker = strstr(rest, awaits_token);
    if (awaits_marker) {
        const char *cursor = awaits_marker + sizeof(awaits_token) - 1;
        char *number_end = NULL;
        unsigned long count = strtoul(cursor, &number_end, 10);
        if (number_end == cursor || *number_end != '\n' || count > 64)
            return 2;
        cursor = number_end + 1;
        unsigned long truncated = strtoul(cursor, &number_end, 10);
        if (number_end == cursor || *number_end != '\n')
            return 2;
        cursor = number_end + 1;
        size_t capacity = 32768;
        char *text = malloc(capacity);
        if (!text)
            return 2;
        size_t used = 0;
        for (unsigned long i = 0; i < count; ++i) {
            const char *name_end = strchr(cursor, '\n');
            if (!name_end)
                goto awaits_incomplete;
            const char *path_start = name_end + 1;
            const char *path_end = strchr(path_start, '\n');
            if (!path_end)
                goto awaits_incomplete;
            const char *line_start = path_end + 1;
            char *line_end = NULL;
            unsigned long long entry_line = strtoull(line_start, &line_end, 10);
            if (line_end == line_start || !line_end || *line_end != '\n')
                goto awaits_incomplete;
            int written = snprintf(text + used, capacity - used,
                "awaited by %.*s (%.*s:%llu)\n",
                (int)(name_end - cursor), cursor,
                (int)(path_end - path_start), path_start, entry_line);
            if (written < 0 || (size_t)written >= capacity - used) {
                free(text);
                return 2;
            }
            used += (size_t)written;
            cursor = line_end + 1;
        }
        if (truncated) {
            int written = snprintf(text + used, capacity - used,
                                   "  ... later awaits omitted\n");
            if (written < 0 || (size_t)written >= capacity - used) {
                free(text);
                return 2;
            }
            used += (size_t)written;
        }
        const char *end = strstr(cursor, end_token);
        if (!end) {
            free(text);
            return 2;
        }
        awaits_copy = text;
        goto parse_ok;
awaits_incomplete:
        free(text);
        return 2;
    }
    const char *end = strstr(rest, end_token);
    if (!end)
        return 2;
parse_ok:
    (void)end;
    char *type_copy = copy_text_range(p, (size_t)(name_end - p));
    char *path_copy = copy_text_range(path_start, (size_t)(path_end - path_start));
    char *message_copy = copy_text_range(message_start, (size_t)message_length);
    if (message_copy) {
        static const char runtime_token[] = "\n__MEO_DEBUG_EXCEPTION_TRACE__\n";
        char *runtime_start = strstr(message_copy, runtime_token);
        if (runtime_start) {
            *runtime_start = '\0';
            runtime_trace_copy = strdup(runtime_start + sizeof(runtime_token) - 1);
        }
        char *await_start = strstr(message_copy, "\nawaited by ");
        if (await_start) {
            *await_start = '\0';
            awaits_copy = strdup(await_start + 1);
        }
    }
    if (!type_copy || !path_copy || !message_copy) {
        free(type_copy);
        free(path_copy);
        free(message_copy);
        return 2;
    }
    free(view->pending_exception_type);
    free(view->pending_exception_path);
    free(view->pending_exception_message);
    free(view->pending_exception_awaits);
    free(view->pending_exception_runtime_trace);
    view->pending_exception_type = type_copy;
    view->pending_exception_path = path_copy;
    view->pending_exception_message = message_copy;
    view->pending_exception_awaits = awaits_copy;
    view->pending_exception_runtime_trace = runtime_trace_copy;
    view->pending_exception_line = line;
    view->pending_exception_valid = 1;
    return 1;
}

static void clear_pending_exception(MeoDebugView *view) {
    free(view->pending_exception_type);
    free(view->pending_exception_path);
    free(view->pending_exception_message);
    view->pending_exception_type = NULL;
    view->pending_exception_path = NULL;
    view->pending_exception_message = NULL;
    view->pending_exception_awaits = NULL;
    view->pending_exception_runtime_trace = NULL;
    view->pending_exception_line = 0;
    view->pending_exception_valid = 0;
}

static int debug_output_may_be_marker(const char *buffer, size_t length) {
    size_t start = 0;
    while (start < length && (buffer[start] == '\n' || buffer[start] == '\r'))
        ++start;
    if (start == length)
        return 1;
    static const char prefix[] = "__MEO_DEBUG_EXCEPTION_BEGIN__\n";
    size_t remaining = length - start;
    size_t compare = remaining < sizeof(prefix) - 1 ? remaining : sizeof(prefix) - 1;
    return memcmp(buffer + start, prefix, compare) == 0;
}

static const MeoDebugThrowSite *throw_site_for_frame(MeoDebugView *view,
                                                     MeoJson *frame) {
    MeoJson *source = meo_json_member(frame, "source");
    MeoJson *path = meo_json_member(source, "path");
    MeoJson *line_value = meo_json_member(frame, "line");
    unsigned long long line;
    if (!path || path->kind != MEO_JSON_STRING || !line_value ||
        !json_unsigned(line_value, &line))
        return NULL;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path,
                               path->u.text)) {
            source_id = i;
            break;
        }
    if (source_id == (size_t)-1)
        return NULL;
    size_t length = 0;
    char *text = read_source_file(path->u.text, &length);
    if (!text)
        return NULL;
    const MeoDebugThrowSite *found = NULL;
    for (size_t i = 0; i < meo_debug_map_throw_site_count(view->map); ++i) {
        const MeoDebugThrowSite *site = &meo_debug_map_throw_sites(view->map)[i];
        if (site->source_id == source_id &&
            line_at_offset(text, length, site->begin) == line) {
            found = site;
            break;
        }
    }
    free(text);
    return found;
}

static int frames_have_handler(MeoDebugView *view, MeoJson *frames) {
    if (!frames || frames->kind != MEO_JSON_ARRAY)
        return 0;
    for (size_t f = 0; f < frames->u.array.count; ++f) {
        MeoJson *frame = frames->u.array.items[f];
        MeoJson *source = meo_json_member(frame, "source");
        MeoJson *path = meo_json_member(source, "path");
        MeoJson *line_value = meo_json_member(frame, "line");
        unsigned long long line;
        if (!path || path->kind != MEO_JSON_STRING || !line_value ||
            !json_unsigned(line_value, &line))
            continue;
        size_t source_id = (size_t)-1;
        for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
            if (meo_debug_map_sources(view->map)[i].path &&
                source_paths_equal(meo_debug_map_sources(view->map)[i].path,
                                   path->u.text)) {
                source_id = i;
                break;
            }
        if (source_id == (size_t)-1)
            continue;
        size_t length = 0;
        char *text = read_source_file(path->u.text, &length);
        if (!text)
            continue;
        for (size_t i = 0; i < meo_debug_map_handler_count(view->map); ++i) {
            const MeoDebugHandler *handler = &meo_debug_map_handlers(view->map)[i];
            if (handler->source_id != source_id)
                continue;
            unsigned long long begin = line_at_offset(text, length, handler->try_begin);
            unsigned long long end = line_at_offset(text, length, handler->try_end);
            if (line >= begin && line <= end) {
                free(text);
                return 1;
            }
        }
        free(text);
    }
    return 0;
}

int meo_debug_view_translate(MeoDebugView *view, const char *body, size_t length,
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
    MeoJson *root = meo_json_parse(body, length, error, error_capacity);
    if (!root)
        return -1;
    if (translate_evaluate_response(view, root)) {
        char *text = NULL;
        size_t text_length = 0;
        int serialized = meo_json_serialize(root, &text, &text_length);
        meo_json_free(root);
        if (!serialized) {
            view_error(error, error_capacity,
                       "cannot serialize debugger evaluation response");
            return -1;
        }
        *rewritten = text;
        *rewritten_length = text_length;
        return 1;
    }
    if (view->throw_wait_sequence) {
        MeoJson *request_seq = meo_json_member(root, "request_seq");
        unsigned long long sequence;
        if (request_seq && json_unsigned(request_seq, &sequence) &&
            sequence == view->throw_wait_sequence) {
            view->throw_wait_sequence = 0;
            int stage = view->throw_state;
            if (stage == 1) {
                view->throw_state = 2;
                meo_json_free(root);
                return 2;
            }
            if (stage == 3) {
                view->throw_state = 0;
                view->step_request_kind = MEO_STEP_NONE;
                view->step_filtering = 0;
                char *event_text = view->throw_event;
                size_t event_length = view->throw_event_length;
                view->throw_event = NULL;
                view->throw_event_length = 0;
                meo_json_free(root);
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
    if (view->exception_info_request_seq) {
        MeoJson *request_seq = meo_json_member(root, "request_seq");
        unsigned long long sequence;
        if (request_seq && json_unsigned(request_seq, &sequence) &&
            sequence == view->exception_info_request_seq) {
            view->exception_info_request_seq = 0;
            char error_text[128];
            static const char info_template[] =
                "{\"exceptionId\":\"\",\"description\":\"\",\"breakMode\":\"always\","
                "\"details\":{\"message\":\"\",\"typeName\":\"\"}}";
            MeoJson *body = meo_json_parse(info_template, sizeof(info_template) - 1,
                                           error_text, sizeof(error_text));
            if (body) {
                MeoJson *details = meo_json_member(body, "details");
                meo_json_set(body, "exceptionId",
                             meo_json_new_string(view->last_exception_type
                                 ? view->last_exception_type : "MeoException"));
                char description[512];
                if (view->last_exception_message)
                    snprintf(description, sizeof(description),
                             "Meo exception %s (%s) at %s:%llu",
                             view->last_exception_type ? view->last_exception_type
                                                       : "MeoException",
                             view->last_exception_message,
                             view->last_exception_path ? view->last_exception_path
                                                       : "<unknown>",
                             view->last_exception_line);
                else
                    snprintf(description, sizeof(description),
                             "Meo exception %s at %s:%llu",
                             view->last_exception_type ? view->last_exception_type
                                                       : "MeoException",
                             view->last_exception_path ? view->last_exception_path
                                                       : "<unknown>",
                             view->last_exception_line);
                meo_json_set(body, "description", meo_json_new_string(description));
                meo_json_set(details, "typeName",
                             meo_json_new_string(view->last_exception_type
                                 ? view->last_exception_type : "MeoException"));
                meo_json_set(details, "message", meo_json_new_string(description));
                if (view->last_exception_frames) {
                    char trace_error[128];
                    MeoJson *frames = meo_json_parse(
                        view->last_exception_frames,
                        strlen(view->last_exception_frames),
                        trace_error, sizeof(trace_error));
                    if (frames && frames->kind == MEO_JSON_ARRAY) {
                        size_t capacity = 131072;
                        char *trace = calloc(1, capacity);
                        if (trace) {
                            size_t used = 0;
                            for (size_t i = 0; i < frames->u.array.count; ++i) {
                                MeoJson *frame = frames->u.array.items[i];
                                MeoJson *name = meo_json_member(frame, "name");
                                MeoJson *source = meo_json_member(frame, "source");
                                MeoJson *path = meo_json_member(source, "path");
                                MeoJson *line_value = meo_json_member(frame, "line");
                                unsigned long long line = 0;
                                if (line_value)
                                    json_unsigned(line_value, &line);
                                const char *name_text = name && name->kind == MEO_JSON_STRING
                                    ? name->u.text : "<frame>";
                                const char *path_text = path && path->kind == MEO_JSON_STRING
                                    ? path->u.text : "<unknown>";
                                const MeoDebugFunction *function =
                                    find_frame_function(view->map, name_text);
                                if (!function)
                                    continue;
                                char *display = function_display_name(function);
                                int written = snprintf(trace + used, capacity - used,
                                                       "at %s (%s:%llu)\n",
                                                       display ? display : "<frame>",
                                                       path_text, line);
                                free(display);
                                if (written < 0 || (size_t)written >= capacity - used) {
                                    used = capacity - 1;
                                    break;
                                }
                                used += (size_t)written;
                            }
                            meo_json_set(details, "stackTrace",
                                         meo_json_new_string(trace));
                            free(trace);
                        }
                    }
                    meo_json_free(frames);
                }
                if (view->last_exception_awaits) {
                    MeoJson *trace_value = meo_json_member(details, "stackTrace");
                    size_t old_length = trace_value && trace_value->kind == MEO_JSON_STRING
                        ? strlen(trace_value->u.text) : 0;
                    size_t await_length = strlen(view->last_exception_awaits);
                    char *combined = malloc(old_length + await_length + 1);
                    if (combined) {
                        if (old_length)
                            memcpy(combined, trace_value->u.text, old_length);
                        memcpy(combined + old_length, view->last_exception_awaits,
                               await_length + 1);
                        meo_json_set(details, "stackTrace",
                                     meo_json_new_string(combined));
                        free(combined);
                    }
                }
                if (view->last_exception_runtime_trace) {
                    meo_json_set(details, "runtimeTrace",
                                 meo_json_new_string(view->last_exception_runtime_trace));
                    MeoJson *trace_value = meo_json_member(details, "stackTrace");
                    size_t old_length = trace_value && trace_value->kind == MEO_JSON_STRING
                        ? strlen(trace_value->u.text) : 0;
                    size_t runtime_length = strlen(view->last_exception_runtime_trace);
                    char *combined = malloc(old_length + runtime_length + 1);
                    if (combined) {
                        if (old_length)
                            memcpy(combined, trace_value->u.text, old_length);
                        memcpy(combined + old_length, view->last_exception_runtime_trace,
                               runtime_length + 1);
                        meo_json_set(details, "stackTrace",
                                     meo_json_new_string(combined));
                        free(combined);
                    }
                }
                meo_json_set(root, "command", meo_json_new_string("exceptionInfo"));
                meo_json_set(root, "body", body);
                char *text = NULL;
                size_t text_length = 0;
                int serialized = meo_json_serialize(root, &text, &text_length);
                meo_json_free(root);
                if (!serialized) {
                    view_error(error, error_capacity, "cannot serialize exceptionInfo response");
                    return -1;
                }
                *rewritten = text;
                *rewritten_length = text_length;
                return 1;
            }
        }
    }
    if (view->exception_check_sequence) {
        MeoJson *request_seq = meo_json_member(root, "request_seq");
        unsigned long long sequence;
        if (request_seq && json_unsigned(request_seq, &sequence) &&
            sequence == view->exception_check_sequence) {
            view->exception_check_sequence = 0;
            MeoJson *body = meo_json_member(root, "body");
            MeoJson *frames = meo_json_member(body, "stackFrames");
            MeoJson *top = frames && frames->kind == MEO_JSON_ARRAY &&
                frames->u.array.count ? frames->u.array.items[0] : NULL;
            const MeoDebugThrowSite *site = top ? throw_site_for_frame(view, top) : NULL;
            MeoDebugThrowSite synthetic = {0};
            if (!site && view->pending_exception_valid) {
                synthetic.kind = MEO_DEBUG_THROW_SITE_THROW;
                synthetic.exception_type = view->pending_exception_type;
                synthetic.literal_message = view->pending_exception_message;
                site = &synthetic;
            }
            int caught = site && frames_have_handler(view, frames);
            char *frames_text = NULL;
            size_t frames_length = 0;
            if (site)
                meo_json_serialize(frames, &frames_text, &frames_length);
            unsigned long long exception_line = 0;
            char *exception_path = NULL;
            if (site && top) {
                if (view->pending_exception_valid) {
                    exception_line = view->pending_exception_line;
                    exception_path = strdup(view->pending_exception_path
                        ? view->pending_exception_path : "<unknown>");
                } else {
                    MeoJson *line_value = meo_json_member(top, "line");
                    MeoJson *source = meo_json_member(top, "source");
                    MeoJson *path_value = meo_json_member(source, "path");
                    if (line_value && json_unsigned(line_value, &exception_line) &&
                        path_value && path_value->kind == MEO_JSON_STRING)
                        exception_path = strdup(path_value->u.text);
                }
            }
            char *event_text = view->exception_event;
            size_t event_length = view->exception_event_length;
            view->exception_event = NULL;
            view->exception_event_length = 0;
            meo_json_free(root);
            if (!event_text) {
                view_error(error, error_capacity, "missing held exception stop event");
                return -1;
            }
            if (site && !view->stop_on_throw && view->stop_on_uncaught && caught) {
                free(event_text);
                free(frames_text);
                free(exception_path);
                clear_pending_exception(view);
                unsigned long long continue_sequence = 0;
                if (!send_step_request(view, "continue", 0, &continue_sequence,
                                       error, error_capacity))
                    return -1;
                view->step_wait_sequence = continue_sequence;
                view->step_wait_stage = 2;
                return 2;
            }
            if (site) {
                char *event_type = strdup(site->exception_type
                    ? site->exception_type : "MeoException");
                free(view->last_exception_type);
                free(view->last_exception_path);
                view->last_exception_type = strdup(site->exception_type
                    ? site->exception_type : "MeoException");
                free(view->last_exception_message);
                view->last_exception_message = site->literal_message
                    ? strdup(site->literal_message) : NULL;
                free(view->last_exception_awaits);
                view->last_exception_awaits =
                    view->pending_exception_valid && view->pending_exception_awaits
                        ? strdup(view->pending_exception_awaits) : NULL;
                free(view->last_exception_runtime_trace);
                view->last_exception_runtime_trace =
                    view->pending_exception_valid && view->pending_exception_runtime_trace
                        ? strdup(view->pending_exception_runtime_trace) : NULL;
                view->last_exception_path = exception_path;
                exception_path = NULL;
                view->last_exception_line = exception_line;
                view->has_last_exception = 1;
                free(view->last_exception_frames);
                view->last_exception_frames = frames_text;
                frames_text = NULL;
                clear_pending_exception(view);
                char parse_error[128];
                MeoJson *event_root = meo_json_parse(event_text, event_length,
                                                     parse_error, sizeof(parse_error));
                if (event_root) {
                    MeoJson *event_body = meo_json_member(event_root, "body");
                    meo_json_set(event_body, "reason", meo_json_new_string("exception"));
                    meo_json_set(event_body, "description", meo_json_new_string("Meo exception"));
                    meo_json_set(event_body, "text",
                                 meo_json_new_string(event_type
                                     ? event_type : "MeoException"));
                    free(event_text);
                    event_text = NULL;
                    size_t ignored = 0;
                    meo_json_serialize(event_root, &event_text, &ignored);
                    event_length = ignored;
                    meo_json_free(event_root);
                }
                free(event_type);
            }
            free(exception_path);
            free(frames_text);
            clear_pending_exception(view);
            *rewritten = event_text;
            *rewritten_length = event_length;
            return 1;
        }
    }
    if (view->step_wait_sequence) {
        MeoJson *request_seq = meo_json_member(root, "request_seq");
        unsigned long long sequence;
        if (request_seq && json_unsigned(request_seq, &sequence) &&
            sequence == view->step_wait_sequence) {
            view->step_wait_sequence = 0;
            int stage = view->step_wait_stage;
            view->step_wait_stage = 0;
            if (stage == 2) {
                meo_json_free(root);
                return 2;
            }
            if (stage == 1) {
                MeoJson *body = meo_json_member(root, "body");
                MeoJson *frames = meo_json_member(body, "stackFrames");
                MeoJson *top = frames && frames->kind == MEO_JSON_ARRAY &&
                    frames->u.array.count ? frames->u.array.items[0] : NULL;
                int visible = top && frame_is_source_visible(view, top);
                int same_origin_out = visible &&
                    view->step_request_kind == MEO_STEP_OUT &&
                    frame_same_as_previous_origin(view, top);
                int same_origin_in = visible &&
                    view->step_request_kind == MEO_STEP_IN &&
                    frame_same_as_previous_origin(view, top);
                if (visible && !same_origin_out && !same_origin_in) {
                    view->step_request_kind = MEO_STEP_NONE;
                    view->step_filtering = 0;
                    char *event_text = view->step_event;
                    size_t event_length = view->step_event_length;
                    view->step_event = NULL;
                    view->step_event_length = 0;
                    meo_json_free(root);
                    if (!event_text) {
                        view_error(error, error_capacity, "missing held step event");
                        return -1;
                    }
                    *rewritten = event_text;
                    *rewritten_length = event_length;
                    return 1;
                }
                unsigned long long next_sequence = 0;
                const char *auto_command = view->step_request_kind == MEO_STEP_IN
                    ? "stepIn" : "next";
                if (!send_step_request(view, auto_command, 0, &next_sequence,
                                       error, error_capacity)) {
                    meo_json_free(root);
                    return -1;
                }
                view->step_wait_sequence = next_sequence;
                view->step_wait_stage = 2;
                meo_json_free(root);
                return 2;
            }
        }
    }
    if (view->pending) {
        MeoJson *completed = NULL;
        int consumed = consume_prefetch(view, root, &completed, error, error_capacity);
        if (consumed < 0) {
            meo_json_free(root);
            return -1;
        }
        if (consumed == 1) {
            meo_json_free(root);
            return 2;
        }
        if (consumed == 2) {
            meo_json_free(root);
            char *text = NULL;
            size_t text_length = 0;
            int serialized = meo_json_serialize(completed, &text, &text_length);
            meo_json_free(completed);
            if (!serialized) {
                view_error(error, error_capacity, "cannot serialize translated DAP response");
                return -1;
            }
            *rewritten = text;
            *rewritten_length = text_length;
            return 1;
        }
    }
    MeoJson *type = meo_json_member(root, "type");
    MeoJson *command = meo_json_member(root, "command");
    MeoJson *event = meo_json_member(root, "event");
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "event") &&
        event && event->kind == MEO_JSON_STRING && !strcmp(event->u.text, "output")) {
        MeoJson *event_body = meo_json_member(root, "body");
        MeoJson *output = meo_json_member(event_body, "output");
        if (output && output->kind == MEO_JSON_STRING) {
            size_t output_length = strlen(output->u.text);
            if (view->debug_output_length + output_length + 1 >
                view->debug_output_capacity) {
                size_t capacity = view->debug_output_capacity
                    ? view->debug_output_capacity * 2 : 1024;
                while (capacity < view->debug_output_length + output_length + 1)
                    capacity *= 2;
                char *buffer = realloc(view->debug_output_buffer, capacity);
                if (buffer) {
                    view->debug_output_buffer = buffer;
                    view->debug_output_capacity = capacity;
                }
            }
            if (view->debug_output_buffer &&
                view->debug_output_length + output_length + 1 <=
                view->debug_output_capacity) {
                for (size_t i = 0; i < output_length; ++i)
                    if (output->u.text[i] != '\r')
                        view->debug_output_buffer[view->debug_output_length++] =
                            output->u.text[i];
                view->debug_output_buffer[view->debug_output_length] = '\0';
                int parsed = parse_debug_exception_marker(
                    view, view->debug_output_buffer);
                if (parsed == 1) {
                    view->debug_output_length = 0;
                    view->debug_output_buffer[0] = '\0';
                    meo_json_free(root);
                    return 2;
                }
                if (parsed == 2) {
                    meo_json_free(root);
                    return 2;
                }
                if (debug_output_may_be_marker(view->debug_output_buffer,
                                               view->debug_output_length)) {
                    meo_json_free(root);
                    return 2;
                }
                view->debug_output_length = 0;
                view->debug_output_buffer[0] = '\0';
            }
        }
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "event") &&
        event && event->kind == MEO_JSON_STRING && !strcmp(event->u.text, "stopped") &&
        (view->stop_on_throw || view->stop_on_uncaught) &&
        view->step_request_kind == MEO_STEP_NONE &&
        view->throw_state == 0 && !view->exception_check_sequence) {
        MeoJson *body = meo_json_member(root, "body");
        MeoJson *reason = meo_json_member(body, "reason");
        if (reason && reason->kind == MEO_JSON_STRING && !strcmp(reason->u.text, "breakpoint")) {
            char *event_text = NULL;
            size_t event_length = 0;
            if (!meo_json_serialize(root, &event_text, &event_length)) {
                view_error(error, error_capacity, "cannot hold exception stop event");
                meo_json_free(root);
                return -1;
            }
            free(view->exception_event);
            view->exception_event = event_text;
            view->exception_event_length = event_length;
            MeoJson *thread = meo_json_member(body, "threadId");
            if (thread && json_unsigned(thread, &view->step_thread_id)) {
                /* Use the stopped thread for the internal stack query. */
            }
            unsigned long long query_sequence = 0;
            if (!send_step_request(view, "stackTrace", 1, &query_sequence,
                                   error, error_capacity)) {
                meo_json_free(root);
                return -1;
            }
            view->exception_check_sequence = query_sequence;
            meo_json_free(root);
            return 2;
        }
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "event") &&
        event && event->kind == MEO_JSON_STRING && !strcmp(event->u.text, "stopped") &&
        view->throw_state == 2) {
        MeoJson *body = meo_json_member(root, "body");
        meo_json_set(body, "reason", meo_json_new_string("step"));
        char *event_text = NULL;
        size_t event_length = 0;
        if (!meo_json_serialize(root, &event_text, &event_length)) {
            view_error(error, error_capacity, "cannot hold throw handler stop event");
            meo_json_free(root);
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
            meo_json_free(root);
            return -1;
        }
        view->throw_state = 3;
        view->throw_wait_sequence = restore_sequence;
        meo_json_free(root);
        return 2;
    }
    if (type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "event") &&
        event && event->kind == MEO_JSON_STRING && !strcmp(event->u.text, "stopped") &&
        view->step_request_kind != MEO_STEP_NONE) {
        MeoJson *body = meo_json_member(root, "body");
        MeoJson *reason = meo_json_member(body, "reason");
        if (reason && reason->kind == MEO_JSON_STRING && !strcmp(reason->u.text, "step")) {
            char *event_text = NULL;
            size_t event_length = 0;
            if (!meo_json_serialize(root, &event_text, &event_length)) {
                view_error(error, error_capacity, "cannot hold translated DAP step event");
                meo_json_free(root);
                return -1;
            }
            free(view->step_event);
            view->step_event = event_text;
            view->step_event_length = event_length;
            MeoJson *thread = meo_json_member(body, "threadId");
            if (thread && json_unsigned(thread, &view->step_thread_id)) {
                /* Keep the thread chosen by the stopped event. */
            }
            unsigned long long query_sequence = 0;
            if (!send_step_request(view, "stackTrace", 1, &query_sequence,
                                   error, error_capacity)) {
                meo_json_free(root);
                return -1;
            }
            view->step_wait_sequence = query_sequence;
            view->step_wait_stage = 1;
            view->step_filtering = 1;
            meo_json_free(root);
            return 2;
        }
        view->step_request_kind = MEO_STEP_NONE;
        view->step_filtering = 0;
    }
    int changed = 0;
    if (view->have_active_reference && type && type->kind == MEO_JSON_STRING &&
        !strcmp(type->u.text, "response") && command &&
        command->kind == MEO_JSON_STRING && !strcmp(command->u.text, "variables")) {
        const MeoDebugLocal *struct_local = NULL;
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
    if (!changed && type && type->kind == MEO_JSON_STRING && !strcmp(type->u.text, "response") &&
        command && command->kind == MEO_JSON_STRING) {
        if (!strcmp(command->u.text, "stackTrace")) {
            MeoJson *response_body = meo_json_member(root, "body");
            MeoJson *response_frames = meo_json_member(response_body, "stackFrames");
            if (response_frames && response_frames->kind == MEO_JSON_ARRAY &&
                view->has_last_exception && view->last_exception_frames) {
                char cache_error[128];
                MeoJson *cached = meo_json_parse(
                    view->last_exception_frames,
                    strlen(view->last_exception_frames),
                    cache_error, sizeof(cache_error));
                if (cached && cached->kind == MEO_JSON_ARRAY &&
                    cached->u.array.count) {
                    meo_json_set(response_body, "stackFrames", cached);
                } else {
                    meo_json_free(cached);
                }
            }
            changed = translate_stack_trace(view, root);
        }
        else if (!strcmp(command->u.text, "initialize"))
            changed = translate_initialize_response(root);
        else if (!strcmp(command->u.text, "variables"))
            changed = translate_variables(view, root, &locals);
    }
    if (changed && locals) {
        int prefetched = start_prefetch(view, root, error, error_capacity);
        if (prefetched < 0) {
            meo_json_free(root);
            return -1;
        }
        if (prefetched == 1)
            return 2;
    }
    if (!changed) {
        int internal_response = 0;
        MeoJson *response_type = meo_json_member(root, "type");
        MeoJson *response_command = meo_json_member(root, "command");
        MeoJson *response_seq = meo_json_member(root, "request_seq");
        unsigned long long internal_sequence;
        if (response_type && response_type->kind == MEO_JSON_STRING &&
            !strcmp(response_type->u.text, "response") &&
            response_command && response_command->kind == MEO_JSON_STRING &&
            json_unsigned(response_seq, &internal_sequence) &&
            internal_sequence >= 0x40000000ULL)
            internal_response = 1;
        meo_json_free(root);
        return internal_response ? 2 : 0;
    }
    char *text = NULL;
    size_t text_length = 0;
    int serialized = meo_json_serialize(root, &text, &text_length);
    meo_json_free(root);
    if (!serialized) {
        view_error(error, error_capacity, "cannot serialize translated DAP response");
        return -1;
    }
    *rewritten = text;
    *rewritten_length = text_length;
    return 1;
}
