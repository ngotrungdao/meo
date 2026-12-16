#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../compiler/src/driver/target/target.h"

static void put16(unsigned char *p, unsigned value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static void put32(unsigned char *p, unsigned value) {
    put16(p, value);
    put16(p + 2, value >> 16);
}

static size_t object(unsigned char *data, unsigned count) {
    memset(data, 0, 256);
    put16(data, 0x8664);
    put16(data + 2, 1);
    put32(data + 8, 60);
    put32(data + 12, count);
    put32(data + 60 + count * 18, 4);
    return 64 + count * 18;
}

static int inspect(unsigned char *data, size_t size, char *name) {
    NativeSymbol symbol = {0};
    symbol.name = name;
    return vo4_windows_clang_target()->inspect_object(data, size, &symbol, VO4_OBJECT_HEADER);
}

static int check(int actual, int expected, const char *description) {
    if (!!actual == !!expected)
        return 1;
    fprintf(stderr, "COFF header probe failed: %s\n", description);
    return 0;
}

int main(int argc, char **argv) {
    unsigned char data[256];
    size_t size = object(data, 1);
    memcpy(data + 60, "foo", 3);
    data[76] = 2;
    if (!check(inspect(data, size, "foo"), 1, "external declaration") ||
        !check(inspect(data, size, "missing"), 0, "missing declaration") ||
        !check(inspect(data, size - 1, "foo"), 0, "truncated string table"))
        return 1;
    data[76] = 3;
    if (!check(inspect(data, size, "foo"), 0, "non-external symbol"))
        return 1;
    data[76] = 2;
    put32(data + 68, 1);
    if (!check(inspect(data, size, "foo"), 0, "common definition"))
        return 1;
    put32(data + 68, 0);
    data[77] = 1;
    if (!check(inspect(data, size, "foo"), 0, "truncated auxiliary symbol"))
        return 1;
    data[77] = 0;
    put16(data + 72, 2);
    if (!check(inspect(data, size, "foo"), 0, "invalid section index"))
        return 1;
    put16(data + 72, 0);
    put32(data + 8, 20);
    if (!check(inspect(data, size, "foo"), 0, "symbol table overlaps section headers"))
        return 1;
    size = object(data, 2);
    memcpy(data + 60, "foo", 3);
    data[76] = 2;
    memcpy(data + 78, "foo", 3);
    put16(data + 90, 1);
    data[94] = 3;
    if (!check(inspect(data, size, "foo"), 0, "local definition with external reference"))
        return 1;
    size = object(data, 1);
    memcpy(data + 60, "eight123", 8);
    data[76] = 2;
    if (!check(inspect(data, size, "eight123"), 1, "eight-byte name"))
        return 1;
    size = object(data, 1);
    put32(data + 64, 4);
    data[76] = 2;
    memcpy(data + 82, "verylongfunction", 17);
    put32(data + 78, 21);
    size = 99;
    if (!check(inspect(data, size, "verylongfunction"), 1, "string-table name") ||
        !check(inspect(data, size - 1, "verylongfunction"), 0, "truncated long name"))
        return 1;
    put32(data + 64, 3);
    if (!check(inspect(data, size, "verylongfunction"), 0, "invalid string-table offset"))
        return 1;
    put32(data + 64, 4);
    data[98] = 'x';
    if (!check(inspect(data, size, "verylongfunction"), 0, "unterminated long name"))
        return 1;
    put16(data, 0xaa64);
    if (!check(inspect(data, size, "verylongfunction"), 0, "wrong target"))
        return 1;
    if (argc == 2) {
        FILE *input = fopen(argv[1], "rb");
        long length;
        if (!input)
            return 1;
        if (fseek(input, 0, SEEK_END) || (length = ftell(input)) < 0 ||
            fseek(input, 0, SEEK_SET)) {
            fclose(input);
            return 1;
        }
        unsigned char *bytes = malloc(length ? (size_t)length : 1);
        if (!bytes) {
            fclose(input);
            return 1;
        }
        int read_ok = fread(bytes, 1, (size_t)length, input) == (size_t)length;
        int closed = fclose(input) == 0;
        if (!read_ok || !closed) {
            free(bytes);
            return 1;
        }
        int valid = inspect(bytes, (size_t)length, "foo");
        free(bytes);
        if (!check(valid, 1, "LLVM-generated COFF object"))
            return 1;
    }
    puts("PASS Windows COFF header inspection");
    return 0;
}
