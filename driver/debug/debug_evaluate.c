#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif
#endif
#include "debug_evaluate.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static void evaluate_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || !capacity)
        return;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}


static int evaluate_identifier_start(unsigned char c) {
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 128;
}


static int evaluate_identifier_continue(unsigned char c) {
    return evaluate_identifier_start(c) || (c >= '0' && c <= '9');
}


static int evaluate_primitive_type(const char *type) {
    static const char *const names[] = {
        "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64",
        "float", "float32", "float64", "bool", "char4", "byte", "uint", "int"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (type && !strcmp(type, names[i]))
            return 1;
    return 0;
}


static int evaluate_local_type(const MeoDebugLocal *local) {
    if (!local || !local->type || !*local->type)
        return 0;
    if (!strcmp(local->type, "string"))
        return 0;
    if (local->field_count)
        return 0;
    return 1;
}


int meo_debug_evaluate_prepare(const MeoDebugMap *map, uint32_t function_id,
                               const char *expression, MeoDebugEvaluation *result,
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
    if (begin == end || !evaluate_identifier_start((unsigned char)*begin)) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover supports only local variable or field paths.");
        return 0;
    }
    const char *first_end = begin + 1;
    while (first_end < end && evaluate_identifier_continue((unsigned char)*first_end))
        ++first_end;
    if (first_end < end && *first_end != '.') {
        evaluate_error(error, error_capacity,
                       "Meo debug hover supports only local variable or field paths; "
                       "function calls and operators are not evaluated.");
        return 0;
    }

    const MeoDebugLocal *local = NULL;
    for (size_t i = 0; i < meo_debug_map_local_count(map); ++i) {
        const MeoDebugLocal *candidate = &meo_debug_map_locals(map)[i];
        if (candidate->function_id == function_id && candidate->name &&
            strlen(candidate->name) == (size_t)(first_end - begin) &&
            !strncmp(candidate->name, begin, (size_t)(first_end - begin))) {
            local = candidate;
            break;
        }
    }
    if (!local) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: '%s' is not a local in the selected frame.",
                       begin == end ? "" : expression);
        return 0;
    }
    if (first_end == end) {
        if (!evaluate_local_type(local)) {
            evaluate_error(error, error_capacity,
                           "Meo debug hover: value type '%s' is not supported in this slice.",
                           local->type ? local->type : "");
            return 0;
        }
        if (!local->c_name) {
            evaluate_error(error, error_capacity,
                           "Meo debug hover: local has no generated name.");
            return 0;
        }
        result->expression = strdup(local->c_name);
        if (!result->expression)
            return -1;
        result->local = local;
        return 1;
    }

    ++first_end; /* skip '.' */
    const char *field_begin = first_end;
    if (field_begin >= end || !evaluate_identifier_start((unsigned char)*field_begin)) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: expected a field name after '.'.");
        return 0;
    }
    const char *field_end = field_begin + 1;
    while (field_end < end && evaluate_identifier_continue((unsigned char)*field_end))
        ++field_end;
    if (field_end != end) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: only one simple field access is supported.");
        return 0;
    }
    if (local->ownership != MEO_DEBUG_OWNERSHIP_VALUE &&
        local->ownership != MEO_DEBUG_OWNERSHIP_STRONG) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: member reads require a value or strong local.");
        return 0;
    }
    const MeoDebugField *field = NULL;
    for (size_t i = 0; i < local->field_count; ++i) {
        const MeoDebugField *candidate = &local->fields[i];
        if (candidate->name &&
            strlen(candidate->name) == (size_t)(field_end - field_begin) &&
            !strncmp(candidate->name, field_begin, (size_t)(field_end - field_begin))) {
            field = candidate;
            break;
        }
    }
    if (!field || !field->c_name) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: field is not available for this local.");
        return 0;
    }
    if (!evaluate_primitive_type(field->type)) {
        evaluate_error(error, error_capacity,
                       "Meo debug hover: field type '%s' is not supported in this slice.",
                       field->type ? field->type : "");
        return 0;
    }
    const char *separator = local->ownership == MEO_DEBUG_OWNERSHIP_STRONG ? "->" : ".";
    size_t length = strlen(local->c_name) + strlen(separator) + strlen(field->c_name);
    result->expression = malloc(length + 1);
    if (!result->expression)
        return -1;
    snprintf(result->expression, length + 1, "%s%s%s", local->c_name,
             separator, field->c_name);
    result->local = local;
    result->field = field;
    return 1;
}


void meo_debug_evaluate_dispose(MeoDebugEvaluation *result) {
    if (!result)
        return;
    free(result->expression);
    *result = (MeoDebugEvaluation){0};
}
