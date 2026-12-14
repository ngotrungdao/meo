#ifndef VO4_NATIVE_LINUX_LINK_H
#define VO4_NATIVE_LINUX_LINK_H

#include "native_linux_libraries.h"

int vo4_link_linux_native(const char *source, const char *output, FILE *symbol_file,
                          const LinuxNativeSnapshots *snapshots);

#endif
