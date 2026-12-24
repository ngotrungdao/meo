#ifndef VO4_NATIVE_PE_H
#define VO4_NATIVE_PE_H

#include "../archive/native_archive.h"

int native_coff_imports(const unsigned char *data, size_t size,
                        const unsigned char *archive, size_t length);
int native_inspect_dll(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_coff_header(const unsigned char *data, size_t size, NativeSymbol *symbols);
/* Allowlisted exports must come from the generated header; linked exports still require verification. */
int native_inspect_coff_generated_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                         NativeSymbol *exports);
int native_inspect_coff_archive_member(const unsigned char *data, size_t size, size_t member,
                                       const NativeArchiveIndex *index, size_t index_count,
                                       NativeSymbol *symbols);
/* Experimental: safe origin checks also require protected inputs and archive indexes. */
int native_mark_coff_witness_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                    const char *prefix, const size_t *indices,
                                    unsigned char **result, size_t *result_size);
int native_coff_witness_names_available(const unsigned char *data, size_t size,
                                        const char *prefix, size_t count);
int native_write_coff_witness_assembly(FILE *output, NativeSymbol *symbols,
                                       const char *prefix, const unsigned char marker[32]);
int native_verify_pe_witness(const unsigned char *data, size_t size,
                             const unsigned char marker[32], size_t count);
int native_verify_pe_provider_witness(const unsigned char *data, size_t size,
                                      const unsigned char marker[32], NativeSymbol *symbols,
                                      NativeImportProviderMatcher matches_provider);
int native_rename_dll(unsigned char **data, size_t *size, const char *name);
int native_isolate_dll_exports(unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_executable_imports(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                      NativeImportProviderMatcher matches_provider);

#endif
