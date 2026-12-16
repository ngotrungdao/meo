#include "native/macho64/native_macho_archive.h"
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    int archive = argc > 1 && (!strcmp(argv[1], "--archive") || !strcmp(argv[1], "--local-archive"));
    int local_archive = archive && !strcmp(argv[1], "--local-archive");
    int local_object = argc > 1 && !strcmp(argv[1], "--local-object");
    int image = argc > 1 && (!strcmp(argv[1], "--verify-image") || !strcmp(argv[1], "--verify-local-image"));
    int local_image = image && !strcmp(argv[1], "--verify-local-image");
    int check_names = argc > 1 && !strcmp(argv[1], "--check-names");
    if ((!archive && !image && !local_object && !check_names && argc != 6) ||
        (check_names && argc < 5) ||
        (local_object && argc != 7) || ((archive || image) && (argc < 7 || ((argc - 5) & 1))))
        return 2;
    const char *input_path = argv[archive || image || local_object || check_names ? 2 : 1];
    const char *output_path = image || check_names ? NULL : argv[archive || local_object ? 3 : 2];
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
        if (check_names) {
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
    if (ok && !image && !check_names) {
        FILE *output = fopen(output_path, "wb");
        ok = output && fwrite(marked, 1, marked_size, output) == marked_size;
        if (output && fclose(output))
            ok = 0;
    }
    free(marked);
    free(data);
    return ok ? 0 : 1;
}
