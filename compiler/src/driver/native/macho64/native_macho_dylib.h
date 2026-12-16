#ifndef VO4_NATIVE_MACHO_DYLIB_H
#define VO4_NATIVE_MACHO_DYLIB_H

#include "../../common/native_internal.h"

int native_select_macho_slice(const unsigned char **data, size_t *size, unsigned cpu);
int native_select_macho_exact_slice(const unsigned char **data, size_t *size, unsigned cpu);
int native_inspect_macho_header_object(const unsigned char *data, size_t size, unsigned cpu,
                                       NativeSymbol *symbols);
int native_inspect_macho_dylib(const unsigned char *data, size_t size, unsigned cpu,
                               NativeSymbol *symbols, const char **install_name,
                               unsigned *current_version, unsigned *compatibility_version);
int native_verify_macho_dylib_exports(const unsigned char *data, size_t size, unsigned cpu,
                                     NativeSymbol *symbols, const char *expected_install_name);

#endif
