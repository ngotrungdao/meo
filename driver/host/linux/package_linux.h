#ifndef MEO_PACKAGE_LINUX_H
#define MEO_PACKAGE_LINUX_H

#include "../../common/package_plan.h"
#include "native_linux_libraries.h"
#include <stdio.h>

typedef struct MeoPackageBuildOverride MeoPackageBuildOverride;
int meo_build_linux_package(int locked, int update, const char *target, unsigned disabled_features,
                            int (*backend)(const char *, const char *, MeoBuildProfile),
                            int (*native_backend)(const char *, const char *, FILE **,
                                                  LinuxNativeSnapshots **, MeoBuildProfile),
                            int (*validate_native)(void *, FILE *, FILE *, FILE *),
                            int report, MeoBuildProfile profile,
                            const MeoPackageBuildOverride *override);
int meo_linux_test_build(const MeoPackageBuildOverride *override);

#endif
