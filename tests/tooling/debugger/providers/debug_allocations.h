/* Force-included only for the self-contained DAP handler probe. */
#ifndef _WIN32
#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#else
#define _DARWIN_C_SOURCE 1
#endif
#endif
#include <stdlib.h>
#include <string.h>
void *debug_malloc(size_t);
void *debug_calloc(size_t, size_t, const char *);
void *debug_realloc(void *, size_t);
char *debug_strdup(const char *);
void debug_free(void *);
#define malloc debug_malloc
#define calloc(n, size) debug_calloc(n, size, __func__)
#define realloc debug_realloc
#define strdup debug_strdup
#define free debug_free
