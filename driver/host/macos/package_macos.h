#ifndef VO4_PACKAGE_MACOS_H
#define VO4_PACKAGE_MACOS_H

#include "native_macos_libraries.h"

int vo4_build_macos_package(int locked, int update, const char *target, unsigned disabled_features,
                            int require_pinned_libraries,
                            int (*backend)(const char *, const char *, MacNativeValidation *),
                            int (*library_backend)(const char *, const char *, const char *,
                                                   MacNativeValidation *),
                            int report);

#endif
