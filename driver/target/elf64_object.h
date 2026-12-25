#ifndef MEO_TARGET_ELF64_OBJECT_H
#define MEO_TARGET_ELF64_OBJECT_H

#include "target.h"
#include "../native/archive/native_archive.h"
#include "../native/elf64/native_elf_object.h"

static inline int meo_inspect_elf64_archive_member(const unsigned char *data, size_t size, size_t offset,
                                                      const NativeArchiveIndex *index, size_t index_count,
                                                      NativeSymbol *symbols) {
    return native_inspect_elf_object(data, size, offset, index, index_count, symbols, 0);
}

static inline int meo_inspect_elf64_archive(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    return native_inspect_archive(data, size, symbols, meo_inspect_elf64_archive_member);
}

static inline int meo_inspect_elf64_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                              MeoTargetObjectPurpose purpose, int allow_notype) {
    switch (purpose) {
    case MEO_OBJECT_HEADER:
        return native_inspect_header_object(data, size, symbols, allow_notype);
    case MEO_OBJECT_RUNTIME:
        return native_inspect_runtime_object(data, size, symbols);
    case MEO_OBJECT_GENERATED:
        return native_inspect_generated_object(data, size, symbols);
    }
    fputs("unsupported target object inspection\n", stderr);
    return 0;
}

#endif
