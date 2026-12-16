#ifndef VO4_NATIVE_MACOS_LIBRARIES_H
#define VO4_NATIVE_MACOS_LIBRARIES_H

#include "../linux/native_linux_headers.h"
#include "../../common/native_internal.h"

typedef struct MacNativeSnapshots MacNativeSnapshots;

typedef struct {
    LinuxNativeHeaders headers;
    const char **libraries;
    size_t library_count;
    MacNativeSnapshots *snapshots;
    int require_pinned_libraries;
} MacNativeValidation;

int vo4_validate_macos_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_validate_macos_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_validate_macos_ios_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_release_macos_snapshots(MacNativeSnapshots *snapshots);
size_t vo4_macos_snapshot_count(const MacNativeSnapshots *snapshots);
const char *vo4_macos_snapshot_name(const MacNativeSnapshots *snapshots, size_t index);
unsigned vo4_macos_snapshot_current_version(const MacNativeSnapshots *snapshots, size_t index);
unsigned vo4_macos_snapshot_compatibility_version(const MacNativeSnapshots *snapshots, size_t index);
NativeSymbol *vo4_macos_snapshot_symbols(const MacNativeSnapshots *snapshots);
size_t vo4_macos_archive_count(const MacNativeSnapshots *snapshots);
const unsigned char *vo4_macos_archive_data(const MacNativeSnapshots *snapshots, size_t index);
size_t vo4_macos_archive_size(const MacNativeSnapshots *snapshots, size_t index);
int vo4_capture_macos_runtime_archive(const char *path, unsigned char **result, size_t *result_size);

#endif
