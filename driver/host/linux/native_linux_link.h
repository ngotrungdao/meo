#ifndef VO4_NATIVE_LINUX_LINK_H
#define VO4_NATIVE_LINUX_LINK_H

#include "../../common/package_plan.h"
#include "native_linux_headers.h"
#include "native_linux_libraries.h"

typedef struct {
    LinuxNativeHeaders headers;
    const char **libraries;
    size_t library_count;
    LinuxNativeSnapshots *snapshots;
} LinuxNativeValidation;

int vo4_link_linux_native(const char *source, const char *output, FILE *symbol_file,
                          const LinuxNativeSnapshots *snapshots);
int vo4_link_linux_native_profile(const char *source, const char *output, FILE *symbol_file,
                                  const LinuxNativeSnapshots *snapshots, Vo4BuildProfile profile);
int vo4_link_linux_native_library(const char *source, const char *output, FILE *symbol_file,
                                  const LinuxNativeSnapshots *snapshots, const char *soname);

#endif
