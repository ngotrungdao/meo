#ifndef MEO_NATIVE_MACOS_IMAGE_H
#define MEO_NATIVE_MACOS_IMAGE_H

#include "native_macos_libraries.h"

int meo_verify_macos_native_image(const char *path, MacNativeSnapshots *snapshots, int library);
int meo_bind_macos_native_image(const char *path, MacNativeSnapshots *snapshots, int library);
int meo_verify_macos_library_exports(const char *path, NativeSymbol *symbols, const char *install_name);

#endif
