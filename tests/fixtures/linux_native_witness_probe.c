#define _GNU_SOURCE
#include "native/elf-x64/native_linux_origin.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static ssize_t fail_write(void *cookie, const char *data, size_t size) {
    (void)cookie;
    (void)data;
    (void)size;
    errno = EIO;
    return -1;
}

static int check_assembly(NativeSymbol *symbols, const unsigned char marker[32], int witness,
                          const char *expected) {
    char *text = NULL;
    size_t size = 0;
    FILE *stream = open_memstream(&text, &size);
    if (!stream)
        return 0;
    int ok = native_write_linux_provider_assembly(stream, symbols, "alias_", marker, witness);
    if (fclose(stream))
        ok = 0;
    ok = ok && text && size == strlen(expected) && !strcmp(text, expected);
    free(text);
    return ok;
}

int main(void) {
    NativeSymbol builtin = {0}, symbol = {0};
    symbol.name = "add";
    symbol.next = &builtin;
    builtin.name = "__builtin_cos";
    unsigned char marker[32];
    for (unsigned i = 0; i < 32; ++i)
        marker[i] = (unsigned char)i;
    const char *anchor = ".data\n.balign 8\n.quad add\n.quad __builtin_cos\n"
                         ".text\n.globl alias_wrap_1\n.hidden alias_wrap_1\n"
                         "alias_wrap_1:\njmp __builtin_cos\n.data\n";
    const char *witness = ".data\n.balign 8\n"
        ".byte 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31\n"
        ".quad add\n.quad alias_0\n.quad __builtin_cos\n.quad alias_1\n"
        ".byte 255,254,253,252,251,250,249,248,247,246,245,244,243,242,241,240,"
        "239,238,237,236,235,234,233,232,231,230,229,228,227,226,225,224\n";
    cookie_io_functions_t callbacks = {0};
    callbacks.write = fail_write;
    FILE *failed = fopencookie(NULL, "w", callbacks);
    if (!failed)
        return 1;
    if (setvbuf(failed, NULL, _IONBF, 0)) {
        fclose(failed);
        return 1;
    }
    int rejected = !native_write_linux_provider_assembly(failed, &symbol, "alias_", marker, 1);
    fclose(failed);
    if (!rejected || !check_assembly(&symbol, marker, 0, anchor) ||
        !check_assembly(&symbol, marker, 1, witness)) {
        fputs("native provider assembly probe failed\n", stderr);
        return 1;
    }
    return 0;
}
