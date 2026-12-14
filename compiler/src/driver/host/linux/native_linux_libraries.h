#ifndef VO4_NATIVE_LINUX_LIBRARIES_H
#define VO4_NATIVE_LINUX_LIBRARIES_H

#include <stddef.h>
#include <stdio.h>

int vo4_validate_linux_libraries(FILE *symbols, const char **libraries, size_t count);

typedef struct LinuxNativeSnapshots LinuxNativeSnapshots;
typedef enum {
    VO4_LINUX_NATIVE_ARCHIVE,
    VO4_LINUX_NATIVE_SHARED
} LinuxNativeSnapshotKind;

/* Descriptors and metadata are borrowed and ordered by first distinct input.
   Descriptors are close-on-exec.
   No inputs produces a null snapshot set. Release closes every descriptor. */
int vo4_stage_linux_libraries(FILE *symbols, const char **libraries, size_t count,
                              LinuxNativeSnapshots **result);
int vo4_seal_linux_buffer(const unsigned char *data, size_t size);
size_t vo4_linux_snapshot_count(const LinuxNativeSnapshots *snapshots);
const int *vo4_linux_snapshot_fds(const LinuxNativeSnapshots *snapshots);
const LinuxNativeSnapshotKind *vo4_linux_snapshot_kinds(const LinuxNativeSnapshots *snapshots);
/* Shared dependency names are SONAMEs, or input basenames when no SONAME exists. */
const char *vo4_linux_snapshot_link_name(const LinuxNativeSnapshots *snapshots, size_t index);
const unsigned char *vo4_linux_snapshot_unnamed(const LinuxNativeSnapshots *snapshots);
int vo4_linux_snapshot_provider(const LinuxNativeSnapshots *snapshots, const char *name,
                                size_t *index);
/* Call only in the forked linker child, immediately before exec. */
int vo4_inherit_linux_snapshots(const LinuxNativeSnapshots *snapshots);
int vo4_release_linux_snapshots(LinuxNativeSnapshots *snapshots);

#endif
