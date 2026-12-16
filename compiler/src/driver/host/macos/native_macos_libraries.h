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
    int allow_unsafe_snapshots;
    int require_pinned_libraries;
} MacNativeValidation;

int vo4_validate_macos_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_validate_macos_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_validate_macos_ios_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_release_macos_snapshots(MacNativeSnapshots *snapshots);
size_t vo4_macos_snapshot_count(const MacNativeSnapshots *snapshots);
int vo4_macos_snapshot_fd(const MacNativeSnapshots *snapshots, size_t index);
const char *vo4_macos_snapshot_name(const MacNativeSnapshots *snapshots, size_t index);
unsigned vo4_macos_snapshot_current_version(const MacNativeSnapshots *snapshots, size_t index);
unsigned vo4_macos_snapshot_compatibility_version(const MacNativeSnapshots *snapshots, size_t index);
int vo4_macos_snapshots_deferred(const MacNativeSnapshots *snapshots);
NativeSymbol *vo4_macos_snapshot_symbols(const MacNativeSnapshots *snapshots);

#endif
