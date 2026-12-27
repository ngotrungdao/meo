#ifndef MEO_NATIVE_MACOS_LINK_H
#define MEO_NATIVE_MACOS_LINK_H
#include "native_macos_static.h"
#include "../../common/native_units.h"

/* Return 1 for the installed wrapper, 0 for an external tool, -1 on error. */
int meo_macos_bundled_sdk(const char *backend, char *sdk, size_t capacity);

/* Borrow the ordinary Clang arguments. Replace the source range with
   checked objects. Caller owns the witnesses through final verification. */
int meo_link_macos_archives(MacNativeSnapshots *snapshots, const char *directory,
                            char **argv, size_t first, size_t end, size_t count,
                            const char *source, const MeoFramework *frameworks, size_t framework_count,
                            int debug, MacStaticArchives **witnesses);
#endif
