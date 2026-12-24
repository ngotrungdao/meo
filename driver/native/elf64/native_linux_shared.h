#ifndef VO4_NATIVE_LINUX_SHARED_H
#define VO4_NATIVE_LINUX_SHARED_H

#include "../../common/native_internal.h"
#include <stddef.h>

int native_inspect_linux_shared(const unsigned char *data, size_t size, NativeSymbol *symbols);
/* The optional SONAME points into data and remains valid only while data does. */
int native_inspect_linux_shared_soname(const unsigned char *data, size_t size,
                                       NativeSymbol *symbols, const char **soname);
int native_inspect_linux_shared_soname_for_machine(const unsigned char *data, size_t size,
                                                   NativeSymbol *symbols, const char **soname,
                                                   unsigned machine);
int native_isolate_linux_shared_symbols(unsigned char *data, size_t size, NativeSymbol *exports,
                                        const char *expected_soname, unsigned machine);

#endif
