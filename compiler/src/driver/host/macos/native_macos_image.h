#ifndef VO4_NATIVE_MACOS_IMAGE_H
#define VO4_NATIVE_MACOS_IMAGE_H

#include "native_macos_libraries.h"

int vo4_verify_macos_native_image(const char *path, MacNativeSnapshots *snapshots);
int vo4_bind_macos_native_image(const char *path, MacNativeSnapshots *snapshots);

#endif
