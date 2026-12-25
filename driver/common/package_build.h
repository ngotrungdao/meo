#ifndef VO4_PACKAGE_BUILD_H
#define VO4_PACKAGE_BUILD_H

#include "package_plan.h"
#include <stdio.h>

#ifdef _WIN32
#include <wchar.h>
typedef int (*Vo4BuildNativePackage)(const wchar_t *, const wchar_t *, FILE *, FILE *, FILE *,
                                    const wchar_t **, size_t, const wchar_t **, size_t,
                                    Vo4BuildProfile);
int vo4_build_package(Vo4BuildNativePackage build_native,
                      int locked, int offline, int update, const wchar_t *target,
                      unsigned disabled_features, int report, Vo4BuildProfile profile);
#endif

#endif
