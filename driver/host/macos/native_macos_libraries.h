#ifndef MEO_NATIVE_MACOS_LIBRARIES_H
#define MEO_NATIVE_MACOS_LIBRARIES_H

#include "../linux/native_linux_headers.h"
#include "native_macos_sdk.h"
#include "../../common/native_internal.h"

typedef struct MacNativeSnapshots MacNativeSnapshots;

typedef struct {
    LinuxNativeHeaders headers;
    const char **libraries;
    size_t library_count;
    MacNativeSnapshots *snapshots;
    int require_pinned_libraries;
    const char *manifest_path; /* Borrowed through the synchronous package build. */
} MacNativeValidation;

int meo_validate_macos_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int meo_validate_macos_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int meo_validate_macos_ios_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int meo_release_macos_snapshots(MacNativeSnapshots *snapshots);
size_t meo_macos_snapshot_count(const MacNativeSnapshots *snapshots);
const char *meo_macos_snapshot_name(const MacNativeSnapshots *snapshots, size_t index);
unsigned meo_macos_snapshot_current_version(const MacNativeSnapshots *snapshots, size_t index);
unsigned meo_macos_snapshot_compatibility_version(const MacNativeSnapshots *snapshots, size_t index);
NativeSymbol *meo_macos_snapshot_symbols(const MacNativeSnapshots *snapshots);
MacSdkStub *meo_macos_allocate_sdk(MacNativeSnapshots *snapshots, size_t count);
const MacSdkStub *meo_macos_sdk_inputs(const MacNativeSnapshots *snapshots, size_t *count);
size_t meo_macos_archive_count(const MacNativeSnapshots *snapshots);
const unsigned char *meo_macos_archive_data(const MacNativeSnapshots *snapshots, size_t index);
size_t meo_macos_archive_size(const MacNativeSnapshots *snapshots, size_t index);
int meo_capture_macos_runtime_archive(const char *path, unsigned char **result, size_t *result_size);

#endif
