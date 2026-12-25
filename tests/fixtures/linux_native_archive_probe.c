#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[1024];
static unsigned attempts, fail_at;

static void *probe_realloc(void *old, size_t size) {
    size_t index = 0;
    if (old) {
        while (index < sizeof(live) / sizeof(live[0]) && live[index] != old)
            ++index;
        if (index == sizeof(live) / sizeof(live[0])) {
            fputs("unknown allocation\n", stderr);
            exit(98);
        }
    } else {
        while (index < sizeof(live) / sizeof(live[0]) && live[index])
            ++index;
        if (index == sizeof(live) / sizeof(live[0])) {
            fputs("allocation tracking exhausted\n", stderr);
            exit(98);
        }
    }
    if (++attempts == fail_at)
        return NULL;
    void *result = realloc(old, size);
    if (result)
        live[index] = result;
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    size_t index = 0;
    while (index < sizeof(live) / sizeof(live[0]) && live[index])
        ++index;
    if (index == sizeof(live) / sizeof(live[0])) {
        fputs("allocation tracking exhausted\n", stderr);
        exit(98);
    }
    if (++attempts == fail_at)
        return NULL;
    void *result = calloc(count, size);
    if (result)
        live[index] = result;
    return result;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i] == pointer) {
            live[i] = NULL;
            free(pointer);
            return;
        }
    fputs("unknown or duplicate free\n", stderr);
    exit(98);
}

#define realloc probe_realloc
#define calloc probe_calloc
#define free probe_free
#include "common/native_symbols.c"
#include "native/archive/native_archive.c"
#include "native/elf64/native_elf_object.c"
#include "native/elf64/native_linux_shared.c"
#include "native/pe-x64/native_pe.c"
#undef free
#undef calloc
#undef realloc

static int inspect_member(const unsigned char *data, size_t size, size_t offset,
                          const NativeArchiveIndex *index, size_t count, NativeSymbol *symbols) {
    return native_inspect_elf_object(data, size, offset, index, count, symbols, 0);
}

static int matches_provider(const NativeSymbol *symbol, const char *name) {
    return !strcmp(symbol->provider_context, name);
}

int main(int argc, char **argv) {
    if (argc != 5)
        return 2;
    FILE *file = fopen(argv[1], "rb");
    if (!file)
        return 2;
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return 2;
    }
    unsigned char *data = malloc(length ? (size_t)length : 1);
    if (!data) {
        fclose(file);
        return 2;
    }
    int read_ok = fread(data, 1, (size_t)length, file) == (size_t)length;
    if (fclose(file))
        read_ok = 0;
    if (!read_ok) {
        free(data);
        return 2;
    }
    fail_at = (unsigned)strtoul(argv[4], NULL, 10);
    NativeSymbol symbol = {0};
    symbol.name = argv[2];
    if (!strcmp(argv[3], "witness-dll")) {
        symbol.provider_is_dll = 1;
        symbol.provider_context = "coff-export-check.dll";
    }
    unsigned char marker[32];
    for (unsigned i = 0; i < 32; ++i)
        marker[i] = (unsigned char)i;
    unsigned char *marked = NULL;
    size_t marked_size = 0;
    int ok = !strcmp(argv[3], "archive-mark")
        ? native_mark_coff_witness_archive(data, (size_t)length, &symbol, "__meo_probe_", NULL, 1,
                                           native_inspect_coff_archive_member, native_mark_coff_witness_object,
                                           native_coff_witness_names_available, &marked, &marked_size)
        : !strcmp(argv[3], "mark")
        ? native_mark_coff_witness_object(data, (size_t)length, &symbol, "__meo_probe_", NULL, &marked, &marked_size)
        : !strcmp(argv[3], "witness")
        ? native_verify_pe_witness(data, (size_t)length, marker, (size_t)strtoul(argv[2], NULL, 10))
        : !strcmp(argv[3], "witness-dll")
        ? native_verify_pe_provider_witness(data, (size_t)length, marker, &symbol, matches_provider)
        : !strcmp(argv[3], "object")
        ? native_inspect_runtime_object(data, (size_t)length, &symbol)
        : !strcmp(argv[3], "shared")
            ? native_inspect_linux_shared(data, (size_t)length, &symbol)
            : !strcmp(argv[3], "coff")
                ? native_inspect_coff_archive(data, (size_t)length, &symbol,
                                              native_inspect_coff_archive_member)
                : native_inspect_archive(data, (size_t)length, &symbol, inspect_member);
    probe_free(marked);
    free(data);
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i]) {
            fputs("native archive inspector leaked memory\n", stderr);
            return 98;
        }
    printf("%d %u %u\n", ok, symbol.local_definitions, attempts);
    return 0;
}
