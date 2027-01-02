#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif
#endif
#include "debug_evaluate.h"
#include "../../compiler/src/frontend/source_identifier.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../compiler/src/debug/scalar_facts.h"
#include "../../compiler/src/debug/task_layout.h"

/* Only flat scalars have a fixed stride. A string needs its own checked
   descriptor read and must never be interpreted as an integer. */
const MeoDebugElement *meo_debug_list_element(const char *type) {
#define MEO_ELEMENT(storage, spelling, tag, primitive, bytes) \
    if (bytes && !strcmp(type, "List<" spelling ">")) { \
        static const MeoDebugElement item = { spelling, tag, bytes }; \
        return &item; \
    }
    MEO_DEBUG_SCALARS(MEO_ELEMENT)
#undef MEO_ELEMENT
    return NULL;
}


static void evaluate_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || !capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}


/* Generated C names are ASCII even when the mapped source name is Unicode. */
static int generated_name(const char *s, size_t n) {
    if (!n || n > 512) return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = s[i];
        if (!(c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (i && c >= '0' && c <= '9')))
            return 0;
    }
    return 1;
}

/* Local and field map records have no collection-kind tag. Keep legacy
   spellings confined here. Parked tasks use their explicit layout tags. */
typedef enum { WATCH_OTHER, WATCH_EMBED_LIST, WATCH_RECEIVE } WatchShape;

static WatchShape watch_shape(const char *type) {
    if (!type) return WATCH_OTHER;
    if (!strncmp(type, "List<embed ", sizeof("List<embed ") - 1)) return WATCH_EMBED_LIST;
    if (!strncmp(type, MEO_DEBUG_RECEIVE_PREFIX, sizeof(MEO_DEBUG_RECEIVE_PREFIX) - 1) ||
        !strncmp(type, "<ReceiveResult:", sizeof("<ReceiveResult:") - 1)) return WATCH_RECEIVE;
    return WATCH_OTHER;
}

int meo_debug_delivery_received(const char *value) {
    return value && value[0] && !value[1] && meo_debug_received((unsigned)(value[0] - '0'));
}

const MeoDebugField *meo_debug_delivery(const MeoDebugLocal *local, const char **status) {
    if (local && local->fields && local->field_count >= 2 && watch_shape(local->type) == WATCH_RECEIVE) {
        *status = local->fields[0].c_name;
        return &local->fields[1];
    }
    *status = NULL;
    return NULL;
}

int meo_debug_evaluate_prepare(const MeoDebugMap *map, uint32_t function_id, uint64_t offset,
                               const char *expression, unsigned checked, MeoDebugEvaluation *result,
                               char *error, size_t error_capacity) {
    if (!map || !result || !expression) {
        evaluate_error(error, error_capacity, "invalid debugger evaluation input");
        return 0;
    }
    *result = (MeoDebugEvaluation){0};
    const char *begin = expression;
    while (*begin == ' ' || *begin == '\t' || *begin == '\r' || *begin == '\n')
        ++begin;
    const char *end = begin + strlen(begin);
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' ||
                           end[-1] == '\r' || end[-1] == '\n'))
        --end;
    if (end - begin > 512 || begin == end || !meo_source_utf8((const unsigned char *)begin)) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover supports only local variable or field paths.");
        return 0;
    }
    const char *first_end = meo_identifier_end(begin);
    if (first_end == begin) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover supports only local variable or field paths.");
        return 0;
    }
    if (first_end < end && *first_end != '.' && *first_end != '?' && *first_end != '[') {
        evaluate_error(error, error_capacity,
                       "Meo debug hover supports only local variable or field paths; "
                       "function calls and operators are not evaluated.");
        return 0;
    }

    int known = 0;
    const MeoDebugLocal *local = NULL;
    for (size_t i = 0; i < meo_debug_map_local_count(map); ++i) {
        const MeoDebugLocal *candidate = &meo_debug_map_locals(map)[i];
        if (candidate->function_id == function_id && candidate->name &&
            strlen(candidate->name) == (size_t)(first_end - begin) &&
            !strncmp(candidate->name, begin, (size_t)(first_end - begin))) {
            known = 1;
            if (candidate->has_scope && (offset < candidate->scope_begin || offset >= candidate->scope_end))
                continue;
            local = candidate;
            break;
        }
    }
    if (!local && known) {
        evaluate_error(error, error_capacity, "Meo local is out of scope.");
        return 0;
    }
    if (!local) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: '%s' is not a local in the selected frame.",
                       begin == end ? "" : expression);
        return 0;
    }
    if (!local->c_name || !generated_name(local->c_name, strlen(local->c_name)))
        goto unavailable;
    char path[4096], next[4096], parent[4096];
    unsigned pointer_count = 0;
    if (!strncmp(local->c_name, "meo_frame_", 10))
        snprintf(path, sizeof(path), "meo_exception_state->%s", local->c_name);
    else
        strcpy(path, local->c_name);
    const MeoDebugField *field = NULL;
    MeoDebugOwnership ownership = local->ownership;
    const char *cursor = first_end;
    unsigned depth = 0;
    char member_path[513];
    size_t length = 0;
    while (cursor < end) {
        const char *receiver = field ? field->type : length ? NULL : local->type;
        int list = watch_shape(receiver) == WATCH_EMBED_LIST;
        if (*cursor != '.' && *cursor != '?' && !(list && *cursor == '[')) break;
        int optional = *cursor == '?';
        if (optional && (++cursor == end || *cursor != '.' ||
            (ownership != MEO_DEBUG_OWNERSHIP_WEAK && ownership != MEO_DEBUG_OWNERSHIP_EMBEDDED)))
            goto unavailable;
        if (++depth > 6 || ownership > MEO_DEBUG_OWNERSHIP_EMBEDDED ||
            (ownership == MEO_DEBUG_OWNERSHIP_WEAK && !optional))
            goto unavailable;
        /* Validate the entire expression before sending even the first read.
           Each pointer must be observed non-null in this pause before use. */
        if (ownership != MEO_DEBUG_OWNERSHIP_VALUE && pointer_count++ == checked) {
            strcpy(parent, path);
            result->checking_parent = ownership == MEO_DEBUG_OWNERSHIP_WEAK ? 2 : optional ? 3 : 1;
        }
        if (list && !optional && *cursor == '.') goto invalid_index;
        if (*cursor == '.') ++cursor;
        if (cursor == end) goto unavailable;
        if (list) {
            if ((ownership == MEO_DEBUG_OWNERSHIP_STRONG) == optional ||
                *cursor++ != '[' || cursor == end || *cursor < '0' || *cursor > '9')
                goto invalid_index;
            unsigned index = 0;
            while (cursor < end && *cursor >= '0' && *cursor <= '9') {
                index = index * 10 + (*cursor++ - '0');
                if (index >= 4096) goto invalid_index;
            }
            if (cursor == end || *cursor++ != ']' || end - cursor < 3 ||
                cursor[0] != '?' || cursor[1] != '.') goto invalid_index;
            int n = snprintf(next, sizeof(next), "((struct MeoEmbeddedList *)(%s%s))",
                             path, ownership == MEO_DEBUG_OWNERSHIP_WEAK ? "->object" : "");
            if (n < 0 || (size_t)n >= sizeof(next)) goto unavailable;
            /* Check the paused header before issuing any slot read. Only a
               bounded integer and validated generated names enter the request. */
            if (pointer_count++ == checked) {
                n = snprintf(parent, sizeof(parent),
                    "(int)(%s->items != 0 && %s->count <= %s->capacity && %s->count > %u)",
                    next, next, next, next, index);
                if (n < 0 || (size_t)n >= sizeof(parent)) goto unavailable;
                result->checking_parent = MEO_DEBUG_CHECK_LIST;
            }
            n = snprintf(path, sizeof(path), "%s->items[%u]", next, index);
            if (n < 0 || (size_t)n >= sizeof(path)) goto unavailable;
            if (length) member_path[length++] = '.';
            member_path[length++] = '[';
            member_path[length++] = ']';
            ownership = MEO_DEBUG_OWNERSHIP_EMBEDDED;
            field = NULL;
            continue;
        }
        const char *field_end = meo_identifier_end(cursor);
        if (field_end == cursor || field_end > end)
            goto unavailable;
        if (length)
            member_path[length++] = '.';
        while (cursor < field_end)
            member_path[length++] = *cursor++;
        field = NULL;
        for (size_t i = 0; i < local->field_count; ++i) {
            const MeoDebugField *f = &local->fields[i];
            if (strlen(f->name) == length && !memcmp(f->name, member_path, length)) {
                field = f;
                break;
            }
        }
        if (!field || !field->c_name)
            goto unavailable;
        const char *status;
        if (field == meo_debug_delivery(local, &status) &&
            pointer_count++ == checked) {
            if (!status || !generated_name(status, strlen(status)) ||
                snprintf(parent, sizeof(parent), "%s.%s", path, status) >= (int)sizeof(parent))
                goto unavailable;
            result->checking_parent = MEO_DEBUG_CHECK_RECEIVE;
        }
        const char *name = field->c_name, *tag = strchr(name, ':');
        int written;
        if (tag) {
            if ((ownership != MEO_DEBUG_OWNERSHIP_EMBEDDED && ownership != MEO_DEBUG_OWNERSHIP_WEAK) ||
                !generated_name(name, tag - name) || !generated_name(tag + 1, strlen(tag + 1)))
                goto unavailable;
            written = snprintf(next, sizeof(next), "((struct %.*s *)(%s%s))->%s",
                               (int)(tag - name), name, path,
                               ownership == MEO_DEBUG_OWNERSHIP_WEAK ? "->object" : "", tag + 1);
        } else {
            if (ownership == MEO_DEBUG_OWNERSHIP_WEAK || !generated_name(name, strlen(name)))
                goto unavailable;
            written = snprintf(next, sizeof(next), "%s%s%s", path,
                               ownership == MEO_DEBUG_OWNERSHIP_VALUE ? "." : "->", name);
        }
        if (written < 0 || (size_t)written >= sizeof(next))
            goto unavailable;
        strcpy(path, next);
        ownership = field->ownership;
    }
    const char *type = field ? field->type : local->type;
    if (!type ||
        ownership > MEO_DEBUG_OWNERSHIP_EMBEDDED)
        goto unavailable;
    if (cursor < end && *cursor == '[') {
        unsigned index = 0;
        ++cursor;
        if (field || ownership != MEO_DEBUG_OWNERSHIP_STRONG || !meo_debug_list_element(type) ||
            cursor == end || *cursor < '0' || *cursor > '9')
            goto invalid_index;
        while (cursor < end && *cursor >= '0' && *cursor <= '9') {
            index = index * 10 + (*cursor++ - '0');
            if (index >= 4096)
                goto invalid_index;
        }
        if (cursor == end || *cursor++ != ']')
            goto invalid_index;
        result->index_plus_one = index + 1;
    } else if (!local->field_count && ownership != MEO_DEBUG_OWNERSHIP_VALUE && ownership != MEO_DEBUG_OWNERSHIP_WEAK &&
               strcmp(type, "string") && strcmp(type, "string?"))
        goto unavailable;
    if (cursor != end)
        goto unavailable;
    result->expression = strdup(result->checking_parent ? parent : path);
    if (!result->expression)
        return -1;
    result->local = local;
    result->field = field;
    return 1;
invalid_index:
    evaluate_error(error, error_capacity, "Invalid index or unsupported list layout.");
    return 0;
unavailable:
    evaluate_error(error, error_capacity, "Meo field access or value unavailable for this layout.");
    return 0;
}


void meo_debug_evaluate_dispose(MeoDebugEvaluation *result) {
    if (!result)
        return;
    free(result->expression);
    *result = (MeoDebugEvaluation){0};
}
