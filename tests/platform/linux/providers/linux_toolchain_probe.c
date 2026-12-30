#include "toolchain/clang_linux.h"
#include <stdio.h>
#include <string.h>

static int matches(char *const *actual, const char *const *expected, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (!actual[i] || strcmp(actual[i], expected[i]))
            return 0;
    return actual[count] == NULL;
}

int main(void) {
    MeoLinuxClangToolchain toolchain = {"clang", "-std=c99"};
    MeoLinuxNativeInput inputs[] = {
        {"static.a", 0, NULL}, {"named.so", 1, NULL}, {"unnamed.so", 1, "-l:unnamed.so"}
    };
    char *arguments[32];
    char option[64];
    char *defines[] = {"-Done=two", "-Dthree=four"};
    const char *compile[] = {"clang", "-std=c99", "-fno-builtin", "-Done=two", "-Dthree=four",
                             "-c", "-o", "out.o", "in.c"};
    const char *compile_debug[] = {"clang", "-g", "-O0", "-DMEO_RUNTIME_VALIDATE", "-std=c99", "-fno-builtin",
                                   "-Done=two", "-Dthree=four", "-c", "-o", "out.o", "in.c"};
    const char *executable_debug[] = {"clang", "-fuse-ld=lld", "-g", "-O0", "-DMEO_RUNTIME_VALIDATE", "-std=c99",
                                      "-o", "out", "in.c", "-lm"};
    const char *partial[] = {"clang", "-fuse-ld=lld", "-r", "-o", "partial.o", "-x", "none", "in.o",
                             "-x", "assembler", "anchor.s", "-x", "none", "static.a"};
    const char *final[] = {"clang", "-fuse-ld=lld", "-o", "out", "-x", "none", "marked.o",
                           "-x", "assembler", "witness.s", "-L", "shared", "-x", "none", "named.so",
                           "-x", "none", "-l:unnamed.so", "-lm"};
    const char *units[] = {"clang", "-fuse-ld=lld", "-o", "out", "-x", "none", "marked.o",
                           "-x", "assembler", "witness.s", "-L", "shared", "-x", "none", "static.a",
                           "-x", "none", "named.so", "-x", "none", "-l:unnamed.so", "-lm"};
    const char *probe[] = {"clang", "-fuse-ld=lld", "-r", "-o", "probe.o", "-x", "none",
                           "in.o"};
    MeoLinuxClangCommand check = meo_linux_clang_native_probe_command(&toolchain, "probe.o", "in.o");
    if (!meo_linux_clang_native_builtin_define(option, 23, "__builtin_x", "p_", 2) ||
        strcmp(option, "-D__builtin_x=p_wrap_2") ||
        meo_linux_clang_native_builtin_define(option, 22, "__builtin_x", "p_", 2) ||
        !meo_linux_clang_native_shared_option(option, 11, "library") ||
        strcmp(option, "-l:library") ||
        meo_linux_clang_native_shared_option(option, 10, "library") ||
        !matches(check.arguments, probe, 8) ||
        !meo_linux_clang_native_compile_command(&toolchain, arguments, 10, "in.c", "out.o", defines, 2) ||
        !matches(arguments, compile, 9) ||
        meo_linux_clang_native_compile_command(&toolchain, arguments, 9, "in.c", "out.o", defines, 2) ||
        !meo_linux_clang_native_compile_command_profile(&toolchain, arguments, 13, "in.c", "out.o",
                                                          defines, 2, MEO_BUILD_PROFILE_DEBUG) ||
        !matches(arguments, compile_debug, 12) ||
        !matches(meo_linux_clang_executable_command_profile(&toolchain, "in.c", "out",
                                                            MEO_BUILD_PROFILE_DEBUG).arguments,
                 executable_debug, 10) ||
        !meo_linux_clang_native_partial_command(&toolchain, arguments, 15, "partial.o",
                                                "in.o", "anchor.s", inputs, 3) ||
        !matches(arguments, partial, 14) ||
        meo_linux_clang_native_partial_command(&toolchain, arguments, 14, "partial.o",
                                               "in.o", "anchor.s", inputs, 3) ||
        !meo_linux_clang_native_final_command(&toolchain, arguments, 20, "out",
                                              "marked.o", "witness.s", "shared", inputs, 3, 0) ||
        !matches(arguments, final, 19) ||
        !meo_linux_clang_native_final_command(&toolchain, arguments, 23, "out",
                                              "marked.o", "witness.s", "shared", inputs, 3, 1) ||
        !matches(arguments, units, 22) ||
        meo_linux_clang_native_final_command(&toolchain, arguments, 22, "out",
                                             "marked.o", "witness.s", "shared", inputs, 3, 1) ||
        meo_linux_clang_native_final_command(&toolchain, arguments, 19, "out",
                                             "marked.o", "witness.s", "shared", inputs, 3, 0)) {
        fputs("Linux Clang toolchain command probe failed\n", stderr);
        return 1;
    }
    return 0;
}
