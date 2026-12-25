#ifndef MEO_DEBUG_PLAN_H
#define MEO_DEBUG_PLAN_H

#include <stddef.h>
#ifdef _WIN32
#include <wchar.h>
#endif

typedef struct {
    const char *program;
    const char *cwd;
    const char *const *program_arguments;
    size_t program_argument_count;
    const char *adapter;
} MeoDebugPlan;

/* Parse the shared "debug --dap [-- program arguments...]" grammar. The
   returned index is the first program argument and may equal argc. */
int meo_debug_parse_utf8(int argc, char **argv, size_t *first_program_argument);
#ifdef _WIN32
int meo_debug_parse_wide(int argc, wchar_t **argv, size_t *first_program_argument);
#endif

#endif
