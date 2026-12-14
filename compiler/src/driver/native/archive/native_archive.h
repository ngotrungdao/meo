#ifndef VO4_NATIVE_ARCHIVE_H
#define VO4_NATIVE_ARCHIVE_H

#include "../../common/native_internal.h"

int native_matches_symbol(NativeSymbol *symbols, const char *name);
int native_record_definition(NativeSymbol *symbols, const char *name, int function);
int native_inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_runtime_object(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_generated_object(const unsigned char *data, size_t size, NativeSymbol *symbols);

#endif
