#include "native/macho64/native_macho_archive.h"
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 6)
        return 2;
    FILE *input = fopen(argv[1], "rb");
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
        ok = native_mark_macho_witness_object(data, size, (unsigned)strtoul(argv[5], NULL, 0),
                                              argv[3], argv[4], &marked, &marked_size);
    }
    if (ok) {
        FILE *output = fopen(argv[2], "wb");
        ok = output && fwrite(marked, 1, marked_size, output) == marked_size;
        if (output && fclose(output))
            ok = 0;
    }
    free(marked);
    free(data);
    return ok ? 0 : 1;
}
