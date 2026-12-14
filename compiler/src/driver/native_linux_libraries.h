#ifndef VO4_NATIVE_LINUX_LIBRARIES_H
#define VO4_NATIVE_LINUX_LIBRARIES_H

#include <stddef.h>
#include <stdio.h>

int vo4_validate_linux_libraries(FILE *symbols, const char **libraries, size_t count);

typedef struct LinuxNativeSnapshots LinuxNativeSnapshots;

/* Descriptors are borrowed, close-on-exec, and ordered by first distinct input.
   No inputs produces a null snapshot set. Release closes every descriptor. */
int vo4_stage_linux_libraries(FILE *symbols, const char **libraries, size_t count,
                              LinuxNativeSnapshots **result);
int vo4_seal_linux_buffer(const unsigned char *data, size_t size);
size_t vo4_linux_snapshot_count(const LinuxNativeSnapshots *snapshots);
const int *vo4_linux_snapshot_fds(const LinuxNativeSnapshots *snapshots);
/* Call only in the forked linker child, immediately before exec. */
int vo4_inherit_linux_snapshots(const LinuxNativeSnapshots *snapshots);
int vo4_release_linux_snapshots(LinuxNativeSnapshots *snapshots);

#endif
