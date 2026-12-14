#ifndef VO4_NATIVE_ELF_OBJECT_H
#define VO4_NATIVE_ELF_OBJECT_H

#include "../../common/native_internal.h"

typedef struct NativeArchiveIndex {
    const char *name;
    uint32_t member;
} NativeArchiveIndex;

int native_inspect_elf_object(const unsigned char *data, size_t size, size_t member_offset,
                              const NativeArchiveIndex *index, size_t index_count,
                              NativeSymbol *symbols, int runtime_check);

#endif
