#include "native/macho64/native_macho_archive.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    int archive = argc > 1 && (!strcmp(argv[1], "--archive") || !strcmp(argv[1], "--local-archive"));
    int local_archive = archive && !strcmp(argv[1], "--local-archive");
    int local_object = argc > 1 && !strcmp(argv[1], "--local-object");
    int image = argc > 1 && (!strcmp(argv[1], "--verify-image") || !strcmp(argv[1], "--verify-local-image"));
    int local_image = image && !strcmp(argv[1], "--verify-local-image");
    int check_names = argc > 1 && !strcmp(argv[1], "--check-names");
    int references = argc > 1 && !strcmp(argv[1], "--references");
    int provider_references = argc > 1 && !strcmp(argv[1], "--provider-references");
    int member_references = argc > 1 && !strcmp(argv[1], "--member-references");
    int name_members = argc > 1 && !strcmp(argv[1], "--name-members");
    int count_members = argc > 1 && !strcmp(argv[1], "--count-named-members");
    if ((!archive && !image && !local_object && !check_names && !references &&
         !provider_references && !member_references && !name_members && !count_members && argc != 6) ||
        ((check_names || references) && argc < 5) ||
        ((provider_references || member_references) && argc < 6) ||
        (name_members && argc != 5) ||
        (count_members && argc != 4) ||
        (local_object && argc != 7) || ((archive || image) && (argc < 7 || ((argc - 5) & 1))))
        return 2;
    const char *input_path = argv[archive || image || local_object || check_names ||
                                  references || provider_references || member_references ||
                                  name_members || count_members ? 2 : 1];
    const char *output_path = image || check_names || references || provider_references ||
                              member_references || count_members ? NULL :
                              argv[archive || local_object || name_members ? 3 : 2];
    FILE *input = fopen(input_path, "rb");
    unsigned char *data = NULL, *marked = NULL;
    size_t size = 0, marked_size = 0;
    long length;
    int ok = input && !fseek(input, 0, SEEK_END) && (length = ftell(input)) >= 0 &&
             !fseek(input, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, input) == (size_t)length;
    if (input && fclose(input))
        ok = 0;
    if (ok) {
        size = (size_t)length;
        if (count_members) {
            size_t count = 999;
            ok = native_macho_named_archive_count(data, size, (unsigned)strtoul(argv[3], NULL, 0), &count);
            printf("%zu", count);
        } else if (name_members) {
            ok = native_macho_name_archive_members(data, size, (unsigned)strtoul(argv[4], NULL, 0),
                                                    &marked, &marked_size);
        } else if (references || provider_references || member_references) {
            size_t start = provider_references || member_references ? 5 : 4;
            size_t count = (size_t)argc - start;
            NativeSymbol *symbols = calloc(count, sizeof(*symbols));
            unsigned *flags = calloc(count, sizeof(*flags));
            if (!symbols || !flags) {
                ok = 0;
            } else {
                for (size_t i = 0; i < count; ++i) {
                    symbols[i].name = argv[i + start];
                    symbols[i].next = i + 1 < count ? &symbols[i + 1] : NULL;
                    flags[i] = 16;
                }
                if (provider_references) {
                    NativeSymbol provider = {0};
                    provider.name = argv[4];
                    ok = native_macho_collect_provider_references(
                        data, size, (unsigned)strtoul(argv[3], NULL, 0), &provider, symbols, flags, count);
                } else if (member_references) {
                    char *end = NULL;
                    errno = 0;
                    unsigned long long index = strtoull(argv[4], &end, 10);
                    ok = *argv[4] && *argv[4] != '-' && end && !*end && !errno && index <= SIZE_MAX &&
                         native_macho_collect_member_references(data, size, (unsigned)strtoul(argv[3], NULL, 0),
                                                                 (size_t)index, symbols, flags, count);
                } else
                    ok = native_macho_collect_references(data, size, (unsigned)strtoul(argv[3], NULL, 0),
                                                          symbols, flags, count);
                for (size_t i = 0; i < count; ++i)
                    printf("%s%u", i ? " " : "", flags[i]);
            }
            free(symbols);
            free(flags);
        } else if (check_names) {
            ok = native_macho_witness_names_available(data, size, (unsigned)strtoul(argv[3], NULL, 0),
                                                       (const char *const *)(argv + 4), (size_t)argc - 4);
        } else if (archive || image) {
            size_t count = (size_t)(argc - 5) / 2;
            NativeSymbol *symbols = calloc(count, sizeof(*symbols));
            const char **witnesses = calloc(count, sizeof(*witnesses));
            if (!symbols || !witnesses) {
                ok = 0;
            } else {
                for (size_t i = 0; i < count; ++i) {
                    symbols[i].name = argv[5 + i * 2];
                    symbols[i].next = i + 1 < count ? &symbols[i + 1] : NULL;
                    witnesses[i] = argv[6 + i * 2];
                }
                if (local_archive)
                    ok = native_mark_macho_local_witness_archive(data, size, (unsigned)strtoul(argv[4], NULL, 0),
                                                                 symbols, witnesses, count, &marked, &marked_size);
                else if (archive)
                    ok = native_mark_macho_witness_archive(data, size, (unsigned)strtoul(argv[4], NULL, 0),
                                                           symbols, witnesses, count, &marked, &marked_size);
                else if (!strcmp(argv[4], "library") || !strcmp(argv[4], "executable")) {
                    if (local_image)
                        ok = native_verify_macho_local_witness_image(
                            data, size, (unsigned)strtoul(argv[3], NULL, 0), !strcmp(argv[4], "library"),
                            symbols, witnesses, count);
                    else
                        ok = native_verify_macho_witness_image(
                            data, size, (unsigned)strtoul(argv[3], NULL, 0), !strcmp(argv[4], "library"),
                            symbols, witnesses, count);
                }
                else
                    ok = 0;
            }
            free(witnesses);
            free(symbols);
        } else if (local_object) {
            ok = native_mark_macho_local_witness_object(data, size, (unsigned)strtoul(argv[6], NULL, 0),
                                                        argv[4], argv[5], &marked, &marked_size);
        } else {
            ok = native_mark_macho_witness_object(data, size, (unsigned)strtoul(argv[5], NULL, 0),
                                                  argv[3], argv[4], &marked, &marked_size);
        }
    }
    if (ok && !image && !check_names && !references && !provider_references &&
        !member_references && !count_members) {
        FILE *output = fopen(output_path, "wb");
        ok = output && fwrite(marked, 1, marked_size, output) == marked_size;
        if (output && fclose(output))
            ok = 0;
    }
    free(marked);
    free(data);
    return ok ? 0 : 1;
}
