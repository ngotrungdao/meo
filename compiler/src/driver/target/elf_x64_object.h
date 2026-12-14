#ifndef VO4_TARGET_ELF_X64_OBJECT_H
#define VO4_TARGET_ELF_X64_OBJECT_H

#include "target.h"
#include "../native/archive/native_archive.h"

static inline int vo4_inspect_elf_x64_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                              Vo4TargetObjectPurpose purpose, int allow_notype) {
    switch (purpose) {
    case VO4_OBJECT_HEADER:
        return native_inspect_header_object(data, size, symbols, allow_notype);
    case VO4_OBJECT_RUNTIME:
        return native_inspect_runtime_object(data, size, symbols);
    case VO4_OBJECT_GENERATED:
        return native_inspect_generated_object(data, size, symbols);
    }
    fputs("unsupported target object inspection\n", stderr);
    return 0;
}

#endif
