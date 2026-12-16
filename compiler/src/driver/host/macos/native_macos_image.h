#ifndef VO4_NATIVE_MACOS_IMAGE_H
#define VO4_NATIVE_MACOS_IMAGE_H

#include "native_macos_libraries.h"

int vo4_verify_macos_native_image(const char *path, MacNativeSnapshots *snapshots, int library);
int vo4_bind_macos_native_image(const char *path, MacNativeSnapshots *snapshots, int library);
int vo4_verify_macos_library_exports(const char *path, NativeSymbol *symbols, const char *install_name);

#endif
