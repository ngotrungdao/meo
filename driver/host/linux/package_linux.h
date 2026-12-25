#ifndef VO4_PACKAGE_LINUX_H
#define VO4_PACKAGE_LINUX_H

#include "../../common/package_plan.h"
#include "native_linux_libraries.h"
#include <stdio.h>

int vo4_build_linux_package(int locked, int update, const char *target, unsigned disabled_features,
                            int (*backend)(const char *, const char *, Vo4BuildProfile),
                            int (*native_backend)(const char *, const char *, FILE **,
                                                  LinuxNativeSnapshots **, Vo4BuildProfile),
                            int (*validate_native)(void *, FILE *, FILE *, FILE *),
                            int report, Vo4BuildProfile profile);

#endif
