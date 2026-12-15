#ifndef VO4_NATIVE_ARCHIVE_H
#define VO4_NATIVE_ARCHIVE_H

#include "../../common/native_internal.h"

typedef struct NativeArchiveIndex {
    const char *name;
    uint32_t member;
} NativeArchiveIndex;

typedef int (*NativeArchiveMemberInspector)(const unsigned char *, size_t, size_t,
                                             const NativeArchiveIndex *, size_t, NativeSymbol *);

int native_inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           NativeArchiveMemberInspector inspect_member);

#endif
