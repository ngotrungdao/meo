#ifndef MEO_DEBUG_PLAN_H
#define MEO_DEBUG_PLAN_H

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <wchar.h>
#endif

static inline int meo_debug_tasks_enabled(void) {
    const char *tasks = getenv("MEO_DEBUG_TASKS");
    return tasks && !strcmp(tasks, "1");
}

/* Debug info generation and adapter presentation must agree on raw mode. */
static inline int meo_debug_raw_c_enabled(void) {
    const char *raw = getenv("MEO_DEBUG_RAW_C");
    return raw && *raw && strcmp(raw, "0");
}

typedef struct {
    const char *program;
    const char *cwd;
    const char *const *program_arguments;
    size_t program_argument_count;
    const char *adapter;
} MeoDebugPlan;

enum { MEO_DEBUG_INVALID, MEO_DEBUG_DAP, MEO_DEBUG_TEST, MEO_DEBUG_ADAPTER_PATH };

/* Return the debug mode. Both DAP modes set the first program argument
   index, which may equal argc. --adapter-path performs discovery only. */
int meo_debug_parse_utf8(int argc, char **argv, size_t *first_program_argument);
#ifdef _WIN32
int meo_debug_parse_wide(int argc, wchar_t **argv, size_t *first_program_argument);
#endif

#endif
