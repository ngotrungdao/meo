#ifndef VO4_CLANG_LINUX_H
#define VO4_CLANG_LINUX_H

#include <stddef.h>
#include "../common/package_plan.h"

typedef struct {
    const char *executable;
    const char *c_standard;
} Vo4LinuxClangToolchain;

typedef struct {
    char *arguments[12];
} Vo4LinuxClangCommand;

typedef struct {
    char path[48];
    int shared;
    const char *link_option;
} Vo4LinuxNativeInput;

Vo4LinuxClangToolchain vo4_linux_clang_toolchain(void);
Vo4LinuxClangCommand vo4_linux_clang_executable_command(const Vo4LinuxClangToolchain *toolchain,
                                                        const char *source, const char *output);
Vo4LinuxClangCommand vo4_linux_clang_executable_command_profile(const Vo4LinuxClangToolchain *toolchain,
                                                                const char *source, const char *output,
                                                                Vo4BuildProfile profile);
Vo4LinuxClangCommand vo4_linux_clang_header_command(const Vo4LinuxClangToolchain *toolchain,
                                                    const char *source, const char *output, int strict);
int vo4_linux_clang_native_builtin_define(char *output, size_t capacity, const char *name,
                                          const char *prefix, size_t index);
int vo4_linux_clang_native_shared_option(char *output, size_t capacity, const char *name);
int vo4_linux_clang_native_compile_command(const Vo4LinuxClangToolchain *toolchain, char **arguments,
                                           size_t capacity, const char *source, const char *output,
                                           char *const *defines, size_t define_count);
int vo4_linux_clang_native_compile_command_profile(const Vo4LinuxClangToolchain *toolchain,
                                                    char **arguments, size_t capacity,
                                                    const char *source, const char *output,
                                                    char *const *defines, size_t define_count,
                                                    Vo4BuildProfile profile);
Vo4LinuxClangCommand vo4_linux_clang_native_probe_command(const Vo4LinuxClangToolchain *toolchain,
                                                          const char *output, const char *object);
int vo4_linux_clang_native_partial_command(const Vo4LinuxClangToolchain *toolchain, char **arguments,
                                           size_t capacity, const char *output,
                                           const char *object, const char *anchor,
                                           const Vo4LinuxNativeInput *inputs, size_t count);
int vo4_linux_clang_native_final_command(const Vo4LinuxClangToolchain *toolchain, char **arguments,
                                         size_t capacity, const char *output,
                                         const char *object, const char *witness, const char *shared_dir,
                                         const Vo4LinuxNativeInput *inputs, size_t count);

#endif
