#ifndef VO4_NATIVE_MACOS_STATIC_H
#define VO4_NATIVE_MACOS_STATIC_H

#include "native_macos_libraries.h"
#include "native_macos_stream.h"

typedef struct MacStaticArchives MacStaticArchives;

/* Snapshots must outlive the prepared archives. Strong object references are
   marked as called. Archive-member references and all other linker inputs
   still require separate origin and witness-collision checks. */
int vo4_prepare_macos_static_archives(MacNativeSnapshots *snapshots,
                                      const MacNativeStream *objects, size_t object_count,
                                      MacStaticArchives **result);
void vo4_release_macos_static_archives(MacStaticArchives *archives);
const unsigned char *vo4_macos_static_archive_data(const MacStaticArchives *archives, size_t index);
size_t vo4_macos_static_archive_size(const MacStaticArchives *archives, size_t index);
int vo4_verify_macos_static_image(const char *path, const MacStaticArchives *archives, int library);

#endif
