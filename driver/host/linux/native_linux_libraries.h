#ifndef MEO_NATIVE_LINUX_LIBRARIES_H
#define MEO_NATIVE_LINUX_LIBRARIES_H

#include <stddef.h>
#include <stdio.h>

int meo_validate_linux_libraries(FILE *symbols, const char **libraries, size_t count);

typedef struct LinuxNativeSnapshots LinuxNativeSnapshots;
typedef enum {
    MEO_LINUX_NATIVE_ARCHIVE,
    MEO_LINUX_NATIVE_SHARED
} LinuxNativeSnapshotKind;

/* Descriptors and metadata are borrowed and ordered by first distinct input.
   Descriptors are close-on-exec.
   No inputs produces a null snapshot set. Release closes every descriptor. */
int meo_stage_linux_libraries(FILE *symbols, const char **libraries, size_t count,
                              LinuxNativeSnapshots **result);
int meo_seal_linux_buffer(const unsigned char *data, size_t size);
size_t meo_linux_snapshot_count(const LinuxNativeSnapshots *snapshots);
const int *meo_linux_snapshot_fds(const LinuxNativeSnapshots *snapshots);
const LinuxNativeSnapshotKind *meo_linux_snapshot_kinds(const LinuxNativeSnapshots *snapshots);
/* Shared dependency names are SONAMEs, or input basenames when no SONAME exists. */
const char *meo_linux_snapshot_link_name(const LinuxNativeSnapshots *snapshots, size_t index);
const unsigned char *meo_linux_snapshot_unnamed(const LinuxNativeSnapshots *snapshots);
int meo_linux_snapshot_provider(const LinuxNativeSnapshots *snapshots, const char *name,
                                size_t *index);
/* Call only in the forked linker child, immediately before exec. */
int meo_inherit_linux_snapshots(const LinuxNativeSnapshots *snapshots);
int meo_release_linux_snapshots(LinuxNativeSnapshots *snapshots);

#endif
