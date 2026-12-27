#ifndef __APPLE__
#define _XOPEN_SOURCE 700
#endif
#include "clang_linux.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static char bundled_clang[PATH_MAX];

const char *meo_posix_clang_executable(void) {
    const char *configured = getenv("MEO_CLANG");
    if (configured && *configured)
        return configured;
    char *executable = NULL;
#ifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(NULL, &size);
    char *path = malloc(size);
    if (path && !_NSGetExecutablePath(path, &size))
        executable = realpath(path, NULL);
    free(path);
#else
    executable = realpath("/proc/self/exe", NULL);
#endif
    if (executable) {
        char *leaf = strrchr(executable, '/');
        if (leaf) {
            *leaf = 0;
            if (snprintf(bundled_clang, sizeof(bundled_clang), "%s/llvm/bin/clang",
                         executable) < (int)sizeof(bundled_clang) &&
                access(bundled_clang, X_OK) == 0) {
                free(executable);
                return bundled_clang;
            }
        }
        free(executable);
    }
    return "clang";
}

MeoLinuxClangToolchain meo_linux_clang_toolchain(void) {
    const char *backend = meo_posix_clang_executable();
    MeoLinuxClangToolchain toolchain = {backend, "-std=c99"};
    return toolchain;
}

MeoLinuxClangCommand meo_linux_clang_executable_command_profile(const MeoLinuxClangToolchain *toolchain,
                                                                const char *source, const char *output,
                                                                MeoBuildProfile profile) {
    /* execvp does not modify argument strings despite its char-pointer API. */
    MeoLinuxClangCommand command = {{0}};
    if (profile != MEO_BUILD_PROFILE_NORMAL && profile != MEO_BUILD_PROFILE_DEBUG)
        return command;
    size_t n = 0;
    command.arguments[n++] = (char *)toolchain->executable;
    command.arguments[n++] = "-fuse-ld=lld";
    if (profile == MEO_BUILD_PROFILE_DEBUG) {
        command.arguments[n++] = "-g";
        command.arguments[n++] = "-O0";
        command.arguments[n++] = "-DMEO_RUNTIME_VALIDATE";
    }
    command.arguments[n++] = (char *)toolchain->c_standard;
    command.arguments[n++] = "-o";
    command.arguments[n++] = (char *)output;
    command.arguments[n++] = (char *)source;
    command.arguments[n++] = "-lm";
    command.arguments[n] = NULL;
    return command;
}

MeoLinuxClangCommand meo_linux_clang_executable_command(const MeoLinuxClangToolchain *toolchain,
                                                        const char *source, const char *output) {
    return meo_linux_clang_executable_command_profile(toolchain, source, output,
                                                      MEO_BUILD_PROFILE_NORMAL);
}

MeoLinuxClangCommand meo_linux_clang_header_command(const MeoLinuxClangToolchain *toolchain,
                                                    const char *source, const char *output, int strict) {
    MeoLinuxClangCommand command = {{0}};
    size_t index = 0;
    command.arguments[index++] = (char *)toolchain->executable;
    command.arguments[index++] = (char *)toolchain->c_standard;
    if (strict)
        command.arguments[index++] = "-Werror";
    command.arguments[index++] = "-c";
    command.arguments[index++] = "-x";
    command.arguments[index++] = "c";
    command.arguments[index++] = (char *)source;
    command.arguments[index++] = "-o";
    command.arguments[index++] = (char *)output;
    command.arguments[index] = NULL;
    return command;
}

static int append(char **arguments, size_t capacity, size_t *count, const char *value) {
    if (*count >= capacity)
        return 0;
    arguments[(*count)++] = (char *)value;
    return 1;
}

int meo_linux_clang_native_builtin_define(char *output, size_t capacity, const char *name,
                                          const char *prefix, size_t index) {
    int written = snprintf(output, capacity, "-D%s=%swrap_%zu", name, prefix, index);
    return written >= 0 && (size_t)written < capacity;
}

int meo_linux_clang_native_shared_option(char *output, size_t capacity, const char *name) {
    int written = snprintf(output, capacity, "-l:%s", name);
    return written >= 0 && (size_t)written < capacity;
}

int meo_linux_clang_native_compile_command_profile(const MeoLinuxClangToolchain *toolchain,
                                                    char **arguments, size_t capacity,
                                                    const char *source, const char *output,
                                                    char *const *defines, size_t define_count,
                                                    MeoBuildProfile profile) {
    if (profile != MEO_BUILD_PROFILE_NORMAL && profile != MEO_BUILD_PROFILE_DEBUG)
        return 0;
    size_t n = 0;
    if (!append(arguments, capacity, &n, toolchain->executable) ||
        (profile == MEO_BUILD_PROFILE_DEBUG &&
         (!append(arguments, capacity, &n, "-g") ||
          !append(arguments, capacity, &n, "-O0") ||
          !append(arguments, capacity, &n, "-DMEO_RUNTIME_VALIDATE"))) ||
        !append(arguments, capacity, &n, toolchain->c_standard) ||
        !append(arguments, capacity, &n, "-fno-builtin"))
        return 0;
    for (size_t i = 0; i < define_count; ++i)
        if (!append(arguments, capacity, &n, defines[i]))
            return 0;
    return append(arguments, capacity, &n, "-c") &&
           append(arguments, capacity, &n, "-o") &&
           append(arguments, capacity, &n, output) &&
           append(arguments, capacity, &n, source) &&
           append(arguments, capacity, &n, NULL);
}

int meo_linux_clang_native_compile_command(const MeoLinuxClangToolchain *toolchain, char **arguments,
                                           size_t capacity, const char *source, const char *output,
                                           char *const *defines, size_t define_count) {
    return meo_linux_clang_native_compile_command_profile(toolchain, arguments, capacity,
                                                          source, output, defines, define_count,
                                                          MEO_BUILD_PROFILE_NORMAL);
}

MeoLinuxClangCommand meo_linux_clang_native_probe_command(const MeoLinuxClangToolchain *toolchain,
                                                          const char *output, const char *object) {
    MeoLinuxClangCommand command = {{(char *)toolchain->executable, "-fuse-ld=lld", "-r", "-o",
                                     (char *)output, "-x", "none", (char *)object, NULL}};
    return command;
}

int meo_linux_clang_native_partial_command(const MeoLinuxClangToolchain *toolchain, char **arguments,
                                           size_t capacity, const char *output,
                                           const char *object, const char *anchor,
                                           const MeoLinuxNativeInput *inputs, size_t count) {
    size_t n = 0;
    if (!append(arguments, capacity, &n, toolchain->executable) ||
        !append(arguments, capacity, &n, "-fuse-ld=lld") ||
        !append(arguments, capacity, &n, "-r") ||
        !append(arguments, capacity, &n, "-o") ||
        !append(arguments, capacity, &n, output) ||
        !append(arguments, capacity, &n, "-x") ||
        !append(arguments, capacity, &n, "none") ||
        !append(arguments, capacity, &n, object) ||
        !append(arguments, capacity, &n, "-x") ||
        !append(arguments, capacity, &n, "assembler") ||
        !append(arguments, capacity, &n, anchor))
        return 0;
    /* Reset the assembler language only if another file actually follows. */
    int assembly = 1;
    for (size_t i = 0; i < count; ++i) {
        if (inputs[i].shared) continue;
        if (assembly && (!append(arguments, capacity, &n, "-x") ||
                         !append(arguments, capacity, &n, "none")))
            return 0;
        assembly = 0;
        if (!append(arguments, capacity, &n, inputs[i].path)) return 0;
    }
    return append(arguments, capacity, &n, NULL);
}

int meo_linux_clang_native_final_command(const MeoLinuxClangToolchain *toolchain, char **arguments,
                                         size_t capacity, const char *output,
                                         const char *object, const char *witness, const char *shared_dir,
                                         const MeoLinuxNativeInput *inputs, size_t count, int with_units) {
    size_t n = 0;
    if (!append(arguments, capacity, &n, toolchain->executable) ||
        !append(arguments, capacity, &n, "-fuse-ld=lld") ||
        !append(arguments, capacity, &n, "-o") ||
        !append(arguments, capacity, &n, output) ||
        !append(arguments, capacity, &n, "-x") ||
        !append(arguments, capacity, &n, "none") ||
        !append(arguments, capacity, &n, object) ||
        !append(arguments, capacity, &n, "-x") ||
        !append(arguments, capacity, &n, "assembler") ||
        !append(arguments, capacity, &n, witness))
        return 0;
    if (shared_dir && (!append(arguments, capacity, &n, "-L") ||
                       !append(arguments, capacity, &n, shared_dir)))
        return 0;
    for (size_t i = 0; i < count; ++i) {
        /* Independent C units enter at the final link, after the generated
           object's provider witnesses have been marked. Let LLD resolve
           their additional references from the same sealed archives. */
        if (!inputs[i].shared && !with_units)
            continue;
        if (!append(arguments, capacity, &n, "-x") ||
            !append(arguments, capacity, &n, "none") ||
            !append(arguments, capacity, &n, inputs[i].link_option ? inputs[i].link_option : inputs[i].path))
            return 0;
    }
    return append(arguments, capacity, &n, "-lm") &&
           append(arguments, capacity, &n, NULL);
}
