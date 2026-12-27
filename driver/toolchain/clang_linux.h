#ifndef MEO_CLANG_LINUX_H
#define MEO_CLANG_LINUX_H

#include <stddef.h>
#include "../common/package_plan.h"

typedef struct {
    const char *executable;
    const char *c_standard;
} MeoLinuxClangToolchain;

const char *meo_posix_clang_executable(void);

typedef struct {
    char *arguments[12];
} MeoLinuxClangCommand;

typedef struct {
    char path[48];
    int shared;
    const char *link_option;
} MeoLinuxNativeInput;

MeoLinuxClangToolchain meo_linux_clang_toolchain(void);
MeoLinuxClangCommand meo_linux_clang_executable_command(const MeoLinuxClangToolchain *toolchain,
                                                        const char *source, const char *output);
MeoLinuxClangCommand meo_linux_clang_executable_command_profile(const MeoLinuxClangToolchain *toolchain,
                                                                const char *source, const char *output,
                                                                MeoBuildProfile profile);
MeoLinuxClangCommand meo_linux_clang_header_command(const MeoLinuxClangToolchain *toolchain,
                                                    const char *source, const char *output, int strict);
int meo_linux_clang_native_builtin_define(char *output, size_t capacity, const char *name,
                                          const char *prefix, size_t index);
int meo_linux_clang_native_shared_option(char *output, size_t capacity, const char *name);
int meo_linux_clang_native_compile_command(const MeoLinuxClangToolchain *toolchain, char **arguments,
                                           size_t capacity, const char *source, const char *output,
                                           char *const *defines, size_t define_count);
int meo_linux_clang_native_compile_command_profile(const MeoLinuxClangToolchain *toolchain,
                                                    char **arguments, size_t capacity,
                                                    const char *source, const char *output,
                                                    char *const *defines, size_t define_count,
                                                    MeoBuildProfile profile);
MeoLinuxClangCommand meo_linux_clang_native_probe_command(const MeoLinuxClangToolchain *toolchain,
                                                          const char *output, const char *object);
int meo_linux_clang_native_partial_command(const MeoLinuxClangToolchain *toolchain, char **arguments,
                                           size_t capacity, const char *output,
                                           const char *object, const char *anchor,
                                           const MeoLinuxNativeInput *inputs, size_t count);
int meo_linux_clang_native_final_command(const MeoLinuxClangToolchain *toolchain, char **arguments,
                                         size_t capacity, const char *output,
                                         const char *object, const char *witness, const char *shared_dir,
                                         const MeoLinuxNativeInput *inputs, size_t count, int with_units);

#endif
