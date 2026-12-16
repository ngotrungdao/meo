#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../compiler/src/driver/native/pe-x64/native_pe.h"

static int matches_provider(const NativeSymbol *symbol, const char *name) {
    return !strcmp(symbol->provider_context, name);
}

int main(int argc, char **argv) {
    if (argc != 3 && (argc != 4 || (strcmp(argv[3], "no-provider") && strcmp(argv[3], "generated") &&
                                    strcmp(argv[3], "verify-pe"))) &&
        (argc != 5 || (strcmp(argv[3], "generated-dll") && strcmp(argv[3], "mark") &&
                       strcmp(argv[3], "mark-two") && strcmp(argv[3], "mark-archive") &&
                       strcmp(argv[3], "mark-archive-two") && strcmp(argv[3], "mark-archive-offset") &&
                       strcmp(argv[3], "mark-archive-empty") && strcmp(argv[3], "isolate") &&
                       strcmp(argv[3], "verify-import") && strcmp(argv[3], "verify-dll") &&
                       strcmp(argv[3], "verify-mixed") &&
                       strcmp(argv[3], "write-assembly") &&
                       strcmp(argv[3], "write-unicode") && strcmp(argv[3], "write-dll") &&
                       strcmp(argv[3], "write-mixed"))))
        return 2;
    FILE *file = fopen(argv[1], "rb");
    if (!file)
        return 2;
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return 2;
    }
    unsigned char *data = malloc(length ? (size_t)length : 1);
    if (!data) {
        fclose(file);
        return 2;
    }
    int read_ok = fread(data, 1, (size_t)length, file) == (size_t)length;
    int close_ok = fclose(file) == 0;
    NativeSymbol symbol = {0};
    symbol.name = argv[2];
    NativeSymbol export_symbol = {0};
    if (argc == 5 && !strcmp(argv[3], "generated-dll"))
        export_symbol.name = argv[4];
    int valid = read_ok && close_ok;
    if (valid && argc == 4 && !strcmp(argv[3], "verify-pe")) {
        unsigned char marker[32];
        for (unsigned i = 0; i < 32; ++i)
            marker[i] = (unsigned char)i;
        char *end;
        unsigned long count = strtoul(argv[2], &end, 10);
        valid = *argv[2] && !*end && count &&
                native_verify_pe_witness(data, (size_t)length, marker, (size_t)count);
    } else if (valid && argc == 5 && (!strcmp(argv[3], "verify-import") ||
                                      !strcmp(argv[3], "verify-dll") || !strcmp(argv[3], "verify-mixed"))) {
        symbol.called = 1;
        symbol.provider_is_dll = 1;
        symbol.provider_context = argv[4];
        NativeSymbol second = {0};
        if (!strcmp(argv[3], "verify-mixed")) {
            second.name = "foo";
            symbol.next = &second;
        }
        if (strcmp(argv[3], "verify-import")) {
            unsigned char marker[32];
            for (unsigned i = 0; i < 32; ++i)
                marker[i] = (unsigned char)i;
            valid = native_verify_pe_provider_witness(data, (size_t)length, marker, &symbol, matches_provider);
        } else {
            valid = native_inspect_executable_imports(data, (size_t)length, &symbol, matches_provider);
        }
    } else if (valid && argc == 5 && !strcmp(argv[3], "isolate")) {
        valid = native_isolate_dll_exports(data, (size_t)length, &symbol);
        if (valid) {
            FILE *output = fopen(argv[4], "wb");
            if (!output)
                valid = 0;
            else {
                valid = fwrite(data, 1, (size_t)length, output) == (size_t)length;
                if (fclose(output))
                    valid = 0;
            }
        }
    } else if (valid && argc == 5 && !strncmp(argv[3], "write-", 6)) {
        unsigned char marker[32];
        for (unsigned i = 0; i < 32; ++i)
            marker[i] = (unsigned char)i;
        if (!strcmp(argv[3], "write-unicode"))
            symbol.name = "caf\xc3\xa9";
        symbol.provider_is_dll = !strcmp(argv[3], "write-dll") || !strcmp(argv[3], "write-mixed");
        NativeSymbol second = {0};
        if (!strcmp(argv[3], "write-mixed")) {
            second.name = "foo";
            symbol.next = &second;
        }
        FILE *output = fopen(argv[4], "wb");
        if (!output)
            valid = 0;
        else {
            valid = native_write_coff_witness_assembly(output, &symbol, "__vo4_probe_", marker);
            if (fclose(output))
                valid = 0;
        }
    } else if (valid && argc == 5 && !strncmp(argv[3], "mark", 4)) {
        unsigned char *marked = NULL;
        size_t marked_size = 0;
        NativeSymbol second = {0};
        size_t indices[] = {0, 2};
        size_t offset_index = 1;
        if (!strcmp(argv[3], "mark-two") || !strcmp(argv[3], "mark-archive-two")) {
            second.name = "bar";
            symbol.next = &second;
        }
        if (!strncmp(argv[3], "mark-archive", 12))
            valid = native_mark_coff_witness_archive(data, (size_t)length,
                    !strcmp(argv[3], "mark-archive-empty") ? NULL : &symbol, "__vo4_probe_",
                    !strcmp(argv[3], "mark-archive-offset") ? &offset_index : NULL,
                    symbol.next || !strcmp(argv[3], "mark-archive-offset") ||
                    !strcmp(argv[3], "mark-archive-empty") ? 2 : 1,
                    native_inspect_coff_archive_member, native_mark_coff_witness_object,
                    native_coff_witness_names_available, &marked, &marked_size);
        else
            valid = native_mark_coff_witness_object(data, (size_t)length, &symbol,
                                                    "__vo4_probe_", symbol.next ? indices : NULL,
                                                    &marked, &marked_size);
        if (valid) {
            FILE *output = fopen(argv[4], "wb");
            if (!output)
                valid = 0;
            else {
                valid = fwrite(marked, 1, marked_size, output) == marked_size;
                if (fclose(output))
                    valid = 0;
            }
        }
        free(marked);
    } else if (valid && argc >= 4 && strcmp(argv[3], "no-provider"))
        valid = native_inspect_coff_generated_object(data, (size_t)length, &symbol,
                                                     argc == 5 ? &export_symbol : NULL);
    else if (valid)
        valid = native_inspect_coff_archive(data, (size_t)length, &symbol, native_inspect_coff_archive_member) &&
                symbol.local_definitions == (unsigned)(argc == 3);
    free(data);
    return valid ? 0 : 1;
}
