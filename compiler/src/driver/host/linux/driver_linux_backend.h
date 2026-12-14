#ifndef VO4_DRIVER_LINUX_BACKEND_H
#define VO4_DRIVER_LINUX_BACKEND_H

#include "native_linux_libraries.h"
#include <stdio.h>

int driver_linux_save_generated(FILE *generated, const char *destination);
int driver_linux_build_executable(const char *source, const char *destination);
int driver_linux_build_native_executable(const char *source, const char *destination, FILE **symbols,
                                         LinuxNativeSnapshots **snapshots);

#endif
