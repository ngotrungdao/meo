#ifndef VO4_NATIVE_INTERNAL_H
#define VO4_NATIVE_INTERNAL_H

#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

typedef struct NativeSymbol {
    char *name;
    unsigned arity;
    unsigned providers;
    unsigned local_definitions;
    unsigned called, linked_import, linux_shared;
    size_t linux_provider;
    int provider_is_dll;
    const wchar_t *provider_path;
    struct NativeSymbol *next;
} NativeSymbol;

int native_read_symbols(FILE *input, NativeSymbol **symbols);
void native_free_symbols(NativeSymbol *symbols);
int native_inspect_header_object(const unsigned char *data, size_t size,
                                 NativeSymbol *symbols, int allow_notype);

static inline uint16_t native_u16(const unsigned char *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t native_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t native_u64(const unsigned char *p) {
    return (uint64_t)native_u32(p) | ((uint64_t)native_u32(p + 4) << 32);
}

static inline int native_in_range(size_t size, uint64_t offset, uint64_t length) {
    return offset <= size && length <= size - (size_t)offset;
}

#endif
