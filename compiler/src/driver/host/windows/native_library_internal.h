#ifndef VO4_NATIVE_LIBRARY_INTERNAL_H
#define VO4_NATIVE_LIBRARY_INTERNAL_H

#include <windows.h>
#include "../../native/archive/native_archive.h"
#include "../../toolchain/tcc_windows.h"
#include "clang_staging.h"
#include "native_libraries.h"

typedef struct LibraryIdentity {
    DWORD volume, high, low;
    const wchar_t *path;
} LibraryIdentity;

typedef struct SnapshotItem {
    wchar_t *directory, *witness_path, *witness_argument;
    HANDLE directory_handle, file_handle, witness_handle;
    int file_created, directory_created, is_dll, witness_created;
} SnapshotItem;

struct Vo4NativeSnapshots {
    wchar_t root[32768];
    HANDLE root_handle;
    Vo4ClangStage *private_stage;
    int root_created;
    wchar_t **paths, **arguments;
    wchar_t **clang_arguments;
    wchar_t *runtime_paths[VO4_WINDOWS_RUNTIME_COUNT], *runtime_arguments[VO4_WINDOWS_RUNTIME_COUNT];
    HANDLE runtime_handles[VO4_WINDOWS_RUNTIME_COUNT];
    NativeSymbol *symbols, *clang_symbols;
    size_t clang_symbol_count;
    unsigned char clang_marker[32];
    SnapshotItem *items;
    size_t count;
};

#endif
