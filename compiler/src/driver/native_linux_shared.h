#ifndef VO4_NATIVE_LINUX_SHARED_H
#define VO4_NATIVE_LINUX_SHARED_H

#include "native_internal.h"
#include <stddef.h>

int native_inspect_linux_shared(const unsigned char *data, size_t size, NativeSymbol *symbols);

#endif
