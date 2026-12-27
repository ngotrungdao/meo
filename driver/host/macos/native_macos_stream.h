#ifndef MEO_NATIVE_MACOS_STREAM_H
#define MEO_NATIVE_MACOS_STREAM_H

#include <stddef.h>

typedef struct {
    const unsigned char *data;
    size_t size;
    size_t argument;
} MacNativeStream;

typedef struct {
    int fd;
    size_t member_count;
} MacNativeMapArchive;

typedef struct {
    const int *object_fds;
    size_t object_count;
    const MacNativeMapArchive *archives;
    size_t archive_count;
    const char *const *other_paths;
    size_t other_count;
    const char *output_path;
    unsigned cpu;
    const int *dynamic_fds;
    size_t dynamic_count;
} MacNativeMapInputs;

/* Archive counts must come from the exact named archive bytes streamed to
   the linker. Every listed object and dynamic descriptor must occur exactly
   once. Other paths are optional. All inputs require independent validation;
   descriptor/path matching alone does not establish input identity,
   reexport closure, or trust.
   Selection is flattened in archive order and unchanged on failure. */
int meo_macos_parse_link_map(const unsigned char *data, size_t size,
                             const MacNativeMapInputs *inputs,
                             unsigned char *selected, size_t selected_size);

/* Use these only in the single-threaded compiler; they temporarily replace signal handlers. */
int meo_macos_stream_link(const char *backend, char **arguments,
                          const MacNativeStream *streams, size_t count);
/* map_argument identifies a standalone linker output-path argument. On
   success, map is an owned, non-NUL-terminated buffer and stream_fds receives
   count closed descriptor numbers for matching input paths in the map. */
int meo_macos_stream_link_map(const char *backend, char **arguments,
                              const MacNativeStream *streams, size_t count, size_t map_argument,
                              size_t max_map_size, unsigned char **map, size_t *map_size,
                              int *stream_fds);
int meo_macos_compile_memory(const char *backend, char **arguments,
                             unsigned char **result, size_t *result_size);

/* Requires the surrounding archive signal guard. Borrow only the given
   descriptors. Optional captured stdout is caller-owned. */
int meo_macos_archive_tool(char **arguments, const int *inputs, size_t count,
                           unsigned char **result, size_t *result_size);
#endif
