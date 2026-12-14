#ifndef VO4_NATIVE_LIBRARY_INTERNAL_H
#define VO4_NATIVE_LIBRARY_INTERNAL_H

#include <windows.h>
#include "native_internal.h"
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
    wchar_t *runtime_paths[4], *runtime_arguments[4];
    HANDLE runtime_handles[4];
    NativeSymbol *symbols;
    SnapshotItem *items;
    size_t count;
};

int native_matches_symbol(NativeSymbol *symbols, const char *name);
int native_record_definition(NativeSymbol *symbols, const char *name, int function);
int native_inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_runtime_object(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_dll(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_executable_imports(const unsigned char *data, size_t size, NativeSymbol *symbols);

#endif
