#ifndef MEO_PACKAGE_MACOS_H
#define MEO_PACKAGE_MACOS_H

#include "../../common/package_plan.h"
#include "native_macos_libraries.h"

typedef struct MeoPackageBuildOverride MeoPackageBuildOverride;
int meo_build_macos_package(int locked, int update, const char *target, unsigned disabled_features,
                            int require_pinned_libraries,
                            int (*backend)(const char *, const char *, MacNativeValidation *,
                                           MeoBuildProfile),
                            int (*library_backend)(const char *, const char *, const char *,
                                                   MacNativeValidation *),
                            int report, MeoBuildProfile profile,
                            const MeoPackageBuildOverride *override);
int meo_macos_test_build(const MeoPackageBuildOverride *override);

#endif
