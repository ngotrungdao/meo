#ifndef MEO_NATIVE_MACHO_ARCHIVE_H
#define MEO_NATIVE_MACHO_ARCHIVE_H

#include "../../common/native_internal.h"

int native_inspect_macho_archive(const unsigned char *data, size_t size, unsigned cpu,
                                 NativeSymbol *symbols);
/* Check the complete external definition set, including unselected members. */
int native_check_macho_expanded(const unsigned char *data, size_t size, NativeSymbol *symbols);
int native_macho_witness_names_available(const unsigned char *data, size_t size, unsigned cpu,
                                          const char *const *witnesses, size_t witness_count);

#define NATIVE_MACHO_REF_STRONG 1u
#define NATIVE_MACHO_REF_WEAK 2u
#define NATIVE_MACHO_REF_INDIRECT 4u
#define NATIVE_MACHO_REF_DEFINITION 8u

/* ORs flags into one entry per symbol; archive results include every member. */
int native_macho_collect_references(const unsigned char *data, size_t size, unsigned cpu,
                                    NativeSymbol *symbols, unsigned *references, size_t symbol_count);

/* ORs references from the unique indexed member defining provider. This does
   not establish that the linker extracted it. Failure leaves flags unchanged. */
int native_macho_collect_provider_references(const unsigned char *data, size_t size, unsigned cpu,
                                             const NativeSymbol *provider, NativeSymbol *symbols,
                                             unsigned *references, size_t symbol_count);

/* ORs references from one zero-based archive member; failure leaves flags unchanged. */
int native_macho_collect_member_references(const unsigned char *data, size_t size, unsigned cpu,
                                           size_t member_index, NativeSymbol *symbols,
                                           unsigned *references, size_t symbol_count);

/* Collects only selected members of a canonically named archive. */
int native_macho_collect_selected_member_references(const unsigned char *data, size_t size, unsigned cpu,
                                                     const unsigned char *selected, size_t selected_size,
                                                     NativeSymbol *symbols, unsigned *references,
                                                     size_t symbol_count);

/* Assigns each archive member a unique name derived from its original index. */
int native_macho_name_archive_members(const unsigned char *data, size_t size, unsigned cpu,
                                      unsigned char **result, size_t *result_size);
/* Validates canonical member identities and host objects before returning their count. */
int native_macho_named_archive_count(const unsigned char *data, size_t size, unsigned cpu,
                                     size_t *member_count);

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

/* Uncalled bindings may be absent only when both symbols are absent. */
int native_verify_macho_selected_witnesses(const unsigned char *data, size_t size, unsigned cpu,
                                           int library, NativeSymbol *symbols,
                                           const char *const *witnesses, size_t witness_count);
#endif
