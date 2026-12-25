#ifndef MEO_NATIVE_ELF_OBJECT_H
#define MEO_NATIVE_ELF_OBJECT_H

#include "../archive/native_archive.h"

int native_inspect_elf_object(const unsigned char *data, size_t size, size_t member_offset,
                              const NativeArchiveIndex *index, size_t index_count,
                              NativeSymbol *symbols, int runtime_check);
int native_inspect_elf_object_for_machine(const unsigned char *data, size_t size, size_t member_offset,
                                          const NativeArchiveIndex *index, size_t index_count,
                                          NativeSymbol *symbols, int runtime_check, unsigned machine);
int native_inspect_runtime_object(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_inspect_generated_object(const unsigned char *data, size_t size, NativeSymbol *symbols);

#endif
