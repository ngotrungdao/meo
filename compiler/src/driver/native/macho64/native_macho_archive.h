#ifndef VO4_NATIVE_MACHO_ARCHIVE_H
#define VO4_NATIVE_MACHO_ARCHIVE_H

#include "../../common/native_internal.h"

int native_inspect_macho_archive(const unsigned char *data, size_t size, unsigned cpu,
                                 NativeSymbol *symbols);
int native_macho_witness_names_available(const unsigned char *data, size_t size, unsigned cpu,
                                          const char *const *witnesses, size_t witness_count);

/* The caller must ensure witness-name uniqueness across every linker input. */
int native_mark_macho_witness_object(const unsigned char *data, size_t size, unsigned cpu,
                                     const char *provider, const char *witness,
                                     unsigned char **result, size_t *result_size);
int native_mark_macho_local_witness_object(const unsigned char *data, size_t size, unsigned cpu,
                                           const char *provider, const char *witness,
                                           unsigned char **result, size_t *result_size);
int native_mark_macho_witness_archive(const unsigned char *data, size_t size, unsigned cpu,
                                      NativeSymbol *symbols, const char *const *witnesses,
                                      size_t witness_count, unsigned char **result, size_t *result_size);
int native_mark_macho_local_witness_archive(const unsigned char *data, size_t size, unsigned cpu,
                                            NativeSymbol *symbols, const char *const *witnesses,
                                            size_t witness_count, unsigned char **result, size_t *result_size);
/* Address equality establishes origin only when witness names are unique across all linker inputs. */
int native_verify_macho_witness_image(const unsigned char *data, size_t size, unsigned cpu, int library,
                                      NativeSymbol *symbols, const char *const *witnesses,
                                      size_t witness_count);
int native_verify_macho_local_witness_image(const unsigned char *data, size_t size, unsigned cpu, int library,
                                            NativeSymbol *symbols, const char *const *witnesses,
                                            size_t witness_count);

#endif
