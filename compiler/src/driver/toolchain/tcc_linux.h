#ifndef VO4_TCC_LINUX_H
#define VO4_TCC_LINUX_H

#include <stddef.h>

typedef struct {
    const char *executable;
    const char *c_standard;
} Vo4LinuxCToolchain;

typedef struct {
    char *arguments[10];
} Vo4LinuxCCommand;

typedef struct {
    char path[48];
    int shared;
    const char *link_option;
} Vo4LinuxNativeInput;

Vo4LinuxCToolchain vo4_linux_c_toolchain(void);
Vo4LinuxCCommand vo4_linux_executable_command(const Vo4LinuxCToolchain *toolchain,
                                             const char *source, const char *output);
Vo4LinuxCCommand vo4_linux_header_command(const Vo4LinuxCToolchain *toolchain,
                                         const char *source, const char *output, int strict);
int vo4_linux_native_builtin_define(char *output, size_t capacity, const char *name,
                                    const char *prefix, size_t index);
int vo4_linux_native_shared_option(char *output, size_t capacity, const char *name);
int vo4_linux_native_compile_command(const Vo4LinuxCToolchain *toolchain, char **arguments,
                                     size_t capacity, const char *source, const char *output,
                                     char *const *defines, size_t define_count);
Vo4LinuxCCommand vo4_linux_native_probe_command(const Vo4LinuxCToolchain *toolchain,
                                                const char *output, const char *mode,
                                                const char *object);
int vo4_linux_native_partial_command(const Vo4LinuxCToolchain *toolchain, char **arguments,
                                     size_t capacity, const char *output, const char *mode,
                                     const char *object, const char *anchor,
                                     const Vo4LinuxNativeInput *inputs, size_t count);
int vo4_linux_native_final_command(const Vo4LinuxCToolchain *toolchain, char **arguments,
                                   size_t capacity, const char *output, const char *mode,
                                   const char *object, const char *witness, const char *shared_dir,
                                   const Vo4LinuxNativeInput *inputs, size_t count);

#endif
