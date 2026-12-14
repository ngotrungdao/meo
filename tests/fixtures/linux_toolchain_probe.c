#include "toolchain/tcc_linux.h"
#include <stdio.h>
#include <string.h>

static int matches(char *const *actual, const char *const *expected, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (!actual[i] || strcmp(actual[i], expected[i]))
            return 0;
    return actual[count] == NULL;
}

int main(void) {
    Vo4LinuxCToolchain toolchain = {"tcc", "-std=c99"};
    Vo4LinuxNativeInput inputs[] = {
        {"static.a", 0, NULL}, {"named.so", 1, NULL}, {"unnamed.so", 1, "-l:unnamed.so"}
    };
    char *arguments[32];
    char option[64];
    char *defines[] = {"-Done=two", "-Dthree=four"};
    const char *compile[] = {"tcc", "-std=c99", "-fno-builtin", "-Done=two", "-Dthree=four",
                             "-c", "-o", "out.o", "in.c"};
    const char *partial[] = {"tcc", "-r", "-o", "partial.o", "-x", "binary", "in.o",
                             "-x", "assembler", "anchor.s", "-x", "binary", "static.a",
                             "-x", "none"};
    const char *final[] = {"tcc", "-o", "out", "-x", "binary", "marked.o", "-x", "assembler",
                           "witness.s", "-L", "shared", "-x", "binary", "named.so",
                           "-x", "none", "-l:unnamed.so", "-x", "none", "-lm"};
    const char *probe[] = {"tcc", "-r", "-o", "probe.o", "-x", "none", "in.o", "-x", "none"};
    Vo4LinuxCCommand check = vo4_linux_native_probe_command(&toolchain, "probe.o", "none", "in.o");
    if (!vo4_linux_native_builtin_define(option, 23, "__builtin_x", "p_", 2) ||
        strcmp(option, "-D__builtin_x=p_wrap_2") ||
        vo4_linux_native_builtin_define(option, 22, "__builtin_x", "p_", 2) ||
        !vo4_linux_native_shared_option(option, 11, "library") ||
        strcmp(option, "-l:library") ||
        vo4_linux_native_shared_option(option, 10, "library") ||
        !matches(check.arguments, probe, 9) ||
        !vo4_linux_native_compile_command(&toolchain, arguments, 10, "in.c", "out.o", defines, 2) ||
        !matches(arguments, compile, 9) ||
        vo4_linux_native_compile_command(&toolchain, arguments, 9, "in.c", "out.o", defines, 2) ||
        !vo4_linux_native_partial_command(&toolchain, arguments, 16, "partial.o", "binary",
                                          "in.o", "anchor.s", inputs, 3) ||
        !matches(arguments, partial, 15) ||
        vo4_linux_native_partial_command(&toolchain, arguments, 15, "partial.o", "binary",
                                         "in.o", "anchor.s", inputs, 3) ||
        !vo4_linux_native_final_command(&toolchain, arguments, 21, "out", "binary",
                                        "marked.o", "witness.s", "shared", inputs, 3) ||
        !matches(arguments, final, 20) ||
        vo4_linux_native_final_command(&toolchain, arguments, 20, "out", "binary",
                                       "marked.o", "witness.s", "shared", inputs, 3)) {
        fputs("Linux native toolchain command probe failed\n", stderr);
        return 1;
    }
    return 0;
}
