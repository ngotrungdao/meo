#ifndef VO4_NATIVE_LIBRARIES_H
#define VO4_NATIVE_LIBRARIES_H

#include <stdio.h>
#include <wchar.h>
#include "../../common/native_internal.h"

typedef struct Vo4NativeSnapshots Vo4NativeSnapshots;

int vo4_snapshot_native_libraries(const wchar_t **libraries, size_t count,
                                  Vo4NativeSnapshots **result);
int vo4_snapshot_clang_native_libraries(const wchar_t **libraries, size_t count,
                                        Vo4NativeSnapshots **result);
const wchar_t **vo4_snapshot_paths(Vo4NativeSnapshots *snapshots);
const wchar_t **vo4_snapshot_arguments(Vo4NativeSnapshots *snapshots);
size_t vo4_snapshot_count(Vo4NativeSnapshots *snapshots);
int vo4_prepare_native_runtime(Vo4NativeSnapshots *snapshots, FILE *symbols, int library);
const wchar_t **vo4_native_runtime_arguments(Vo4NativeSnapshots *snapshots);
int vo4_verify_native_link(Vo4NativeSnapshots *snapshots, const wchar_t *executable);
int vo4_check_native_library_names(Vo4NativeSnapshots *snapshots, const wchar_t *output);
int vo4_release_native_snapshots(Vo4NativeSnapshots *snapshots);

int vo4_validate_native_libraries(FILE *symbols, const wchar_t **libraries, size_t count,
                                  int require_providers, Vo4NativeSnapshots *snapshots);
int vo4_validate_clang_native_libraries(FILE *symbols, const wchar_t **libraries, size_t count,
                                        int require_providers, Vo4NativeSnapshots *snapshots);
int vo4_prepare_clang_witness_snapshots(Vo4NativeSnapshots *snapshots, const char *prefix,
                                        const unsigned char marker[32]);
const wchar_t **vo4_clang_snapshot_arguments(Vo4NativeSnapshots *snapshots);
NativeSymbol *vo4_clang_snapshot_symbols(Vo4NativeSnapshots *snapshots, size_t *count);
int vo4_verify_clang_native_image(Vo4NativeSnapshots *snapshots, const unsigned char *data, size_t size);
int vo4_clang_native_snapshots_supported(Vo4NativeSnapshots *snapshots);

#endif
