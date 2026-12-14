#ifndef VO4_NATIVE_LINUX_HEADERS_H
#define VO4_NATIVE_LINUX_HEADERS_H

#include <stddef.h>
#include <stdio.h>

typedef struct {
    const char **headers;
    size_t count;
} LinuxNativeHeaders;

int vo4_validate_linux_headers(void *context, FILE *generated, FILE *declarations, FILE *symbols);

#endif
