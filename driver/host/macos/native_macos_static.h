#ifndef MEO_NATIVE_MACOS_STATIC_H
#define MEO_NATIVE_MACOS_STATIC_H

#include "native_macos_libraries.h"
#include "native_macos_stream.h"

typedef struct MacStaticArchives MacStaticArchives;

/* All inputs must be the exact checked snapshots used for the captured map.
   ORs reference flags only after the entire map and all archives validate. */
int meo_macos_collect_extracted_references(const unsigned char *map, size_t map_size,
                                            const MacNativeMapInputs *inputs,
                                            const MacNativeStream *archives, size_t archive_count,
                                            NativeSymbol *symbols, unsigned *references,
                                            size_t symbol_count);

/* Snapshots must outlive the prepared archives. Strong object references are
   marked as called. Archive-member references and all other linker inputs
   still require separate origin and witness-collision checks. */
int meo_prepare_macos_static_archives(MacNativeSnapshots *snapshots,
                                      const MacNativeStream *objects, size_t object_count,
                                      MacStaticArchives **result);
int meo_prepare_macos_link_inputs(MacNativeSnapshots *snapshots,
                                   const MacNativeStream *objects, size_t object_count,
                                   MacStaticArchives **result);
/* One entry per snapshot symbol, in list order. Extracted references require a
   trusted link map and unchanged final archive selection; they do not mark
   symbols called or force extraction. The array must be non-NULL. */
int meo_prepare_macos_static_archives_with_references(MacNativeSnapshots *snapshots,
                                                      const MacNativeStream *objects, size_t object_count,
                                                      const unsigned *extracted, size_t symbol_count,
                                                      MacStaticArchives **result);
void meo_release_macos_static_archives(MacStaticArchives *archives);
const unsigned char *meo_macos_static_archive_data(const MacStaticArchives *archives, size_t index);
size_t meo_macos_static_archive_size(const MacStaticArchives *archives, size_t index);
int meo_verify_macos_static_image(const char *path, const MacStaticArchives *archives, int library);

#endif
