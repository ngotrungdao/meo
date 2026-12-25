#ifndef MEO_NATIVE_ARCHIVE_H
#define MEO_NATIVE_ARCHIVE_H

#include <string.h>
#include "../../common/native_internal.h"

typedef struct NativeArchiveIndex {
    const char *name;
    uint32_t member;
} NativeArchiveIndex;

typedef int (*NativeArchiveMemberInspector)(const unsigned char *, size_t, size_t,
                                             const NativeArchiveIndex *, size_t, NativeSymbol *);
typedef int (*NativeArchiveWitnessMarker)(const unsigned char *, size_t, NativeSymbol *, const char *,
                                          const size_t *, unsigned char **, size_t *);
typedef int (*NativeArchiveWitnessNames)(const unsigned char *, size_t, const char *, size_t);

static inline int native_archive_indexed(const NativeArchiveIndex *index, size_t count,
                                         const char *name, size_t member) {
    unsigned matches = 0;
    for (size_t i = 0; i < count; i++)
        if (!strcmp(index[i].name, name)) {
            if (index[i].member != member || ++matches > 1)
                return 0;
        }
    return matches == 1;
}

int native_inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           NativeArchiveMemberInspector inspect_member);
int native_inspect_coff_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                NativeArchiveMemberInspector inspect_member);
int native_mark_coff_witness_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                     const char *prefix, const size_t *indices, size_t global_count,
                                     NativeArchiveMemberInspector inspect_member,
                                     NativeArchiveWitnessMarker mark_member,
                                     NativeArchiveWitnessNames names_available,
                                     unsigned char **result, size_t *result_size);

#endif
