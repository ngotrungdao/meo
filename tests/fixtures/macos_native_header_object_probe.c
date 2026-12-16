#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/native/macho64/native_macho_dylib.h"

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    FILE *file = fopen(argv[1], "rb");
    if (!file)
        return 2;
    if (fseek(file, 0, SEEK_END)) {
        fclose(file);
        return 2;
    }
    long length = ftell(file);
    if (length < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return 2;
    }
    unsigned char *data = malloc((size_t)length + 1);
    if (!data) {
        fclose(file);
        return 2;
    }
    int ok = fread(data, 1, (size_t)length, file) == (size_t)length;
    if (fclose(file))
        ok = 0;
    NativeSymbol symbol = {0};
    symbol.name = "add";
    if (ok)
        ok = native_inspect_macho_header_object(data, (size_t)length,
                                                (unsigned)strtoul(argv[2], NULL, 0), &symbol);
    free(data);
    return ok ? 0 : 1;
}
