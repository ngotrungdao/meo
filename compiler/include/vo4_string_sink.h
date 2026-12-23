#ifndef VO4_STRING_SINK_H
#define VO4_STRING_SINK_H

#include <stddef.h>

#ifndef VO4_UTF8_VIEW_DEFINED
#define VO4_UTF8_VIEW_DEFINED
struct vo4_utf8_view { const char *bytes; size_t length; };
#endif

/* Synchronous c_out string ABI. Pass context unchanged. Stop on zero
   or NULL and return normally. No pointer may escape the native call.
   Reserve takes total bytes. Append copies bytes before returning.
   Scratch is uninitialized and expires on the next scratch request. */
#define VO4_STRING_SINK_DECLARATION struct vo4_string_sink { \
    void *context; \
    int (*reserve)(void *context, size_t total); \
    int (*append)(void *context, const char *bytes, size_t length); \
    void *(*scratch)(void *context, size_t count, size_t width); \
}
VO4_STRING_SINK_DECLARATION;
#ifndef VO4_EMBED_SINK_DECLARATION
#undef VO4_STRING_SINK_DECLARATION
#endif

#endif
