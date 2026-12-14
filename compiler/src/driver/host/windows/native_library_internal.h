#ifndef VO4_NATIVE_LIBRARY_INTERNAL_H
#define VO4_NATIVE_LIBRARY_INTERNAL_H

#include <windows.h>
#include "../../native/archive/native_archive.h"
#include "../../native/pe-x64/native_pe.h"
#include "../../toolchain/tcc_windows.h"
#include "native_libraries.h"

typedef struct LibraryIdentity {
    DWORD volume, high, low;
    const wchar_t *path;
} LibraryIdentity;

typedef struct SnapshotItem {
    wchar_t *directory;
    HANDLE directory_handle, file_handle;
    int file_created, directory_created, is_dll;
} SnapshotItem;

struct Vo4NativeSnapshots {
    wchar_t root[MAX_PATH];
    HANDLE root_handle;
    int root_created;
    wchar_t **paths, **arguments;
    wchar_t *runtime_paths[VO4_WINDOWS_RUNTIME_COUNT], *runtime_arguments[VO4_WINDOWS_RUNTIME_COUNT];
    HANDLE runtime_handles[VO4_WINDOWS_RUNTIME_COUNT];
    NativeSymbol *symbols;
    SnapshotItem *items;
    size_t count;
};

#endif
