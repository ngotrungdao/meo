#ifndef VO4_NATIVE_PE_H
#define VO4_NATIVE_PE_H

#include "../archive/native_archive.h"

int native_inspect_dll(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_coff_header(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_coff_archive_member(const unsigned char *data, size_t size, size_t member,
                                       const NativeArchiveIndex *index, size_t index_count,
                                       NativeSymbol *symbols);
int native_isolate_dll_exports(unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_executable_imports(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                      NativeImportProviderMatcher matches_provider);

#endif
