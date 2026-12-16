#ifndef VO4_NATIVE_MACOS_STREAM_H
#define VO4_NATIVE_MACOS_STREAM_H

#include <stddef.h>

typedef struct {
    const unsigned char *data;
    size_t size;
    size_t argument;
} MacNativeStream;

/* Use only in the single-threaded compiler; this temporarily replaces signal handlers. */
int vo4_macos_stream_link(const char *backend, char **arguments,
                          const MacNativeStream *streams, size_t count);

#endif
