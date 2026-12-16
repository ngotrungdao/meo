#ifndef VO4_NATIVE_MACOS_STREAM_H
#define VO4_NATIVE_MACOS_STREAM_H

#include <stddef.h>

typedef struct {
    const unsigned char *data;
    size_t size;
    size_t argument;
} MacNativeStream;

/* Use these only in the single-threaded compiler; they temporarily replace signal handlers. */
int vo4_macos_stream_link(const char *backend, char **arguments,
                          const MacNativeStream *streams, size_t count);
int vo4_macos_compile_memory(const char *backend, char **arguments,
                             unsigned char **result, size_t *result_size);

#endif
