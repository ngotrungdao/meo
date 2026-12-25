#ifndef MEO_NATIVE_LIBRARIES_H
#define MEO_NATIVE_LIBRARIES_H

#include <stdio.h>
#include <wchar.h>
#include "../../common/native_internal.h"

typedef struct MeoNativeSnapshots MeoNativeSnapshots;

int meo_snapshot_clang_native_libraries(const wchar_t **libraries, size_t count,
                                        MeoNativeSnapshots **result);
const wchar_t **meo_snapshot_paths(MeoNativeSnapshots *snapshots);
const wchar_t **meo_snapshot_arguments(MeoNativeSnapshots *snapshots);
size_t meo_snapshot_count(MeoNativeSnapshots *snapshots);
int meo_verify_native_link(MeoNativeSnapshots *snapshots, const wchar_t *executable);
int meo_check_native_library_names(MeoNativeSnapshots *snapshots, const wchar_t *output);
int meo_release_native_snapshots(MeoNativeSnapshots *snapshots);

int meo_validate_native_libraries(FILE *symbols, const wchar_t **libraries, size_t count,
                                  int require_providers, MeoNativeSnapshots *snapshots);
int meo_validate_clang_native_libraries(FILE *symbols, const wchar_t **libraries, size_t count,
                                        int require_providers, MeoNativeSnapshots *snapshots);
int meo_prepare_clang_witness_snapshots(MeoNativeSnapshots *snapshots, const char *prefix,
                                        const unsigned char marker[32]);
const wchar_t **meo_clang_snapshot_arguments(MeoNativeSnapshots *snapshots);
NativeSymbol *meo_clang_snapshot_symbols(MeoNativeSnapshots *snapshots, size_t *count);
int meo_verify_clang_native_image(MeoNativeSnapshots *snapshots, const unsigned char *data, size_t size);
int meo_clang_native_snapshots_supported(MeoNativeSnapshots *snapshots);

#endif
