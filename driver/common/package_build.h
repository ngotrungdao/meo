#ifndef MEO_PACKAGE_BUILD_H
#define MEO_PACKAGE_BUILD_H

#include "package_plan.h"
#include <stdio.h>

#ifdef _WIN32
#include <wchar.h>
typedef int (*MeoBuildNativePackage)(const wchar_t *, const wchar_t *, FILE *, FILE *, FILE *,
                                    const wchar_t **, size_t, const wchar_t **, size_t,
                                    MeoBuildProfile);
typedef struct MeoPackageBuildOverride MeoPackageBuildOverride;
int meo_build_package(MeoBuildNativePackage build_native,
                      int locked, int offline, int update, const wchar_t *target,
                      unsigned disabled_features, int report, MeoBuildProfile profile,
                      const MeoPackageBuildOverride *override);
#endif

#endif
