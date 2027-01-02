#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif
#endif
#include "debug_view.h"
#ifdef _WIN32
#include "../host/windows/debug_files.h"
#endif
#include "../../compiler/src/debug/source_stamp.h"
#include "debug_evaluate.h"
#include "ownership_snapshot.h"
#include "../common/debug_plan.h"
#include "../common/json.h"
#include "../../compiler/include/meo_debug_map.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* LLDB recycles handles. Only publish pause-local capabilities to clients. */
typedef struct {
    unsigned id, chain;
    unsigned long long raw;
    uint64_t offset;
    uint32_t function;
    int frame;
    const MeoDebugLocal *local;
    const MeoDebugField *parent;
    unsigned owner_frame, task_node;
    uint64_t task_cursor, task_layout, task_index, task_limit;
} DebugHandle;

/* Adapter-owned and valid only for the current pause. */
typedef struct {
    uint64_t *words;
    unsigned frame;
} OwnerSnapshot;

typedef struct {
    unsigned long long sequence, generation;
    DebugHandle handle;
    int cancelled;
} PendingRead;

struct TaskPage;
static void free_task_page(struct TaskPage *);

typedef struct PendingValues {
    struct PendingValues *next;
    MeoJson *root;
    MeoJson *target;
    unsigned long long sequence, generation, length;
    size_t cursor;
    unsigned index_plus_one;
    int evaluation, reading_bytes, inner_string;
    unsigned owner_frame;
    RegistryRead registry;
    OwnerCache *cache;
    uint64_t read_address;
    size_t read_size;
    unsigned long long deferred_seq;
    int details, task_query;
    struct TaskPage *page;
    size_t owner_reads, owner_bytes, cache_hits, cache_bytes;
    DebugHandle exception_scope;
} MeoPendingPrefetch;

typedef struct {
    unsigned long long sequence;
    const MeoDebugLocal *local;
    const MeoDebugField *field;
    char *source_expression;
    char *rejection;
    const char *rejected_command;
    unsigned long long generation;
    unsigned index_plus_one;
    DebugHandle frame;
    unsigned checked;
    int checking_parent;
    int cancelled;
    unsigned long long original_sequence;
} MeoEvaluatePending;

typedef struct {
    char *path;
    char *arguments;
} MeoBreakpointSet;

typedef struct {
    char *path;
    unsigned long long line;
    uint32_t function_id;
} MeoFrameLocation;

typedef struct HandlerSet {
    const char *path;
    char *install, *restore;
    size_t user_count, count;
    unsigned long long *ids;
    struct HandlerSet *next;
} HandlerSet;

static void release_handlers(HandlerSet *set) {
    while (set) {
        HandlerSet *next = set->next;
        free(set->ids);
        free(set->install);
        free(set->restore);
        free(set);
        set = next;
    }
}

enum {
    MEO_STEP_NONE = 0,
    MEO_STEP_NEXT = 1,
    MEO_STEP_IN = 2,
    MEO_STEP_OUT = 3
};

struct MeoDebugView {
    MeoDebugMap *map;
    int raw_c, hide_runner;
    volatile uint32_t current_function_id;
    volatile int have_current_function;
    OwnerSnapshot owners[8], tasks[8];
    int show_tasks;
    int inspect, profile;
    DebugHandle *handles;
    unsigned *handle_index;
    size_t handle_capacity;
    size_t handle_count;
    unsigned next_handle;
    _Atomic unsigned long long generation;
    unsigned char table_lock;
    PendingRead reads[128];
    size_t read_count;
    DebugHandle selected;
    uint32_t *frame_functions;
    size_t frame_count, frame_capacity;
    MeoDebugViewWriter writer;
    void *writer_context;
    char *(*resolve_path)(const char *);
    unsigned long long exception_breakpoint_id;
    int have_exception_breakpoint;
    MeoPendingPrefetch *pending;
    _Atomic unsigned long long next_sequence;
    MeoEvaluatePending *evaluations;
    size_t evaluation_count, evaluation_capacity;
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
    HandlerSet *handlers, *installing;
    char *resume;
    unsigned long long resume_seq;
    const char *resume_command;
    int restore_failed;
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
static char *checked_source(MeoDebugView *, size_t, size_t *);
static unsigned long long line_at_offset(const char *text, size_t length,
                                         unsigned long long offset);
static int source_paths_equal(const char *left, const char *right);
static const char *canonical_source_path(MeoDebugView *view, const char *path);

static char *read_source_file(const char *path, size_t *length) {
#ifdef _WIN32
    FILE *file = meo_debug_open_utf8(path);
#else
    FILE *file = fopen(path, "rb");
#endif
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
    if (fclose(file) || got != (size_t)end) {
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
    const char *inspect = getenv("MEO_DEBUG_OWNERSHIP");
    view->show_tasks = meo_debug_tasks_enabled();
    view->inspect = inspect && !strcmp(inspect, "1");
    const char *profile = getenv("MEO_DEBUG_OWNERSHIP_PROFILE");
    view->profile = view->inspect && profile && !strcmp(profile, "1");
    view->raw_c = meo_debug_raw_c_enabled();
    if (view->raw_c)
        return view;
    size_t length = 0;
    char *text = map_path ? read_source_file(map_path, &length) : NULL;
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

void meo_debug_view_hide_runner(MeoDebugView *view) {
    view->hide_runner = 1;
}

void meo_debug_view_destroy(MeoDebugView *view) {
    if (!view)
        return;
    meo_debug_map_destroy(view->map);

    free(view->frame_functions);
    for (size_t i = 0; i < view->evaluation_count; ++i) {
        free(view->evaluations[i].source_expression);
        free(view->evaluations[i].rejection);
    }
    free(view->evaluations);
    free(view->step_event);
    free(view->last_visible_source);
    free(view->last_caller_source);
    for (size_t i = 0; i < view->breakpoint_count; ++i) {
        free(view->breakpoint_sets[i].path);
        free(view->breakpoint_sets[i].arguments);
    }
    free(view->breakpoint_sets);
    free(view->throw_event);
    release_handlers(view->handlers);
    free(view->resume);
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
    free(view->handle_index);
    free(view->handles);
    while (view->pending) {
        MeoPendingPrefetch *p = view->pending;
        view->pending = p->next;
        free(p->cache);
        free(p->registry.rows);
        free_task_page(p->page);
        meo_json_free(p->root);
        free(p);
    }
    for (size_t i = 0; i < 8; ++i) {
        free(view->owners[i].words);
        free(view->tasks[i].words);
    }
    free(view);
}

void meo_debug_view_set_resolver(MeoDebugView *view, char *(*resolve)(const char *)) {
    view->resolve_path = resolve;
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
    /* MEO_ENTRY is renamed when the native main runs the scheduler. */
    if (!strcmp(name, "meo_task_main")) name = "main";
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
    char *text = checked_source(view, source_id, &length);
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

static char *checked_source(MeoDebugView *view, size_t id, size_t *length) {
    const char *path = meo_debug_map_sources(view->map)[id].path;
    char *text = read_source_file(path, length);
    if (text && meo_map_source_stamp(view->map, id) != meo_source_stamp(text, *length)) {
        free(text);
        return NULL;
    }
    return text;
}

/* LLDB line records do not identify a particular statement on a shared line. */
static const char *location_problem(MeoDebugView *view, size_t id, uint32_t function,
                                    unsigned long long line) {
    size_t size = 0;
    char *text = checked_source(view, id, &size);
    if (!text) return "Source unavailable or changed since compilation. Rebuild to debug.";
    uint64_t first = UINT64_MAX;
    const char *problem = NULL;
    size_t start = 0;
    for (unsigned long long n = 1; n < line && start < size; ++n) {
        const char *newline = strchr(text + start, '\n');
        start = newline ? (size_t)(newline - text) + 1 : size;
    }
    size_t end = start + strcspn(text + start, "\n");
    for (size_t i = 0; i < meo_debug_map_statement_count(view->map); ++i) {
        const MeoDebugStatement *st = &meo_debug_map_statements(view->map)[i];
        if (st->source_id != id || st->synthetic || st->begin < start || st->begin >= end ||
            (function != UINT32_MAX && function != st->function_id)) continue;
        if (first != UINT64_MAX && first != st->begin) {
            problem = "Multiple statements on this line. Exact location unavailable.";
            break;
        }
        first = st->begin;
    }
    free(text);
    return problem;
}

/* Request and response pumps run on separate threads. Do not hold
   this lock across adapter writes or reads. */
static void lock_tables(MeoDebugView *view) {
    while (__atomic_test_and_set(&view->table_lock, __ATOMIC_ACQUIRE)) {}
}

static void unlock_tables(MeoDebugView *view) {
    __atomic_clear(&view->table_lock, __ATOMIC_RELEASE);
}

static void invalidate_handles(MeoDebugView *view) {
    lock_tables(view);
    ++view->generation;
    view->handle_count = view->handle_capacity = 0;
    free(view->handle_index);
    free(view->handles);
    view->handle_index = NULL;
    view->handles = NULL;
    for (size_t i = 0; i < 8; ++i) {
        free(view->owners[i].words);
        free(view->tasks[i].words);
    }
    memset(view->owners, 0, sizeof(view->owners));
    memset(view->tasks, 0, sizeof(view->tasks));
    unlock_tables(view);
}

/* Stable DAP IDs for a pause. A separate index interns repeated paths
   (including cycles). Publication is append-only, so a failed page can
   unwind the bucket heads in reverse order without an allocation. */
static size_t handle_bucket(DebugHandle h, size_t capacity) {
    uint64_t key = h.raw ^ (h.task_cursor + h.task_index*31) ^ (h.task_layout*131) ^
                   h.task_limit*7 ^ h.offset ^ (uintptr_t)h.local ^ (uintptr_t)h.parent ^
                   (h.frame ? 0 : h.owner_frame);
    key = (key ^ (key >> 31)) * UINT64_C(0x9e3779b97f4a7c15);
    return (key ^ (key >> 32)) & (capacity-1);
}

static int grow_handles(MeoDebugView *v) {
    size_t capacity = v->handle_capacity ? 2*v->handle_capacity : 64;
    if (capacity > 32*1024*1024 / (sizeof(DebugHandle) + sizeof(unsigned))) return 0;
    unsigned *index = calloc(capacity, sizeof(*index));
    if (!index) return 0;
    DebugHandle *items = realloc(v->handles, capacity*sizeof(*items));
    if (!items) { free(index); return 0; }
    for (size_t i = 0; i < v->handle_count; ++i) {
        size_t b = handle_bucket(items[i], capacity);
        items[i].chain = index[b];
        index[b] = (unsigned)i+1;
    }
    free(v->handle_index);
    v->handle_index = index;
    v->handles = items;
    v->handle_capacity = capacity;
    return 1;
}

static void rollback_handles(MeoDebugView *v, size_t saved) {
    while (v->handle_count > saved) {
        DebugHandle h = v->handles[--v->handle_count];
        v->handle_index[handle_bucket(h, v->handle_capacity)] = h.chain;
        --v->next_handle;
    }
}

static unsigned publish_handle(MeoDebugView *view, DebugHandle h) {
    if (!view->handle_capacity && !grow_handles(view)) return 0;
    size_t bucket = handle_bucket(h, view->handle_capacity);
    for (unsigned i = view->handle_index[bucket]; i; i = view->handles[i-1].chain) {
        DebugHandle *old = &view->handles[i-1];
        if (old->task_node == h.task_node && old->task_cursor == h.task_cursor &&
            old->task_layout == h.task_layout && old->task_index == h.task_index &&
            old->task_limit == h.task_limit && old->raw == h.raw && old->frame == h.frame && old->function == h.function &&
            (h.frame || old->owner_frame == h.owner_frame) && old->offset == h.offset && old->local == h.local && old->parent == h.parent)
            return old->id;
    }
    if (view->next_handle == 0x7fffffff) return 0;
    if (view->handle_count == view->handle_capacity) {
        if (!grow_handles(view)) return 0;
        bucket = handle_bucket(h, view->handle_capacity);
    }
    h.chain = view->handle_index[bucket];
    view->handle_index[bucket] = (unsigned)view->handle_count+1;
    h.id = ++view->next_handle;
    if (h.frame) h.owner_frame = h.id;
    view->handles[view->handle_count++] = h;
    return h.id;
}

static DebugHandle lookup_handle(MeoDebugView *view, unsigned long long id, int frame) {
    if (id && id <= view->next_handle && view->next_handle-id < view->handle_count) {
        DebugHandle h = view->handles[view->handle_count-1-(view->next_handle-id)];
        if (h.id == id && h.frame == frame) return h;
    }
    return (DebugHandle){0};
}

static void fail_read(MeoJson *root, const char *message) {
    meo_json_remove(root, "body");
    meo_json_set(root, "success", meo_json_new_bool(0));
    meo_json_set(root, "message", meo_json_new_string(message));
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
        /* The test profile's entry has no source file on disk. Imported
           application mains never serve as the entry in this profile. */
        const char *source = function && view->hide_runner
            ? meo_debug_map_sources(view->map)[function->source_id].path : NULL;
        const char *leaf = source ? strrchr(source, '/') : NULL;
        const char *back = source ? strrchr(source, '\\') : NULL;
        if (back && (!leaf || back > leaf))
            leaf = back;
        if (!function || (leaf && !strcmp(leaf + 1, "__meo_test_runner.meo") &&
                          !strcmp(function->name, "main")) ||
            (function->synthetic &&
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
        unsigned long long mapped_line = 0;
        MeoJson *mapped_path = meo_json_member(meo_json_member(frame, "source"), "path");
        if (mapped_path && mapped_path->kind == MEO_JSON_STRING &&
            json_unsigned(meo_json_member(frame, "line"), &mapped_line)) {
            const char *problem = source_paths_equal(mapped_path->u.text,
                    meo_debug_map_sources(view->map)[function->source_id].path)
                ? location_problem(view, function->source_id, function_id, mapped_line)
                : "Source does not match compiled frame. Location unavailable.";
            if (problem) {
                meo_json_remove(frame, "source");
                meo_json_set(frame, "line", meo_json_new_number_unsigned(0));
                meo_json_set(frame, "column", meo_json_new_number_unsigned(0));
                meo_json_set(frame, "name", meo_json_new_string(problem));
            }
        }
        uint64_t frame_id = 0;
        MeoJson *id = meo_json_member(frame, "id");
        if (id && id->kind == MEO_JSON_NUMBER)
            frame_id = strtoull(id->u.text, NULL, 10);
        if (kept == view->frame_capacity) {
            size_t next = view->frame_capacity ? view->frame_capacity * 2 : 16;
            uint32_t *functions = realloc(view->frame_functions, next * sizeof(*functions));
            if (functions) view->frame_functions = functions;
            if (functions) view->frame_capacity = next;
        }
        if (kept < view->frame_capacity) {
            unsigned token = 0;
            if (mapped_line && meo_json_member(frame, "source")) {
                size_t length;
                char *text = checked_source(view, function->source_id, &length);
                if (text) {
                    size_t offset = 0;
                    for (unsigned long long line = 1; line < mapped_line && offset < length;)
                        line += text[offset++] == '\n';
                    while (offset < length && (text[offset] == ' ' || text[offset] == '\t'))
                        ++offset;
                    if (offset < length)
                        token = publish_handle(view, (DebugHandle){.raw=frame_id, .offset=offset,
                                                                 .function=function_id, .frame=1});
                    free(text);
                }
            }
            meo_json_set(frame, "id", meo_json_new_number_unsigned(token));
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
    free(view->last_visible_source);
    free(view->last_caller_source);
    view->last_visible_source = view->last_caller_source = NULL;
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
            (MeoFrameLocation){copy, number, i < view->frame_count ? view->frame_functions[i] : UINT32_MAX};
    }
    return 1;
}

static void observe_request(MeoDebugView *view, const char *body, size_t length, int validated) {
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
        command && command->kind == MEO_JSON_STRING) {
        const char *verb = command->u.text;
        if (!strcmp(verb, "continue") || !strcmp(verb, "next") ||
            !strcmp(verb, "stepIn") || !strcmp(verb, "stepOut") ||
            !strcmp(verb, "disconnect") || !strcmp(verb, "terminate"))
            invalidate_handles(view);
        unsigned long long cancelled;
        if (!strcmp(verb, "cancel") && json_unsigned(meo_json_member(arguments, "requestId"), &cancelled)) {
            lock_tables(view);
            for (size_t i = 0; i < view->read_count; ++i)
                if (view->reads[i].sequence == cancelled) view->reads[i].cancelled = 1;
            for (size_t i = 0; i < view->evaluation_count; ++i)
                if (view->evaluations[i].original_sequence == cancelled) view->evaluations[i].cancelled = 1;
            unlock_tables(view);
        }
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
        validated && !strcmp(command->u.text, "setBreakpoints") && arguments &&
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

void meo_debug_view_observe_request(MeoDebugView *view, const char *body, size_t length) {
    observe_request(view, body, length, 0);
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

static const MeoDebugLocal *find_local(const MeoDebugView *view, DebugHandle scope, const char *c_name) {
    if (!view->map || !c_name)
        return NULL;
    for (size_t i = 0; i < meo_debug_map_local_count(view->map); ++i) {
        const MeoDebugLocal *local = &meo_debug_map_locals(view->map)[i];
        if (local->function_id == scope.function && local->c_name &&
            (!local->has_scope || (scope.offset >= local->scope_begin &&
                                   scope.offset < local->scope_end)) &&
            !strcmp(local->c_name, c_name))
            return local;
    }
    return NULL;
}

#include "../../compiler/src/debug/scalar_facts.h"

static int primitive_local_type(const char *type) {
#define MEO_SCALAR_NAME(storage, spelling, kind, primitive, width) if (!strcmp(type, spelling)) return primitive;
    MEO_DEBUG_SCALARS(MEO_SCALAR_NAME)
#undef MEO_SCALAR_NAME
    /* Adapter spellings, not additional Meo source types. */
    static const char *const names[] = {
        "float", "byte", "uint", "int"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (!strcmp(type, names[i]))
            return 1;
    return 0;
}

static int debug_literal_number(const char *text, long long *number) {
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
        const char *escapes = "abfnrtv";
        const char *escape = *text ? strchr(escapes, *text) : NULL;
        *number = escape ? "\a\b\f\n\r\t\v"[escape - escapes] : (unsigned char)*text;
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
    if (!text || *text < '0' || *text > '9')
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
    if (!strcmp(type, "string") || !strcmp(type, "string?"))
        return 1;
    if (strchr(type, '?')) {
        char base[128];
        size_t length = strlen(type);
        if (length && length < sizeof(base) && type[length - 1] == '?') {
            memcpy(base, type, length + 1);
            base[length - 1] = '\0';
            return primitive_local_type(base);
        }
    }
    return 0;
}

static int child_is_true(const char *text);

static const char *string_member(MeoJson *object, const char *key) {
    MeoJson *value = meo_json_member(object, key);
    return value && value->kind == MEO_JSON_STRING ? value->u.text : "";
}

static const char *direct_child(const MeoDebugField *parent, const MeoDebugField *field) {
    const char *name = field->name;
    if (parent) {
        size_t n = strlen(parent->name);
        if (strncmp(name, parent->name, n) || name[n] != '.')
            return NULL;
        name += n + 1;
    }
    return strchr(name, '.') ? NULL : name;
}

static const uint64_t *ownership(MeoDebugView *view, unsigned frame) {
    for (size_t i = 0; frame && i < 8; ++i)
        if (view->owners[i].frame == frame)
            return view->owners[i].words;
    return NULL;
}

static const char *owner_summary(MeoDebugView *view, DebugHandle h, MeoDebugOwnership role,
                                 const char *type, const char *raw, char *out, size_t size) {
    const uint64_t *words = ownership(view, h.owner_frame);
    if (!words || strncmp(raw, "0x", 2))
        return "<unavailable>";
    char *end;
    uint64_t address = strtoull(raw, &end, 16);
    if (*end && *end != ' ')
        return "<unavailable>";
    if (!address)
        return "null";
    int expired = 0;
    const uint64_t *row = role == MEO_DEBUG_OWNERSHIP_WEAK ?
        weak_row(words, address, &expired) : object_row(words, address);
    if (!row)
        return expired ? "<expired>" : "<unavailable>";
    const uint64_t *parent = object_row(words, row[1]);
    const char *kind = role == MEO_DEBUG_OWNERSHIP_WEAK ? "weak live" :
                       role == MEO_DEBUG_OWNERSHIP_EMBEDDED ? "embedded" : "strong";
    snprintf(out, size, "%s #%llu (%s", type, (unsigned long long)row[3], kind);
    size_t n = strlen(out);
    if (parent)
        snprintf(out+n, size-n, ", parent #%llu)", (unsigned long long)parent[3]);
    else
        snprintf(out+n, size-n, ", root)");
    return out;
}

static int set_owned_member(MeoJson *object, const char *key, MeoJson *value) {
    if (value && meo_json_set(object, key, value))
        return 1;
    meo_json_free(value);
    return 0;
}

static void present_value(MeoDebugView *view, MeoJson *value, const char *key,
                          DebugHandle h, unsigned index_plus_one) {
    const MeoDebugLocal *local = h.local;
    const MeoDebugField *field = h.parent;
    const char *type = field ? field->type : local->type;
    MeoDebugOwnership role = field ? field->ownership : local->ownership;
    const char *text = string_member(value, key);
    static const char *const roles[] = {
        "value", "strong", "weak", "embedded", "borrowed", "native", "unknown"
    };
    if (view->inspect && (unsigned)role < sizeof(roles)/sizeof(*roles))
        set_owned_member(value, "meoOwnership", meo_json_new_string(roles[role]));
    int enumeration = !strncmp(string_member(value, "type"), "meo_enum_", 9);
    meo_json_remove(value, "memoryReference");
    meo_json_remove(value, "evaluateName");
    meo_json_remove(value, "declarationLocationReference");
    meo_json_remove(value, "namedVariables");
    meo_json_remove(value, "indexedVariables");
    meo_json_set(value, "type", meo_json_new_string(type));
    h.frame = 0;
    h.raw = 0;
    json_unsigned(meo_json_member(value, "variablesReference"), &h.raw);
    if ((role == MEO_DEBUG_OWNERSHIP_VALUE || role == MEO_DEBUG_OWNERSHIP_STRONG) &&
        (variable_needs_prefetch(type) || index_plus_one)) {
        meo_json_set(value, key, meo_json_new_string("<unavailable>"));
        return;
    }
    unsigned id = 0;
    long long number;
    char buffer[160];
    const char *display = NULL;
    if (view->inspect && role == MEO_DEBUG_OWNERSHIP_NATIVE)
        display = !strcmp(type, "NativePtr") || !strcmp(type, "NativeConstPtr") ?
                  "<unavailable>" : "<native resource>";
    else if (view->inspect && role >= MEO_DEBUG_OWNERSHIP_STRONG &&
             role <= MEO_DEBUG_OWNERSHIP_EMBEDDED) {
        display = owner_summary(view, h, role, type, text, buffer, sizeof(buffer));
        if (display == buffer && role == MEO_DEBUG_OWNERSHIP_STRONG && h.raw && local->field_count)
            id = publish_handle(view, h);
    } else if (role == MEO_DEBUG_OWNERSHIP_WEAK || role >= MEO_DEBUG_OWNERSHIP_BORROWED)
        display = "<unavailable>";
    else if (!strcmp(type, "bool"))
        display = child_is_true(text) ? "true" : "false";
    else if ((!strcmp(type, "int8") || !strcmp(type, "uint8")) &&
             *text == '\'' && debug_literal_number(text, &number)) {
        /* LLDB renders C byte types as character literals. */
        if (!strcmp(type, "int8") && number > INT8_MAX) number -= UINT8_MAX + 1;
        snprintf(buffer, sizeof(buffer), "%lld", number);
        display = buffer;
    } else if (enumeration && debug_literal_number(text, &number)) {
        snprintf(buffer, sizeof(buffer), "%s(%lld)", type, number);
        display = buffer;
    } else if (!primitive_local_type(type)) {
        display = type;
        if (role != MEO_DEBUG_OWNERSHIP_VALUE && !strncmp(text, "0x", 2) &&
            !strtoull(text, NULL, 16))
            display = "null";
        else if (h.raw)
            for (size_t i = 0; i < local->field_count; ++i)
                if (direct_child(field, &local->fields[i])) {
                    id = publish_handle(view, h);
                    break;
                }
    }
    if (display)
        meo_json_set(value, key, meo_json_new_string(display));
    meo_json_set(value, "variablesReference", meo_json_new_number_unsigned(id));
}

static int debug_value_utf8(const unsigned char *, size_t);
static size_t string_boundary(const unsigned char *data, size_t count, uint64_t length) {
    if (count < length) {
        size_t boundary = count;
        while (boundary && count - boundary < 3 && !debug_value_utf8(data, boundary))
            --boundary;
        if (debug_value_utf8(data, boundary)) return boundary;
    }
    return count;
}
static char *render_string_bytes(const unsigned char *, size_t, unsigned long long);
#include "task_snapshot.h"

static void describe_counts(const uint64_t *words, char *buffer, size_t capacity) {
    snprintf(buffer, capacity, "%llu objects, %llu weak controls, %llu weak entries",
             (unsigned long long)words[1], (unsigned long long)words[2],
             (unsigned long long)words[3]);
}

static int translate_variables(MeoDebugView *view, MeoJson *root, int *locals, DebugHandle *storage) {
    MeoJson *variables = meo_json_member(meo_json_member(root, "body"), "variables");
    if (!variables || variables->kind != MEO_JSON_ARRAY)
        return 0;
    *locals = 1;
    int delivered = 0;
    const char *status = NULL;
    const MeoDebugField *delivery = view->selected.parent ? NULL :
        meo_debug_delivery(view->selected.local, &status);
    if (delivery && status) {
        for (size_t i = 0; i < variables->u.array.count; ++i) {
            MeoJson *item = variables->u.array.items[i];
            if (!strcmp(string_member(item, "name"), status)) {
                const char *s = string_member(item, "value");
                delivered = meo_debug_delivery_received(s);
                break;
            }
        }
    }
    size_t native_count = variables->u.array.count;
    for (size_t i = 0; i < variables->u.array.count;) {
        MeoJson *value = variables->u.array.items[i];
        const char *raw = string_member(value, "name");
        const char *name = NULL;
        DebugHandle h = view->selected;
        if (!h.local) {
            if (!strcmp(raw, "meo_exception_state")) {
                *storage = h;
                storage->raw = 0;
                json_unsigned(meo_json_member(value, "variablesReference"), &storage->raw);
            }
            h.local = find_local(view, h, raw);
            if (h.local)
                name = h.local->name;
        } else {
            for (size_t j = 0; j < h.local->field_count; ++j) {
                const MeoDebugField *f = &h.local->fields[j];
                if (delivery == f && !delivered) continue;
                if (!strcmp(f->c_name, raw) && (name = direct_child(h.parent, f))) {
                    h.parent = f;
                    break;
                }
            }
        }
        if (!name || i >= 128) {
            meo_json_array_remove(variables, i);
            continue;
        }
        meo_json_set(value, "name", meo_json_new_string(name));
        present_value(view, value, "value", h, 0);
        ++i;
    }
    if (view->profile && !view->selected.local)
        fprintf(stderr, "locals native=%zu mapped=%zu\n", native_count, variables->u.array.count);
    const uint64_t *words = ownership(view, view->selected.owner_frame);
    if (words && !view->selected.local && variables->u.array.count < 128) {
        char counts[160];
        describe_counts(words, counts, sizeof(counts));
        MeoJson *item = meo_json_new_object();
        if (!item || !set_owned_member(item, "name", meo_json_new_string("[isolate]")) ||
            !set_owned_member(item, "value", meo_json_new_string(counts)) ||
            !set_owned_member(item, "variablesReference", meo_json_new_number_unsigned(0)) ||
            !meo_json_append(variables, item))
            meo_json_free(item);
    }
    return 1;
}

static int append_evaluate_pending(MeoDebugView *view,
                                   unsigned long long sequence,
                                   const MeoDebugLocal *local,
                                   const MeoDebugField *field,
                                   const char *source_expression,
                                   const char *rejection) {
    if (view->evaluation_count >= 128)
        return 0;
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
    MeoEvaluatePending pending = {sequence, local, field, NULL, NULL, NULL};
    pending.generation = view->generation;
    pending.original_sequence = sequence;
    pending.source_expression = strdup(!rejection && source_expression ? source_expression : "");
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


static int rewrite_read(
    MeoDebugView *view, const char *body, size_t length, char **rewritten,
    size_t *rewritten_length, char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!view || view->raw_c || !body)
        return 0;
    char parse_error[128];
    MeoJson *root = meo_json_parse(body, length, parse_error, sizeof(parse_error));
    if (!root)
        return -1;
    MeoJson *type = meo_json_member(root, "type");
    MeoJson *command = meo_json_member(root, "command");
    if (command && command->kind == MEO_JSON_STRING &&
        (!strcmp(command->u.text, "scopes") || !strcmp(command->u.text, "variables") ||
         !strcmp(command->u.text, "stackTrace") || !strcmp(command->u.text, "readMemory"))) {
        int scopes = !strcmp(command->u.text, "scopes");
        int stack = !strcmp(command->u.text, "stackTrace");
        const char *key = scopes ? "frameId" : "variablesReference";
        MeoJson *args = meo_json_member(root, "arguments");
        unsigned long long seq, id = 0;
        json_unsigned(meo_json_member(args, key), &id);
        DebugHandle h = lookup_handle(view, id, scopes);
        if (!json_unsigned(meo_json_member(root, "seq"), &seq) || view->read_count >= 128) {
            meo_json_free(root);
            return -1;
        }
        if ((!h.id && !stack) || !strcmp(command->u.text, "readMemory")) {
            if (!append_evaluate_pending(view, seq, NULL, NULL, "", "Stale or unavailable debugger reference.")) {
                meo_json_free(root);
                return -1;
            }
            view->evaluations[view->evaluation_count-1].rejected_command =
                scopes ? "scopes" : !strcmp(command->u.text, "variables") ? "variables" : "readMemory";
            meo_json_remove(root, "arguments");
            meo_json_set(root, "command", meo_json_new_string("threads"));
        } else {
            view->reads[view->read_count++] = (PendingRead){seq, view->generation, h};
            if (stack) {
                meo_json_free(root);
                return 0;
            }
            if (h.task_node) {
                /* A harmless sequencing reply, never a target frame or expression. */
                meo_json_remove(root, "arguments");
                if (!set_owned_member(root, "command", meo_json_new_string("threads"))) {
                    --view->read_count;
                    meo_json_free(root);
                    return -1;
                }
            } else meo_json_set(args, key, meo_json_new_number_unsigned(h.raw));
        }
        int ok = meo_json_serialize(root, rewritten, rewritten_length);
        meo_json_free(root);
        return ok ? 1 : -1;
    }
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
        return -1;
    }
    const char *rejection = NULL;
    char evaluation_error[256] = {0};
    MeoDebugEvaluation evaluation = {0};
    unsigned long long frame_id = 0;
    DebugHandle selected = {0};
    if (!json_unsigned(frame_value, &frame_id)) {
        rejection = "Meo debug hover: selected frame is no longer available.";
    } else {
        selected = lookup_handle(view, frame_id, 1);
        if (!selected.id) {
            rejection = "Meo debug hover: selected frame is no longer available.";
        } else {
            int prepared = meo_debug_evaluate_prepare(view->map, selected.function, selected.offset,
                expression->u.text, 0, &evaluation, evaluation_error,
                sizeof(evaluation_error));
            if (prepared < 0) {
                meo_debug_evaluate_dispose(&evaluation);
                meo_json_free(root);
                view_error(error, error_capacity, "cannot allocate debugger evaluation");
                return -1;
            }
            if (prepared && (evaluation.checking_parent == 2 ||
                (evaluation.field ? evaluation.field->ownership : evaluation.local->ownership) == MEO_DEBUG_OWNERSHIP_WEAK)
                && !ownership(view, selected.id))
                rejection = "Weak inspection unavailable for this frame.";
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
    MeoEvaluatePending *pending = &view->evaluations[view->evaluation_count-1];
    pending->index_plus_one = evaluation.index_plus_one;
    pending->frame = selected;
    pending->checking_parent = evaluation.checking_parent;
    if (rejection) {
        pending->rejected_command = "evaluate";
        meo_json_remove(root, "arguments");
        meo_json_set(root, "command", meo_json_new_string("threads"));
    } else if (!meo_json_set(arguments, "context", meo_json_new_string("watch")) ||
               !meo_json_set(arguments, "frameId", meo_json_new_number_unsigned(selected.raw)) ||
               !meo_json_set(arguments, "expression", meo_json_new_string(evaluation.expression))) {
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


int meo_debug_view_rewrite_evaluate_request(
    MeoDebugView *view, const char *body, size_t length, char **rewritten,
    size_t *rewritten_length, char *error, size_t error_capacity) {
    if (!view)
        return 0;
    lock_tables(view);
    int result = rewrite_read(view, body, length, rewritten, rewritten_length, error, error_capacity);
    unlock_tables(view);
    return result;
}

static int translate_evaluate_response(MeoDebugView *view, MeoJson *root, unsigned *index_out,
                                       char *follow, size_t capacity) {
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
    if (pending.sequence != pending.original_sequence)
        meo_json_set(root, "request_seq", meo_json_new_number_unsigned(pending.original_sequence));
    if (pending.rejection || pending.cancelled) {
        if (pending.rejected_command)
            meo_json_set(root, "command", meo_json_new_string(pending.rejected_command));
        fail_read(root, pending.cancelled ? "Paused read cancelled." : pending.rejection);
        free(pending.source_expression);
        free(pending.rejection);
        return 1;
    }
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *success = meo_json_member(root, "success");
    if (success && success->kind == MEO_JSON_BOOL && success->u.boolean && body &&
        body->kind == MEO_JSON_OBJECT) {
        if (pending.generation != view->generation)
            fail_read(root, "Paused read interrupted.");
        else if (pending.checking_parent) {
            const char *text = string_member(body, "result");
            char *end;
            unsigned long long address = strtoull(text, &end, 16);
            int expired = 0;
            const uint64_t *words = ownership(view, pending.frame.id);
            int list_check = pending.checking_parent == MEO_DEBUG_CHECK_LIST;
            int receive_check = pending.checking_parent == MEO_DEBUG_CHECK_RECEIVE;
            int scalar_check = list_check || receive_check;
            if (receive_check && !meo_debug_delivery_received(text))
                fail_read(root, "ReceiveResult payload unavailable.");
            else if (list_check && strcmp(text, "1"))
                fail_read(root, !strcmp(text, "0") ? "List index out of bounds or invalid storage." :
                          "List layout unavailable.");
            else if (!scalar_check && (strncmp(text, "0x", 2) || (*end && *end != ' ') || address == UINT64_MAX))
                fail_read(root, "Parent unavailable.");
            else if (!address && pending.checking_parent > 1) {
                meo_json_set(body, "result", meo_json_new_string("null"));
                meo_json_set(body, "type", meo_json_new_string("null"));
                meo_json_set(body, "variablesReference", meo_json_new_number_unsigned(0));
                meo_json_remove(body, "memoryReference");
            } else if (!address)
                fail_read(root, "Cannot read a field of a null parent.");
            else if (pending.checking_parent == 2 && !weak_row(words, address, &expired))
                fail_read(root, expired ? "Weak target expired." : "Weak target unavailable.");
            else if (!scalar_check && pending.checking_parent != 2 && view->inspect && !object_row(words, address))
                fail_read(root, "Object unavailable in the selected isolate.");
            else {
                MeoDebugEvaluation part = {0};
                char why[128];
                int ready = meo_debug_evaluate_prepare(view->map, pending.frame.function,
                    pending.frame.offset, pending.source_expression, ++pending.checked,
                    &part, why, sizeof(why));
                if (ready == 1) {
                    pending.sequence = view->next_sequence++;
                    pending.checking_parent = part.checking_parent;
                    /* The parser admits only generated identifiers and fixed C punctuation. */
                    int n = snprintf(follow, capacity,
                        "{\"type\":\"request\",\"seq\":%llu,\"command\":\"evaluate\","
                        "\"arguments\":{\"frameId\":%llu,\"context\":\"watch\",\"expression\":\"%s\"}}",
                        pending.sequence, pending.frame.raw, part.expression);
                    meo_debug_evaluate_dispose(&part);
                    if (n > 0 && (size_t)n < capacity) {
                        view->evaluations[view->evaluation_count++] = pending;
                        return 2;
                    }
                }
                fail_read(root, "Field unavailable.");
            }
        } else {
            DebugHandle h = pending.frame;
            h.local = pending.local;
            h.parent = pending.field;
            *index_out = pending.index_plus_one;
            present_value(view, body, "result", h, *index_out);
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


static int child_is_true(const char *text) {
    return !strcmp(text, "true") || !strcmp(text, "1") || !strcmp(text, "yes") ||
           !strcmp(text, "'\\x01'") || !strcmp(text, "'\\1'");
}

static int debug_value_utf8(const unsigned char *text, size_t length) {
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
    count = string_boundary(data, count, full_length);
    int utf8 = debug_value_utf8(data, count);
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
            if (written < 0) {
                free(result);
                return NULL;
            }
            used += (size_t)written;
        }
    }
    result[used++] = '"';
    snprintf(result + used, capacity - used, " [%llu bytes%s]", full_length,
             count < full_length ? ", truncated" : utf8 ? "" : ", escaped");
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
        if ((values[2] < 0 && (values[3] >= 0 || (values[1] & 15))) ||
            (values[3] < 0 && (i+4 != length || (values[2] >= 0 && (values[2] & 3)))))
            goto fail;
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

enum { PREVIEW_BYTES = 4096, MAX_PENDING_VALUES = 32 };

static MeoJson *child_named(MeoJson *children, const char *name) {
    if (children && children->kind == MEO_JSON_ARRAY && children->u.array.count <= 128)
        for (size_t i = 0; i < children->u.array.count; ++i)
            if (!strcmp(string_member(children->u.array.items[i], "name"), name))
                return children->u.array.items[i];
    return NULL;
}

static int child_size(MeoJson *children, const char *name, unsigned long long *out) {
    MeoJson *child = child_named(children, name);
    const char *value = string_member(child, "value");
    return *value >= '0' && *value <= '9' && json_unsigned(meo_json_member(child, "value"), out);
}

static int query_value(MeoDebugView *view, MeoPendingPrefetch *p,
                       unsigned long long reference, unsigned long long count) {
    char message[320];
    p->sequence = view->next_sequence++;
    p->reading_bytes = count != 0;
    if (p->owner_frame && count) {
        p->read_address = reference;
        p->read_size = (size_t)count;
        ++p->owner_reads;
        p->owner_bytes += count;
    }
    int n = snprintf(message, sizeof(message), count ?
        "{\"seq\":%llu,\"type\":\"request\",\"command\":\"readMemory\","
        "\"arguments\":{\"memoryReference\":\"0x%llx\",\"count\":%llu}}" :
        "{\"seq\":%llu,\"type\":\"request\",\"command\":\"variables\","
        "\"arguments\":{\"variablesReference\":%llu,\"count\":128}}",
        p->sequence, reference, count);
    return n > 0 && (size_t)n < sizeof(message) && view->writer &&
           view->writer(view->writer_context, message, (size_t)n) ? 1 : -1;
}

static int next_value(MeoDebugView *view, MeoPendingPrefetch *p) {
    if (p->generation != view->generation) {
        fail_read(p->root, "Paused read interrupted.");
        return 0;
    }
    MeoJson *body = meo_json_member(p->root, "body");
    MeoJson *values = meo_json_member(body, "variables");
    size_t count = p->evaluation ? 1 : values && values->kind == MEO_JSON_ARRAY ? values->u.array.count : 0;
    while (p->cursor < count) {
        MeoJson *target = p->evaluation ? body : values->u.array.items[p->cursor];
        ++p->cursor;
        if (!p->index_plus_one && !variable_needs_prefetch(string_member(target, "type")))
            continue;
        unsigned long long ref = 0;
        json_unsigned(meo_json_member(target, "variablesReference"), &ref);
        meo_json_set(target, "variablesReference", meo_json_new_number_unsigned(0));
        if (!ref) {
            if (p->evaluation)
                fail_read(p->root, "Value unavailable.");
            continue;
        }
        p->target = target;
        p->inner_string = 0;
        return query_value(view, p, ref, 0);
    }
    return 0;
}

static int start_prefetch(MeoDebugView *view, MeoJson *root, DebugHandle storage, int evaluation,
                          unsigned index, unsigned long long generation, char *error, size_t capacity) {
    size_t count = 0;
    for (MeoPendingPrefetch *item = view->pending; item; item = item->next)
        ++count;
    if (count >= MAX_PENDING_VALUES) {
        fail_read(root, "Too many pending paused reads.");
        return 0;
    }
    MeoPendingPrefetch *p = calloc(1, sizeof(*p));
    if (!p) {
        view_error(error, capacity, "cannot allocate paused value reader");
        return -1;
    }
    p->root = root;
    p->generation = generation;
    p->evaluation = evaluation;
    p->index_plus_one = index;
    p->exception_scope = storage;
    int started = storage.raw ? query_value(view, p, storage.raw, 0) : next_value(view, p);
    if (started == 1) {
        p->next = view->pending;
        view->pending = p;
    } else {
        free(p);
        if (started < 0)
            view_error(error, capacity, "cannot query debugger child values");
    }
    return started;
}

static int read_value(MeoDebugView *view, MeoPendingPrefetch *p, MeoJson *root) {
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *children = meo_json_member(body, "variables");
    if (p->exception_scope.raw) {
        /* LLDB returns the fields of the compiler's heap frame. Expose
           only mapped, in-scope locals, never its cleanup owner. */
        MeoJson *values = meo_json_member(meo_json_member(p->root, "body"), "variables");
        DebugHandle h = p->exception_scope;
        p->exception_scope.raw = 0;
        lock_tables(view);
        for (size_t i = 0; p->generation == view->generation &&
             children && children->kind == MEO_JSON_ARRAY && i < children->u.array.count &&
             values && values->kind == MEO_JSON_ARRAY && values->u.array.count < 128; ++i) {
            MeoJson *child = children->u.array.items[i];
            const char *name = string_member(child, "name");
            if (strncmp(name, "meo_frame_", 10) || !(h.local = find_local(view, h, name))) continue;
            if (!set_owned_member(child, "name", meo_json_new_string(h.local->name)) ||
                !meo_json_append(values, child)) break;
            children->u.array.items[i] = NULL;
            present_value(view, child, "value", h, 0);
        }
        unlock_tables(view);
        return next_value(view, p);
    }
    const char *type = string_member(p->target, "type");
    const char *key = p->evaluation ? "result" : "value";
    const char *display = NULL;
    const char *failure = "Value unavailable.";
    char number[48];
    char *owned = NULL;
    if (!body)
        goto finish;
    if (p->reading_bytes) {
        const char *data = string_member(body, "data");
        size_t expected = p->length > PREVIEW_BYTES ? PREVIEW_BYTES : (size_t)p->length;
        size_t size = 0;
        unsigned char *bytes = strlen(data) == (expected + 2) / 3 * 4 ?
            decode_base64(data, &size) : NULL;
        if (bytes && size == expected) {
            if (p->index_plus_one) {
                const MeoDebugElement *element = meo_debug_list_element(type);
                if (element && element->width == size &&
                    render_debug_scalar(number, sizeof(number), element->name, element->kind, bytes, size)) {
                    display = number;
                    meo_json_set(p->target, "type", meo_json_new_string(element->name));
                    if (view->inspect)
                        set_owned_member(p->target, "meoOwnership", meo_json_new_string("value"));
                }
            } else {
                owned = render_string_bytes(bytes, size, p->length);
                display = owned;
            }
        }
        free(bytes);
    } else if (!p->inner_string && strchr(type, '?')) {
        const char *present = string_member(child_named(children, "present"), "value");
        MeoJson *inner = child_named(children, "value");
        if (child_is_true(present)) {
            if (!strcmp(type, "string?")) {
                unsigned long long ref;
                if (json_unsigned(meo_json_member(inner, "variablesReference"), &ref) && ref) {
                    p->inner_string = 1;
                    return query_value(view, p, ref, 0);
                }
            } else if (inner)
                display = string_member(inner, "value");
        } else if (!strcmp(present, "false") || !strcmp(present, "0") ||
                   !strcmp(present, "'\\0'") || !strcmp(present, "'\\x00'"))
            display = "null";
    } else {
        const char *address = string_member(child_named(children, p->index_plus_one ? "storage" : "bytes"), "value");
        unsigned long long offset = 0;
        if (p->index_plus_one) {
            unsigned long long count, capacity, width;
            const MeoDebugElement *element = meo_debug_list_element(type);
            if (!child_size(children, "count", &count) || !child_size(children, "capacity", &capacity) ||
                !child_size(children, "element_size", &width) || !element || width != element->width ||
                count > capacity || capacity > SIZE_MAX / width)
                goto finish;
            if (p->index_plus_one > count) {
                failure = "List index out of bounds.";
                goto finish;
            }
            offset = (p->index_plus_one - 1) * width;
            p->length = width;
        } else if (!child_size(children, "length", &p->length))
            goto finish;
        if (!p->length)
            display = "\"\" [0 bytes]";
        else {
            char *end;
            unsigned long long ptr = strtoull(address, &end, 16);
            unsigned long long count = p->length > PREVIEW_BYTES ? PREVIEW_BYTES : p->length;
            if (!strncmp(address, "0x", 2) && ptr && (!*end || *end == ' ') &&
                ptr <= UINT64_MAX - offset - count)
                return query_value(view, p, ptr + offset, count);
        }
    }
finish:
    if (display)
        meo_json_set(p->target, key, meo_json_new_string(display));
    else if (p->evaluation)
        fail_read(p->root, failure);
    free(owned);
    return next_value(view, p);
}

/* Hold the stack response until the selected frame's runtime export is
   copied. The pointer is compiler-generated and never comes from a client. */
static int start_snapshot(MeoDebugView *view, MeoJson *root, unsigned long long generation,
                          int tasks) {
    MeoJson *frames = meo_json_member(meo_json_member(root, "body"), "stackFrames");
    unsigned long long id;
    if (!view->writer) return 0;
    DebugHandle h = {0};
    if (tasks) {
        if (!meo_json_member(meo_json_member(root, "body"), "scopes") ||
            !json_unsigned(meo_json_member(root, "request_seq"), &id)) return 0;
        lock_tables(view);
        for (size_t i = 0; i < view->read_count; ++i) {
            PendingRead *r = &view->reads[i];
            if (r->sequence == id && r->handle.frame && !r->cancelled &&
                r->generation == generation) h = r->handle;
        }
    } else {
        if ((!view->inspect && !view->show_tasks) || !frames || frames->kind != MEO_JSON_ARRAY ||
            !frames->u.array.count || !json_unsigned(meo_json_member(frames->u.array.items[0], "id"), &id))
            return 0;
        lock_tables(view);
        h = lookup_handle(view, id, 1);
    }
    int needed = h.id && generation == view->generation &&
        !(tasks ? task_snapshot(view, h.id) : ownership(view, h.id));
    unlock_tables(view);
    if (!needed) return 0;
    size_t count = 0;
    for (MeoPendingPrefetch *item = view->pending; item; item = item->next)
        if (++count >= MAX_PENDING_VALUES) return 0;
    MeoPendingPrefetch *p = calloc(1, sizeof(*p));
    if (!p) return -1;
    p->root = root;
    p->generation = generation;
    p->owner_frame = h.id;
    p->task_query = tasks;
    if (tasks) p->deferred_seq = id;
    p->sequence = view->next_sequence++;
    char request[256];
    int n = snprintf(request, sizeof(request),
        "{\"seq\":%llu,\"type\":\"request\",\"command\":\"evaluate\","
        "\"arguments\":{\"frameId\":%llu,\"context\":\"hover\",\"expression\":\"%s\"}}",
        p->sequence, h.raw, tasks ? "meo_debug_tasks" : "meo_debug_snapshot");
    if (n < 0 || (size_t)n >= sizeof(request) ||
        !view->writer(view->writer_context, request, (size_t)n)) {
        free(p);
        return -1;
    }
    p->next = view->pending;
    view->pending = p;
    return 1;
}

/* Keep the original Variables/evaluate response until its frame's complete
   table has been checked. Matching reads stay in their normal tables so
   cancellation, generation checks and field traversal still use one path. */
static int managed_value(MeoDebugOwnership role) {
    return role >= MEO_DEBUG_OWNERSHIP_STRONG && role <= MEO_DEBUG_OWNERSHIP_EMBEDDED;
}

static int variables_need_owners(MeoDebugView *v, DebugHandle h, MeoJson *body) {
    MeoJson *items = meo_json_member(body, "variables");
    if (!items || items->kind != MEO_JSON_ARRAY) return 0;
    for (size_t i = 0; i < items->u.array.count; ++i) {
        const char *name = string_member(items->u.array.items[i], "name");
        if (!h.local) {
            const MeoDebugLocal *local = find_local(v, h, name);
            if (local && managed_value(local->ownership)) return 1;
        } else {
            for (size_t j = 0; j < h.local->field_count; ++j) {
                const MeoDebugField *f = &h.local->fields[j];
                if (managed_value(f->ownership) && !strcmp(f->c_name, name) &&
                    direct_child(h.parent, f)) return 1;
            }
        }
    }
    return 0;
}

/* Called under the table lock. A scalar read needs no registry walk. */
static unsigned detail_frame(MeoDebugView *v, unsigned long long seq, MeoJson *body) {
    for (size_t i = 0; i < v->read_count; ++i) {
        PendingRead *r = &v->reads[i];
        if (r->sequence != seq || r->cancelled || r->generation != v->generation ||
            !r->handle.id || r->handle.frame) continue;
        const uint64_t *w = ownership(v, r->handle.owner_frame);
        return w && w[0] == MEO_REGISTRY && (r->handle.task_node >= TASK_LOCALS || variables_need_owners(v, r->handle, body))
            ? r->handle.owner_frame : 0;
    }
    for (size_t i = 0; i < v->evaluation_count; ++i) {
        MeoEvaluatePending *e = &v->evaluations[i];
        if (e->sequence != seq || e->cancelled || e->generation != v->generation ||
            e->rejection || !e->local) continue;
        if (e->checking_parent || (!e->index_plus_one &&
            managed_value(e->field ? e->field->ownership : e->local->ownership)))
            return e->frame.id;
    }
    return 0;
}

static int detail_active(MeoDebugView *v, MeoPendingPrefetch *p) {
    if (v->generation != p->generation) return 0;
    if (p->task_query || p->page) {
        for (size_t i = 0; i < v->read_count; ++i) {
            PendingRead *r = &v->reads[i];
            if (r->sequence == p->deferred_seq && r->handle.owner_frame == p->owner_frame)
                return !r->cancelled && r->generation == p->generation;
        }
        return 0;
    }
    if (!p->details) return 1;
    const uint64_t *w = ownership(v, p->owner_frame);
    if (!w || w[0] != MEO_REGISTRY) return 0;
    for (size_t i = 0; i < v->read_count; ++i)
        if (v->reads[i].sequence == p->deferred_seq) return !v->reads[i].cancelled;
    for (size_t i = 0; i < v->evaluation_count; ++i)
        if (v->evaluations[i].sequence == p->deferred_seq) return !v->evaluations[i].cancelled;
    return 0;
}

static int request_record(MeoDebugView *v, MeoPendingPrefetch *p) {
    RegistryRead *r = &p->registry;
    uint64_t base = p->cache ? registry_window(r) : 0;
    return base ? query_value(v, p, base, OWNER_WINDOW) : query_value(v, p, r->address, r->bytes);
}

static int start_details(MeoDebugView *v, MeoJson *root) {
    unsigned long long seq;
    MeoJson *success = meo_json_member(root, "success");
    if ((!v->inspect && !v->show_tasks) || !v->writer || !success || success->kind != MEO_JSON_BOOL ||
        !success->u.boolean || !json_unsigned(meo_json_member(root, "request_seq"), &seq)) return 0;
    uint64_t header[MEO_DESCRIPTOR_WORDS];
    lock_tables(v);
    unsigned frame = detail_frame(v, seq, meo_json_member(root, "body"));
    const uint64_t *w = ownership(v, frame);
    unsigned long long generation = v->generation;
    if (!w || w[0] != MEO_REGISTRY) frame = 0;
    else memcpy(header, w, sizeof(header));
    unlock_tables(v);
    if (!frame) return 0;

    size_t pending = 0;
    for (MeoPendingPrefetch *item = v->pending; item; item = item->next)
        if (++pending >= MAX_PENDING_VALUES) return 0;
    MeoPendingPrefetch *p = calloc(1, sizeof(*p));
    if (!p) return 0;
    p->owner_frame = frame;
    p->details = 1;
    p->deferred_seq = seq;
    p->generation = generation;
    p->root = root;
    if (registry_record(&p->registry, header) != 1) {
        free(p->registry.rows);
        free(p);
        return 0;
    }
    p->cache = calloc(1, sizeof(*p->cache));
    if (p->cache) p->cache_bytes = sizeof(*p->cache);
    int sent = request_record(v, p);
    if (sent != 1) {
        free(p->registry.rows);
        free(p->cache);
        free(p);
        return sent;
    }
    p->next = v->pending;
    v->pending = p;
    return 1;
}

static void publish_ownership(MeoDebugView *v, MeoPendingPrefetch *p, uint64_t *words) {
    lock_tables(v);
    if (detail_active(v, p) && (p->details || !ownership(v, p->owner_frame)))
        for (size_t i = 0; i < 8; ++i) {
            OwnerSnapshot *slot = &v->owners[i];
            if (slot->frame == (p->details ? p->owner_frame : 0)) {
                free(slot->words);
                *slot = (OwnerSnapshot){words, p->owner_frame};
                words = NULL;
                break;
            }
        }
    unlock_tables(v);
    free(words);
}

static int advance_task_page(MeoDebugView *v, MeoPendingPrefetch *p) {
    TaskPage *page = p->page;
    page->need = 0;
    lock_tables(v);
    size_t saved = v->handle_count;
    page->complete = detail_active(v, p) && task_variables(v, p->root, page);
    if (!page->complete) {
        rollback_handles(v, saved);
        meo_json_remove(p->root, "body");
    }
    unlock_tables(v);
    size_t window = page->handle.task_node == TASK_FRAMES ? 4096 : TASK_WINDOW;
    if (page->complete || !page->need || p->owner_reads >= TASK_READS ||
        page->bytes + page->need + window > 128*1024) return 0;
    uint64_t base = page->address & ~(uint64_t)(window-1);
    if (base && base <= UINT64_MAX-window && page->need <= window-(page->address-base))
        return query_value(v, p, base, window);
    return query_value(v, p, page->address, page->need);
}

static int start_task_page(MeoDebugView *v, MeoJson *root) {
    unsigned long long seq;
    if (!json_unsigned(meo_json_member(root, "request_seq"), &seq)) return 0;
    DebugHandle h = {0};
    lock_tables(v);
    unsigned long long generation = v->generation;
    for (size_t i = 0; i < v->read_count; ++i) {
        PendingRead *r = &v->reads[i];
        if (r->sequence == seq && r->generation == generation && !r->cancelled)
            h = r->handle;
    }
    unlock_tables(v);
    if (!h.task_node) return 0;
    if (!set_owned_member(root, "command", meo_json_new_string("variables"))) return -1;
    meo_json_remove(root, "body");
    size_t count = 0;
    for (MeoPendingPrefetch *it = v->pending; it; it = it->next) ++count;
    MeoPendingPrefetch *p = count < MAX_PENDING_VALUES ? calloc(1, sizeof(*p)) : NULL;
    if (!p || !(p->page = calloc(1, sizeof(*p->page)))) {
        free(p);
        fail_read(root, "Cannot allocate debugger task page.");
        return 0;
    }
    p->root = root;
    p->generation = generation;
    p->owner_frame = h.owner_frame;
    p->deferred_seq = seq;
    p->page->handle = h;
    int status = advance_task_page(v, p);
    if (status <= 0) {
        if (!p->page->complete) fail_read(root, "Task data unavailable.");
        free_task_page(p->page);
        free(p);
        return status;
    }
    p->next = v->pending;
    v->pending = p;
    return 1;
}

static int read_ownership(MeoDebugView *view, MeoPendingPrefetch *p, MeoJson *root) {
    MeoJson *body = meo_json_member(root, "body");
    MeoJson *success = meo_json_member(root, "success");
    int ok = success && success->kind == MEO_JSON_BOOL && success->u.boolean;
    RegistryRead *r = &p->registry;
    if (p->task_query || p->page) {
        lock_tables(view);
        int active = detail_active(view, p);
        unlock_tables(view);
        if (!active) return 0;
    }
    if (!p->reading_bytes) {
        if (!ok) return 0;
        const char *text = string_member(body, "result");
        char *end;
        unsigned long long address = strtoull(text, &end, 16);
        size_t bytes = (p->task_query ? TASK_WORDS : MEO_SNAPSHOT_WORDS)*sizeof(uint64_t);
        if (strncmp(text, "0x", 2) || !address || address > UINT64_MAX-bytes ||
            (*end && *end != ' ')) return 0;
        return query_value(view, p, address, bytes);
    }
    if (p->details) {
        lock_tables(view);
        int active = detail_active(view, p);
        unlock_tables(view);
        if (!active) return 0;
    }
    /* Never trust partial pages. An unreadable surrounding window may
       still contain a readable record, so retry only that exact range. */
    unsigned long long missing = 0;
    MeoJson *unreadable = meo_json_member(body, "unreadableBytes");
    if (unreadable && !json_unsigned(unreadable, &missing)) return 0;
    if ((!ok || missing) && p->page && p->owner_reads < TASK_READS &&
        p->page->need < p->read_size)
        return query_value(view, p, p->page->address, p->page->need);
    if (!ok || missing)
        return p->details && p->read_size == OWNER_WINDOW
            ? query_value(view, p, r->address, r->bytes) : 0;
    char *end;
    const char *address = string_member(body, "address");
    if (*address < '0' || *address > '9' ||
        strtoull(address, &end, 0) != p->read_address || *end) return 0;
    const char *data = string_member(body, "data");
    size_t length = 0;
    if (strlen(data) != (p->read_size+2)/3*4) return 0;
    unsigned char *copy = decode_base64(data, &length);
    if (!copy || length != p->read_size) { free(copy); return 0; }
    if (p->page) {
        task_cache_add(p->page, p->read_address, length, copy);
        return advance_task_page(view, p);
    }
    if (p->task_query) {
        uint64_t *words = (uint64_t *)copy;
        lock_tables(view);
        if (detail_active(view, p) && !task_snapshot(view, p->owner_frame) &&
            valid_tasks(view, words)) {
            for (size_t i = 0; i < 8; ++i) {
                if (view->tasks[i].frame) continue;
                view->tasks[i] = (OwnerSnapshot){words, p->owner_frame};
                words = NULL;
                break;
            }
        }
        unlock_tables(view);
        free(words);
        return 0;
    }
    if (!p->details) {
        uint64_t *words = (uint64_t *)copy;
        if (registry_layout(words)) {
            /* The remaining inline slots carry no information for a list. */
            size_t size = MEO_DESCRIPTOR_WORDS*sizeof(uint64_t);
            uint64_t *summary = malloc(size);
            if (summary) {
                memcpy(summary, words, size);
                publish_ownership(view, p, summary);
            }
            free(copy);
        } else if (words[0] == MEO_INLINE && valid_snapshot(words)) {
            publish_ownership(view, p, words);
        } else free(copy);
        return 0;
    }

    int status;
    if (p->read_size == OWNER_WINDOW) {
        cache_window(p->cache, p->read_address, copy);
        const uint64_t *record = cached_record(p->cache, r);
        status = record ? registry_record(r, record) : 0;
    } else status = registry_record(r, (uint64_t *)copy);
    free(copy);
    while (status == 1 && view->generation == p->generation) {
        const uint64_t *record = cached_record(p->cache, r);
        if (!record) return request_record(view, p);
        ++p->cache_hits;
        status = registry_record(r, record);
    }
    if (status == 2 && valid_snapshot(r->rows)) {
        publish_ownership(view, p, r->rows);
        r->rows = NULL;
    }
    return 0;
}

static int consume_prefetch(MeoDebugView *view, MeoJson *root, MeoJson **completed,
                            char *error, size_t capacity) {
    unsigned long long seq;
    if (!json_unsigned(meo_json_member(root, "request_seq"), &seq))
        return 0;
    MeoPendingPrefetch **slot = &view->pending;
    while (*slot && (*slot)->sequence != seq)
        slot = &(*slot)->next;
    MeoPendingPrefetch *p = *slot;
    if (!p)
        return 0;
    if (p->generation != view->generation) {
        /* Deferred replies still have their original request entry. The
           ordinary handler will reject it using the saved generation. */
        if (!p->details && !p->task_query && !p->page) fail_read(p->root, "Paused read interrupted.");
    } else {
        int status = p->owner_frame ? read_ownership(view, p, root) : read_value(view, p, root);
        if (status < 0)
            view_error(error, capacity, "cannot query debugger value");
        if (status)
            return status;
    }
    if (p->page && !p->page->complete)
        fail_read(p->root, "Task data unavailable.");
    if (view->profile && (p->task_query || p->page))
        fprintf(stderr, "tasks %s reads=%zu bytes=%zu\n",
                string_member(p->root, "command"), p->owner_reads, p->owner_bytes);
    if (view->profile && p->owner_frame && !p->task_query && !p->page)
        fprintf(stderr, "ownership %s reads=%zu bytes=%zu records=%zu hits=%zu cache=%zu\n",
                string_member(p->root, "command"), p->owner_reads, p->owner_bytes,
                p->registry.record, p->cache_hits, p->cache_bytes);
    *completed = p->root;
    *slot = p->next;
    int result = p->details || p->task_query || p->page ? 3 : 2;
    free_task_page(p->page);
    free(p->cache);
    free(p->registry.rows);
    free(p);
    return result;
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

static const char *mapped_source_path(MeoDebugView *view, const char *path) {
    if (!view || !path)
        return NULL;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path, path))
            return meo_debug_map_sources(view->map)[i].path;
    return NULL;
}

static const char *canonical_source_path(MeoDebugView *view, const char *path) {
    const char *mapped = mapped_source_path(view, path);
    if (mapped || !view || !path || !view->resolve_path)
        return mapped;
    char *resolved = view->resolve_path(path);
    mapped = mapped_source_path(view, resolved);
    free(resolved);
    return mapped;
}

/* Ask for a harmless response on the adapter output stream. Never pass
   an unsupported expression to the native debugger or change user points. */
static int reject_points(MeoDebugView *view, MeoJson *root, const char *reason,
                         char **out, size_t *length) {
    unsigned long long seq;
    if (!json_unsigned(meo_json_member(root, "seq"), &seq) ||
        !append_evaluate_pending(view, seq, NULL, NULL, "", reason)) return -1;
    view->evaluations[view->evaluation_count-1].rejected_command = "setBreakpoints";
    meo_json_remove(root, "arguments");
    meo_json_set(root, "command", meo_json_new_string("threads"));
    return meo_json_serialize(root, out, length) ? 1 : -1;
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
    MeoJson *points = meo_json_member(arguments, "breakpoints");
    const char *problem = view->throw_state ? "Handler step in progress." : NULL;
    if (!problem && !points && meo_json_member(arguments, "lines"))
        problem = "Use source breakpoints instead of the obsolete lines array.";
    for (size_t i = 0; !problem && points && points->kind == MEO_JSON_ARRAY &&
         i < points->u.array.count; ++i) {
        MeoJson *point = points->u.array.items[i];
        if (meo_json_member(point, "condition") || meo_json_member(point, "hitCondition") ||
            meo_json_member(point, "logMessage")) {
            problem = "Meo does not support conditions, hit counts or logpoints.";
            break;
        }
        unsigned long long line;
        if (!json_unsigned(meo_json_member(point, "line"), &line)) continue;
        for (size_t j = 0; j < meo_debug_map_source_count(view->map); ++j)
            if (canonical && source_paths_equal(meo_debug_map_sources(view->map)[j].path, canonical)) {
                problem = location_problem(view, j, UINT32_MAX, line);
                break;
            }
    }
    if (problem) {
        lock_tables(view);
        int result = reject_points(view, root, problem, rewritten, rewritten_length);
        unlock_tables(view);
        meo_json_free(root);
        return result;
    }
    observe_request(view, body, length, 1);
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
    size_t size = 0;
    char *text = checked_source(view, source_id, &size);
    if (!text) return 1; /* Stop and report the unavailable location. */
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

static unsigned long long line_at_offset(const char *text, size_t length,
                                         unsigned long long offset) {
    if (offset > length)
        offset = length;
    unsigned long long line = 1;
    for (size_t i = 0; i < offset; ++i)
        line += text[i] == '\n';
    return line;
}

static const MeoDebugThrowSite *throw_site_at_line(MeoDebugView *view,
                                                   const char *path,
                                                   unsigned long long line) {
    if (!path || !line)
        return NULL;
    size_t source_id = (size_t)-1;
    for (size_t i = 0; i < meo_debug_map_source_count(view->map); ++i)
        if (meo_debug_map_sources(view->map)[i].path &&
            source_paths_equal(meo_debug_map_sources(view->map)[i].path,
                               path)) {
            source_id = i;
            break;
        }
    if (source_id == (size_t)-1)
        return NULL;
    size_t length = 0;
    char *text = checked_source(view, source_id, &length);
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

static MeoBreakpointSet *find_breakpoint_set(MeoDebugView *view, const char *path) {
    for (size_t i = 0; i < view->breakpoint_count; ++i)
        if (source_paths_equal(view->breakpoint_sets[i].path, path))
            return &view->breakpoint_sets[i];
    return NULL;
}

/* Prepare every replacement and undo before touching the adapter. LLDB
   replaces the complete set for one source in each request. */
static int collect_throw_handler_lines(MeoDebugView *v, size_t id) {
    const char *path = meo_debug_map_sources(v->map)[id].path;
    size_t length = 0;
    char *text = NULL;
    HandlerSet *set = NULL;
    MeoJson *args = NULL, *points = NULL;
    for (size_t f = 0; f < v->last_frame_count; ++f) {
        MeoFrameLocation *frame = &v->last_frames[f];
        if (!source_paths_equal(frame->path, path)) continue;
        if (!text && !(text = checked_source(v, id, &length))) goto fail;
        for (size_t i = 0; i < meo_debug_map_handler_count(v->map); ++i) {
            const MeoDebugHandler *h = &meo_debug_map_handlers(v->map)[i];
            if (h->source_id != id || h->function_id != frame->function_id ||
                frame->line < line_at_offset(text, length, h->try_begin) ||
                frame->line > line_at_offset(text, length, h->try_end)) continue;
            if (!set) {
                set = calloc(1, sizeof(*set));
                if (!set) goto fail;
                set->path = path;
                MeoBreakpointSet *stored = find_breakpoint_set(v, path);
                char error[128];
                args = stored ? meo_json_parse(stored->arguments, strlen(stored->arguments),
                                               error, sizeof(error)) : meo_json_new_object();
                points = meo_json_member(args, "breakpoints");
                if (!points) {
                    points = meo_json_new_array();
                    if (!points || !meo_json_set(args, "breakpoints", points)) {
                        meo_json_free(points);
                        goto fail;
                    }
                }
                if (points->kind != MEO_JSON_ARRAY) goto fail;
                set->user_count = points->u.array.count;
                size_t ignored;
                if (!meo_json_serialize(points, &set->restore, &ignored)) goto fail;
            }
            unsigned long long line = line_at_offset(text, length, h->begin);
            if (location_problem(v, id, h->function_id, line)) goto fail;
            size_t j = 0;
            for (; j < points->u.array.count; ++j) {
                unsigned long long existing;
                if (json_unsigned(meo_json_member(points->u.array.items[j], "line"), &existing)
                    && existing == line) break;
            }
            if (j < points->u.array.count) continue;
            MeoJson *point = meo_json_new_object();
            if (!point || !meo_json_append(points, point)) {
                meo_json_free(point);
                goto fail;
            }
            MeoJson *value = meo_json_new_number_unsigned(line);
            if (!value || !meo_json_set(point, "line", value)) {
                meo_json_free(value);
                goto fail;
            }
        }
    }
    if (set) {
        size_t ignored;
        set->count = points->u.array.count;
        set->ids = calloc(set->count, sizeof(*set->ids));
        if (!set->ids || !meo_json_serialize(points, &set->install, &ignored)) goto fail;
        set->next = v->handlers;
        v->handlers = set;
    }
    free(text);
    meo_json_free(args);
    return 1;
fail:
    release_handlers(set);
    free(text);
    meo_json_free(args);
    return 0;
}

static int send_handler_set(MeoDebugView *v, HandlerSet *set, int restore) {
    MeoJson *path = meo_json_new_string(set->path);
    char *quoted = NULL;
    size_t size;
    int ok = path && meo_json_serialize(path, &quoted, &size);
    meo_json_free(path);
    if (!ok) return 0;
    const char *points = restore ? set->restore : set->install;
    size_t capacity = size + strlen(points) + 180;
    char *request = malloc(capacity);
    v->throw_wait_sequence = v->next_sequence++;
    int n = request ? snprintf(request, capacity,
        "{\"seq\":%llu,\"type\":\"request\",\"command\":\"setBreakpoints\","
        "\"arguments\":{\"source\":{\"path\":%s},\"breakpoints\":%s}}",
        v->throw_wait_sequence, quoted, points) : -1;
    free(quoted);
    ok = n > 0 && (size_t)n < capacity && v->writer(v->writer_context, request, (size_t)n);
    free(request);
    return ok;
}

static int verify_handlers(HandlerSet *set, MeoJson *reply) {
    MeoJson *points = meo_json_member(meo_json_member(reply, "body"), "breakpoints");
    if (!points || points->kind != MEO_JSON_ARRAY || points->u.array.count != set->count)
        return 0;
    for (size_t i = set->user_count; i < set->count; ++i) {
        MeoJson *point = points->u.array.items[i];
        MeoJson *verified = meo_json_member(point, "verified");
        if (!verified || verified->kind != MEO_JSON_BOOL || !verified->u.boolean) return 0;
        json_unsigned(meo_json_member(point, "id"), &set->ids[i]);
    }
    return 1;
}

static int temporary_hit(MeoDebugView *view, MeoJson *stop) {
    MeoJson *hits = meo_json_member(stop, "hitBreakpointIds");
    if (!hits || hits->kind != MEO_JSON_ARRAY || !hits->u.array.count)
        return 1; /* Older LLDB versions omit IDs. */
    for (size_t i = 0; i < hits->u.array.count; ++i) {
        unsigned long long id;
        if (!json_unsigned(hits->u.array.items[i], &id)) return 0;
        int matched = 0;
        for (HandlerSet *set = view->handlers; set; set = set->next)
            for (size_t j = set->user_count; j < set->count; ++j)
                if (id && id == set->ids[j]) matched = 1;
        if (!matched) return 0;
    }
    return 1;
}

static int restore_handlers(MeoDebugView *v, MeoJson *held) {
    free(v->throw_event);
    v->throw_event = NULL;
    v->throw_state = 3;
    v->restore_failed = 0;
    return meo_json_serialize(held, &v->throw_event, &v->throw_event_length) &&
           send_handler_set(v, v->handlers, 1);
}

int meo_debug_view_redirect_step_request(MeoDebugView *v, const char *body,
                                         size_t length, char **rewritten,
                                         size_t *rewritten_length,
                                         char *error, size_t error_capacity) {
    *rewritten = NULL;
    *rewritten_length = 0;
    if (!v || v->raw_c || !body) return 0;
    MeoJson *root = meo_json_parse(body, length, error, error_capacity);
    MeoJson *command = meo_json_member(root, "command");
    const char *cmd = command && command->kind == MEO_JSON_STRING ? command->u.text : "";
    int result = 0;
    if (v->throw_state) {
        if (!strcmp(cmd, "disconnect") || !strcmp(cmd, "terminate")) {
            v->throw_state = 0;
            for (HandlerSet *set = v->handlers; set; set = set->next)
                if (!send_handler_set(v, set, 1)) break;
            v->throw_wait_sequence = 0;
        }
        goto done;
    }
    if ((strcmp(cmd, "next") && strcmp(cmd, "stepIn") && strcmp(cmd, "stepOut")) ||
        !throw_site_at_line(v, v->last_visible_source, v->last_visible_line)) goto done;
    for (size_t id = 0; id < meo_debug_map_source_count(v->map); ++id)
        if (!collect_throw_handler_lines(v, id)) goto fail;
    if (!v->handlers) goto done;
    v->resume_command = !strcmp(cmd, "next") ? "next" : !strcmp(cmd, "stepIn") ? "stepIn" : "stepOut";
    size_t ignored;
    if (!json_unsigned(meo_json_member(root, "seq"), &v->resume_seq) ||
        !meo_json_set(root, "command", meo_json_new_string("continue")) ||
        !meo_json_serialize(root, &v->resume, &ignored)) goto fail;
    v->throw_state = 1;
    v->installing = v->handlers;
    if (!send_handler_set(v, v->installing, 0)) goto fail;
    result = 2; /* Resume only after all per-source requests succeed. */
    goto done;
fail:
    view_error(error, error_capacity, "cannot prepare handler breakpoints");
    result = -1;
done:
    meo_json_free(root);
    return result;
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
    meo_json_set(body, "supportsConditionalBreakpoints", meo_json_new_bool(0));
    meo_json_set(body, "supportsHitConditionalBreakpoints", meo_json_new_bool(0));
    meo_json_set(body, "supportsLogPoints", meo_json_new_bool(0));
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
    return throw_site_at_line(view, path->u.text, line);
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
        char *text = checked_source(view, source_id, &length);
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
    int resumed = 0;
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
        if (consumed == 3) {
            /* Resume the original response through its ordinary handler.
               Do not retry a failed or incomplete registry. */
            meo_json_free(root);
            root = completed;
            resumed = 1;
        } else if (consumed == 2) {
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
    if (!resumed && view->show_tasks && !strcmp(string_member(root, "command"), "scopes")) {
        int deferred = start_snapshot(view, root, view->generation, 1);
        if (deferred < 0) {
            meo_json_free(root);
            view_error(error, error_capacity, "cannot query task snapshot");
            return -1;
        }
        if (deferred) return 2;
    }
    if (!resumed && (view->inspect || view->show_tasks)) {
        int deferred = start_details(view, root);
        if (deferred < 0) {
            meo_json_free(root);
            view_error(error, error_capacity, "cannot read ownership registry");
            return -1;
        }
        if (deferred) return 2;
    }
    if (view->show_tasks && !strcmp(string_member(root, "command"), "threads")) {
        int status = start_task_page(view, root);
        if (status < 0) { meo_json_free(root); return -1; }
        if (status) return 2;
    }
    MeoJson *event_name = meo_json_member(root, "event");
    if (event_name && event_name->kind == MEO_JSON_STRING &&
        (!strcmp(event_name->u.text, "continued") || !strcmp(event_name->u.text, "invalidated") ||
         !strcmp(event_name->u.text, "stopped") || !strcmp(event_name->u.text, "exited") ||
         !strcmp(event_name->u.text, "terminated")))
        invalidate_handles(view);
    unsigned long long request;
    int handled = 0;
    lock_tables(view);
    if (json_unsigned(meo_json_member(root, "request_seq"), &request)) {
        for (size_t i = 0; i < view->read_count; ++i) {
            PendingRead read = view->reads[i];
            if (read.sequence != request)
                continue;
            view->reads[i] = view->reads[--view->read_count];
            if (read.handle.task_node)
                set_owned_member(root, "command", meo_json_new_string("variables"));
            if (read.cancelled || read.generation != view->generation) {
                fail_read(root, read.cancelled ? "Paused read cancelled." : "Paused read interrupted.");
                handled = 1;
            } else if (read.handle.task_node) {
                if (meo_json_member(root, "body") && !meo_json_member(meo_json_member(root, "body"), "variables"))
                    fail_read(root, "Task data unavailable.");
                handled = 1;
            } else if (read.handle.id) {
                view->selected = read.handle;
                view->current_function_id = read.handle.function;
                view->have_current_function = 1;
                if (read.handle.frame) {
                    MeoJson *scopes = meo_json_member(meo_json_member(root, "body"), "scopes");
                    for (size_t j = 0; scopes && scopes->kind == MEO_JSON_ARRAY && j < scopes->u.array.count;) {
                        MeoJson *scope = scopes->u.array.items[j];
                        MeoJson *name = meo_json_member(scope, "name");
                        DebugHandle h = read.handle;
                        h.frame = 0;
                        if (!name || name->kind != MEO_JSON_STRING || strcmp(name->u.text, "Locals") ||
                            !json_unsigned(meo_json_member(scope, "variablesReference"), &h.raw)) {
                            meo_json_array_remove(scopes, j);
                            continue;
                        }
                        const uint64_t *words = ownership(view, h.owner_frame);
                        if (words) {
                            char counts[160];
                            describe_counts(words, counts, sizeof(counts));
                            set_owned_member(scope, "meoIsolate", meo_json_new_string(counts));
                        }
                        meo_json_set(scope, "variablesReference", meo_json_new_number_unsigned(publish_handle(view, h)));
                        ++j;
                    }
                    if (scopes && scopes->kind == MEO_JSON_ARRAY &&
                        task_snapshot(view, read.handle.id) && !task_scope(view, scopes, read.handle))
                        fail_read(root, "Cannot present task scope.");
                    handled = 1;
                }
            }
            break;
        }
    }
    unsigned index_plus_one = 0;
    char follow[4608];
    int evaluated = handled ? 0 : translate_evaluate_response(view, root, &index_plus_one,
                                                              follow, sizeof(follow));
    unsigned long long response_generation = view->generation;
    unlock_tables(view);
    if (evaluated == 2) {
        meo_json_free(root);
        if (!view->writer || !view->writer(view->writer_context, follow, strlen(follow))) {
            view_error(error, error_capacity, "cannot query debugger field");
            return -1;
        }
        return 2;
    }
    if (handled || evaluated) {
        if (!handled && meo_json_member(root, "body")) {
            int started = start_prefetch(view, root, (DebugHandle){0}, 1, index_plus_one, response_generation, error, error_capacity);
            if (started) {
                if (started < 0)
                    meo_json_free(root);
                return started < 0 ? -1 : 2;
            }
        }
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
    unsigned long long response_seq = 0;
    json_unsigned(meo_json_member(root, "request_seq"), &response_seq);
    if (view->throw_wait_sequence && response_seq == view->throw_wait_sequence) {
        view->throw_wait_sequence = 0;
        MeoJson *success = meo_json_member(root, "success");
        int ok = success && success->kind == MEO_JSON_BOOL && success->u.boolean;
        int sent = 1;
        if (view->throw_state == 1) {
            if (ok && !verify_handlers(view->installing, root)) {
                ok = 0;
                meo_json_set(root, "success", meo_json_new_bool(0));
                meo_json_set(root, "message", meo_json_new_string("Handler breakpoint unavailable."));
                meo_json_remove(root, "body");
            }
            if (!ok) {
                meo_json_set(root, "request_seq", meo_json_new_number_unsigned(view->resume_seq));
                meo_json_set(root, "command", meo_json_new_string(view->resume_command));
                sent = restore_handlers(view, root);
            } else if ((view->installing = view->installing->next)) {
                sent = send_handler_set(view, view->installing, 0);
            } else {
                view->throw_state = 2;
                sent = view->writer(view->writer_context, view->resume, strlen(view->resume));
            }
        } else if (view->throw_state == 3) {
            if (!ok) view->restore_failed = 1;
            HandlerSet *old = view->handlers;
            view->handlers = old->next;
            old->next = NULL;
            release_handlers(old);
            if (view->handlers) sent = send_handler_set(view, view->handlers, 1);
            else {
                free(view->resume);
                view->resume = NULL;
                view->throw_state = 0;
                view->step_request_kind = MEO_STEP_NONE;
                view->step_filtering = 0;
                meo_json_free(root);
                if (view->restore_failed) {
                    view_error(error, error_capacity, "cannot restore user breakpoints");
                    return -1;
                }
                *rewritten = view->throw_event;
                *rewritten_length = view->throw_event_length;
                view->throw_event = NULL;
                return 1;
            }
        }
        meo_json_free(root);
        return sent ? 2 : -1;
    }
    if (view->throw_state == 2 && response_seq && response_seq == view->resume_seq) {
        meo_json_set(root, "command", meo_json_new_string(view->resume_command));
        MeoJson *success = meo_json_member(root, "success");
        int ok = success && success->kind == MEO_JSON_BOOL && success->u.boolean;
        int sent = ok ? meo_json_serialize(root, rewritten, rewritten_length)
                      : restore_handlers(view, root);
        meo_json_free(root);
        return sent ? (ok ? 1 : 2) : -1;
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
    MeoJson *type = meo_json_member(root, "type");
    MeoJson *command = meo_json_member(root, "command");
    MeoJson *event = meo_json_member(root, "event");
    /* Xcode reports location changes for the private exception hook.
       Match only the ID returned by our own setFunctionBreakpoints. */
    if (view->have_exception_breakpoint && type && type->kind == MEO_JSON_STRING &&
        !strcmp(type->u.text, "event") && event && event->kind == MEO_JSON_STRING &&
        !strcmp(event->u.text, "breakpoint")) {
        MeoJson *point = meo_json_member(meo_json_member(root, "body"), "breakpoint");
        unsigned long long id;
        if (json_unsigned(meo_json_member(point, "id"), &id) &&
            id == view->exception_breakpoint_id) {
            meo_json_free(root);
            return 2;
        }
    }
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
        MeoJson *stop = meo_json_member(root, "body");
        MeoJson *reason = meo_json_member(stop, "reason");
        if (reason && reason->kind == MEO_JSON_STRING && !strcmp(reason->u.text, "breakpoint") &&
            temporary_hit(view, stop)) {
            meo_json_set(stop, "reason", meo_json_new_string("step"));
            meo_json_remove(stop, "hitBreakpointIds");
        }
        if (!restore_handlers(view, root)) {
            meo_json_free(root);
            return -1;
        }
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
    int locals = 0;
    DebugHandle storage = {0};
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
            lock_tables(view);
            if (response_generation == view->generation)
                changed = translate_stack_trace(view, root);
            else {
                fail_read(root, "Paused read interrupted.");
                changed = 1;
            }
            unlock_tables(view);
            int pending = start_snapshot(view, root, response_generation, 0);
            if (pending < 0) {
                meo_json_free(root);
                view_error(error, error_capacity, "cannot query runtime ownership");
                return -1;
            }
            if (pending) return 2;
        }
        else if (!strcmp(command->u.text, "initialize"))
            changed = translate_initialize_response(root);
        else if (!strcmp(command->u.text, "variables")) {
            lock_tables(view);
            if (response_generation == view->generation)
                changed = translate_variables(view, root, &locals, &storage);
            else {
                fail_read(root, "Paused read interrupted.");
                changed = 1;
            }
            unlock_tables(view);
        }
    }
    if (changed && locals) {
        int prefetched = start_prefetch(view, root, storage, 0, 0, response_generation, error, error_capacity);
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
            internal_sequence >= 0x40000000ULL) {
            internal_response = 1;
            if (!strcmp(response_command->u.text, "setFunctionBreakpoints")) {
                MeoJson *points = meo_json_member(meo_json_member(root, "body"), "breakpoints");
                view->have_exception_breakpoint = points && points->kind == MEO_JSON_ARRAY &&
                    points->u.array.count == 1 &&
                    json_unsigned(meo_json_member(points->u.array.items[0], "id"),
                                  &view->exception_breakpoint_id);
            }
        }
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
