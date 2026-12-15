#ifndef VO4_NATIVE_LINUX_ORIGIN_H
#define VO4_NATIVE_LINUX_ORIGIN_H

#include "../../common/native_internal.h"
#include <stddef.h>

int native_mark_linux_origins(const unsigned char *data, size_t size,
                              NativeSymbol *symbols, const char *prefix,
                              unsigned char **result, size_t *result_size);
int native_verify_linux_origins(const unsigned char *data, size_t size,
                                const unsigned char marker[32], size_t count);
int native_verify_linux_needed(const unsigned char *data, size_t size,
                               const char *const *required, size_t count);
int native_write_linux_provider_assembly(FILE *output, NativeSymbol *symbols, const char *prefix,
                                         const unsigned char marker[32], int witness);
int native_mark_linux_origins_for_machine(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                          const char *prefix, unsigned char **result, size_t *result_size,
                                          unsigned machine);
int native_verify_linux_origins_for_machine(const unsigned char *data, size_t size,
                                            const unsigned char marker[32], size_t count, unsigned machine);
int native_verify_linux_needed_for_machine(const unsigned char *data, size_t size,
                                           const char *const *required, size_t count, unsigned machine);
int native_write_linux_provider_assembly_for_machine(FILE *output, NativeSymbol *symbols, const char *prefix,
                                                     const unsigned char marker[32], int witness,
                                                     unsigned machine);

#endif
