#ifndef VO4_PACKAGE_LINUX_H
#define VO4_PACKAGE_LINUX_H

#include "native_linux_libraries.h"
#include <stdio.h>

int vo4_build_linux_package(int locked, int update, const char *target, unsigned disabled_features,
                            int (*backend)(const char *, const char *),
                            int (*native_backend)(const char *, const char *, FILE **,
                                                  LinuxNativeSnapshots **),
                            int (*validate_native)(void *, FILE *, FILE *, FILE *),
                            int report);

#endif
