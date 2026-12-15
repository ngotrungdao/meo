#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../compiler/src/driver/native/pe-x64/native_pe.h"

int main(int argc, char **argv) {
    if (argc != 3 && (argc != 4 || strcmp(argv[3], "no-provider")))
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
    int valid = read_ok && close_ok &&
                native_inspect_coff_archive(data, (size_t)length, &symbol, native_inspect_coff_archive_member) &&
                symbol.local_definitions == (unsigned)(argc == 3);
    free(data);
    return valid ? 0 : 1;
}
