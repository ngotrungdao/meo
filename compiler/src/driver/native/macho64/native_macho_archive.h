#ifndef VO4_NATIVE_MACHO_ARCHIVE_H
#define VO4_NATIVE_MACHO_ARCHIVE_H

#include "../../common/native_internal.h"

int native_inspect_macho_archive(const unsigned char *data, size_t size, unsigned cpu,
                                 NativeSymbol *symbols);

#endif
