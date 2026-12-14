#ifndef VO4_NATIVE_LINUX_ORIGIN_H
#define VO4_NATIVE_LINUX_ORIGIN_H

#include "native_internal.h"
#include <stddef.h>

int native_mark_linux_origins(const unsigned char *data, size_t size,
                              NativeSymbol *symbols, const char *prefix,
                              unsigned char **result, size_t *result_size);
int native_verify_linux_origins(const unsigned char *data, size_t size,
                                const unsigned char marker[32], size_t count);

#endif
